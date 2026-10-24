# Alt Sistem Arayüzleri

Kod: [`sim/models/common/include/interfaces.hh`](../sim/models/common/include/interfaces.hh) · Test:
[`tests/cpp/test_interfaces.cc`](../tests/cpp/test_interfaces.cc) · Job sırası: [ARCHITECTURE §4.2](ARCHITECTURE.md).
Bu dosya ile `interfaces.hh` **birlikte** değişir; arayüz değişikliği diğer kişinin onayını gerektirir.

## 1. Kurallar

1. **Tek üretici:** her yapıyı yalnızca bir alt sistem yazar; diğerleri `const &` olarak okur. Yapılar
   `S_define`'daki `sig` sim object'inde yaşar ve job argümanı olarak geçirilir
   (ör. `eps.step(1.0, sig.env, sig.att, sig.demand, sig.thermal, sig.faults, sig.power)`).
2. **Nötr varsayılan:** her yapının varsayılan kurucusu nominal/nötr durumu verir. Varsayılan
   `ComponentFaults` hiçbir modeli değiştirmez → arıza enjektörünün yan etkisizliği (FI-07) buna dayanır.
3. **Birimler SI** (sıcaklık K; telemetri kanalında °C'ye sensör modeli çevirir). Trick'in göreceği
   her alan `/* (birim) açıklama */` yorumu taşır.
4. **İndeks sıraları kanal sırasıyla aynı:** `ThermalNode`, `PanelId`, `WheelId`, `LoadId` →
   ilgili kanal `CH_<ilk> + indeks` ile yazılır. `test_interfaces.cc` bunu derleme sırasında denetler.

## 2. Zaman semantiği

```
         t-dt                    t                     t+dt
──────────┼──────────────────────┼──────────────────────┼────►
          │  P30 propagate @t:   │ P40 sensör @t        │
          │  [t-dt, t] entegre   │ P50 sensör arızası @t│
          │  (komutlar t-dt'de   │ P60 FSW @t → komut   │
          │   hesaplanmış, ZOH)  │   [t, t+dt] boyunca  │
          │                      │   sabit (ZOH)        │
          │                      │ P80 paket @t, DR @t  │
```

- **Durumu ilerleten job'lar** (yörünge/çevre, ADCS dinamiği, EPS, ısıl) `(dt, dt, "scheduled")` ile
  **t = dt'den** başlar ve `step(dt)` çağrısı [t − dt, t] aralığını entegre eder. Başlangıç (t = 0)
  çıktıları `init()` içinde hesaplanır.
- **Anlık job'lar** (sensörler, arıza enjektörü, FSW, faydalı yük mantığı, telemetri paketleme)
  `(dt, "scheduled")` ile **t = 0'dan** başlar.
- Sonuç: t anındaki DR kaydı **t anındaki durumu** gösterir; etiket ile telemetri aynı ana aittir ve
  tespit gecikmesi doğru ölçülür. `scripts/sim_smoke_check.py` (`make run-nominal` sonunda) bunu
  regresyona karşı korur: t = 0 kaydı yörüngenin başlangıç durumu olmalı.
- **Neden?** Trick aynı anda önce job'ları, sonra DR'ı çalıştırır. Yörünge adımı t = 0'da koşsaydı
  "t = 0" etiketli satır t = 1 s durumunu taşırdı — Büşra'nın T04'te yakaladığı 1 s'lik etiket kayması.

## 3. P30 içindeki sıra ve döngüsel bağlaşım

`S_define` sırası **ADCS → EPS → Isıl**:

| Okuyan | Okunan | Hangi anın değeri |
|---|---|---|
| EPS | `AttitudeState` (güneş geliş açısı) | t (ADCS bu adımda önce koştu) |
| EPS | `ThermalState` (panel/batarya sıcaklığı) | t − dt (ısıl bu adımda sonra koşar) |
| Isıl | `PowerState.heat_to_node` | t (EPS bu adımda önce koştu) |

EPS ↔ ısıl döngüsü bir adım gecikmeli açık bağlaşımdır; en küçük ısıl zaman sabiti ≫ 1 s olduğu için
hata ihmal edilebilir (T16'da kararlılık testiyle doğrulanır).

## 4. Yapılar

| Yapı | Üretici (faz, hız) | Tüketiciler | İçerik |
|---|---|---|---|
| `EnvironmentOut` | Çevre — P10, 1 Hz (T11) | ADCS, EPS, ısıl, FSW | r, v, güneş yönü/mesafe/akısı, tutulma, B (ECI), albedo, Dünya IR, β |
| `AttitudeState` | ADCS dinamiği — P30, 10 Hz (T12) | EPS, ısıl, ADCS sensörleri | q_b_i, ω (gerçek), gövdede güneş/nadir/B |
| `PowerDemand` | Her yük kendi alanını: OBC (EPS sabiti), ADCS (RW+MTQ), ısıl (ısıtıcı), faydalı yük, iletişim | EPS | Yük başına güç talebi (W) |
| `PowerState` | EPS — P30, 1 Hz (T15) | Isıl, FSW (kayıt) | Bus gerilimi, gerçek SoC, düğüm başına elektriksel kayıp ısı |
| `ThermalState` | Isıl — P30, 1 Hz (T16) | EPS, ısıl sensörleri | 10 düğüm sıcaklığı (K), ısıtıcı durumu |
| `ComponentFaults` | FaultInjector — P20, 1 Hz (T20/T21) | EPS, ısıl, ADCS, faydalı yük | Bileşen arıza kancaları (nötr = 1 / 0) |
| `PayloadRequest` | Faydalı yük — P70, 1 Hz (T17) | FSW | Görüntüleme / downlink penceresi |
| `ModeCommand` | FSW mod yöneticisi — P60, 10 Hz (T18) | ADCS kontrol, faydalı yük, ısıl | Mod, yönelim hedefi, faydalı yük izni, ısıtıcı eşikleri |
| `ActuatorCommand` | FSW kontrol yasası — P60, 10 Hz (T14) | ADCS dinamiği P30 (sonraki adım, ZOH) | RW tork komutu (N·m), MTQ dipol komutu (A·m²) |
| `MeasurementFrame` | Sensörler P40 (kendi kanalları) → FaultInjector P50 | FSW P60, telemetri P80 | `value[CH_COUNT]` — ölçülen (ve varsa bozulmuş) kanal değerleri |

### Arıza kancaları ↔ arıza aileleri ([FAULT_MODEL](FAULT_MODEL.md))

| Alan | Aile | Nötr | Uygulayan model |
|---|---|---|---|
| `panel_eta_mult[PANEL_COUNT]` | C1 solar_degradation | 1 | EPS |
| `batt_capacity_mult`, `batt_rint_mult` | C2 battery_fade | 1, 1 | EPS |
| `rw_friction_mult[RW_COUNT]` | C3 rw_friction | 1 | ADCS |
| `heater_stuck_on` | C4 heater_stuck_on | 0 | Isıl |
| `payload_extra_current` | C5 payload_latchup | 0 A | Faydalı yük (→ EPS talebi, ısı) |
| `face_alpha_mult[TH_FACE_COUNT]` | C6 coating_degradation | 1 | Isıl |

Sensör ailelerinin (S1–S6) kancası ayrı bir alan değildir: FaultInjector `MeasurementFrame.value[ChannelId]`
üzerinde, sensörlerden sonra (P50) ve FSW'den önce çalışır.

## 5. Model yazarken kontrol listesi

- [ ] Girdiler `const &` yapı, çıktı kendi yapın; başka bir yapıya yazmıyorsun.
- [ ] `init()` t = 0 çıktısını üretir; `step(dt)` [t − dt, t] aralığını entegre eder.
- [ ] Varsayılan `ComponentFaults` ile kancasız sürümle bit-aynı çıktı (FI-07 testi).
- [ ] Sensör kanalların `CH_<ilk> + indeks` ile `MeasurementFrame`'e yazılıyor; gürültü kendi `Stream`'inden.
