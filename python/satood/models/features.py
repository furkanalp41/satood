"""Pencere öznitelikleri (Isolation Forest, OC-SVM; ileride GBDT — T44).

Normalize pencere `x[N, L, C]` için kanal başına 6 öznitelik, sıra `FEATURES`:
    mean, std, slope (en küçük kareler, birim/s), min, max, diff_std (ardışık farkların std'si)
Çıktı `[N, 6·C]`; sütun `k·C + c` = öznitelik k, kanal c (`feature_names` ile adlandırılır).
Eğim drift arızasına, fark-std gürültü/aralıklı arızaya, ortalama bias'a, min/max sıçramalara duyarlıdır.
"""

from __future__ import annotations

import numpy as np

FEATURES = ("mean", "std", "slope", "min", "max", "diff_std")


def window_features(x: np.ndarray) -> np.ndarray:
    x = np.asarray(x, dtype=np.float64)
    n, length, c = x.shape
    tc = np.arange(length, dtype=np.float64) - (length - 1) / 2.0  # merkezlenmiş zaman, 1 s örnekleme
    mean = x.mean(axis=1)
    slope = np.einsum("l,nlc->nc", tc, x) / np.sum(tc * tc) if length > 1 else np.zeros((n, c))
    diff_std = np.diff(x, axis=1).std(axis=1) if length > 1 else np.zeros((n, c))
    feats = np.concatenate([mean, x.std(axis=1), slope, x.min(axis=1), x.max(axis=1), diff_std], axis=1)
    return feats.astype(np.float32)


def feature_names(channels: list[str]) -> list[str]:
    return [f"{f}:{ch}" for f in FEATURES for ch in channels]
