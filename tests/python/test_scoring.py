"""T45 / ML-07: kalıcılık filtresi, FAR hedefli eşik, skor → alarm hattı. Referanslar kaba kuvvet durum makineleri."""

import json

import numpy as np
import pandas as pd
import pytest

from satood.metrics import evaluate_runs, false_alarm_rate
from satood.scoring import (
    AlarmConfig,
    AlarmPipeline,
    ThresholdFit,
    count_segments,
    fit_threshold,
    persistence_filter,
    smooth_scores,
)
from satood.scoring.threshold import nominal_segments

# --- referanslar -------------------------------------------------------------------------------------------------

def ref_filter(above, k):
    """EVALUATION_PROTOCOL §2 sözcüğü sözcüğüne: k ardışık üst → açılır, k ardışık alt → kapanır."""
    on, up, down, out = False, 0, 0, []
    for a in above:
        up, down = (up + 1, 0) if a else (0, down + 1)
        if not on and up >= k:
            on = True
        elif on and down >= k:
            on = False
        out.append(on)
    return np.array(out, dtype=bool)


def ref_segments(runs, tau, k):
    total = 0
    for s in runs:
        alarm = ref_filter(np.asarray(s) > tau, k)
        total += int(alarm[0]) + int(np.sum(alarm[1:] & ~alarm[:-1])) if len(alarm) else 0
    return total


def ref_threshold(runs, allowed, k):
    """Bütün farklı skor değerlerini büyükten küçüğe dener; ilk ihlalden bir önceki değer."""
    values = np.unique(np.concatenate(runs))[::-1]
    tau = values[0]  # en büyük skor: hiç alarm yok
    for v in values:
        if ref_segments(runs, v, k) > allowed:
            return float(tau)
        tau = v
    return None  # hiç ihlal yok


def frame(run_id, score, active=None, t0=727.0):
    n = len(score)
    return pd.DataFrame({"run_id": run_id, "t_end": t0 + np.arange(n), "score": np.asarray(score, dtype=float),
                         "y_active": np.zeros(n, np.int8) if active is None else np.asarray(active, np.int8),
                         "y_family": 0})


# --- kalıcılık filtresi ------------------------------------------------------------------------------------------

def test_alarm_starts_on_the_kth_second_and_ends_on_the_kth_quiet_second():
    #                 0  1  2  3  4  5  6  7  8  9 10 11 12
    above = np.array([0, 1, 1, 1, 1, 0, 1, 0, 0, 0, 1, 1, 0], dtype=bool)
    alarm = persistence_filter(above, 3)
    # üst blok t = 1'de başlar, 3. saniyesi t = 3 → alarm 3'te; t = 5'teki tek alt saniye bölmez;
    # alt blok t = 7'de başlar, 3. saniyesi t = 9 → alarm 9'da kapanır; t = 10–11 yalnız iki saniye → alarm yok.
    np.testing.assert_array_equal(alarm.astype(int), [0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0])
    assert count_segments(alarm) == 1


def test_persistence_one_is_the_identity_and_long_k_suppresses_everything():
    above = np.array([1, 0, 1, 1, 0, 0, 1], dtype=bool)
    np.testing.assert_array_equal(persistence_filter(above, 1), above)
    assert not persistence_filter(above, 3).any()
    assert persistence_filter(np.zeros(0, bool), 5).shape == (0,)
    with pytest.raises(ValueError, match="k ≥ 1"):
        persistence_filter(above, 0)


@pytest.mark.parametrize("k", [1, 2, 3, 5, 8])
def test_filter_matches_the_state_machine_on_random_series(k):
    rng = np.random.default_rng(k)
    for p in (0.1, 0.5, 0.9):
        for n in (1, 2, k, 3 * k + 1, 400):
            above = rng.random(n) < p
            np.testing.assert_array_equal(persistence_filter(above, k), ref_filter(above, k))


def test_filter_is_causal():
    # t anındaki alarm yalnız ≤ t girdisine bağlı: geleceği değiştirmek geçmiş alarmı değiştirmez.
    rng = np.random.default_rng(0)
    above = rng.random(300) < 0.6
    base = persistence_filter(above, 4)
    for cut in (50, 151, 299):
        changed = above.copy()
        changed[cut:] = ~changed[cut:]
        np.testing.assert_array_equal(persistence_filter(changed, 4)[:cut], base[:cut])


def test_count_segments():
    assert count_segments(np.array([1, 1, 0, 1, 0, 0, 1], bool)) == 3
    assert count_segments(np.zeros(5, bool)) == 0 and count_segments(np.zeros(0, bool)) == 0


def test_smoothing_is_a_causal_trailing_mean():
    s = np.array([4.0, 0.0, 2.0, 6.0, 8.0])
    np.testing.assert_allclose(smooth_scores(s, 3), [4.0, 2.0, 2.0, 8.0 / 3.0, 16.0 / 3.0])
    np.testing.assert_array_equal(smooth_scores(s, 1), s)
    changed = s.copy()
    changed[3:] = 100.0
    np.testing.assert_array_equal(smooth_scores(changed, 3)[:3], smooth_scores(s, 3)[:3])
    with pytest.raises(ValueError, match="w ≥ 1"):
        smooth_scores(s, 0)


# --- eşik --------------------------------------------------------------------------------------------------------

def series(kind, rng, n):
    if kind == "white":
        return rng.normal(size=n)
    if kind == "smooth":  # AR(1): yavaş değişen skor, uzun aşımlar
        x = np.zeros(n)
        e = rng.normal(size=n)
        for i in range(1, n):
            x[i] = 0.97 * x[i - 1] + e[i]
        return x
    if kind == "ties":  # az sayıda farklı değer: eşitlikler ve düzlükler
        return rng.integers(0, 6, size=n).astype(float)
    if kind == "offset":  # koşudan koşuya kayan taban (bazı koşular baştan sona yüksek)
        return rng.normal(size=n) * 0.3 + rng.normal() * 3.0
    raise AssertionError(kind)


@pytest.mark.parametrize("kind", ["white", "smooth", "ties", "offset"])
@pytest.mark.parametrize("k", [1, 2, 5])
def test_threshold_equals_the_brute_force_walk_from_the_top(kind, k):
    for seed in range(12):
        rng = np.random.default_rng(1000 * k + seed)
        runs = [series(kind, rng, int(n)) for n in rng.integers(1, 260, size=int(rng.integers(1, 7)))]
        n_total = sum(len(r) for r in runs)
        for allowed in (0, 1, 3, 8):
            target = (allowed + 0.5) * 86400.0 / n_total  # bütçe tam `allowed` segment
            expected = ref_threshold(runs, allowed, k)
            if expected is None:
                with pytest.raises(ValueError, match="her eşikte"):
                    fit_threshold(runs, target, k)
                continue
            fit = fit_threshold(runs, target, k)
            assert fit.allowed_segments == allowed
            assert fit.tau == expected, (kind, k, seed, allowed)
            assert fit.segments == ref_segments(runs, fit.tau, k) <= allowed


def test_threshold_meets_the_target_where_a_lower_one_would_not():
    rng = np.random.default_rng(3)
    runs = [series("smooth", rng, 4000) for _ in range(6)]  # 6,67 saat
    fit = fit_threshold(runs, target_far_per_day=20.0, k=5)
    assert fit.hours == pytest.approx(24000 / 3600)
    assert fit.allowed_segments == 5  # ⌊20 / gün × 6,67 saat⌋
    assert fit.segments <= 5 and fit.far_per_day <= 20.0
    assert fit.far_per_day == pytest.approx(fit.segments / fit.hours * 24.0)
    assert fit.resolution_per_day == pytest.approx(24.0 / fit.hours)
    # τ gereksiz yüksek değil: hemen altındaki skor değerinde bütçe aşılır.
    below = np.unique(np.concatenate(runs))
    below = below[below < fit.tau].max()
    assert nominal_segments(runs, below, 5) > 5


def test_zero_budget_gives_a_threshold_with_no_alarm_at_all():
    # Hedef × süre < 1 segment: τ doğrulama verisinde hiç alarm bırakmaz = k ardışık skorun en küçüğünün en büyüğü.
    rng = np.random.default_rng(5)
    runs = [rng.normal(size=600) for _ in range(3)]  # 0,5 saat; 1 / gün → bütçe 0
    fit = fit_threshold(runs, 1.0, k=4)
    assert fit.allowed_segments == 0 and fit.segments == 0 and fit.far_per_day == 0.0
    best = max(np.lib.stride_tricks.sliding_window_view(r, 4).min(axis=1).max() for r in runs)
    assert fit.tau == best
    assert fit.resolution_per_day == pytest.approx(48.0)  # yarım saatte ölçülebilen en küçük FAR: 48 / gün


def test_always_on_detector_is_not_mistaken_for_a_quiet_one():
    # Segment sayısı tekdüze değil: çok düşük eşikte her koşu baştan sona tek segmenttir (3 segment), orta eşikte
    # onlarca. Bütçe 3 iken "hep alarm" çözümü seçilmemeli; τ yukarıdan inerken ilk ihlalde durur.
    rng = np.random.default_rng(8)
    runs = [rng.normal(size=3000) for _ in range(3)]
    n_total = 9000
    low = min(r.min() for r in runs) - 1.0
    assert nominal_segments(runs, low, 2) == 3
    fit = fit_threshold(runs, 3.5 * 86400.0 / n_total, k=2)
    assert fit.allowed_segments == 3
    assert fit.tau > 1.0  # normal gürültünün kuyruğunda, tabanda değil
    middle = np.linspace(low, fit.tau, 200)[1:-1]
    assert max(nominal_segments(runs, t, 2) for t in middle) > 3


def test_runs_are_not_joined_across_their_boundaries():
    # İki koşunun uçlarındaki yarım aşımlar birleşip k saniyelik bir alarm oluşturmaz.
    a = np.array([0.0, 0.0, 0.0, 9.0, 9.0])
    b = np.array([9.0, 9.0, 0.0, 0.0, 0.0])
    assert nominal_segments([a, b], 1.0, 3) == 0
    assert nominal_segments([np.concatenate([a, b])], 1.0, 3) == 1
    fit = fit_threshold([a, b, np.array([5.0, 5.0, 5.0, 1.0])], 0.5 * 86400.0 / 14, k=3)
    assert fit.tau == 5.0  # tek aday: üçüncü koşudaki 3 saniyelik blok


def test_threshold_error_paths():
    with pytest.raises(ValueError, match="pozitif"):
        fit_threshold([np.ones(10)], 0.0)
    with pytest.raises(ValueError, match="gerekli"):
        fit_threshold([], 1.0)
    with pytest.raises(ValueError, match="sonlu"):
        fit_threshold([np.array([1.0, np.nan, 2.0])], 1.0, k=1)
    with pytest.raises(ValueError, match="kadar uzun değil"):
        fit_threshold([np.ones(3), np.ones(4)], 1.0, k=5)
    # Sabit skor: her eşikte ya hiç alarm yok ya koşu başına bir segment; bütçe bunu karşılıyorsa eşik belirsiz.
    with pytest.raises(ValueError, match="her eşikte"):
        fit_threshold([np.ones(50), np.ones(50)], 2.5 * 86400.0 / 100, k=2)


def test_search_scales_to_a_long_validation_set():
    # 200 koşu × 3 saat ölçeği (2,2 M saniye): kesin arama saniyeler içinde biter.
    rng = np.random.default_rng(11)
    runs = [series("offset", rng, 11000) for _ in range(200)]
    fit = fit_threshold(runs, 1.0, k=5)
    assert fit.allowed_segments == 25 and fit.segments <= 25
    assert fit.n_candidates < sum(len(r) for r in runs)


# --- hat ---------------------------------------------------------------------------------------------------------

@pytest.fixture
def val_frames():
    rng = np.random.default_rng(21)
    return [frame(f"val_{i}", series("smooth", rng, 3000)) for i in range(5)]


def test_pipeline_far_on_validation_matches_the_metric_module(val_frames):
    pipe = AlarmPipeline(target_far_per_day=30.0).fit(val_frames)
    runs = [pipe.apply(f) for f in val_frames]
    far_per_day = false_alarm_rate(runs) * 24.0  # T46'nın FAR tanımı: nominal koşularda segment / saat
    assert far_per_day == pytest.approx(pipe.threshold.far_per_day)
    assert far_per_day <= 30.0
    assert pipe.fit_runs == [f"val_{i}" for i in range(5)]


def test_apply_builds_the_run_eval_the_metrics_expect(val_frames):
    pipe = AlarmPipeline(target_far_per_day=30.0, persistence_s=3).fit(val_frames)
    score = np.full(200, pipe.threshold.tau - 1.0)
    score[100:140] = pipe.threshold.tau + 1.0
    active = np.zeros(200, np.int8)
    active[95:140] = 1
    run = pipe.apply(frame("test_flt", score, active))
    np.testing.assert_array_equal(run.alarm, persistence_filter(score > pipe.threshold.tau, 3))
    assert run.valid.all() and run.t[0] == 727.0 and len(run.t) == 200
    out = evaluate_runs([run])
    assert out["event_recall"] == 1.0
    # arıza 95'te başlar, skor 100'de yükselir, alarm 3. saniyede (102) → gecikme 7 s: kalıcılık gecikmeye k − 1 ekler
    assert out["delay_median_s"] == 7.0


def test_score_equal_to_the_threshold_is_not_an_alarm(val_frames):
    pipe = AlarmPipeline(target_far_per_day=30.0, persistence_s=1).fit(val_frames)
    tau = pipe.threshold.tau
    np.testing.assert_array_equal(pipe.alarm(np.array([tau, np.nextafter(tau, np.inf), tau])), [False, True, False])


def test_smoothing_is_applied_before_the_threshold_in_fit_and_apply(val_frames):
    plain = AlarmPipeline(target_far_per_day=30.0).fit(val_frames)
    smooth = AlarmPipeline(target_far_per_day=30.0, smooth_s=20).fit(val_frames)
    assert smooth.threshold.tau < plain.threshold.tau  # ortalama alınmış skorun kuyruğu daha dar
    runs = [smooth.apply(f) for f in val_frames]
    assert false_alarm_rate(runs) * 24.0 == pytest.approx(smooth.threshold.far_per_day)
    np.testing.assert_allclose(runs[0].score, smooth_scores(val_frames[0]["score"].to_numpy(), 20))


def test_threshold_is_fitted_on_nominal_runs_only(val_frames):
    active = np.zeros(3000, np.int8)
    active[2000:2100] = 1
    faulty = frame("val_flt", np.random.default_rng(0).normal(size=3000), active)
    with pytest.raises(ValueError, match="val-nominal"):
        AlarmPipeline().fit([*val_frames, faulty])
    with pytest.raises(ValueError, match="iki kez"):
        AlarmPipeline().fit([val_frames[0], val_frames[0]])


def test_malformed_score_tables_are_rejected(val_frames):
    pipe = AlarmPipeline(target_far_per_day=30.0).fit(val_frames)
    with pytest.raises(ValueError, match="eksik sütun"):
        pipe.apply(val_frames[0].drop(columns="y_active"))
    with pytest.raises(ValueError, match="tek bir koşu"):
        pipe.apply(pd.concat(val_frames[:2]))
    gappy = val_frames[0].drop(index=[10, 11])
    with pytest.raises(ValueError, match="1 Hz"):
        pipe.apply(gappy)
    with pytest.raises(RuntimeError, match="önce fit"):
        AlarmPipeline().apply(val_frames[0])
    with pytest.raises(ValueError, match="≥ 1"):
        AlarmPipeline(persistence_s=0)
    with pytest.raises(TypeError):
        AlarmPipeline(threshold=3.0)


def test_record_round_trips_through_json(val_frames):
    pipe = AlarmPipeline(AlarmConfig(target_far_per_day=30.0, persistence_s=4, smooth_s=2)).fit(val_frames)
    back = AlarmPipeline.from_dict(json.loads(json.dumps(pipe.to_dict())))
    assert back.config == pipe.config and back.threshold == pipe.threshold and back.fit_runs == pipe.fit_runs
    assert isinstance(back.threshold, ThresholdFit)
    score = val_frames[1]["score"].to_numpy()
    np.testing.assert_array_equal(back.alarm(score), pipe.alarm(score))
    assert AlarmPipeline.from_dict(AlarmPipeline().to_dict()).threshold is None


def test_defaults_follow_the_protocol():
    cfg = AlarmConfig()
    assert (cfg.target_far_per_day, cfg.persistence_s, cfg.smooth_s) == (1.0, 5, 1)  # EVALUATION_PROTOCOL §2
