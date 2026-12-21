# Kampanya üreteci ve koşucusu (T22)

Kod: `python/satood/campaign/` (`plan.py`, `geometry.py`, `runner.py`), reçeteler `configs/campaign/*.yaml` ·
Simülatör tarafı: `tests/cpp/tools/` (`run_params.hh`, `preroll.hh`, `json_min.hh`), `sim/Modified_data/campaign_params.py`,
`sim/RUN_campaign/input.py` · Testler: `tests/python/test_campaign.py`, `tests/cpp/test_run_params.cc`,
`make run-campaign` · Gereksinimler: DS-01, DS-02, DS-04 · Kararlar: ADR-003, ADR-011.

## 1. Ne yapar

```
configs/campaign/full.yaml ──plan──▶ 3 000 × params.json ──koşucu──▶ raw/run_NNNNN/ ──T23──▶ data/satood-v1.0/
configs/faults.yaml ─────────┘         (saf Python, DS-01)   (N işçi, DS-02)   (ham koşu sözleşmesi)
```

- **Plan** (`make_plan`): reçeteden koşu listesini üretir. Her öğe o koşunun `params.json`'ıdır: tohum, yörünge,
  görev takvimi, arıza. Simülatörü çağırmaz; aynı reçete her makinede aynı listeyi verir.
- **Koşucu** (`run_campaign`): her koşu için ön koşu → başlangıç durumu → simülasyon → atomik yeniden adlandırma.
  Biten koşu atlanır, yarıda kalan yeniden koşulur.

```bash
make campaign RECIPE=small JOBS=8                                   # Trick (Docker); önce: make sim
make campaign RECIPE=small BACKEND=host JOBS=8                      # Trick'siz zamanlayıcı; önce: make test-cpp
make campaign RECIPE=full OUT=data/satood-v1.0 VERSION=1.0 JOBS=8   # partiler hâlinde dönüştür, hamı sil
uv run python -m satood.campaign plan   configs/campaign/full.yaml  # koşu sayıları ve plan özeti
uv run python -m satood.campaign status configs/campaign/full.yaml --raw raw/full
make run-campaign                                                   # duman testi: Trick ↔ Trick'siz, bit-aynı
```

## 2. Reçete

```yaml
name: full
seed: 27010000            # i. koşunun simülatör tohumu = seed + i
duration_s: 11400
preroll_orbits: 15
epoch: [2027, 1, 1, 0, 0, 0]
orbit: {altitude_m: 500000.0, inclination_deg: 97.4}
schedules:                # yörünge başına pencere sayısı ve süresi
  standard: {imaging_per_orbit: 1, imaging_s: 300, passes_per_orbit: 1, pass_s: 600}
  dense:    {imaging_per_orbit: 2, imaging_s: 300, passes_per_orbit: 2, pass_s: 600}
regimes:                  # splits.yaml E5 ile aynı aralıklar
  standard: {beta_abs_deg: [0, 30],  schedule: standard}
  shifted:  {beta_abs_deg: [50, 70], schedule: dense}
blocks:
  - {regime: standard, nominal: 300, faulty_per_family: 200}
  - {regime: shifted,  nominal: 60,  faulty_per_family: 20}
```

| Reçete | Koşu | Kullanım |
|---|---|---|
| `full` | 300 + 12 × 200 (standart) + 60 + 12 × 20 (kaymış) = **3 000** | v1.0 veri kümesi (T30) |
| `small` | 30 + 12 × 20 + 6 + 12 × 2 = 300, ayrı tohumlar | geliştirme (DS-04) |
| `smoke` | 14 (her aileden bir arıza + iki arızasız), 5 700 s, 2 yörünge ön koşu | `make run-campaign` |

Arıza aileleri, şiddet aralıkları, hedefler ve zamanlama reçetede **yoktur**: `configs/faults.yaml`'dan gelir (tek
kaynak). Reçete hash'i (`campaign.hash`) reçeteyi, `faults.yaml`'ın tamamını ve `PLANNER_VERSION`'ı kapsar: biri
değişirse farklı bir kampanyadır. Bilinmeyen ya da eksik anahtar hatadır.

**Kaymış rejimdeki 300 koşu** ARCHITECTURE'ın ilk boyut tahmininde (2 700) yoktu. E5 "nominal dağılım kayınca yanlış
alarm ne oluyor" sorusunu sorduğu için arızasız koşular şart; arızalı 240 koşu kayma altında yakalama oranını da
ölçmeye yarar. Sayılar öneridir; T32 (bölme motoru) ve T54 ile birlikte kesinleşir.

## 3. Örnekleme

Rastgelelik yalnız `numpy.random.Generator.random()` çekişlerinden türetilir (dağılım yöntemleri numpy sürümleri
arasında değişebilir, düz [0, 1) çekişi kararlıdır). Koşu başına akış `(seed, 0, koşu no)`, aile başına akış
`(seed, 1, blok, aile kodu)`.

### Yörünge

| Büyüklük | Örnekleme | Neden |
|---|---|---|
| \|β\| | rejim aralığında düzgün | E5 eğitim / test aralıkları |
| β'nın işareti | yarı yarıya; ulaşılamıyorsa çevrilir | bkz. aşağıda |
| LTAN | β'dan ters çözülür (ikiye bölme), 10⁻⁶ saate yuvarlanır | β yalnız LTAN ile taranır, epoch sabit (#52) |
| yörünge fazı (`arg_lat0_deg`) | [0°, 360°) düzgün | tutulma her koşuda aynı saniyelere düşmesin |

`beta_deg` (index'e giden, işaretsiz) yuvarlanmış LTAN'dan **yeniden hesaplanır**; `beta_signed_deg` işaretlisidir.

**β'nın ulaşılabilir aralığı asimetrik.** 2027-01-01'de güneşin dik açıklığı −23°; 97,4° eğimde LTAN 6 … 18 saat
tarandığında β −59,6° … +74,4° arasında kalır. \|β\| > 59,6° yalnız pozitif işarette vardır; kaymış rejimin üst
ucu (60° … 70°) bu yüzden hep aynı işarettedir. Epoch'u değiştirmek bunu düzeltirdi ama güneş akısını da ±%3,4
oynatırdı (#52'deki karar: epoch sabit).

**Faz gerçekten rastgele mi?** Pilot (small, 270 standart koşu): tutulmada geçen sürenin oranı koşunun altı eşit
diliminde 0,354 / 0,373 / 0,387 / 0,354 / 0,373 / 0,387 (analitik ortalama 0,37): koşu zamanı tutulmayı öngörmüyor.

### Görev takvimi

Varsayılan koşunun takvimi sabit saniyelerdeydi (500–800 s çekim, 3000–3600 s geçiş). Faz rastgele olunca sabit
saniye güneşli yaya denk gelmeyebilir; takvim bu yüzden **yörünge öğlesine** (uydunun güneşe en yakın olduğu nokta;
tutulma ortasının karşısı) göre kurulur:

```
            öğle                                  öğle + P
  ───────────┼───────────────────────────────────────┼────
   [ görüntüleme bölgesi ]      [   geçiş bölgesi   ]
     öğle ± 1200 s              öğle + 1550 … P − 1550 s
```

- Görüntüleme merkezleri öğleden en çok 1 200 s uzakta. β = 0'da güneşli yay ±1 765 s olduğundan pencere (150 s yarı
  süre + 90 s dönüş payı) her β'da güneşte kalır.
- Geçişler yörüngenin kalanında; görüntüleme ile hiç çakışmaz.
- Bölge, yörünge başına pencere sayısı kadar eşit dilime bölünür; her dilimde bir pencere. Merkezin dilim içindeki
  yeri **koşu başına** bir kez çekilir, üstüne her yörüngede ±60 s oynar.
- Pencereler tam saniyedir. t = 0'ı kesen pencere ikiye bölünür: ön koşu pencerenin içinde biter, koşu içinde başlar.

Yoğun takvim (kaymış rejim) hem çekimi hem geçişi ikiye katlar: veri bütçesi dengede kalır (yörünge başına
12 000 Mbit üretim = indirme), yük değişir.

### Arıza (arızalı koşuda tam bir tane, `fault_id = 0`)

| Alan | Kural |
|---|---|
| hedef, sensör ailesi | önce hedef grubu (ADCS / EPS / ısıl) eşit paylaşılır, sonra grubun kanalları; `faults.yaml: sensor_target_groups` (30 kanal). E4 her aile × grup çiftini ister |
| hedef, bileşen ailesi | `campaign_targets` (yoksa `targets`) eşit paylaşılır; `solar_degradation` yalnız −Y ve açılır dizi (T21b) |
| şiddet | aralık n dilime bölünür, her dilime bir koşu (tabakalı): E3'ün uç dilimleri boş kalmaz |
| şiddetin dağılımı | düzgün; `sampling: log` ailede (`rw_friction`, ×5 … ×50) log-düzgün |
| şiddetin işareti | `signed: true` ailelerde (`bias`, `drift`, `scale`) yarı yarıya ±; diğerlerinde + |
| `t_onset` | [1 200, süre − 3 000] aralığında tam saniye, düzgün |
| `t_end` | kalıcı (−1); süreli ailelerde (`stuck` 300–3 000 s, `heater_stuck_on` 1 800–8 000 s) `t_onset + süre`, koşudan taşarsa −1 |
| `profile` | yalnız bileşen ailelerinde; `[step, ramp]` ise yarı yarıya; rampa süresi `p[0]` ∈ `timing.ramp_s` (300–3 000 s) |
| `intermittent` olasılığı | `p[0]` ∈ [0,005; 0,05] log-düzgün |

Bu görevde `faults.yaml`'a eklenenler: `bias` ve `drift` için `signed: true` (FAULT_INJECTOR §2 "işareti kampanya
seçer" diyordu ama yalnız `scale` işaretliydi), `rw_friction` için `sampling: log`, `timing.ramp_s`. Üretilmiş
dosyalar değişmedi (`make codegen` bu alanları okumuyor).

`stuck` ve `heater_stuck_on` şiddet taşımaz (`severity = 0`): E3 şiddet bölmesi bu iki aileyi kapsamaz.
`intermittent` v1'de kalıcıdır (koşu sonuna kadar olasılıklı spike).

## 4. Başlangıç koşulları: ön koşu (ADR-011)

**Sorun** (INTEGRATION.md, T19 bulgusu). Modeller 20 °C ve SoC 0,80'den başlıyor; ısıl periyodik rejime ~10 yörüngede
varılıyor. İki yörüngelik bir koşu baştan sona geçiş rejimindeydi: iç düğümler tek yönde soğuyor, SoC doluyordu.
Arızalar ise yalnız t ≥ 1 200 s'de başlıyor. Bir dedektör "soğuk = koşunun sonu = arıza olabilir" kısa yolunu
öğrenebilir; ısıl arızaların imzası da bu eğilimin üstüne binerdi.

**Çözüm.** Her koşudan önce aynı uydu, aynı yörünge ve aynı tür takvimle **arızasız bir ön koşu** yapılır; ön koşu tam
koşunun başladığı yerde biter ve son durumu `params.json`'a `initial` olarak yazılır. Koşu o durumdan başlar.

```
   ön koşu: 15 yörünge + öğleden koşu başına kadar           koşu: 11 400 s
 ──┬──────────────────────────────────────────────────┬─┬─────────────────────────▶ t
  öğle (soğuk başlangıç: 20 °C, SoC 0,8)        t = 0 │ 600 s ısınma
                                                 initial ──▶ params.json
```

Aktarılan durum: yerleşmesi 600 s'lik ısınmadan uzun süren her şey.

| `initial` alanı | Modelde | Neden aktarılır |
|---|---|---|
| `temp_k[10]` | `thermal.p.temp0` | ısıl zaman sabiti yörüngeler mertebesinde |
| `soc` | `eps.p.soc0` | batarya dengede dolu çevrim yapıyor |
| `wheel_speed[3]` | `adcs_dyn.wheel_speed0` | biriken momentum |
| `q[4]`, `w[3]` | `adcs_dyn.q0`, `w0` | uydu güneşe (ya da nadire) dönük başlar; yönelim kazanımı tekrarlanmaz |
| `q_est[4]`, `gyro_bias_est[3]` | `adcs_fsw.q_est`, `bias_est`, `initialized` | aşağıda |

Aktarılmayanlar ısınma içinde yerleşir: bataryanın RC kutuplanması, dedektör sıcaklığı (τ = 120 s), ısıtıcı anahtarı,
mod ve zamanlayıcılar. İkisi bilerek sıfırlanır: coulomb sayacı gerçek SoC'den başlar (birikmiş sayaç hatası yok),
veri tamponu boş başlar.

**Kestirici durumu neden şart?** İlk denemede yalnız fiziksel durum aktarılıyordu. Tutulmada başlayan koşularda
(standart rejimde üçte biri) uçuş yazılımı güneşi görmeden yönelim çözemedi (TRIAD güneş vektörü ister), `adcs.att_err`
π'de kaldı ve 300 s sonra gemideki yönelim limiti uyduyu **arızasız koşuda SAFE'e** soktu. Kestiricinin yönelim ve
gyro sapması kestirimi de aktarılınca sorun kalkıyor (`Preroll.ARunThatStartsInEclipseNeedsTheEstimatorState`: aynı
koşu kestiricisiz 1 kez SAFE'e giriyor, kestiriciyle 0).

**Ön koşu neden öğlede başlıyor?** Ön koşunun kendisi soğuk başlar; tutulmada başlasaydı aynı nedenle SAFE'e girerdi.
Süresi bu yüzden "15 yörünge + öğleden koşu başına kadar geçen süre"dir (15–16 yörünge) ve ilk 600 saniyesinde
takvim penceresi yoktur.

**Faz hizası.** Ön koşu, koşunun başladığı enlem argümanında bitmelidir. J2 altında ortalama açısal hız başlangıç
noktasına bağlıdır (dairesel başlangıç bir anlık durumdur); iki-cisim geri sarması 15 yörüngede dereceler
mertebesinde şaşar. `preroll_arg_lat0` yörüngeyi tek başına (aynı yayıcı, aynı adım) ilerletip başlangıç fazını
sekant yöntemiyle çözer; artık hata < 10⁻⁹ derecedir.

**Sağlık ölçüleri** (`params.json: preroll_check`; koşucu ilk ikisini şart koşar):

| Alan | Anlam | Pilot (small, 300 koşu) |
|---|---|---|
| `safe_entries` | ön koşuda SAFE'e giriş; 0 olmalı, değilse koşu üretilmez | hepsinde 0 |
| `arg_lat_error_deg` | ön koşunun bittiği faz − koşunun başladığı faz; \|·\| < 0,01° olmalı | < 10⁻⁹ |
| `residual_k` | son yörüngenin düğüm sıcaklığı ortalaması − bir önceki yörüngeninki, en büyük düğüm; > 0,5 K ise uyarı | ortanca 0,05; en çok 0,61 (ikisi > 0,5, ikisi de kaymış rejimde) |
| `raan_error_deg` | ön koşunun bittiği düzlem − koşunun düzlemi (J2 düğüm kayması güneşi tam izlemiyor) | −0,12 … −0,13 |
| `soc_min`, `heater_on_fraction`, `data_dropped`, `mode_final` | bilgi | — |

`residual_k` anlık değerlerden değil yörünge ortalamalarından hesaplanır: termostat ve ±60 s oynayan pencereler
yörüngeden yörüngeye tam tekrarlamaz, bir periyot arayla alınan iki örnek yerleşmiş bir koşuda da kelvinlerce ayrışır.

**Ölçüldü** (`test_preroll_brings_the_run_to_the_periodic_regime`; pilot, 30 standart arızasız koşu): son yörüngenin
ortalaması − ilk yörüngenin ortalaması

| Kanal | Ön koşusuz | Ön koşuyla (ortalama ± std; en büyük) |
|---|---|---|
| `th.t_obc` | < −5 K | 0,00 ± 0,07; 0,28 K |
| `th.t_payload` | < −5 K | −0,02 ± 0,05; 0,11 K |
| `th.t_rw` | < −5 K | −0,02 ± 0,05; 0,12 K |
| `th.t_batt` | −12 K (INTEGRATION) | 0,17 ± 0,25; 0,90 K (termostat çevrimi) |
| `eps.batt_soc_est` | > +0,01 | 0,000 ± 0,001 |

**Maliyet:** ön koşu koşu başına 1,6 s (Trick'siz zamanlayıcı, ~55 000× gerçek zaman).

### Dengede nominal işletim farklı görünüyor (T30 / T31 için)

T16–T21'deki ölçümler 20 °C'den başlayan iki yörüngeye aittir. Periyodik rejimde:

| | Soğuk başlangıç (T19) | Dengede, standart | Dengede, kaymış |
|---|---|---|---|
| batarya sıcaklığı | 20 → 5 °C | 4,7 … 10,3 °C (termostat bandı) | 4,7 … 17,5 °C |
| ısıtıcı görev oranı | %7,3 | **%31 … %56** | %0 … %14 |
| SoC tahmini, en düşük | 0,80 | 0,91 … 0,93 | 0,95 … 1,00 |
| faydalı yük düğümü | 20 → 6 °C | −2,8 … 7,2 °C | 4,3 … 17,1 °C |
| OBC düğümü | 20 → 9 °C | 0,9 … 12,0 °C | 8,3 … 21,6 °C |

Isıtıcı dengede ana oyunculardan biri. T21'de ölçülen imzalar (özellikle `heater_stuck_on`, `battery_fade`,
`coating_degradation`) bu rejimde yeniden ölçülmeli; `sigma_ref` kalibrasyonu (ADR-005, T30) zaten nominal veri
kümesinden yapılacak. Pilotta arızasız 36 koşunun hiçbiri SAFE'e girmedi; arızalı 264 koşudan üçü girdi (`scale` × 2,
`stuck` × 1), ki bu arızanın etkisidir.

`satood.vv.sanity_checks` standart rejimdeki 30 arızasız koşunun hepsinde temiz. Kaymış rejimde iki kontrol
tasarımı gereği uymuyor: "geçiş sonunda tampon boş" (yoğun takvimde iki çekim arka arkaya gelebiliyor) ve
tutulmasız yörüngede "tutulmada panel akımı ≈ 0" (tutulma satırı yok).

## 5. Tek parametre yolu

`params.json` simülatörün iki biçimine de **doğrudan** verilir; arada çeviri yok:

| | Uygulayan | Çağrı |
|---|---|---|
| Trick | `sim/Modified_data/campaign_params.py` (`RUN_campaign/input.py` içinden) | `SATOOD_PARAMS=… SATOOD_OUT=… ./S_main_*.exe RUN_campaign/input.py -O …` |
| Trick'siz | `tests/cpp/tools/run_params.hh` | `satood_run --params params.json --out … --labels --events …` |

İki uygulayıcı aynı anahtarları okur ve birim dönüşümünü aynı sırayla yazar (`deg * pi / 180`). `make run-campaign`
duman reçetesinin 14 koşusunu Trick ile üretir, sonra her birini aynı dosyayla Trick'siz zamanlayıcıda koşturur:
50 kanal + 5 etiket her satırda **bit-aynı**, olay listeleri aynı olmalı. Bir uygulayıcıya eklenip ötekine eklenmeyen
anahtar burada çıkar (dokuz bilerek bozma denemesinden sekizi yakalandı; yakalanmayan, 97,4° için aynı biti veren
`deg / 180 * pi` yazımıydı).

### Simülatörün okuduğu anahtarlar

| Anahtar | Birim | Model değişkeni |
|---|---|---|
| `seed` | — | beş modelin kök tohumu (`Spacecraft::set_seed`) |
| `duration_s` | s, tam | koşu süresi; CSV `duration_s + 1` satır |
| `epoch_jd`, `ltan_hours` | gün, saat | `env.model.epoch_jd`, `ltan_hours` |
| `orbit.altitude_m`, `inclination_deg`, `arg_lat0_deg` | m, °, ° | `env.model.orbit.*` |
| `payload.imaging`, `payload.passes` | s, `[[başlangıç, bitiş), …]` | `payload.model.imaging_*`, `pass_*` (en çok 64) |
| `initial.*` | K, —, rad/s, … | §4'teki tablo |
| `faults[]` | `fault_id`, `family`, `target`, `t_onset`, `t_end`, `severity`, `profile`, `p` | `fi.inj.specs` |
| `preroll.duration_s`, `period_s`, `imaging`, `passes` | s | yalnız `--preroll` okur |

Bu bölümlerin **içinde** bilinmeyen anahtar hatadır (yanlış yazılmış bir parametre sessizce yok sayılmaz). Üst
düzeydeki diğer anahtarlar kayıttır, simülatör okumaz: `run_id`, `kind`, `regime`, `schedule`, `campaign`,
`beta_deg`, `beta_signed_deg`, `preroll_check`, `sim_commit`, `trick_version`, `image_digest`, `source`.

`satood_run --params`, `--seed` / `--duration` / `--fault` ile birlikte verilemez: koşuyu tek dosya belirler.

## 6. Koşucu

Bir koşunun adımları, hepsi `<ham>/.tmp_<run_id>/` içinde:

1. `params.json` = plan + sürüm bilgisi (`sim_commit`, `source`; Trick'te `trick_version`, `image_digest`).
2. Ön koşu → `initial.json`; sağlık denetimi (§4).
3. `params.json`'a `initial` ve `preroll_check` eklenir.
4. Simülasyon. Trick her koşuyu kendi dizinine yazar (`-O`): paralel koşular çakışmaz.
5. Satır sayısı ve `events.json` denetlenir, Trick'in yan dosyaları silinir, dizin `<ham>/<run_id>/` adına taşınır.

| Durum | Dosya sisteminde | Sonraki çağrıda |
|---|---|---|
| bitti | `run_NNNNN/` (tamamlanma işareti dizinin kendisi; ADR-003) | atlanır |
| yarıda kesildi | `.tmp_run_NNNNN/` | silinir, yeniden koşulur |
| hata | `.failed_run_NNNNN/` (`run.log` içinde) | silinir, yeniden koşulur |
| başka planın koşusu | `run_NNNNN/params.json` plandan farklı | **hata**: sessizce kabul edilmez |

Tek koşunun hatası kampanyayı durdurmaz; sonunda çıkış kodu 1 olur ve hatalar listelenir. Her koşu
`<ham>/campaign_log.jsonl`'a bir satır yazar (durum, süre, hata). Gizli dizinleri (`.tmp_*`, `.failed_*`) T23
dönüştürücüsü görmez. Ctrl-C kuyruktaki koşuları iptal eder; süren koşular biter ya da `.tmp_*` olarak kalır.

**Ham dizin** T23 sözleşmesidir (DATA_PIPELINE.md): `params.json`, `log_telemetry.csv` (Trick) ya da `telemetry.csv`
(Trick'siz), `events.json`, ek olarak `run.log`.

**Partili üretim** (`OUT=…`): 120 koşuluk partiler koşturulur → `convert_all` → veri kümesine giren koşunun ham
dizini silinir. Reddedilen koşunun ham dizini inceleme için kalır ve özet onu `rejected.json`'dan okuyup bildirir.
Sonunda index ve manifest yazılır. Ham CSV koşu başına 12,7 MB (Trick); 3 000 koşu ham hâlde ~38 GB tutardı, bu yolla
diskte en çok bir parti (~1,5 GB) durur.

**Arka uçlar**

| | `trick` (varsayılan) | `host` |
|---|---|---|
| Simülasyon | Docker imajında `S_main` | `build/cpp/satood_run` |
| Ön koşu | aynı imajda derlenen `sim/build/satood_run` | `build/cpp/satood_run` |
| Kullanım | **yayınlanan veri kümesi** | testler, CI, geliştirme |
| `source` | `trick` | `satood_run` |

Ön koşunun imajın içinde yapılması önemli: başlangıç durumu derleyiciye ve libm'e son bitte bağlıdır; imaj sabit
olduğu için `params.json` da her makinede aynı çıkar. Bu makinede yerel GCC derlemesi ile imaj aynı bitleri verdi
(run_00003, 11 400 satır), ama bu garanti değildir.

**Sürüm bilgisi.** `sim_commit` = `git rev-parse HEAD`; `sim/models`, `sim/S_define`, `sim/Modified_data`,
`sim/RUN_campaign`, `tests/cpp/tools` ya da `configs` altında commit edilmemiş değişiklik varsa `-dirty` eki alır ve
koşucu uyarır. Yayınlanacak veri kümesi temiz bir commit'ten üretilmelidir (T30).

### Ölçümler (bu makine, 12 çekirdek)

| | Trick (10 işçi) | Trick'siz (10 işçi) |
|---|---|---|
| koşu başına duvar süresi (ön koşu + koşu) | ortanca 6,8 s | ~3 s |
| hız | 1,3 koşu/s | 3,3 koşu/s |
| `full` (3 000 koşu) tahmini | **~40 dk** | ~15 dk |
| `small` (300 koşu), dönüştürme dahil | ~4 dk | 92 s (ölçüldü) |
| veri kümesi boyutu | 1,57 MB/koşu → `full` ≈ **4,7 GB** | aynı |

## 7. Testler

| Ne | Nerede |
|---|---|
| Plan deterministik; özeti sabitlenmiş (tuzak teli: kural, `faults.yaml` ya da numpy akışı değişirse kırılır) | `test_plan_is_deterministic_and_pinned` |
| Koşu sayıları, tekil tohumlar, E5 aralıkları `splits.yaml` ile aynı | `test_plan_has_the_runs_of_the_recipe`, `test_full_and_small_recipes_differ_only_in_size` |
| Şiddet aralığı, tabakalama, işaret, log örnekleme; hedef dengesi; zamanlama, profil | `test_fault_*` |
| Geometri simülatörün sabitleriyle ve **koşulan yörüngeyle** uyumlu (tutulma giriş / çıkışı ± 30 s) | `test_geometry_*`, `test_planned_geometry_matches_the_simulated_orbit` |
| Pencereler güneşte, çakışmasız, sınır içinde; ön koşu öğlede başlar | `test_schedule_*`, `test_a_window_that_crosses_*` |
| Ham dizin sözleşmesi; dönüştürücünün bütün denetimleri temiz | `test_runner_produces_the_raw_run_contract` |
| Koşu `initial`'dan başlar, takvimine uyar, arızasız koşuda SAFE yok | `test_runs_start_from_the_preroll_state_*` |
| Yeniden üretilebilirlik; işçi sayısından bağımsız (bayt-aynı) | `test_campaign_is_reproducible_*` |
| Devam, yarıda kesilme, hata, kesme, başka planın dizini, kırpılmış çıktı | `test_resume_*`, `test_a_failed_run_*`, `test_an_interrupt_*`, … |
| Partili dönüştürme, ret bildirimi | `test_batches_*`, `test_a_rejected_run_*` |
| Ön koşu dengeye getirir (15 yörünge; onsuz > 5 K kayma) | `test_preroll_brings_the_run_to_the_periodic_regime` |
| JSON okuyucu, `params.json` → `Spacecraft`, ön koşu faz hizası ve durum aktarımı | `tests/cpp/test_run_params.cc` (15 test) |
| Trick ↔ Trick'siz, aynı `params.json` | `make run-campaign` |

Bilerek bozma (mutasyon) denemeleri: plan 23/23, koşucu 19/19, Trick uygulayıcısı 8/9 (yukarıdaki eşdeğer yazım).
İlk turda kaçan üç bozma için test eklendi ya da düzeltildi (fazın rastgeleliği, ön koşu sağlık denetiminin
çağrılması, eksik `events.json`).

## 8. Sınırlar ve açık konular

- **Koşu başına tek arıza** (v1). Çoklu arıza enjektörde var (FI-08), plan üretmiyor.
- **E5 koşu sayıları** (60 + 240) öneri; T32 / T54 ile kesinleşir.
- **`raan_error_deg` ≈ −0,12°:** ön koşunun bittiği yörünge düzlemi koşununkinden bu kadar ayrı (500 km / 97,4° tam
  güneş-eşzamanlı değil). β'ya etkisi < 0,12°; ısıl durumda ölçülemez. Düzeltmek için ön koşunun RAAN'ı da
  çözülebilir; gerek görülmedi.
- **Coulomb sayacı ve tampon sıfırdan başlar** (§4): birikmiş sayaç hatası ve dolu tampon dengesi veri kümesinde yok.
- **Planın geometrisi simülatörünkinin kopyası** (`geometry.py`): plan saf Python kalsın diye. Ayrışmayı
  `test_planned_geometry_matches_the_simulated_orbit` yakalar; periyot iki-cisimdir (J2 ile iki yörüngede < 20 s
  fark, pencere payları yüzlerce saniye).
- **`vv.sanity_checks` kaymış rejim için yazılmadı** (§4 sonu): T30'da rejime göre uyarlanmalı.
- **Kaymış rejimde `residual_k`** iki koşuda 0,5 K'i aşıyor (en çok 0,61): tutulmasıza yakın yörüngede ısıl rejim
  daha yavaş oturuyor. `preroll_orbits` 20'ye çıkarılabilir; T30 pilotunda karar verilecek.
