# SatOOD — çalışma notları (Claude Code ve insanlar için)

- Proje: Trick (C++) uydu simülatörü + hata enjeksiyonu + OOD arıza tespiti benchmark'ı. Önce `docs/ARCHITECTURE.md`.
- İki geliştirici: @furkanalp41 (ağır: Trick/ADCS/FI/kampanya), @Busramangaoglu (EPS/ısıl/faydalı yük/ML/metrik). Görev planı `planning/tasks.yaml` (TASKS.md ondan üretilir).
- Tek doğruluk kaynakları: `configs/channels.yaml` (→ `make codegen`), `configs/faults.yaml`, `configs/splits.yaml`, `planning/tasks.yaml`. Üretilmiş dosyaları elle düzenleme.
- `sim/models/**` Trick başlığı include etmez (ADR-001); test: `make test-cpp` (host). Trick derleme/koşu yalnız Docker'da: `make sim`, `make run-nominal`, `make run-campaign`. Veri kümesi koşuları: `make campaign RECIPE=small` (docs/notes/CAMPAIGN.md). İmaj: `make pull` (GHCR, read:packages) veya `make image`.
- Python: `uv`, `make test-py`, `make lint`. Mock veri: `make mock`.
- Sızıntı kuralları (ARCHITECTURE §7.2) ve metrik protokolü (EVALUATION_PROTOCOL) pazarlık konusu değil.
- Host diski dolu (~13 GB boş): büyük veri kümesi üretmeden önce yer kontrolü; `docker system prune` YAPMA (başka projelerin imajları var).

## Görev akışı (Claude oturumları)
- Oturum açılışında SessionStart hook (`scripts/claude/plan.py brief`) kullanıcıyı ve bu haftaki görevlerini verir; talimatına uy.
- `/basla [Txx]` görevi seçer ve `planning/prompts/Txx.md`'yi yükler — görevin asıl talimatı orasıdır. `/teslim` PR açar.
- Görev durumu = GitHub issue/PR durumu (+ `tasks.yaml` `status`). `stub` prompt'lar başlamadan önce kişiyle detaylandırılır.
- Kişiyle Türkçe ve öğretici çalış: her önemli kararı ve fiziği/yöntemi kısaca açıkla.
