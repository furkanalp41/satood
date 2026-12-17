# Otokodlayıcı dedektörler (T42 LSTM-AE, T43 Transformer-AE; ortak altyapı)

Kod: `python/satood/models/autoencoder.py` (ortak `AutoencoderDetector`), `python/satood/models/lstm_ae.py`
(`LSTMAutoencoder`), `python/satood/models/transformer_ae.py` (`TransformerAutoencoder`) · Testler:
`tests/python/test_lstm_ae.py` (ortak altyapı dâhil), `tests/python/test_transformer_ae.py` · Bağımlılık: `ml` ek paketi (`uv sync --extra ml`;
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

## Transformer-AE (T43)

Belirteç (token) bir saniyedir: 50 kanallık satır doğrusal katmanla d = 64 boyuta taşınır, sabit sinüs konum kodu
eklenir ve zaman ekseninde öz-dikkat (self-attention) bloklarından geçer. LSTM adımları sırayla işler ve uzak
geçmişi gizli durumunda taşımak zorundadır; öz-dikkatte her saniye pencerenin bütün saniyelerine doğrudan bakar
(ör. tutulma girişi ile 100 saniye sonraki batarya gerilimi arasındaki ilişki tek adımda kurulur).

**Neden bir kısıt şart?** Öz-dikkat, her adımın girdisini aynı adımın çıktısına kopyalayabilir. Kısıtsız bir
Transformer "otokodlayıcı" özdeşlik fonksiyonunu öğrenir: nominal pencereyi de arızalı pencereyi de kusursuz kurar,
yeniden kurma hatası arıza hakkında bilgi taşımaz. LSTM-AE'de bu kısa yol yoktur (bilgi tek bir gizli durumdan
geçer). İki varyant kısa yolu iki ayrı biçimde kapatır (kararlar: Furkan, 2026-12-11):

```
bottleneck (varsayılan, ana tablo)
  x [B, L, C] → doğrusal (C → d) + konum → enkoder blokları → zaman ortalaması → doğrusal darboğaz z [B, Z]
              → z her konuma kopyalanır + konum → dekoder blokları → doğrusal (d → C) → x̂ [B, L, C]

masked (ablasyon, E6)          m = score_last
  x'in son m adımı maske belirteciyle değiştirilir → doğrusal + konum → enkoder blokları → doğrusal → x̂
  kayıp ve skor yalnız son m adımda
```

- **Darboğazlı:** pencerenin bütün bilgisi Z = 32 sayıdan geçer, **LSTM-AE ile aynı genişlik**; ana tabloda iki model
  arasındaki fark darboğaz genişliğinden gelmez. Ama eşitlik bununla sınırlı (aşağıda "Adillik"). Dekoderde bütün konumlar aynı z'yi alır, onları birbirinden
  ayıran yalnız konum kodudur; enkoderde de konum kodu şarttır (zaman ortalaması sıradan bağımsızdır). İkisi de testli.
- **Maskeli:** darboğaz yok; kısa yol, tahmin edilen adımların girdide hiç bulunmamasıyla kapanır. Görev yeniden
  kurma değil kısa ufuklu **tahmindir** (son 8 saniyeyi önceki 120 saniyeden). Skor tanımıyla (son m adımın hatası)
  doğal uyumludur, ama LSTM-AE'den hem mimari hem görev olarak ayrılır; bu yüzden ana tabloya girmez, E6'da
  karşılaştırılır. Ortak sınıfta `loss_last()` kancası kaybı o m adımla sınırlar.
- Dikkat nedensel maske kullanmaz: pencere sonu-hizalıdır, içindeki bütün adımlar zaten geçmiştir (nedensellik testi
  iki varyant için de geçer).
- Bloklar ön-normludur (pre-norm): ısınma (warm-up) takvimi olmadan sabit öğrenme oranıyla kararlı eğitilir.

| Ayar | Varsayılan | Not |
|---|---|---|
| d / baş / katman / ileri besleme | 64 / 4 / 2 / 128 | `model={...}`; darboğazlıda enkoder ve dekoder ikişer blok |
| Z (yalnız darboğazlı) | 32 | LSTM-AE ile aynı |
| dropout | 0,1 | skor değerlendirme modunda alınır (aşağıda) |
| Optimizasyon, dönem, alt örnek, m | LSTM-AE ile aynı | `AEConfig` ortak |

### Mock üzerinde, LSTM-AE ile yan yana (T43)

Aşağıdaki "Mock üzerinde" bölümüyle aynı bölme ve varsayılan ayarlar (eğitim 12, doğrulama 4, test 4 nominal + 20
arızalı koşu; 16 020 / 5340 pencere); üç model aynı Linux makinede, CPU'da 6 iş parçacığıyla, tohum 0. LSTM-AE
satırı Büşra'nın M4 ölçümünü yeniden veriyor (AUROC 0,56).

| Ölçüt | LSTM-AE | Transformer-AE darboğazlı | Transformer-AE maskeli |
|---|---|---|---|
| Parametre | 60 114 | 144 850 | 73 650 |
| Eğitim (30 dönem, erken durma yok) | 263 s | 2773 s | 1387 s |
| Bir eğitim partisi (256 pencere, boş makine) | 0,12 s | 1,39 s | 0,66 s |
| Eğitim kaybı, ilk → son dönem | 0,40 → 0,0058 | 0,21 → 0,0047 | 0,22 → 0,0058 (yalnız son 8 adım) |
| Doğrulama kaybı, ilk → en iyi | 0,100 → 0,059 | 0,095 → 0,039 | 0,087 → 0,032 (yalnız son 8 adım) |
| Kanal ağırlıkları (en küçük … en büyük; tabanda) | 4,6 … 100; 14 kanal | 6,3 … 100; 10 kanal | 9,0 … 100; 19 kanal |
| Nominal skor ortalaması (tasarımda ≈ 1) | 1,12 | 1,11 | 1,01 |
| Skorlama, 256 152 pencere | 26 s | 158 s | 81 s |
| Bellek (tepe) | 1,1 GB | 2,6 GB | 1,7 GB |
| AUROC, bütün | 0,556 | 0,577 | 0,577 |
| AUROC: bias · drift · intermittent | 0,561 · 0,533 · 0,596 | 0,581 · 0,583 · 0,684 | 0,601 · 0,631 · 0,728 |
| AUROC: noise · scale · stuck | 0,589 · 0,519 · 0,695 | 0,569 · 0,598 · 0,772 | 0,571 · 0,598 · 0,731 |

- **Darboğazlı Transformer aynı Z = 32'den pencereyi daha iyi kuruyor:** doğrulama kaybı LSTM-AE'nin üçte ikisi
  (0,039 / 0,059); aynı sayıda dönemde ve aynı darboğaz genişliğinde. Bu fark kısmen kapasite farkından da gelebilir
  (2,4× parametre); T47'deki eşit bütçeli arama ayırır. Mock AUROC altı ailenin beşinde LSTM-AE'nin
  üstünde, `noise`'da altında (0,569 / 0,589). Farklar küçük ve tek tohum; mock'ta arızalar ~σ_ref, nominal sinyal
  ~50 σ_ref olduğu için (T41 notu) mutlak AUROC'lar yöntem sıralaması için kanıt değildir.
- **Maskeli varyantın kaybı diğer ikisiyle karşılaştırılamaz** (yalnız son 8 adımın tahmin hatası). AUROC'u
  darboğazlıyla aynı (0,577); aileye göre dağılımı farklı (drift ve intermittent'ta daha iyi, stuck'ta daha kötü).
  E6 ablasyonu bunu gerçek veride soracak.
- **Maliyet: CPU'da eğitim dönem başına LSTM-AE'nin ~10 katı** (darboğazlı ~90 s, maskeli ~45 s, LSTM-AE ~9 s).
  Öz-dikkat pencere uzunluğunda karesel (128 × 128 dikkat matrisi, 4 baş, darboğazlıda 4 blok). Eğitim süresi koşu
  sayısına değil `max_train`'e bağlı: tam veri kümesinde (20 000 pencere) darboğazlı model tohum başına ~55 dk,
  skorlama 500 test koşusu (~5,3 M pencere) için ~55 dk (LSTM-AE ~9 dk). T47 planlanırken hesaba katılmalı; Büşra'nın
  M4'ünde MPS eğitimi hızlandırır ama deterministik değildir (aşağıda), sonuç koşuları için karar T47'de.
- **Adillik (Büşra, #85 incelemesi).** İki model yalnız Z = 32'de eşit. Transformer'da parametre 2,4×, parti başına
  hesap ~7–11×, dropout 0,1 (LSTM-AE'de yok) ve 4 blok (LSTM-AE 1 katman) var. Bildiride "fark mimariden geliyor"
  denmeyecek; doğrusu "eşit darboğaz genişliğinde, eşit olmayan kapasite ve hesapla". Ana tabloda parametre sayısı ile
  eğitim / skorlama maliyeti birer sütun olacak (T47, T55).
- Kapasite (d, katman, Z) ve dönem sayısı ayarlanmadı; 30. dönemde kayıp hâlâ iniyor (üç modelde de erken durma
  olmadı). Hiperparametre araması T47'de, bütün yöntemlere eşit bütçeyle.

### Ortak sınıfta düzeltilenler (#82 incelemesi)

- **Değerlendirme modu.** `fit` ağı eğitim modunda bırakıyor, `score` moda dokunmuyordu. Dropout'suz LSTM-AE'de
  fark yoktu; dropout'lu bir ağda skor her çağrıda değişiyor ve kayıttan yüklenen kopyadan ayrılıyordu (#82
  incelemesinde dropout'lu bir deneme ağıyla ölçüm: `fit` sonrası ortalama skor 3,46, `load` sonrası 1,51). Artık `fit`, `score` ve `load` ağı `eval()` modunda bırakır;
  `_channel_mse` bulduğu modu geri verir.
- **Cihazdan bağımsız kayıt.** Ağırlıklar CPU'da kaydedilir ve `load(path, dataset=None, device=None)` her makinede
  açar; `device` verilmezse eğitimdeki cihaz kullanılır. Eğitim kaydı olan `config.device` değişmez. (MPS'te
  eğitilen bir kayıt Linux'ta açılmıyordu.)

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
- Skor tek bir pencere için; ardışık skorların yumuşatılması ve eşik T45'te (`docs/notes/ALARMS.md`).
- CI şu an yalnız `classic` ek paketini kuruyor; torch testleri CI'da atlanıyor (yerel `make check` ile koşuyor).
