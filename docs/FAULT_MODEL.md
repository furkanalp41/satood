# Arıza Modeli ve OOD Bölme Protokolü

Makine-okunur karşılığı: [`configs/faults.yaml`](../configs/faults.yaml), [`configs/splits.yaml`](../configs/splits.yaml).

## 1. Arıza aileleri (v1: 12 aile)

### Sensör katmanı (S) — ölçüme uygulanır, kapalı çevrimle yayılır

| Kod | Aile | Profil | Şiddet `s` | Tipik hedefler |
|---|---|---|---|---|
| S1 | `bias` | adım | 1 – 8 σ | gyro, mag, güneş sensörü, sıcaklık sensörleri, bus gerilim/akım |
| S2 | `drift` | rampa | 0.5 – 4 σ / 600 s | gyro, sıcaklık, batarya akımı (→ coulomb sayacı üzerinden SoC tahminine birikerek yayılır) |
| S3 | `stuck` | dondurma | süre 300 – 3000 s | her sensör |
| S4 | `noise` | ek gürültü | 1 – 6 σ | gyro, mag, panel akımları |
| S5 | `scale` | kazanç (kalibrasyon noktasına göre: 0; sıcaklıkta 25 °C) | ±%5 – ±%40 | gyro, mag, akım sensörleri |
| S6 | `intermittent` | olasılıklı spike (saniye başına p; dropout v2 adayı) | p = 0.005 – 0.05, genlik 5 – 20 σ | her sensör |

### Bileşen katmanı (C) — fiziksel parametreye uygulanır

| Kod | Aile | Fiziksel değişiklik | Şiddet | Bağlaşım imzası (beklenen) |
|---|---|---|---|---|
| C1 | `solar_degradation` | panel i'de η çarpanı ↓ (adım veya rampa) | %10 – %60 | o panelin gücü × (1 − s), SoC eğimi ↓; gövde panelinde (−Y) yüz sıcaklığı ↑, açılır dizide ısıl iz yok. Kampanya yalnız −Y ve açılır diziyi örnekler (+X, +Y güneş yöneliminde ~0 W; FAULT_SIGNATURES §2) |
| C2 | `battery_fade` | kapasite ↓ + R_int ↑ (× (1 + 2s); k = 2 tasarım değeri, aralık ≈ 1–4) | %10 – %40 | şarjda gerilim sıçraması, deşarjda gerilim ↓, SoC tahmini–gerçek ayrışması (s/(1 − s)), batarya ısısı ↑; zayıf, kanallara dağılmış iz (FAULT_SIGNATURES §3) |
| C3 | `rw_friction` | RW j'de viskoz/Coulomb sürtünme ↑ | ×5 – ×50 | o tekerin motor akımı ↑, yönelim hatası ↑ (uçuş yazılımı da görür), ADCS gücü ve teker düğümü sıcaklığı ↑; teker hızı **değişmez** ([ölçümler](notes/FAULT_SIGNATURES.md)) |
| C4 | `heater_stuck_on` | termostat çıkışı = 1 | süre | ısıtıcı akımı sabit tam güç, batarya bandın > 10 K üstüne, SoC ↓ |
| C5 | `payload_latchup` | faydalı yük akımı sıçraması | +0.3 – +1.5 A | yük + s · V_bus, faydalı yük ve dedektör +4 … +19 K, SoC ↓; 1,5 A'de yörüngeler uzunluğunda SAFE döngüsü (iki yörüngede yok) |
| C6 | `coating_degradation` | yüzey α ↑ (UV/kirlenme): α' = α + s (1 − α) | %10 – %50 | yüz sıcaklığı yavaş ↑ (yüze göre +0,1 … +3 K, doyma yok), +Z'de açılır dizi η(T) ↓ |

> Ek aday aileler (v2): MTQ kopukluğu, sensör hizasızlığı, saat kayması (zaman damgası), OBC reset.

### Zamanlama

- `t_onset ~ U(1200 s, T_run − 3000 s)` → her olayın sonrasında ≥ 3000 s gözlem.
- Kalıcı (varsayılan) veya geçici: v1 kampanyasında `stuck` (S3) ve `heater_stuck_on` (C4) sürelidir, `intermittent`
  (S6) kalıcıdır.
- v1'de koşu başına **tek arıza**; çoklu arıza (ortak-sebep) v2 esnek hedef.

### Kampanyada örnekleme (T22)

Şiddet aralıkları \|s\| içindir. `bias`, `drift` ve `scale` işaretlidir (yarı yarıya ±); `rw_friction` çarpanı
log-düzgün, diğer şiddetler düzgün örneklenir ve aile içinde tabakalıdır (E3'ün uç dilimleri boş kalmaz). Sensör
ailelerinde hedef önce grup (ADCS / EPS / ısıl), sonra kanal olarak eşit paylaşılır (E4). `stuck` ve
`heater_stuck_on` şiddet taşımaz; E3 bu ikisini kapsamaz. Her koşu arızasız bir ön koşunun bıraktığı durumdan ve
rastgele bir yörünge fazından başlar (ADR-011). Ayrıntı: [notes/CAMPAIGN.md](notes/CAMPAIGN.md) §3–§4.

## 2. Hedef kümeleri

Her aile için `faults.yaml:targets` bir kanal/bileşen listesi tanımlar. Hedefler **gruplanır**
(E4 için): `adcs_sensors`, `eps_sensors`, `thermal_sensors`, `adcs_components`, `eps_components`,
`thermal_components`, `payload_components`.

## 3. OOD bölme protokolleri

Tüm protokollerde **denetimsiz** modeller yalnızca `train-nominal` görür; aynı test kümelerinde
değerlendirilir. Denetimli modeller `train-nominal + train-faulty(görülen)` görür.

| Deney | Görülen (ID) | Görülmeyen (OOD) | Ölçülen soru |
|---|---|---|---|
| **E1** Dağılım-içi | tüm aileler (koşu-ayrık) | — | Tavan başarım: denetimli üstün mü? |
| **E2** LOFO aile-dışı | 11 aile | dışarıda bırakılan 1 aile (12 katlama) | **Merkezî AS** — yeni arıza türü |
| **E2b** Grup-dışı | S ailelerinin yarısı + C ailelerinin yarısı | kalan yarılar (sabit, 3 tekrar karışık) | Daha zor aile-dışı senaryo |
| **E3** Şiddet dışkestirimi | s ∈ [orta] | s ∈ [çok düşük] ∪ [çok yüksek] | İnce/kaba arızalara genelleme |
| **E4** Hedef transferi | aile × hedef grubu A | aynı aile × hedef grubu B | Aynı arıza başka alt sistemde |
| **E5** Operasyonel kayma | \|β\| ∈ [0°,30°], standart takvim | \|β\| ∈ [50°,70°], yoğun takvim | Nominal dağılım kayması → yanlış alarm dayanıklılığı |
| **E6** Ablasyon | E2 ayarları | — | pencere L, latent boyut, bağlaşım kapalı sim, kanal alt kümeleri |

**E5 notu:** β yalnız LTAN ile taranır, epoch sabittir (akı değişmez → kayma yalnız geometri ve takvim).
|β| > β* ≈ 68° olan test koşuları hiç tutulma görmez (en uç kayma); sonuçlar tutulmalı/tutulmasız alt kümeler
için ayrıca raporlanır.

### Genelleme farkı tanımı

Bir yöntem `m`, metrik `M` (ana metrik: olay-tabanlı F1 @ sabit FAR; ikincil: AUPRC) için:

```
Gap_m      = M_m(ID-test) − M_m(OOD-test)
RelRob     = Gap_sup − Gap_unsup        (> 0 ⇒ denetimsiz daha dayanıklı)
NormGap_m  = Gap_m / M_m(ID-test)
```

**Zorluk kontrolü:** Denetimsiz model için ID/OOD ayrımı "görülmüş" anlamına gelmez (hiçbir arızayı
görmez); bu yüzden `Gap_unsup` saf **aile zorluğu farkını** ölçer. `RelRob`, bu zorluk farkını
çıkararak denetimli modelin **görmemekten** kaynaklanan kaybını izole eder. Bu, çalışmanın temel
metodolojik katkısıdır.

E2'de her katlama için ID-test = görülen ailelerin test koşuları, OOD-test = dışarıda bırakılan
ailenin test koşuları; her iki kümeye aynı sayıda nominal test koşusu eklenir (precision/FAR için).
