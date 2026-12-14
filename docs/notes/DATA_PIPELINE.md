# Veri katmanı — normalizasyon ve sonu-hizalı pencereler (T40)

Kod: `python/satood/data/` (`Normalizer`, `WindowDataset`, `check_disjoint`, `select_channels`) · Testler:
`tests/python/test_windows.py` · Gereksinim: ML-03; sızıntı kuralları 1, 2, 4 (ARCHITECTURE §7.2).

## Kararlar (Büşra, 2026-10-26)

| # | Karar | Neden |
|---|---|---|
| 1 | İstatistikler **yalnız train-nominal** koşulardan; faulty (index `kind` veya `fault_active`) → hata | Test/arıza bilgisinin normalizasyon yoluyla modele sızmaması (kural 2) |
| 2 | `sensor`/`state`/`cmd` → z-score; `flag` → `range` ile [0, 1] | 0/1/2 ayrık değerlerin z-skoru anlamsız |
| 3 | `std = max(std_train, sigma_ref, 1e-12)` | Nominalde sabit kanalda küçük sapma 10⁶σ'luk sahte sinyal üretmesin |
| 4 | Pencere etiketi = **bitiş anındaki** `fault_active`, `fault_family` | Skor da bitiş anına atanır (EVALUATION §1); "pencerede herhangi bir an" etiketi alarmı onset'ten önce doğru sayar ve gecikmeyi yapay küçültürdü |
| 5 | Pencereler kopyalanmaz: koşu başına normalize `float32` dizi + bitiş indeksleri; pencere = dilim görünümü | Tam veri kümesinde pencere tensörü bellek/disk sınırını aşar |

## Sözleşme

```
t_end anındaki pencere = normalize telemetri satırları [t_end − L + 1, t_end]   (gelecek yok)
ilk pencere: t_end = warmup_s + L − 1 (ısınma örneği yok)   warmup_s = 600, L = 128 → 727 s; stride: eğitim 8, test 1
normalizasyon: yalnız t ≥ warmup_s satırları; t 1 Hz ve boşluksuz olmalı (aksi hata)
x: np.ndarray [L, C] float32 (görünüm)   C = 50 (varsayılan) ya da channels alt kümesi
y_active, y_family: bitiş anındaki etiket   run_id, t_end: skorun atanacağı an
```

## Kullanım (model yazarları için)

```python
from satood.data import Normalizer, WindowDataset, check_disjoint

check_disjoint(train=train_ids, val=val_ids, test=test_ids)        # kural 1 (listeler T32'den)
norm = Normalizer.fit(root, train_nominal_ids)                       # kural 2 (t ≥ 600 s satırları)
norm.check_not_fitted_on(val_ids + test_ids)                         # fit listesi meta['run_ids']'te
norm.save(out / "normalizer.json")

train = WindowDataset(root, train_ids, norm, L=128, stride=8)
w = train[0]                       # Window(x[L, C], y_active, y_family, run_id, t_end)
X, y, meta = train.arrays()        # küçük kümeler / sklearn / GBDT: KOPYA [N, L, C]

test = WindowDataset(root, test_ids, norm, stride=1)
view, meta = test.iter_run(run_id)  # stride-1 görünüm [m, L, C] + t_end / etiketler → skorlar t_end'e
```
`torch` kullanan modeller (T42–T44) `WindowDataset`'i kendi `torch.utils.data.Dataset` sarmalayıcılarıyla kullanır;
çekirdek katman yalnız `numpy`/`pandas`'a bağlı.

## Mock ile uçtan uca (`make mock`: 20 nominal + 60 faulty × 11 400 s, 212 MB)

| Adım | Sonuç |
|---|---|
| `Normalizer.fit` (12 nominal koşu) | 0,05 s |
| Eğitim `WindowDataset` (12 koşu, stride 8) | 16 020 pencere (koşu başına 1335), ilk `t_end` = 727 s, `(128, 50) float32` |
| `arrays()` | 415 MB kopya. Tam veri kümesinde (~1600 eğitim koşusu) ~55 GB olur → büyük modeller `__getitem__`/`iter_run` ile akış kullanmalı |
| Test (10 faulty koşu, stride 1) | 106 730 pencere; tek koşunun görünümü `(10673, 128, 50)`, ek bellek yok |

## Ham → veri kümesi (T23, DS-03)

Kod: `python/satood/io/convert.py` · Testler: `tests/python/test_convert.py` ·
Komut: `make dataset-convert RAW=raw OUT=data/satood-v1.0 VERSION=1.0 JOBS=4`

### Ham koşu dizini (T22 → T23 sözleşmesi; T22 incelemesinde kesinleşir)

```
raw/<run_id>/
├── params.json        # run_id (= dizin adı), seed, duration_s, faults [FaultSpec listesi], (ops.) ltan_hours,
│                      # campaign, sim_commit, trick_version, image_digest, source
├── log_telemetry.csv  # Trick DR: başlık "ad {birim}", ilk sütun sys.exec.out.time   — ya da —
├── telemetry.csv      # satood_run --out --labels: ilk sütun time
└── events.json        # FaultInjector; nominal koşuda yoksa [] sayılır
```

`params.faults` öğesi `faults.json` / `satood_run --fault` biçimindedir: `family, target, t_onset, t_end (<0: koşu
sonu), severity`, ops. `fault_id` (yoksa sıra), `profile`, `p`.

### Denetimler (biri bile tutmazsa koşu veri kümesine girmez, `rejected.json`'a nedeniyle yazılır)

| Denetim | Neyi yakalar |
|---|---|
| `params`: `run_id` = dizin adı, `seed` tam sayı, `duration_s` pozitif tam saniye, `faults` liste | Yanlış dizine kopyalanmış ya da eksik kampanya kaydı |
| Sütunlar tam olarak `t` + 50 kanal + 5 etiket, **sıra dahil** | Şema sürümü farklı bir simülatörle üretilmiş koşu |
| `t = 0, 1, …` boşluksuz; satır sayısı `duration_s` ya da `duration_s + 1` | Yarıda kesilmiş koşu, atlanan kayıt |
| Bütün değerler sonlu, kanallar float32'ye sığıyor | Patlayan integratör (NaN), sessiz `inf` |
| Olaylar: bilinen aile, aileye uygun hedef, `family_code`/`target_id` tutarlı, `0 ≤ t_onset < t_end ≤ duration_s`, tekil `fault_id` | Bozuk olay listesi (#77 incelemesi, bulgu 3) |
| `params.faults` ↔ `events.json`: aynı arızalar, aynı aile/hedef/aralık/şiddet/profil | Simülatörün reddettiği (`n_rejected`) ya da kampanyanın istemediği arıza: "arızalı" sanılan nominal koşu |
| Etiketler olay listesinden **yeniden kurulur** ve CSV ile karşılaştırılır | Etiket–olay uyuşmazlığı; kural `FaultInjector::label` ile aynı: yarı açık aralık, aynı anda birden çok arızada en erken başlayan (eşitlikte listede önce gelen), tam şiddet |

Son denetim, sim/RUN_fault'taki 8 üst üste binen arızalı Trick koşusunda da birebir tutuyor (test).

### Kararlar (Claude önerdi, 2026-12-14; ham dizin kısmı T22 ile kesinleşir)

| # | Karar | Neden |
|---|---|---|
| 1 | Veri kümesi `t ∈ [0, duration_s)`: simülatörün yazdığı `t = duration_s` satırı atılır | Etiket aralığı yarı açık; Trick o satırda koşu sonuna kadar süren arızayı hâlâ etkin gösteriyor, olay listesinde ise `t_end = duration_s`. Mock da `duration_s` satır |
| 2 | Etiketler CSV'den alınır ama olay listesinden yeniden kurulanla **bire bir** aynı olmalı | Etiket = model hedefi; iki bağımsız kaynağın uyuşması sessiz kaymayı yakalar |
| 3 | Reddedilen koşu yazılmaz; diğerleri dönüştürülür, CLI çıkış kodu 1 | Tek bozuk koşu 2 700 koşuluk üretimi durdurmasın, ama gözden de kaçmasın |
| 4 | Çıktıda zaten olan koşu atlanır (kaldığı yerden devam) | `write_run` atomik (ADR-003); yarıda kalan `.tmp` dizinleri index'e ve manifest'e girmez |
| 5 | Manifest'te zaman damgası yok; her dosyanın SHA-256'sı + bunlardan `dataset_sha256` | Aynı girdi → bit-aynı manifest (`--jobs` sayısından bağımsız; test) |
| 6 | Farklı `sim_commit`/`trick_version`/`image_digest` ile üretilmiş koşular tek veri kümesinde olamaz | Simülatör değiştiyse veri kümesi de değişmiştir |
| 7 | Telemetri Parquet'i `BYTE_STREAM_SPLIT` + zstd | Kayıpsız; float32 baytlarını ayrı akışlara dizince zstd üs baytlarını iyi sıkıştırıyor |

### Manifest

`version` (T40 `Normalizer` okuyor), `schema_version`, `schema_sha256` (kanal + arıza tabloları), `channels`,
`label_columns`, `sim` (`sim_commit`, `trick_version`, `image_digest`: CLI'dan, yoksa params'tan), `campaign`,
`counts` (`runs`, `nominal`, `faulty`, `by_family`), `files` (göreli yol → SHA-256; `manifest.json` hariç),
`dataset_sha256`. `verify_manifest(root)` eksik, fazla ve değişmiş dosyaları listeler (tek bayt değişikliği dahil).

### Boyut ve hız (11 400 s'lik `satood_run` koşusu)

| Kodlama | telemetry.parquet |
|---|---|
| zstd (önceki) | 2,61 MB |
| zstd seviye 9 | 2,61 MB |
| **BYTE_STREAM_SPLIT + zstd (seçilen)** | **1,57 MB**, yazım ~4 ms |
| BYTE_STREAM_SPLIT + zstd seviye 19 | 1,48 MB, yazım ~90 ms |

Kalan boyutun çoğu sensör gürültüsü: float32 mantisinin düşük bitleri rastgele, kayıpsız sıkışmaz. Koşu başına
toplam ~1,6 MB (etiketler 36 kB) → v1.0 (≈ 2 700 koşu) ≈ 4,3 GB (ARCHITECTURE'daki ~3 GB tahmininin üstünde; disk planı R4).
Dönüştürme koşu başına ~0,1 s; darboğaz simülasyon.

## Sınırlamalar / sonraki adımlar
- Koşular bellekte normalize edilmiş tutulur (koşu başına ~2,3 MB). Tam veri kümesinde ~6 GB; gerekirse koşu bazlı
  önbellek/tembel yükleme (T23 Parquet düzeni hazır olunca).
- Bölme listeleri T32'den gelecek; `check_disjoint` yalnız kesişim kontrolü yapar.
- `truth.parquet` henüz yok (T23 kapsam dışı: Trick DR gerçek durumu bu biçimde yazmıyor). Kural 4 kanal seçimi düzeyinde zorlanıyor; truth sütunları da kanal listesinde
  olmadığı için seçilemez.
