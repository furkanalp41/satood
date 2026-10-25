# Yol Haritası — adım adım

24 hafta (26.10.2026 → 11.04.2027). Görev ayrıntıları ve sahipler: [`TASKS.md`](TASKS.md).
Hedef konferans tarihleri kesinleşince (T06) takvim `planning/tasks.yaml`'da kaydırılır.

## Kritik yol

```
T00 Docker/CI ─► T10 matematik ─► T11 yörünge ─► T12 ADCS dinamik ─► T14 ADCS FSW ─► T19 entegrasyon
   ─► T20 FaultInjector ─► T22 kampanya ─► T30 veri kümesi ─► T47 deney koşucusu ─► T51 LOFO ─► T55 analiz ─► bildiri
```
Kritik yol neredeyse tamamen Furkan'da (ağır görevler). Büşra'nın işleri bu yola **paralel** ilerler:
EPS/ısıl/faydalı yük modelleri yalnızca T10'a bağlıdır; ML hattı mock veriyle 5. haftada başlar.

## Faz faz

### F0 · Hafta 1–2 — Altyapı ve sözleşmeler → **M0**
1. Docker imajı, CI, Makefile (bitti/başladı).
2. `channels.yaml` v0'ı **birlikte** gözden geçir: eksik/fazla kanal, birimler, aralıklar. Onaylanınca
   kanal **sırası dondurulur** (yalnız sona ekleme).
3. İkimiz Trick tutorial'ını Docker'da yapar (SIM_cannon) — S_define, input.py, DR mantığı.
4. Büşra: literatür (≥15 kaynak, `paper/refs.bib`), bildiri iskeleti, konferans tarihleri.
5. Furkan: model arayüz sözleşmesi, S_define faz haritası, mock veri üreteci (Büşra'nın ML'e erken başlaması için).
**Çıkış:** `make run-nominal` Docker'da yörünge CSV'si üretir; CI yeşil; sözleşmeler onaylı.

### F1 · Hafta 3–9 — Bağlaşık simülatör → **M1**
- Hafta 3–4: ortak matematik ✓, yörünge/çevre (güneş, tutulma, B alanı). Büşra EPS'e başlar.
- Hafta 4–6: ADCS dinamik + sensörler (F); EPS + ısıl (B).
- Hafta 6–8: ADCS FSW (kestirim+kontrol) (F); faydalı yük (B); mod yöneticisi (F).
- Hafta 8–9: entegrasyon (S_define, job fazları, TelemetryBus paketleme, DR) (F); V&V bağlaşım testleri (B).
**Çıkış:** 2 yörüngelik nominal koşu, 50 kanal, ≥200× gerçek zaman, determinism testi, bağlaşım matrisi testleri.

### F2 · Hafta 8–11 — Hata enjeksiyonu → **M2**
- FaultInjector çekirdeği + 6 sensör ailesi + etiket akışı (F) — T19 ile örtüşen haftada arayüz önce.
- Bileşen arızaları: RW (F), EPS/ısıl/faydalı yük (B).
- Kampanya üreteci + paralel/resume koşucu (F); CSV→Parquet + manifest (B).
**Çıkış:** 12 ailenin her biri için örnek koşu ve beklenen imza testi; `severity=0` ⇒ nominalle bit-aynı.

### F3 · Hafta 11–12 — Veri kümesi v1.0 → **M3**
- σ_ref kalibrasyonu (nominal'den) → arızalı kampanya → small + full (F).
- Dataset card + EDA defteri, aile imza şekilleri (B). OOD bölme motoru + sızıntı testleri (F).
**Çıkış:** `data/satood-v1.0/` + manifest hash'i; small sürüm ikimizde de aynı hash.

### F4 · Hafta 5–16 — Modeller ve değerlendirme → **M4** (mock ile erken, M3 sonrası gerçek veri)
- Hafta 5–8 (mock): veri yükleyici/pencereleme, metrik modülü + testleri, klasik baz çizgiler (B).
- Hafta 8–12: LSTM-AE, sınıflandırıcılar (B); Transformer-AE, skorlama/eşik (F).
- Hafta 12–16: deney koşucusu + report (F); gerçek veriye geçiş, hiperparametre bütçesi.
**Çıkış:** 8 yöntem E1'de uçtan uca; sızıntı testleri yeşil; tek komutla tablo.

### F5 · Hafta 16–20 — Deneyler → **M5**
E1 (B) · **E2/E2b LOFO (F, merkezî)** · E3+E4 (B) · E5 (F) · E6 ablasyon (B) · istatistik + şekiller (F) ·
esnek: ESA-ADB/SMAP akıl sağlığı (B).
**Çıkış:** ana tablo + 4 şekil `satood.experiments report` çıktısı.

### F6 · Hafta 18–24 — Bildiri + açık kaynak → **M6**
Yöntem (F), giriş/ilgili çalışmalar/deneyler/sonuç (B), iç hakem turu (ikimiz), public repo + v1.0 +
Zenodo DOI (F).

## Haftalık ritim
- **Pazartesi 30 dk senkron:** tamamlanan / bu hafta / engel. `tasks.yaml` durumları güncellenir.
- **Çarşamba:** PR inceleme günü (bekleyen PR 48 saati geçmez).
- **Her kilometre taşında:** çıkış ölçütü kontrol listesi, `v0.x` etiketi.

## Hedef konferans — PHM Society 2027 (ADR-008)
| Tarih | Ne | Görev |
|---|---|---|
| **29.11.2026** | Özet gönderimi (≤300 kelime) | T64 (Furkan + Büşra) |
| 13.12.2026 | Özet bildirimi | — |
| **18.04.2027** | Tam bildiri (plan: 11.04.2027'de hazır) | T60–T62 |
| 27–29.09.2027 | Konferans, Long Beach | — |

Yedek: IEEE Aerospace 2028 / IAC 2027. Ayrıntı ve kaynaklar: [`docs/notes/VENUES.md`](notes/VENUES.md).
