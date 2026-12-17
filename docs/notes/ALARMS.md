# Skordan alarma: eşik ve kalıcılık (T45, ML-07)

Kod: `python/satood/scoring/` (`persistence.py`, `threshold.py`, `pipeline.py`) · Testler: `tests/python/test_scoring.py` ·
Protokol: [EVALUATION_PROTOCOL](../EVALUATION_PROTOCOL.md) §2 · Karar: ADR-010. Saf numpy/pandas; torch ya da sklearn gerekmez.

## Hat

```
Detector.score_run (T41)  →  [yumuşatma]  →  score > τ  →  kalıcılık (k)  →  alarm  →  RunEval (T46)
   run_id, t_end, score,       w saniye         eşik          k ardışık        0/1
   y_active                    (kapalı)                        saniye
```

```python
pipe = AlarmPipeline().fit([det.score_run(val, r) for r in val_nominal_runs])   # τ yalnız val-nominal'den
runs = [pipe.apply(det.score_run(test, r)) for r in test_runs]                  # → RunEval
evaluate_runs(runs)                                                             # T46 ana tablo satırı
pipe.to_dict()                                                                  # sonuç kaydı (T47)
```

Sekiz yöntemin hepsi bu hattan geçer. Yöntemler arasında değişen tek şey skorun kendisidir; eşik kuralı, kalıcılık ve
FAR hedefi ortaktır (ADR-006).

## Kalıcılık filtresi

`persistence_filter(above, k)`: k ardışık saniye eşik üstü → alarm başlar; k ardışık saniye eşik altı → biter.

```
t        0 1 2 3 4 5 6 7 8 9 10 11 12
above    0 1 1 1 1 0 1 0 0 0  1  1  0        k = 3
alarm    0 0 0 1 1 1 1 1 1 0  0  0  0
```

- **Alarm k. saniyede başlar, geriye doldurulmaz.** Üst blok t = 1'de başlıyor ama alarm t = 3'te: operatör alarmı o
  an görür. Geriye doldurmak tespit gecikmesini k − 1 saniye küçük gösterirdi (EVALUATION §1, nedensellik). Sonuç:
  kalıcılık her tespite en az k − 1 saniye gecikme ekler ve bu gecikme metriğe dâhildir.
- **Kısa kesinti alarmı bölmez** (t = 5): alarm ancak k ardışık alt saniyeden sonra kapanır (t = 9). Böylece eşiğin
  çevresinde gezinen bir skor onlarca ayrı alarm segmenti üretmez; FAR segment sayar.
- **k saniyeden kısa aşım alarm üretmez** (t = 10–11). Tek saniyelik gürültü dikenleri böyle elenir.
- `k = 1` filtreyi kapatır.

Uygulama vektöreldir: her saniyede "o an biten aynı değerli blok ≥ k mı" olayına bakılır; alarm, son olayın türüdür.
Testte sözcüğü sözcüğüne yazılmış durum makinesiyle rastgele serilerde birebir karşılaştırılır.

`smooth_scores(score, w)`: son w skorun ortalaması (nedensel). Varsayılan `w = 1` (kapalı); T47'de bütün yöntemlere
eşit bütçeyle aranabilecek bir ayar. Açıksa eşik yumuşatılmış skordan ayarlanır ve `RunEval.score` da odur.

## Eşik: neden ham skor yüzdeliği değil

FAR, **alarm segmenti / saat** olarak ölçülür (T46 `false_alarm_rate`) ve alarm kalıcılık filtresinden geçer. İki skor
düşünün: biri beyaz gürültü gibi dikenli, öbürü yörünge periyoduyla yavaş salınıyor. İkisini de "skorların en üst
%0,03'ü" yüzdeliğine ayarlarsak dikenli olanın aşımları tek tek saniyelerdir ve filtre hepsini siler (gerçek FAR ≈ 0),
yavaş olanınkiler onlarca saniyelik bloklardır ve hepsi alarm olur. Aynı yüzdelik, farklı gerçek FAR: "bütün
yöntemler aynı FAR'da" iddiası çöker ve dikenli skorlu yöntem gereksiz yüksek bir eşikle cezalandırılır.

Bu yüzden τ, hattın **tamamı** uygulandıktan sonra sayılan segmentlerle ayarlanır:

```
S(τ)   = val-nominal koşularda, score > τ ve kalıcılık filtresinden sonra alarm segmenti sayısı
bütçe  = ⌊ hedef FAR × val-nominal süresi ⌋                    (varsayılan hedef: 1 / 24 saat)
τ*     = en küçük τ öyle ki her τ' ≥ τ için S(τ') ≤ bütçe
```

Alarm koşulu `score > τ*` (eşitlik alarm değil). τ* her zaman gerçek bir skor değeridir.

### S tekdüze değil

Eşik düşerken iki şey olur: yeni aşımlar yeni segmentler doğurur (S artar), komşu segmentlerin arasındaki sessiz
aralık k saniyenin altına iner ve segmentler birleşir (S azalır). En uçta, her saniyesi eşik üstünde olan bir koşu
tek bir segmenttir. Üç koşuluk bir örnekte (testte): çok düşük eşikte S = 3, orta eşiklerde onlarca. Bütçe 3 ise
"hep alarm ver" de S ≤ bütçe koşulunu sağlar. "Bütçeyi sağlayan en küçük τ" tanımı bu sahte çözümü seçerdi; "her
τ' ≥ τ" şartı onu dışarıda bırakır: yukarıdan (hiç alarm yok) aşağı inilir ve ilk ihlalde durulur.

### Algoritma

Kaba kuvvet (her farklı skor değerinde hattı baştan koşturmak) N saniye için O(N²)'dir; tam veri kümesinde
(~200 val-nominal koşu × ~10 700 s ≈ 2 M saniye) kullanılamaz. Uygulama kesin sonucu O(N·k + N·log(N/64) + n log n)'de
bulur (kayan min/max, taban araması, n açma saniyesi üzerinde kesin geçiş; pratikte < 1 s):

1. Her saniye için m(t) = son k skorun en küçüğü, M(t) = en büyüğü. Alarm t'de başlayabilir ⇔ m(t) > τ ("açma
   saniyesi"); açık bir alarm t'de kapanır ⇔ M(t) ≤ τ.
2. Aynı koşudaki ardışık iki açma saniyesi aynı segmenttedir ⇔ aralarındaki M değerlerinin en küçüğü g > τ. Yani
   **S(τ) = açma saniyesi sayısı − birleşik komşu çift sayısı**.
3. Yeni segmentler yalnız m değerlerinde doğar. İki ardışık m değeri arasında τ büyüdükçe yalnız bölünme olur;
   aralıktaki en büyük S üst uçtadır ve tek sayımla bulunur (açma saniyeleri {m ≥ v}, birleşik çiftler {g ≥ v}).
4. m değerleri büyükten küçüğe eklenir. Eklenen her saniye bir komşu çifti ikiye böler; her çiftin "doğduğu" ve
   "öldüğü" adım, ekleme sırası tersten oynatılarak (bağlı listeden silerek) bulunur; birleşik çift sayısı fark
   dizisiyle bütün adımlar için tek geçişte toplanır.
5. Bütçenin aşıldığı ilk adımın m değeri τ*'dır.
6. Yalnız bir **taban eşiğinin** üstündeki saniyeler işlenir: taban, S'nin bütçeyi aştığı ve açma saniyesi sayısı
   ikiye katlanarak bulunan bir eşiktir (τ* ondan büyük olmak zorunda). Bulunamazsa bütün saniyeler işlenir.

Doğrulama: testte "her farklı skor değerini yukarıdan dene" kaba kuvvetiyle 576 rastgele durumda (dört skor türü,
k = 1/2/5, bütçe 0–8) ve ayrıca 350 daha büyük durumda **birebir aynı** τ. 200 koşu × 11 000 s için süre ≈ 0,3 s.

### Çözünürlük sınırı (açık konu)

Sayılabilen en küçük sıfırdan farklı FAR, 1 segment / val-nominal süresidir (`resolution_per_day`). Süre 24 saatten
kısaysa bütçe 0'dır: τ* "doğrulamada hiç alarm yok" eşiğine, yani k ardışık skorun en küçüğünün en büyüğüne iner. Bu
eşik bir uç değerdir ve yeni veride tutmayabilir; test-nominal FAR bu yüzden ana tabloda ayrıca raporlanır
(EVALUATION §5). Tam veri kümesinde val-nominal süresi yüzlerce saat olacak (bütçe onlarca segment), sorun küçülür.
Yetmezse çözüm kuyruğa genelleştirilmiş Pareto dağılımı uydurup eşiği dışkestirmektir (POT; Siffer vd., KDD 2017 —
`refs.bib`'de henüz yok, kullanılacaksa kaynağından doğrulanıp eklenmeli); T45'in kapsamı dışında bırakıldı (karar:
Furkan, 2026-12-11).

Hedef hiçbir eşikte aşılmıyorsa (çok kısa veri ya da çok gevşek hedef) `fit_threshold` hata verir: eşik belirsizdir.

## Sızıntı kuralları (ARCHITECTURE §7.2)

- Eşik yalnız **val-nominal** koşulardan (kural 2). `fit`, skor tablosunda tek bir arızalı saniye taşıyan koşuyu
  reddeder. Tablo t_end ≥ 727 s satırlarını içerir; arızası yalnız ısınmada / ilk L saniyede olan bir koşu buradan
  görünmez. Koşu düzeyindeki güvence bölmeden (val-nominal listesi, T32) ve deney koşucusundan (T47) gelir.
- `fit_runs` eşiğin ayarlandığı koşuları saklar ve `to_dict()` ile sonuç kaydına girer; deney koşucusu (T47) ve
  bölme motorunun sızıntı testleri (T32) test kümesiyle kesişmediğini bu listeden sınar.
- Hat nedenseldir: t anındaki alarm yalnız ≤ t skorlarına bağlıdır (testli).

## Mock örneği

`make mock` verisinde (`--nominal 20 --faulty 60`, varsayılan tohum; `index.parquet` sırasıyla nominal koşuların ilk
10'u eğitim, sonraki 6'sı doğrulama, son 4'ü test; arızalı koşuların ilk 20'si test; k = 5; klasik dedektörler
varsayılan ayarlarla). Doğrulama süresi 17,8 saat: 1 / gün hedefinde bütçe 0, ölçülebilen en küçük FAR 1,35 / gün. Bütçenin
sıfırdan farklı olduğu bir durumu da görmek için 6 / gün (bütçe 4 segment) ayrıca denendi.

| Dedektör | Hedef (/gün) | τ* | Val segment (FAR /gün) | Test-nominal FAR (/gün, 11,9 saat) | Olay recall | Nokta precision | cF1 |
|---|---|---|---|---|---|---|---|
| Limit kontrolü | 1 | 0 | 0 (0) | 0 | 0,10 | 1,00 | 0,18 |
| Limit kontrolü | 6 | 0 | 0 (0) | 0 | 0,10 | 1,00 | 0,18 |
| Isolation Forest | 1 | 0,6083 | 0 (0) | 0 | 0,05 | 1,00 | 0,10 |
| Isolation Forest | 6 | 0,6007 | 4 (5,4) | 6,1 | 0,15 | 0,62 | 0,24 |

- **Limit kontrolünde τ* = 0**, hedeften bağımsız: skoru nominalde hep 0'dır (sınırların içinde), dolayısıyla "5 saniye
  süren her sınır aşımı alarmdır". 0'ın altındaki her eşik sürekli alarm demektir (koşu başına bir segment, 6 > bütçe);
  arama tam orada durur.
- **Isolation Forest, 6 / gün:** doğrulamada 4 segment (5,4 / gün), hiç görmediği test-nominal koşularında 3 segment
  (6,1 / gün). Eşik hedefi yeni veride de yaklaşık tutuyor.
- **Aynı hedefte ham skor yüzdeliği** (skorların 1 − 6/86 400 yüzdeliği, τ = 0,609): doğrulamada eşiği aşan 5 saniye
  var ama hiçbiri 5 ardışık saniye sürmüyor; kalıcılıktan sonra **hiç alarm kalmıyor** (FAR 0), olay recall 0,05'e,
  cF1 0,10'a iniyor. Yöntem, kullanmadığı bir yanlış alarm bütçesi yüzünden cezalanıyor (ADR-010'un gerekçesi).
- Eşik araması: limit kontrolünde 64 014 saniyenin hepsi işlendi (skor düzlükleri, taban bulunamıyor) ve 0,1 s sürdü;
  Isolation Forest'ta 62 açma saniyesi, 13 ms.

- **Bütçe 0'da hedef yeni veride aşılabilir.** Büşra'nın bağımsız bölmesinde (#84 incelemesi) Isolation Forest 1 / gün
  hedefinde doğrulamada 0 segment, test-nominal'de 2,02 / gün verdi: doğrulama süresi (17,8 saat) hedefi ölçmeye
  yetmiyor. Aşağıdaki çözünürlük sınırının somut örneği.

Mock veride arızalar zayıf (T41 notu); mutlak recall değerleri yöntem karşılaştırması için anlamlı değil. Buradaki amaç
hattın uçtan uca çalıştığını ve eşiğin hedefi tuttuğunu görmek.

**Hedef, koşu başına bir segmentten sıkı olmalı.** Sürekli alarm koşu başına tek segmenttir; bütçe koşu sayısına
ulaşırsa (bu örnekte 6 koşu, 24 / gün hedefinde bütçe 17) sürekli alarm bile hedefi tutar ve segment sayısı bir eşik
belirlemez. `fit_threshold` bu durumda hata verir. Protokolün hedefinde (1 / gün) ve ~3 saatlik koşularda bütçe koşu
sayısının sekizde biridir; sorun çıkmaz.

## Kayıt (`AlarmPipeline.to_dict()`)

```json
{"config": {"target_far_per_day": 1.0, "persistence_s": 5, "smooth_s": 1},
 "threshold": {"tau": …, "target_far_per_day": 1.0, "persistence_s": 5, "hours": …, "allowed_segments": …,
               "segments": …, "far_per_day": …, "resolution_per_day": …, "n_runs": …, "n_candidates": …},
 "fit_runs": ["run_…", …]}
```

## Sınırlamalar / sonraki adımlar

- Skorlar 1 Hz ve kesintisiz olmalı (kalıcılık saniye sayar); `apply` aksi tabloyu reddeder.
- `RunEval` yalnız skoru olan saniyeleri içerir (ısınma ve ilk L saniye T40'ta dışarıda kalır); o aralıkta başlayıp
  biten bir arıza değerlendirmeye girmez (EVALUATION §1).
- Kapalı çevrim bir arızanın bitişini ayrı bir ize çevirebilir (FAULT_INJECTOR.md §3, gyro bias): arıza etiketi
  bittikten sonra süren alarm nokta precision'ı düşürür. Bu bir metrik yorumu konusu (T31, T55), hat değiştirmez.
- k ve yumuşatma penceresi T47'de aranır; değiştiklerinde eşik yeniden ayarlanır.
