# Klasik baz çizgiler ve ortak dedektör arayüzü (T41, ML-04)

Kod: `python/satood/models/` (`base.py`, `features.py`, `classic.py`) · Testler: `tests/python/test_classic.py` ·
Bağımlılık: `classic` ek paketi (`uv sync --extra classic`; scikit-learn — torch'suz). CI bunu kurar.

## Ortak arayüz (T41–T44 hepsi uyar)

```python
class Detector:
    def fit(self, train: WindowDataset) -> Detector          # denetimsiz: yalnız nominal pencere, yoksa hata
    def score(self, x: np.ndarray) -> np.ndarray             # x [N, L, C] → [N], büyük = daha anormal
    def score_run(self, ds, run_id, batch=4096) -> DataFrame # stride-1, parti parti → run_id, t_end, score, etiketler
```
`score_run` çıktısı doğrudan T45 (eşik/kalıcılık) ve T46'ya (`RunEval`) girer; skor `t_end` anına aittir.
`check_train_nominal(train)`: **koşu düzeyinde** denetim — eğitim koşularından birinde tek bir arıza satırı bile varsa
hata. Pencere-bitiş etiketleri yetmez: stride 8'de iki bitiş arasına düşen arıza satırları pencerelerin içine girer.
`nominal_training_windows(train, max_windows, seed)`: bu denetimi yapar, alt örneği **önce** seçer, yalnız seçilenleri
kopyalar (tam veri kümesinde bütün pencereler ~55 GB). IF/OC-SVM `nominal_training_features(...)` ile öznitelikleri
parti parti (4096 pencere) hesaplar; tepe bellek pencere yığını değil, yalnız öznitelik matrisi + tek parti.
OC-SVM öznitelik std tabanı `FEATURE_SD_FLOOR = 1e-3` (normalize birim): eğitimde sabit bir bayrak (`fsw.mode`,
`pl.state`) en ufak değişimde skoru tek başına tavana itmesin.

## Yöntemler

| Yöntem | Girdi | Eğitim | Skor | Parametre (varsayılan) |
|---|---|---|---|---|
| Limit kontrolü | pencerenin son örneği (t anı) | train-nominal min/max ± margin × açıklık | kanallar üzerinde en büyük taşma (normalize birim), içeride 0 | `margin = 0,1` |
| Isolation Forest (Liu vd. 2008) | 300 pencere özniteliği | en çok 50 000 pencere havuzu | −`score_samples` | 200 ağaç, `max_samples = 256` |
| One-Class SVM (Schölkopf vd. 2001) | 300 öznitelik, train üzerinde standartlaştırılmış | en çok 5000 pencere (O(n²)) | −`decision_function` | RBF, `nu = 0,01`, `gamma = "scale"` |

**Öznitelikler** (normalize pencere, kanal başına 6; sütun `k·C + c`): ortalama (bias), std, eğim (en küçük kareler;
drift), min, max (sıçrama), fark-std (ardışık farkların std'si; gürültü/aralıklı). Hiperparametre araması T47'de,
bütün yöntemlere eşit bütçeyle.

## Gözlemler (testlerden)

- **Isolation Forest tek kanallı arızada seyrelir.** 4 nominal std'lik bias tek kanalda 300 öznitelikten yalnız 6'sını
  değiştiriyor. IF her bölmede rastgele bir öznitelik seçtiği için bu öznitelikler az seçiliyor: AUROC tohuma göre
  0,87–0,95. OC-SVM bütün standartlaştırılmış özniteliklere bakıyor (0,97), limit kontrolü aralık dışına çıkan
  değeri hemen görüyor (1,0). Bildiride aile başına sonuçları yorumlarken akılda tutulmalı.
- **Limit kontrolü yalnız aralık dışını görür.** Nominal aralığın içinde kalan bir arıza (küçük bias, drift başlangıcı,
  stuck) skor üretmez: sıfır skorlu eşitlikler çok, AUROC'u 0,5'e çeker. Operasyondaki klasik limit izlemenin sınırı da bu.

## Mock üzerinde uçtan uca (`make mock`; eğitim 12 nominal, test 4 nominal + 20 arızalı koşu, stride 1)

| Yöntem | Eğitim | Skorlama (259 200 pencere) | AUROC |
|---|---|---|---|
| Limit | < 0,1 s | 1,0 s | 0,51 |
| Isolation Forest | 1,4 s | 9,5 s | 0,53 |
| OC-SVM | 0,2 s | 12,3 s | 0,72 |

**Bu sayılar yöntem karşılaştırması değildir.** Mock arızaları σ_ref biriminde, mock sinyallerin nominal salınımı ise
σ_ref'in ~50 katı. Bu yüzden arızaların çoğu normalize uzayda neredeyse görünmez. Mock yalnız hattın (T40 → T41 →
skor serisi) çalıştığını ve sürelerini gösterir. Anlamlı karşılaştırma gerçek simülatör verisiyle (T30) yapılacak.

## Bilinen ortam notu
LightGBM macOS'ta `libomp` ister (`brew install libomp`). T44'teki GBDT bu yüzden scikit-learn'ün LightGBM'den esinlenen histogram
algoritmasını (`HistGradientBoostingClassifier`) kullanır; LightGBM bağımlılıklardan çıkarıldı (2026-12-14).

Derin denetimsiz dedektörler (LSTM-AE, T42; Transformer-AE, T43) aynı `Detector` arayüzüne uyar: [AUTOENCODERS.md](AUTOENCODERS.md). Denetimli sınıflandırıcılar (1D-CNN, LSTM,
GBDT; T44): [SUPERVISED.md](SUPERVISED.md).
