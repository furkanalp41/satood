# paper/ — SatOOD bildirisi

| Dosya | İçerik |
|---|---|
| `main.tex` | IEEEtran `conference` iskeleti; her bölümde `% TODO` madde planı ve sorumlu görev |
| `refs.bib` | Kaynakça (T03; doğrulama izi `docs/notes/RELATED_WORK.md`) |
| `tables/main_results.tex` | Ana sonuç tablosu iskeleti (EVALUATION_PROTOCOL §5); T47 rapor üreticisi doldurur |
| `figures/` | Şekiller (T47/T55 üretir; elle çizim yok) |
| `IEEEtran.cls` | CTAN'dan değiştirilmeden alınmış IEEEtran v1.8b (LPPL) |

Hedef konferans ve biçim kuralları: [`docs/notes/VENUES.md`](../docs/notes/VENUES.md).

## Derleme

**Overleaf (önerilen, kurulum gerektirmez):** Overleaf → New Project → Import from GitHub (veya
Menu → Sync → GitHub) ile bu repoyu bağlayın; ana dosya `paper/main.tex`. Overleaf `IEEEtran.bst`'yi
kendi TeX Live'ından sağlar.

**Yerel — tectonic (küçük, ~20 MB; paketleri ihtiyaç oldukça indirir):**
```bash
brew install tectonic
cd paper && tectonic -X compile main.tex
```

**Yerel — tam TeX Live varsa:**
```bash
cd paper && latexmk -pdf main.tex
```

Çıktılar (`*.pdf`, `*.aux`, `*.bbl`, …) commit edilmez.

## Kurallar

- Rakam ve sonuçlar elle yazılmaz; tablolar/şekiller `results/` üzerinden betikle üretilir (T47/T55).
- Atıf yalnız `refs.bib`'deki doğrulanmış kayıtlara; yeni kaynak = önce doğrulama, sonra kart.
- Taslakta `\todo{...}` kırmızı görünür; gönderimden önce `grep -n '\\todo' main.tex` boş olmalı.
