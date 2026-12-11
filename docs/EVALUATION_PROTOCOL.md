# Değerlendirme Protokolü

Uygulama: `python/satood/metrics/`. Her metrik için birim testi zorunludur (elle hesaplanmış küçük örnekler).

## 1. Skorun zamana atanması (nedensellik)

Pencereler **sonu-hizalıdır**: `t` anındaki skor yalnızca `[t − L + 1, t]` verisini kullanır.
Merkez-hizalı pencere geleceği görür ve tespit gecikmesini yapay olarak küçültür — yasak.
Isınma (`t < 600 s`) değerlendirme dışıdır ve pencereler ısınma örneği içermez: ilk bitiş = warmup + L − 1
(L = 128 → `t_end` = 727 s). Normalizasyon istatistikleri de yalnız `t ≥ 600 s` satırlarından hesaplanır.

## 2. Alarm üretimi

1. `score(t) > τ` — τ: val-nominal koşularda hedef FAR (varsayılan **1 / 24 saat**) sağlayan değer.
2. Kalıcılık: `k` ardışık saniye (varsayılan 5) eşik üstü → alarm başlar; `k` saniye altı → biter.
3. Ardışık alarm saniyeleri bir **alarm segmenti** oluşturur.

Kesin tanımlar (uygulama `python/satood/scoring/`, ayrıntı `docs/notes/ALARMS.md`, karar ADR-010):
- Alarm `k`. ardışık eşik-üstü saniyede başlar, geriye doğru doldurulmaz; `k`. ardışık eşik-altı saniyede biter.
  Kalıcılık her tespite `k − 1` saniye gecikme ekler ve bu gecikme metriğe dâhildir.
- τ, adım 1–3'ün **tamamı** uygulandıktan sonra val-nominal koşularda sayılan alarm segmentleri bütçeyi
  (⌊hedef × süre⌋) aşmayacak biçimde seçilir: her τ' ≥ τ için bütçe aşılmayan en küçük τ. Skor = τ alarm değildir.
- Eşik yalnız val-nominal koşulardan ayarlanır (ARCHITECTURE §7.2 kural 2); kullanılan koşular sonuç kaydına yazılır.

## 3. Metrikler

| Metrik | Tanım | Not |
|---|---|---|
| Nokta P/R/F1 | saniye bazında `fault_active` ile | yalnız ek bilgi; drift/kalıcı arızalarda yanıltıcı |
| **Olay recall** | olay aralığında ≥1 alarm saniyesi olan olay oranı | |
| Olay precision | gerçek olayla kesişen alarm segmenti oranı | |
| **Composite F1** | olay-recall × nokta-precision harmonik ortalaması (Garg vd., 2022 — `garg2022evaluation`) | **ana metrik** |
| AUROC / AUPRC | saniye bazında, eşiksiz | AUPRC dengesizlikte esas |
| **Tespit gecikmesi** | `t_ilk_alarm − t_onset` (yakalanan olaylarda); medyan + IQR + CDF | kaçırılanlar ayrıca sayılır |
| FAR | nominal test koşularında alarm segmenti / saat | eşik doğrulaması |
| Gap, RelRob | bkz. FAULT_MODEL §3 | |

**Point-adjust kullanılmaz** (Kim vd., 2022: rastgele skorları bile yüksek gösterir); raporlanırsa
yalnız literatürle kıyas için, ayrı sütunda ve uyarıyla.

## 4. İstatistik

- Her model × katlama × **5 tohum**; ortalama ± std.
- Koşu üzerinde bootstrap (1000 yeniden örnekleme) → %95 GA.
- Yöntem karşılaştırması: katlamalar üzerinde eşleştirilmiş Wilcoxon; çoklu yöntemde Friedman +
  Nemenyi (kritik fark diyagramı).
- Hiperparametre bütçesi tüm yöntemler için eşit (ör. 20 deneme, val-nominal + **yalnız ID** val-faulty).

## 5. Raporlama şablonu (bildirideki ana tablo)

| Yöntem | ID cF1 | OOD cF1 | Gap | NormGap | AUPRC ID/OOD | Medyan gecikme ID/OOD (s) | FAR (/gün) |
|---|---|---|---|---|---|---|---|

Şekiller: (a) aile başına OOD cF1 ısı haritası (yöntem × dışarıda bırakılan aile), (b) şiddet–recall
eğrileri (E3), (c) gecikme CDF'leri, (d) E5'te FAR – β açısı.
