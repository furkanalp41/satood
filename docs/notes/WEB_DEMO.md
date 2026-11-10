# Web sürümü: simülatör tarayıcıda (WebAssembly)

Kod: `web/` · Çekirdek: `sim/models/system/Spacecraft` (T19) · Komutlar: `make web`, `make web-test`, `make web-serve`.

## Soru ve cevap

**Simülasyon ortamı web'e taşınabilir mi?** Evet, ve taşındı. Modeller Trick'ten bağımsız C++ olduğu için (ADR-001)
ve T19'daki `Spacecraft` zamanlayıcısı Trick ile bit-aynı sonuç verdiği için, simülatörün tamamı Emscripten ile
WebAssembly'ye derlenip tarayıcıda sunucusuz çalışıyor. Trick'in kendisi taşınmadı: Trick zamanlama, giriş dosyası ve
kayıt içindir; tarayıcıda bu işleri sayfa yapıyor.

| | Trick (veri kümesi) | Web sürümü |
|---|---|---|
| Modeller | `sim/models/**` | aynı kaynak dosyalar |
| Zamanlayıcı | `S_define` | `Spacecraft.cpp` (aynı job tablosu) |
| Derleyici / libm | GCC / glibc (Docker imajı) | Clang (Emscripten) / musl |
| Çıktı | DRAscii CSV | sayfadaki grafikler |
| Kullanım | veri kümesi üretimi, deneyler | tanıtım, eğitim, hızlı keşif |

## Ne kadar aynı?

`make web-test` iki yörüngelik nominal koşuyu yerel derlemenin (`satood_run`) çıktısıyla 50 kanalda karşılaştırır:

- Bayraklar (mod, çekim, verici, ısıtıcı, güneş geçerli) **birebir aynı**.
- Sürekli kanallarda en büyük fark tam ölçeğin **5×10⁻¹⁴**'ü: yalnız matematik kütüphanesinin son bit farkları.
- WebAssembly ve JavaScript yedeği birbiriyle bit-aynı.
- Hız: iki yörünge Node'da 0,3 s (≈ 38 000× gerçek zaman); JavaScript yedeği ≈ 15 000×.

Yerel derleme de Trick ile bit-aynı olduğundan (INTEGRATION.md), web sürümü Trick koşusunu pratikte yeniden üretir.
Yine de **veri kümesi yalnız Trick imajıyla üretilir**: bit düzeyinde tekrarlanabilirlik tek bir araç zinciri ister.

### Bu karşılaştırmanın yakaladığı hata

İlk karşılaştırmada fark son bit düzeyinde değildi: t = 0'da jiroskop aynı, manyetometre üçüncü basamakta farklıydı.
Neden: manyetometrenin üç ölçek hatası tek bir fonksiyon çağrısının argümanları olarak çekiliyordu ve C++ argümanların
hesaplanma sırasını belirlemez (GCC sağdan sola, Clang soldan sağa). Aynı tohum derleyiciye göre farklı bir uydu
üretiyordu; macOS (Clang) ile Linux (GCC) arasındaki farkların da bir nedeni buydu. Düzeltme PR #72'de:
çekişler ayrı deyimlerde, GCC'nin sırasıyla (Linux/Trick sonuçları değişmedi), koruma testi ve CONTRIBUTING kuralı.

## Sayfa

- **Durum şeridi:** görev zamanı, uçuş yazılımı modu, ışık/tutulma, batarya (gerçek ve tahmin), bus, batarya
  sıcaklığı, gerçek yönelim hatası, faydalı yük.
- **Yönelim görünümü:** uydu yörünge çerçevesinde (Dünya aşağıda, hız sağa), güneş yönü ve kamera ekseni; yanında
  yörünge halkası ve tutulma yayı. Altında görev zaman çizelgesi (mod, çekim, verici, ısıtıcı, tutulma, arıza).
- **Grafikler:** Yönelim, Güç, Isıl, Faydalı yük sekmeleri; ortak zaman imleci, tutulma ve arıza bantları. Her
  grafikte tek ölçü birimi var; gerçek ve ölçülen değerler yan yana (sensör arızası ikisini ayırır).
- **Arıza enjeksiyonu:** 6 sensör ve 6 bileşen senaryosu; şiddet ayarlanabilir. Adres sonuna `#tbatt` gibi bir ad
  yazılınca sayfa o arızayla açılır.
- **Telemetri çerçevesi:** 50 kanalın anlık değerleri, birimleri ve nominal aralıkları (aralık dışı değer işaretlenir).
- Denetimler: hız (1×–1200×), yerel düğüm saati (β açısı; 06:00'da tutulma yok), tohum.

### Tanıtım enjektörü ≠ veri kümesi enjektörü

`web/src/satood_wasm.cc` içindeki enjektör yalnız sayfa içindir. ARCHITECTURE §5.2'deki bias, drift, stuck ve noise
formüllerini uygular (şiddet σ_ref cinsinden) ve `ComponentFaults` kancalarını doğrudan yazar. Veri kümesinin
enjektörü T20'de `sim/models/faults` altında yazılacak (etiket akışı, olasılıklı aileler, `scale`).

## Simülatörden öğrenilenler (T20/T21 ve bildiri için)

Sayfayla oynarken görülen, arıza modeli için önemli üç davranış:

1. **Aynı arızanın imzası yörünge fazına bağlı.** 8σ jiroskop sapması güneşteyken 1–2 dakikada emilir (kestirici
   bias'ı öğrenir; ADCS_FSW.md). Tutulmada enjekte edilince emilmez: bias yalnız güneş geçerliyken öğrenildiği için
   gerçek yönelim hatası büyümeye devam eder (15 dakikada ≈ 13°), uçuş yazılımının gördüğü hata ise ≈ 1,5°'de kalır.
   Arıza başlangıç zamanı rastgele seçildiğinden veri kümesinde iki tür imza da olacak; zorluk analizi bunu
   hesaba katmalı.
2. **Ölçüm ile gerçek arasındaki fark yalnız simülatörde görülür.** Batarya termistörü +55 °C okuyunca uydu SAFE'e
   girer, oysa batarya sağlıklıdır. Telemetride bunu ayırt eden tek şey diğer kanallarla tutarsızlıktır; dedektörün
   öğrenmesi gereken de bu bağlaşımdır.
3. **P50 arıza fazından sonra yazılan kanallar** (`pl.*`, `fsw.mode`, `com.tx_on`, `eps.batt_soc_est`) sensör arızası
   hedefi olamaz; `faults.yaml` hedef grupları zaten yalnız ADCS, EPS ve ısıl sensörlerini içeriyor.

## Yayımlama

`web/` klasörü statik bir sitedir (GitHub Pages, Vercel, herhangi bir dosya sunucusu). Depo şu an özel (ADR-007);
**herkese açık yayımlama bildiri gönderimiyle birlikte ekip kararıdır**. O zamana kadar sayfa yerelde (`make
web-serve`) ya da özel bir bağlantıyla paylaşılır. `web/make_page.py`, stil ve betiği gömülü tek dosyalık bir sayfa
üretir (`dist/page.html`); çekirdek dosyaları yanında yayımlanır.

## Sınırlamalar
- Koşu parametrelerinden yalnız tohum, yerel düğüm saati ve başlangıç şarjı ayarlanabiliyor.
- Geçmiş son 6 saatle sınırlı (saniyede bir satır).
- Isıl başlangıç koşulları Trick'teki gibi 20 °C: ilk yörüngeler soğuma geçişidir (INTEGRATION.md).
- Tarayıcı WebAssembly'yi engelliyorsa sayfa JavaScript derlemesine geçer (daha yavaş, aynı sonuç).
