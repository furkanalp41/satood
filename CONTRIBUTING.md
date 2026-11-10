# Katkı Rehberi

## Git akışı

- `main` korumalıdır: doğrudan push yok, PR + **diğer kişinin onayı** + CI yeşil.
- Dal adı: `feat/T15-eps-model`, `fix/T20-stuck-label`, `docs/…`, `exp/T51-lofo`.
- Commit: Conventional Commits — `feat(eps): add Li-ion ECM`, `test(orbit): …`, `docs: …`.
- Her PR açıklamasında: ilgili görev (`Closes #12`), karşılanan gereksinimler (`SIM-06, SIM-07`),
  nasıl test edildi.
- Büyük iş → önce **arayüz PR'ı** (başlık dosyası + boş test), sonra gövde PR'ı. Böylece bağımlı
  kişi arayüz birleşince çalışmaya başlar.

## Kod kuralları

### C++ (sim/models)
- C++17, `sim/models/<alt_sistem>/{include,src}`; **Trick başlığı include edilmez** (ADR-001).
- **Rastgele çekişler ifade başına bir tane:** `f(rng.normal(), rng.normal())` yazma. C++ fonksiyon
  argümanlarının hesaplanma sırasını belirlemez (GCC sağdan sola, Clang soldan sağa); aynı tohum derleyiciye
  göre farklı sonuç verir. Her çekişi ayrı bir deyimde adlandır ya da küme parantezli ilklendirme kullan
  (`Vec3 v{rng.normal(), rng.normal(), rng.normal()}` soldan sağa garantilidir).
- Her başlıkta Trick header bloğu: `PURPOSE`, `.cpp` varsa `LIBRARY DEPENDENCIES`.
- Trick'in göreceği üyeler (input.py'dan ayarlanan veya DR ile kaydedilen) düz tipler/diziler:
  `double r_eci[3]; /* (m) position */` — birim parantez içinde, Trick/udunits biçiminde.
  `Vec3`/`Quat` (`common/include/vec.hh`) yalnızca hesaplama içinde kullanılır.
- Model arayüz sözleşmesi:
  ```cpp
  class Xyz {
  public:
      /* parametreler: input.py / params.json'dan */
      /* durum: Trick tarafından kaydedilebilir */
      Xyz();                  // makul varsayılanlar
      void init(...);         // ("initialization") — parametrelerden türetilen durum
      void step(double dt, ...);  // (dt, dt, "scheduled") — [t-dt, t] aralığı, sabit adım RK4
  };
  ```
- Girdi/çıktı yapıları ve zaman semantiği: [`docs/INTERFACES.md`](docs/INTERFACES.md).
- Rastgelelik yalnızca `satood::Rng` ile ve alt sisteme ait `Stream` ile (determinizm, §4.5).
- Fiziksel sabitler `common/include/constants.hh`'de; sihirli sayı yok.
- Her model için `tests/cpp/test_<model>.cc`; analitik bir çözümle karşılaştırma tercih edilir.
- Biçim: `clang-format` (Google tabanlı, 4 boşluk, 110 sütun — `.clang-format`).

### Python (python/satood)
- Python 3.11+, `uv`; `ruff check` + `pytest` temiz olmalı.
- `schema_gen.py` elle düzenlenmez; kanal adları her zaman `schema_gen`'den.
- Model girdisine etiket/truth sütunu giremez (ARCHITECTURE §7.2) — veri yükleyici bunu zorlar.
- Deneyler yalnızca YAML ile tanımlanır; notebook'lar sonuç üretmez, sadece görselleştirir.

## Telemetri kanalı ekleme
1. `configs/channels.yaml` sonuna ekle (sıra = ID; araya ekleme yok).
2. `make codegen` → üretilmiş C++/Python/DR dosyaları güncellenir; hepsini commit et.
3. Kanalı dolduran modeli ve `TelemetrySimObject` paketlemesini güncelle.

## Görev planı
Plan değişikliği = `planning/tasks.yaml` düzenle → `python3 scripts/render_tasks.py` → PR.
