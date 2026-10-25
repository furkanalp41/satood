# Faydalı yük + iletişim modeli (T17)

Kod: `sim/models/payload/` (`Payload`) · Testler: `tests/cpp/test_payload.cc` · Karar: ADR-009 (iletişim bu modelde) ·
Arayüz: [INTERFACES](../INTERFACES.md) §4.1–§4.2 · S_define bağlantısı T19'da (bu PR yalnız `##include` ekler).

## Job ve zaman semantiği

| Job | Faz / hız | Okur | Yazar |
|---|---|---|---|
| `init` | initialization | thermal | iç durum (dedektör = faydalı yük düğümü, boş tampon) |
| `step(dt, t)` | **P70 (1.0), t = 0'dan**, FSW'den sonra | `ModeCommand` (t), `PowerState.bus_voltage` (t), `ThermalState[TH_PAYLOAD]` (t), faults | `LOAD_PAYLOAD`, `LOAD_COMMS`, `PayloadRequest`, `pl.state`, `pl.detector_temp`, `pl.buffer_fill`, `com.tx_on` |

`step` t anındaki takvim ve FSW komutuyla [t, t + dt] için durum ve verici kararını verir (ZOH). Kanalları t anındaki
değerlerle yazar, ardından tamponu ve dedektörü aralık boyunca ilerletir (coulomb sayacındaki desen). Güç talepleri
EPS'nin bir sonraki P30 adımında kullanılır, ısıları EPS'nin `heat_to_node` tablosuyla ısıl düğümlere döner.
`pl.*` kanalları P70'te yazıldığı için P50 sensör arızaları bunlara uygulanmaz (`faults.yaml` sensör hedef
gruplarında da yoklar).

## Mantık

**Durum** (`pl.state`):
```
SAFE                                            → 0 kapalı (güç kesilir → latch-up da temizlenir)
görüntüleme penceresi ∧ mod = IMAGING ∧ payload_enable → 2 görüntüleme
diğer                                           → 1 bekleme
```
Faydalı yük görüntülemeye **kendisi karar vermez**: pencereyi `PayloadRequest.imaging_window` ile FSW'ye bildirir;
FSW (T18) SoC > %50 ise IMAGING moduna ve nadir yönelime geçer (ARCHITECTURE §4.3 mod diyagramı). Böylece
"görüntüleme → nadir yönelim → panel açısı değişir → güç üretimi düşer" bağlaşımı FSW üzerinden kurulur.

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
`th.t_payload` ve `pl.detector_temp` ↑, SoC eğimi ↓. SAFE'te güç kesildiği için latch-up temizlenir (gerçek
uydulardaki koruma yöntemi).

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
| Varsayılan takvim | görüntüleme [1500, 1800) ve [7200, 7500) s; geçiş [3000, 3600) ve [8700, 9300) s | 2 yörüngelik nominal koşu: yörünge başına bir pencere ve bir geçiş. Kampanya üreteci (T22) params'tan değiştirir |

Veri hızları ve tampon yalnız `pl.buffer_fill` ölçeğini belirler. Güç ve ısı bağlaşımı bunlardan bağımsız.

## Doğrulama (`test_payload.cc`, 9 test)
| Kontrol | Sonuç |
|---|---|
| Pencereler | yarı açık [başlangıç, bitiş); sayı listeyi sınırlıyor |
| Durum makinesi | NOMINAL_SUN'da yalnız istek; IMAGING + izin → 2; izin yok → 1; SAFE → 0; pencere kapandı → 1 |
| Verici | yalnız geçişte; SAFE'te kapalı ama FSW'ye pencere bildirimi sürüyor |
| Tampon dengesi (2 yörünge) | her adım 1e-9; üretilen 12 000 = gönderilen 12 000, kalan 0, düşen 0; en çok doluluk 0,1875 |
| Taşma | kapasite 1000 Mbit → 5000 Mbit düşüyor, doluluk ≤ 1, denge korunuyor |
| C5 latch-up | 1 A @ 7,8 V → +7,8 W; SAFE'te 0 |
| FI-07 | bozulup reset edilen kanca 2 yörünge bit-aynı (talepler + tüm kanallar) |
| Dedektör | τ sonra %63; görüntülemede analitik çözümle 1e-9 |
| Kanallar | aynı tohum bit-aynı; yalnız `pl.*` ve `com.tx_on` |

## Sınırlamalar
- **Yayılan RF gücü** (4 W'ın ~1 W'ı) uydudan çıkar ama şu an EPS tablosunda tamamı TH_OBC'ye ısı olarak gidiyor
  (geçişlerde ~1 W fazla ısı). Doğru muhasebe için EPS'nin bu payı bilmesi gerekiyor, yani arayüze bir alan
  eklenmeli (ör. `PowerDemand`'de RF payı). `interfaces.hh` tek taraflı değiştirilmediği için öneri olarak Furkan'a
  bırakıldı (PR açıklaması).
- Yer istasyonu geçişleri ve görüntüleme hedefleri yörüngeden hesaplanmıyor, takvimden geliyor.
- Dedektör aşırı ısınma kancası (ARCHITECTURE §4.3) arıza modelinde ayrı bir aile değil, uygulanmadı.
