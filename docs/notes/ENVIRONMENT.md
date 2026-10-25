# Çevre modeli — modeller, kaynaklar ve doğrulama (T11)

Kod: `sim/models/environment/` (`Environment`, `ephemeris.hh`, `Orbit`) · Testler: `tests/cpp/test_environment.cc`,
`test_orbit.cc` · Trick koşusu kontrolü: `scripts/sim_smoke_check.py` · Grafik: `scripts/plot_environment.py`.

## Modeller

| Büyüklük | Model | Kaynak | Bilinen sınırlama |
|---|---|---|---|
| Yörünge | İki-cisim + J2, RK4, dt = 1 s | — (T00) | Sürükleme, üçüncü cisim yok (2 yörüngelik koşular için ihmal edilebilir) |
| Zaman | Jülyen tarihi; GMST (IAU-82) | Vallado, *Fundamentals of Astrodynamics and Applications*, Alg. 14, Eq. 3-47 | UT1 = UTC kabulü (≤ 0,9 s) |
| Güneş | Düşük hassasiyetli analitik model, ortalama ekvator/ekinoks (tarihin) = ECI | Vallado Alg. 29 (Astronomical Almanac) | ~0,01° doğruluk (aşağıda bağımsız doğrulama) |
| Tutulma | Silindirik gölge, 0/1 | — | Yarı-gölge yok (konik model: SIM-16, esnek) |
| Manyetik alan | Eğik dipol, IGRF-13 2020.0 birinci derece katsayıları (g10 = −29404,8; g11 = −1450,9; h11 = 4652,5 nT); ECEF'te hesaplanır, GMST ile ECI'ye döndürülür | Alken vd., *Earth, Planets and Space* 73:49 (2021) | Yüksek dereceli terimler ve sekuler değişim yok; |B| ≈ 29,8 µT·(R/r)³, eğim 9,41° |
| Albedo / Dünya IR | Sabit katsayılar: albedo 0,30, Dünya IR 237 W/m². **Albedo anlık katsayıdır**: ısıl model (T16) albedo akısını yalnız aydınlık tarafta ve alt-uydu noktasındaki güneş açısının kosinüsüyle uygular (tutulmada 0); IR gece-gündüz aynı | — | Enleme/mevsime bağlı değişim yok |
| β açısı | asin(ĥ · ŝ) | — | — |

**RAAN, yerel düğüm saatinden (LTAN) türetilir** (`ltan_hours`, varsayılan 10:30): RAAN = α☉(epoch) +
(LTAN − 12 h)·15°. Güneş-eşzamanlı yörüngelerin gerçek tanımı budur ve β'yı fiziksel bir parametreyle
kontrol eder (E5 deneyi: **|β|** aralığı yalnız LTAN taranarak, **epoch sabit** tutularak elde edilir — epoch
değişseydi güneş akısı da ±%3,4 kayardı ve E5'teki kayma yalnız β olmazdı; #52 incelemesi). `ltan_hours < 0` ise `orbit.raan` aynen kullanılır.
*Neden?* İlk sürümde RAAN = 0 sabitti; 2027-01-01 epoch'unda bu, β = 71° olan bir şafak-alacakaranlık
yörüngesi verdi ve nominal koşuda **hiç tutulma yoktu** — EPS/ısıl bağlaşımının ana girdisi kaybolurdu.

## Doğrulama

| Kontrol | Yöntem | Sonuç |
|---|---|---|
| Jülyen tarihi | J2000.0, Vallado Örnek 3-4, varsayılan epoch | birebir (1e-8 gün) |
| GMST | Vallado Örnek 3-5 (152,578787810°) | 1e-6° içinde |
| Güneş deklinasyonu | 2024 gündönümleri (±23,437°) ve ekinoks | ±0,02° / ±0,05° |
| Güneş mesafesi | 2024 günberi 0,98331 AU, günöte 1,01673 AU | ±2e-4 AU |
| **Bağımsız: astropy** | 12 tarih (1992, 2024, 2026–2028), `get_body('sun')` → tarihin ortalama ekvatoru; `sidereal_time('mean')` | güneş yönü en kötü **17,7″ (0,005°)**, mesafe **4,9e-5 AU**, GMST **0,06″** (IAU-82 ↔ IAU-2006 farkı) |
| SIM-03 tutulma süresi | β = 0, 20, 40, 60, 75° için 1 yörüngelik tarama vs analitik `acos(√(h²+2Rh)/(a cos β))/π` | hepsi ±%2 içinde; β = 75° > β* ≈ 68° → 0 |
| Dipol | eksen boyunca / manyetik ekvatorda |B| oranı | tam 2 (1e-12); 500 km'de 23,8–47,2 µT |
| LTAN → β | 12:00 → |β| < 30°; 06:00 → 59,6° (= 90 − (i − 90) − |δ☉|); 10:30 → 17,4°, tutulma oranı > 0,3 | geçti |
| Zaman semantiği | `init()` t = 0 çıktısı: |r| = a, r_z = 0 (çıkan düğüm) | geçti; Trick'te duman testi |
| Determinizm | iki örnek, 3000 adım | bit-aynı |
| **Trick koşusu** (`make run-nominal`) | 11 400 s, 10 s kayıt | tutulma oranı **0,370** (analitik 0,372, β = −17,4°), |B| 23,8–47,2 µT, düğüm aralığı 5670 s |

`scripts/plot_environment.py` grafiğinde (RUN_nominal): yörünge başına ~35 dk tutulma; Ocak'ta güneş
deklinasyonu −23° olduğundan gölge kuzey kutup bölgesine kaymış (kutup gecesi); maksimum enlem
82,6° (= 180° − i); |B| yörünge başına iki kez ekvator ~24 µT ↔ kutup ~47 µT; β 3 saatte ~0,02° değişiyor
(J2 ile güneş-eşzamanlı presesyon) ve J2 kısa periyotlu terimleriyle ~0,005° salınıyor.

## Sınırlamalar (bildiride belirtilecek)
- Silindirik gölge: gölge giriş/çıkışı anlıktır; gerçekte ~10 s'lik yarı-gölge geçişi var (1 Hz telemetride 1 örnek).
- Dipol alan: IGRF'in yüksek dereceli terimleri yok; manyetometre ve MTQ için yönelim bilgisi yeterli,
  ama Güney Atlantik Anomalisi gibi yerel yapılar yok.
- Albedo/IR katsayıları sabit (enlem/bulut örtüsü değişimi yok); albedonun aydınlık/zenit faktörünü ısıl model uygular.
- Albedonun panel akımına katkısı (birkaç %) v1 EPS'de ihmal (T15 sınırlamaları).
