# SatOOD web sürümü

Simülatörün tarayıcıda çalışan sürümü: `sim/models` altındaki C++ modelleri ve Trick'siz zamanlayıcı
(`sim/models/system/Spacecraft`) WebAssembly'ye derlenir; sunucu gerekmez. Ayrıntı ve doğrulama:
[`docs/notes/WEB_DEMO.md`](../docs/notes/WEB_DEMO.md).

```bash
make web          # derle -> web/dist/satood.js (WebAssembly) + satood_asm.js (JavaScript yedeği)
make web-test     # Node duman testi: zaman çizelgesi, veri dengesi, yerel derlemeyle 50 kanal karşılaştırması
make web-serve    # http://127.0.0.1:8791 adresinde aç
```

`make web`, PATH'te `em++` varsa onu, yoksa Docker'daki `emscripten/emsdk:3.1.74` imajını kullanır.

| Dosya | İçerik |
|---|---|
| `src/satood_wasm.cc` | C arayüzü: adım atma, satır tamponu, kanal üst verisi, tanıtım arıza enjektörü |
| `build.sh` | Emscripten derlemesi (tek dosya; wasm ikilisi JS'in içinde) |
| `index.html`, `app.css`, `app.js` | sayfa: durum şeridi, yönelim görünümü, grafikler, arıza formu, telemetri tablosu |
| `make_page.py` | stil ve betiği gömülü tek dosyalık sayfa (`dist/page.html`) |
| `test/smoke.mjs` | çekirdeğin Node duman testi |
| `test/page_check.cjs` | sayfanın başsız tarayıcı denetimi (isteğe bağlı; playwright-core + Chrome) |

Senaryo bağlantıları: adresin sonuna bir arıza adı eklenirse sayfa o arıza enjekte edilmiş hâlde açılır, ör.
`index.html#tbatt`. Adlar: `gyro`, `sun`, `tbatt`, `ibatt`, `vbus`, `mag`, `panel`, `batt`, `rw`, `heater`,
`latchup`, `coating`.

Buradaki arıza enjektörü yalnız tanıtım içindir; veri kümesinin enjektörü `sim/models/faults` (T20) olacak ve veri
kümesi yalnız Trick ile üretilir.
