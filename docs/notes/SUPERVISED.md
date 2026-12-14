# Denetimli sınıflandırıcılar (T44, ML-06): 1D-CNN, LSTM, GBDT

Kod: `python/satood/models/supervised.py` (torch: `ClassifierDetector`, `CNN1DClassifier`, `LSTMClassifier`),
`python/satood/models/gbdt.py` (`GBDTClassifier`, torch'suz), ortak etiket/bölme yardımcıları `models/base.py` ·
Testler: `tests/python/test_supervised.py` · Kararlar: `planning/prompts/T44.md`.

## Neden var?

Araştırma sorusunun ikinci yarısı. Denetimsiz modeller (T41–T43) yalnız nominali öğrenir; denetimli modeller arıza
etiketlerini de görür. Görülen ailelerde daha iyi olmaları beklenir. Soru şu: **görülmemiş** bir ailede (LOFO, E2)
ne kadar kötüleşirler? Bu yüzden üçü de aynı `Detector` arayüzüne uyar ve aynı eşik/metrik hattından geçer.

## Etiketler ve eğitim

| Konu | Karar | Neden |
|---|---|---|
| Pencere etiketi | `fault_family(t_end)`, 0 = nominal | Skor da t_end'e ait (sonu-hizalı protokol) |
| Sınıflar | `[0, eğitimde görülen aile kodları…]`, kayda yazılır | OOD ailesi için sınıf yoktur |
| "Kuyruk" pencereleri | t_end nominal ama pencerede arızalı satır varsa **eğitim/val'den çıkar** | "Bu imza nominaldir" diye yanlış öğretir; test etkilenmez |
| Dengesizlik | ağırlıklı çapraz entropi, `w_k = n / (K·n_k)`, [0,1; 10]'a kırpılmış | Nominal pencereler baskın (gerçek veride ≈ %80+) |
| Val | koşu düzeyinde, **aileye göre tabakalı** (her aile val'de) | Kural 1; erken durdurma her aileyi görsün |
| OOD koruması | `fit(..., forbidden_families=[...])` eğitim ya da val koşusunda o aile varsa hata | Kural 3 (val dâhil) |
| Düzenlileştirme | `weight_decay` (AdamW), `dropout`, GBDT `l2_regularization`; varsayılan 0 | Az koşuda ezberleme; T47'de aranır |

Sınıf ağırlığı modu `class_weighting = "balanced"` (varsayılan) `| "sqrt" | "none"`; kırpma `weight_clip`.

## Skor ve teşhis

```
tespit skoru  s = log(1 − p₀) − log p₀ = logsumexp(z₁, …, z_K−1) − z₀
teşhis        aile = classes[1 + argmax(z₁, …, z_K−1)]
```

- `s`, ARCHITECTURE §7.3'teki `1 − p(nominal)`'in **monoton** dönüşümüdür: sıralama aynı, dolayısıyla AUROC/AUPRC ve
  FAR hedefli eşik de aynı. Fark sayısal: düşük FAR'da eşik nominal skorların çok üst yüzdeliğine düşer, orada
  p₀ ≈ 1 − 10⁻⁹ gibidir ve `1 − p₀` float32'de tam 0 olur; eşik ayırt edemez. Log-oran doymaz (testli).
- Teşhis "alarm verildiyse hangi aile?" sorusudur; nominal sınıf yarışmaz. Yalnız ID (görülen aileler) raporlanır;
  OOD'de tanım gereği yanlıştır (§7.3). Hangi pencerelerde raporlanacağı T46/T47 kararı; öneri: birincil = alarm
  verilen ID arıza pencereleri, ikincil = bütün ID arıza pencereleri.

## Modeller

| Model | Mimari (varsayılan) | Not |
|---|---|---|
| 1D-CNN (`cnn1d`) | 3 × nedensel Conv1d (k = 5, dilation 1/2/4, 64 kanal) + ReLU; havuz = [zaman ortalaması ‖ son adım] → K | Alıcı alan 29 adım. Son adım özniteliği t_end'de başlayan arızayı seyreltmez (T42'deki "son m adım" gerekçesi) |
| LSTM (`lstm_clf`) | LSTM (C → 64, 1 katman) → son gizli durum → K | Sonu-hizalı pencereye doğal uyar |
| GBDT (`gbdt`) | histogram GBDT, ≤ 300 ağaç, 31 yaprak, lr 0,1, val'de 10 tur iyileşme yoksa dur | Girdi: T41 öznitelikleri (6·C) + son-adım değerleri (C) |

Ortak: AdamW (ağırlık sönümü varsayılan 0 → Adam), lr 1e-3, parti 256, ≤ 30 dönem, sabır 5, en çok 40 000 eğitim / 10 000 val penceresi (tohumlu alt örnek),
CPU'da tohumla bit-aynı. GBDT scikit-learn `HistGradientBoostingClassifier` (LightGBM'in algoritması; macOS'ta `libomp`
gerektirmez); erken durdurma koşu-düzeyindeki val kümesiyle, sklearn'ün iç rastgele pencere bölmesiyle değil.
Hiperparametre araması T47'de.

## Mock sonuçları (testteki kurulum; yöntem karşılaştırması değil)

8 nominal + 3 aile × 8 arızalı eğitim koşusu, bütün arızalar `adcs.gyro_x`'te (teşhis kanaldan değil imzadan
öğrenilmeli), L = 32, test aile başına 3 koşu. Teşhis = aile başına doğru oranı (bias / drift / noise), şans 1/3.

| Kanallar | Model | Eğitim | AUROC | Teşhis (bias / drift / noise) |
|---|---|---|---|---|
| 8 ADCS | GBDT | 3 s | 0,996 | 0,99 / 1,00 / 1,00 |
| 8 ADCS | 1D-CNN | 17 s | 0,973 | 0,78 / 0,87 / 1,00 |
| 8 ADCS | LSTM | 5 s | 0,988 | 0,99 / 0,77 / 1,00 |
| 50 (hepsi) | GBDT | 13 s | 0,995 | 0,99 / 0,99 / 0,98 |
| 50 (hepsi) | 1D-CNN | 8 s | 0,714 | 0,33 / 0,56 / 0,71 |
| 50 (hepsi) | LSTM | 3 s | 0,934 | 0,43 / 0,67 / 0,65 |

## Sınırlamalar ve öğrenilenler

- **Az koşuda ağlar koşuyu ezberler.** 50 kanal ve 24 arızalı koşuyla ağların eğitim kaybı 0,05'e inerken val kaybı
  ilk dönemden sonra yükselir: ilgisiz kanallardaki koşuya özgü örüntüden (ör. yörünge fazı) koşuyu, dolayısıyla
  ailesini tanırlar. Aile başına 2–3 koşuyla GBDT de aynı şeyi yaptı (eğitim koşularında %100, ayrılmış koşularda
  çöküş). Çare veri: gerçek kampanyada aile başına yüzlerce koşu ve rastgele başlangıç anı. Ağırlık sönümü / dropout /
  GBDT L2 ayarları hazır (varsayılan kapalı), T47'de aranır; mock'taki 8 kanallı alt küme yalnız testin kararlılığı içindir.
- **Kısa pencerede drift ↔ bias.** Drift'in ilk saniyelerinde pencere içi eğim küçüktür; pencere sabit bir ofset
  gibi görünür. Erken drift pencerelerinin bias diye teşhis edilmesi fiziksel olarak beklenir (L = 128'de daha az).
- **Mock gerçek değil.** Mock arıza yalnız hedef kanalı değiştirir; gerçek enjektörde arıza kapalı çevrimle başka
  kanallara yayılır (T20). Gerçek sonuçlar T30 veri kümesiyle.
- **Kapsam dışı:** hibrit "bilinmeyen arıza" skoru (max-softmax / enerji; ML-08). `logits()` bunun için hazır.
