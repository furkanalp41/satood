"""Sonu-hizalı pencereleme (ML-03 — docs/ARCHITECTURE.md §7.1, EVALUATION_PROTOCOL §1).

`t_end` anında biten pencere yalnız `[t_end - L + 1, t_end]` satırlarını içerir (gelecek yok); skor ve etiket
`t_end`'e aittir. Pencereler ısınma örneği içermez: ilk bitiş `t_end = warmup_s + L - 1` (EVALUATION_PROTOCOL §1).
Pencereler kopyalanmaz: koşu başına normalize dizi tutulur, pencere bir dilim görünümüdür (view).
Model girdisinde yalnız telemetri kanalları vardır; etiket sütunları kanal olarak seçilemez (kural 4).
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import NamedTuple

import numpy as np
import pandas as pd

from satood.data.normalize import DEFAULT_WARMUP_S, Normalizer, check_regular_1hz
from satood.io import load_run
from satood.schema_gen import CHANNEL_INDEX, CHANNEL_NAMES, LABEL_COLUMNS

DEFAULT_L = 128


class Window(NamedTuple):
    x: np.ndarray  # [L, C] float32 (görünüm)
    y_active: int  # fault_active(t_end)
    y_family: int  # fault_family(t_end); 0 = nominal
    run_id: str
    t_end: float


@dataclass
class _Run:
    run_id: str
    x: np.ndarray  # [n, C] float32, normalize
    t: np.ndarray  # [n]
    active: np.ndarray  # [n] int8
    family: np.ndarray  # [n] int16
    first_end: int  # ilk geçerli pencere bitiş indeksi


def check_disjoint(**sets: list[str]) -> None:
    """Kural 1: aynı koşu iki kümede bulunamaz (ör. check_disjoint(train=a, val=b, test=c))."""
    seen: dict[str, str] = {}
    for name, ids in sets.items():
        for rid in ids:
            if rid in seen and seen[rid] != name:
                raise ValueError(f"{rid} hem '{seen[rid]}' hem '{name}' kümesinde — koşu-seviyesi sızıntı (§7.2)")
            seen[rid] = name


def select_channels(channels: list[str] | None) -> np.ndarray:
    if channels is None:
        return np.arange(len(CHANNEL_NAMES))
    for c in channels:
        if c in LABEL_COLUMNS or c == "t":
            raise ValueError(f"'{c}' model girdisi olamaz — etiket/zaman sütunu (§7.2 kural 4)")
        if c not in CHANNEL_INDEX:
            raise ValueError(f"bilinmeyen kanal: {c}")
    return np.array([CHANNEL_INDEX[c] for c in channels])


class WindowDataset:
    """Koşu listesi → sonu-hizalı pencereler. `stride` eğitimde 8, testte 1 (ARCHITECTURE §7.1)."""

    def __init__(self, root: Path, run_ids: list[str], normalizer: Normalizer, L: int = DEFAULT_L,
                 stride: int = 8, warmup_s: float = DEFAULT_WARMUP_S, channels: list[str] | None = None):
        if L < 1 or stride < 1:
            raise ValueError("L ve stride pozitif olmalı")
        if len(set(run_ids)) != len(run_ids):
            raise ValueError("koşu listesinde tekrar var")
        self.L, self.stride, self.warmup_s = L, stride, warmup_s
        self.channel_idx = select_channels(channels)
        self.channels = [CHANNEL_NAMES[j] for j in self.channel_idx]
        self.normalizer_meta = dict(normalizer.meta)  # model checkpoint'leri hangi istatistiklerle eğitildiğini saklar
        self.runs: list[_Run] = []
        run_of, end_of = [], []
        for rid in run_ids:
            data = load_run(Path(root) / "runs" / rid)
            x = np.ascontiguousarray(normalizer.transform(data.telemetry)[:, self.channel_idx])
            t = data.telemetry["t"].to_numpy(np.float64)
            check_regular_1hz(rid, t)
            # pencerenin İLK satırı ısınma sonrası olmalı: t[e - L + 1] ≥ warmup_s
            valid = np.flatnonzero(t >= warmup_s) + (L - 1)
            first = int(valid[0]) if len(valid) and valid[0] < len(t) else len(t)
            run = _Run(rid, x, t, data.labels["fault_active"].to_numpy(np.int8),
                       data.labels["fault_family"].to_numpy(np.int16), first)
            ends = np.arange(first, len(t), stride)
            run_of.append(np.full(len(ends), len(self.runs), dtype=np.int32))
            end_of.append(ends.astype(np.int64))
            self.runs.append(run)
        self._run_of = np.concatenate(run_of) if run_of else np.zeros(0, np.int32)
        self._end_of = np.concatenate(end_of) if end_of else np.zeros(0, np.int64)

    def __len__(self) -> int:
        return len(self._end_of)

    def run_indices(self, run_ids: list[str]) -> np.ndarray:
        """Verilen koşuların pencere indeksleri (koşu düzeyinde alt küme; ör. iç doğrulama ayrımı)."""
        wanted = [k for k, r in enumerate(self.runs) if r.run_id in set(run_ids)]
        return np.flatnonzero(np.isin(self._run_of, wanted))

    def __getitem__(self, i: int) -> Window:
        run = self.runs[self._run_of[i]]
        e = int(self._end_of[i])
        return Window(run.x[e - self.L + 1 : e + 1], int(run.active[e]), int(run.family[e]), run.run_id,
                      float(run.t[e]))

    def labels(self) -> np.ndarray:
        """Her pencerenin bitiş anındaki `fault_active` değeri [N] (pencere kopyalamadan)."""
        out = np.zeros(len(self), dtype=np.int8)
        for k, run in enumerate(self.runs):
            sel = self._run_of == k
            out[sel] = run.active[self._end_of[sel]]
        return out

    def window_targets(self) -> tuple[np.ndarray, np.ndarray]:
        """Denetimli eğitim için (kopyasız): `fault_family(t_end)` [N] ve pencere içindeki arızalı satır sayısı [N].

        İkincisi "kuyruk" pencerelerini bulur: t_end nominal ama pencere arıza imzası taşıyor (T44 karar 2)."""
        family = np.zeros(len(self), dtype=np.int16)
        n_active = np.zeros(len(self), dtype=np.int32)
        for k, run in enumerate(self.runs):
            sel = self._run_of == k
            ends = self._end_of[sel]
            cs = np.concatenate([[0], np.cumsum(run.active, dtype=np.int64)])
            family[sel] = run.family[ends]
            n_active[sel] = cs[ends + 1] - cs[ends + 1 - self.L]
        return family, n_active

    def iter_run(self, run_id: str) -> tuple[np.ndarray, pd.DataFrame]:
        """Bir koşunun stride-1 pencereleri (test/skorlama): görünüm [m, L, C] + her pencerenin t_end/etiketleri."""
        run = next((r for r in self.runs if r.run_id == run_id), None)
        if run is None:
            raise KeyError(f"{run_id}: bu veri kümesinde yok")
        ends = np.arange(run.first_end, len(run.t))
        meta = pd.DataFrame({"t_end": run.t[ends], "y_active": run.active[ends], "y_family": run.family[ends]})
        if len(ends) == 0:  # koşu ısınma + L'den kısa: pencere yok
            return np.zeros((0, self.L, len(self.channels)), np.float32), meta
        view = np.lib.stride_tricks.sliding_window_view(run.x, self.L, axis=0).transpose(0, 2, 1)
        return view[run.first_end - self.L + 1 :], meta  # dilim → görünüm (fancy index kopyalardı)

    def arrays(self) -> tuple[np.ndarray, np.ndarray, pd.DataFrame]:
        """Küçük kümeler için toplu KOPYA: X [N, L, C], y_active [N], meta (run_id, t_end, y_family)."""
        x = np.stack([self[i].x for i in range(len(self))]) if len(self) else np.zeros((0, self.L, len(self.channels)))
        y = np.array([self.runs[r].active[e] for r, e in zip(self._run_of, self._end_of, strict=True)], np.int8)
        meta = pd.DataFrame({
            "run_id": [self.runs[r].run_id for r in self._run_of],
            "t_end": [self.runs[r].t[e] for r, e in zip(self._run_of, self._end_of, strict=True)],
            "y_family": [self.runs[r].family[e] for r, e in zip(self._run_of, self._end_of, strict=True)],
        })
        return x.astype(np.float32, copy=False), y, meta
