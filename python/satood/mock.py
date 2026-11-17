"""Şemaya uygun SAHTE telemetri üreteci (T05).

Fizik DEĞİLDİR. Tek amacı ML/değerlendirme hattının (pencereleme, modeller, metrikler) simülatör
hazır olmadan geliştirilebilmesidir. Çıktı, gerçek veri kümesiyle aynı dizin düzeni ve şemadadır
(docs/ARCHITECTURE.md §6); simülatör hazır olduğunda yalnızca veri yolu değişir.

    python -m satood.mock --out data/mock --nominal 20 --faulty 60 --seed 0
"""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from satood.io import RunData, write_index, write_run
from satood.schema_gen import CHANNEL_INDEX, CHANNELS, FAULT_FAMILIES, LABEL_COLUMNS, SCALE_REFERENCE

ORBIT_PERIOD_S = 5677.0
ILLUM_COS_THRESHOLD = -0.426  # ~%64 güneşte (β≈0)
SENSOR_FAMILIES = ["bias", "drift", "stuck", "noise", "scale", "intermittent"]
SUN_DRIVEN_PREFIXES = ("eps.sa_", "adcs.sun_", "th.t_p", "th.t_m")
STREAM_SIGNAL, STREAM_FAULT = 1, 2


def _illumination(t: np.ndarray, phase: float) -> np.ndarray:
    return (np.cos(2 * np.pi * t / ORBIT_PERIOD_S + phase) > ILLUM_COS_THRESHOLD).astype(np.float64)


def _smooth(x: np.ndarray, tau_s: float) -> np.ndarray:
    """Birinci derece alçak geçiren (ısıl/elektriksel gecikmeyi taklit)."""
    a = 1.0 / tau_s
    y = np.empty_like(x)
    acc = x[0]
    for i, v in enumerate(x):
        acc += a * (v - acc)
        y[i] = acc
    return y


def nominal_signals(seed: int, duration_s: int) -> tuple[np.ndarray, np.ndarray]:
    rng = np.random.default_rng([seed, STREAM_SIGNAL])
    t = np.arange(duration_s, dtype=np.float64)
    phase = rng.uniform(0, 2 * np.pi)
    illum = _illumination(t, phase)
    data = np.zeros((duration_s, len(CHANNELS)))
    for j, ch in enumerate(CHANNELS):
        lo, hi = ch["range"]
        mid, amp = (lo + hi) / 2, (hi - lo) / 4
        if ch["kind"] == "flag":
            if ch["name"] == "adcs.sun_valid":
                data[:, j] = illum
            elif ch["name"] in ("fsw.mode", "pl.state"):
                imaging = (np.sin(2 * np.pi * t / (3 * ORBIT_PERIOD_S) + phase) > 0.9).astype(float)
                data[:, j] = imaging if ch["name"] == "fsw.mode" else 1 + imaging
            else:
                data[:, j] = (np.sin(2 * np.pi * t / ORBIT_PERIOD_S + rng.uniform(0, 6.3)) > 0.6).astype(float)
            continue
        harmonic = np.sin(2 * np.pi * t / ORBIT_PERIOD_S + phase + rng.uniform(-0.5, 0.5))
        if ch["name"].startswith(SUN_DRIVEN_PREFIXES):
            base = _smooth(illum, tau_s=400.0 if ch["name"].startswith("th.") else 5.0) * 2 - 1
        else:
            base = 0.6 * harmonic
        wander = np.cumsum(rng.normal(0, 1, duration_s))
        wander = 0.05 * wander / (np.abs(wander).max() + 1e-12)
        noise = rng.normal(0, ch["sigma_ref"], duration_s) if ch["kind"] == "sensor" else 0.0
        data[:, j] = np.clip(mid + amp * (base + wander), lo, hi) + noise
    return t, data


def apply_sensor_fault(data: np.ndarray, t: np.ndarray, fault: dict, seed: int) -> np.ndarray:
    """docs/ARCHITECTURE.md §5.2 formülleri; σ = kanal sigma_ref (ADR-005).

    Gerçek enjektörle (sim/models/faults, T20) aynı tanımlar: stuck başlangıç anındaki değeri tutar, scale
    kalibrasyon noktasına göre kazanç hatasıdır, intermittent ±s·σ spike'tır. Fark: gerçek enjektör arızayı FSW'den
    önce uygular ve arıza kapalı çevrimle başka kanallara yayılır; mock yalnız hedef kanalı değiştirir.
    """
    rng = np.random.default_rng([seed, STREAM_FAULT])
    out = data.copy()
    j = CHANNEL_INDEX[fault["target"]]
    sigma = CHANNELS[j]["sigma_ref"]
    m = (t >= fault["t_onset"]) & (t < fault["t_end"])
    y, s = out[m, j], fault["severity"]
    match fault["family"]:
        case "bias":
            y = y + s * sigma
        case "drift":
            y = y + s * sigma * (t[m] - fault["t_onset"]) / 600.0
        case "stuck":
            y = np.full_like(y, data[np.argmax(m), j])
        case "noise":
            y = y + s * sigma * rng.normal(0, 1, y.shape)
        case "scale":
            y = y + s * (y - SCALE_REFERENCE.get(fault["target"], 0.0))
        case "intermittent":
            hit = rng.random(y.shape) < fault.get("p", 0.02)
            y = np.where(hit, y + s * sigma * rng.choice([-1, 1], y.shape), y)
        case other:
            raise ValueError(f"mock yalnız sensör ailelerini destekler: {other}")
    out[m, j] = y
    return out


def generate_run(run_id: str, seed: int, duration_s: int = 11400, fault: dict | None = None) -> RunData:
    t, data = nominal_signals(seed, duration_s)
    labels = {c: np.zeros(duration_s) for c in LABEL_COLUMNS}
    labels["fault_id"][:] = -1
    labels["fault_target"][:] = -1
    events: list[dict] = []
    if fault is not None:
        data = apply_sensor_fault(data, t, fault, seed)
        m = (t >= fault["t_onset"]) & (t < fault["t_end"])
        labels["fault_active"][m] = 1
        labels["fault_id"][m] = 0
        labels["fault_family"][m] = FAULT_FAMILIES[fault["family"]]
        labels["fault_target"][m] = CHANNEL_INDEX[fault["target"]]
        labels["fault_severity"][m] = fault["severity"]
        events.append({"fault_id": 0, **fault})
    tel = pd.DataFrame(data, columns=[c["name"] for c in CHANNELS])
    tel.insert(0, "t", t)
    lab = pd.DataFrame(labels)
    lab.insert(0, "t", t)
    params = {"seed": seed, "duration_s": duration_s, "source": "mock", "faults": events}
    return RunData(run_id=run_id, telemetry=tel, labels=lab, events=events, params=params)


def random_fault(rng: np.random.Generator, duration_s: int) -> dict:
    family = str(rng.choice(SENSOR_FAMILIES))
    sensors = [c["name"] for c in CHANNELS if c["kind"] == "sensor"]
    t_onset = float(rng.integers(1200, duration_s - 3000))
    severity = {
        "bias": rng.uniform(1, 8), "drift": rng.uniform(0.5, 4), "stuck": 0.0,
        "noise": rng.uniform(1, 6), "scale": rng.choice([-1, 1]) * rng.uniform(0.05, 0.4),
        "intermittent": rng.uniform(5, 20),
    }[family]
    return {"family": family, "target": str(rng.choice(sensors)), "t_onset": t_onset,
            "t_end": float(duration_s), "severity": float(severity), "profile": "step"}


def generate_dataset(root: Path, n_nominal: int, n_faulty: int, seed: int = 0, duration_s: int = 11400) -> Path:
    rng = np.random.default_rng(seed)
    rows = []
    for k in range(n_nominal + n_faulty):
        run_id = f"run_{k:05d}"
        run_seed = int(rng.integers(0, 2**31 - 1))
        fault = random_fault(rng, duration_s) if k >= n_nominal else None
        write_run(root, generate_run(run_id, run_seed, duration_s, fault))
        rows.append({"run_id": run_id, "kind": "faulty" if fault else "nominal", "seed": run_seed,
                     "family": fault["family"] if fault else "", "target": fault["target"] if fault else "",
                     "severity": fault["severity"] if fault else 0.0,
                     "t_onset": fault["t_onset"] if fault else -1.0, "duration_s": duration_s, "source": "mock"})
    return write_index(root, rows)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=Path("data/mock"))
    ap.add_argument("--nominal", type=int, default=20)
    ap.add_argument("--faulty", type=int, default=60)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--duration", type=int, default=11400)
    a = ap.parse_args()
    print(generate_dataset(a.out, a.nominal, a.faulty, a.seed, a.duration))


if __name__ == "__main__":
    main()
