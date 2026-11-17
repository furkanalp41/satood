"""Nominal koşunun fiziksel akıl sağlığı kontrolleri (T1A, SIM-11 tamamlayıcısı).

Bağlaşım testleri (`tests/cpp/test_coupling.cc`) modeller arasındaki okları gerçek durum üzerinden sınar. Bu modül
aynı koşuya **telemetriden** bakar: bir model yazarının (ya da veri kümesi kullanıcısının) gördüğü 50 kanal fiziksel
olarak tutarlı mı? Kontroller saf fonksiyonlardır (pytest ile sınanır); `notebooks/T1A_nominal_sanity.ipynb` yalnız
bunları çağırıp çizer (CONTRIBUTING: defter sonuç üretmez).

Koşu: `build/cpp/satood_run` (Trick'siz `Spacecraft` zamanlayıcısı; Trick koşusuyla bit-aynı, `make run-nominal`).
"""

from __future__ import annotations

import math
import subprocess
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pandas as pd

from satood.schema_gen import CHANNELS

ROOT = Path(__file__).resolve().parents[2]
SATOOD_RUN = ROOT / "build" / "cpp" / "satood_run"

R_EARTH = 6378137.0  # m
ALTITUDE = 500e3  # m (ARCHITECTURE §4.1)
WARMUP_S = 600.0  # EVALUATION_PROTOCOL §1
THERMAL_NODES = ["th.t_px", "th.t_mx", "th.t_py", "th.t_my", "th.t_pz", "th.t_mz", "th.t_batt", "th.t_obc",
                 "th.t_payload", "th.t_rw"]
MODE_SAFE, PL_IMAGING = 2, 2


@dataclass(frozen=True)
class Check:
    name: str
    ok: bool
    observed: str
    expected: str


def run_host(duration_s: float, seed: int = 1, out: Path | None = None) -> pd.DataFrame:
    """`satood_run` ile bir koşu (önce `make test-cpp` derlemiş olmalı) → telemetri DataFrame'i (`t` + 50 kanal)."""
    if not SATOOD_RUN.exists():
        raise FileNotFoundError(f"{SATOOD_RUN} yok — önce `make test-cpp`")
    out = out or ROOT / "results" / "vv" / f"host_seed{seed}_{int(duration_s)}s.csv"
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(SATOOD_RUN), "--seed", str(seed), "--duration", str(duration_s), "--out", str(out)],
                   check=True, capture_output=True)
    return load_run_csv(out)


def load_run_csv(path: Path) -> pd.DataFrame:
    return pd.read_csv(path).rename(columns={"time": "t"})


def analytic_eclipse_fraction(beta_deg: float, altitude: float = ALTITUDE) -> float:
    """Silindirik gölge, dairesel yörünge: f = arccos(√(h² + 2Rh) / ((R + h) cos β)) / π (|β| < β* ise)."""
    r = R_EARTH + altitude
    c = math.sqrt(altitude**2 + 2 * R_EARTH * altitude) / (r * math.cos(math.radians(beta_deg)))
    return math.acos(c) / math.pi if c < 1.0 else 0.0


def _ok(name: str, ok: bool, observed: str, expected: str) -> Check:
    return Check(name, bool(ok), observed, expected)


def sanity_checks(df: pd.DataFrame, beta_deg: float = -17.4, warmup_s: float = WARMUP_S) -> list[Check]:
    """Nominal (arızasız) koşu için telemetri düzeyinde fiziksel kontroller. Her biri `Check` döndürür."""
    w = df[df["t"] >= warmup_s]
    sigma = {c["name"]: c["sigma_ref"] for c in CHANNELS}
    out: list[Check] = []

    # Yörünge: güneş sensörünün geçerlilik bayrağı = 1 − tutulma; oranı analitik silindirik gölgeyle.
    ecl = 1.0 - df["adcs.sun_valid"].mean()
    ana = analytic_eclipse_fraction(beta_deg)
    out.append(_ok("tutulma oranı (sun_valid)", abs(ecl - ana) < 0.02, f"{ecl:.3f}", f"analitik {ana:.3f} ± 0.02"))

    # Yörünge → EPS: tutulmada panel akımları yalnız sensör gürültüsü.
    dark = w[w["adcs.sun_valid"] == 0]
    for ch in ["eps.sa_px_current", "eps.sa_py_current", "eps.sa_my_current", "eps.sa_dep_current"]:
        m = dark[ch].abs().mean()
        out.append(_ok(f"tutulmada {ch} ≈ 0", m < 2 * sigma[ch], f"|ort| {m:.4f} A", f"< 2σ_ref = {2 * sigma[ch]:.3f}"))

    # EPS: SoC tahmini fiziksel aralıkta, nominalde SAFE yok, bus gerilimi FSW eşiğinin (6,6 V) üstünde.
    soc = df["eps.batt_soc_est"]
    out.append(_ok("SoC tahmini aralıkta", soc.between(0.3, 1.0).all(), f"{soc.min():.3f} … {soc.max():.3f}",
                   "[0,30; 1,00]"))
    out.append(_ok("nominalde SAFE yok", (df["fsw.mode"] != MODE_SAFE).all(),
                   f"SAFE satırı {(df['fsw.mode'] == MODE_SAFE).sum()}", "0"))
    vmin = w["eps.bus_voltage"].min()
    out.append(_ok("bus gerilimi > 6,6 V (FSW limiti)", vmin > 6.6, f"en düşük {vmin:.3f} V", "> 6,6 V"))

    # Faydalı yük → ADCS/EPS: görüntüleme yalnız güneşte; görüntülemede faydalı yük akımı bekleme akımından büyük.
    img = df[df["pl.state"] == PL_IMAGING]
    out.append(_ok("görüntüleme yalnız güneşte", (img["adcs.sun_valid"] == 1).all() if len(img) else True,
                   f"{len(img)} s görüntüleme, {int((img['adcs.sun_valid'] == 0).sum())} s gölgede", "0 s gölgede"))
    if len(img):
        # EPS, faydalı yükün talebini bir aralık sonra kullanır: görüntülemenin ilk saniyesini dışarıda bırak.
        steady = img[img["t"].diff().eq(1.0) & img["t"].shift().notna()]
        i_img = steady["eps.payload_current"].mean()
        i_sb = w.loc[w["pl.state"] == 1, "eps.payload_current"].mean()
        out.append(_ok("görüntülemede faydalı yük akımı ↑", i_img > 3 * i_sb, f"{i_img:.3f} vs {i_sb:.3f} A",
                       "> 3 × bekleme"))

    # Faydalı yük: her geçişin sonunda tampon boşalmış.
    tx_end = df.index[(df["com.tx_on"].shift(fill_value=0) == 1) & (df["com.tx_on"] == 0)]
    fills = df.loc[tx_end, "pl.buffer_fill"]
    out.append(_ok("geçiş sonunda tampon boş", (fills < 1e-6).all() if len(fills) else True,
                   f"{len(fills)} geçiş, en büyük {fills.max() if len(fills) else 0:.3g}", "0"))

    # Isıl: batarya termostat bandında çevrime giriyor (ısıtıcı açık-kapalı), iç düğümler kanal aralığında.
    duty = w["th.heater_on"].mean()
    out.append(_ok("ısıtıcı doymamış", 0.0 <= duty < 1.0, f"görev oranı {duty:.1%}", "[0, 1): 0 tutulmasız yörüngede"))

    # Bütün kanallar channels.yaml aralığında (sürekli kanallarda 5σ_ref gürültü payı; bayraklar tam).
    bad = []
    for c in CHANNELS:
        lo, hi = c["range"]
        tol = 0.0 if c["kind"] == "flag" else 5 * c["sigma_ref"]
        x = w[c["name"]]
        if (x < lo - tol).any() or (x > hi + tol).any():
            bad.append(f"{c['name']} [{x.min():.4g}, {x.max():.4g}]")
    out.append(_ok("bütün kanallar aralıkta (ısınma sonrası)", not bad, "; ".join(bad) or "50/50", "50/50"))
    return out


def checks_frame(checks: list[Check]) -> pd.DataFrame:
    return pd.DataFrame([c.__dict__ for c in checks])


def thermal_table(df: pd.DataFrame, last_s: float, smooth_s: int = 60) -> pd.DataFrame:
    """Son `last_s` saniyede düğüm başına en düşük/en yüksek sıcaklık (°C) ve ısıtıcı görev oranı.

    Telemetri σ = 0,1–0,2 K gürültülü; ham min/max ~3,5σ dışa kayar. `smooth_s` saniyelik hareketli ortalama bu
    kaymayı giderir (zaman sabitleri ≥ 83 s, THERMAL_MODEL §4), tablo gerçek sıcaklığı yansıtır.
    """
    tail = df[df["t"] > df["t"].max() - last_s]
    smooth = tail[THERMAL_NODES].rolling(smooth_s, center=True, min_periods=smooth_s).mean()
    table = pd.DataFrame({"min": smooth.min(), "max": smooth.max()}).round(1)
    table.loc["heater_duty"] = [round(float(tail["th.heater_on"].mean()), 3)] * 2
    return table


def orbit_period(altitude: float = ALTITUDE, mu: float = 3.986004418e14) -> float:
    return 2 * np.pi * math.sqrt((R_EARTH + altitude) ** 3 / mu)
