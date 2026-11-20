# SatOOD

**Uydu Telemetrisinde Yapay Zekâ Tabanlı Arıza Tespiti ve Dağılım Dışı Genelleme**
*Satellite telemetry fault detection & out-of-distribution generalization benchmark*

Fizik tabanlı, alt sistemleri bağlaşık bir uydu simülatörü (NASA Trick, C++) ile parametrik hata
enjeksiyonunu birleştirerek **etiketli** sentetik telemetri üretir; denetimsiz özkodlayıcıların
(LSTM/Transformer-AE) ve denetimli sınıflandırıcıların **eğitimde görülmemiş arıza modlarına**
genelleme başarımını nicel olarak karşılaştırır.

> **Merkezî araştırma sorusu:** Yalnızca nominal veriyle eğitilen denetimsiz yöntemler, dağılım dışı
> arıza modlarına denetimli yöntemlere kıyasla ne ölçüde dayanıklıdır?

## Durum

Faz 0 — altyapı ve sözleşmeler. Yol haritası: [`docs/ROADMAP.md`](docs/ROADMAP.md) · Görevler: [`docs/TASKS.md`](docs/TASKS.md)

| Bileşen | Durum |
|---|---|
| Docker Trick 25.1.1 ortamı | ▶ |
| Telemetri sözlüğü + kod üretimi (50 kanal) | ▶ v0 |
| Ortak matematik (Vec3/Quat/RK4/RNG) + yörünge (J2) | ▶ testli |
| ADCS · EPS · Isıl · Faydalı yük · FSW | ⏳ F1 |
| Hata enjeksiyonu (12 aile) | ⏳ F2 |
| Veri kümesi v1.0 | ⏳ F3 |
| Modeller + değerlendirme | ⏳ F4 (mock veriyle erken başlar) |

## Dokümanlar

| Doküman | İçerik |
|---|---|
| [ARCHITECTURE](docs/ARCHITECTURE.md) | Katmanlar, simülatör, job sıralaması, bağlaşımlar, veri kümesi, ML hattı |
| [REQUIREMENTS](docs/REQUIREMENTS.md) | İzlenebilir gereksinimler (SIM/FI/DS/ML/EV/NF) |
| [FAULT_MODEL](docs/FAULT_MODEL.md) | 12 arıza ailesi, OOD bölme protokolleri (E1–E6), genelleme farkı tanımı |
| [EVALUATION_PROTOCOL](docs/EVALUATION_PROTOCOL.md) | Metrikler, eşikleme, gecikme, istatistik |
| [DECISIONS](docs/DECISIONS.md) | Mimari karar kaydı (ADR) |
| [ROADMAP](docs/ROADMAP.md) · [TASKS](docs/TASKS.md) | Fazlar, kilometre taşları, görev dağılımı |
| [CONTRIBUTING](CONTRIBUTING.md) | Git akışı, kod kuralları, model sözleşmesi |
| [ONBOARDING](docs/ONBOARDING.md) | Repoyu çek → `make claude` → Claude oturumu görevine başlar |

## Hızlı başlangıç

Yeni katılan: [`docs/ONBOARDING.md`](docs/ONBOARDING.md) — `uv sync --extra classic && make claude`.

```bash
make pull         # hazır Trick imajı (GHCR) — ya da: make image (kaynaktan, ~15-20 dk)
make test-cpp     # C++ model testleri (Trick gerekmez, host'ta)
make test-py      # Python testleri (uv)
make sim          # Docker içinde Trick simülasyonunu derle
make run-nominal  # RUN_nominal koşusu -> sim/RUN_nominal/log_*.csv
make run-fault    # RUN_fault: sekiz arızalı koşu, Trick ile Trick'siz zamanlayıcı karşılaştırması (T20)
make mock         # data/mock altına şemaya uygun sahte veri kümesi (ML geliştirme için)
make codegen      # configs/channels.yaml değişince üretilmiş dosyaları yenile
```

## Ekip

| | Rol (ağırlık) |
|---|---|
| Furkan Alp (@furkanalp41) | Trick altyapısı, yörünge/ADCS/FSW, hata enjeksiyonu çekirdeği, kampanya koşucusu, Transformer-AE, merkezî LOFO deneyi |
| Büşra Mangaoğlu (@Busramangaoglu) | EPS/ısıl/faydalı yük modelleri, V&V, veri dönüştürme, baz çizgiler, LSTM-AE, sınıflandırıcılar, metrikler, literatür, bildiri |

## Lisans

Kod: Apache-2.0 · Veri kümesi: CC-BY-4.0 (yayında). NASA Trick kendi lisansı (NOSA) altındadır ve
bu depoya dâhil edilmez; Docker imajında kaynaktan derlenir.
