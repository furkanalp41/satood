# Başlangıç — repoyu çek, Claude oturumunu aç, görevine başla

Bu repo, her geliştiricinin **kendi Claude Code oturumunun** görev planını okuyup o haftanın işine kendiliğinden
başlayacağı şekilde kuruludur.

## 1. Bir kerelik kurulum

| Araç | Kontrol | Not |
|---|---|---|
| Git | `git --version` | |
| GitHub CLI | `gh auth status` | `gh auth login` — repo davetini kabul etmiş olmalısın |
| uv (Python) | `uv --version` | https://docs.astral.sh/uv/ — `curl -LsSf https://astral.sh/uv/install.sh \| sh` |
| Docker | `docker info` | Windows: WSL2 + Docker Desktop, repo WSL içinde |
| Claude Code | `claude --version` | |
| CMake + g++ | `cmake --version` | C++ model testleri için (Windows'ta WSL içinde) |

```bash
gh repo clone furkanalp41/satood
cd satood
uv sync --extra classic   # classic: scikit-learn (T41 baz çizgileri)
gh auth refresh -h github.com -s read:packages   # hazır Trick imajını çekebilmek için (bir kerelik)
```

## 2. Oturumu başlat

```bash
make claude          # = claude "/basla"
```

Ne olur:
1. **SessionStart hook** (`.claude/settings.json` → `scripts/claude/plan.py brief`) seni GitHub kullanıcı
   adından tanır, proje haftasını hesaplar, bu haftaki görevlerini ve durumlarını (GitHub issue/PR'lardan)
   Claude'a verir. İlk açılışta Claude Code klasöre **güven** onayı ister — onayla (hook ve izinler bundan sonra çalışır).
2. **`/basla`** sıradaki görevi seçer, `planning/prompts/Txx.md` talimatını yükler, iş dalını açar ve çalışmaya başlar.
3. İş bitince **`/teslim`** kontrolleri çalıştırır ve diğer kişiyi inceleyici atayarak PR açar.

Düz `claude` ile açsan da olur: hook özeti yükler, "merhaba" ya da "başla" yazman yeterli.
Belirli bir görev için: `claude "/basla T15"`. Otomatik başlatmayı istemediğin bir oturum için:
`SATOOD_NO_AUTOSTART=1 claude`.

## 3. Büşra için ilk hafta (26.10–01.11.2026)

| Sıra | Görev | Ne çıkacak |
|---|---|---|
| 1 | **T04** Trick ortamı + tutorial | Kendi makinende `make sim` / `make run-nominal` çalışır, `docs/notes/TRICK_PRIMER.md` |
| 2 | **T03** Literatür taraması | `paper/refs.bib` (≥15 doğrulanmış), `docs/notes/RELATED_WORK.md` |
| 3 | **T06** Bildiri iskeleti | `paper/main.tex` (IEEEtran), `docs/notes/VENUES.md` |
| ↔ | **T01** inceleme | Furkan'ın "kanal sözlüğünü dondur" PR'ını incele — EPS/ısıl/faydalı yük kanalları senin modellerinin çıktısı |

Not: T04'te Trick imajı `make pull` ile GHCR'den çekilir (`ghcr.io/furkanalp41/satood-trick:25.1.1`, ~2.3 GB);
çekilemezse kaynaktan derlenir (15–30 dk, RAM <16 GB ise `MAKE_JOBS=2`).

Hafta 3'ten itibaren: **T15 EPS**, **T16 Isıl**, **T17 Faydalı yük** (prompt'ları hazır) — T02 arayüz PR'ı birleşince başlar.

## 4. Kurallar (kısa)
- `main`'e doğrudan push yok; her görev bir dal + bir PR; PR'ı diğer kişi inceler.
- Plan değişikliği `planning/tasks.yaml` üzerinden (PR ile). Görev durumu GitHub issue'larıdır:
  PR birleşince `Closes #n` issue'yu kapatır, planlayıcı bunu görür ve bağımlı görevleri açar.
- Ayrıntılar: [`CONTRIBUTING.md`](../CONTRIBUTING.md), [`planning/prompts/_README.md`](../planning/prompts/_README.md).
