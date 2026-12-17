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
- **Üç boyutlu sahne:** aşağıdaki bölüm. Altında görev zaman çizelgesi (mod, çekim, verici, ısıtıcı, tutulma, arıza).
- **Grafikler:** Yönelim, Güç, Isıl, Faydalı yük sekmeleri; ortak zaman imleci, tutulma ve arıza bantları. Her
  grafikte tek ölçü birimi var; gerçek ve ölçülen değerler yan yana (sensör arızası ikisini ayırır).
- **Arıza enjeksiyonu:** 6 sensör ve 6 bileşen senaryosu; şiddet ayarlanabilir. Adres sonuna `#tbatt` gibi bir ad
  yazılınca sayfa o arızayla açılır. Sayfa T+08:30'da açılır (uydu gündüz yüzünde, ilk çekim sürüyor); senaryo
  arızası bu anda, yani güneşteyken girer ve 7 dakika izlenir. Böylece `#gyro` ve `#sun` açıklamalarındaki
  davranışı gösterir (ilk sürümde arıza tutulmanın içine düşüyordu).
- **Telemetri çerçevesi:** 50 kanalın anlık değerleri, birimleri ve nominal aralıkları (aralık dışı değer işaretlenir).
- Denetimler: hız (1×–1200×), yerel düğüm saati (β açısı), tohum. Tutulmasız seçenek 18:00'dir (β = +74°): başlangıç tarihi 2027-01-01'de güneşin
  dik açıklığı −23° olduğu için 06:00 yörüngesi β = −60°'de kalır ve %24 tutulma görür (T1A, PR #76).

### Üç boyutlu sahne (`web/scene3d.js`, three.js r160)

Sahne hiçbir şeyi kendisi hesaplamaz; her karede simülatörün son iki satırı arasında ara değer alır (konum doğrusal,
kuaterniyon küresel) ve çizer.

| Sahnede | Kaynağı |
|---|---|
| Uydunun konumu ve yörüngesi | `r_eci`, `v_eci` (ortam modeli) |
| Uydunun yönelimi | `q_b_i` (ADCS dinamiği, gerçek durum) |
| Güneş'in yönü, uydunun aydınlanması ve gölgesi, tutulma | `sun_eci`, `eclipse` |
| Dünya'nın dönüşü | görev zamanı × yer dönme hızı (başlangıç boylamı keyfî) |
| Isıl görünümdeki renkler | on ısıl düğümün gerçek sıcaklığı (`temp_true`), sabit ölçek −30…+50 °C |
| Tekerlerin dönüşü (ısıl görünüm) | `adcs.rw*_speed` (görsel hız ölçeklenir) |
| Görüntüleme konisi ve yer izi | `pl.state` = çekim; yön gövde −Z (kamera ekseni) |
| Verici halkaları | `com.tx_on` |

Uydu geometrisi sahnede kopya sayı olarak durmaz, çalışma anında simülatörden okunur (`sat_face_area`,
`sat_panel_area`, `sat_panel_normal`; PR #74 incelemesi): gövde kutusu ısıl modelin yüz alanlarından türetilir
(0,100 × 0,226 × 0,366 m), her paneldeki hücre sayısı EPS'in aktif hücre alanının 30,18 cm²'lik hücreye bölümüdür
(+X'te 16, ±Y'de 8'er, iki kanatta 6'şar; hücreler 4 × 8 cm çizilir), panelin yüzü EPS'in panel normalidir. Kamera
−Z, güneşe çevrilen eksen +Z (ADCS FSW). Sahnenin dayandığı varsayımları (kutu gövde, tam sayıda hücre, eksene
paralel normaller, iki eşit kanat) `WebApi.SceneGeometryComesFromTheModels` sınar; model değişip bu varsayımlar
bozulursa test kırılır, sahne de konsola uyarı yazar. **Simüle edilmeyen, yalnız görsel olanlar:** Dünya'nın bulut ve yüzey dokusu, antenlerin,
yıldız izleyicinin ve sensörlerin gövdedeki yeri, iç düğümlerin kutu biçimleri, koninin açısı ve halkaların biçimi.
Yer istasyonu geçişleri simülatörde zaman çizelgesidir; belirli bir yer konumu olmadığı için sahnede istasyon yok.

Görünümler: **Uydu** (takip kamerası yörünge çerçevesinde; sürükle, ok tuşları, +/−, iki parmak, Ctrl+tekerlek),
**Yörünge** (Dünya'nın tamamı, yörünge çizgisi, gün-gece çizgisi), **Kamera** (gövde −Z ekseni boyunca geniş açı).
**Isıl görünüm** dış yüzleri saydamlaştırır ve batarya, OBC, faydalı yük, teker grubunu gerçek sıcaklıklarıyla
boyar; **yön okları** Güneş, nadir, hız ve gövde eksenlerini etiketleriyle gösterir. Azaltılmış hareket tercihi
açıksa kamera kendiliğinden dönmez. Uydu 0,37 m, Dünya 6371 km olduğu için iki ayrı sahne aynı bakış yönüyle art arda
çizilir (tek sahnede kayan nokta duyarlığı yetmez).

WebGL yoksa (ya da grafik bağlamı kaybolursa) sahnenin yerinde kısa bir açıklama görünür; simülasyon, grafikler ve
arıza enjeksiyonu çalışmaya devam eder.

Görsel varlıklar (`web/assets/`, toplam 4,4 MB):

| Dosya | Kaynak |
|---|---|
| `earth_day.jpg`, `earth_night.jpg` | NASA Blue Marble ve Black Marble (kamu malı); `three-globe` paketindeki kopyalar |
| `earth_masks.jpg` | G: su maskesi, B: yükseklik (NASA kaynaklı; `three-globe`); R kanalı boş |
| `earth_clouds.jpg` | bulut haritası; üretken yapay zekâ (gerçek hava durumu değil) |
| `sky.jpg` | Samanyolu ışıması; üretilen panoramadan nokta yıldızlar ayıklandı, keskin yıldızlar sahnede nokta olarak çizilir |
| `solar_cell.jpg`, `mli_gold.jpg`, `radiator.jpg`, `anodized.jpg` | uydu yüzey dokuları; `solar_cell.jpg` tek hücrelik kesintisiz karo |
| `hero.mp4`, `hero_poster.jpg` | kapak: yörüngeden gün doğumu (video 720p, 10 s, sessiz) |
| `bg_blueprint.jpg`, `bg_mission.jpg` | sayfa arka planı ve alt bant |

NASA kaynaklı olmayan her şey üretken yapay zekâ ile üretildi (Higgsfield; görseller GPT Image 2.6, video Seedance 2.0):
gerçek gözlem ya da gerçek bir uydunun fotoğrafı değildir, sayfanın altında da böyle yazar. Hiçbirinde NASA amblemi ya
da kurum işareti yoktur; tema "görev kontrol" estetiğidir. Önceki açık nokta (lisansı belirsiz three.js bulut dokusu)
kapandı: o doku artık depoda yok.

Tema: sayfa her zaman koyudur (`data-theme="dark"` `app.js` içinde atanır). Kapak videosu sahne kurulduktan sonra
başlar, görünmezken durur, hareket azaltma tercihinde hiç yüklenmez (poster kalır). Başsız Chrome'da
`--ignore-gpu-blocklist` donanım video çözmeyi de açar ve bu makinede WebGL bağlamını düşürür; denetimlerde
`--disable-accelerated-video-decode` eklenir.

### Doğrulama

- `tests/cpp/test_web_api.cc` (CI, Emscripten'siz): C arayüzü yerel derlenir; sayfanın kullandığı kanal ve alan
  adları, sahnenin kurulduğu geometri (yukarıda), sahne girdilerinin fizikselliği, iki yörüngelik duman ölçütleri,
  tanıtım arızaları.
- `web/test/page_check.cjs` (yerel, başsız Chrome): WebGL'siz, WebGL'li ve tek dosyalık sayfada; üç görünüm, ısıl
  görünüm, yön okları, sürükleme, telefon genişliği, konsol hatası yok.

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

`web/` klasörü statik bir sitedir (GitHub Pages, Vercel, herhangi bir dosya sunucusu). Depo 2026-12-18'den beri
herkese açık (ADR-007); site ise arama motorlarına kapalı tutuluyor ve bağlantının duyurulması hâlâ ekip kararı
(aşağıda "Vercel yayını"). Sayfa yerelde `make web-serve` ile de açılır. `web/make_page.py`, stil ve betiği gömülü tek dosyalık bir sayfa
üretir (`dist/page.html`); çekirdek dosyaları yanında, dokular `assets/` altında yayımlanır, three.js cdnjs'ten yüklenir.

## Sınırlamalar
- Koşu parametrelerinden yalnız tohum, yerel düğüm saati ve başlangıç şarjı ayarlanabiliyor.
- Geçmiş son 6 saatle sınırlı (saniyede bir satır).
- Isıl başlangıç koşulları Trick'teki gibi 20 °C: ilk yörüngeler soğuma geçişidir (INTEGRATION.md).
- Tarayıcı WebAssembly'yi engelliyorsa sayfa JavaScript derlemesine geçer (daha yavaş, aynı sonuç).
- Dünya dokusu 10 km/piksel: yakından bakınca (Uydu ve Kamera görünümleri) yüzey bulanıktır; ayrıntı gürültüyle
  tamamlanır, gerçek coğrafya değildir.

## Vercel yayını

Site 2026-11-12'de Furkan'ın isteğiyle yayına alındı (`web/deploy_vercel.sh --prod`; önce `make web`). Adres
2026-11-28'den beri **https://satood.dev** (alan adı Vercel üzerinden alındı, `satood-demo` projesine bağlı; eski
https://satood-demo.vercel.app adresi de çalışır). Yalnız sayfanın çalışması için gereken dosyalar gider: `index.html`, `app.css`, `app.js`, `scene3d.js`,
`assets/`, `dist/satood*.js`, `dist/three.min.js`. Depo kaynağı, testler ve veri gitmez; ancak derlenmiş simülatör
çekirdeği (`satood.js`, `satood_asm.js`) herkese açık olur. Arama motorlarına kapalıdır (`vercel.json`:
`X-Robots-Tag: noindex`), ama bağlantıyı bilen herkes açabilir. Depo artık herkese açık olduğu için (ADR-007,
2026-12-18) site kaynağın gösterdiğinden fazlasını açmıyor; `noindex`'i kaldırmak ve bağlantıyı duyurmak ayrı bir
ekip kararı. Kaldırmak için: `vercel remove satood-demo`.
