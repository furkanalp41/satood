# Alt Sistem Arayüzleri

Kod: [`sim/models/common/include/interfaces.hh`](../sim/models/common/include/interfaces.hh) · Test:
[`tests/cpp/test_interfaces.cc`](../tests/cpp/test_interfaces.cc) · Job sırası: [ARCHITECTURE §4.2](ARCHITECTURE.md).
Bu dosya ile `interfaces.hh` **birlikte** değişir; arayüz değişikliği diğer kişinin onayını gerektirir.

## 1. Kurallar

1. **Tek üretici:** her yapıyı yalnızca bir alt sistem yazar; diğerleri `const &` olarak okur. Yapılar
   `S_define`'daki `sig` sim object'inde yaşar. Bir modelin sim object'i bunlara **işaretçi** tutar
   (`/* ** */` ile Trick'ten gizli), işaretçiler `create_connections()` içinde bağlanır, job'a `*işaretçi`
   olarak geçirilir — `EnvSimObject` / `AdcsSimObject` bu desenin örnekleridir:
   ```cpp
   class EpsSimObject : public Trick::SimObject {
   public:
       Eps eps;
       const EnvironmentOut* env;  /* ** -> sig.env */   // ... diğer girdiler
       PowerState* power;          /* ** -> sig.power */
       EpsSimObject() : env(0), power(0) {
           ("initialization") eps.init(*env, ..., *power);
           P30 (1.0, 1.0, "scheduled") eps.step(1.0, *env, ..., *power);
       }
   };
   // void create_connections() { eps.env = &sig.env; eps.power = &sig.power; ... }
   ```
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
- **FSW alt fazları (T18):** P60 coulomb sayacı (`eps.batt_soc_est`) → P61 mod yöneticisi → P62 ADCS kestirim +
  kontrol. Hepsi t anının ölçümleriyle çalışır; alt fazlar yalnız aynı t içindeki sırayı sabitler (sim object
  tanım sırasına bağlı kalmamak için). Ayrıntı: [FSW_MODES](notes/FSW_MODES.md).
- Sonuç: t anındaki DR kaydı **t anındaki durumu** gösterir; etiket ile telemetri aynı ana aittir ve
  tespit gecikmesi doğru ölçülür. `scripts/sim_smoke_check.py` (`make run-nominal` sonunda) bunu
  regresyona karşı korur: t = 0 kaydı yörüngenin başlangıç durumu olmalı.
- **Neden?** Trick aynı anda önce job'ları, sonra DR'ı çalıştırır. Yörünge adımı t = 0'da koşsaydı
  "t = 0" etiketli satır t = 1 s durumunu taşırdı — Büşra'nın T04'te yakaladığı 1 s'lik etiket kayması.

## 3. P30 içindeki sıra ve döngüsel bağlaşım

`S_define` sırası **ADCS → EPS → Isıl**. Aynı fazdaki (P30) job'lar sim object'lerin `S_define`'da
**tanımlanma sırasıyla** koşar: `EpsSimObject` `AdcsSimObject`'ten **sonra**, `ThermalSimObject` `EpsSimObject`'ten
sonra tanımlanmalı (EPS `sun_b`'yi t anında okusun diye). Farklı hızlar (ADCS 10 Hz, EPS 1 Hz) aynı t anında
bu sırayla çalışır.

| Okuyan | Okunan | Hangi anın değeri |
|---|---|---|
| EPS | `AttitudeState` (güneş geliş açısı) | t (ADCS bu adımda önce koştu) |
| EPS | `ThermalState` (panel/batarya sıcaklığı) | t − dt (ısıl bu adımda sonra koşar) |
| Isıl | `PowerState.heat_to_node` | t (EPS bu adımda önce koştu) |
| Isıl | `PowerState.panel_power` | t (EPS bu adımda önce koştu) |

EPS ↔ ısıl döngüsü bir adım gecikmeli açık bağlaşımdır; en küçük ısıl zaman sabiti ≫ 1 s olduğu için
hata ihmal edilebilir (T16'da kararlılık testiyle doğrulanır).

## 4. Yapılar

| Yapı | Üretici (faz, hız) | Tüketiciler | İçerik |
|---|---|---|---|
| `EnvironmentOut` | Çevre — P10, 1 Hz (T11) | ADCS, EPS, ısıl, FSW | r, v, güneş yönü/mesafe/akısı, tutulma, B (ECI), albedo, Dünya IR, β |
| `AttitudeState` | ADCS dinamiği — P30, 10 Hz (T12) | EPS, ısıl, ADCS sensörleri | q_b_i, ω (gerçek), gövdede güneş/nadir/B |
| `PowerDemand` | Her yük kendi alanını yazar — alan sahipleri §4.2 | EPS | Yük başına güç talebi (W) |
| `PowerState` | EPS — P30, 1 Hz (T15) | Isıl, faydalı yük, ADCS, FSW (kayıt) | Bus gerilimi, gerçek SoC, düğüm başına elektriksel kayıp ısı, **panel başına çekilen elektrik gücü** (§4.3), **yük anahtarı durumu** `load_enabled[]` (T18: yük atılınca 0; faydalı yük bir adım gecikmeyle okur) |
| `ThermalState` | Isıl — P30, 1 Hz (T16) | EPS, ısıl sensörleri | 10 düğüm sıcaklığı (K), ısıtıcı durumu |
| `ComponentFaults` | FaultInjector — P20, 1 Hz (T20); her saniye baştan yazar | EPS, ısıl, ADCS, faydalı yük | Bileşen arıza kancaları (nötr = 1 / 0) |
| `PayloadRequest` | Faydalı yük + iletişim — P70, 1 Hz (T17) | FSW | Görüntüleme / downlink penceresi (FSW için bilgi; verici kararı T17'de, §4.2); **`time_to_imaging`** (T18): sonraki pencereye kalan süre, pencere içinde 0, pencere yoksa < 0 — FSW nadir dönüşünü pencereden önce başlatır |
| `ModeCommand` | FSW mod yöneticisi — **P61, 1 Hz** (T18) | ADCS kontrol, faydalı yük, ısıl | Mod, yönelim hedefi, faydalı yük izni (IMAGING'de yönelim oturunca 1), ısıtıcı eşikleri (SAFE'te düşük) |
| `ActuatorCommand` | FSW kontrol yasası — **P62**, 10 Hz (T14) | ADCS dinamiği P30 (sonraki adım, ZOH) | RW tork komutu (N·m), MTQ dipol komutu (A·m²) |
| `MeasurementFrame` | Sensörler P40 (kendi kanalları) → FaultInjector P50, 10 Hz (T20) | FSW P60, telemetri P80 | `value[CH_COUNT]` — ölçülen (ve varsa bozulmuş) kanal değerleri |

### 4.1 Kanal üreticileri

Her telemetri kanalını **tek bir model** yazar (`MeasurementFrame`'e, P40 sensörler / P60 FSW / P70 faydalı yük
fazlarında). Sensör kanalları, sensörü taşıyan alt sistemindir; sensör olmayan kanallar tek tek:

| Kanal(lar) | Tür | Üretici (görev) |
|---|---|---|
| `adcs.gyro_*`, `adcs.mag_*`, `adcs.sun_*`, `adcs.sun_valid`, `adcs.rw*_speed`, `adcs.rw*_current` | sensör / bayrak | ADCS sensörleri (T13) |
| `adcs.mtq_*_cmd`, `adcs.att_err` | komut / durum | ADCS FSW: kestirim + kontrol (T14) |
| `eps.*` (akımlar, gerilimler) | sensör | EPS (T15) |
| `eps.batt_soc_est` | durum | EPS coulomb sayacı (T15) — **P60**: ölçülen (P50 sonrası) akımı entegre eder |
| `th.t_*` | sensör | Isıl (T16) |
| `th.heater_on` | bayrak | Isıl termostatı (T16) |
| `pl.state`, `pl.detector_temp`, `pl.buffer_fill` | bayrak / sensör / durum | Faydalı yük (T17) |
| **`com.tx_on`** | bayrak | **Faydalı yük + iletişim (T17)** — ADR-009 |
| `fsw.mode` | bayrak | FSW mod yöneticisi (T18) — P61 |

### 4.2 `PowerDemand` alan sahipleri

**Semantik (#53 incelemesi):** `PowerDemand.power[i]`, tüketicinin (EPS, 1 Hz) entegre ettiği aralıktaki
**ortalama güçtür** (W), anlık değer değil. EPS'den hızlı çalışan üretici (ADCS, 10 Hz) son `demand_window`
(= 1 s) içindeki alt adım güçlerinin ortalamasını yazar; komutlar adım içinde sabit olduğundan bu, [t − 1, t]
aralığının enerjisini tam verir (`EnergySeenByOneHertzEpsEqualsTrueEnergy` testi). 1 Hz üreticiler kendi
adımlarının gücünü yazar. Telemetri akımları (`adcs.rw*_current` vb.) "son örnek" olarak kalır.

| Alan | Yazan (görev) | Not |
|---|---|---|
| `LOAD_OBC` | EPS (T15) | sabit OBC gücü, EPS parametresi |
| `LOAD_ADCS` | ADCS dinamiği (T12) | RW akımları·V_bus + MTQ + elektronik |
| `LOAD_HEATER` | Isıl (T16) | termostat çıkışı × ısıtıcı gücü |
| `LOAD_PAYLOAD` | Faydalı yük (T17) | görüntüleme/bekleme gücü + **latch-up: `payload_extra_current · V_bus`** |
| `LOAD_COMMS` | **Faydalı yük + iletişim (T17)** — ADR-009 | verici açıkken iletişim gücü; SAFE modda verici kapalı |

**Birim dönüşümü:** `ComponentFaults.payload_extra_current` amper cinsindendir; faydalı yük bunu
`P = I · PowerState.bus_voltage` ile W'a çevirip `LOAD_PAYLOAD`'a ekler. P70'te okunan `bus_voltage`, aynı t
anında P30'da EPS'nin yazdığı değerdir.

### 4.3 Enerji muhasebesi (panel ↔ ısıl)

Panelin soğurduğu güneş gücünün bir kısmı elektriğe dönüşür, EPS'ye gider ve yüklerde (`heat_to_node`)
yeniden ısı olur. Aynı enerjinin iki kez sayılmaması için:

- EPS (T15) her panelden çektiği elektrik gücünü `PowerState.panel_power[p]`'ye yazar.
- Isıl (T16) gövde panellerinin gücünü panelin taşındığı yüzün soğurulan güneş gücünden düşer:
  `Q_yüz = α·k_α·S·A·max(0, n̂·ŝ)·(1 − tutulma) − Σ_{p ≠ DEP: panel_thermal_node(p) = yüz} panel_power[p] + …`
- Eşleme `panel_thermal_node()`: `PANEL_PX → TH_PX`, `PANEL_PY → TH_PY`, `PANEL_MY → TH_MY`; `PANEL_DEP → TH_PZ`
  yalnız sıcaklık içindir (aşağıdaki istisna).
- **İstisna, açılır dizi (T16):** `PANEL_DEP` menteşeyle bağlı ve ısıl olarak yalıtık; üzerine düşen güneş ısıl ağa
  hiç girmez. Bu yüzden onun gücü +Z yüzünden **düşülmez** (`ThermalParams::subtract_panel`). Elektriği gövdeye
  gerçekten yeni enerji olarak girer ve yüklerde ısı olur. `panel_thermal_node(PANEL_DEP) = TH_PZ` yalnız EPS'nin
  panel verimi için kullandığı sıcaklıktır. Gerekçe: [THERMAL_MODEL](notes/THERMAL_MODEL.md) §2.
- **Yük → düğüm eşlemesi** (`heat_to_node`) EPS'nin (T15) sorumluluğundadır ve T15'te tablolanır
  (OBC → TH_OBC, ADCS → TH_RW, ısıtıcı → TH_BATT, faydalı yük → TH_PAYLOAD, batarya I²R → TH_BATT;
  iletişim için öneri TH_OBC, aviyonik yığını).
- Sonuç: C1 (panel degradasyonu) arızasında daha az elektrik çekilir → panel yüzü daha çok ısınır; bu imza
  ([FAULT_MODEL](FAULT_MODEL.md) C1) böylece fiziksel olarak tutarlı üretilir.

### Arıza kancaları ↔ arıza aileleri ([FAULT_MODEL](FAULT_MODEL.md))

| Alan | Aile | Nötr | Uygulayan model |
|---|---|---|---|
| `panel_eta_mult[PANEL_COUNT]` | C1 solar_degradation | 1 | EPS |
| `batt_capacity_mult`, `batt_rint_mult` | C2 battery_fade | 1, 1 | EPS |
| `rw_friction_mult[RW_COUNT]` | C3 rw_friction | 1 | ADCS |
| `heater_stuck_on` | C4 heater_stuck_on | 0 | Isıl |
| `payload_extra_current` | C5 payload_latchup | 0 A | Faydalı yük (`I·V_bus` → `LOAD_PAYLOAD`, ısı) |
| `face_alpha_darkening[TH_FACE_COUNT]` | C6 coating_degradation: kalan soğurma payının kaybı d, `α' = α + d(1 − α)` (T21b) | 0 | Isıl |

Sensör ailelerinin (S1–S6) kancası ayrı bir alan değildir: FaultInjector `MeasurementFrame.value[ChannelId]`
üzerinde, sensörlerden sonra (P50) ve FSW'den önce çalışır. Bir kanalı yalnız sensörünün onu yeni yazdığı karede
değiştirir (ADCS sensörleri her 0,1 s karede, EPS ve ısıl sensörleri saniyede bir yazar); `pl.detector_temp`
P70'te yazıldığı için sensör arızası hedefi olamaz. Etiketler P80'de, telemetri paketlendikten hemen sonra aynı
anın değerleriyle yazılır. Aileler, zamanlama ve kullanım: [FAULT_INJECTOR](notes/FAULT_INJECTOR.md).

## 5. Model yazarken kontrol listesi

- [ ] Girdiler `const &` yapı, çıktı kendi yapın; başka bir yapıya yazmıyorsun.
- [ ] `init()` t = 0 çıktısını üretir; `step(dt)` [t − dt, t] aralığını entegre eder.
- [ ] Varsayılan `ComponentFaults` ile kancasız sürümle bit-aynı çıktı (FI-07 testi).
- [ ] Sensör kanalların `CH_<ilk> + indeks` ile `MeasurementFrame`'e yazılıyor; gürültü kendi `Stream`'inden.
