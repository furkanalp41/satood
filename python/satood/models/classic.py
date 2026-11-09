"""Klasik denetimsiz baz çizgiler (T41, ML-04): limit kontrolü, Isolation Forest, One-Class SVM.

Hepsi yalnız train-nominal pencerelerle eğitilir; skor büyüdükçe daha anormal (ARCHITECTURE §7.3).
"""

from __future__ import annotations

import numpy as np

from satood.data import WindowDataset
from satood.models.base import Detector, check_train_nominal, nominal_training_features
from satood.models.features import window_features

# Eğitimde sabit kalan öznitelik (ör. fsw.mode, pl.state bayrakları) için std tabanı, normalize birimde: 1e-12 olsaydı
# en ufak sayısal değişim on binlerce σ olur ve skoru tek başına tavana iterdi.
FEATURE_SD_FLOOR = 1e-3


class LimitCheck(Detector):
    """Statik limit kontrolü, noktasal: pencerenin son örneği (t anı). Sınırlar train-nominal min/max ± margin ×
    nominal açıklık; skor = kanallar üzerinde en büyük taşma (normalize birim), sınır içinde 0."""

    name = "limit"

    def __init__(self, margin: float = 0.1):
        self.margin = margin
        self.lo: np.ndarray | None = None
        self.hi: np.ndarray | None = None

    def fit(self, train: WindowDataset) -> LimitCheck:
        check_train_nominal(train)
        # Pencere son örnekleri = her koşunun ilk geçerli bitişten sonraki satırları (kopyasız, stride'dan bağımsız)
        rows = [run.x[run.first_end :] for run in train.runs]
        lo = np.min([r.min(axis=0) for r in rows if len(r)], axis=0).astype(np.float64)
        hi = np.max([r.max(axis=0) for r in rows if len(r)], axis=0).astype(np.float64)
        pad = self.margin * (hi - lo)
        self.lo, self.hi = lo - pad, hi + pad
        return self

    def score(self, x: np.ndarray) -> np.ndarray:
        if self.lo is None:
            raise RuntimeError("önce fit")
        now = np.asarray(x, dtype=np.float64)[:, -1, :]
        excess = np.maximum(now - self.hi, self.lo - now)
        return np.maximum(excess, 0.0).max(axis=1)


class IsolationForestDetector(Detector):
    """Isolation Forest (Liu vd. 2008) pencere öznitelikleri üzerinde; skor = −score_samples."""

    name = "iforest"

    def __init__(self, n_estimators: int = 200, max_samples: int = 256, max_train: int = 50000, seed: int = 0):
        self.n_estimators, self.max_samples, self.max_train, self.seed = n_estimators, max_samples, max_train, seed
        self.model = None

    def fit(self, train: WindowDataset) -> IsolationForestDetector:
        from sklearn.ensemble import IsolationForest

        # Her ağaç zaten max_samples (256) örnek çeker; havuzu max_train ile sınırlamak belleği korur, etkisi küçük.
        feats = nominal_training_features(train, window_features, self.max_train, self.seed)
        self.model = IsolationForest(n_estimators=self.n_estimators, max_samples=min(self.max_samples, len(feats)),
                                     random_state=self.seed).fit(feats)
        return self

    def score(self, x: np.ndarray) -> np.ndarray:
        if self.model is None:
            raise RuntimeError("önce fit")
        return -self.model.score_samples(window_features(x))


class OneClassSVMDetector(Detector):
    """One-Class SVM (Schölkopf vd. 2001), RBF, standartlaştırılmış öznitelikler; eğitim en çok `max_train` pencere
    (tohumlu alt örnek — çekirdek yöntemi O(n²)). Skor = −decision_function."""

    name = "ocsvm"

    def __init__(self, nu: float = 0.01, gamma: str | float = "scale", max_train: int = 5000, seed: int = 0):
        self.nu, self.gamma, self.max_train, self.seed = nu, gamma, max_train, seed
        self.model = None
        self.mu: np.ndarray | None = None
        self.sd: np.ndarray | None = None
        self.n_train = 0

    def fit(self, train: WindowDataset) -> OneClassSVMDetector:
        from sklearn.svm import OneClassSVM

        feats = nominal_training_features(train, window_features, self.max_train, self.seed).astype(np.float64)
        self.mu = feats.mean(axis=0)
        self.sd = np.maximum(feats.std(axis=0), FEATURE_SD_FLOOR)
        self.n_train = len(feats)
        self.model = OneClassSVM(kernel="rbf", nu=self.nu, gamma=self.gamma).fit((feats - self.mu) / self.sd)
        return self

    def score(self, x: np.ndarray) -> np.ndarray:
        if self.model is None:
            raise RuntimeError("önce fit")
        feats = window_features(x).astype(np.float64)
        return -self.model.decision_function((feats - self.mu) / self.sd)
