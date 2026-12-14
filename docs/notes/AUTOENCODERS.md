# Otokodlayıcı dedektörler (T42 LSTM-AE; T43 Transformer-AE aynı altyapıyı kullanır)

Kod: `python/satood/models/autoencoder.py` (ortak `AutoencoderDetector`), `python/satood/models/lstm_ae.py`
(`LSTMAutoencoder`) · Testler: `tests/python/test_lstm_ae.py` · Bağımlılık: `ml` ek paketi (`uv sync --extra ml`;
torch). torch yoksa testler atlanır; `satood.models` paketinin kendisi torch'u içe aktarmaz.

## Fikir

Ağ yalnız **train-nominal** pencerelerle, pencereyi yeniden kurmayı öğrenir. Nominal dinamiği iyi kurar; arızalı bir
pencerede (hiç görmediği bir örüntü) yeniden kurma hatası büyür. Etiket kullanılmaz, bu yüzden görülmemiş arıza
ailelerine genelleme denetimli modellerle karşılaştırılabilir (araştırma sorusu, ARCHITECTURE §1).

## LSTM-AE (Malhotra vd. 2016, EncDec-AD)

```
x [B, L, C] → enkoder LSTM (C → H) → son gizli durum → doğrusal darboğaz z [B, Z]
            → z her adıma tekrarlanır → dekoder LSTM (Z → H) → doğrusal (H → C) → x̂ [B, L, C]
```

Darboğaz 128 s × 50 kanalı Z = 32 sayıya sıkıştırır; ağ ancak nominal dinamiği "özetleyerek" kurabilir. Malhotra vd.
dekoderi ters sırada ve kendi çıktısıyla besler; burada z'yi her adıma veren "tekrarlanan gizil" dekoder kullanılıyor
(aynı aile; paralel, eğitimi daha kararlı).

| Ayar | Varsayılan | Not |
|---|---|---|
| Pencere L | 128 s (T40) | stride eğitimde 8 |
| H / Z / katman | 64 / 32 / 1 | `model={...}` |
| Optimizasyon | Adam, lr 1e-3, parti 256, MSE | |
| Dönem | en çok 30, val kaybı 5 dönem iyileşmezse dur | en iyi dönemin ağırlıkları geri yüklenir |
| Eğitim / val alt örneği | 20 000 / 5000 pencere (tohumlu) | bellek: pencereler parti parti yığılır |
| Skor penceresi m | son 8 adım | 1 ≤ m ≤ L; aksi hata (0 sessizce bütün pencereyi alırdı) |

Hiperparametre araması T47'de, bütün yöntemlere eşit bütçeyle.

## Skor (Büşra'nın kararları, 2026-11-24)

```
score = ortalama_{son m adım, kanal c}  w_c · (x − x̂)²
w_c   = 1 / max(E_val[(x − x̂)²]_c , VAR_FLOOR)        VAR_FLOOR = 1e-2 (normalize birim²)
```

- **Son m adım.** Skor pencerenin bitişine (t_end) aittir (EVALUATION_PROTOCOL §1). t_end'de başlayan bir arıza
  128 adımın ortalamasında 1/128'e seyrelir ve tespit gecikir; son m = 8 adıma bakmak bunu önler. Nedensellik:
  enkoder bütün pencereyi gördüğü için son adımların yeniden kurulması pencerenin tamamına bağlıdır, ama
  t_end'den sonraki hiçbir veriye bağlı değildir (testli).
- **Kanal ağırlığı.** Kanal başına val-nominal ortalama karesel hata (son m adımda). Ağın nominalde de iyi kuramadığı
  gürültülü bir kanal skoru tek başına domine etmez; nominal pencerelerde skorun beklenen değeri ≈ 1, yani skor
  "nominal hatanın kaç katı" diye okunur.
- **Taban.** Nominalde sabit bir kanalı (ör. `fsw.mode`) ağ neredeyse tam kurar; taban olmasa ağırlığı sonsuza gider
  ve en ufak sayısal fark skoru tavana iterdi (T41'deki `FEATURE_SD_FLOOR` ile aynı gerekçe). 1e-2, artık hatada
  0,1 normalize birimlik bir standart sapmaya karşılık gelir.

## Sızıntı kuralları (ARCHITECTURE §7.2)

- Eğitim **ve** doğrulama kümesi koşu düzeyinde arızasız olmalı (`check_train_nominal`); aksi hata.
- Erken durdurma ve kanal ağırlıkları yalnız val-nominal'den (kural 2). `fit(train, val=None)`: `val` verilmezse
  eğitim koşularının %20'si **koşu düzeyinde** ayrılır (aynı koşudan pencere iki tarafa düşmez; kural 1); hangi
  koşuların ayrıldığı `meta["val_runs"]`'ta.
- Kayıt (`save` / `load`) eğitimdeki kanal listesini, pencere uzunluğunu ve normalizasyonun `runs_hash`'ini saklar;
  `load(path, dataset=…)` uyuşmayan bir veri kümesiyle yüklemeyi reddeder.

## Determinizm ve cihaz

Varsayılan CPU: tohum (ağırlık başlatma ve dönem başına karıştırma) aynıysa ağırlıklar ve skorlar **bit-aynı**
(`torch.use_deterministic_algorithms`). Parti boyutu değişince float32 toplama sırası değişir; skorlar ~1e-6 göreli
farkla aynı. Apple MPS (`device="mps"`) isteğe bağlı ve deterministik değil; sonuç üreten koşularda CPU kullanılmalı.

## Mock üzerinde (`make mock`; eğitim 12, doğrulama 4, test 4 nominal + 20 arızalı koşu, varsayılan ayarlar, M4 CPU)

| Ölçüt | Sonuç |
|---|---|
| Pencereler | eğitim 16 020, doğrulama 5340 (stride 8) |
| Eğitim süresi | 241 s, 30 dönem (dönem ~8 s); MPS'de bir dönem 3,8 s (~2× hızlı, deterministik değil) |
| Kayıp | eğitim 0,40 → 0,0054; doğrulama 0,099 → 0,057 (30. dönemde hâlâ iniyor, erken durmadı) |
| Kanal ağırlıkları | 6,3 … 100; 15 kanal tabanda (nominalde sabit ya da tam kurulan kanallar) |
| Nominal skor ortalaması | 1,26 (tasarımda ≈ 1: skor "nominal hatanın kaç katı") |
| Skorlama | 256 152 pencere 50 s (~5000 pencere/s, CPU) |
| Bellek (tepe) | 1,3 GB |
| AUROC (bütün / aile başına) | 0,56 / bias 0,56 · drift 0,54 · intermittent 0,61 · noise 0,59 · scale 0,55 · stuck 0,70 |

- **Aşırı öğrenme işareti:** eğitim kaybı doğrulamanın ~10'da biri. Mock'ta her koşunun genliği tohuma göre farklı ve
  yalnız 12 eğitim koşusu var; ağ koşuları ezberliyor. Gerçek veri kümesinde (~1600 eğitim koşusu, `max_train`
  alt örneğiyle aynı dönem maliyeti) fark küçülmeli; T47'de kapasite (H, Z) ve dönem sayısıyla birlikte bakılmalı.
- **Ölçek tahmini (tam veri kümesi):** eğitim maliyeti `max_train`'e bağlı, koşu sayısına değil (~4 dk). Skorlama
  test koşusu başına ~10 700 pencere: 500 test koşusu ≈ 5,3 M pencere ≈ 18 dk (CPU) / model / kat.

Mock veride arızalar ~σ_ref, nominal sinyal ise ~50σ_ref genlikte (T41 notu); mutlak AUROC'lar yöntemler arası
karşılaştırma için anlamlı değil. Burada amaç sürenin, belleğin ve hattın çalıştığının ölçülmesi.

## Sınırlamalar / sonraki adımlar

- Gerçek veri kümesi (T30) gelmeden hiperparametreler ayarlanmadı.
- Skor tek bir pencere için; ardışık skorların yumuşatılması ve eşik T45'te.
- CI şu an yalnız `classic` ek paketini kuruyor; torch testleri CI'da atlanıyor (yerel `make check` ile koşuyor).
