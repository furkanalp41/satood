---
name: basla
description: SatOOD görev akışını başlatır — kullanıcıyı tanır, bu haftanın sıradaki görevini (veya argümanla verilen Txx'i) seçer, görev prompt'unu yükler, iş dalını açar ve çalışmaya başlar. "başla", "görevime başla", "/basla T15" gibi isteklerde kullan.
---

# /basla — SatOOD görevine başla

Argüman: `$ARGUMENTS` (boş = otomatik seçim; `T15` gibi bir görev kimliği = o görev; `furkan`/`busra` = kişi zorla).

## 1. Görevi seç
```bash
uv run python scripts/claude/plan.py next --json            # argüman yoksa
uv run python scripts/claude/plan.py next --json --task T15 # argüman Txx ise
uv run python scripts/claude/plan.py next --json --who busra # kimlik bulunamadıysa / argüman kişi ise
```
- `who` null ise kullanıcıya Furkan mı Büşra mı olduğunu sor, `--who` ile tekrar çalıştır.
- `task` null ise: başlanabilir görev yok — `plan.py list` çıktısını özetle (PR'da bekleyenler, bağımlılık
  bekleyenler ve kimin elinde) ve dur.
- Seçilen görev `blocked` ise (kullanıcı zorla seçtiyse) eksik bağımlılıkları söyle ve devam etmek için onay iste.

## 2. Kullanıcıya kısa özet (Türkçe, ≤ 6 satır)
Görev kimliği + başlık + issue numarası, neden bu görev, tahmini süre, bu haftanın diğer görevleri (tek satır).
Kullanıcı farklı bir görev isterse ona geç.

## 3. Bağlamı yükle (sırayla, tamamını oku)
1. `CLAUDE.md`
2. `planning/prompts/_README.md` (tüm görevlerde geçerli kurallar)
3. `planning/prompts/<ID>.md` — **asıl talimat**
4. Prompt'un "Önce oku" bölümündeki dosyalar
5. Issue: `gh issue view <issue>` (yorumlarda ek bilgi/karar olabilir)

Prompt `detail: stub` ise: önce kullanıcıyla birlikte prompt'u detaylandır (Amaç, Teslimatlar, Testler,
Kabul ölçütleri — mimari dokümanlara dayanarak taslağı sen öner), dosyaya yaz, `detail: full` yap; sonra devam et.

## 4. Dalı hazırla
- Çalışma ağacı kirliyse dur ve kullanıcıya sor (başkasının işini silme).
- Görevin dalı zaten varsa (`task.branch`) ona geç: `git switch <dal>`; `git log --oneline main..HEAD` ve
  açık PR varsa `gh pr view` yorumlarını okuyup **kaldığın yerden devam et**.
- Yoksa: `git switch main && git pull --ff-only`, ardından prompt'un "Teslim" bölümündeki dal adıyla
  `git switch -c <dal>` (yoksa `feat/<ID>-<kısa-ad>`).

## 5. Çalış
- Prompt'taki Adımlar ve Kabul ölçütlerinden bir yapılacaklar listesi çıkar ve sırayla ilerle.
- Kullanıcıya her önemli adımda ne yaptığını ve **neden** öyle yaptığını öğretici biçimde anlat
  (bu bir araştırma/eğitim projesi; kişi bildiride ve savunmada her kararı açıklayabilmeli).
- Mimari bir değişiklik gerekiyorsa uygulamadan önce sor; ADR öner.
- Küçük ve anlamlı commit'ler at (Conventional Commits, `Co-Authored-By` satırı oturumun kurallarına göre).
- Uzun süren işler (Docker imaj derlemesi, büyük kampanya) arka planda; beklerken diğer adımlara geç.

## 6. Bitir
Kabul ölçütlerinin hepsi sağlanınca `/teslim` akışını çalıştır. Oturum bitmeden iş yarım kalıyorsa dalı push et
ve issue'ya "nerede kaldım / sıradaki adım" yorumu yaz (`gh issue comment <no> --body ...`) ki sonraki oturum devam edebilsin.
