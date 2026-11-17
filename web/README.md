# SatOOD web sürümü

Simülatörün tarayıcıda çalışan sürümü: `sim/models` altındaki C++ modelleri ve Trick'siz zamanlayıcı
(`sim/models/system/Spacecraft`) WebAssembly'ye derlenir; sunucu gerekmez. Ayrıntı ve doğrulama:
[`docs/notes/WEB_DEMO.md`](../docs/notes/WEB_DEMO.md).

```bash
make web          # derle -> web/dist/satood.js (WebAssembly) + satood_asm.js (JavaScript yedeği) + three.min.js
make web-test     # Node duman testi: zaman çizelgesi, veri dengesi, yerel derlemeyle 50 kanal karşılaştırması
make web-serve    # http://127.0.0.1:8791 adresinde aç
```

**Önce `make web` şart:** `web/dist/` depoda yok; `make web-serve` tek başına "çekirdek yüklenemedi" kutusunu gösterir.
`make web`, PATH'te `em++` varsa onu (macOS: `brew install emscripten`), yoksa Docker'daki `emscripten/emsdk:3.1.74`
imajını kullanır; three.js'i (r160) sağlama toplamını doğrulayarak indirir (`fetch_three.sh`).

| Dosya | İçerik |
|---|---|
| `src/satood_wasm.cc` | C arayüzü: adım atma, satır tamponu, kanal üst verisi, tanıtım arıza enjektörü |
| `build.sh` | Emscripten derlemesi (tek dosya; wasm ikilisi JS'in içinde) |
| `index.html`, `app.css`, `app.js` | sayfa: üç boyutlu sahne ve denetimleri, durum şeridi, grafikler, arıza formu, telemetri tablosu |
| `scene3d.js` | üç boyutlu sahne (three.js): Dünya, atmosfer, yıldızlar, Güneş ve modellerdeki ölçülerle kurulan uydu |
| `assets/` | görsel varlıklar: Dünya dokuları, bulut haritası, gök, uydu yüzey dokuları, kapak videosu, arka planlar (kaynaklar: WEB_DEMO.md) |
| `fetch_three.sh` | three.js'i sürümü ve özeti sabit olarak `dist/` altına indirir |
| `make_page.py` | stil ve betikleri gömülü tek dosyalık sayfa (`dist/page.html`) |
| `test/smoke.mjs` | çekirdeğin Node duman testi |
| `test/page_check.cjs` | sayfanın başsız tarayıcı denetimi (isteğe bağlı; playwright-core + Chrome; WebGL'li ve WebGL'siz) |

C arayüzü CI'da da derlenir ve sınanır: `tests/cpp/test_web_api.cc` (Emscripten gerekmez, `make test-cpp`).

Senaryo bağlantıları: adresin sonuna bir arıza adı eklenirse sayfa o arıza enjekte edilmiş hâlde açılır, ör.
`index.html#tbatt`. Arıza T+08:30'da, uydu güneşteyken girer ve 7 dakika sonrası gösterilir. Adlar: `gyro`, `sun`, `tbatt`, `ibatt`, `vbus`, `mag`, `panel`, `batt`, `rw`, `heater`,
`latchup`, `coating`.

Buradaki arıza enjektörü yalnız tanıtım içindir; veri kümesinin enjektörü `sim/models/faults` (T20) olacak ve veri
kümesi yalnız Trick ile üretilir.
