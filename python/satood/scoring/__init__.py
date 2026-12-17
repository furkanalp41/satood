"""Skor → alarm (T45, ML-07 — ARCHITECTURE §7.4, EVALUATION_PROTOCOL §2). Saf numpy/pandas.

    dedektör skoru (score_run) → [yumuşatma] → score > τ → kalıcılık filtresi → alarm dizisi → RunEval (T46)

τ, val-nominal koşularda **bütün alarm hattının** (eşik + kalıcılık) ürettiği yanlış alarm oranı hedefi aşmayacak
biçimde seçilir; bütün yöntemler aynı hedefle eşiklenir (ADR-006, ADR-010).
"""

from satood.scoring.persistence import count_segments, persistence_filter, smooth_scores
from satood.scoring.pipeline import AlarmConfig, AlarmPipeline
from satood.scoring.threshold import ThresholdFit, fit_threshold

__all__ = ["AlarmConfig", "AlarmPipeline", "ThresholdFit", "count_segments", "fit_threshold", "persistence_filter",
           "smooth_scores"]
