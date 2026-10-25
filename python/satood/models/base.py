"""Ortak dedektör arayüzü (T41; T42–T44 de uyar — ARCHITECTURE §7.3).

Bir dedektör sonu-hizalı pencereleri (T40) skorlar; büyük skor = daha anormal. Skor pencerenin `t_end` anına aittir
ve eşik/kalıcılık (T45), metrikler (T46) bu skor serisini kullanır.
"""

from __future__ import annotations

from abc import ABC, abstractmethod

import numpy as np
import pandas as pd

from satood.data import WindowDataset

DEFAULT_BATCH = 4096


class Detector(ABC):
    """`fit(train)` → `score(x[N, L, C]) → [N]`; `score_run` bir koşuyu parti parti skorlar."""

    name: str = "detector"
    supervised: bool = False

    @abstractmethod
    def fit(self, train: WindowDataset) -> Detector: ...

    @abstractmethod
    def score(self, x: np.ndarray) -> np.ndarray: ...

    def score_run(self, ds: WindowDataset, run_id: str, batch: int = DEFAULT_BATCH) -> pd.DataFrame:
        """Stride-1 görünümü (T40 `iter_run`) parti parti skorlar → `t_end`, `score`, etiketler. Bellek: tek parti."""
        view, meta = ds.iter_run(run_id)
        scores = np.concatenate([self.score(np.asarray(view[i : i + batch])) for i in range(0, len(view), batch)]
                                ) if len(view) else np.zeros(0)
        out = meta.copy()
        out.insert(1, "score", scores.astype(np.float64))
        out.insert(0, "run_id", run_id)
        return out


def nominal_training_windows(train: WindowDataset, max_windows: int | None = None,
                             seed: int = 0) -> np.ndarray:
    """Denetimsiz eğitim kümesi [n, L, C] (kopya): arızalı pencere varsa hata (yalnız train-nominal).

    Etiketler pencere kopyalanmadan denetlenir; `max_windows` verilirse ÖNCE tohumlu alt örnek seçilir, yalnız seçilen
    pencereler kopyalanır (tam veri kümesinde bütün pencereleri kopyalamak ~55 GB olurdu — DATA_PIPELINE.md).
    """
    if len(train) == 0:
        raise ValueError("eğitim kümesi boş")
    y = train.labels()
    if y.any():
        bad = sorted({train[int(i)].run_id for i in np.flatnonzero(y)[:50]})
        raise ValueError(f"denetimsiz dedektör arızalı pencereyle eğitilemez: {bad[:5]}")
    idx = np.arange(len(train))
    if max_windows is not None and len(idx) > max_windows:
        idx = np.sort(np.random.default_rng(seed).choice(len(idx), max_windows, replace=False))
    return np.stack([train[int(i)].x for i in idx])
