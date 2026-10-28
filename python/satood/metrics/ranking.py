"""Eşiksiz metrikler (EVALUATION_PROTOCOL §3): AUROC ve AUPRC, saniye bazında, yalnız `valid` noktalar.

sklearn'e bağımlılık yok. AUROC = Mann–Whitney U / (n⁺ n⁻), eşit skorlar ortalama sıra alır.
AUPRC = adım-fonksiyonlu ortalama precision, AP = Σ (R_k − R_{k−1}) · P_k; eşit skorlar tek eşik olarak gruplanır
(sklearn `average_precision_score` ile aynı tanım).
"""

from __future__ import annotations

from collections.abc import Sequence

import numpy as np

from satood.metrics.events import RunEval


def _pooled(runs: Sequence[RunEval]) -> tuple[np.ndarray, np.ndarray]:
    y = np.concatenate([r.label[r.valid] for r in runs]) if runs else np.zeros(0, bool)
    s = np.concatenate([r.score[r.valid] for r in runs]) if runs else np.zeros(0)
    return y.astype(bool), s


def _average_ranks(x: np.ndarray) -> np.ndarray:
    order = np.argsort(x, kind="mergesort")
    xs = x[order]
    ranks = np.empty(len(x), dtype=np.float64)
    boundaries = np.flatnonzero(np.diff(xs)) + 1
    starts = np.concatenate(([0], boundaries))
    ends = np.concatenate((boundaries, [len(x)]))
    for s, e in zip(starts, ends, strict=True):
        ranks[order[s:e]] = 0.5 * (s + 1 + e)  # 1 tabanlı sıraların ortalaması
    return ranks


def auroc_from(y: np.ndarray, s: np.ndarray) -> float:
    n_pos, n_neg = int(y.sum()), int((~y).sum())
    if n_pos == 0 or n_neg == 0:
        return np.nan
    ranks = _average_ranks(s)
    return float((ranks[y].sum() - n_pos * (n_pos + 1) / 2.0) / (n_pos * n_neg))


def auprc_from(y: np.ndarray, s: np.ndarray) -> float:
    n_pos = int(y.sum())
    if n_pos == 0:
        return np.nan
    order = np.argsort(-s, kind="mergesort")
    ys, ss = y[order], s[order]
    last_of_group = np.concatenate((np.flatnonzero(np.diff(ss) != 0), [len(ss) - 1]))
    tp = np.cumsum(ys)[last_of_group]
    predicted = last_of_group + 1
    precision = tp / predicted
    recall = tp / n_pos
    return float(np.sum(np.diff(np.concatenate(([0.0], recall))) * precision))


def auroc(runs: Sequence[RunEval]) -> float:
    return auroc_from(*_pooled(runs))


def auprc(runs: Sequence[RunEval]) -> float:
    return auprc_from(*_pooled(runs))
