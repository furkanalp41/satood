# Arıza enjektörü (T20)

Kod: `sim/models/faults/` (`FaultSpec.hh`, `FaultInjector.hh/.cpp`), testler `tests/cpp/test_fault_injector.cc`,
Trick karşılaştırması `make run-fault` (`sim/RUN_fault`, `scripts/sim_fault_check.py`).
Gereksinimler: FI-01, FI-03, FI-04, FI-05, FI-06, FI-07; FI-02'nin kanca eşlemesi (imza testleri T21a/T21b);
FI-08 (çoklu arıza) veri modeli düzeyinde.

## 1. Ne yapar, ne zaman koşar

Enjektör, koşunun girdisi olan arıza listesini (`FaultSpec`) üç noktada uygular:

```
P10 çevre → P20 BİLEŞEN ARIZALARI → P30 dinamik (ADCS → EPS → ısıl) → P40 sensörler
          → P50 SENSÖR ARIZALARI → P60–P62 uçuş yazılımı → P70 faydalı yük → P80 telemetri + ETİKET
```

- **P20, 1 Hz:** `ComponentFaults` kancalarını yazar (panel verimi, batarya, teker sürtünmesi, …). Modeller bu
  kancaları o saniyenin entegrasyonunda (P30) okur.
- **P50, 10 Hz:** sensörlerin az önce yazdığı ölçümü (`MeasurementFrame`) yerinde bozar. Uçuş yazılımı (P60+)
  ve telemetri (P80) **bozulmuş** değeri görür. FI-04 budur: arıza kestirime, mod yöneticisine ve coulomb sayacına
  girer, oradan da gerçek uyduya yayılır (yanlış yönelim, SAFE'e geçiş, kapanan faydalı yük).
- **P80, 1 Hz:** telemetri satırının kök-neden etiketini yazar. Etiket, satırla **aynı ana** aittir.

Aynı çağrılar aynı sırayla iki yerde bulunur: `sim/S_define` (`FaultsSimObject fi`) ve Trick'siz zamanlayıcı
`Spacecraft` (`sc.injector`). `make run-fault` ikisinin arıza altında da bit-aynı kaldığını denetler.

## 2. Veri modeli

| Alan | Anlam |
|---|---|
| `id` | Koşu içinde benzersiz kimlik. Etikette raporlanır ve arızanın rastgele alt akışını seçer. |
| `family` | `FaultFamily` (`configs/faults.yaml`; `FF_BIAS` … `FF_COATING_DEGRADATION`). |
| `target` | Sensör ailelerinde `ChannelId` (0 … 49), bileşen ailelerinde `ComponentId` (**100'den başlar**). `fault_target` etiketi böylece tek başına hedefi tanımlar. |
| `t_onset`, `t_end` | Etkin aralık **yarı açık**: `t_onset ≤ t < t_end` (faydalı yük pencereleriyle aynı kural). `t_end < 0`: koşu sonuna kadar. |
| `severity` | İşaretli şiddet; birimi aileye göre (aşağıdaki tablolar). İşareti kampanya seçer; E3 bölmeleri `|s|` kullanır. |
| `profile` | Yalnız bileşen aileleri: `FP_STEP` ya da `FP_RAMP`. |
| `p[4]` | Aile parametreleri: `intermittent` için `p[0]` = saniye başına olasılık; `FP_RAMP` için `p[0]` = rampa süresi (s). |

Tablo 8 kayıt alır (`FAULT_MAX_SPECS`). v1 veri kümesi koşu başına **tek** arıza kullanır; enjektör hepsini
uygular (FI-08). `ComponentId` ve ad tabloları `configs/faults.yaml`'dan üretilir (`make codegen`).

**Doğrulama.** `init()` her kaydı denetler: bilinen aile, aileye uygun hedef, boş olmayan aralık, sonlu
şiddet, `0 ≤ p ≤ 1`, rampa süresi > 0, fiziksel sınırlar (ör. batarya kaybı < 1), yinelenmeyen kimlik. Reddedilen
kayıt **hiç uygulanmaz ve etiketlenmez**; `n_rejected` sayar. Sessizce atlanan bir kayıt, kampanyanın arızalı
sandığı bir koşunun yerine arızasız bir koşu demek olurdu; bu yüzden Trick koşusu başlangıçta hata koduyla durur
(`S_define`: `FaultsSimObject.start`; `sim/RUN_fault_invalid` bunu dener), `satood_run` 2 ile çıkar.

## 3. Sensör aileleri (P50)

`y`: sensörün o karede yazdığı değer, `σ`: kanalın `sigma_ref`'i (ADR-005, FI-06), `t₀`: başlangıç.

| Aile | Uygulanan | Şiddetin birimi | Not |
|---|---|---|---|
| `bias` | `y + s·σ` | σ | adım |
| `drift` | `y + s·σ·(t − t₀)/600` | σ / 600 s | t₀'da sıfırdan başlar, sınırsız büyür |
| `stuck` | `y(t₀)` | — (süre) | başlangıç karesindeki okuma tutulur; bitince bırakılır |
| `noise` | `y + s·σ·N(0,1)` | σ | sensörün her yazışında bağımsız çekiş |
| `scale` | `y + s·(y − y_ref)` | oran | `y_ref` kalibrasyon noktası: 0; °C kanallarında 25 °C |
| `intermittent` | isabet eden saniyede `y ± s·σ` | σ, `p[0]` | her saniye `p[0]` olasılıkla; işaret rastgele |

**Hedef olabilen kanallar: 38.** `kind: sensor` olan 39 kanaldan `pl.detector_temp` hariç: onu faydalı yük P70'te,
arıza fazından *sonra* yazar; P50'deki bir değişiklik üzerine yazılırdı.

### Neden "eklenen fark"? (FI-07)

Her aile `y += Δ` biçiminde yazılır ve `Δ = 0` ise ölçüme dokunulmaz. Şiddet 0 iken sonuç yalnız yaklaşık değil,
**bit düzeyinde** `y`'dir. İki tuzak bu yüzden kapalı:

- `y + 0.0`, `y = −0.0` iken `+0.0` verir (işaret biti değişir).
- Kazancı `(1 + s)(y − y_ref) + y_ref` diye yazmak `s = 0` için bile kayan noktada `y`'yi geri vermez.

### 10 Hz ve 1 Hz kanallar

ADCS sensör kanalları (gyro, manyetometre, güneş sensörü, teker takometresi ve akımı: 15 kanal) her 0,1 s karede,
EPS ve ısıl sensör kanalları (23 kanal) saniyede bir yazılır. Enjektör 10 Hz koşar; bir kanalı **yalnız sensörünün
onu yeni yazdığı karede** değiştirir. Yoksa 1 Hz kanaldaki bias, sensörün bıraktığı değerin üzerine on kez
eklenirdi. Hangi kanalın hızlı olduğu `FaultInjector::fast_channel()` ile tanımlıdır ve bir test bunu çalışan
modellere karşı sınar (`FastChannelsAreExactlyTheOnesTheirSensorRewritesEveryFrame`).

`intermittent` kararı **saniye başında bir kez** verilir ve o saniyenin on karesinde aynı kalır: uçuş yazılımının
gördüğü ile 1 Hz telemetrinin kaydettiği aynı bozuk saniyedir. Kare başına karar verilseydi telemetriye yalnız
tam saniyeye denk gelen isabetler düşer, uçuş yazılımı ise kayıtta görünmeyen spike'lar görürdü.

### Kararlar (Furkan, 2026-11-17)

1. **`scale` kalibrasyon noktasına göre.** ARCHITECTURE ilk halinde "ortalamaya göre" diyordu ama ortalama
   tanımsızdı; mock koşunun kendi ortalamasını kullanıyordu, ki gerçek zamanlı bir enjektör bunu bilemez.
   Kalibrasyon noktası kazanç hatasının fiziksel karşılığıdır: sıfırda doğru okuyan, uzaklaştıkça yanılan sensör.
   °C'de sıfır keyfî olduğu için sıcaklık kanalları 25 °C'ye göre ölçeklenir (`faults.yaml:
   scale_reference_by_unit`).
2. **`intermittent` yalnız spike.** Dropout v2 adayı. Aile kendi içinde türdeş kalır.
3. **Bileşen eşlemeleri bu görevde** (§4); imza testleri T21a/T21b'de.

### Hangi sensör arızası yayılır?

Uçuş yazılımının okuduğu kanaldaki arıza kapalı çevrimle yayılır; okumadığı kanaldaki arıza o kanalda kalır.

| Uçuş yazılımı | Okuduğu ölçüm | Yayılma yolu |
|---|---|---|
| ADCS kestirim + kontrol (P62) | gyro, manyetometre, güneş sensörü, teker hızı | yanlış yönelim → panel akımları, sıcaklıklar, yükler |
| Coulomb sayacı (P60) | `eps.batt_current` | `eps.batt_soc_est` → mod yöneticisi |
| Mod yöneticisi (P61) | SoC tahmini, bus gerilimi, batarya ve OBC sıcaklığı, gyro, yönelim hatası | SAFE → faydalı yük kapalı, ısıtıcı eşikleri |

Panel akımları, diğer yüz sıcaklıkları, yük akımları yalnız telemetridir: bunlardaki arıza tek kanalda görünür
(`AFaultOnATelemetryOnlySensorStaysInItsChannel`). Veri kümesinde iki tür de bulunur; `affected_channels`
analizi (T31) hangisinin hangisi olduğunu veriden çıkarır.

Ölçülen büyüklükler (tohum 1, 2, 3, 7 ve 13'te ölçüldü, beşinde de aynı mertebe; testlerdeki eşikler
tohum 1 … 20'de geçiyor):

| Arıza | Etki |
|---|---|
| gyro X bias 10σ (2·10⁻³ rad/s), 1000–1600 s | başlangıçta (güneşte) gerçek yönelim hatası bir dakikada ≈ +2,5°, dört dakikada yeniden < 0,5° (kestirici sapmayı öğrenir); arıza tutulmada bitince hata beş dakikada ≈ +10°'ye çıkar; teker hızı ≥ 15 rad/s, 50 kanalın 40'ı değişir |
| batarya akımı drift 4σ/600 s, 2200 s | SoC tahmini gerçekten `s·σ·T²/(2·600·C)` = %0,86 ayrılır (%1 içinde tutuyor); **gerçek SoC bit-aynı** |
| batarya termistörü bias +50 °C | okuma 45 °C sınırını geçer; 60 s sonra SAFE, faydalı yük kapanır; gerçek batarya < 30 °C |

**Gyro bias neden bitince daha çok iz bırakıyor?** Kestirici gyro sapmasını yalnız güneş sensörü geçerliyken
öğrenir (ADCS_FSW). Arıza güneşte başlayınca sapma bir iki dakikada öğrenilir ve yönelim düzelir. Aynı arıza
tutulmada biterse öğrenilmiş düzeltme artık yanlıştır ve güneş görünene kadar geri alınamaz; yönelim o süre boyunca
kayar. Kapalı çevrim, kalıcı bir sensör arızasını telemetride geçici bir ize çevirebildiği gibi, arızanın *bitişini*
de ayrı bir olaya çevirebilir. Tespit gecikmesi ve olay sınırları yorumlanırken (T31, T45) bu hesaba katılmalı.

## 4. Bileşen aileleri (P20)

Kancalar her saniye **baştan yazılır** (nötr, sonra etkin arızalar): arıza bitince geride bir şey kalmaz.
`f(t)`: profil kesri, `FP_STEP` için 1, `FP_RAMP` için `(t − t₀)/p[0]` (0 … 1, sonra sabit).

| Aile | Hedef (`ComponentId`) | Kanca | Şiddet |
|---|---|---|---|
| C1 `solar_degradation` | `CT_PANEL_PX/PY/MY/DEP` | `panel_eta_mult ×= 1 − s·f` | kayıp oranı, 0 … 1 |
| C2 `battery_fade` | `CT_BATTERY` | `batt_capacity_mult ×= 1 − s·f`, `batt_rint_mult ×= 1 + k·s·f` | kayıp oranı, < 1 |
| C3 `rw_friction` | `CT_RW1/2/3` | `rw_friction_mult ×= 1 + (s − 1)·f` | **çarpan** (nötr değeri 1) |
| C4 `heater_stuck_on` | `CT_BATT_HEATER` | `heater_stuck_on = 1` | — (süre) |
| C5 `payload_latchup` | `CT_PAYLOAD` | `payload_extra_current += s·f` | A |
| C6 `coating_degradation` | `CT_FACE_PX … MZ` | `face_alpha_darkening = 1 − (1 − d)(1 − s·f)` | kalan soğurma payının kaybı, s ∈ [0, 1] (T21b; eski `α·(1 + s)` +Z'de doyuyordu) |

- Aynı bileşende iki arıza **birleşir** (çarpanlar çarpılır, akımlar toplanır).
- **C2'de `k = 2`** (`battery_rint_per_fade`): iç direnç, kapasite kaybının iki katı oranında artar. Bu bir
  **tasarım seçimidir**, ölçüme dayanmıyor; T21b gözden geçirecek.
- **C3'te nötr şiddet 1'dir**, 0 değil: şiddet çarpanın kendisidir (`faults.yaml`: ×5 … ×50). FI-07 bu aile için
  "şiddet 1 ⇒ nominal" diye okunur.
- t = 0'da etkin bir bileşen arızasını modellerin başlangıç hesabı (ısılın P4 termostat kararı) da görür:
  enjektör P1'de başlatılır ve t = 0 kancalarını hemen yazar.

## 5. Rastgelelik

Enjektör yalnız `Stream::Faults` akışını kullanır ve her arıza kendi **alt akışını** kök tohum + `id`'den türetir.
Sonuç:

- Arıza eklemek hiçbir modelin gürültü çekişini değiştirmez → başlangıçtan önceki satırlar arızasız koşuyla
  bit-aynıdır (aynı tohumlu karşı-olgusal karşılaştırmanın koşulu).
- İkinci bir arıza eklemek birincinin çekişlerini değiştirmez.
- `intermittent` her saniye iki sayı çeker (isabet, işaret); isabet dizisi genliğe bağlı değildir.

## 6. Etiket ve olay listesi (FI-05)

Telemetri satırındaki beş sütun (şema değişmedi): `fault_active`, `fault_id`, `fault_family`, `fault_target`,
`fault_severity`. Arıza etkin değilken `0, −1, 0, −1, 0`. Etiket **bildirilen kök nedendir**: şiddeti 0 olan
arıza da etiketlenir; `intermittent` aralığının tamamı etiketlidir, yalnız isabet eden saniyeler değil.
Aynı anda birden çok arıza etkinse satır **en erken başlayanı** gösterir; tamamı olay listesindedir.
`t_since_onset` sütunu yoktur: olay listesinden türetilir. Rampa profilli bir arızada da etiketteki şiddet
**tam şiddettir**; o andaki etkin düzey `s·f(t)` etikette yer almaz (olay listesindeki `profile` ve `p[0]` ile
yeniden hesaplanır).

Koşu sonunda `events.json` (Trick'te "shutdown" job'ı, `satood_run`'da `--events`):

```json
[
  {"fault_id": 0, "family": "bias", "family_code": 1, "target": "adcs.gyro_x", "target_id": 0,
   "t_onset": 1500, "t_end": 2100, "severity": 6, "profile": "step", "p": [0, 0, 0, 0]}
]
```

`t_end` koşu sonuna kırpılır (ucu açık ya da koşudan uzun arızalarda). Koşu bittikten sonra başlayacak bir
arıza hiç etkin olmadığı için listeye girmez; etiketlerle tutarlıdır (#77 incelemesi). Anahtarlar mock üretecinin
(`satood.mock`) olay kayıtlarıyla aynıdır; `family_code`, `target_id`, `profile`, `p` ektir.

**Son satır.** Simülatör `t = 0 … duration_s` yazar (`duration_s + 1` satır) ve ucu açık bir arıza son satırda
(`t = duration_s`) hâlâ etkindir; olay listesindeki kırpılmış `t_end = duration_s` ise yarı açık aralıkta o satırı
dışlar. Veri kümesi `t ∈ [0, duration_s)` olduğu için dönüştürücü (T23) bu satırı telemetriden ve etiketlerden birlikte
atar; simülatör değişmez (#89 incelemesi).

## 7. Kullanım

**Trick girdi dosyası** (`sim/RUN_fault/input.py` örnek):

```python
FAULT_SPECS = [{"family": "bias", "target": "adcs.gyro_x", "t_onset": 1500, "t_end": 2100, "severity": 6}]
exec(open("Modified_data/fault_specs.py", encoding="utf-8").read())
fi.inj.events_path = "RUN_fault/events.json"
```

**Trick'siz koşu:**

```bash
build/cpp/satood_run --out run.csv --labels --events events.json \
    --fault bias,adcs.gyro_x,1500,2100,6 --fault solar_degradation,panel_dep,6000,-1,0.4,ramp,600
```

**Testlerde:** `Spacecraft sc; sc.injector.add(spec); sc.init();` (`sc.injector.n_rejected` sıfır olmalı).
`Spacecraft`'taki eski `component_fault_hook` / `sensor_fault_hook` test kancaları duruyor ve enjektörden *sonra*
çağrılıyor; bileşen kancası artık her çağrıda alanlarını yeniden yazmalı (enjektör yapıyı her saniye sıfırlar).

## 8. Doğrulama

| Gereksinim | Testler (`FaultInjector.*`, `FaultInjectorSystem.*`) |
|---|---|
| FI-01, FI-06 altı aile, σ ölçeği | `Bias…`, `Drift…`, `Stuck…`, `Noise…`, `Scale…`, `Intermittent…` (elle hesaplanan değerler, istatistikler) |
| FI-03 zamanlama, profil | yarı açık aralığın iki ucu, `NegativeEndTime…`, `RampProfile…` |
| FI-04 FSW'den önce | `GyroBias…`, `BatteryCurrentDrift…`, `ThermistorBias…`; karşıtı `AFaultOnATelemetryOnlySensor…` |
| FI-05 etiket, olay listesi | `Label…`, `WithSeveralActiveFaults…`, `EventList…`, `EverySensorFamilyStartsInTheOnsetRow…` |
| FI-07 yan etkisizlik | `ZeroSeverityKeepsEveryBit…` (örnek düzeyi), `NeutralSeverityLeavesTwoOrbitsBitIdentical` (10 aile, 2 yörünge, 50 kanal), `AFaultOutsideTheRun…` |
| Determinizm (§4.5) | `DrawsDependOnTheSeedAndTheFaultIdOnly`, `SameSeedSameFaults…`, `ASecondFaultDoesNotChange…` |
| Doğrulama, FI-02 eşlemesi | `InvalidSpecs…`, `ComponentSpecs…`, `ComponentFamiliesWriteTheirHooks`, `TwoFaultsOnTheSameComponent…` |

Bit-aynılık `memcmp` ile sınanır (`==`, `−0.0` ile `+0.0`'ı ayırmaz).

**Mutasyon denetimi** (VV.md kalıbı; kod geçici bozulur, commit edilmez): 22 mutasyonun 22'si en az bir testi
kırıyor.

| Koparılan | Kıran test (ilki) |
|---|---|
| bias σ'sız · drift zamandan bağımsız · stuck tutmuyor · noise sabit | ailenin birim testi + bir sistem testi |
| scale kalibrasyon noktasını yok sayıyor | `ScaleIsAGainErrorAboutTheCalibrationPoint` |
| intermittent her karede yeniden çekiyor | `IntermittentCorruptsWholeSecondsWithProbabilityP` |
| 1 Hz kanal her karede bozuluyor | `AOneHertzChannelIsModifiedOnlyInTheFrameItsSensorWroteIt` |
| hızlı kanal kümesi dar | `FastChannelsAreExactlyTheOnesTheirSensorRewritesEveryFrame` |
| aralık sonu kapalı · başlangıç açık | 6 ve 10 test |
| etiket en geç başlayanı seçiyor · nötre dönmüyor · 1 s gecikmeli | `WithSeveralActiveFaults…`, `Label…`, `EverySensorFamilyStartsInTheOnsetRow…` |
| sıfır fark da ekleniyor | `ZeroSeverityKeepsEveryBitOfTheMeasurement` |
| alt akış kimlikten bağımsız | `DrawsDependOnTheSeedAndTheFaultIdOnly` |
| kancalar sıfırlanmıyor · rampa yok sayılıyor · P20'de uygulanmıyor | `ComponentFamiliesWriteTheirHooks`, `RampProfile…`, `AComponentFaultFromTheInjector…` |
| sensör olmayan kanal kabul ediliyor · geçersiz kayıt uygulanıyor | `InvalidSpecsAreRejectedAndNeverApplied` |
| **sensör arızası FSW'den sonra uygulanıyor (FI-04)** | üç kapalı çevrim testi |
| olay listesinde bitiş kırpılmıyor | `EventListNamesEveryValidFaultAndClipsTheEndToTheRun` |

**Tohum sağlamlığı:** büyüklük sınayan üç kapalı çevrim testi 1 … 20 tohumlarında geçiyor
(`SATOOD_TEST_SEEDS=20 build/cpp/model_tests --gtest_filter='FaultInjectorSystem.*'`).

**Trick ↔ `Spacecraft`** (`make run-fault`, Docker): `sim/RUN_fault` sekiz arızayı tek koşuda uygular (altı sensör
ailesi + panel bozulması rampası + teker sürtünmesi, aralıklar üst üste). Sonuç: 50 kanal + 5 etiket sütunu
11 401 satırın hepsinde **bit-aynı**; iki `events.json` bayt düzeyinde aynı; ilk arızadan önceki satırlar
arızasız koşuyla bit-aynı; başlangıç satırında yalnız hedef kanal farklı. `make run-nominal` değişmedi.

## 9. Sınırlamalar ve bilinenler

- **SoC tahmini 1'de doyar.** Coulomb sayacı `[0, 1]`'e kırpılır; batarya doluyken pozitif yöndeki akım sapması
  tahmini 1'e yapıştırır ve hatanın bir kısmını gizler (drift testi bu yüzden deşarj dönemine bakar). Arıza
  imzalarını yorumlarken bilinmeli (T31).
- `stuck` ve `heater_stuck_on` şiddet taşımaz; FI-07 bunlar için "aralık koşunun dışındaysa" biçiminde sınanır.
- Etiket tek arıza gösterir; çoklu arızalı koşularda tam bilgi olay listesindedir.
- Olay listesi **bildirilen** aralıklardır; `intermittent`'in hangi saniyelerde isabet ettiği kayda geçmez
  (tohumdan yeniden üretilebilir).
- Zaman çözünürlüğü: sensör arızaları 0,1 s karede, bileşen arızaları ve etiket 1 s'de. Kampanya tam saniye
  kullanır.
- Web sayfasındaki tanıtım enjektörü (`web/src/satood_wasm.cc`) hâlâ kendi küçük uygulamasını kullanıyor;
  `FaultInjector`'a geçirilmesi ayrı bir iş.
- Şiddet aralıkları (`faults.yaml`) burada zorlanmaz: enjektör yalnız fiziksel sınırları denetler, aralıkları
  kampanya üreteci (T22) uygular.
