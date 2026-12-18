"""Koşu-seviyesi veri kümesi düzeni (docs/ARCHITECTURE.md §6).

    <root>/runs/run_00042/{params.json, telemetry.parquet, labels.parquet, events.json}
    <root>/index.parquet
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass
from pathlib import Path

import pandas as pd

from satood.schema_gen import CHANNEL_NAMES, LABEL_COLUMNS, LABEL_DTYPES


@dataclass
class RunData:
    run_id: str
    telemetry: pd.DataFrame  # sütunlar: t + CHANNEL_NAMES
    labels: pd.DataFrame  # sütunlar: t + LABEL_COLUMNS
    events: list[dict]
    params: dict


def validate(run: RunData) -> None:
    if list(run.telemetry.columns) != ["t", *CHANNEL_NAMES]:
        raise ValueError(f"{run.run_id}: telemetry sütunları şemayla uyuşmuyor")
    if list(run.labels.columns) != ["t", *LABEL_COLUMNS]:
        raise ValueError(f"{run.run_id}: labels sütunları şemayla uyuşmuyor")
    if not run.telemetry["t"].equals(run.labels["t"]):
        raise ValueError(f"{run.run_id}: telemetry ve labels zaman ekseni farklı")


def write_run(root: Path, run: RunData) -> Path:
    """Atomik yazım: önce geçici dizin, sonra rename (yarıda kalan koşu görünmez — ADR-003)."""
    validate(run)
    final = Path(root) / "runs" / run.run_id
    tmp = final.with_name(final.name + ".tmp")
    tmp.mkdir(parents=True, exist_ok=True)
    tel = run.telemetry.astype({c: "float32" for c in CHANNEL_NAMES})
    lab = run.labels.astype(LABEL_DTYPES)
    # BYTE_STREAM_SPLIT: float32'nin 4 baytını ayrı akışlara dizer; üs/yüksek baytlar komşu satırlarda neredeyse
    # aynı olduğu için zstd onları iyi sıkıştırır. Kayıpsız; 11 400 s'lik koşuda 2,6 → 1,6 MB (DATA_PIPELINE.md).
    tel.to_parquet(tmp / "telemetry.parquet", compression="zstd", index=False,
                   use_byte_stream_split=CHANNEL_NAMES, use_dictionary=False)
    lab.to_parquet(tmp / "labels.parquet", compression="zstd", index=False)
    (tmp / "events.json").write_text(json.dumps(run.events, indent=2))
    (tmp / "params.json").write_text(json.dumps(run.params, indent=2, sort_keys=True))
    if final.exists():
        raise FileExistsError(final)
    os.replace(tmp, final)
    return final


def load_run(path: Path) -> RunData:
    path = Path(path)
    run = RunData(
        run_id=path.name,
        telemetry=pd.read_parquet(path / "telemetry.parquet"),
        labels=pd.read_parquet(path / "labels.parquet"),
        events=json.loads((path / "events.json").read_text()),
        params=json.loads((path / "params.json").read_text()),
    )
    validate(run)
    return run


def write_index(root: Path, rows: list[dict], columns: list[str] | None = None) -> Path:
    """`columns` verilirse sütunlar o sırada ve satır yokken de yazılır (boş veri kümesi geçerli bir index'tir)."""
    out = Path(root) / "index.parquet"
    Path(root).mkdir(parents=True, exist_ok=True)
    pd.DataFrame(rows, columns=columns).sort_values("run_id").to_parquet(out, index=False)
    return out
