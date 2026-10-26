"""Olay ve alarm segmentleri (EVALUATION_PROTOCOL §2–§3).

Olay = bir koşuda maskelenmemiş ardışık `fault_active = 1` saniyeleri (Garg vd. 2022: "continuous set of anomalous
time-points"). Alarm segmenti = ardışık `alarm = 1` saniyeleri. Segmentler yarı açık `[başlangıç, bitiş)` indekslerdir.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np


def segments(mask: np.ndarray) -> np.ndarray:
    """Ardışık True blokları → `[k, 2]` dizi, satır = (başlangıç, bitiş) yarı açık indeks."""
    m = np.asarray(mask, dtype=bool)
    if m.size == 0:
        return np.zeros((0, 2), dtype=np.int64)
    edges = np.diff(np.concatenate(([0], m.astype(np.int8), [0])))
    return np.stack([np.flatnonzero(edges == 1), np.flatnonzero(edges == -1)], axis=1).astype(np.int64)


@dataclass
class RunEval:
    """Bir koşunun değerlendirme girdisi (1 Hz). `alarm` T45'in eşik + kalıcılık çıktısıdır."""

    run_id: str
    t: np.ndarray  # [n] s
    label: np.ndarray  # [n] fault_active (0/1)
    score: np.ndarray  # [n] anomali skoru (t anına atanmış)
    alarm: np.ndarray  # [n] 0/1
    valid: np.ndarray  # [n] bool: değerlendirmeye dahil (ısınma ve ilk L s dışı)

    def __post_init__(self) -> None:
        n = len(self.t)
        for name in ("label", "score", "alarm", "valid"):
            if len(getattr(self, name)) != n:
                raise ValueError(f"{self.run_id}: '{name}' uzunluğu t ile aynı değil")
        self.label = np.asarray(self.label).astype(bool)
        self.alarm = np.asarray(self.alarm).astype(bool)
        self.valid = np.asarray(self.valid).astype(bool)
        self.score = np.asarray(self.score, dtype=np.float64)
        self.t = np.asarray(self.t, dtype=np.float64)

    @property
    def events(self) -> np.ndarray:
        return segments(self.label & self.valid)

    @property
    def alarm_segments(self) -> np.ndarray:
        return segments(self.alarm & self.valid)

    @property
    def is_nominal(self) -> bool:
        return not self.label.any()
