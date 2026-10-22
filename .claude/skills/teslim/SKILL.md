---
name: teslim
description: SatOOD görevini teslim eder — kontrolleri çalıştırır, dalı push eder ve diğer kişiyi inceleyici olarak atayan PR'ı açar. Görev bitince veya "teslim et", "PR aç" denince kullan.
---

# /teslim — görevi PR olarak teslim et

Argüman: `$ARGUMENTS` (boş = mevcut dalın görevi).

1. **Görevi belirle:** dal adındaki `Txx` → `uv run python scripts/claude/plan.py next --json --task Txx`
   (issue numarası ve inceleyici `reviewers` buradan).
2. **Kontroller (hepsi yeşil olmalı, değilse düzelt):**
   - `make check` (ruff + pytest + C++ testleri + codegen tutarlılığı)
   - `sim/` değiştiyse ve Docker imajı varsa: `make sim && make run-nominal`
   - `configs/channels.yaml` değiştiyse `make codegen` çıktısı commit'te mi?
   - `planning/tasks.yaml` değiştiyse `make tasks` çalıştırıldı mı?
3. **Kabul ölçütleri:** `planning/prompts/<ID>.md` içindeki her maddeyi tek tek kontrol et; karşılanmayan varsa
   kullanıcıya söyle — eksik teslim etme (kullanıcı açıkça "kısmi PR" derse başlığa `[WIP]` koy, draft aç).
4. **Push + PR:**
   ```bash
   git push -u origin HEAD
   gh pr create --base main --reviewer <reviewers> --title "<tip>(<ID>): <özet>" --body-file <geçici dosya>
   ```
   PR gövdesi `.github/pull_request_template.md` yapısında: ne değişti, `Closes #<issue>`, karşılanan
   gereksinim kimlikleri (REQUIREMENTS.md), test kanıtı (komut + özet çıktı), kabul ölçütleri işaretli liste.
5. **PR'ı birleştirme** — inceleme diğer kişinin işi. Kullanıcıya PR linkini ver.
6. **Sıradaki:** `uv run python scripts/claude/plan.py next --json` ile bir sonraki görevi söyle ve
   `/basla` ile devam etmeyi öner.
