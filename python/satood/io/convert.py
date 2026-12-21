"""Ham koşu → veri kümesi dönüştürücü (T23, DS-03; ARCHITECTURE §6).

    raw/<run_id>/{params.json, log_telemetry.csv[.gz] | telemetry.csv[.gz], events.json}
        → <out>/runs/<run_id>/{params.json, telemetry.parquet, labels.parquet, events.json}
        → <out>/index.parquet, <out>/manifest.json, <out>/rejected.json

Dönüştürücü veri kümesinin kapı bekçisidir: şemaya, zaman eksenine, ham dizin sözleşmesine ya da etiket–olay–params
tutarlılığına uymayan koşu veri kümesine girmez; nedeniyle `rejected.json`'a yazılır. Hiçbir ham koşu dönüşümün
tamamını durduramaz. Ayrıntı: docs/notes/DATA_PIPELINE.md "Ham → veri kümesi".

    python -m satood.io.convert RAW_ROOT OUT_ROOT --version 1.0 [--jobs N] [--sim-commit SHA] ...
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pandas as pd

from satood.io.runs import RunData, write_index, write_run
from satood.schema_gen import (
    CHANNEL_INDEX,
    CHANNEL_NAMES,
    CHANNELS,
    COMPONENT_TARGETS,
    FAULT_FAMILIES,
    FAULT_TARGETS,
    FAULTS_VERSION,
    LABEL_COLUMNS,
    LABEL_DTYPES,
    SCHEMA_VERSION,
)

TRICK_CSV, HOST_CSV = "log_telemetry.csv", "telemetry.csv"  # Trick DR | satood_run --out --labels
CSV_NAMES = tuple(f"{n}{ext}" for n in (TRICK_CSV, HOST_CSV) for ext in ("", ".gz"))
TIME_COLUMNS = ("sys.exec.out.time", "time")
NO_FAULT = {"fault_active": 0, "fault_id": -1, "fault_family": 0, "fault_target": -1, "fault_severity": 0.0}
SIM_KEYS = ("sim_commit", "trick_version", "image_digest")
PROFILES = ("step", "ramp")
MAX_FAULTS_PER_RUN = 1  # v1 veri kümesi (FAULT_INJECTOR §2); index de bunu varsayar
SAFE_MODE = 2  # fsw.mode: 0=NOMINAL_SUN 1=IMAGING 2=SAFE (channels.yaml)
RUN_ID = re.compile(r"run_\d{5,}")
FLOAT32_MAX = float(np.finfo(np.float32).max)
_UNIT = re.compile(r"\s*\{[^}]*\}\s*$")  # Trick DR başlığı: "adcs.gyro_x {rad/s}"
INDEX_COLUMNS = ["run_id", "kind", "seed", "family", "target", "severity", "t_onset", "t_end", "profile",
                 "duration_s", "ltan_hours", "beta_deg", "schedule", "safe_entered", "source"]


class RawRunError(ValueError):
    """Ham koşu okunamıyor (eksik dosya, bozuk JSON/CSV)."""


@dataclass
class RawRun:
    run_id: str
    frame: pd.DataFrame  # t + CHANNEL_NAMES + LABEL_COLUMNS, CSV'de olduğu gibi (son satır dahil)
    events: list[dict]
    params: dict
    trick: bool = False  # Trick DR çıktısı mı (trick_version, image_digest zorunlu)


# ---------------------------------------------------------------- okuma


def read_raw_csv(path: Path) -> pd.DataFrame:
    """İki biçimi de okur (`.gz` sıkıştırılmışsa da): başlıktaki ` {birim}` atılır, zaman sütunu `t` olur."""
    try:
        df = pd.read_csv(path, skipinitialspace=True, dtype=np.float64)
    except (ValueError, OSError, EOFError, pd.errors.ParserError) as e:
        raise RawRunError(f"{path.name} okunamadı: {e}") from e
    cols = [_UNIT.sub("", str(c)).strip() for c in df.columns]
    if cols and cols[0] in TIME_COLUMNS:
        cols[0] = "t"
    df.columns = cols
    return df


def _read_json(path: Path, default=None):
    if not path.exists():
        if default is not None:
            return default
        raise RawRunError(f"{path.name} yok")
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (json.JSONDecodeError, UnicodeDecodeError) as e:
        raise RawRunError(f"{path.name} geçerli UTF-8 JSON değil: {e}") from e


def read_raw_run(raw_dir: Path) -> RawRun:
    raw_dir = Path(raw_dir)
    csvs = [raw_dir / n for n in CSV_NAMES if (raw_dir / n).exists()]
    if len(csvs) != 1:
        raise RawRunError(f"tam olarak bir telemetri CSV'si bekleniyor ({' | '.join(CSV_NAMES)}), bulunan: {len(csvs)}")
    params = _read_json(raw_dir / "params.json")
    events = _read_json(raw_dir / "events.json", default=[])  # nominal koşuda olay dosyası olmayabilir
    if not isinstance(params, dict) or not isinstance(events, list):
        raise RawRunError("params.json bir nesne, events.json bir liste olmalı")
    return RawRun(run_id=raw_dir.name, frame=read_raw_csv(csvs[0]), events=events, params=params,
                  trick=csvs[0].name.startswith(TRICK_CSV))


# ---------------------------------------------------------------- denetim


def _target_id(name) -> int | None:
    if not isinstance(name, str):
        return None
    if name in CHANNEL_INDEX:
        return CHANNEL_INDEX[name]
    return COMPONENT_TARGETS.get(name)


def _target_ok(family: str, target: str) -> bool:
    if family in FAULT_TARGETS:  # bileşen ailesi
        return target in FAULT_TARGETS[family]
    return target in CHANNEL_INDEX and CHANNELS[CHANNEL_INDEX[target]]["kind"] == "sensor"


def _num(x) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x)


def _int(x) -> bool:
    return isinstance(x, int) and not isinstance(x, bool)


def _text(x) -> bool:
    return isinstance(x, str) and bool(x.strip())


def _close(a: float, b: float) -> bool:
    return math.isclose(a, b, rel_tol=1e-6, abs_tol=1e-12)


def _check_params(run: RawRun) -> list[str]:
    """Ham dizin sözleşmesi (#89 incelemesi, T22 görev dosyasında kesinleşir)."""
    p, out = run.params, []
    if p.get("run_id") != run.run_id:
        out.append(f"params.run_id ({p.get('run_id')!r}) dizin adıyla ({run.run_id!r}) aynı değil")
    if not RUN_ID.fullmatch(run.run_id):
        out.append(f"koşu kimliği run_00042 biçiminde olmalı: {run.run_id!r}")
    if not _int(p.get("seed")):
        out.append("params.seed bir tam sayı olmalı")
    d = p.get("duration_s")
    if not (_num(d) and d > 0 and float(d).is_integer()):
        out.append(f"params.duration_s pozitif tam saniye olmalı, verilen: {d!r}")
    for key in ("ltan_hours", "beta_deg"):  # splits.yaml E5 ve index bunlara göre seçer
        if not _num(p.get(key)):
            out.append(f"params.{key} sonlu bir sayı olmalı, verilen: {p.get(key)!r}")
    if not _text(p.get("schedule")):
        out.append(f"params.schedule boş olmayan bir metin olmalı, verilen: {p.get('schedule')!r}")
    for key in SIM_KEYS if run.trick else SIM_KEYS[:1]:
        if not _text(p.get(key)):
            out.append(f"params.{key} zorunlu ({'Trick koşusu' if run.trick else 'her koşu'})")
    faults = p.get("faults")
    if not isinstance(faults, list):
        out.append("params.faults bir liste olmalı (nominal koşuda [])")
        return out
    for k, f in enumerate(faults):
        where = f"params.faults[{k}]"
        if not isinstance(f, dict):
            out.append(f"{where}: nesne değil")
            continue
        missing = [key for key in ("fault_id", "family", "target", "t_onset", "severity") if key not in f]
        if missing:
            out.append(f"{where}: eksik anahtar {missing} (fault_id her zaman açık yazılır)")
            continue
        if not all(_num(f.get(key, -1)) for key in ("t_onset", "t_end", "severity")):
            out.append(f"{where}: t_onset, t_end, severity sonlu sayı olmalı")
        if f.get("profile", "step") not in PROFILES:
            out.append(f"{where}: profile {f.get('profile')!r} ∉ {PROFILES}")
        if not isinstance(f.get("p", []), list) or not all(_num(x) for x in f.get("p", [])):
            out.append(f"{where}: p bir sayı listesi olmalı")
    return out


def _check_events(events: list, duration: float, max_faults: int | None) -> list[str]:
    out, seen = [], set()
    if max_faults is not None and len(events) > max_faults:
        out.append(f"{len(events)} arıza var; v1 veri kümesi koşu başına en çok {max_faults} arıza alır")
    for k, e in enumerate(events):
        where = f"events[{k}]"
        if not isinstance(e, dict):
            out.append(f"{where}: nesne değil")
            continue
        missing = [key for key in ("fault_id", "family", "target", "t_onset", "t_end", "severity") if key not in e]
        if missing:
            out.append(f"{where}: eksik anahtar {missing}")
            continue
        fam, tgt, fid = e["family"], e["target"], e["fault_id"]
        if not _int(fid) or not 0 <= fid <= np.iinfo(np.int16).max:  # etiket sütunu int16
            out.append(f"{where}: fault_id 0…32767 aralığında bir tam sayı olmalı, verilen: {fid!r}")
        elif fid in seen:
            out.append(f"{where}: fault_id {fid} yineleniyor")
        else:
            seen.add(fid)
        if not isinstance(fam, str) or fam not in FAULT_FAMILIES:
            out.append(f"{where}: bilinmeyen aile {fam!r}")
        elif not isinstance(tgt, str) or not _target_ok(fam, tgt):
            out.append(f"{where}: {fam!r} ailesine uygun olmayan hedef {tgt!r}")
        else:
            if "family_code" in e and e["family_code"] != FAULT_FAMILIES[fam]:
                out.append(f"{where}: family_code {e['family_code']} ≠ {FAULT_FAMILIES[fam]}")
            if "target_id" in e and e["target_id"] != _target_id(tgt):
                out.append(f"{where}: target_id {e['target_id']} ≠ {_target_id(tgt)}")
        if e.get("profile", "step") not in PROFILES:
            out.append(f"{where}: profile {e.get('profile')!r} ∉ {PROFILES}")
        if not isinstance(e.get("p", []), list) or not all(_num(x) for x in e.get("p", [])):
            out.append(f"{where}: p bir sayı listesi olmalı")
        if not all(_num(e[key]) for key in ("t_onset", "t_end", "severity")):
            out.append(f"{where}: t_onset, t_end, severity sonlu sayı olmalı")
            continue
        if abs(e["severity"]) > FLOAT32_MAX:  # etiket sütunu float32
            out.append(f"{where}: severity {e['severity']} float32'ye sığmıyor")
        if not 0 <= e["t_onset"] < e["t_end"] <= duration:
            out.append(f"{where}: 0 ≤ t_onset < t_end ≤ duration_s sağlanmıyor "
                       f"({e['t_onset']}, {e['t_end']}, {duration})")
    return out


def expected_events(faults: list[dict], duration: float) -> list[dict]:
    """Kampanyanın istediği arızalar (params.faults) → simülatörün yazması gereken olay listesi.

    FaultInjector::events_json kuralı: koşudan sonra başlayan arıza listeye girmez; `t_end < 0` ya da koşudan uzun
    `t_end` koşu sonuna kırpılır.
    """
    out = []
    for f in faults:
        if f["t_onset"] >= duration:
            continue
        t_end = f.get("t_end", -1)
        out.append({"fault_id": f["fault_id"], "family": f["family"], "target": f["target"],
                    "t_onset": float(f["t_onset"]),
                    "t_end": float(duration if t_end < 0 or t_end > duration else t_end),
                    "severity": float(f["severity"]), "profile": f.get("profile", "step"),
                    "p0": float((f.get("p") or [0.0])[0])})
    return out


def _check_params_vs_events(run: RawRun, duration: float) -> list[str]:
    want = {e["fault_id"]: e for e in expected_events(run.params["faults"], duration)}
    got = {e["fault_id"]: e for e in run.events}
    out = []
    for fid in sorted(set(want) | set(got), key=str):
        if fid not in got:
            out.append(f"params'taki arıza {fid} olay listesinde yok (simülatör reddetmiş olabilir)")
            continue
        if fid not in want:
            out.append(f"olay listesindeki arıza {fid} params'ta yok")
            continue
        w, g = want[fid], got[fid]
        g_p0 = float((g.get("p") or [0.0])[0])
        for key in ("family", "target", "profile"):
            if w[key] != g.get(key, "step" if key == "profile" else None):
                out.append(f"arıza {fid}: {key} params'ta {w[key]!r}, olayda {g.get(key)!r}")
        for key, gv in (("t_onset", g["t_onset"]), ("t_end", g["t_end"]), ("severity", g["severity"]), ("p0", g_p0)):
            if not _close(w[key], float(gv)):
                out.append(f"arıza {fid}: {key} params'ta {w[key]}, olayda {gv}")
    return out


def expected_labels(events: list[dict], t: np.ndarray) -> dict[str, np.ndarray]:
    """Olay listesinden etiket sütunları (FaultInjector::label kuralı).

    Aralık yarı açık [t_onset, t_end); aynı anda birden çok arıza etkinse en erken başlayan, eşitlikte listede önce
    gelen gösterilir. Etiketteki şiddet tam şiddettir (rampa profilinde de).
    """
    lab = {c: np.full(len(t), v, dtype=np.float64) for c, v in NO_FAULT.items()}
    best = np.full(len(t), np.inf)
    for e in events:
        m = (t >= e["t_onset"]) & (t < e["t_end"]) & (e["t_onset"] < best)
        best[m] = e["t_onset"]
        lab["fault_active"][m] = 1
        lab["fault_id"][m] = e["fault_id"]
        lab["fault_family"][m] = FAULT_FAMILIES[e["family"]]
        lab["fault_target"][m] = _target_id(e["target"])
        lab["fault_severity"][m] = e["severity"]
    return lab


def _check_labels(run: RawRun, frame: pd.DataFrame) -> list[str]:
    t = frame["t"].to_numpy()
    want = expected_labels(run.events, t)
    out = []
    for c in LABEL_COLUMNS:
        got = frame[c].to_numpy()
        if c == "fault_severity":
            bad = ~np.isclose(got, want[c], rtol=1e-6, atol=1e-12)
        else:
            bad = got != want[c]
        if bad.any():
            i = int(np.argmax(bad))
            out.append(f"etiket {c} olay listesiyle uyuşmuyor: {int(bad.sum())} satır, ilki t={t[i]:g} "
                       f"(CSV {got[i]:g}, olaylardan {want[c][i]:g})")
    return out


def check_run(run: RawRun, max_faults: int | None = MAX_FAULTS_PER_RUN) -> list[str]:
    """Ham koşunun sorunları; boş liste = geçerli. Denetimler docs/notes/DATA_PIPELINE.md "Ham → veri kümesi".

    `max_faults=None` yalnız çok arızalı simülatör çıktısını (sim/RUN_fault) sınamak için: v1 veri kümesine girmez.
    """
    problems = _check_params(run)
    cols = ["t", *CHANNEL_NAMES, *LABEL_COLUMNS]
    if list(run.frame.columns) != cols:
        missing = [c for c in cols if c not in run.frame.columns]
        extra = [c for c in run.frame.columns if c not in cols]
        problems.append(f"sütunlar şemayla uyuşmuyor (eksik {missing[:5]}, fazla {extra[:5]}"
                        f"{', sıra farklı' if not missing and not extra else ''})")
    if problems:  # bunlar olmadan aşağıdaki denetimler anlamsız
        return problems
    duration = float(run.params["duration_s"])
    t = run.frame["t"].to_numpy()
    n = len(t)
    # Sözleşme: simülatör t = 0 … duration_s yazar (duration_s + 1 satır);
    # veri kümesi [0, duration_s) (trim_to_duration).
    if n != int(duration) + 1 or not np.array_equal(t, np.arange(n, dtype=np.float64)):
        problems.append(f"zaman ekseni t = 0, 1, …, duration_s ({int(duration) + 1} satır) değil "
                        f"({n} satır, t ∈ [{t.min() if n else 'nan'}, {t.max() if n else 'nan'}])")
        return problems
    values = run.frame.to_numpy()
    if not np.isfinite(values).all():
        bad = run.frame.columns[~np.isfinite(values).all(axis=0)]
        problems.append(f"sonlu olmayan değer (NaN/inf) içeren sütunlar: {list(bad)[:5]}")
        return problems
    big = np.abs(run.frame[CHANNEL_NAMES].to_numpy()).max(axis=0) > FLOAT32_MAX
    if big.any():
        problems.append(f"float32'ye sığmayan kanallar: {[c for c, b in zip(CHANNEL_NAMES, big, strict=True) if b]}")
    problems += _check_events(run.events, duration, max_faults)
    if problems:
        return problems
    problems += _check_params_vs_events(run, duration)
    problems += _check_labels(run, trim_to_duration(run.frame, duration))
    return problems


def trim_to_duration(frame: pd.DataFrame, duration: float) -> pd.DataFrame:
    """Yalnız t < duration_s satırları. Simülatörün son satırı (t = duration_s) yarı açık aralığın dışındadır:
    açık uçlu arızayı hâlâ etkin gösterir, olay listesi ise t_end = duration_s'te kırpar. Mock da duration_s satır."""
    return frame.loc[frame["t"] < duration].reset_index(drop=True)


# ---------------------------------------------------------------- dönüştürme


def to_run_data(run: RawRun) -> RunData:
    frame = trim_to_duration(run.frame, float(run.params["duration_s"]))
    labels = frame[["t", *LABEL_COLUMNS]].astype(LABEL_DTYPES)  # aralıklar check_run'da sınandı (sarma yok)
    return RunData(run_id=run.run_id, telemetry=frame[["t", *CHANNEL_NAMES]], labels=labels,
                   events=run.events, params=run.params)


def convert_run(raw_dir: Path, out_root: Path) -> tuple[str, list[str]]:
    """Denetle, geçerliyse `write_run` ile atomik yaz. Dönen liste boşsa koşu veri kümesinde.

    Geçersiz koşu için hiçbir şey yazılmaz; beklenmeyen bir hata da (bozuk tür, ayrıştırma) dönüşümü durdurmaz,
    koşunun reddine dönüşür. Çıktıda zaten varsa yeniden yazılmaz (kaldığı yerden devam); ama ham `params.json`
    çıktıdakinden farklıysa (koşu yeniden üretilmiş) eski çıktı sessizce tutulmaz, koşu reddedilir.
    """
    raw_dir = Path(raw_dir)
    done = Path(out_root) / "runs" / raw_dir.name
    try:
        if done.exists():
            if _read_json(raw_dir / "params.json") != json.loads((done / "params.json").read_text()):
                return raw_dir.name, ["çıktıdaki koşu farklı bir params.json ile üretilmiş; ham koşu yeniden "
                                      "üretildiyse çıktıdaki dizini silip yeniden dönüştürün"]
            return raw_dir.name, []
        run = read_raw_run(raw_dir)
        problems = check_run(run)
        if not problems:
            write_run(out_root, to_run_data(run))
    except RawRunError as e:
        return raw_dir.name, [str(e)]
    except Exception as e:  # noqa: BLE001 — tek bozuk koşu 2 700 koşuluk dönüşümü durdurmasın
        return raw_dir.name, [f"beklenmeyen hata: {type(e).__name__}: {e}"]
    return run.run_id, problems


def _convert_one(args: tuple[Path, Path]) -> tuple[str, list[str]]:
    return convert_run(*args)


def raw_run_dirs(raw_root: Path) -> list[Path]:
    """Ham kökteki koşu dizinleri: gizli girdiler (.DS_Store) ve dosyalar sayılmaz."""
    return sorted(p for p in Path(raw_root).iterdir() if p.is_dir() and not p.name.startswith("."))


def convert_all(raw_root: Path, out_root: Path, jobs: int = 1) -> dict[str, list[str]]:
    """Bütün ham koşuları dönüştürür. Dönen sözlük bu çağrının reddettikleri ({run_id: [neden, ...]}).

    `rejected.json` partiler arasında birikir: bu çağrıda reddedilen eklenir/güncellenir, kabul edilen çıkarılır;
    önceki partilerin retleri korunur (T22 "koştur → dönüştür → hamı sil" partileriyle çalışır).
    """
    out_root = Path(out_root)
    work = [(d, out_root) for d in raw_run_dirs(raw_root)]
    out_root.mkdir(parents=True, exist_ok=True)
    if jobs > 1 and len(work) > 1:
        with ProcessPoolExecutor(max_workers=jobs) as pool:
            results = list(pool.map(_convert_one, work, chunksize=4))
    else:
        results = [_convert_one(w) for w in work]
    path = out_root / "rejected.json"
    rejected_all = json.loads(path.read_text()) if path.exists() else {}
    for rid, probs in results:
        if probs:
            rejected_all[rid] = probs
        else:
            rejected_all.pop(rid, None)
    path.write_text(json.dumps(dict(sorted(rejected_all.items())), indent=2, ensure_ascii=False) + "\n")
    return {rid: probs for rid, probs in sorted(results) if probs}


# ---------------------------------------------------------------- index


def index_row(run_dir: Path) -> dict:
    """Bir veri kümesi koşusunun index satırı. Arıza alanları olaydan (simülatörün gerçekten uyguladığı);
    `safe_entered` telemetriden türetilir (fsw.mode == SAFE), params'taki bir iddiadan değil."""
    params = json.loads((run_dir / "params.json").read_text())
    events = json.loads((run_dir / "events.json").read_text())
    if len(events) > MAX_FAULTS_PER_RUN:
        raise ValueError(f"{run_dir.name}: {len(events)} arıza var; v1 index'i koşu başına tek arıza varsayar")
    e = events[0] if events else None
    mode = pd.read_parquet(run_dir / "telemetry.parquet", columns=["fsw.mode"])["fsw.mode"]
    return {
        "run_id": run_dir.name, "kind": "faulty" if e else "nominal", "seed": int(params["seed"]),
        "family": e["family"] if e else "", "target": e["target"] if e else "",
        "severity": float(e["severity"]) if e else 0.0,
        "t_onset": float(e["t_onset"]) if e else -1.0, "t_end": float(e["t_end"]) if e else -1.0,
        # profile yalnız bileşen ailelerinde anlamlı (FaultSpec alanı); sensör ailelerinde boş
        "profile": e.get("profile", "step") if e and e["family"] in FAULT_TARGETS else "",
        "duration_s": int(params["duration_s"]), "ltan_hours": float(params["ltan_hours"]),
        "beta_deg": float(params["beta_deg"]), "schedule": str(params["schedule"]),
        "safe_entered": bool((mode == SAFE_MODE).any()),
        "source": str(params.get("source", "sim")),
    }


def dataset_run_dirs(out_root: Path) -> list[Path]:
    """Veri kümesindeki koşular: `runs/` altındaki dizinler; yarıda kalmış `.tmp` yazımları (ADR-003) ve gizli
    girdiler sayılmaz. `runs/` yoksa (hiçbir koşu kabul edilmediyse) boş."""
    runs = Path(out_root) / "runs"
    if not runs.is_dir():
        return []
    return sorted(p for p in runs.iterdir() if p.is_dir() and RUN_ID.fullmatch(p.name))


def build_index(out_root: Path) -> Path:
    return write_index(out_root, [index_row(d) for d in dataset_run_dirs(out_root)], columns=INDEX_COLUMNS)


# ---------------------------------------------------------------- manifest


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def schema_sha256() -> str:
    """Kanal ve arıza tablolarının (channels.yaml + faults.yaml'dan üretilmiş) özeti: depo yolundan bağımsız."""
    tables = {"channels": CHANNELS, "label_dtypes": LABEL_DTYPES, "families": FAULT_FAMILIES,
              "components": COMPONENT_TARGETS, "targets": FAULT_TARGETS}
    return hashlib.sha256(json.dumps(tables, sort_keys=True, default=list).encode()).hexdigest()


def _dataset_files(root: Path) -> list[Path]:
    keep = {d.name for d in dataset_run_dirs(root)}
    out = []
    for p in sorted(root.rglob("*")):
        rel = p.relative_to(root).parts
        if not p.is_file() or p.name == "manifest.json":
            continue
        if rel[0] == "runs" and (len(rel) < 3 or rel[1] not in keep):  # .tmp ve başıboş girdiler veri kümesi değil
            continue
        out.append(p)
    return out


def _files_digest(files: dict[str, str]) -> str:
    return hashlib.sha256("".join(f"{h}  {p}\n" for p, h in sorted(files.items())).encode()).hexdigest()


def _sim_info(params_list: list[dict], given: dict[str, str | None]) -> dict:
    """sim_commit / trick_version / image_digest: bütün koşularda aynı olmalı. CLI'dan verilen değer params'ı
    ezmez, onunla çelişirse hata; anahtar koşuların bir kısmında varsa da hata (manifest hepsi için iddia ederdi)."""
    out = {}
    for key in SIM_KEYS:
        values = {p.get(key) for p in params_list}
        present = values - {None, ""}
        if len(present) > 1:
            raise ValueError(f"koşular farklı {key} değerleriyle üretilmiş: {sorted(present)[:3]} — "
                             "tek veri kümesi olamaz")
        if present and len(values) > 1:
            raise ValueError(f"{key} koşuların yalnız bir kısmında var — manifest hepsi için iddia edemez")
        if present and given.get(key) and present != {given[key]}:
            raise ValueError(f"--{key.replace('_', '-')} {given[key]!r} koşulardaki {present.pop()!r} ile çelişiyor")
        out[key] = present.pop() if present else (given.get(key) or None)
    return out


def write_manifest(out_root: Path, version: str, sim: dict[str, str | None] | None = None) -> Path:
    """`manifest.json`: sürüm, şema, sim/Trick/imaj, kampanya, sayılar ve her dosyanın SHA-256'sı.
    Zaman damgası yok: aynı girdi → bit-aynı manifest (deterministik `dataset_sha256`)."""
    root = Path(out_root)
    index = pd.read_parquet(root / "index.parquet")
    params_list = [json.loads((root / "runs" / r / "params.json").read_text()) for r in index["run_id"]]
    campaigns = {json.dumps(p["campaign"], sort_keys=True) for p in params_list if "campaign" in p}
    files = {p.relative_to(root).as_posix(): sha256_file(p) for p in _dataset_files(root)}
    faulty = index[index["kind"] == "faulty"]
    manifest = {
        "version": str(version),
        "schema_version": SCHEMA_VERSION,
        "faults_version": FAULTS_VERSION,
        "schema_sha256": schema_sha256(),
        "channels": CHANNEL_NAMES,
        "label_columns": LABEL_COLUMNS,
        "sim": _sim_info(params_list, sim or {}),
        "campaign": [json.loads(c) for c in sorted(campaigns)],
        "counts": {"runs": len(index), "nominal": int((index["kind"] == "nominal").sum()), "faulty": len(faulty),
                   "by_family": dict(sorted(Counter(faulty["family"]).items()))},
        "files": files,
        "dataset_sha256": _files_digest(files),
    }
    out = root / "manifest.json"
    out.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n")
    return out


def verify_manifest(out_root: Path) -> list[str]:
    """Diskteki dosyaları yeniden hash'ler; boş liste = veri kümesi manifest'le bit-aynı."""
    root = Path(out_root)
    manifest = json.loads((root / "manifest.json").read_text())
    listed: dict[str, str] = manifest["files"]
    on_disk = {p.relative_to(root).as_posix() for p in _dataset_files(root)}
    out = [f"eksik: {p}" for p in sorted(set(listed) - on_disk)]
    out += [f"manifest'te olmayan dosya: {p}" for p in sorted(on_disk - set(listed))]
    out += [f"değişmiş: {p}" for p in sorted(set(listed) & on_disk) if sha256_file(root / p) != listed[p]]
    if _files_digest(listed) != manifest["dataset_sha256"]:
        out.append("dataset_sha256 dosya listesiyle uyuşmuyor (manifest elle değiştirilmiş)")
    return out


# ---------------------------------------------------------------- CLI


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("raw_root", type=Path)
    ap.add_argument("out_root", type=Path)
    ap.add_argument("--version", required=True, help="veri kümesi sürümü, ör. 1.0")
    ap.add_argument("--jobs", type=int, default=1)
    for key in SIM_KEYS:
        ap.add_argument(f"--{key.replace('_', '-')}", dest=key, help="params.json'da yoksa; varsa aynı olmalı")
    args = ap.parse_args(argv)
    rejected = convert_all(args.raw_root, args.out_root, jobs=args.jobs)
    build_index(args.out_root)
    write_manifest(args.out_root, args.version, {k: getattr(args, k) for k in SIM_KEYS})
    n = len(pd.read_parquet(args.out_root / "index.parquet"))
    print(f"{n} koşu veri kümesinde, bu çağrıda {len(rejected)} koşu reddedildi → {args.out_root}")
    for rid, probs in rejected.items():
        print(f"  {rid}: {probs[0]}" + (f" (+{len(probs) - 1})" if len(probs) > 1 else ""), file=sys.stderr)
    if n == 0:
        print("veri kümesinde hiç koşu yok (ham kök boş ya da hepsi reddedildi)", file=sys.stderr)
    return 1 if rejected or n == 0 else 0


if __name__ == "__main__":
    raise SystemExit(main())
