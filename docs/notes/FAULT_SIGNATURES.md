# Arıza imzaları — bileşen aileleri (T21a, T21b)

Bir bileşen arızası telemetride hangi kanallarda, ne büyüklükte iz bırakıyor? Bu not her aile için ölçümü, şiddet
aralığının gerekçesini ve imzayı koruyan testleri toplar. Yöntem [VV](VV.md) notundaki gibi: aynı tohumlu arızalı ve
arızasız koşu karşılaştırılır; rastgele sayılar aynı olduğu için her fark arızadan gelir.

| Aile | Görev | Durum |
|---|---|---|
| C3 `rw_friction` | T21a | bu notta (§1) |
| C1, C2, C4, C5, C6 | T21b | eklenecek |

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
