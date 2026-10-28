# Metrik modülü (T46, EV-01)

Kod: `python/satood/metrics/` · Testler: `tests/python/test_metrics.py` · Protokol: [EVALUATION_PROTOCOL](../EVALUATION_PROTOCOL.md) §3,
[FAULT_MODEL](../FAULT_MODEL.md) §3. Saf `numpy`; sklearn yalnız testte (varsa) karşılaştırma için.

## Girdi sözleşmesi

`RunEval(run_id, t, label, score, alarm, valid)`: koşu başına 1 Hz diziler. `score` T40/T45'te `t_end`'e atanmış
anomali skoru, `alarm` T45'in eşik + kalıcılık çıktısı, `valid` ısınma ve ilk L saniye dışındaki saniyeler.
Bir test kümesindeki bütün koşular (nominal + arızalı) **havuzlanır**: sayımlar toplanır, olaylar koşu sınırında birleşmez.

## Tanımlar

| Metrik | Tanım | Fonksiyon |
|---|---|---|
| Olay | ardışık `label ∧ valid` saniyeleri (Garg: "continuous set of anomalous time-points") | `RunEval.events` |
| Nokta P/R/F1 | saniye bazında; hiç alarm yoksa P = 0 | `point_prf` |
| Olay recall Rec_e | içinde ≥ 1 alarm saniyesi olan olay oranı; olay yoksa NaN | `event_recall` |
| Olay precision | gerçek olayla kesişen alarm segmenti oranı | `event_precision` |
| **Composite F1** | **Pr_t ile Rec_e'nin harmonik ortalaması** (Garg vd. 2022, TNNLS §VII-A, Denk. 5) | `composite_f1` |
| Gecikme | yakalanan olayda olay içindeki ilk alarm − olay başlangıcı (önceden başlayıp süren alarm = 0 s); kaçırılan ayrı | `detection_delays` |
| FAR | nominal koşularda alarm segmenti / değerlendirilen saat | `false_alarm_rate` |
| AUROC | Mann–Whitney, eşitlik = ortalama sıra | `auroc` |
| AUPRC | adım fonksiyonlu ortalama precision (sklearn tanımı), eşit skorlar tek eşik | `auprc` |
| Gap / NormGap / RelRob | `M_ID − M_OOD`, `/M_ID`, `Gap_sup − Gap_unsup` (> 0 ⇒ denetimsiz daha dayanıklı) | `gap`, `norm_gap`, `rel_rob` |
| Point-adjust | **yalnız literatür kıyası**; yakalanan olayın tamamını alarm sayar | `point_adjust` |

`evaluate_runs(runs)` ana tablonun (EVALUATION §5) bir satırını sözlük olarak verir.

## Neden composite F1? Elle örnek

```
t      0 1 2 3 4 5 6 7 8 9
label  0 0 1 1 1 0 0 1 1 0     olaylar [2,5) ve [7,9)
alarm  0 1 0 0 1 1 0 0 0 1     alarm segmentleri [1,2), [4,6), [9,10)
```
- Nokta: TP = 1 (t4), FP = 3, FN = 4 → Pr_t = 1/4, Rec_t = 1/5.
- Olay: ilk olay yakalandı, ikincisi kaçırıldı → Rec_e = 1/2. Gecikme 4 − 2 = 2 s.
- **cF1 = 2 · (1/4) · (1/2) / (3/4) = 1/3.**
- Point-adjust: ilk olayın üç saniyesi TP sayılır → Pr = 1/2. Tek bir doğru saniye bütün olayı "kurtarır".

Testteki iki uç durum:
- **Hep alarm veren dedektör:** Rec_e = 1 ama Pr_t = taban oranı b → cF1 = 2b/(1 + b). %1 arıza oranında 0,02.
- **Rastgele alarm** (%2, 20 000 s, 10 olay): point-adjust F1 > 0,6, cF1 < 0,15. Kim vd. 2022'nin uyarısı kendi
  kodumuzla.

## Kararlar (Büşra, 2026-10-26)
1. T46 alarm dizisini hazır alır; eşik ve kalıcılık T45'te.
2. Olay = ardışık arızalı saniyeler; maske bir olayı bölerse iki olay olur.
3. Havuzlanmış (micro) toplama: koşu başına ortalama kısa ve uzun olayları eşit ağırlıklandırırdı.
4. Hiç alarm → precision 0; hiç olay → recall ve cF1 NaN (o küme FAR ile değerlendirilir).
5. AUROC/AUPRC kendi uygulamamız; sklearn ile eşitlikli 500 noktada birebir aynı (test, sklearn varsa).
6. Point-adjust ana tabloya girmez.

İstatistik (5 tohum, bootstrap GA, Wilcoxon/Friedman; EV-02) deney koşucusunda (T47).
