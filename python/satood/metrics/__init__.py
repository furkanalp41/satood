"""Değerlendirme metrikleri (T46, EVALUATION_PROTOCOL §3). Saf numpy; her metrik elle örnekle birim testli (EV-01)."""

from __future__ import annotations

from collections.abc import Sequence

import numpy as np

from satood.metrics.detection import (
    composite_f1,
    detection_delays,
    event_precision,
    event_recall,
    false_alarm_rate,
    harmonic,
    point_adjust,
    point_counts,
    point_prf,
)
from satood.metrics.events import RunEval, segments
from satood.metrics.generalization import gap, norm_gap, rel_rob
from satood.metrics.ranking import auprc, auprc_from, auroc, auroc_from

__all__ = [
    "RunEval", "auprc", "auprc_from", "auroc", "auroc_from", "composite_f1", "detection_delays", "evaluate_runs",
    "event_precision", "event_recall", "false_alarm_rate", "gap", "harmonic", "norm_gap", "point_adjust",
    "point_counts", "point_prf", "rel_rob", "segments",
]


def evaluate_runs(runs: Sequence[RunEval]) -> dict[str, float]:
    """Bir yöntemin bir test kümesindeki bütün koşuları (nominal + arızalı) → ana tablo satırı (EVALUATION §5)."""
    pr_t, rec_t, f1_t = point_prf(runs)
    rec_e, n_events, n_caught = event_recall(runs)
    pr_e = event_precision(runs)[0]
    delays, missed = detection_delays(runs)
    far_h = false_alarm_rate(runs)
    q1, med, q3 = np.percentile(delays, [25, 50, 75]) if delays.size else (np.nan,) * 3
    return {
        "cf1": harmonic(pr_t, rec_e), "point_precision": pr_t, "point_recall": rec_t, "point_f1": f1_t,
        "event_recall": rec_e, "event_precision": pr_e, "n_events": n_events, "n_caught": n_caught,
        "n_missed": missed, "delay_median_s": float(med), "delay_q1_s": float(q1), "delay_q3_s": float(q3),
        "far_per_hour": far_h, "far_per_day": far_h * 24.0, "auroc": auroc(runs), "auprc": auprc(runs),
    }
