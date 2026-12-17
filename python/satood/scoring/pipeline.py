"""Skor → alarm hattı (T45): `score_run` çıktısını (T41 `Detector`) T46'nın `RunEval` girdisine çevirir.

    pipe = AlarmPipeline().fit([det.score_run(val, r) for r in val_nominal_runs])
    runs = [pipe.apply(det.score_run(test, r)) for r in test_runs]
    evaluate_runs(runs)

Sızıntı (ARCHITECTURE §7.2 kural 2): eşik yalnız **val-nominal** koşulardan; `fit` arıza etiketi taşıyan koşuyu
reddeder ve kullandığı koşuları `fit_runs`'ta saklar (deney koşucusu test kümesiyle kesişmediğini sınar, T47).
Denetim skor tablosunun satırlarıyla sınırlıdır (t_end ≥ ısınma + L − 1): arızası yalnız ısınmada ya da ilk L
saniyede olan bir koşu buradan görünmez. Koşu düzeyindeki güvence bölmeden gelir (val-nominal listesi, T32); T41'in
`check_train_nominal`'ı gibi bütün koşuya bakan denetim deney koşucusunun işidir (T47).
"""

from __future__ import annotations

from collections.abc import Iterable
from dataclasses import asdict, dataclass

import numpy as np
import pandas as pd

from satood.metrics import RunEval
from satood.scoring.persistence import persistence_filter, smooth_scores
from satood.scoring.threshold import ThresholdFit, fit_threshold

REQUIRED = ("run_id", "t_end", "score", "y_active")


@dataclass(frozen=True)
class AlarmConfig:
    target_far_per_day: float = 1.0  # val-nominal hedef: 1 alarm / 24 saat (ARCHITECTURE §7.4)
    persistence_s: int = 5           # k ardışık saniye (EVALUATION_PROTOCOL §2)
    smooth_s: int = 1                # nedensel kayan ortalama penceresi; 1 = kapalı (T47'de aranabilir)


def _check(frame: pd.DataFrame) -> str:
    missing = [c for c in REQUIRED if c not in frame.columns]
    if missing:
        raise ValueError(f"skor tablosunda eksik sütun: {missing} (Detector.score_run çıktısı bekleniyor)")
    ids = frame["run_id"].unique()
    if len(ids) != 1:
        raise ValueError(f"skor tablosu tek bir koşu içermeli, {len(ids)} koşu var")
    t = frame["t_end"].to_numpy(np.float64)
    if len(t) > 1 and not np.allclose(np.diff(t), 1.0, atol=1e-6):
        raise ValueError(f"{ids[0]}: skorlar 1 Hz ve kesintisiz olmalı (kalıcılık saniye sayar)")
    return str(ids[0])


class AlarmPipeline:
    """Yumuşatma → eşik → kalıcılık. `fit` eşiği val-nominal skorlardan ayarlar; `apply` koşuyu `RunEval`'e çevirir."""

    def __init__(self, config: AlarmConfig | None = None, **overrides):
        self.config = AlarmConfig(**{**asdict(config or AlarmConfig()), **overrides})
        if self.config.persistence_s < 1 or self.config.smooth_s < 1:
            raise ValueError("persistence_s ve smooth_s ≥ 1 olmalı")
        self.threshold: ThresholdFit | None = None
        self.fit_runs: list[str] = []

    def fit(self, nominal_frames: Iterable[pd.DataFrame]) -> AlarmPipeline:
        scores, ids = [], []
        for frame in nominal_frames:
            rid = _check(frame)
            if frame["y_active"].to_numpy().any():
                raise ValueError(f"{rid}: eşik yalnız val-nominal koşulardan ayarlanır, bu koşuda arıza etiketi var")
            ids.append(rid)
            scores.append(smooth_scores(frame["score"].to_numpy(np.float64), self.config.smooth_s))
        if len(set(ids)) != len(ids):
            raise ValueError("aynı koşu eşik ayarına iki kez verilmiş")
        self.threshold = fit_threshold(scores, self.config.target_far_per_day, self.config.persistence_s)
        self.fit_runs = sorted(ids)
        return self

    def alarm(self, score: np.ndarray) -> np.ndarray:
        """Bir koşunun 1 Hz skor dizisi → alarm dizisi (bool)."""
        if self.threshold is None:
            raise RuntimeError("önce fit (ya da from_dict)")
        smooth = smooth_scores(score, self.config.smooth_s)
        return persistence_filter(smooth > self.threshold.tau, self.config.persistence_s)

    def apply(self, frame: pd.DataFrame) -> RunEval:
        """Skor tablosu → `RunEval`. Yalnız skoru olan saniyeler yer alır (ısınma ve ilk L saniye T40'ta dışarıda
        kalır), bu yüzden hepsi `valid`. `score` alanı eşiğin karşılaştırdığı (yumuşatılmış) skordur."""
        rid = _check(frame)
        score = frame["score"].to_numpy(np.float64)
        return RunEval(rid, frame["t_end"].to_numpy(np.float64), frame["y_active"].to_numpy(),
                       smooth_scores(score, self.config.smooth_s), self.alarm(score), np.ones(len(frame), dtype=bool))

    def to_dict(self) -> dict:
        """Sonuç kaydı için (T47): ayarlar, eşik ve eşiğin ayarlandığı koşular. JSON'a yazılabilir."""
        return {"config": asdict(self.config),
                "threshold": asdict(self.threshold) if self.threshold is not None else None,
                "fit_runs": list(self.fit_runs)}

    @classmethod
    def from_dict(cls, d: dict) -> AlarmPipeline:
        pipe = cls(AlarmConfig(**d["config"]))
        pipe.threshold = ThresholdFit(**d["threshold"]) if d.get("threshold") else None
        pipe.fit_runs = list(d.get("fit_runs", []))
        return pipe
