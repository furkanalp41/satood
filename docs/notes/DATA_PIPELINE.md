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

## Sınırlamalar / sonraki adımlar
- Koşular bellekte normalize edilmiş tutulur (koşu başına ~2,3 MB). Tam veri kümesinde ~6 GB; gerekirse koşu bazlı
  önbellek/tembel yükleme (T23 Parquet düzeni hazır olunca).
- Bölme listeleri T32'den gelecek; `check_disjoint` yalnız kesişim kontrolü yapar.
- `truth.parquet` henüz yok (T23). Kural 4 kanal seçimi düzeyinde zorlanıyor; truth sütunları da kanal listesinde
  olmadığı için seçilemez.
