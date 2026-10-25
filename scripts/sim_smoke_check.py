#!/usr/bin/env python3
"""Trick nominal koşusu duman testi — `make run-nominal` sonunda otomatik çalışır.

Kontroller:
  1. log_telemetry.csv: t=0..T her saniye (T+1 kayıt), sütunlar = zaman + şema kanalları + etiketler.
  2. Zaman semantiği (INTERFACES.md): t=0 kaydı başlangıç durumunu gösterir (ilk adımdan SONRASINI değil).
  3. Yörünge akıl sağlığı: yarıçap ve çıkan düğüm aralığı J2'li dairesel yörüngeyle tutarlı.
  4. Çevre (T11, SIM-03): tutulma oranı ortalama β için analitik silindirik gölge ±%2; |B| 20–55 µT.
  5. ADCS (T12): |q| = 1; açısal impuls teoremi ΔH_i = ∫ τ_i dt (model içi RK4 impulsu); teker hızı sınırda;
     ADCS gücü boşta ile tam yük arasında.
  6. ADCS sensörleri (T13): telemetride gyro − (ω + bias) gürültüsü ≈ ARW/√0.1; sun_valid = 1 − tutulma;
     |B_m| 20–55 µT; takometre ≈ gerçek hız.
  7. ADCS FSW (T14): SIM-04 — başlangıçtan 600 s içinde gerçek hata < 1°'ye yakınsar. Sürekli rejim (ilk 600 s ve
     tutulma çıkışı sonrası 300 s hariç, güneşte): medyan < 0.6°, p99 < 4° (güneş–B geometrisiyle sınırlı,
     ≈ δ_mag / sin θ — docs/notes/ADCS_FSW.md); koşu boyunca (tutulma dahil) gerçek ve kestirim hatası < 6°.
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
    h_i = adcs[[f"adcs.dyn.h_inertial[{i}]" for i in range(3)]].to_numpy()
    imp_i = adcs[[f"adcs.dyn.impulse_inertial[{i}]" for i in range(3)]].to_numpy()
    if np.abs(np.linalg.norm(q, axis=1) - 1.0).max() > 1e-9:
        errors.append("ADCS kuaterniyonu birim değil")
    # Açısal impuls teoremi: ΔH_i = ∫ τ_i dt. Dış impuls model içinde aynı RK4 ile entegre edilir (MTQ torku
    # 10 Hz'te değiştiği için 1 Hz kayıttan trapez entegrasyonu artık yeterince doğru değil).
    dh = h_i[-1] - h_i[0]
    impulse = imp_i[-1] - imp_i[0]
    if np.linalg.norm(dh - impulse) > 1e-5 * max(np.linalg.norm(impulse), 1e-12):
        errors.append(f"açısal impuls teoremi tutmuyor: ΔH={dh}, ∫τ dt={impulse}")
    wheels = adcs[[f"adcs.dyn.wheel_speed[{i}]" for i in range(3)]].to_numpy()
    # Teker hızı sınırı 628.3 rad/s; motor torku adım başında kesildiği için en fazla τ_max·dt/I_w ≈ 6 rad/s aşım.
    if np.abs(wheels).max() > 628.3 + 6.5:
        errors.append(f"teker hızı sınırı aşıldı: max|Ω| = {np.abs(wheels).max():.1f} rad/s")
    idle, full = 7.4 * 3 * 0.03 + 0.4, 7.4 * 3 * (0.03 + 1e-3 / 4e-3) + 0.4 + 3 * 0.2
    p_adcs = adcs["adcs_power"].to_numpy()
    if p_adcs.min() < idle - 1e-9 or p_adcs.max() > full + 1e-9:
        errors.append(f"ADCS gücü {p_adcs.min():.3f}–{p_adcs.max():.3f} W, sınırlar {idle:.3f}–{full:.3f} W")

    # --- T14: kapalı çevrim yönelim başarımı (gerçek hata = gerçek q ile FSW hedefi arası) ---
    def angle_deg(q1, q2):
        return np.degrees(2 * np.arccos(np.clip(np.abs((q1 * q2).sum(axis=1)), 0, 1)))
    q_ref = adcs[[f"adcs.fsw.q_ref[{i}]" for i in range(4)]].to_numpy()
    q_est = adcs[[f"adcs.fsw.q_est[{i}]" for i in range(4)]].to_numpy()
    t_a = adcs["sys.exec.out.time"].to_numpy()
    ecl_a = orb.set_index("sys.exec.out.time")["sig.env.eclipse"].reindex(t_a, method="ffill").to_numpy()
    exit_t = t_a[1:][(ecl_a[:-1] == 1) & (ecl_a[1:] == 0)]
    recovering = np.zeros_like(t_a, dtype=bool)
    for te in exit_t:
        recovering |= (t_a >= te) & (t_a < te + 300.0)
    true_err, est_err = angle_deg(q, q_ref), angle_deg(q, q_est)
    settled = t_a >= 600.0
    sunlit = settled & (ecl_a == 0) & ~recovering
    p50_sun, p99_sun = np.percentile(true_err[sunlit], 50), np.percentile(true_err[sunlit], 99)
    t_conv = t_a[np.argmax(true_err < 1.0)] if (true_err < 1.0).any() else np.inf
    if t_conv > 600.0:
        errors.append(f"SIM-04: gerçek yönelim hatası 600 s içinde 1°'ye inmedi (ilk <1°: {t_conv} s)")
    if p50_sun > 0.6 or p99_sun > 4.0:
        errors.append(f"güneşte sürekli rejim hatası medyan {p50_sun:.2f}° / p99 {p99_sun:.2f}° (sınır 0.6° / 4°)")
    if true_err[settled].max() > 6.0 or est_err[settled].max() > 6.0:
        errors.append(f"yönelim/kestirim hatası sınırsız: max {true_err[settled].max():.2f}° / "
                      f"{est_err[settled].max():.2f}°")
    w_max = np.linalg.norm(adcs[[f"adcs.dyn.w_b[{i}]" for i in range(3)]].to_numpy(), axis=1).max()

    # --- T13: telemetry ADCS channels vs truth (both 1 Hz, same timestamps) ---
    w_true = adcs[[f"adcs.dyn.w_b[{i}]" for i in range(3)]].to_numpy()
    bias = adcs[[f"adcs.sensors.gyro_bias[{i}]" for i in range(3)]].to_numpy()
    gyro = tl[["adcs.gyro_x", "adcs.gyro_y", "adcs.gyro_z"]].to_numpy()
    resid = gyro - w_true - bias
    arw_sigma = 4.4e-5 / math.sqrt(0.1)
    std_off = np.abs(resid.std(axis=0) / arw_sigma - 1.0).max() > 0.05
    mean_off = np.abs(resid.mean(axis=0)).max() > 5 * arw_sigma / math.sqrt(len(resid))
    if std_off or mean_off:
        errors.append(f"gyro gürültüsü beklenmedik: std={resid.std(axis=0)}, ortalama={resid.mean(axis=0)}")
    ecl_t = orb.set_index("sys.exec.out.time")["sig.env.eclipse"]
    valid = tl.set_index("sys.exec.out.time")["adcs.sun_valid"].reindex(ecl_t.index)
    if not np.array_equal(valid.to_numpy(), 1.0 - ecl_t.to_numpy()):
        errors.append("adcs.sun_valid tutulmanın tersi değil")
    b_meas = np.linalg.norm(tl[["adcs.mag_x", "adcs.mag_y", "adcs.mag_z"]].to_numpy(), axis=1)
    if not ((b_meas > 20e-6) & (b_meas < 55e-6)).all():
        errors.append(f"|B_m| {b_meas.min() * 1e6:.1f}..{b_meas.max() * 1e6:.1f} µT")
    tach = tl[["adcs.rw1_speed", "adcs.rw2_speed", "adcs.rw3_speed"]].to_numpy() - wheels
    if abs(tach.std() / 0.5 - 1.0) > 0.05:
        errors.append(f"takometre gürültüsü std={tach.std():.3f} rad/s, beklenen 0.5")

    if errors:
        print("SIM DUMAN TESTİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)
    print(f"sim duman testi OK — {len(t)} kayıt, {tl.shape[1]} sütun, r(0)=({r[0, 0]:.1f}, {r[0, 1]:.1f}, "
          f"{r[0, 2]:.1f}) m, düğüm aralığı {up[1] - up[0] if len(up) > 1 else float('nan'):.0f} s, "
          f"tutulma {f_sim:.3f} (analitik {f_expected:.3f}, β={math.degrees(beta.mean()):.1f}°), "
          f"|B| {b_mag.min() * 1e6:.1f}–{b_mag.max() * 1e6:.1f} µT\n"
          f"  ADCS: |ΔH|={np.linalg.norm(dh):.3e} N·m·s vs |∫τ dt|={np.linalg.norm(impulse):.3e} "
          f"(fark {np.linalg.norm(dh - impulse) / max(np.linalg.norm(impulse), 1e-30):.2%}), max|ω|={w_max:.2e} rad/s\n"
          f"  Sensörler: gyro gürültü std/ARW={resid.std(axis=0).mean() / arw_sigma:.3f}, sun_valid=1−tutulma ✓, "
          f"|B_m| {b_meas.min() * 1e6:.1f}–{b_meas.max() * 1e6:.1f} µT, tako std {tach.std():.3f} rad/s\n"
          f"  FSW: SIM-04 <1° @ {t_conv:.0f} s; güneşte medyan {p50_sun:.2f}° p99 {p99_sun:.2f}°, "
          f"tutulmada max {true_err[settled & (ecl_a == 1)].max():.2f}°, "
          f"kestirim max {est_err[settled].max():.2f}°, max|Ω| {np.abs(wheels).max():.0f} rad/s, "
          f"ADCS gücü {p_adcs.min():.2f}–{p_adcs.max():.2f} W")


if __name__ == "__main__":
    main()
