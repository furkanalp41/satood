"""GBDT öznitelik baz çizgisi (T44, ML-06): histogram tabanlı gradyan artırmalı karar ağaçları, çok sınıflı.

Girdi = T41 pencere öznitelikleri (`window_features`, kanal başına 6) + her kanalın son-adım değeri (t_end anı;
t_end'de başlayan bir arızayı pencere istatistikleri seyreltir). Etiketler, sınıf ağırlıkları, kuyruk ayıklama,
tabakalı koşu-düzeyi val ve kural 3 denetimi torch ağlarıyla ortak (`base.supervised_split`); skor yine log-oran.

Uygulama: scikit-learn `HistGradientBoostingClassifier` (LightGBM'den esinlenen histogram algoritması; ek yerel
bağımlılık yok — LightGBM macOS'ta `libomp` ister). Erken durdurma koşu-düzeyindeki val kümesiyle (`X_val`), iç rastgele
pencere bölmesiyle değil (o, aynı koşunun pencerelerini iki tarafa dağıtırdı — §7.2 kural 1). torch gerektirmez
(`classic` ek paketi).
"""

from __future__ import annotations

import json
import pickle
from pathlib import Path

import numpy as np

from satood.data import WindowDataset
from satood.models.base import (
    DEFAULT_BATCH,
    Detector,
    balanced_class_weights,
    check_dataset_identity,
    family_codes,
    log_odds_fault,
    supervised_split,
)
from satood.models.features import feature_names, window_features


def gbdt_features(x: np.ndarray) -> np.ndarray:
    """[N, L, C] → [N, 7·C]: `window_features` (6·C) + son-adım değerleri (C)."""
    x = np.asarray(x)
    return np.concatenate([window_features(x), x[:, -1, :].astype(np.float32)], axis=1)


def gbdt_feature_names(channels: list[str]) -> list[str]:
    return [*feature_names(channels), *(f"last:{c}" for c in channels)]


def _features(ds: WindowDataset, idx: np.ndarray, batch: int = DEFAULT_BATCH) -> np.ndarray:
    return np.concatenate([gbdt_features(np.stack([ds[int(i)].x for i in idx[k : k + batch]]))
                           for k in range(0, len(idx), batch)])


class GBDTClassifier(Detector):
    name = "gbdt"
    supervised = True

    def __init__(self, max_iter: int = 300, learning_rate: float = 0.1, max_leaf_nodes: int = 31,
                 n_iter_no_change: int = 10, max_train: int = 40000, max_val: int = 10000, val_fraction: float = 0.2,
                 class_weighting: str = "balanced", weight_clip: tuple[float, float] = (0.1, 10.0),
                 l2_regularization: float = 0.0, seed: int = 0):
        self.params = {"max_iter": max_iter, "learning_rate": learning_rate, "max_leaf_nodes": max_leaf_nodes,
                       "n_iter_no_change": n_iter_no_change, "max_train": max_train, "max_val": max_val,
                       "val_fraction": val_fraction, "class_weighting": class_weighting,
                       "weight_clip": tuple(weight_clip), "l2_regularization": l2_regularization, "seed": seed}
        self.model = None
        self.classes: np.ndarray | None = None
        self.class_weights: np.ndarray | None = None
        self.meta: dict = {}

    def fit(self, train: WindowDataset, val: WindowDataset | None = None, forbidden_families=()) -> GBDTClassifier:
        from sklearn.ensemble import HistGradientBoostingClassifier

        p = self.params
        sp = supervised_split(train, val, forbidden_families, p["val_fraction"], p["max_train"], p["max_val"],
                              p["seed"])
        self.classes = sp.classes
        self.class_weights = balanced_class_weights(sp.y_train, np.arange(len(sp.classes)), p["weight_clip"],
                                                    p["class_weighting"])
        self.model = HistGradientBoostingClassifier(
            max_iter=p["max_iter"], learning_rate=p["learning_rate"], max_leaf_nodes=p["max_leaf_nodes"],
            l2_regularization=p["l2_regularization"],
            early_stopping=True, n_iter_no_change=p["n_iter_no_change"], random_state=p["seed"])
        self.model.fit(_features(train, sp.train_idx), sp.y_train, sample_weight=self.class_weights[sp.y_train],
                       X_val=_features(sp.val_ds, sp.val_idx), y_val=sp.y_val,
                       sample_weight_val=self.class_weights[sp.y_val])
        self.meta = {"channels": list(train.channels), "window": train.L,
                     "normalizer_runs_hash": train.normalizer_meta.get("runs_hash"),
                     "train_runs": sp.train_runs, "val_runs": sp.val_runs,
                     "seen_families": [int(c) for c in sp.classes[1:]],
                     "forbidden_families": sorted(family_codes(forbidden_families)),
                     "n_train": int(len(sp.train_idx)), "n_iter": int(self.model.n_iter_)}
        return self

    def logits(self, x: np.ndarray) -> np.ndarray:
        """Ham skorlar [N, K] (sütun 0 = nominal). İkili durumda sklearn tek logit verir → [0, z]."""
        if self.model is None:
            raise RuntimeError("önce fit (ya da load)")
        raw = np.asarray(self.model.decision_function(gbdt_features(x)), dtype=np.float64)
        return np.stack([np.zeros_like(raw), raw], axis=1) if raw.ndim == 1 else raw

    def score(self, x: np.ndarray) -> np.ndarray:
        return log_odds_fault(self.logits(x))

    def diagnose(self, x: np.ndarray) -> np.ndarray:
        return self.classes[1 + self.logits(x)[:, 1:].argmax(axis=1)]

    def config_dict(self) -> dict:
        return {"name": self.name, **self.params}

    def save(self, path: Path) -> None:
        if self.model is None:
            raise RuntimeError("önce fit")
        with open(path, "wb") as f:
            pickle.dump({"config": json.dumps(self.config_dict()), "model": self.model,
                         "classes": self.classes.tolist(), "class_weights": self.class_weights.tolist(),
                         "meta": json.dumps(self.meta)}, f)

    @classmethod
    def load(cls, path: Path, dataset: WindowDataset | None = None) -> GBDTClassifier:
        """Yalnız kendi ürettiğimiz kayıtlar için (pickle güvenilmeyen dosyada kod çalıştırabilir)."""
        with open(path, "rb") as f:
            body = pickle.load(f)  # noqa: S301 - yerel, kendi kaydımız
        cfg = json.loads(body["config"])
        saved = cfg.pop("name")
        if saved != cls.name:
            raise ValueError(f"kayıt bir {saved} modeli, {cls.name} değil")
        det = cls(**cfg)
        det.meta = json.loads(body["meta"])
        check_dataset_identity(det.meta, dataset)
        det.model = body["model"]
        det.classes = np.asarray(body["classes"], dtype=np.int64)
        det.class_weights = np.asarray(body["class_weights"], dtype=np.float64)
        return det
