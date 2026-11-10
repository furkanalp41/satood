# FSW mod yöneticisi (T18)

Kod: `sim/models/fsw/` (`ModeManager`) · Testler: `tests/cpp/test_mode_manager.cc` · Gereksinim: SIM-10 ·
Mod diyagramı: [ARCHITECTURE §4.3](../ARCHITECTURE.md).

## Ne yapar

Uydunun çalışma modunu seçer ve `ModeCommand`'i yazar: mod, yönelim hedefi, faydalı yük izni, batarya ısıtıcı
eşikleri. `fsw.mode` kanalını da o yazar. **Yalnız ölçümleri görür:** `MeasurementFrame` kanallarını P50'deki
sensör arızalarından sonra okur. Bu yüzden bozuk bir ölçüm uyduyu gerçek bir sorun yokken SAFE'e sokabilir; mod
değişimi de faydalı yüke, ısıtıcıya ve yönelime yayılır. Bu, arıza ailelerinin bağlaşım imzalarından biridir.

| Mod | Yönelim | Faydalı yük | Isıtıcı eşikleri |
|---|---|---|---|
| `NOMINAL_SUN` (0) | güneş | bekleme | 5 / 10 °C |
| `IMAGING` (1) | nadir | yönelim oturunca çekim | 5 / 10 °C |
| `SAFE` (2) | güneş | kapalı (verici de kapalı) | 2 / 6 °C |

## Geçişler

| Geçiş | Koşul | Kalıcılık |
|---|---|---|
| NOMINAL_SUN → IMAGING | pencere açık **ya da** `time_to_imaging ≤ 90 s`; **ve** SoC tahmini > 0,50 | yok |
| IMAGING → NOMINAL_SUN | pencere kapandı ve yakında pencere yok | yok |
| herhangi → SAFE | SoC tahmini < 0,30 | 5 s |
| herhangi → SAFE | bir onboard limit ihlali | limite göre (aşağıda) |
| SAFE → NOMINAL_SUN | SoC tahmini > 0,60 **ve** hiçbir limit ihlalde değil | kesintisiz 300 s |

- **Histerezis:** SAFE'e 0,30'un altında girilir, 0,60'ın üstünde çıkılır. Arada kalan SoC ile SAFE'te beklenir;
  mod gidip gelmez. IMAGING'e giriş 0,50 ister, ama görüntüleme sırasında SoC 0,50'nin altına inse de çekim
  kesilmez (yalnız SAFE eşiği keser).
- **Kalıcılık tanımı:** koşul ardışık örneklerde `T` saniyelik bir aralığı kapladığında geçerli olur. 1 Hz'te
  5 s kalıcılık = art arda 6 örnek. Araya giren tek normal örnek sayacı sıfırlar.
- **SoC kaynağı** `eps.batt_soc_est` kanalıdır: coulomb sayacının tahmini, gerçek SoC değil. Batarya akım
  sensöründeki bir kayma (S1/S2) ya da kapasite kaybı (C2) tahmini gerçeğinden ayırır; mod yöneticisi yanlış
  tahmine göre davranır.

## Onboard limitler (kasıtlı olarak kaba)

| Kanal | Alt | Üst | Kalıcılık | Nominal zarf | Gerekçe |
|---|---|---|---|---|---|
| `eps.bus_voltage` | 6,6 V | 8,8 V | 10 s | 7,0–8,4 V | 2S paket: hücre başına 3,3 V altı / şarj sınırı üstü |
| `th.t_batt` | −5 °C | 45 °C | 60 s | 2–15 °C | Li-ion hayatta kalma aralığı |
| `th.t_obc` | −20 °C | 60 °C | 60 s | −8–20 °C | aviyonik çalışma aralığı |
| `adcs.att_err` | — | 20° | 300 s | < 5° (dönüşler ~1 dk) | yönelim 5 dakikadır kayıp |
| `adcs.gyro_x/y/z` | −0,2 rad/s | 0,2 rad/s | 10 s | tepe ~0,05 rad/s | takla |

Limitler nominal zarfın epey dışındadır (`NominalRangesOfTheMonitoredChannelsLieInsideTheLimits` testi): nominal
koşuda hiçbiri tetiklenmez, ince arızaları da görmez. Bu bilinçli bir seçim. Gerçek uydulardaki limit dışı (OOL)
kontrolleri de böyledir ve "limit kontrolü" baz çizgisinin neden yetersiz kaldığını gösterir. Dönüşler yönelim
limitini tetiklemez: nadire dönüş yaklaşık bir dakika sürer, limit 5 dakika ister.

## Görüntüleme: dönüş payı ve çekim izni

Faydalı yük (P70) bir sonraki pencereye kalan süreyi `PayloadRequest.time_to_imaging` ile bildirir. Mod yöneticisi
pencereden `imaging_slew_lead` = 90 s önce IMAGING'e geçer ve nadire döner (dönüş ~60 s sürer, ADCS_FSW.md).
`ModeCommand.payload_enable` ancak kestirilen yönelim hatası (`adcs.att_err`) 5°'nin altına inince 1 olur; faydalı
yük o zamana kadar bekler. Geçiş adımında izin verilmez: o anda `adcs.att_err` hâlâ eski hedefe (güneş) göredir,
çünkü kontrol yasası mod yöneticisinden sonra koşar.

## Yük atma tutarlılığı (#60 ve #62 incelemelerinden)

İki ayrı koruma katmanı var:

1. **Uçuş yazılımı (bu model):** SoC *tahmini* < 0,30 → SAFE → faydalı yük ve verici kapanır.
2. **EPS donanımı** (`Eps`, T15): *gerçek* SoC < 0,20 → temel olmayan yüklerin (ısıtıcı, faydalı yük, iletişim)
   anahtarı açılır.

Nominalde birincisi önce davranır. Tahmin yanlışsa (arıza) ikincisi tek başına devreye girebilir. O durumda
faydalı yük modelinin "çekim yapıyorum" demeye devam etmemesi için EPS anahtar durumunu
`PowerState.load_enabled[]` ile yayımlar; faydalı yük anahtarı açıksa `pl.state = 0`, verici anahtarı açıksa
`com.tx_on = 0` olur ve veri üretilmez/indirilmez. Anahtar durumu bir adım gecikmeyle okunur (EPS P30, faydalı
yük P70; ikisi de 1 Hz).

Isıtıcı için böyle bir şey gerekmez: `th.heater_on` termostatın *isteğidir*; gerçek akım `eps.heater_current`'tadır
ve ikisinin ayrışması yük atmanın imzasıdır (THERMAL_MODEL.md).

## Zaman semantiği

`step(dt)` t anında çağrılır (P61, 1 Hz, t = 0'dan), t anındaki ölçümleri değerlendirir ve [t, t + dt] için mod
komutu verir (ZOH). FSW alt fazları: **P60** coulomb sayacı (`eps.batt_soc_est` t anı) → **P61** mod yöneticisi →
**P62** ADCS kestirim + kontrol (aynı t'de yeni modu görür). Faydalı yük isteği P70'te yazıldığı için mod
yöneticisi onu bir adım (1 s) gecikmeyle görür; dönüş payı bunu fazlasıyla karşılar.

## Doğrulama

| Test | Sonuç |
|---|---|
| Sağlıklı telemetri, 11 400 s | mod hiç değişmez, SAFE girişi 0 |
| IMAGING girişi | pencere + SoC > 0,50 (0,50'de girmez, 0,51'de girer); pencere bitince güneşe döner |
| Dönüş payı | 91 s kala girmez, 90 s kala girer; pencere yoksa (−1) hiç girmez |
| Çekim izni | geçiş adımında 0; hata ≥ 5° iken 0; altına inince 1 |
| SoC kalıcılığı | 5 örneklik dalış yok sayılır; 6. ardışık örnekte SAFE |
| SAFE eylemleri | faydalı yük kapalı, güneş yönelimi, ısıtıcı eşikleri düşük ama > 0 °C |
| Toparlanma | 0,60'ta sonsuza dek SAFE; 0,61'de 301. örnekte çıkar; tek kötü örnek süreyi sıfırlar |
| Limitler | 7 limitin iki yanı da tam `kalıcılık + 1` örnekte tetikler; sınır değerinin kendisi tetiklemez |
| Sensör arızası | `th.t_batt` 60 °C'de takılı → 61. örnekte SAFE (uydu sağlıklı olduğu hâlde) |
| Kanal sahipliği | yalnız `fsw.mode` yazılır; aynı girdi = aynı çıktı |
| Mutasyon (7 adet) | kalıcılık yok, toparlanma limitlere bakmıyor, histerezis yok, dönüş payı yok, dönüşte çekim izni, SoC kalıcılığı yok, SAFE'te eşik düşmüyor → her biri en az bir testi kırar |

Kapalı çevrim doğrulaması (gerçek EPS/ısıl/faydalı yük ile mod geçişleri) T19'daki sistem testlerindedir.

## Sınırlamalar
- SAFE'te ADCS güneş yöneliminde kalır; ayrı bir "kaba güneş arama" modu yok (takla durumunda B-dot zaten ADCS
  uçuş yazılımında otomatik devreye girer).
- Limit tablosu sabit; yer komutuyla limit güncelleme, telekomutla moddan çıkarma yok.
- SAFE, faydalı yükü kapatarak latch-up'ı (C5) yalnız SAFE süresince temizler; SAFE'ten çıkınca etkin bir C5 geri
  döner (PAYLOAD_MODEL.md). C5 sırasında SAFE ↔ NOMINAL salınımı olup olmadığı T20/T21b'de etiket tanımıyla
  birlikte ele alınacak.
- Mod yöneticisi 1 Hz'te çalışır; 10 Hz'lik ADCS ölçümlerinin son örneğini görür.
