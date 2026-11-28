# Arıza imzaları — bileşen aileleri (T21a, T21b)

Bir bileşen arızası telemetride hangi kanallarda, ne büyüklükte iz bırakıyor? Bu not her aile için ölçümü, şiddet
aralığının gerekçesini ve imzayı koruyan testleri toplar. Yöntem [VV](VV.md) notundaki gibi: aynı tohumlu arızalı ve
arızasız koşu karşılaştırılır; rastgele sayılar aynı olduğu için her fark arızadan gelir.

| Aile | Görev | Durum |
|---|---|---|
| C3 `rw_friction` | T21a | bu notta (§1) |
| C1, C2, C4, C5, C6 | T21b | bu notta (§2–§8) |

## 1. C3 `rw_friction` — reaksiyon tekeri sürtünmesi

Kod: `tests/cpp/test_fault_signature_rw.cc`. Şiddet sürtünme çarpanının kendisidir (nötr değeri 1). Hedef: `rw1`,
`rw2`, `rw3` (gövde X, Y, Z eksenleri).

### 1.1 Mekanizma

```
sürtünme torku ×k (tek teker)
  → motor fazladan torku karşılar: akım  Δi = (k − 1)·|τ_sürtünme| / k_t
  → PD kontrolcü bunu sabit bir bozucu tork olarak görür: o eksende kalıcı yönelim kayması
  → fazla akım bus'tan çekilir (ΔP = Δi·V_bus), aynı güç teker düğümünde ısıya dönüşür
```

Sürtünme küçüktür: nominalde yatak torku birkaç μN·m, akım karşılığı 1–2 mA (akım sensörü gürültüsü σ = 5 mA, boşta
akım 30 mA). Bu yüzden çarpanın izi akımda zayıf, yönelim hatasında güçlüdür.

### 1.2 Ölçüm (tohum 1, LTAN 10:30, arıza t = 1200 s'den koşu sonuna, iki yörünge)

Değerler arızalı − arızasız farkın arıza aralığındaki ortalamasıdır; üç teker için aralık olarak verildi.

| Çarpan | Motor akımı | Yönelim hatası, ortalama | Yönelim hatası, tepe | Teker düğümü sıcaklığı | SAFE |
|---|---|---|---|---|---|
| ×2 | +0,2 … 0,3 mA (0,04 … 0,06 σ) | +0,00 … 0,13° | +0,1 … 0,6° | +0,01 K | yok |
| ×5 | +1,1 … 1,4 mA (0,2 … 0,3 σ) | +0,05 … 0,63° | +0,4 … 2,5° | +0,03 … 0,06 K | yok |
| ×10 | +2,6 … 3,3 mA (0,5 … 0,7 σ) | +0,24 … 1,5° | +0,9 … 5,6° | +0,06 … 0,14 K | yok |
| ×20 | +5,6 … 7,2 mA (1,1 … 1,5 σ) | +0,73 … 3,3° | +2,0 … 11,6° | +0,09 … 0,30 K | yok |
| ×50 | +13 … 19 mA (2,7 … 3,8 σ) | +2,1 … 9,0° | +5,8 … 32° | +0,23 … 0,75 K | yok |
| ×100 | +24 … 38 mA (4,8 … 7,5 σ) | +3,9 … 18,5° | +11 … 113° | −0,1 … +1,4 K | **Z tekerinde 5606 s** |

Karşılaştırma için arızasız koşuda yönelim hatası güneşte medyan 0,3°'dir.

- **Eksen fark eder.** Aynı çarpan Z tekerinde (rw3) en büyük yönelim kaymasını verir (×50'de ortalama 9°), Y
  tekerinde en küçüğünü (2°). E4 hedef transferi ve aile içi türdeşlik yorumlanırken bilinmeli.
- **Teker hızında kullanılabilir iz yok.** FAULT_MODEL'in ilk hali imzaya "teker hızı ↓" yazıyordu. Tekerler çoğu
  zaman sıfır momentuma yakın bekler (ortalama |hız| ≈ 3 rad/s) ve yalnız dönüşlerde 100–400 rad/s'ye çıkar; taşıdıkları
  momentumu yatak değil dönüş ve dış torklar belirler. ×50'de ortalama |hız| en çok 0,5 rad/s (bir takometre σ'sı),
  dönüş tepeleri birkaç yüzde oynar.
- **Manyetik tork çubuğu etkinliği** ×50'de %3–5 artar; imza olarak zayıf.
- **Uçuş yazılımı kaymayı görür:** `adcs.att_err` kanalındaki artış gerçek yönelim hatasındaki artışla aynıdır
  (kestirici sağlıklı; bozulan kontrol). Bir dedektörün yakalayabileceği asıl iz budur.

### 1.3 Şiddet aralığı: ×5 … ×50 (karar: Furkan, 2026-11-20)

İlk aralık ×2 … ×10 idi. Ölçüm, o aralığın neredeyse iz bırakmadığını gösterdi: ×10'da bile motor akımı 0,7 σ'nın
altında, yönelim kayması ortalamada 0,2–1,5°; ×2'de hiçbir kanalda 0,1 σ'yı geçen fark yok. Böyle bir aileyi hiçbir
yöntem tespit edemez; karşılaştırmaya bilgi değil gürültü katar ve E3'te (şiddet dışkestirimi) alt ve üst uç
ayrışmaz.

- **Alt uç ×5:** zor ama ölçülebilir (Z tekerinde yönelim +0,6°).
- **Üst uç ×50:** açıkça görünür (akım 2,7–3,8 σ, yönelim +2–9°) ve uydu çalışmayı sürdürür. 120 koşuda (nominal
  düzlemde 20 tohum, diğer beş düzlemde 4'er tohum, üç teker) SAFE'e giriş yok; yönelim hatasının 20°'lik limitin
  üstünde kaldığı en uzun süre 74 s (limit 300 s kalıcılık ister).
- **×100 aralık dışı:** Z tekerinde yönelim kaybı mod yöneticisine ulaşır (SAFE). Ailenin üst ucu başka türden bir
  olaya dönüşür ve sonucu teker ekseni belirler.

Aralık bir büyüklük mertebesi kapsadığı için kampanya üreteci (T22) çarpanı **logaritmik-düzgün** örneklemeli.

Nominal sürtünme katsayıları (`c_v` = 1×10⁻⁸ N·m·s, `c_c` = 2×10⁻⁶ N·m) o sınıf tekerlerin tipik değerlerinden
seçildi; bir veri sayfasına dayanmıyor. Veri kümesi üretilmeden önce (T30) teyit edilirse çarpan aralığı aynı
ölçümle yeniden ayarlanmalı: belirleyici olan çarpan değil, arızanın mutlak torkudur (×50'de Coulomb terimi
≈ 0,1 mN·m, motor tork sınırının %10'u).

### 1.4 Testler

| Test (`RwFrictionSignature.*`) | Ne sınıyor |
|---|---|
| `MotorCurrentRisesByTheExtraFrictionTorqueOnThatWheelOnly` | ×20'de akım artışı `(k − 1)·|τ|/k_t` öngörüsünün %25'i içinde; diğer iki tekerde artışın dörtte birinden az; etiket hedefi doğru (20 tohum) |
| `WheelSpeedShowsNoUsableTrace` | ortalama |hız| < 1 rad/s oynar; dönüş tepeleri %10 içinde |
| `PointingErrorGrowsWithSeverityAndTheFlightSoftwareSeesIt` | ×5 < ×20 < ×50 tekdüze; `adcs.att_err` gerçek hatayla aynı; ×50'de > 1,5° (20 tohum) |
| `TheExtraPowerIsDrawnFromTheBusAndHeatsTheWheelNode` | `ΔP / Δi` = bus gerilimi (%15); ısı = güç (%2); düğüm > 0,1 K ısınır |
| `TheWholeSeverityRangeStaysOutOfSafeMode` | ×5 ve ×50, üç teker, LTAN 10:30 ve 06:00: SAFE yok; ×100 (Z) SAFE'e girer |
| `RampProfileBuildsTheEffectUpGradually` | 3000 s'lik rampanın ilk üçte birinde etki, sonundakinin %40'ından az; rampa bitince adım arızasıyla aynı |
| `TheEffectEndsWithTheFault` | geçici arıza bitince akım sağlıklı düzeye döner |

Mutasyon denetimi (altıda altı yakalandı): dinamik çarpanı yok sayıyor · arıza yanlış tekere yazılıyor · çarpan yarı
şiddette · rampa hemen tam şiddet · kanca arıza bitince sıfırlanmıyor · ADCS ısısı yanlış düğüme gidiyor.

### 1.5 Sınırlamalar

- Ölçümler tek başlangıç anı (t = 1200 s) ve iki yörünge içindir; arıza tutulmada ya da dönüş sırasında başlarsa
  tepe değerler farklı olur (ortalama etki sürtünme torkuyla belirlendiği için aynı kalır).
- Kontrol yasasında integral terim yok; integral terimli bir kontrolcü kalıcı kaymayı siler ve iz yalnız akımda
  kalırdı. Bu, modelin bir tasarım tercihidir ve C3'ün tespit edilebilirliğini doğrudan belirler.
- Sürtünme sıcaklığa bağlı değil; gerçek yataklarda soğukta artar.

---

## 2–6. Güç, ısıl ve faydalı yük bileşen aileleri (T21b)

Kod: `tests/cpp/test_fault_signature_power.cc` (11 test) ve `tests/cpp/test_fault_injector.cc`'deki eşleme birim
testleri. Yöntem §1 ile aynı: aynı tohumlu arızalı ve arızasız koşu, arıza t = 1200 s'de (güneşte, güneş yöneliminde)
başlar. Aksi yazılmadıkça tohum 1, LTAN 10:30 (β ≈ −17,4°), iki yörünge; tutulmalar 1356–3467 ve 7028–9140 s,
görüntüleme 500–800 ve 6170–6470 s. Büyüklük sınayan testler tohum 1 … 20'de geçiyor (`SATOOD_TEST_SEEDS=20`).

## 2. C1 `solar_degradation` — güneş paneli bozulması

**Mekanizma.** `panel_eta_mult ×= 1 − s` → o panelin çektiği güç tam olarak (1 − s) katına iner. Gövde panelinde
dönüştürülmeyen güç yüzde ısı olarak kalır (ısıl model panelden çekilen elektriği yüzden düşer, INTERFACES §4.3);
açılır dizi ısıl olarak yalıtılmış olduğu için hiçbir yüzde doğrudan iz bırakmaz, yalnız bus kayıplarındaki değişim
gövdeye birkaç yüzde kelvin yansır.

| s | açılır dizi gücü (oran) | SoC, koşu sonu | +Z yüzü (ortalama) | −Y gücü görüntülemede (oran) | −Y yüzü görüntülemede |
|---|---|---|---|---|---|
| 0,10 | 0,900 | −0,001 | −0,01 K | 0,900 | +0,12 K |
| 0,35 | 0,650 | −0,021 | −0,07 K | 0,649 | +0,41 K |
| 0,60 | 0,400 | −0,145 | −0,15 K | 0,399 | +0,71 K |

**Hedefler (karar: Büşra, 2026-11-24).** Güneş yöneliminde gövde paneli +X ve +Y neredeyse hiç güneş görmez
(iki yörünge ortalaması 0,06 W ve 0,008 W); %60 bozulmada koşu boyunca en büyük |ΔSoC| 10⁻⁴'ten az (+X 9,2×10⁻⁵, +Y 1,8×10⁻⁵; #81 incelemesi). Böyle bir arıza etiketli ama
izsiz bir koşu olur ve E1/E4 skorlarını yapay olarak düşürür (§1.3'teki ×2 sürtünme gerekçesiyle aynı). Kampanya
(T22) yalnız **−Y ve açılır diziyi** örnekler: `faults.yaml` `campaign_targets: [panel_my, panel_dep]`. Hedef listesi
`ComponentId` sırasını taşıdığı için değişmedi; enjektör dördünü de kabul eder. −Y'nin izi yalnız görüntüleme
pencerelerinde görünür (nadir yöneliminde güneşe döner): arıza son pencereden sonra başlarsa iki yörüngede iz
bırakmayabilir. Aile içi türdeşlikte (T31) bilinmeli: aynı aile, hedefe göre güçlü (açılır dizi) ya da zayıf (−Y) iz
bırakır. (E4 hedef transferi yalnız sensör gruplarını kapsar, bileşen hedefleri E4'e girmez.)

## 3. C2 `battery_fade` — batarya kapasite kaybı + iç direnç artışı

**Mekanizma.** Kapasite × (1 − s), R0 ve R_ct × (1 + k s) (`battery_rint_per_fade` = k). SoC bir kesir olduğu için
başlangıçta korunur (bir paralel dizinin kaybına benzer); saklı enerji anında düşer. Coulomb sayacı **nominal**
kapasiteyi kullandığından tahmin gerçek SoC'den ayrılır: başlangıçtan beri taşınan yük `q` için
`(est − true)` farkı `−Δest · s / (1 − s)` kadar değişir. Şarj sırasında (I > 0) terminal gerilimi `ΔR0 · I` kadar
sıçrar; tutulmada (I < 0) gerilim düşer ve batarya `I²R` ile daha çok ısınır.

| k | s | gerilim sıçraması (başlangıç) | gerilim, 1. tutulma ort. | batarya ısısı, tutulma (oran) | est − true, 1. tutulma sonu | batarya en çok |
|---|---|---|---|---|---|---|
| 1 | 0,10 / 0,25 / 0,40 | +9,5 / +24 / +38 mV | −6 / −17 / −28 mV | 1,09 / 1,23 / 1,37 | +0,005 / +0,013 / +0,026 | +0,06 / +0,12 / +0,15 K |
| **2** | 0,10 / 0,25 / 0,40 | +19 / +47 / +75 mV | −11 / −28 / −47 mV | 1,18 / 1,46 / 1,72 | +0,005 / +0,013 / +0,027 | +0,11 / +0,18 / +0,21 K |
| 3 | 0,10 / 0,25 / 0,40 | +28 / +71 / +112 mV | −16 / −40 / −66 mV | 1,28 / 1,68 / 2,06 | +0,005 / +0,014 / +0,027 | +0,14 / +0,20 / +0,24 K |

Gerilim σ_ref = 10 mV, batarya sıcaklığı σ_ref = 0,1 K. C2 **zor bir aile**: alt uçta tek bir kanalda ~1 σ; iz
kanallar arasına dağılmış (gerilim, sıcaklık, tahmin–gerçek ayrışması). Ayrışma k'den bağımsız; gerilim ve ısı
izi k ile doğrusal.

**k = 2 (karar: Büşra, 2026-11-19).** Literatür kapasite kaybı ile direnç artışı arasında sabit bir oran desteklemez:
oran yaşlanma türüne (takvim / çevrim), evresine, sıcaklığa ve hangi direncin kastedildiğine bağlıdır.
- Attia vd. (2022), "Knees in lithium-ion battery aging trajectories", *J. Electrochem. Soc.* 169:060517,
  doi:10.1149/1945-7111/ac6d13: direnç eğrisi doğrusal değil ("dirsek"); kapasite dizleri çoğu zaman direnç
  dirsekleriyle ilişkili ama tek bir oranla bağlı değil.
- Leng vd. (2017), *J. Electrochem. Soc.* 164(6):A1037, doi:10.1149/2.0451706jes (NMC622/grafit, 1C/2C): ohmik ve
  yük aktarım direnci ilk ~1000 çevrimde neredeyse sabit, toplam empedans direnci ~1500 çevrimde ~3 katı (%25 kayıpta).
- Paket içinde bir dizinin kopması yorumu (2S2P): C × (1 − f), R × 1/(1 − f) → k_etkin = 1/(1 − f) ≈ 1,1–1,7.

Savunulabilir aralık **≈ 1 – 4**; k = 2 (s = 0,2'de direnç × 1,4) mertebe olarak makul ve T15 EPS testindeki C2
imzasıyla aynı. Yukarıdaki tablo k'nin duyarlılığıdır: k, C2'nin tespit edilebilirliğini (gerilim izini) doğrudan
ayarlar; bildiride bu bir model varsayımı olarak yazılmalı. `batt_rint_mult` hem R0'ı hem R_ct'yi çarpar, yani RC
zaman sabiti de uzar; ayrı çarpanlar v2 adayı.

## 4. C4 `heater_stuck_on` — takılı ısıtıcı

**Mekanizma.** Termostat çıkışı 1'de kalır; EPS ısıtıcıya tam güç (3 W) verir, ısı batarya düğümüne gider. Arıza
bitince termostat geri gelir: sıcak batarya ısıtıcı istemez.

| Süre | ısıtıcı yükü | batarya en çok | SoC, koşu sonu | SAFE |
|---|---|---|---|---|
| 1800 s | 3,0 W (sürekli) | 23,8 °C | −0,001 | yok |
| 8000 s | 3,0 W (sürekli) | 26,2 °C | −0,015 | yok |

Termostat bandı 5–10 °C; nominal koşuda batarya iki yörüngede 20 °C'den soğumaya devam eder (ısınma). İz batarya
sıcaklığında ve `eps.heater_current`'ta (σ_ref 3 mA'ya karşı 0,4 A) açık.

## 5. C5 `payload_latchup` — faydalı yük latch-up'ı

**Mekanizma.** Faydalı yük güçlüyken `+s · V_bus` fazla yük (P70, EPS'in yazdığı gerilimle); ısı faydalı yük
düğümüne, dedektör onu birinci derece gecikmeyle izler. SAFE ve EPS yük atması gücü keser, latch-up yalnız o süre
temizlenir; kanca sürdükçe güç gelince akım döner.

| s | fazla yük | faydalı yük düğümü, koşu sonu | dedektör | SoC, koşu sonu | SAFE (2 yörünge) |
|---|---|---|---|---|---|
| 0,3 A | +2,47 W | +4,3 K | +4,3 K | −0,017 | yok |
| 0,8 A | +6,54 W | +11,0 K | +10,9 K | −0,245 | yok |
| 1,5 A | +12,1 W | +19,5 K | +19,4 K | −0,609 | yok |

**SAFE↔NOMINAL salınımı (PAYLOAD_MODEL'deki açık soru).** Ölçüldü: 1,5 A, altı yörünge: SAFE'e giriş 13 536 s (SoC
tahmini 0,30), çıkış 21 493 s (0,62), yeniden giriş 30 910 s. Salınım **var ama yavaş**: SoC histerezisi (0,30 / 0,60)
döngüyü yörüngeler uzunluğuna çeker; iki yörüngelik koşuda (tohum 1, başlangıç SoC 0,8) hiç SAFE yoktur. 0,8 A'de altı yörüngede
SAFE yok. C5 en güçlü izli aile (faydalı yük sıcaklığı 40 σ'nın üstünde).

## 6. C6 `coating_degradation` — kaplama bozulması

**Mekanizma (T21b'de değişti).** `α' = α + s (1 − α)`: kaplama kalan soğurma payının s kadarını kaybeder.
Eski `α (1 + s)` +Z'de (α = 0,88) s > 0,136'da α = 1'e kırpılıyordu; s = 0,2 ile s = 0,5 bayt-aynı telemetri
üretiyordu (#77 incelemesi). Yeni biçimde hiçbir yüz doymaz, aynı yüzde iki arıza `1 − (1 − s₁)(1 − s₂)` ile
birleşir, s ∈ [0, 1]. Kanca `ComponentFaults.face_alpha_darkening` (nötr 0).

+Z (rampa 1800 s, son yörünge ortalaması):

| s | +Z yüzü | batarya | açılır dizi gücü (rampa sonrası, kırpma öncesi) |
|---|---|---|---|
| 0,1 | +0,28 K | +0,08 K | — |
| 0,2 | +0,56 K | +0,15 K | −0,08 % (η_T ΔT ile aynı) |
| 0,5 | +1,39 K | +0,27 K | −0,19 % |

Yüze göre (s = 0,3, adım, son yörünge): etki α'ya ve yüzün gördüğü akıya göre çok değişir.

| Yüz | α | ortalama | en çok |
|---|---|---|---|
| +X | 0,664 | +0,20 K | +0,39 K |
| −X | 0,120 (VDA) | **+3,36 K** | **+12,9 K** |
| +Y | 0,709 | +0,13 K | +0,41 K |
| −Y | 0,709 | +0,26 K | +0,87 K |
| +Z | 0,880 | +0,85 K | +1,32 K |
| −Z | 0,320 | +0,49 K | +1,13 K |

−X hiç güneş görmez ama Dünya albedosu ve IR'si alır; düşük α'lı VDA bant aynı s'de α'sını üç katına çıkarır.
Yüz sıcaklıklarının σ_ref'i 0,2 K: +Y ve +X'te alt uç zor, −X'te üst uç çok güçlü. Aralık [0,1; 0,5] korunuyor.

## 7. Testler ve mutasyonlar (T21b)

| Test | Ne sınıyor |
|---|---|
| `PowerFaultSignature.SolarDegradationScalesThatPanelsPowerByOneMinusSeverity` | açılır dizi ve −Y gücü (1 − s) ± 0,002; diğer panel %1 içinde (20 tohum) |
| `…SolarDegradationWarmsABodyPanelsFaceButLeavesNoFaceTraceOnTheDeployable` | −Y yüzü > 0,3 K ısınır; açılır dizi arızasında +Z'den hiç güç düşülmez, yüzlerin payı tam gövde panellerinin gücü; SoC > 0,05 düşer |
| `…BatteryFadeStepsTheChargingVoltageByTheExtraOhmicDrop` | başlangıçta ΔV = ΔR0 · I (%10); R0 × (1 + 2s) (20 tohum) |
| `…BatteryFadeMakesTheChargeEstimateDriftByTheLostCapacity` | est − true = −Δest · s/(1 − s) (%10), s = 0,1 / 0,25 / 0,4 (20 tohum) |
| `…BatteryFadeHeatsTheBatteryAndTheResistanceFactorSetsTheVoltageSignature` | tutulma ısısı oranı (1 + 0,8 ks, 1 + ks) aralığında; gerilim sıçraması k ile doğrusal |
| `…StuckHeaterDrawsFullPowerHeatsTheBatteryAndReleasesAtTheEnd` | ısıtıcı yükü sürekli 3 W, batarya bandın > 10 K üstünde, SoC düşer, arıza bitince 0 W |
| `…LatchupDrawsSeverityTimesBusVoltageAndHeatsThePayload` | fazla yük = s · V_bus (1e-9), faydalı yük ve dedektör > 10 s K, SoC düşer (20 tohum) |
| `…StrongLatchupCyclesSafeModeOnAnOrbitTimescale` | 1,5 A: iki yörüngede SAFE yok, sonra ≥ 2 giriş, aralarında > 1 yörünge; SAFE'te faydalı yük gücü 0 |
| `…CoatingDegradationWarmsTheFaceInProportionWithoutSaturating` | q_solar oranı α'/α (1e-12); ısınma s'de tekdüze ve doğrusala yakın (s = 0,5 / 0,1 → 5 ± 0,5); −X s = 0,3'te > 2 K |
| `…CoatingRampBuildsUpAndCostsTheDeployableEtaT` | rampanın dörtte birinde etki < %25; açılır dizi gücü 1 + η_T ΔT (2e-4) |
| `…LatchupEffectEndsWithTheFault` | arıza bitince faydalı yük yükü referansla bit-aynı |
| `FaultInjector.BatteryLatchupAndCoatingRampToFullSeverityToo` · `…BatteryResistanceGrowsByTwiceTheCapacityLoss` · `…EachFaceAndEachPanelTargetHitsOnlyItself` · `…CoatingDarkeningCombinesAndStaysAFraction` | #77 incelemesinde kaçan eşleme mutasyonları |

Mutasyon denetimi (**14'te 14 yakalandı**; geçici kod değişikliği, commit edilmedi): C5 rampayı yok sayıyor · C2
direnci rampayı yok sayıyor · C6'da +Y ↔ −Y yüz takası · C6 rampayı yok sayıyor · k varsayılanı 0 · C6 eski kırpılan
çarpana dönüyor · gövde panelinin gücü yüzden düşülmüyor · coulomb sayacı gerçek kapasiteyi kullanıyor · ısıl model
takılı ısıtıcıyı yok sayıyor · latch-up sabit 7,4 V ile çevriliyor · latch-up ısısı OBC düğümüne gidiyor · SAFE
latch-up'ı temizlemiyor · C1 yanlış panele yazılıyor · C2 kapasite kaybı yok. #77'de kaçan altı mutasyonun altısı da
artık yakalanıyor.

## 8. Sınırlamalar (T21b)

- Ölçümler tek başlangıç anı (t = 1200 s, güneşte) ve iki yörünge içindir; tutulmada başlayan C1, C6 arızası
  ilk dakikalarda iz bırakmaz.
- C2'nin büyüklüğü k varsayımına bağlıdır (§3); R0 ve R_ct tek çarpanla ölçekleniyor.
- C6'nın etkisi yüze göre bir mertebe değişir; aile içi türdeşlik (T31) ve E4 yorumunda bilinmeli.
- C5'in SAFE döngüsü iki yörüngeden uzun koşularda ortaya çıkar; ölçüm tohum 1 ve başlangıç SoC 0,8 içindir.
  **Üst uç SAFE eşiğine yakın:** Furkan 1,5 A'yi altı yörünge düzleminde, iki başlangıç anında, üç tohumda (72 koşu)
  koşturdu: iki yörüngede SAFE yok, ama en düşük SoC 0,366 (LTAN 12:00; eşik 0,30). Başlangıç SoC'si 0,8'in altında
  ya da E5'in yoğun görüntüleme takviminde 1,5 A'lik bir latch-up SAFE'e götürebilir; bu durumda arıza mod
  yöneticisine ulaşmış olur. Aralık daraltılmadı; T22 SAFE girişini koşu üstverisine yazacak (#81 incelemesi).
