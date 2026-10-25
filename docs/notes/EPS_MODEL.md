# EPS modeli — denklemler, parametreler, doğrulama (T15)

Kod: `sim/models/eps/` (`Eps`, `EpsParams`) · Testler: `tests/cpp/test_eps.cc` · Arayüz: [INTERFACES](../INTERFACES.md)
§3–§4.3 · S_define bağlantısı T19'da (bu PR yalnız `##include` ekler).

## 1. Job'lar ve zaman semantiği

| Job | Faz / hız | Okur | Yazar |
|---|---|---|---|
| `init` | initialization | env, att, thermal | `demand.power[LOAD_OBC]`, `PowerState` (t = 0 çalışma noktası) |
| `step(dt)` | P30 (1.0, 1.0), ADCS'den sonra | env, att (t), thermal (t − dt), faults, demand (aralık ortalaması) | `PowerState`, `LOAD_OBC` |
| `measure` | P40 (1.0), t = 0'dan | iç durum | 13 `eps.*` sensör kanalı |
| `count(dt)` | P60 (1.0), t = 0'dan | `meas[eps.batt_current]` (P50 arızalarından **sonra**) | `eps.batt_soc_est` |

`step`, [t − dt, t] aralığı için tek bir çalışma noktası kurar. Güneş geometrisi t'den, ısıl durum t − dt'den
gelir, batarya akımı aralık boyunca sabittir (ZOH). Batarya durumu (SoC, V_rc) bu akımla analitik ilerletilir.

## 2. Denklemler

**Paneller** (+X, +Y, −Y gövde; açılır dizi +Z normalli, ısıl olarak TH_PZ):
```
P_i = η(T_i) · A_i · S · max(0, n̂_i·ŝ_b) · (1 − ecl) · k_i,     η(T) = η₀ [1 + β_T (T − 301,15 K)]
```
`k_i = faults.panel_eta_mult[i]` (C1), `T_i = thermal.temp[panel_thermal_node(i)]`, `S = env.solar_flux`.
*Neden sıcak panel daha az üretir?* Yarıiletkenin bant aralığı sıcaklıkla daralır. Bu yüzden kısa devre akımı
biraz artar (+0,24 mA/K), açık devre ve maksimum güç gerilimi ise çok daha hızlı düşer (−6,7 mV/K). Net etki
maksimum güçte −0,23 %/K. Tutulmadan çıkan soğuk panel bu yüzden ilk dakikalarda nominalden fazla üretir.

**MPPT + bus (doğrudan enerji transferi):** bus gerilimi = batarya terminal gerilimi. Bus dengesi:
```
η_mppt · P_çekilen = P_yük + P_batarya,      P_batarya = (E + R0·I)·I,   E = Ns·OCV(SoC) + V_rc
⇒ I = 2 P_net / (E + √(E² + 4 R0 P_net))      (R0·I² + E·I − P_net = 0'ın sayısal olarak kararlı kökü)
```
**Şarj sınırları ve kısma (curtailment):** I ≤ `charge_current_max` (CC) ve aralık **sonundaki** terminal gerilimi
≤ Ns·4,2 V (CV). Batarya gerilimi aralık boyunca yükselmeye devam ettiği için CV sınırı uç gerilime göre çözülür:
`V_son(I) ≈ Ns(OCV + OCV′·I·dt/Q) + V_rc0·a + R_ct(1 − a)·I + R0·I`, `a = e^{−dt/τ}`. Bataryanın alamadığı fazlalık
panellerden **çekilmez** (MPPT maksimum güç noktasından uzaklaşır). Yani `panel_power` gerçekten çekilen güçtür ve
ısıl model yalnız bunu yüzden düşer (INTERFACES §4.3).

**Batarya (2S2P Li-ion, eşdeğer devre):** `V_term = Ns·OCV(SoC) + V_rc + R0·I` (I > 0 şarj).
- OCV: hücre başına 11 noktalı parçalı doğrusal tablo (3,00–4,20 V). Depolanan kimyasal enerji
  `Q·Ns·∫₀^SoC OCV ds` analitik hesaplanır (`cell_ocv_integral`).
- `R0(T)` ve `R_ct(T)` Arrhenius: `R(T) = R_ref·exp[(Ea/R)(1/T − 1/T_ref)]`. Ohmik kısım sıcaklığa az, yük
  aktarımı (RC) çok duyarlıdır. Soğukta aynı yükte gerilim düşüşü artar.
- RC çifti sabit akımda kesin çözüm: `V_rc(t) = V_∞ + (V_0 − V_∞)e^{−t/τ}`, `V_∞ = I·R_ct`, `τ = R_ct·C`.
- Kancalar (C2): kapasite × `batt_capacity_mult`, R0 ve R_ct × `batt_rint_mult`.
- SoC ∈ [0, 1]. Düşük gerilim koruması **gerçek** SoC < `soc_min` iken ısıtıcı, faydalı yük ve iletişimi keser,
  `soc_min + shed_hysteresis` üstünde geri bağlar. OBC ve ADCS hayatta kalma yükleri olarak açık kalır. Batarya
  aralığı taşıyamazsa (SoC 0'ın altına düşecekse) bütün yükler kesilir (`SHED_ALL`, "ölü bus").

**Kayıplar → ısıl düğüm (`heat_to_node`), INTERFACES §4.3:**

| Kaynak | Düğüm | Not |
|---|---|---|
| OBC yükü | TH_OBC | |
| ADCS yükü | TH_RW | Teker kinetik enerjisi değişimi ihmal (< 0,1 W) |
| Isıtıcı | TH_BATT | |
| Faydalı yük (+ latch-up akımı) | TH_PAYLOAD | |
| İletişim | TH_OBC | Aviyonik yığını. Yayılan RF gücü uydudan çıkar (T17'de `P_RF` olarak düşülecek) |
| MPPT kaybı `(1 − η_mppt)·P_çekilen` | TH_OBC | EPS kartı aviyonik yığınında |
| Batarya `R0·I²` + R_ct kaybı | TH_BATT | R_ct kaybı `∫V_rc²/R_ct dt` analitik |

**Enerji muhasebesi** (her adım, test 1e-9 W): `Σ panel_power = Σ heat_to_node + dE_bat/dt`.

**Coulomb sayacı** (`eps.batt_soc_est`): `SoC_tah(t+dt) = SoC_tah(t) + I_ölçülen(t)·dt / Q_nominal`.
*Neden kayar?* (1) Akım sensörünün sabit ofseti ve gürültüsü zamanla toplanır. Hata hiç sönmez, rastgele yürüyüşle
büyür. (2) Sayaç bataryanın **nominal** kapasitesini varsayar, yaşlanmayı bilmez (C2'de gerçek SoC daha hızlı
salınır). (3) P50'deki akım-sensörü arızası (S2 drift, S1 bias) sayaca girer ve SoC tahminine **birikerek** yayılır.
Gerçek uçuş yazılımı da ölçtüğünü entegre eder. Bu, arıza imzasının bağlaşık kanallara doğal yayılmasıdır.

**Sensörler** (`Stream::Eps`): 4 panel akımı, bus ve batarya gerilimi (iki ayrı sensör), batarya akımı
(+ sabit ofset), toplam ve 5 yük akımı. Gürültü her çağrıda koşulsuz çekilir (determinizm, T13 deseni).

## 3. Parametreler

| Parametre | Değer | Kaynak / gerekçe |
|---|---|---|
| Hücre | Azur Space 3G30 Advanced, 30,18 cm² | AZUR SPACE veri sayfası DB 00010891-01 (3G30C-Advanced 4×8) |
| η₀ (BOL, AM0, 28 °C) | 0,295 | aynı veri sayfası: η = %29,5 @ 1367 W/m², 28 °C |
| β_T | −0,0023 1/K | aynı veri sayfası: ΔVmp/ΔT = −6,7 mV/°C (Vmp = 2411 mV), ΔImp/ΔT = +0,24 mA/°C (Imp = 504 mA) → ΔPmp/Pmp = −6,7/2411 + 0,24/504 = −0,23 %/K |
| Panel alanı | gövde 6 hücre (0,0181 m²), açılır dizi 2×6 hücre (0,0362 m²) | Tasarım seçimi: 3U yan yüzü 6–7 hücre alır. Tam güneşte +X ≈ 7,3 W (≈ 0,9 A), açılır dizi ≈ 14,5 W → `channels.yaml` aralıklarıyla tutarlı |
| η_mppt | 0,92 | NanoAvionics EPS: "MPPT converter efficiency up to 96 %" (en iyi nokta). Kısmi yük ve kablo kaybı payıyla 0,92 |
| Batarya | 2S2P, 2,6 Ah/hücre → 7,4 V, 5,2 Ah | ARCHITECTURE §4.1. GomSpace NanoPower 2600 mAh 18650 hücre veri sayfası |
| R0_ref (25 °C) | 0,070 Ω/hücre → paket 0,070 Ω (2S2P) | GomSpace 2600 mAh hücre veri sayfası (2018): iç empedans 70 mΩ |
| R0 aktivasyonu | Ea/R = 1500 K (≈ 0,13 eV) | SEI iyonik iletkenliğinin aktivasyon enerjisi 0,13 eV (ticari 18650 LiCoO₂). Sandia ölçümleri ohmik direncin sıcaklığa az bağlı olduğunu gösteriyor |
| R_ct_ref, Ea/R | 0,030 Ω/hücre, 5000 K | Sandia: arayüz empedansı 35 °C → −20 °C arasında 10–100 kat artar → Ea/R = ln(10…100)/(1/253 − 1/308) ≈ 3300–6500 K. Orta değer |
| C_rc | 1500 F/hücre (τ = 45 s) | Tek-RC ECM'lerde tipik polarizasyon zaman sabiti onlarca saniye. **T30'da nominal veriden doğrulanacak** |
| OCV tablosu | 3,00 / 3,45 / 3,58 / 3,65 / 3,71 / 3,77 / 3,84 / 3,92 / 4,00 / 4,08 / 4,20 V | Tipik NMC/LCO 18650 eğrisinin %10 adımlı **yaklaşık** okuması (Aalborg Ü. 18650 NMC ölçümleriyle aynı biçim: alt %10'da dik, ortada düz). Ölçülmüş tablo değil, sınırlama |
| CC şarj sınırı | 2,6 A (0,5C) | 18650 hücre veri sayfalarında standart şarj 0,5C |
| CV sınırı | 4,20 V/hücre | Li-ion standart |
| soc_min / histerezis | 0,20 / 0,05 | Tasarım seçimi: FSW SAFE eşiğinin (T18) altında donanım koruması |
| OBC gücü | 1,0 W | `eps.obc_current` aralığı 0,05–0,2 A @ 7,4 V → 0,4–1,5 W. Tipik CubeSat OBC |
| Sensör gürültüsü | `channels.yaml` `sigma_ref` (panel 5 mA, açılır 8 mA, gerilim 10 mV, batarya akımı 10 mA, yük akımları 2 mA) | ADR-005: σ_ref ile tutarlı |
| Akım sensörü ofseti | σ = 2 mA | Tasarım seçimi: kalibrasyon sonrası küçük ofset. Bir yörüngede ~3·10⁻⁴ SoC kayması |

Kaynak bağlantıları: [AZUR 3G30 4×8 veri sayfası](https://www.azurspace.com/media/uploads/file_links/file/bdb_00010891-01-00_tj3g30-advanced_4x8.pdf),
[GomSpace 2600 mAh hücre](https://gomspace.com/UserFiles/Subsystems/datasheet/gs-ds-nanopower-battery_2600mAh.pdf),
[NanoAvionics EPS](https://nanoavionics.com/cubesat-components/electrical-power-system/),
[Sandia, ohmik/arayüz empedansı](https://www.osti.gov/biblio/756067),
[Aalborg Ü. 18650 NMC OCV](https://vbn.aau.dk/ws/files/391571043/SD_008036r.pdf).

## 4. Doğrulama (`test_eps.cc`)

| Kontrol | Sonuç |
|---|---|
| Güneşe dik +X paneli (elle hesap) | 0,295 × 0,0181 × 1361 = 7,267 W, 1e-12 içinde. 60°'de cos yasası, +40 K'de −%9,2 |
| Tutulma | tüm panel gücü ve akımı tam 0 |
| **SIM-07** (1 yörünge, 35 dk tutulma, 5,5 W yük) | `∫P_in − ∫P_yük − ΔE_bat − ∫kayıp` = −0,23 J / 39,9 kJ akış → **6·10⁻⁶** (gereksinim < %1) |
| Adım başına enerji muhasebesi (yuvarlanan güneş, tutulma, kısma) | 4000 adım, < 1e-9 W |
| Şarj sonu | I ≤ 2,6 A; uç gerilim ≤ 8,4 V; CV fazında akım ilk değerin < %20'sine düşer; fazlalık kısılır |
| Düşük SoC'de ağır yük | SoC ≥ 0, yük atma devreye girer, faydalı yük 0 W |
| Soğuk batarya (−10 °C) | aynı yükte gerilim düşüşü 25 °C'ye göre > 2 kat |
| FI-07 | varsayılan `ComponentFaults` ile kancasız formüller bit-aynı; bozulup `reset()` edilmiş kancalar varsayılanla 3000 adım bit-aynı (tüm kanallar) |
| C1 kancası | panel çarpanı 0,5 → panel gücü tam yarı, akım %1 içinde yarı (bus gerilimi ~30 mV değişir) |
| C2 kancası | kapasite 0,7 → yörünge SoC salınımı ×1,42 (beklenen 1/0,7 = 1,43) |
| Coulomb sayacı | 1 A ölçümle doğrusal entegrasyon. Sağlıklı yörüngede |tahmin − gerçek| = 7·10⁻⁴; C2 (0,7) yörüngesinde 0,047 |
| Sensörler | aynı tohum → bit-aynı; yalnız `eps.*` sensör kanallarına yazar |

## 5. Varsayımlar ve sınırlamalar (bildiride belirtilecek)
- Panel I–V eğrisi yok. MPPT her zaman maksimum güç noktasında (kısma dışında). Gölgeleme ve albedo katkısı yok
  (albedo nadir yüzlere birkaç % ekler, v1'de ihmal).
- Açılır dizinin ayrı ısıl düğümü yok, +Z yüz sıcaklığı kullanılır. Isıl modelde açılır dizi gücünün +Z yüzünden
  düşülmesi T16'da karara bağlanacak (PR #50 notu).
- OCV tablosu yaklaşık; histerezis, entropik ısı ve kapasitenin sıcaklığa bağımlılığı yok. Yaşlanma yalnız
  arıza kancasıyla.
- Bus = batarya (DET). Dönüştürücü verimi sabit, yüke bağlı değil.
- Yük atma gerçek SoC'yi izleyen donanım karşılaştırıcısı varsayar. FSW'nin SAFE kararı (T18) tahmini SoC'yi kullanır.
