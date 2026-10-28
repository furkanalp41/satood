"""T46 / EV-01: her metrik elle hesaplanmış küçük örneklerle (EVALUATION_PROTOCOL §3).

Ortak elle örnek (10 s, hepsi değerlendirmede):
    t      0 1 2 3 4 5 6 7 8 9
    label  0 0 1 1 1 0 0 1 1 0   → olaylar [2,5) ve [7,9)
    alarm  0 1 0 0 1 1 0 0 0 1   → alarm segmentleri [1,2), [4,6), [9,10)
    nokta: TP = 1 (t4), FP = 3 (t1, t5, t9), FN = 4 (t2, t3, t7, t8), TN = 2
    Pr_t = 1/4, Rec_t = 1/5, F1_t = 2/9;  Rec_e = 1/2 (yalnız ilk olay);  Pr_e = 1/3
    cF1 = 2 · (1/4) · (1/2) / (1/4 + 1/2) = 1/3;  gecikme: ilk olay 4 − 2 = 2 s, 1 kaçırılan
"""

import numpy as np
import pytest

from satood.metrics import (
    RunEval,
    auprc,
    auprc_from,
    auroc,
    auroc_from,
    composite_f1,
    detection_delays,
    evaluate_runs,
    event_precision,
    event_recall,
    false_alarm_rate,
    gap,
    norm_gap,
    point_adjust,
    point_counts,
    point_prf,
    rel_rob,
    segments,
)

LABEL = [0, 0, 1, 1, 1, 0, 0, 1, 1, 0]
ALARM = [0, 1, 0, 0, 1, 1, 0, 0, 0, 1]


def run(label=LABEL, alarm=ALARM, valid=None, score=None, rid="r", t0=0.0) -> RunEval:
    n = len(label)
    return RunEval(rid, t0 + np.arange(n, dtype=float), np.array(label), np.zeros(n) if score is None else score,
                   np.array(alarm), np.ones(n, bool) if valid is None else np.array(valid, bool))


# --- segmentler ------------------------------------------------------------------------------------------------

def test_segments_half_open():
    np.testing.assert_array_equal(segments(np.array(LABEL, bool)), [[2, 5], [7, 9]])
    np.testing.assert_array_equal(segments(np.array([1, 1, 0, 1], bool)), [[0, 2], [3, 4]])  # sınırlarda
    assert segments(np.zeros(5, bool)).shape == (0, 2)
    assert segments(np.zeros(0, bool)).shape == (0, 2)


def test_mask_splits_an_event():
    valid = np.ones(10, bool)
    valid[3] = False
    np.testing.assert_array_equal(run(valid=valid).events, [[2, 3], [4, 5], [7, 9]])


# --- nokta / olay / composite F1 ---------------------------------------------------------------------------------

def test_hand_example_point_event_composite():
    r = [run()]
    assert point_counts(r) == {"tp": 1, "fp": 3, "fn": 4, "tn": 2}
    p, rec, f1 = point_prf(r)
    assert (p, rec) == (0.25, 0.2) and f1 == pytest.approx(2 / 9)
    assert event_recall(r) == (0.5, 2, 1)
    assert event_precision(r)[0] == pytest.approx(1 / 3)
    assert composite_f1(r) == pytest.approx(1 / 3)


def test_all_positive_detector_is_penalized_by_precision():
    # Hep alarm: her olay yakalanır (Rec_e = 1) ama Pr_t = taban oranı b = 5/10 → cF1 = 2b / (1 + b) = 2/3.
    r = [run(alarm=[1] * 10)]
    assert event_recall(r)[0] == 1.0
    assert composite_f1(r) == pytest.approx(2 * 0.5 / 1.5)
    # Seyrek arızada çok daha sert: 1 olay / 100 s → b = 0.01 → cF1 ≈ 0.0198
    sparse = [run(label=[0] * 99 + [1], alarm=[1] * 100)]
    assert composite_f1(sparse) == pytest.approx(2 * 0.01 / 1.01)


def test_no_alarm_and_no_event_conventions():
    silent = [run(alarm=[0] * 10)]
    assert point_prf(silent)[0] == 0.0 and composite_f1(silent) == 0.0
    nominal = [run(label=[0] * 10)]
    assert np.isnan(event_recall(nominal)[0]) and np.isnan(composite_f1(nominal))


def test_masked_seconds_do_not_count():
    valid = np.ones(10, bool)
    valid[[1, 9]] = False  # iki FP maskede
    r = [run(valid=valid)]
    assert point_counts(r)["fp"] == 1
    assert point_prf(r)[0] == 0.5


def test_pooling_never_merges_events_across_runs():
    a = run(label=[0, 0, 1, 1], alarm=[0, 0, 0, 1], rid="a")
    b = run(label=[1, 1, 0, 0], alarm=[0, 0, 0, 0], rid="b")
    assert event_recall([a, b]) == (0.5, 2, 1)  # tek dizi olsaydı tek olay, recall 1 olurdu
    pooled = point_counts([a, b])
    assert pooled == {k: point_counts([a])[k] + point_counts([b])[k] for k in pooled}


# --- gecikme, FAR, point-adjust -----------------------------------------------------------------------------------

def test_detection_delay_hand_example():
    delays, missed = detection_delays([run()])
    np.testing.assert_array_equal(delays, [2.0])
    assert missed == 1


def test_alarm_started_before_onset_counts_zero_delay():
    r = run(label=[0, 0, 1, 1, 0], alarm=[0, 1, 1, 1, 0])
    np.testing.assert_array_equal(detection_delays([r])[0], [0.0])


def test_far_per_hour_uses_only_valid_seconds_of_nominal_runs():
    n = 7200
    alarm = np.zeros(n, int)
    alarm[[100, 101, 2000, 3000]] = 1  # 3 segment
    valid = np.zeros(n, bool)
    valid[:3600] = True  # 1 saat değerlendirmede
    nominal = RunEval("nom", np.arange(n, dtype=float), np.zeros(n), np.zeros(n), alarm, valid)
    assert false_alarm_rate([nominal, run()]) == pytest.approx(3.0)  # arızalı koşu FAR'a girmez
    assert evaluate_runs([nominal])["far_per_day"] == pytest.approx(72.0)


def test_point_adjust_fills_detected_events():
    adj = point_adjust(run())
    np.testing.assert_array_equal(adj.alarm.astype(int), [0, 1, 1, 1, 1, 1, 0, 0, 0, 1])
    assert point_prf([adj])[0] == 0.5  # 1/4'ten 1/2'ye "iyileşme"


def test_point_adjust_inflates_random_scores_but_composite_f1_does_not():
    # Kim vd. 2022: rastgele alarmlar point-adjust ile yüksek F1 alır. 10 olay × 100 s, 20 000 s (taban %5).
    rng = np.random.default_rng(0)
    n = 20000
    label = np.zeros(n, int)
    for k in range(10):
        label[1000 + 2000 * k : 1100 + 2000 * k] = 1
    r = run(label=label, alarm=(rng.random(n) < 0.02).astype(int))
    pa_f1 = point_prf([point_adjust(r)])[2]
    assert pa_f1 > 0.6
    assert composite_f1([r]) < 0.15


# --- eşiksiz metrikler -------------------------------------------------------------------------------------------

def test_auroc_auprc_hand_example():
    y = np.array([1, 0, 1, 0], bool)
    s = np.array([0.9, 0.8, 0.4, 0.1])
    assert auroc_from(y, s) == pytest.approx(3 / 4)  # (0.9>0.8, 0.9>0.1, 0.4<0.8, 0.4>0.1)
    # eşikler: P/R = (1, 1/2), (1/2, 1/2), (2/3, 1), (1/2, 1) → AP = 1/2·1 + 1/2·2/3 = 5/6
    assert auprc_from(y, s) == pytest.approx(5 / 6)


def test_ties_perfect_and_inverted():
    assert auroc_from(np.array([1, 0], bool), np.array([0.5, 0.5])) == 0.5
    assert auprc_from(np.array([1, 0], bool), np.array([0.5, 0.5])) == 0.5
    y = np.array([0, 0, 1, 1], bool)
    assert auroc_from(y, np.array([0.1, 0.2, 0.8, 0.9])) == 1.0
    assert auroc_from(y, np.array([0.9, 0.8, 0.2, 0.1])) == 0.0
    assert auprc_from(y, np.array([0.1, 0.2, 0.8, 0.9])) == 1.0
    assert np.isnan(auroc_from(np.zeros(3, bool), np.arange(3.0)))


def test_ranking_metrics_pool_runs_and_respect_mask():
    a = run(label=[1, 0], alarm=[0, 0], score=np.array([0.9, 0.8]), rid="a")
    b = run(label=[1, 0, 1], alarm=[0, 0, 0], score=np.array([0.4, 0.1, 5.0]), valid=[1, 1, 0], rid="b")
    assert auroc([a, b]) == pytest.approx(3 / 4)  # b'nin son noktası maskede
    assert auprc([a, b]) == pytest.approx(5 / 6)


def test_matches_sklearn_when_available():
    sk = pytest.importorskip("sklearn.metrics")
    rng = np.random.default_rng(1)
    y = rng.random(500) < 0.2
    s = np.round(rng.random(500) + 0.5 * y, 2)  # bol eşitlik
    assert auroc_from(y, s) == pytest.approx(sk.roc_auc_score(y, s))
    assert auprc_from(y, s) == pytest.approx(sk.average_precision_score(y, s))


# --- genelleme farkı ---------------------------------------------------------------------------------------------

def test_gap_normgap_relrob():
    assert gap(0.8, 0.5) == pytest.approx(0.3)
    assert norm_gap(0.8, 0.5) == pytest.approx(0.375)
    # denetimli 0.9 → 0.5 (Gap 0.4), denetimsiz 0.6 → 0.5 (Gap 0.1): RelRob = 0.3 > 0 → denetimsiz daha dayanıklı
    assert rel_rob(gap(0.9, 0.5), gap(0.6, 0.5)) == pytest.approx(0.3)
    assert rel_rob(0.1, 0.4) < 0
    assert np.isnan(norm_gap(0.0, 0.0))


def test_evaluate_runs_row():
    row = evaluate_runs([run()])
    assert row["cf1"] == pytest.approx(1 / 3)
    assert (row["n_events"], row["n_caught"], row["n_missed"]) == (2, 1, 1)
    assert row["delay_median_s"] == 2.0
    assert np.isnan(row["far_per_hour"])  # nominal koşu yok


def test_length_mismatch_rejected():
    with pytest.raises(ValueError):
        RunEval("x", np.arange(3.0), np.zeros(3), np.zeros(2), np.zeros(3), np.ones(3, bool))
