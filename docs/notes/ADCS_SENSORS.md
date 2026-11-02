# ADCS sensörleri — modeller, parametreler, doğrulama (T13)

Kod: `sim/models/adcs/` (`AdcsSensors`) · Testler: `tests/cpp/test_adcs_sensors.cc` · Trick: `AdcsSimObject`
(P40, 10 Hz, t = 0'dan), telemetri paketleme `TelemetryBus::pack` (P80, 1 Hz) · Duman testi: `scripts/sim_smoke_check.py`.

## Modeller

| Sensör | Model | Sabit hatalar (başlangıçta bir kez çekilir) |
|---|---|---|
| Gyro | `ω_m = ω + b + n`, `n ~ N(0, ARW²/Δt)`; `b_{k+1} = b_k + K·√Δt·N(0,1)` | `b_0 ~ N(0, σ_b0²)` |
| Manyetometre | `B_m = (I + [δθ]× + diag(s)) B_b + b + n` | hizasızlık δθ, ölçek s, bias b |
| Güneş sensörü | aydınlıkta `normalize(ŝ_b + n)`, `sun_valid = 1`; tutulmada 0 ve `sun_valid = 0` | — |
| Teker takometresi / akım | `Ω + n`, `I + n` (T12 gerçek değerleri) | — |

- Rastgelelik: `seed` → `Stream::Adcs`. Güneş gürültüsü tutulmada da çekilir: rastgele dizi tutulma durumundan
  bağımsız kalır, böylece aynı tohumla arızalı/arızasız koşuların gürültüsü birebir aynıdır (testli).
- Telemetri 1 Hz'te en son 10 Hz örneğini paketler (anlık örnek, ortalama değil) — gerçek bir OBC'nin housekeeping
  örneklemesi gibi. Bu nedenle 1 Hz telemetrideki gyro gürültüsü de ARW/√0,1'dir.
- Geçerlilik eşiği `eclipse < 0,5`: v1'de tutulma 0/1 olduğu için sorun yok. Konik yarı-gölge (SIM-16) gelirse
  panel akımı kademeli düşerken sensör aniden kesilir → v2'de geçerlilik ışık şiddetine (cos/akı eşiği) bağlanmalı
  (#55 incelemesi).
- İhmaller: güneş sensöründe FOV sınırı ve albedo kaynaklı hata (tam küre görüş varsayımı), gyro ölçek/hizasızlık
  hatası ve g-duyarlılığı, sıcaklığa bağlı bias, nicemleme, gecikme.

## Parametreler

| Parametre | Değer | Gerekçe |
|---|---|---|
| Gyro ARW | 4,4×10⁻⁵ rad/√s (0,15°/√h) | MEMS IMU sınıfı tipik değer |
| Gyro bias RW (K) | 3×10⁻⁷ rad/s/√s | 1 saatte ~1,8×10⁻⁵ rad/s (≈3,7°/h) bias kayması — MEMS bias kararsızlığı mertebesi |
| Gyro başlangıç bias'ı σ_b0 | 1×10⁻⁴ rad/s | kalibrasyon sonrası artık |
| Manyetometre gürültü / bias / hizasızlık / ölçek | 150 nT / 50 nT / 0,1° / %0,1 | gürültü: CubeSat manyetometresi; bias/hizasızlık/ölçek: **yörüngede kalibrasyon sonrası artık** (devreye almada yönelimden bağımsız kalibrasyon, ör. TWOSTEP — Alonso & Shuster 2002; sayılar tasarım seçimi) |
| Güneş sensörü | σ = 3×10⁻³ (bileşen başına, ≈0,24° açısal) | kaba/ince güneş sensörü kümesi arası |
| Takometre / akım | 0,5 rad/s / 3 mA | teker sürücüsü telemetrisi |

> **Manyetometre sabit hataları (2026-11 değişikliği):** ilk sürüm kalibre edilmemiş değerleri (300 nT / 0,5° /
> %0,5) kullanıyordu. Bunlar her tohumda yeniden çekildiği için güneşte gerçek yönelim hatası tohuma göre
> 0,5–4,6° arasında değişiyordu (20 tohum: medyan 1,8°) ve FSW testleri yalnız varsayılan tohumda geçiyordu
> (macOS'ta libm farkı başka bir gerçekleşme üretince ortaya çıktı). Görevdeki bir uydu devreye almada manyetometreyi
> kalibre eder; artık değerlerle medyan 0,41°, en kötü 0,99° (ADCS_FSW.md "Tohum duyarlılığı").
>
> Değerler sınıf tipiklerine dayanır; veri kümesi üretiminden (T30) önce bir IMU/manyetometre datasheet'iyle
> karşılaştırılıp kaynak eklenecek.

### `channels.yaml` σ_ref ile tutarlılık (ADR-005)

| Kanal | Model gürültüsü (1 Hz telemetri) | σ_ref (v1) | Not |
|---|---|---|---|
| `adcs.gyro_*` | 1,39×10⁻⁴ rad/s | 2×10⁻⁴ | aynı mertebe; σ_ref T30'da nominal veriden yeniden hesaplanır |
| `adcs.mag_*` | 1,5×10⁻⁷ T | 2×10⁻⁷ | aynı mertebe |
| `adcs.sun_*` | ~3×10⁻³ | 5×10⁻³ | aynı mertebe |
| `adcs.rw*_speed` | 0,5 rad/s | 0,5 | birebir |
| `adcs.rw*_current` | 3×10⁻³ A | 5×10⁻³ | aynı mertebe |

σ_ref, arıza şiddetinin birimidir; T30'da nominal koşulardan (fark-serisi std'si) kalibre edileceği için buradaki
küçük farklar veri kümesine yansımaz.

## Doğrulama

| Kontrol | Sonuç |
|---|---|
| Gyro beyaz gürültü std (1 saat, 10 Hz) | ARW/√Δt ±%2 |
| **Allan sapması** τ = 1 s ve 10 s | ARW/√τ ±%5 / ±%10 (eğim −½: beyaz hız gürültüsü) |
| Bias rastgele yürüyüşü (200 tohum × 3 eksen, 100 s) | varyans K²·t ±%15 |
| Manyetometre | ortalama = (I+[δθ]×+diag(s))B + b; std = σ ±%3; hizasızlık/ölçek sınırlı |
| Güneş | tutulmada geçersiz + 0; aydınlıkta birim vektör; açısal hata ortalaması σ√(π/2) (Rayleigh) ±%3 |
| Takometre / akım | ortalama = gerçek, std = σ ±%3 |
| Kapsam | yalnız 16 ADCS sensör kanalına yazar (`mtq_*_cmd`, `att_err` T14'ün) |
| Determinizm | aynı tohum = aynı dizi; tohum değişince farklı; tutulma geçişlerinden bağımsız |
| Mutasyon (√Δt ölçeklemesi kaldırılınca) | Allan/std testi kırılıyor |
| **Trick koşusu** | telemetride gyro − (ω + bias) std / (ARW/√0,1) = **1,000**; `sun_valid` = 1 − tutulma (her kayıtta); |B_m| 23,4–48,2 µT; takometre std 0,498 rad/s; iki koşu bayt bayt aynı |
