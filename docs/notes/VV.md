# Simülatör doğrulama (V&V) — bağlaşım matrisi ve akıl sağlığı (T1A)

Kod: `tests/cpp/test_coupling.cc` (C++ bağlaşım testleri), `python/satood/vv.py` + `tests/python/test_vv.py`
(telemetri akıl sağlığı), `notebooks/T1A_nominal_sanity.ipynb` (grafik defteri). Gereksinim: SIM-11
(ARCHITECTURE §4.4'teki her bağlaşım en az bir testle doğrulanır).

## 1. Yöntem: aynı tohumlu karşı-olgusal test

Birim testleri her modeli tek başına, elle verilen girdilerle sınar. Bağlaşım testleri ise modeller **arasındaki
okları** bağlaşık sistemde (`Spacecraft`, T19; Trick koşusuyla bit-aynı) sınar. Her test iki koşu yapar:

- **referans** koşu ve **müdahale** koşusu; ikisi arasında yalnız okun **kaynak** tarafında tek bir şey farklı
  (bir bileşen arıza kancası — C1 … C6 — ya da bir parametre: LTAN, OBC gücü, başlangıç SoC'si);
- tohum, başlangıç durumu ve bütün rastgele çekişler aynı olduğu için hedef taraftaki fark **yalnız o oktan**
  gelebilir; sensör gürültüsü testi bulandırmaz;
- hedefte beklenen **yön** her zaman, model denklemi izin verdiğinde **büyüklük** de sınanır (ör. C1 → şarj hızı
  oranı, latch-up → `I · V_bus`, η(T) → `1 + η_T ΔT`).

Bir testin gerçekten bir oku sınadığını göstermek için **mutasyon**: modelde o bağlantı geçici olarak koparılır
(kod değişikliği commit edilmez), test kırılmalı. Mutasyon betiği yereldir; sonuçlar §2'de.

## 2. Bağlaşım matrisi → testler → mutasyon sonuçları

| Satır (ARCHITECTURE §4.4) | Test (`Coupling.*`) | Ne sınanıyor | Koparılan bağlantı (mutasyon) → kıran testler |
|---|---|---|---|
| Yörünge → EPS | `OrbitToEps_EclipseCutsEveryPanelAndSunlightRestoresIt`, `OrbitToEps_DawnDuskOrbitHasNoEclipseAndMoreEnergy` | tutulmada 4 panel gücü tam 0, güneşte > 10 W; LTAN 18:00 (β = +74°): tutulma 0, mevcut güç ≥ 1,3× | M1 panel gücünde `(1 − eclipse)` yok → 2 test; M3 LTAN yok sayılıyor → 6 test |
| Yörünge → Isıl | `OrbitToThermal_EclipseRemovesSolarHeatAndCoolsTheSunFace`, `OrbitToThermal_WithoutEclipseTheBodyRunsWarmer` | tutulmada soğurulan güneş tam 0; +Z tutulmada > 10 K soğur, sonra ısınır; tutulmasız yörüngede gövde > 2 K sıcak, ısıtıcı hiç çalışmaz | M2 doğrudan güneşte `(1 − eclipse)` yok → 4 test |
| ADCS → EPS | `AdcsToEps_DeployablePowerFollowsTheIncidenceAngleTheAdcsSets`, `AdcsToEps_WheelFrictionRaisesTheAdcsLoad` | açılır dizi gücü / (cos geliş · akı) görüntüleme dönüşü boyunca %3 içinde sabit (cos 0,7'nin altına iniyor); C3 sürtünme ×5 → ADCS yükü ↑ ve toplam yükteki artış ADCS'ninki | M4 EPS sabit güneş vektörü → 3 test; M5 ADCS talebi okunmuyor → 2 test |
| ADCS → Isıl | `AdcsToThermal_ExtraWheelPowerWarmsTheWheelNode` | C3 sürtünme ×5 → RW düğümüne giden ısı ↑, RW düğümü sıcak ve faydalı yük düğümünden daha çok ısınır | M6 ADCS ısısı OBC düğümüne → 1 test |
| EPS → Isıl | `EpsToThermal_ObcPowerArrivesAsHeatAtTheObcNode`, `EpsToThermal_StuckHeaterHeatsTheBattery` | OBC +1 W → OBC düğümüne +1,0 ± 0,1 W ısı, > 0,5 K sıcak; C4 → ısıtıcı yükü sürekli tam güç, batarya düğümüne ≥ ısıtıcı gücü, > 5 K sıcak | M7 ısıl `heat_to_node`'u yok sayıyor → 5 bağlaşım + 2 sistem testi |
| Isıl → EPS | `ThermalToEps_HotterSunFaceLowersDeployableEfficiency`, `ThermalToEps_WarmerBatteryHasLowerResistance` | C6 +Z α ×1,5 → +Z ısınır, açılır dizi gücü `1 + η_T ΔT` oranında düşer (2e-3 içinde); C4 ile ısınan batarya → paket R0 düşer | M8 η(T) sıcaklıktan bağımsız → 1 test; M9 R0(T) sıcaklıktan bağımsız → 1 test |
| Faydalı yük → ADCS | `PayloadToAdcs_ImagingWindowsCommandNadirPointing` | pencerede komut nadir ve kamera ekseni nadire < 1°; pencere yokken hiç nadir yok | M10 mod yöneticisi görüntüleme talebini görmüyor → 4 bağlaşım + 4 sistem testi |
| Faydalı yük → EPS/Isıl | `PayloadToEpsAndThermal_LatchUpDrawsPowerAndHeatsThePayload`, `PayloadToEps_ImagingRaisesThePayloadLoad` | C5 0,3 A → faydalı yük yükü +0,3 · V_bus, faydalı yük düğümü ve dedektör > 1 K sıcak; görüntülemede yük = görüntüleme gücü, dışında bekleme gücü | M11 latch-up gücü talebe eklenmiyor → 1 test |
| EPS → FSW | `EpsToFsw_SafeIsEnteredExactlyBelowTheChargeThreshold` | SoC eşiğin 0,02 üstünde: SAFE yok; 0,01 altında: ≤ 10 s'de SAFE, faydalı yük kapalı, EPS ona güç vermiyor | M12 SoC ile SAFE girişi yok → 1 bağlaşım + 1 sistem testi |
| (§4.4 örneği) C1 | `HalfPanelDegradationLowersTheChargeRateByTheExpectedRatio` | bütün panellerde %50 bozulma: üretim tam yarı (%1), şarj hızı oranı `(η·G/2 − L)/(η·G − L)` ± 0,05 | M13 bozulma kancası yok sayılıyor → 1 test |
| P30 sırası (INTERFACES §3) | `ThermalSeesThePanelPowerEpsDrewInTheSameSecond` | her 1 Hz adımda ısılın yüzden düştüğü güç = EPS'in **aynı saniyede** çektiği güç (> 300 anlamlı örnek) | M14 ısıl EPS'ten önce → 1 test (bu mutasyon #71 incelemesinde 141 testin hiçbirini kırmıyordu) |

Mutasyonların 14'ü de en az bir test tarafından yakalanıyor. Toplam süre ~0,9 s (Release).

**Mutasyonda görülen bir ayrıntı (hata değil):** `ModeManager::step`'te `imaging_due = request.imaging_window ||
(0 ≤ time_to_imaging ≤ lead)`. Pencere içinde `time_to_imaging = 0` olduğu için ilk terim gereksiz; yalnız onu
koparan mutasyon hiçbir testi kırmıyor, ikisini birden koparan kırıyor. Okunurluk için kalabilir.

## 3. SIM-06 … SIM-10: mevcut birim testleri

| Gereksinim | Testler |
|---|---|
| SIM-06 EPS | `tests/cpp/test_eps.cc` (17 test: panel geometrisi, OCV, ECM, yük atma, ölü bus histerezisi, C1/C2 kancaları) |
| SIM-07 enerji dengesi | `Eps.Sim07OrbitEnergyBalanceWithinOnePercent`, `Eps.EveryStepPanelPowerEqualsHeatPlusStoredEnergyChange` |
| SIM-08 ısıl | `tests/cpp/test_thermal.cc` (14 test: görüş faktörü, tutulma, albedo, enerji korunumu, termostat, periyodik denge profili) |
| SIM-09 faydalı yük | `tests/cpp/test_payload.cc` (15 test: pencereler, tampon, downlink, latch-up, t = 0 talebi) |
| SIM-10 FSW modları | `tests/cpp/test_mode_manager.cc` (14 test), `System.LowBatteryEntersSafeShedsThePayloadAndRecovers` |

## 4. Telemetri akıl sağlığı (nominal koşu)

`satood.vv.sanity_checks` 13 kontrol (tohum 1, iki yörünge, 2026-11-16, hepsi geçiyor): tutulma oranı 0,370
(analitik silindirik 0,372); tutulmada panel akımları < 2σ_ref; SoC 0,800 … 0,991; SAFE yok; bus ≥ 7,9 V (FSW
eşiği 6,6 V); görüntüleme 600 s, hepsi güneşte; görüntülemede faydalı yük akımı 0,61 A (bekleme 0,06 A); iki geçişin
sonunda tampon boş; ısıtıcı doymamış: görev oranı %7,7 (iki yörüngede henüz soğuyor); 50 kanalın 50'si aralıkta.
13 kontrolün her birinin kendi ihlalini yakaladığı `tests/python/test_vv.py`'de sınanıyor (bir test, listenin bütün
kontrolleri kapsadığını da denetliyor). Grafikler ve "beklenen / görülen"
notları: `notebooks/T1A_nominal_sanity.ipynb`.

## 5. Bu görevde düzeltilenler

- **t = 0 satırı tutarlılığı (#71 incelemesi):** EPS t = 0 çalışma noktasını faydalı yükün talebinden önce
  hesaplıyordu; `pl.state` = STANDBY iken `eps.payload_current` = 0 çıkıyordu. `Payload::init` artık bekleme gücü
  talebini yazıyor ve EPS'ten önce koşuyor (S_define: payload init P5, EPS init P6; `Spacecraft::init` aynı sıra) —
  ısılın ısıtıcı talebini EPS'ten önce (P4) yazmasıyla aynı kalıp. `make run-nominal`: Trick = `Spacecraft`, 50 kanal,
  her satır bit-aynı. Testler: `Payload.InitWritesTheStandbyDemandForTheEpsInitialOperatingPoint`,
  `System.TimeZeroTelemetryIsTheInitialState` genişletildi.
- **Bağlaşık ısıl denge:** THERMAL_MODEL §4'e bağlaşık sistem tablosu (iç düğümler ~1–2 K soğuk, ısıtıcı %73).

## 6. Sınırlamalar

- Testler tek tohumla (1) koşuyor; büyüklük toleransları bu tohumdaki gözlemle değil model denklemiyle konuldu,
  ama başka tohumlarda yönelim gürültüsü küçük farklar yaratabilir.
- β taraması yalnız iki noktada (LTAN 10:30 ve 18:00); E5 operasyonel kayma deneyleri (T22) daha geniş tarayacak.
- Bağlaşım testleri **nominal** okları sınıyor; arıza **imzalarının** (aile başına hangi kanallar, ne kadar) sınanması
  T21b ve T31'in işi.
