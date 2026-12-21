# Bağlaşım entegrasyonu (T19)

Kod: `sim/S_define` (Trick), `sim/models/system/` (`Spacecraft`, Trick'siz zamanlayıcı) · Testler:
`tests/cpp/test_system.cc`, `scripts/sim_smoke_check.py` · Gereksinimler: SIM-01, SIM-12, SIM-13, SIM-14
(SIM-11 bağlaşım matrisi T1A'da).

## Ne bağlandı

Bütün alt sistemler artık tek koşuda birlikte çalışıyor: çevre → ADCS → EPS → ısıl → sensörler → mod yöneticisi →
ADCS kontrol → faydalı yük → telemetri. 50 kanalın hepsi gerçek model çıktısı taşıyor.

| Faz | Job | Hız | Not |
|---|---|---|---|
| P10 | `env.model.step` | 1 Hz, t = 1'den | yörünge [t − 1, t], güneş, tutulma, manyetik alan |
| P20 | (T20) bileşen arızaları | 1 Hz, t = 0'dan | `ComponentFaults` |
| P30 | `adcs.dyn.step` → `eps.model.step` → `thermal.model.step` | 10 / 1 / 1 Hz | sıra sim object tanım sırasıyla sabit (INTERFACES §3) |
| P40 | `adcs.sensors.measure`, `eps.model.measure`, `thermal.model.measure` | 10 / 1 / 1 Hz, t = 0'dan | `MeasurementFrame` |
| P50 | (T20) sensör arızaları | 10 Hz | ölçümler üzerinde, FSW'den önce |
| P60 | `eps.model.count` | 1 Hz | coulomb sayacı: ölçülen akımdan SoC tahmini |
| P61 | `fsw.mode.step` | 1 Hz | mod yöneticisi (T18) → `ModeCommand`, `fsw.mode` |
| P62 | `adcs.fsw.step` | 10 Hz | kestirim + kontrol; yeni modu aynı t'de görür |
| P70 | `payload.model.step` | 1 Hz | takvim, tampon, verici; `exec_get_sim_time()` ile zaman |
| P80 | `tlm.bus.pack` | 1 Hz | telemetri çerçevesi → DRAscii |

**Başlatma sırası** açıkça fazlanmıştır (P1…P7): mod yöneticisi (t = 0 komutu, ısıtıcı eşikleri) → çevre → ADCS →
ısıl (t = 0 termostat kararı) → faydalı yük (P5: t = 0 bekleme gücü talebi) → EPS (P6: t = 0 çalışma noktası; ısıl
durumu, ısıtıcı ve faydalı yük talebini okur) → telemetri. (T1A: faydalı yük eskiden EPS'ten sonra başlatılıyordu ve
t = 0 satırında `pl.state` = STANDBY iken `eps.payload_current` = 0 çıkıyordu.) ADCS, EPS başlatılmadan önce varsayılan 7,4 V bus ile ilk güç talebini hesaplar; ilk EPS adımında
gerçek gerilime geçer.

## Trick'siz zamanlayıcı: `Spacecraft`

`sim/models/system/Spacecraft` aynı modelleri, aynı sinyalleri ve **aynı job tablosunu** Trick olmadan çalıştırır.
Üç işe yarar:

1. **Host testleri.** Bağlaşım testleri Docker gerektirmeden, CI'da ve macOS'ta koşar (T1A bunun üstüne kurulur).
2. **Referans.** `make run-nominal`, Trick koşusundan sonra aynı imajda `satood_run`'ı derleyip koşturur;
   duman testi iki telemetriyi 50 kanalın tamamında karşılaştırır.
3. **Web sürümü.** WebAssembly'ye derlenen çekirdek budur (`web/`, ayrı PR).

Arıza enjektörü (T20) `Spacecraft::injector` olarak aynı fazlarda koşar (P20 bileşen, P50 sensör, P80 etiket);
`make run-fault` Trick ile `Spacecraft`'ı sekiz arıza altında karşılaştırır ([FAULT_INJECTOR](FAULT_INJECTOR.md)).
Eski iki kanca (`component_fault_hook`, `sensor_fault_hook`) test kancası olarak duruyor; enjektörden sonra
çağrılırlar.

> **İki tablo birlikte değişir.** `S_define`'a bir job eklenir, taşınır ya da fazı değişirse `Spacecraft.cpp` de
> değişmelidir. Unutulursa `make run-nominal` kırılır: iki job'un sırasını bilerek değiştirdiğimde duman testi
> "S_define ile Spacecraft zamanlayıcısı ayrıştı" diye durdu (en büyük fark `adcs.rw2_speed`, t = 802 s).

**P50 kancası için uyarı (T20'ye girdi):** ADCS sensör kanalları her 0,1 s'de yeniden yazılır; EPS ve ısıl sensör
kanalları yalnız 1 Hz çerçevelerde. Eklemeli bir arıza, kanal yeniden yazılmadan her çerçevede uygulanırsa
birikir. Enjektör her kanalı o kanalın sensör hızında bozmalı (kanca `slow_frame` bayrağını bu yüzden verir).

## Doğrulama

| Ölçüt | Sonuç |
|---|---|
| **Trick ↔ Spacecraft** (aynı imaj) | 50 kanal × 11 401 satır **bit-aynı** |
| **SIM-13** determinizm | iki Trick koşusu bayt-aynı (`log_telemetry.csv`, `log_system.csv`); host'ta aynı tohum bit-aynı, farklı tohum farklı |
| **SIM-14** hız | Trick: 11 400 s benzetim 1,6 s'de (≈ 7000× gerçek zaman; gereksinim 200×). Host zamanlayıcı ≈ 32 000× |
| Mod zaman çizelgesi | IMAGING pencereden 90 s önce başlar, pencere bitince güneşe dönülür; SAFE yok |
| Çekim | tam pencere boyunca (2 × 300 s), güneşte, yönelim hatası < 1° |
| Dönüş payı | pay olmadan çekim pencere açıldıktan > 20 s sonra başlıyor; payla tam pencere başında |
| Veri | üretilen 12 000 Mbit = indirilen; düşen 0 |
| Görüntüleme → güç | açılır dizi gücü 14,8 W → 5,2 W; batarya şarj akımı +1,35 A → +0,06 A |
| Düşük batarya | SoC₀ = 0,27 → 5 s sonra SAFE; faydalı yük ve verici kapalı; SoC tahmini > 0,60 + 300 s sonra çıkış |
| Sensör arızası → mod | `th.t_batt` 60 °C'de takılı → 60 s sonra SAFE; faydalı yük kapanır, downlink geçişi kaçar; batarya aslında sağlıklı |
| FI-07 (sistem) | boş arıza kancaları tek biti değiştirmez |
| Kanal aralıkları | ısınma sonrası her kanal `channels.yaml` aralığında (5 σ_ref pay) ve hiçbiri sabit değil |

Nominal koşu (Trick, tohum 1): SoC 0,80 → 0,99; batarya ısıtıcısı görev oranı %7,3; SIM-04 69 s; güneşte yönelim
hatası medyan 0,29°, p99 0,62°.

**Kanal aralığı güncellemeleri** (nominal zarf artık dönüşleri de içeriyor): `adcs.gyro_*` ±0,05 → ±0,1 rad/s
(görüntüleme dönüşlerinde 0,062 rad/s), `adcs.rw*_speed` ±630 → ±640 rad/s (doygunluk + takometre gürültüsü),
`eps.bus_voltage` / `eps.batt_voltage` üst sınırı 8,4 → 8,5 V (şarj sınırı + ölçüm gürültüsü). Kanal sırası
değişmedi. Mock üreteci genliği aralıktan türettiği için `test_classic.py`'deki mock arıza şiddeti aynı oranda
güncellendi (200 → 400 σ_ref; "bias ≈ 4 nominal std" niyeti korunuyor).

## Bulgular ve açık konular

> **Güncelleme (T22, 2026-12-21):** aşağıdaki ilk üç madde kapandı. Kampanya koşuları arızasız bir ön koşunun
> bıraktığı durumdan başlıyor (seçenek (b), ADR-011) ve `params.json` hem Trick'i hem `satood_run`'ı besliyor
> ([CAMPAIGN](CAMPAIGN.md)). `RUN_nominal` ve `RUN_fault` eski hâliyle (soğuk başlangıç, model varsayılanları) duruyor.

- **2 yörüngelik koşu ısıl geçiş rejiminde (T22/T30 için önemli).** Düğümler 20 °C'den başlıyor ve periyodik
  dengeye ~15 yörüngede varıyor (THERMAL_MODEL). 11 400 s'lik bir koşu boyunca bütün iç sıcaklıklar tek yönde
  soğuyor (batarya 20 → 5 °C, ısıtıcı ancak koşunun sonuna doğru devreye giriyor). Her koşu aynı eğriyi taşırsa
  dedektörler "t anındaki sıcaklığı" öğrenir ve ısıl arızaların imzası bu eğilimin üstüne biner. Çözüm seçenekleri:
  (a) kampanya üreteci başlangıç sıcaklıklarını β'ya göre denge tablosundan verir; (b) her koşudan önce yalnız
  ısıl modelle ön koşu; (c) koşu süresini uzatmak. Öneri (a); karar T22'de birlikte.
- **SoC başlangıcı da geçici:** 0,80'den başlayıp ilk yörüngede 0,99'a doluyor; dengede batarya dolu çevrim yapıyor.
  Güç bütçesi bol (güneş yöneliminde ~30 W üretim, ~3–9 W tüketim); nominalde SAFE'e SoC yüzünden hiç girilmez.
  Başlangıç SoC'si de kampanyada dengeye yakın seçilmeli.
- **Parametreler:** `RUN_nominal/input.py` modellerin varsayılanlarını kullanır; referans koşu da öyle.
  `params.json` → hem Trick girişi hem `satood_run` yolu T22'de (kampanya üreteci) kurulacak.
- **Etiket akışı** (`fault_*` sütunları) T20'de bağlanacak; şu an hepsi nötr.
- Web/WebAssembly derlemesinde libm farklı olduğundan sonuçlar Trick ile istatistiksel olarak aynı, bit-aynı
  değildir (Box–Muller'daki `log`/`sin`/`cos` son bit farkları). Veri kümesi yalnız Trick imajıyla üretilir.
