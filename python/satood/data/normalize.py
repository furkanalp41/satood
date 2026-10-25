"""Train-nominal normalizasyonu (ML-03, sızıntı kuralı 2 — docs/ARCHITECTURE.md §7.2).

İstatistikler YALNIZ train-nominal koşulardan hesaplanır; faulty bir koşu verilirse hata.
Sürekli kanallar (sensor/state/cmd) z-score, ayrık bayraklar (flag) `range` ile [0, 1]'e ölçeklenir.
Std tabanı `max(std, sigma_ref)`: nominalde neredeyse sabit bir kanal küçük bir sapmada sahte dev sinyal üretmesin.
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
import pandas as pd

from satood.io import load_run
from satood.schema_gen import CHANNEL_NAMES, CHANNELS, SCHEMA_VERSION

STD_FLOOR = 1e-12  # sigma_ref = 0 olan sabit kanallar için son çare


def runs_hash(run_ids: list[str]) -> str:
    return hashlib.sha256("\n".join(sorted(run_ids)).encode()).hexdigest()[:16]


def _nominal_ids_from_index(root: Path) -> set[str] | None:
    path = Path(root) / "index.parquet"
    if not path.exists():
        return None
    idx = pd.read_parquet(path, columns=["run_id", "kind"])
    return set(idx.loc[idx["kind"] == "nominal", "run_id"])


@dataclass
class Normalizer:
    """`x_norm = (x - offset) / scale`, kanal başına; CHANNEL_NAMES sırasında."""

    offset: np.ndarray
    scale: np.ndarray
    meta: dict = field(default_factory=dict)

    @classmethod
    def fit(cls, root: Path, run_ids: list[str]) -> Normalizer:
        if not run_ids:
            raise ValueError("normalizasyon için en az bir train-nominal koşu gerekli")
        nominal = _nominal_ids_from_index(root)
        n = 0
        total = np.zeros(len(CHANNEL_NAMES))
        total_sq = np.zeros(len(CHANNEL_NAMES))
        for rid in sorted(run_ids):
            if nominal is not None and rid not in nominal:
                raise ValueError(f"{rid}: index'e göre nominal değil — istatistikler yalnız train-nominal'den (§7.2)")
            run = load_run(Path(root) / "runs" / rid)
            if (run.labels["fault_active"] != 0).any():
                raise ValueError(f"{rid}: arıza etiketi var — istatistikler yalnız train-nominal'den (§7.2)")
            x = run.telemetry[CHANNEL_NAMES].to_numpy(np.float64)
            total += x.sum(axis=0)
            total_sq += (x * x).sum(axis=0)
            n += len(x)
        mean = total / n
        std = np.sqrt(np.maximum(total_sq / n - mean * mean, 0.0))

        offset = np.empty(len(CHANNELS))
        scale = np.empty(len(CHANNELS))
        for j, ch in enumerate(CHANNELS):
            if ch["kind"] == "flag":
                lo, hi = ch["range"]
                offset[j], scale[j] = lo, hi - lo
            else:
                offset[j], scale[j] = mean[j], max(std[j], ch["sigma_ref"], STD_FLOOR)
        meta = {"schema_version": SCHEMA_VERSION, "n_runs": len(run_ids), "n_samples": int(n),
                "runs_hash": runs_hash(run_ids), "channels": CHANNEL_NAMES}
        return cls(offset=offset, scale=scale, meta=meta)

    def transform(self, telemetry: pd.DataFrame | np.ndarray) -> np.ndarray:
        """Telemetri (t + kanallar ya da yalnız kanallar) → normalize float32 dizi [n, 50]."""
        if isinstance(telemetry, pd.DataFrame):
            x = telemetry[CHANNEL_NAMES].to_numpy(np.float64)
        else:
            x = np.asarray(telemetry, dtype=np.float64)
        return ((x - self.offset) / self.scale).astype(np.float32)

    def save(self, path: Path) -> None:
        body = {"offset": self.offset.tolist(), "scale": self.scale.tolist(), "meta": self.meta}
        Path(path).write_text(json.dumps(body, indent=2))

    @classmethod
    def load(cls, path: Path) -> Normalizer:
        body = json.loads(Path(path).read_text())
        if body["meta"].get("channels") != CHANNEL_NAMES:
            raise ValueError("normalizasyon dosyası farklı bir kanal şemasına ait")
        return cls(offset=np.array(body["offset"]), scale=np.array(body["scale"]), meta=body["meta"])
