# Gereksinimler

Öncelik: **Z** = zorunlu (bildiri için şart), **Ö** = önemli, **E** = esnek hedef.
Her gereksinimin doğrulama yöntemi: **T** test, **A** analiz, **İ** inceleme, **G** gösterim.

## 1. Fonksiyonel — Simülatör (SIM)

| ID | Gereksinim | Ön. | Doğr. |
|---|---|---|---|
| SIM-01 | Simülatör NASA Trick 25.1.1 üzerinde C++17 ile çalışır; `make sim` ile tek komutla derlenir. | Z | G |
| SIM-02 | Yörünge: iki-cisim + J2, RK4; 2 yörüngede analitik periyottan sapma < %0.1. | Z | T |
| SIM-03 | Tutulma süresi, verilen β açısı için analitik silindirik modelden ±%2 içinde. | Z | T |
| SIM-04 | ADCS: rijit cisim + 3 RW + MTQ + gravity gradient; PD kontrolcü 600 s içinde < 1° hataya yakınsar. Sürekli rejim başarımı (güneşte medyan / p99, tutulma) `docs/notes/ADCS_FSW.md`'de karakterize edilir (güneş–B geometrisiyle sınırlı). | Z | T |
| SIM-05 | Sensörler: gyro, magnetometre, güneş sensörü, RW takometresi; gürültü parametreleri belgeli. | Z | İ |
| SIM-06 | EPS: panel gücü (geliş açısı, tutulma, sıcaklık, degradasyon), Li-ion ECM, bus, ≥ 5 yük kanalı. | Z | T |
| SIM-07 | Enerji dengesi: bir yörüngede `∫P_gen − ∫P_load − ΔE_batt` hatası < %1. | Z | T |
| SIM-08 | Isıl: ≥ 10 düğüm, ışınım + iletim + iç ısı, histerezisli ısıtıcı; sıcaklıklar fiziksel aralıkta. | Z | T |
| SIM-09 | Faydalı yük: takvim, güç/ısı, veri tamponu, downlink; görüntülemede nadir yönelim talebi. | Z | T |
| SIM-10 | FSW mod yöneticisi: NOMINAL_SUN / IMAGING / SAFE, SoC tabanlı yük atma. | Z | T |
| SIM-11 | ARCHITECTURE §4.4'teki her bağlaşım en az bir testle doğrulanır. | Z | T |
| SIM-12 | Telemetri ≥ 40 kanal, 1 Hz; kanal listesi yalnız `configs/channels.yaml`'dan üretilir. | Z | İ |
| SIM-13 | Aynı `params.json` + commit + imaj ⇒ bit-aynı çıktı. | Z | T (CI) |
| SIM-14 | Bir 2-yörünge koşusu ≥ 200× gerçek zamanda (tek çekirdek) tamamlanır. | Ö | A |
| SIM-15 | MEKF tabanlı yönelim kestirimi. | E | T |
| SIM-16 | Konik yarı-gölge tutulma modeli. | E | T |

## 2. Fonksiyonel — Hata enjeksiyonu (FI)

| ID | Gereksinim | Ön. | Doğr. |
|---|---|---|---|
| FI-01 | 6 sensör ailesi (bias, drift, stuck, noise, scale, intermittent) herhangi bir sensör kanalına uygulanabilir. | Z | T |
| FI-02 | 6 bileşen ailesi (FAULT_MODEL §1) ilgili model parametresine uygulanır. | Z | T |
| FI-03 | Başlangıç zamanı, bitiş zamanı, şiddet, profil (adım/rampa/olasılıklı) parametriktir. | Z | T |
| FI-04 | Sensör arızası FSW'den önce uygulanır (kapalı çevrim yayılım). | Z | T |
| FI-05 | Her telemetri satırı için kök-neden etiketi; koşu başına olay listesi. | Z | T |
| FI-06 | Şiddet, kanal `sigma_ref` cinsinden normalize. | Z | İ |
| FI-07 | `severity = 0` arıza ⇒ nominal koşuyla bit-aynı telemetri (enjektörün yan etkisizliği). Şiddeti çarpan olan ailede (`rw_friction`) nötr değer 1'dir. | Z | T |
| FI-08 | Koşu başına çoklu eşzamanlı arıza. | E | T |

## 3. Fonksiyonel — Veri kümesi (DS)

| ID | Gereksinim | Ön. | Doğr. |
|---|---|---|---|
| DS-01 | Kampanya reçetesi (YAML) → deterministik koşu listesi (`params.json`). | Z | T |
| DS-02 | Paralel koşucu (N süreç), atomik çıktı, kaldığı yerden devam. | Z | T |
| DS-03 | CSV → Parquet (float32, zstd) + `index.parquet` + `manifest.json` (hash'ler, sürümler). | Z | T |
| DS-04 | small (~%10) ve full reçeteleri. | Z | G |
| DS-05 | Dataset card (amaç, üretim, alanlar, sınırlamalar, lisans). | Z | İ |
| DS-06 | Zenodo'da DOI ile yayın. | Ö | G |

## 4. Fonksiyonel — ML ve değerlendirme (ML / EV)

| ID | Gereksinim | Ön. | Doğr. |
|---|---|---|---|
| ML-01 | `splits.yaml` protokolleri (E1–E5) koşu listelerine deterministik çözülür. | Z | T |
| ML-02 | Sızıntı kuralları (ARCHITECTURE §7.2) otomatik test edilir. | Z | T |
| ML-03 | Sonu-hizalı pencereleme, train-nominal z-score. | Z | T |
| ML-04 | Baz çizgiler: limit, Isolation Forest, OC-SVM. | Z | T |
| ML-05 | Denetimsiz: LSTM-AE, Transformer-AE. | Z | T |
| ML-06 | Denetimli: 1D-CNN, LSTM sınıflandırıcı; GBDT öznitelik baz çizgisi. | Z / Ö | T |
| ML-07 | Eşik: val-nominal hedef FAR; kalıcılık filtresi. | Z | T |
| ML-08 | Hibrit (denetimli + OOD skoru) model. | E | T |
| EV-01 | EVALUATION_PROTOCOL metrikleri birim testli. | Z | T |
| EV-02 | 5 tohum, bootstrap GA, Wilcoxon/Friedman. | Z | A |
| EV-03 | Bildirideki her sayı `satood.experiments report` çıktısından gelir. | Z | İ |
| EV-04 | Gerçek veri akıl sağlığı deneyi (ESA-ADB veya SMAP/MSL). | E | A |

## 5. Fonksiyonel olmayan (NF)

| ID | Gereksinim | Ön. |
|---|---|---|
| NF-01 | Tamamen açık kaynak araçlar; ek donanım yok. | Z |
| NF-02 | Docker imajı ile her iki geliştiricide aynı ortam. | Z |
| NF-03 | CI: C++ model testleri + Python testleri + ruff her PR'da yeşil. | Z |
| NF-04 | Kod lisansı Apache-2.0; veri kümesi CC-BY-4.0. | Z |
| NF-05 | Kod/tanımlayıcılar İngilizce; dokümantasyon Türkçe, bildiri İngilizce/Türkçe (hedef konferansa göre). | Ö |
| NF-06 | Fiziksel büyüklükler SI; Trick başlık yorumlarında birim (`/* (V) ... */`). | Z |
| NF-07 | Her PR diğer kişi tarafından incelenir. | Z |

## 6. Çıktılar (teslimatlar)

| # | Çıktı | Bağlı gereksinimler |
|---|---|---|
| Ç1 | Bağlaşık açık kaynak uydu simülatörü | SIM-* |
| Ç2 | Parametrik hata enjeksiyon çerçevesi | FI-* |
| Ç3 | Etiketli sentetik telemetri veri kümesi (DOI) | DS-* |
| Ç4 | Genelleme yeteneğine ilişkin karşılaştırmalı analiz | ML-*, EV-* |
| Ç5 | IEEE formatında bildiri | EV-03 |
