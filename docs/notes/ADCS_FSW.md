# ADCS uçuş yazılımı — kestirim, kontrol, doğrulama (T14)

Kod: `sim/models/adcs/` (`AdcsFsw`) · Testler: `tests/cpp/test_adcs_fsw.cc` (Trick'siz kapalı çevrim:
Environment → AdcsDynamics → AdcsSensors → [P50 arıza kancası] → AdcsFsw) · Trick: `AdcsSimObject` P60, 10 Hz.

## Algoritmalar

**Uydu üstü bilgi:** konum/hız 1 Hz "GPS" düzeltmesi (`EnvironmentOut`), düzeltmeler arasında 2. derece Taylor ile
10 Hz'e yayılır (1 s'de ~1,5 mm hata). Güneş efemerisi ve manyetik alan modeli = gerçek model (model hatası ihmal).
*Neden yayılım?* Hedef yönelim yalnız 1 Hz'te değişseydi sonlu farkla hesaplanan hedef açısal hızı dokuz adım 0,
bir adım 10n olurdu ve sönüm terimine her saniye tork darbesi girerdi (testte yakalandı).

**Kestirim — Mahony tamamlayıcı filtresi (SO(3)):**
```
e = w_s (s_m × ŝ) + w_m (b̂_m × b̂)       ölçülen × kestirilen gövde vektörleri (güneş yalnız geçerliyken)
ω̂ = ω_m − b̂ ;  q̂ ← q̂ ⊗ exp(½ (ω̂ + K_p e) Δt) ;  ḃ = −K_i e   (yalnız gözlemlenebilirken, aşağıda)
```
Başlangıç: güneş + alan ölçülünce TRIAD (`align_two_axes`).

**Bias öğrenme yalnız gözlemlenebilirken:** güneş geçerli **ve** güneş–B açısı ≥ 25°. Tek vektörle (tutulma) ya da
neredeyse paralel iki vektörle o doğrultu etrafındaki dönüş gözlenemez; manyetometre hizasızlığı/bias'ı gyro bias'ı
gibi görünür. İntegre edilseydi: tutulma başına **15–48°** ıraksama (3 tohum), güneş–B ~10°'ye yaklaştığında ~3°
(ölçülerek bulundu). Orantısal düzeltme her geçerli vektörü kullanmaya devam eder.

**Kontrol:** hedef — güneş (+Z güneşe, +X yörünge normaline yakın) veya nadir (−Z nadire, +X hız yönüne),
`ModeCommand.pointing`. Hedef açısal hızı sonlu farkla (pürüzsüz hedef sayesinde nadirde = yörünge hızı n).
```
τ = −K_p e_q − K_d (ω̂ − ω_ref) + ω̂ × (J ω̂ + h_w),   K_p = 2 J ω_n²,  K_d = 2 ζ ω_n J,   u_teker = −Aᵀ τ
```
**Dönüş hızı sınırı:** PD yasasına giren hata vektörü `|e_q| ≤ ω_dönüş ζ / ω_n` olacak biçimde kırpılır (yönü korunur).
Hedeften uzakta PD yasası iki teriminin birbirini götürdüğü hızda oturur: `ω = ω_n |e_q| / ζ`, 180°'lik hatada
0,125 rad/s. Bu hem detumble eşiğinin (0,1 rad/s) hem tekerlerin taşıyabildiği hızın (`h_max / J` = 0,077 rad/s)
üstündedir. Kırpma bu hızı `ω_dönüş` = 0,06 rad/s'de tutar; hedefe yakınken (hata ≲ 57°) yasa değişmez.
**Momentum boşaltma:** `m = k/|B|² (h_w × B)` ⇒ MTQ torku `−k h_w⊥`; dipol doygunluğu yönü koruyarak ölçeklenir.
**Detumble (B-dot):** |ω̂| > 0,1 rad/s (çıkış < 0,02, histerezis) iken `m = −k_b Ḃ_m` (Ḃ 1 s'lik farkla), tekerler 0.

## Kazançlar

| Parametre | Değer | Gerekçe |
|---|---|---|
| ω_n, ζ | 0,1 rad/s, 0,8 | ~60 s yerleşme |
| Dönüş hızı sınırı ω_dönüş | 0,06 rad/s (3,4°/s) | teker momentum kapasitesinin %78'i (`h_max / J_y` = 0,077 rad/s), detumble eşiğinin %60'ı; 180° dönüş ~65 s, 90 s'lik dönüş payının içinde |
| Detumble eşiği | 0,1 / 0,02 rad/s | dönüş hızı sınırının üstünde; altı yörünge düzleminde yanlış tetikleme yok (`System.NominalRunIsHealthyOnEveryOrbitPlane`) |
| K_p (kestirim) | 0,05 rad/s | ~20 s bant: güneş sensörü gürültüsünü (0,24°) bastırır |
| K_i | 6×10⁻⁴ | ≈ (K_p/2)²; bias ~1 dk'da yakalanır (adım bias arızası testi) |
| w_s, w_m | 1,0, 0,3 | güneş sensörü (0,24°) manyetometreden daha doğru (gürültü ~0,3°/örnek + kalibrasyon artığı) |
| Boşaltma k | 5×10⁻³ 1/s | ~200 s zaman sabiti; m ≤ 0,2 A·m² |
| B-dot k_b | 1×10⁵ A·m²·s/T | 0,1 rad/s'de dipol doygunlukta |
| Gözlemlenebilirlik açısı | 25° | güneş–B açısı bunun altındayken bias öğrenilmez |

Kazanç taraması (3 tohum × 2 yörünge, **kalibre edilmemiş** manyetometreyle — 0,5° / 300 nT): K_i 1×10⁻⁴–6×10⁻⁴, w_m 0,3–1,0, K_p 0,02–0,05 arasında güneşte p99 2,6–3,4°;
kazançla anlamlı iyileşme yok → sınır geometrik (aşağıda). En basit ayar seçildi.

## Başarım ve sınırı

| Durum (Trick, RUN_nominal, 500 km SSO, LTAN 10:30) | Gerçek yönelim hatası |
|---|---|
| **SIM-04** yakınsama (başlangıç hatası 165°) | 69 s'de < 1° (dönüş hızı sınırından önce 52 s) |
| Güneşte sürekli rejim | medyan **0,28°**, p99 **0,61°** |
| Tutulmada (yalnız manyetometre) | en fazla **0,78°** |

(Kalibre edilmemiş manyetometreyle, ilk sürüm: medyan 0,56°, p99 3,0°, tutulmada 3,3°.)

**Güneş doğrultusu etrafındaki gözlemlenebilirlik sınırı:** güneş yöneliminde +Z güneşe bakar; bu eksen etrafındaki
dönüş yalnız B'nin güneşe dik bileşeninden kestirilir. Manyetometrenin sabit açısal hatası δ ise (hizasızlık +
bias/|B| + ölçek) yönelim hatası ≈ **δ / sin θ** (θ = güneş–B açısı). Kalibre edilmemiş δ ≈ 0,5–1° ile θ = 10°
→ ≈ 3–6° (ilk sürümün p99'u); kalibrasyon artığı δ ≈ 0,1–0,2° ile ≈ 0,6–1°. Güneşte zamanın ~%10'unda θ < 20°. Kazançla değil sensör setiyle (ör. yıldız izleyici) iyileşir. **Veri kümesi açısından:** `adcs.att_err`
kanalında geometriye bağlı gerçekçi bir nominal değişkenlik vardır; anomali modelleri bunu arızadan ayırmalıdır.

## Tohum duyarlılığı (2026-11)

Her koşunun tohumu manyetometrenin sabit hatalarını da çeker; bu yüzden **koşudan koşuya farklı bir nominal
kestirim hatası** vardır. İlk sürümde testler tek tohumla (1) yazılmıştı ve yalnız o tohumda geçiyordu (12 tohumda
nadir SIM-04 gerçek hatası 0,5–4,6°). Düzeltme:

- SIM-04 artık gereksinimin söylediğini ölçer: **kontrol hatası** (kestirim ↔ hedef) 5 tohumda < 1° ve ideal
  kalibre manyetometreyle **gerçek hata** 5 tohumda < 1°.
- Kalibrasyon artığıyla gerçek hata ayrı bir karakterizasyon testinde: 20 tohum, güneşte 600–1200 s, en kötü
  hatanın dağılımı **medyan 0,41°, p90 0,66°, en kötü 0,99°** (ölçütler 0,7° / 1,5°).
- Arıza yayılımı aynı tohumlu arızasız koşuya göre ölçülür (aşağıda), böylece tohuma bağlı temel hata imzayı
  maskelemez.
- Doğrulama: FSW testlerinin tamamı varsayılan tohum 1–8 ile geçer; iki mutasyon (ω_n = 0,01, w_m = 0) SIM-04
  testlerini kırar.

**Veri kümesi için:** kalibrasyon artığı koşular arasında küçük ama gerçek bir nominal değişkenliktir (alan kayması
değil, aynı dağılımın parçası). Kalibre edilmemiş/bozulmuş manyetometre ileride bir operasyonel kayma ya da arıza
senaryosu olabilir (not; kapsam dışı).

## Arıza yayılımı (araştırma için önemli)

`GyroBiasFaultPropagatesThenIsAbsorbed` testi: güneş yöneliminde t = 300 s'de gyro x'e **8σ_ref** adım bias (S1,
P50'deki gibi) eklenince arızalı koşunun gerçek yönelimi aynı tohumlu arızasız koşudan **2,3°** sapar (3 tohumda
±0,003°); kestirici bias'ı ~1–2 dk'da öğrenir, sapma 0,07°'ye iner ve `bias_est` arızayı tam içerir. **Sonuç:** kapalı çevrim, adım şeklindeki sensör arızasının
etkisini **geçici** hâle getirir — telemetride bias'ın kendisi değil, kısa bir yönelim/teker/güç geçişi görünür.
Bu, arıza ailelerinin zorluğunu ve tespit gecikmesini doğrudan etkiler (FAULT_MODEL, EVALUATION_PROTOCOL);
bildiride tartışılmalı.

## Doğrulama özeti

| Test | Sonuç |
|---|---|
| TRIAD (kusursuz sensör) | kestirim hatası < 1e-9 |
| SIM-04 güneş / nadir (60° başlangıç, 600 s, 5 tohum) | son 60 s'de kontrol hatası < 1°; ideal manyetometreyle gerçek hata < 1° |
| Kalibrasyon artığıyla gerçek hata (20 tohum) | medyan 0,41°, en kötü 0,99° |
| Nadir hedef hızı | her 10 Hz adımda n ±%5 (eskiden 0 / 10n) |
| Bias kestirimi (600–1200 s ortalaması, 3 tohum, ideal manyetometre) | gerçek bias ±2,5e-5 rad/s; anlık gezinme < 8e-5 (güneş ekseni) |
| **Tutulmadan geçiş** (3 tohum, 1 yörünge) | gerçek ve kestirim hatası < 6° (eski: 15–48°) |
| Momentum boşaltma (1 yörünge, güçlü artık dipol) | teker momentumu boşaltmasıza göre < ½, < 2e-3 N·m·s |
| B-dot | 0,14 rad/s'den 3000 s'de < ½ |
| Arıza yayılımı | yukarıda |
| Kapsam / determinizm | yalnız `mtq_*_cmd`, `att_err`; aynı girdi = aynı çıktı |
| Mutasyon: Mahony işareti ters | 4 test kırılır |
| Trick: açısal impuls teoremi (model içi impuls) | ΔH = ∫τ dt, %0,00 |

## Sınırlamalar
Uydu üstü manyetik/güneş modeli kusursuz (gerçekte IGRF model hatası); yıldız izleyici yok; ölçek/hizasızlık
kalibrasyonu yok; tekerler arası güç/sıcaklık etkisi yok; MEKF (SIM-15) esnek hedef olarak kaldı.

## Dönüş hızı sınırı neden eklendi (2026-11-20)

Bu notun ilk hali "tam torkta tepe dönüş hızı τ_max/K_d ≈ 0,048 rad/s" diyordu. Yanlıştı: tork doygunluğu hızı
sınırlamaz, yalnız ivmeyi sınırlar; hız PD dengesinde `ω_n |e_q| / ζ`'ye kadar çıkar. Nominal yörüngede (LTAN 10:30)
güneş–nadir dönüşü ~100° olduğu için tepe hız 0,095 rad/s'de, detumble eşiğinin **%5 altında** kalıyordu ve duman
testi yalnız bu yörüngeyi koşturduğu için sorun görünmüyordu. T21a'da arıza şiddet aralığı farklı yörünge
düzlemlerinde sınanırken ortaya çıktı (hepsi **arızasız** koşu, 5 tohum × 2 yörünge):

| LTAN | β | Önce: en büyük \|ω\| | Önce: teker hızı | Önce: sonuç | Sonra: \|ω\| | Sonra: teker hızı | Sonra: en uzun dönüş |
|---|---|---|---|---|---|---|---|
| 12:00 | +2,9° | 0,075 rad/s | 631 rad/s (**doygun**) | çekim tam | 0,058 | 397 rad/s | 45 s |
| 10:30 | −17,4° | 0,082 | 630 (**doygun**) | çekim tam | 0,059 | 400 | 49 s |
| 09:00 | −36,5° | 0,091 | 630 (**doygun**) | çekim tam | 0,060 | 399 | 54 s |
| 07:30 | −52,5° | 0,100 | 606 | **detumble, SAFE 947 s** | 0,060 | 386 | 61 s |
| 06:00 | −59,6° | 0,101 | 556 | **detumble, SAFE 1118 s, çekim yok** | 0,061 | 336 | 65 s |
| 18:00 | +74,4° | 0,074 | 473 | çekim tam | 0,058 | 397 | 44 s |

Yani sınır olmadan (a) nominal koşuda bile bir teker her dönüşte hız sınırına dayanıyordu, (b) E5'in test koşulları
olan |β| = 50–60° düzlemlerinde arızasız koşu yönelimi kaybedip SAFE'e giriyordu. Sınırla birlikte altı düzlemin
hepsinde çekim tam (2 × 300 s), SAFE ve detumble yok, çekim sırasındaki en büyük yönelim hatası 1,1°.
Bedeli: dönüşler 38–42 s yerine 44–65 s sürüyor (dönüş payı 90 s). Nominal telemetri ilk dönüşten (t = 410 s)
itibaren değişti; veri kümesi henüz üretilmediği için geriye dönük bir etkisi yok.
