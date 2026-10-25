#!/usr/bin/env python3
"""Trick nominal koşusu duman testi — `make run-nominal` sonunda otomatik çalışır.

Kontroller:
  1. log_telemetry.csv: t=0..T her saniye (T+1 kayıt), sütunlar = zaman + şema kanalları + etiketler.
  2. Zaman semantiği (INTERFACES.md): t=0 kaydı başlangıç durumunu gösterir (ilk adımdan SONRASINI değil).
  3. Yörünge akıl sağlığı: yarıçap ve çıkan düğüm aralığı J2'li dairesel yörüngeyle tutarlı.
  4. Çevre (T11, SIM-03): tutulma oranı ortalama β için analitik silindirik gölge ±%2; |B| 20–55 µT.
  5. ADCS (T12): |q| = 1; açısal impuls teoremi ΔH_i = ∫ τ_i dt; komutsuz tekerler gövdeye kilitli; boşta güç.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

import numpy as np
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

    adcs = read("adcs")
    q = adcs[[f"adcs.dyn.q_b_i[{i}]" for i in range(4)]].to_numpy()
    tau_b = adcs[[f"adcs.dyn.torque_ext[{i}]" for i in range(3)]].to_numpy()
    h_i = adcs[[f"adcs.dyn.h_inertial[{i}]" for i in range(3)]].to_numpy()
    if np.abs(np.linalg.norm(q, axis=1) - 1.0).max() > 1e-9:
        errors.append("ADCS kuaterniyonu birim değil")
    w, x, y, z = q.T  # gövde -> inertial (aktif) dönüş: v_i = R(q) v_b
    rot = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                    [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                    [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]).transpose(2, 0, 1)
    tau_i = np.einsum("nij,nj->ni", rot, tau_b)
    dt = np.diff(adcs["sys.exec.out.time"].to_numpy())[:, None]
    impulse = (0.5 * (tau_i[1:] + tau_i[:-1]) * dt).sum(axis=0)
    dh = h_i[-1] - h_i[0]
    if np.linalg.norm(dh - impulse) > 0.05 * np.linalg.norm(impulse) + 1e-10:
        errors.append(f"açısal impuls teoremi tutmuyor: ΔH={dh}, ∫τ dt={impulse}")
    wheels = adcs[[f"adcs.dyn.wheel_speed[{i}]" for i in range(3)]].to_numpy()
    # Komutsuz teker yatak sürtünmesiyle gövdeye kilitlenir (zaman sabiti I_w*eps/c_c ~ 8 s); gövdeye göre hız
    # yalnız gövde ivmesinin ~8 s'lik gecikmesi kadardır (~1e-5 rad/s).
    if np.abs(wheels).max() > 1e-3:
        errors.append(f"komutsuz tekerler gövdeye kilitlenmedi: max|Ω| = {np.abs(wheels).max():.2e} rad/s")
    if abs(adcs["adcs_power"].iloc[-1] - (7.4 * 3 * 0.03 + 0.4)) > 1e-9:
        errors.append(f"ADCS boşta güç talebi {adcs['adcs_power'].iloc[-1]:.4f} W, beklenen 1.066 W")
    w_max = np.linalg.norm(adcs[[f"adcs.dyn.w_b[{i}]" for i in range(3)]].to_numpy(), axis=1).max()

    if errors:
        print("SIM DUMAN TESTİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)
    print(f"sim duman testi OK — {len(t)} kayıt, {tl.shape[1]} sütun, r(0)=({r[0, 0]:.1f}, {r[0, 1]:.1f}, "
          f"{r[0, 2]:.1f}) m, düğüm aralığı {up[1] - up[0] if len(up) > 1 else float('nan'):.0f} s, "
          f"tutulma {f_sim:.3f} (analitik {f_expected:.3f}, β={math.degrees(beta.mean()):.1f}°), "
          f"|B| {b_mag.min() * 1e6:.1f}–{b_mag.max() * 1e6:.1f} µT\n"
          f"  ADCS: |ΔH|={np.linalg.norm(dh):.3e} N·m·s vs |∫τ dt|={np.linalg.norm(impulse):.3e} "
          f"(fark {np.linalg.norm(dh - impulse) / max(np.linalg.norm(impulse), 1e-30):.2%}), max|ω|={w_max:.2e} rad/s")


if __name__ == "__main__":
    main()
