# EPS modeli — denklemler, parametreler, doğrulama (T15)

Kod: `sim/models/eps/` (`Eps`, `EpsParams`) · Testler: `tests/cpp/test_eps.cc` · Arayüz: [INTERFACES](../INTERFACES.md)
§3–§4.3 · S_define bağlantısı T19'da yapıldı (`EpsSimObject`: P30 step, P40 measure, P60 count; [INTEGRATION](INTEGRATION.md)).

## 1. Job'lar ve zaman semantiği

| Job | Faz / hız | Okur | Yazar |
|---|---|---|---|
| `init` | initialization | env, att, thermal | `demand.power[LOAD_OBC]`, `PowerState` (t = 0 çalışma noktası) |
| `step(dt)` | P30 (1.0, 1.0), ADCS'den sonra | env, att (t), thermal (t − dt), faults, demand (aralık ortalaması) | `PowerState`, `LOAD_OBC` |
| `measure` | P40 (1.0), t = 0'dan | iç durum | 13 `eps.*` sensör kanalı |
| `count(dt)` | P60 (1.0), t = 0'dan | `meas[eps.batt_current]` (P50 arızalarından **sonra**) | `eps.batt_soc_est` |

`step`, [t − dt, t] aralığı için tek bir çalışma noktası kurar. Güneş geometrisi t'den, ısıl durum t − dt'den
gelir, batarya akımı aralık boyunca sabittir (ZOH). Batarya durumu (SoC, V_rc) bu akımla analitik ilerletilir.
Bus dengesi bu yüzden aralığın **ortalama** EMF'i ile kurulur (§2), başlangıçtaki EMF ile değil.

## 2. Denklemler

**Paneller** (+X, +Y, −Y gövde; açılır dizi +Z normalli, ısıl olarak TH_PZ):
```
P_i = η(T_i) · A_i · S · max(0, n̂_i·ŝ_b) · (1 − ecl) · k_i,     η(T) = η₀ [1 + β_T (T − 301,15 K)]
```
`k_i = faults.panel_eta_mult[i]` (C1), `T_i = thermal.temp[panel_thermal_node(i)]`, `S = env.solar_flux`.
*Neden sıcak panel daha az üretir?* Yarıiletkenin bant aralığı sıcaklıkla daralır. Bu yüzden kısa devre akımı
biraz artar (+0,24 mA/K), açık devre ve maksimum güç gerilimi ise çok daha hızlı düşer (−6,7 mV/K). Net etki
maksimum güçte −0,23 %/K. Tutulmadan çıkan soğuk panel bu yüzden ilk dakikalarda nominalden fazla üretir.

**MPPT + bus (doğrudan enerji transferi):** bus gerilimi = batarya terminal gerilimi. Bus dengesi aralık
ortalamasıyla yazılır:
```
η_mppt · P_çekilen = P_yük + P_batarya,      P_batarya = (Ē + R0·I)·I,   Ē = ⟨Ns·OCV(SoC(t)) + V_rc(t)⟩_aralık
Ē = E₀ + k·I,   E₀ = Ns·OCV(SoC₀) + V_rc0·b,   b = τ(1 − e^{−dt/τ})/dt,   k = Ns·OCV′·dt/(2Q) + R_ct(1 − b)
⇒ I = 2 P_net / (E₀ + √(E₀² + 4 (R0 + k) P_net))      ((R0 + k)·I² + E₀·I − P_net = 0'ın kararlı kökü)
```
*Neden ortalama EMF?* Akım aralık boyunca sabit, ama SoC (dolayısıyla OCV) ve V_rc aralık içinde değişir. Aralığın
başındaki EMF kullanılırsa terminal enerjisi `(E(0) + R0 I) I dt` ile gerçek `∫(E(t) + R0 I) I dt` arasında fark
kalır: ilk sürümde bu fark adım başına 5,6·10⁻⁴ W (yuvarlanan güneş) ile 1,2·10⁻³ W (derin deşarj) arasındaydı. OCV
segment üzerinde doğrusal, RC çifti de tam çözümlü olduğu için ortalama kapalı biçimde yazılır ve ikinci derece
denklemde R0 yerine `R0 + k` kullanılır. Böylece terminal enerjisi = `stored_energy()` değişimi + R0 ve R_ct kayıpları,
yuvarlama hatası düzeyinde (≤ 5·10⁻¹¹ W). Tek istisna SoC'nin aralık içinde bir OCV kırılma noktasını geçtiği
adımlar: eğim aralığın ortasında değişir, artık ≤ 2,6·10⁻⁵ W kalır (ölçülen; test eşiği 5·10⁻⁵ W). OCV′ için SoC'nin
hareket ettiği segment seçilir (kırılma noktasında şarjda üstteki, deşarjda alttaki; `ocv_slope`).

**Panel akımı** (`panel_current`, `eps.sa_*_current`) bus'a indirgenmiş akımdır: `I_i = η_mppt·P_i / V_bus`.
T15 görev tanımındaki `I = P/V_bus`'tan farklı olarak MPPT verimi dahildir. Gerekçe: DET mimarisinde panel akım
sensörü MPPT çıkışında (bus tarafında) durur; böylece Kirchhoff'la `Σ I_i = I_bat + Σ I_yük` olur. Panel tarafı akım
(hücre gerilimi × seri hücre sayısı) modellenmez.
**Şarj sınırları ve kısma (curtailment):** I ≤ `charge_current_max` (CC) ve aralık **sonundaki** terminal gerilimi
≤ Ns·4,2 V (CV). Batarya gerilimi aralık boyunca yükselmeye devam ettiği için CV sınırı uç gerilime göre çözülür:
`V_son(I) ≈ Ns(OCV + OCV′·I·dt/Q) + V_rc0·a + R_ct(1 − a)·I + R0·I`, `a = e^{−dt/τ}`. Bataryanın alamadığı fazlalık
panellerden **çekilmez** (MPPT maksimum güç noktasından uzaklaşır). Yani `panel_power` gerçekten çekilen güçtür ve
ısıl model yalnız bunu yüzden düşer (INTERFACES §4.3).

**Batarya (2S2P Li-ion, eşdeğer devre):** `V_term = Ns·OCV(SoC) + V_rc + R0·I` (I > 0 şarj).
- OCV: hücre başına 11 noktalı parçalı doğrusal tablo (3,00–4,20 V). Depolanan kimyasal enerji
  `Q·Ns·∫₀^SoC OCV ds` analitik hesaplanır (`cell_ocv_integral`).
- `R0(T)` ve `R_ct(T)` Arrhenius: `R(T) = R_ref·exp[(Ea/R)(1/T − 1/T_ref)]`. Ohmik kısım sıcaklığa az, yük
  aktarımı (RC) çok duyarlıdır: 35 → −20 °C arasında R0 ×1,33, R_ct ×34. Soğukta aynı yükte gerilim düşüşü artar;
  artışın neredeyse tamamı R_ct'den gelir.
- RC çifti sabit akımda kesin çözüm: `V_rc(t) = V_∞ + (V_0 − V_∞)e^{−t/τ}`, `V_∞ = I·R_ct`, `τ = R_ct·C`.
- Kancalar (C2): kapasite × `batt_capacity_mult`, R0 ve R_ct × `batt_rint_mult`.
- SoC ∈ [0, 1]. Düşük gerilim koruması **gerçek** SoC < `soc_min` iken ısıtıcı, faydalı yük ve iletişimi keser,
  `soc_min + shed_hysteresis` üstünde geri bağlar. OBC ve ADCS hayatta kalma yükleri olarak açık kalır. Batarya
  aralığı taşıyamazsa (SoC 0'ın altına düşecekse) bütün yükler kesilir (`SHED_ALL`, "ölü bus").
- Ölü bus histerezisi: `SHED_ALL`'dan ancak SoC ≥ `dead_bus_reconnect` (0,02) olunca çıkılır. Histerezis olmadan
  SoC ≈ 0'da zayıf güneşte OBC/ADCS her adımda açılıp kapanıyordu (bir adım şarj, bir adım boşalma). Şimdi bir
  döngü ~2500 s şarj + ~1400 s boşalma sürer (test `DeadBusDoesNotToggleLoadsEveryInterval`). Hangi yükün atıldığı
  `PowerState.load_enabled[]` ile yayımlanır (T18; test `LoadSwitchStateIsPublishedForThePayloadModel`): faydalı
  yük modeli anahtarı açık bir yükle çekim yapmaz ya da veri indirmez ([FSW_MODES](FSW_MODES.md)).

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

**Enerji muhasebesi** (her adım): `Σ panel_power = Σ heat_to_node + ΔE_bat/dt`, `E_bat = stored_energy()`.
Test `stored_energy()`'yi adımdan önce ve sonra **kendisi** okur; `p_batt_stored`'a güvenmez (o da artık
`stored_energy()` farkıdır, `terminal − kayıp` değil). Eşik: OCV kırılma noktasını geçmeyen adımlarda 1e-9 W, geçen
adımlarda 5e-5 W. Mutasyon kontrolü: R0·I² ya da R_ct kaybı silinince veya başlangıç EMF'ine dönülünce test kırılır.

**Coulomb sayacı** (`eps.batt_soc_est`): `SoC_tah(t+dt) = SoC_tah(t) + I_ölçülen(t)·dt / Q_nominal`.
*Neden kayar?* (1) Akım sensörünün sabit ofseti ve gürültüsü zamanla toplanır. Hata hiç sönmez, rastgele yürüyüşle
büyür. (2) Sayaç bataryanın **nominal** kapasitesini varsayar, yaşlanmayı bilmez (C2'de gerçek SoC daha hızlı
salınır). (3) P50'deki akım-sensörü arızası (S2 drift, S1 bias) sayaca girer ve SoC tahminine **birikerek** yayılır.
Gerçek uçuş yazılımı da ölçtüğünü entegre eder. Bu, arıza imzasının bağlaşık kanallara doğal yayılmasıdır.

**Sensörler** (`Stream::Eps`): 4 panel akımı, bus ve batarya gerilimi (iki ayrı sensör), batarya akımı
(+ sabit ofset), toplam ve 5 yük akımı. Gürültü her çağrıda koşulsuz çekilir (determinizm, T13 deseni).
Her kanalın gürültü σ'sı `channels.yaml` `sigma_ref` ile aynıdır (yük akımları kanal kanal, §3).

## 3. Parametreler

| Parametre | Değer | Kaynak / gerekçe |
|---|---|---|
| Hücre | Azur Space 3G30 Advanced, 30,18 cm² | AZUR SPACE veri sayfası DB 00010891-01 (3G30C-Advanced 4×8) |
| η₀ (BOL, AM0, 28 °C) | 0,292 | aynı veri sayfası: camlı hücre (CIC: kapak camı + ara bağlantılar) %29,2. Çıplak hücre %29,5; uçuşta CIC kullanılır |
| β_T | −0,0023 1/K | aynı veri sayfası: ΔVmp/ΔT = −6,7 mV/°C (Vmp = 2411 mV), ΔImp/ΔT = +0,24 mA/°C (Imp = 504 mA) → ΔPmp/Pmp = −6,7/2411 + 0,24/504 = −0,23 %/K |
| Panel alanı | +X 16, ±Y 8'er, açılır dizi 2 × 6 hücre | 6U platform, §3.1 |
| η_mppt | 0,92 | NanoAvionics EPS: "MPPT converter efficiency up to 96 %" (en iyi nokta). Kısmi yük ve kablo kaybı payıyla 0,92 |
| Batarya | 2S2P, 2,6 Ah/hücre → 7,4 V, 5,2 Ah | ARCHITECTURE §4.1. GomSpace NanoPower Battery veri sayfası, belge no. DS 1017178, rev. 2.0 (2019): 2600 mAh 18650 hücre |
| R0_ref (25 °C) | 0,070 Ω/hücre → paket 0,070 Ω (2S2P) | GomSpace NanoPower Battery veri sayfası rev. 1.7 (6 Nisan 2018): hücre iç empedansı 70 mΩ (rev. 2.0'daki tabloyla ayrıca karşılaştırılmadı) |
| R0 aktivasyonu | Ea/R = 400 K | **Tasarım seçimi; sayısal kaynağı yok.** Sandia raporu ohmik direncin 35 → −20 °C arasında az değiştiğini, değişimin asıl arayüz (yük aktarımı) empedansında olduğunu bildiriyor. 400 K bu aralıkta ×1,33 verir: "az" ile tutarlı ve R_ct'nin ×34'üne göre küçük. İlk sürümdeki 1500 K (×2,9) ve "0,13 eV" atfı kaynaksızdı, kaldırıldı. T30'da nominal veri/literatürle yeniden değerlendirilecek |
| R_ct_ref, Ea/R | 0,030 Ω/hücre, 5000 K | Sandia: arayüz empedansı 35 °C → −20 °C arasında 10–100 kat artar → Ea/R = ln(10…100)/(1/253 − 1/308) ≈ 3300–6500 K. Orta değer (×34) |
| C_rc | 1500 F/hücre (τ = 45 s) | Tek-RC ECM'lerde tipik polarizasyon zaman sabiti onlarca saniye. **T30'da nominal veriden doğrulanacak** |
| OCV tablosu | 3,00 / 3,45 / 3,58 / 3,65 / 3,71 / 3,77 / 3,84 / 3,92 / 4,00 / 4,08 / 4,20 V | Tipik NMC/LCO 18650 eğrisinin %10 adımlı **yaklaşık** okuması (Aalborg Ü. 18650 NMC ölçümleriyle aynı biçim: alt %10'da dik, ortada düz). Ölçülmüş tablo değil, sınırlama |
| CC şarj sınırı | 2,6 A (0,5C) | 18650 hücre veri sayfalarında standart şarj 0,5C |
| CV sınırı | 4,20 V/hücre | Li-ion standart |
| soc_min / histerezis | 0,20 / 0,05 | Tasarım seçimi: FSW SAFE eşiğinin (T18) altında donanım koruması |
| dead_bus_reconnect | 0,02 | Tasarım seçimi: ölü bustan sonra OBC/ADCS'nin yeniden bağlanma eşiği (374 A·s ≈ 3 W yükte 15 dk) |
| OBC gücü | 1,0 W | `eps.obc_current` aralığı 0,05–0,2 A @ 7,4 V → 0,4–1,5 W. Tipik CubeSat OBC |
| Sensör gürültüsü | `channels.yaml` `sigma_ref`: panel 5 mA, açılır 8 mA, gerilim 10 mV, batarya akımı 10 mA, toplam yük 8 mA; OBC 2, ADCS 5, ısıtıcı 3, faydalı yük 5, iletişim 5 mA | ADR-005: her kanal kendi σ_ref'i ile aynı (`load_total_current_noise`, `load_current_noise[LoadId]`) |
| Akım sensörü ofseti | σ = 2 mA | Tasarım seçimi: kalibrasyon sonrası küçük ofset. 1σ ofset bir yörüngede 2 mA × 5700 s / 18 720 A·s ≈ **6·10⁻⁴ SoC** kaydırır |

### 3.1 Panel alanları (6U)

Referans platform 6U: gövde 0,1 × 0,226 × 0,366 m (x × y × z; z uzun eksen), 8 kg. 6U, PR #61 incelemesinde
sabitlendi (ARCHITECTURE §4.1). Isıl model aynı değerleri kullanır: yüz α/ε karışımını aşağıdaki kaplama
oranlarından hesaplar. Hücre Azur 3G30, 30,18 cm². `panel_area` aktif hücre alanıdır, yüz alanı değil.

| Panel | Yüz (geometrik alan) | Hücre | `panel_area` | Kaplama | Tam güneş, 28 °C, 1361 W/m² | Bus akımı @ 7,4 V |
|---|---|---|---|---|---|---|
| +X gövde | 0,226 × 0,366 = 0,082716 m² | 16 | 0,048288 m² | 0,5838 | 19,19 W | 2,39 A |
| +Y gövde | 0,1 × 0,366 = 0,036600 m² | 8 | 0,024144 m² | 0,6597 | 9,60 W | 1,19 A |
| −Y gövde | 0,1 × 0,366 = 0,036600 m² | 8 | 0,024144 m² | 0,6597 | 9,60 W | 1,19 A |
| Açılır dizi (+Z normalli, 2 kanat × 6) | (gövde yüzü değil) | 12 | 0,036216 m² | — | 14,39 W | 1,79 A |
| −X, +Z, −Z gövde | | 0 | — | 0 | — | — |

*Açılır dizi neden 12 hücre ve neden ayrı?* Dizi önceki sürümle aynı tutuldu: iki kanat, her biri 6 hücre, +Z
yüzüne menteşeli, açılınca normali +Z. Kanatlar gövdeden ısıl olarak yalıtılmış kabul edilir: hiçbir yüzün alanına
eklenmez veya ondan düşülmez; EPS hücre sıcaklığı için TH_PZ'yi kullanır (§5). 12 hücre (14,4 W) gövde dışı güç
payıdır: nadir yönelimde gövde panelleri güneşi çoğu zaman eğik gördüğü için yörünge ortalaması düşer, açılır dizi
bunu tamamlar. Hücresiz gövde yüzleri (−X, ±Z) radyatör ve sensör/anten yeri olarak bırakıldı.

**Kanal aralıkları (`channels.yaml`):** 6U alanlarıyla panel akımları eski aralıkları aşar. Üst sınır soğuk panel
(−40 °C, η = 0,338), günberi akısı (1407 W/m²) ve düşük bus gerilimi (7,2 V) ile hesaplandı: +X 2,93 A → [0, 3,0];
±Y 1,47 A → [0, 1,5]; açılır dizi 2,20 A → [0, 2,2] (tutulmadan çıkan soğuk panel; 20 °C ve 1361 W/m²'de 1,82 A).
`eps.batt_current` üst sınırı CC şarj sınırına çekildi: [−2,0, 2,6]. Kanal sırası değişmedi; `make codegen`.

Kaynaklar: [AZUR 3G30 4×8 veri sayfası](https://www.azurspace.com/media/uploads/file_links/file/bdb_00010891-01-00_tj3g30-advanced_4x8.pdf),
GomSpace NanoPower Battery veri sayfası DS 1017178 rev. 2.0 (2019) ve rev. 1.7 (2018) (üretici bağlantıları
değişiyor; belge numarasıyla aranmalı),
[NanoAvionics EPS](https://nanoavionics.com/cubesat-components/electrical-power-system/),
[Sandia, ohmik/arayüz empedansı](https://www.osti.gov/biblio/756067),
[Aalborg Ü. 18650 NMC OCV](https://vbn.aau.dk/ws/files/391571043/SD_008036r.pdf).

## 4. Doğrulama (`test_eps.cc`)

| Kontrol | Sonuç |
|---|---|
| Güneşe dik +X paneli (elle hesap) | 0,292 × 0,048288 × 1361 = 19,190 W, 1e-12 içinde. 60°'de cos yasası, +40 K'de −%9,2 |
| Tutulma | tüm panel gücü ve akımı tam 0 |
| **SIM-07** (1 yörünge, 35 dk tutulma, 5,5 W yük) | `∫P_in − ∫P_yük − ΔE_bat − ∫kayıp` = −1·10⁻⁹ J / 39,4 kJ akış → **3·10⁻¹⁴** (gereksinim < %1; test ek olarak < 1e-8; ilk sürümde 6·10⁻⁶) |
| Adım başına enerji muhasebesi, `stored_energy()` farkına göre (yuvarlanan güneş + tutulma + kısma; tutulmada yük basamakları; orta SoC'den CV'ye şarj) | kırılma noktası geçmeyen adımlarda ≤ 5·10⁻¹¹ W (eşik 1e-9), geçen adımlarda ≤ 2,6·10⁻⁵ W (eşik 5e-5). İlk sürüm (başlangıç EMF'i) aynı ölçüyle 5,6·10⁻⁴ – 1,2·10⁻³ W |
| Şarj sonu | I ≤ 2,6 A; uç gerilim ≤ 8,4 V; CV fazında akım ilk değerin < %20'sine düşer; fazlalık kısılır |
| Düşük SoC'de ağır yük | SoC ≥ 0, yük atma devreye girer, faydalı yük 0 W |
| Soğuk batarya (−10 °C) | 30 dk aynı yükte gerilim düşüşü 0,164 → 0,625 V (×3,8; eşik > 2) |
| C2 iç direnç (`batt_rint_mult` 1,4) | 120 s deşarjda gerilim düşüşü 0,081 → 0,111 V (×1,37), batarya ısısı 0,066 → 0,089 W (×1,35). Test aralığı ×1,35–1,45 / ×1,30–1,45 (τ da ×1,4 uzadığı için R_ct kaybı 120 s'de kararlı hâlin biraz altında) |
| `heat_to_node` eşlemesi | TH_BATT = batarya kaybı + ısıtıcı; TH_OBC = OBC + iletişim + MPPT kaybı; TH_RW = ADCS; TH_PAYLOAD = faydalı yük; yüzlere 0 (1e-12) |
| Ölü bus histerezisi | SoC ≈ 0, zayıf güneş: 10 000 s'de < 10 geçiş; `SHED_ALL`'dan yalnız SoC ≥ 0,02'de çıkış |
| FI-07 | varsayılan `ComponentFaults` ile kancasız formüller bit-aynı; bozulup `reset()` edilmiş kancalar varsayılanla 3000 adım bit-aynı (tüm kanallar) |
| C1 kancası | panel çarpanı 0,5 → panel gücü tam yarı (19,19 → 9,60 W); akım V_bus düzeltmesiyle tam yarı, düzeltmesiz 0,505 (bus 80 mV düşer) |
| C2 kancası (kapasite) | kapasite 0,7 → yörünge SoC salınımı 0,188 → 0,266 (×1,42; beklenen 1/0,7 = 1,43) |
| Coulomb sayacı | 1 A ölçümle doğrusal entegrasyon. Sağlıklı yörüngede |tahmin − gerçek| = 7·10⁻⁴; C2 (0,7) yörüngesinde 0,046 |
| Sensörler | aynı tohum → bit-aynı; yalnız `eps.*` sensör kanallarına yazar |

## 5. Varsayımlar ve sınırlamalar (bildiride belirtilecek)
- Panel I–V eğrisi yok. MPPT her zaman maksimum güç noktasında (kısma dışında). Gölgeleme ve albedo katkısı yok
  (albedo nadir yüzlere birkaç % ekler, v1'de ihmal).
- Açılır dizinin ayrı ısıl düğümü yok, hücre sıcaklığı için +Z yüz sıcaklığı kullanılır. Dizi ısıl olarak
  yalıtılmış kabul edildi (6U kararı): ısıl model açılır dizinin gücünü hiçbir yüzden düşmez (§3.1).
- OCV tablosu yaklaşık; histerezis, entropik ısı ve kapasitenin sıcaklığa bağımlılığı yok. Yaşlanma yalnız
  arıza kancasıyla.
- Bus = batarya (DET). Dönüştürücü verimi sabit, yüke bağlı değil.
- Yük atma gerçek SoC'yi izleyen donanım karşılaştırıcısı varsayar. FSW'nin SAFE kararı (T18) tahmini SoC'yi kullanır.
