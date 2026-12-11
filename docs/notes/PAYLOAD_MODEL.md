# Faydalı yük + iletişim modeli (T17)

Kod: `sim/models/payload/` (`Payload`) · Testler: `tests/cpp/test_payload.cc` · Karar: ADR-009 (iletişim bu modelde) ·
Arayüz: [INTERFACES](../INTERFACES.md) §4.1–§4.2 · S_define bağlantısı T19'da yapıldı (`PayloadSimObject`, P70; [INTEGRATION](INTEGRATION.md)).

## Job ve zaman semantiği

| Job | Faz / hız | Okur | Yazar |
|---|---|---|---|
| `init` | initialization (P5, EPS'ten önce) | thermal | iç durum (dedektör = faydalı yük düğümü, boş tampon), `LOAD_PAYLOAD` = bekleme gücü, `LOAD_COMMS` = 0 (EPS'in t = 0 çalışma noktası için) |
| `step(dt, t)` | **P70 (1.0), t = 0'dan**, FSW'den sonra | `ModeCommand` (t), `PowerState.bus_voltage` (t), `ThermalState[TH_PAYLOAD]` (t), faults | `LOAD_PAYLOAD`, `LOAD_COMMS`, `PayloadRequest`, `pl.state`, `pl.detector_temp`, `pl.buffer_fill`, `com.tx_on` |

`step` t anındaki takvim ve FSW komutuyla [t, t + dt] için durum ve verici kararını verir (ZOH). Kanalları t anındaki
değerlerle yazar, ardından tamponu ve dedektörü aralık boyunca ilerletir (coulomb sayacındaki desen). Güç talepleri
EPS'nin bir sonraki P30 adımında kullanılır, ısıları EPS'nin `heat_to_node` tablosuyla ısıl düğümlere döner.
`pl.*` kanalları P70'te yazıldığı için P50 sensör arızaları bunlara uygulanmaz (`faults.yaml` sensör hedef
gruplarında da yoklar).

## Mantık

**Durum** (`pl.state`):
```
SAFE                                            → 0 kapalı (güç kesilir → latch-up SAFE süresince temizlenir)
görüntüleme penceresi ∧ mod = IMAGING ∧ payload_enable → 2 görüntüleme
diğer                                           → 1 bekleme
```
Faydalı yük görüntülemeye **kendisi karar vermez**: pencereyi `PayloadRequest.imaging_window` ile FSW'ye bildirir;
FSW (T18) SoC > %50 ise IMAGING moduna ve nadir yönelime geçer (ARCHITECTURE §4.3 mod diyagramı). Böylece
"görüntüleme → nadir yönelim → panel açısı değişir → güç üretimi düşer" bağlaşımı FSW üzerinden kurulur.

**Bir adımlık istek gecikmesi ve dönüş payı (T18):** FSW P61'de, faydalı yük P70'te koşar. Bu yüzden FSW t anında
bir önceki P70'in yazdığı `PayloadRequest`'i okur. İstek, sonraki pencereye kalan süreyi de taşır
(`time_to_imaging`: pencere içinde 0, pencere yoksa < 0). Mod yöneticisi pencereden 90 s önce IMAGING'e geçip
nadire döner ve `payload_enable`'ı yönelim oturunca verir; görüntüleme böylece dönüş bittikten sonra, pencere
açılırken başlar ([FSW_MODES](FSW_MODES.md)).

**Verici** (ADR-009): `tx_on = yer istasyonu geçişi ∧ mod ≠ SAFE`. Açıkken `LOAD_COMMS` = 4 W ve tampon boşalır.
`PayloadRequest.downlink_window` FSW'ye yalnız bilgi olarak gider.

**Veri tamponu** (Mbit): her aralıkta `üretilen = görüntüleme_hızı·dt`; kapasiteyi aşan kısım düşer, sonra
`gönderilen = min(tampon, downlink_hızı·dt)`. Değişmez: **üretilen = gönderilen + kalan + düşen** (her adım, 1e-9).
`pl.buffer_fill = tampon / kapasite`.

**Dedektör sıcaklığı:** ayrı ısıl düğüm yok. Faydalı yük düğümüne birinci derece gecikmeyle bağlı:
`T_det → T_PAYLOAD + ΔT_img·[görüntüleme]`, sabit girdide kesin çözüm `T(t+dt) = T_∞ + (T − T_∞)e^{−dt/τ}`.
Gecikme ve görüntüleme öz ısınması sayesinde kanal `th.t_payload`'ın kopyası değil: dinamikleri ve görüntüleme
imzası farklı.

**C5 latch-up:** `payload_extra_current > 0` ve faydalı yük güçlüyken
`LOAD_PAYLOAD += I · PowerState.bus_voltage`. P70'teki gerilim, aynı t anında EPS'nin P30'da yazdığı değer
(INTERFACES §4.2). Ek güç EPS tablosuyla faydalı yük düğümüne ısı olarak gider. İmzası `eps.payload_current` ↑,
`th.t_payload` ve `pl.detector_temp` ↑, SoC eğimi ↓. SAFE'te güç kesildiği için latch-up **yalnız SAFE süresince** temizlenir (gerçek
uydulardaki koruma yöntemi). Arıza kancası (`payload_extra_current`) C5 aktif olduğu sürece sıfırlanmaz: SAFE'ten
çıkınca faydalı yük yeniden güçlenir ve ek akım geri döner. Mod yöneticisi (T18) SAFE'e SoC tahmini ya da kaba
limitlerle girer ve çıkış için SoC > 0,60 + 300 s ister. **Ölçüldü (T21b):** döngü var ama yavaş; 1,5 A'de altı
yörüngede SAFE'e giriş 13 536 s, çıkış 21 493 s, yeniden giriş 30 910 s (yörüngeler uzunluğunda, SoC histerezisi
0,30 / 0,60); iki yörüngelik koşuda (tohum 1, başlangıç SoC 0,8) hiç SAFE yok, 0,8 A'de altı yörüngede de yok;
üst uç eşiğe yakın (FAULT_SIGNATURES §5, §8).

## Parametreler

| Parametre | Değer | Kaynak / gerekçe |
|---|---|---|
| Görüntüleme gücü | 5 W | ARCHITECTURE §4.1 |
| Bekleme gücü | 0,5 W | Tasarım tahmini (kamera elektroniği açık, sensör kapalı) |
| Verici gücü | 4 W | T17 talimatı / ADR-009. `eps.comms_current` aralığı ≤ 0,7 A ile tutarlı |
| Görüntüleme veri hızı | 20 Mbit/s | Tasarım seçimi (sıkıştırılmış çok bantlı küçük kamera) |
| Downlink hızı | 10 Mbit/s | Tasarım seçimi (S/X-bant CubeSat vericisi mertebesi) |
| Tampon kapasitesi | 32 000 Mbit (4 GB) | Tasarım seçimi: bir pencere ~%19 doldurur |
| Dedektör τ / öz ısınma / gürültü | 120 s / 3 K / 0,1 K | Tasarım seçimi; gürültü `sigma_ref` |
| Varsayılan takvim | görüntüleme [500, 800) ve [6170, 6470) s; geçiş [3000, 3600) ve [8700, 9300) s | 2 yörüngelik nominal koşu: yörünge başına bir pencere ve bir geçiş. Görüntüleme pencereleri güneşte: nominal koşudaki tutulmalar [1360, 3470) ve [7030, 9140) s (`adcs.sun_valid` = 0); gölgede optik görüntüleme fiziksel değil ve görüntüleme → nadir → panel açısı → güç bağlaşımını öldürür (#62 incelemesi). Kampanya üreteci (T22) params'tan değiştirir ve pencereleri güneşli seçer |

Veri hızları ve tampon yalnız `pl.buffer_fill` ölçeğini belirler. Güç ve ısı bağlaşımı bunlardan bağımsız.

## Doğrulama (`test_payload.cc`, 12 test)
| Kontrol | Sonuç |
|---|---|
| Pencereler | yarı açık [başlangıç, bitiş); sayı listeyi sınırlıyor |
| Durum makinesi | NOMINAL_SUN'da yalnız istek; IMAGING + izin → 2; izin yok → 1; SAFE → 0; pencere kapandı → 1 |
| Verici | yalnız geçişte; SAFE'te kapalı ama FSW'ye pencere bildirimi sürüyor |
| Tampon dengesi (2 yörünge) | her adım 1e-9; üretilen 12 000 = gönderilen 12 000, kalan 0, düşen 0; en çok doluluk 0,1875 |
| Taşma | kapasite 1000 Mbit → 5000 Mbit düşüyor, doluluk ≤ 1, denge korunuyor |
| Tampon alt sınırı | `imaging_rate` = 5 → pencere 1500 Mbit, geçiş kapasitesi 6000 Mbit: her adım tampon ≥ 0, doluluk [0, 1]; gönderilen 3000 = üretilen 3000. `std::min(buffer, …)` silinince bu test kırılıyor (varsayılanlar tam dengede olduğu için diğerleri geçiyordu) |
| Kanal zamanı | t = 0'da görüntüleme başlasa da `pl.buffer_fill` = 0 (t anındaki durum), t = 1'de 20/32 000. Doluluğu entegrasyondan sonra yazan mutasyonu yakalıyor |
| Gürültü dizisi | bekleme + görüntüleme + bekleme boyunca her örnek `Stream::Payload`'dan bir çekiş (bağımsız `Rng` ile 1e-12). Gürültüyü yalnız görüntülemede çeken mutasyonu yakalıyor |
| C5 latch-up | 1 A @ 7,8 V → +7,8 W; SAFE'te 0 |
| FI-07 | bozulup reset edilen kanca 2 yörünge bit-aynı (talepler + tüm kanallar) |
| Dedektör | τ sonra %63; görüntülemede analitik çözümle 1e-9 |
| Kanallar | aynı tohum bit-aynı; yalnız `pl.*` ve `com.tx_on` |

## Sınırlamalar
- **Yayılan RF gücü** (4 W'ın ~1 W'ı) uydudan çıkar ama şu an EPS tablosunda tamamı TH_OBC'ye ısı olarak gidiyor
  (geçişlerde ~1 W fazla ısı). Arayüz değişikliği gerekmiyor: EPS'e bir parametre (ör. `comms_rf_fraction`)
  eklenip yayılan pay `heat_to_node[TH_OBC]`'dan düşülebilir (Furkan, #62 incelemesi). Bu PR EPS koduna dokunmuyor;
  yalnız not.
- **EPS yük atma (#60, T18'de çözüldü):** EPS yük anahtarlarının durumunu `PowerState.load_enabled[]` ile yayımlar.
  Faydalı yük anahtarı açıksa `pl.state = 0` olur ve veri üretilmez; verici anahtarı açıksa `com.tx_on = 0` olur ve
  tampon boşalmaz (`ShedPayloadIsOffAndProducesNoData` testi). Anahtar durumu bir adım gecikmeyle okunur (EPS P30,
  bu model P70).
- Yer istasyonu geçişleri ve görüntüleme hedefleri yörüngeden hesaplanmıyor, takvimden geliyor.
- Dedektör aşırı ısınma kancası (ARCHITECTURE §4.3) arıza modelinde ayrı bir aile değil, uygulanmadı.
