#!/usr/bin/env python3
"""Trick nominal koşusu duman testi — `make run-nominal` sonunda otomatik çalışır.

Kontroller:
  1. log_telemetry.csv: t=0..T her saniye (T+1 kayıt), sütunlar = zaman + şema kanalları + etiketler.
  2. Zaman semantiği (INTERFACES.md): t=0 kaydı başlangıç durumunu gösterir (ilk adımdan SONRASINI değil).
  3. Yörünge akıl sağlığı: yarıçap ve çıkan düğüm aralığı J2'li dairesel yörüngeyle tutarlı.
  4. Çevre (T11, SIM-03): tutulma oranı ortalama β için analitik silindirik gölge ±%2; |B| 20–55 µT.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

import pandas as pd

from satood.schema_gen import CHANNEL_NAMES, LABEL_COLUMNS

RUN = Path(__file__).resolve().parents[1] / "sim/RUN_nominal"
MU, RE = 3.986004418e14, 6378137.0


def read(name: str) -> pd.DataFrame:
    df = pd.read_csv(RUN / f"log_{name}.csv")
    df.columns = [c.split(" {")[0] for c in df.columns]
    return df


def main() -> None:
    errors: list[str] = []
    tl = read("telemetry")
    t = tl["sys.exec.out.time"].to_numpy()
    duration = t[-1]
    if not (len(t) == int(duration) + 1 and t[0] == 0.0 and (abs(pd.Series(t).diff().dropna() - 1.0) < 1e-9).all()):
        errors.append(f"telemetri zaman ekseni 0..{duration} s, 1 Hz değil (kayıt={len(t)})")
    expected = ["sys.exec.out.time", *CHANNEL_NAMES, *LABEL_COLUMNS]
    if list(tl.columns) != expected:
        errors.append("telemetri sütunları şemayla uyuşmuyor (make codegen?)")

    orb = read("orbit")
    r = orb[[f"sig.env.r_eci[{i}]" for i in range(3)]].to_numpy()
    a = RE + 500.0e3  # RUN_nominal: 500 km dairesel, arg_lat0 = 0 -> t=0'da çıkan düğümde: |r| = a, r_z = 0
    # (bir adım sonrası olsaydı r_z = v_z * 1 s ~ 7.5 km olurdu)
    if abs(float((r[0] ** 2).sum() ** 0.5) - a) > 1e-3 or abs(r[0, 2]) > 1e-3:
        errors.append(f"t=0 kaydı başlangıç durumu değil: r(0)={r[0]} (zaman etiketi kayması?)")
    radius = (r**2).sum(axis=1) ** 0.5
    if not (abs(radius - a) < 30e3).all():
        errors.append(f"yarıçap {radius.min():.0f}..{radius.max():.0f} m, beklenen ~{a:.0f} m")
    z, tt = r[:, 2], orb["sys.exec.out.time"].to_numpy()
    up = [tt[k] for k in range(1, len(z)) if z[k - 1] < 0 <= z[k]]
    period = 2 * math.pi * math.sqrt(a**3 / MU)
    if len(up) >= 2 and abs((up[1] - up[0]) - period) > 30.0:
        errors.append(f"çıkan düğüm aralığı {up[1] - up[0]:.0f} s, Kepler {period:.0f} s")

    beta = orb["sig.env.beta"].to_numpy()
    h = a - RE
    c = math.sqrt(h * h + 2 * RE * h) / (a * math.cos(beta.mean()))
    f_expected = math.acos(c) / math.pi if c < 1 else 0.0
    f_sim = orb["sig.env.eclipse"].mean()
    if abs(f_sim - f_expected) > 0.02 * f_expected + 0.01:  # 10 s örnekleme payı
        errors.append(f"tutulma oranı {f_sim:.4f}, analitik {f_expected:.4f} (β={math.degrees(beta.mean()):.1f}°)")
    b_mag = (orb[[f"sig.env.b_eci[{i}]" for i in range(3)]].to_numpy() ** 2).sum(axis=1) ** 0.5
    if not ((b_mag > 20e-6) & (b_mag < 55e-6)).all():
        errors.append(f"|B| {b_mag.min() * 1e6:.1f}..{b_mag.max() * 1e6:.1f} µT, beklenen 20–55 µT")

    if errors:
        print("SIM DUMAN TESTİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)
    print(f"sim duman testi OK — {len(t)} kayıt, {tl.shape[1]} sütun, r(0)=({r[0, 0]:.1f}, {r[0, 1]:.1f}, "
          f"{r[0, 2]:.1f}) m, düğüm aralığı {up[1] - up[0] if len(up) > 1 else float('nan'):.0f} s, "
          f"tutulma {f_sim:.3f} (analitik {f_expected:.3f}, β={math.degrees(beta.mean()):.1f}°), "
          f"|B| {b_mag.min() * 1e6:.1f}–{b_mag.max() * 1e6:.1f} µT")


if __name__ == "__main__":
    main()
