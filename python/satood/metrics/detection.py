"""Eşikli tespit metrikleri (EVALUATION_PROTOCOL §3): nokta P/R/F1, olay recall/precision, composite F1, gecikme,
FAR, point-adjust. Birden çok koşu **havuzlanır** (micro): sayımlar koşulardan toplanır, olaylar koşu sınırında
birleşmez.

Tanımsız durumlar: hiç alarm yoksa precision = 0 (hep-negatif dedektör 0 alır); hiç olay / pozitif nokta yoksa
recall ve cF1 = NaN.
"""

from __future__ import annotations

from collections.abc import Sequence

import numpy as np

from satood.metrics.events import RunEval

SECONDS_PER_HOUR = 3600.0


def _ratio(num: float, den: float, empty: float) -> float:
    return float(num) / den if den > 0 else empty


def point_counts(runs: Sequence[RunEval]) -> dict[str, int]:
    c = {"tp": 0, "fp": 0, "fn": 0, "tn": 0}
    for r in runs:
        y, a = r.label[r.valid], r.alarm[r.valid]
        c["tp"] += int(np.sum(y & a))
        c["fp"] += int(np.sum(~y & a))
        c["fn"] += int(np.sum(y & ~a))
        c["tn"] += int(np.sum(~y & ~a))
    return c


def point_prf(runs: Sequence[RunEval]) -> tuple[float, float, float]:
    """Nokta (zaman) precision, recall, F1. Yalnız ek bilgi — drift/kalıcı arızalarda yanıltıcı."""
    c = point_counts(runs)
    precision = _ratio(c["tp"], c["tp"] + c["fp"], 0.0)
    recall = _ratio(c["tp"], c["tp"] + c["fn"], np.nan)
    return precision, recall, harmonic(precision, recall)


def harmonic(p: float, r: float) -> float:
    if np.isnan(p) or np.isnan(r):
        return np.nan
    return 0.0 if p + r == 0 else 2.0 * p * r / (p + r)


def event_recall(runs: Sequence[RunEval]) -> tuple[float, int, int]:
    """Olay recall = içinde ≥ 1 alarm saniyesi olan olay oranı. → (recall, olay sayısı, yakalanan)."""
    n, caught = 0, 0
    for r in runs:
        hit = r.alarm & r.valid
        for s, e in r.events:
            n += 1
            caught += bool(hit[s:e].any())
    return _ratio(caught, n, np.nan), n, caught


def event_precision(runs: Sequence[RunEval]) -> tuple[float, int, int]:
    """Olay precision = gerçek bir olayla kesişen alarm segmenti oranı. → (precision, segment, doğru segment)."""
    n, true = 0, 0
    for r in runs:
        y = r.label & r.valid
        for s, e in r.alarm_segments:
            n += 1
            true += bool(y[s:e].any())
    return _ratio(true, n, 0.0), n, true


def composite_f1(runs: Sequence[RunEval]) -> float:
    """**Ana metrik.** Fc1 = nokta precision Pr_t ile olay recall Rec_e'nin harmonik ortalaması
    (Garg vd. 2022, TNNLS, §VII-A Denk. 5)."""
    pr_t = point_prf(runs)[0]
    rec_e = event_recall(runs)[0]
    return harmonic(pr_t, rec_e)


def detection_delays(runs: Sequence[RunEval]) -> tuple[np.ndarray, int]:
    """Yakalanan olaylarda `t_ilk_alarm − t_onset` (s) ve kaçırılan olay sayısı.

    İlk alarm, olay aralığındaki ilk alarm saniyesidir: olaydan önce başlayıp süren bir alarm 0 s gecikme sayılır.
    `t_onset` olayın değerlendirilen ilk saniyesidir.
    """
    delays, missed = [], 0
    for r in runs:
        hit = r.alarm & r.valid
        for s, e in r.events:
            idx = np.flatnonzero(hit[s:e])
            if idx.size:
                delays.append(r.t[s + idx[0]] - r.t[s])
            else:
                missed += 1
    return np.asarray(delays, dtype=np.float64), missed


def false_alarm_rate(runs: Sequence[RunEval]) -> float:
    """FAR = nominal koşulardaki alarm segmenti sayısı / değerlendirilen saat. Arızalı koşular yok sayılır."""
    segs, hours = 0, 0.0
    for r in runs:
        if not r.is_nominal:
            continue
        segs += len(r.alarm_segments)
        dt = float(np.median(np.diff(r.t))) if len(r.t) > 1 else 1.0
        hours += r.valid.sum() * dt / SECONDS_PER_HOUR
    return _ratio(segs, hours, np.nan)


def point_adjust(run: RunEval) -> RunEval:
    """Point-adjust (yalnız literatür kıyası; ana tabloda KULLANILMAZ — Kim vd. 2022): bir olayda tek bir alarm
    saniyesi varsa o olayın bütün saniyeleri alarm sayılır."""
    alarm = run.alarm.copy()
    hit = run.alarm & run.valid
    for s, e in run.events:
        if hit[s:e].any():
            alarm[s:e] = True
    return RunEval(run.run_id, run.t, run.label, run.score, alarm, run.valid)
