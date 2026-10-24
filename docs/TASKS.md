# Görev Dağılımı

> Bu dosya `planning/tasks.yaml`'dan **üretilir** (`python3 scripts/render_tasks.py`). Elle düzenlemeyin.
> Canlı durum GitHub Issues/Projects'te izlenir; plan değişikliği = `tasks.yaml` PR'ı.

Ağırlık: 🔴 ağır · 🟠 orta · 🟢 hafif. Gün = tahmini kişi-gün.

## Kişi başı yük

| Kişi | GitHub | Görev | Kişi-gün | 🔴 | 🟠 | 🟢 |
|---|---|---|---|---|---|---|
| Furkan | @furkanalp41 | 27 | 91 | 8 | 13 | 6 |
| Büşra | @Busramangaoglu | 22 | 74 | 0 | 14 | 8 |

## Zaman çizelgesi

```mermaid
gantt
    dateFormat YYYY-MM-DD
    axisFormat %d %b
    section F0
    Altyapı ve sözleşmeler :f0, 2026-10-26, 2026-11-09
    section F1
    Bağlaşık simülatör :f1, 2026-11-09, 2026-12-28
    section F2
    Hata enjeksiyon çerçevesi :f2, 2026-12-14, 2027-01-11
    section F3
    Veri kümesi v1.0 :f3, 2027-01-04, 2027-01-18
    section F4
    Modeller ve değerlendirme hattı :f4, 2026-11-23, 2027-02-15
    section F5
    Deneyler ve analiz :f5, 2027-02-08, 2027-03-15
    section F6
    Bildiri ve açık kaynak sürüm :f6, 2027-02-22, 2027-04-12
```

## F0 — Altyapı ve sözleşmeler

**Hafta 1–2** (26.10.2026 – 08.11.2026) · Kilometre taşı: **M0 Altyapı hazır**

Çıkış ölçütü: Docker imajında hello-sim koşar; CI yeşil; channels.yaml v0 ve arayüzler iki kişi tarafından onaylı; mock veri ile ML iskeleti çalışır

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T00 | **Repo, Docker Trick imajı, Makefile, CI**<br/><sub>satood/trick:25.1.1 imajı (headless), make image/shell/sim/test-*, GitHub Actions (C++ model testleri + ruff + pytest).</sub> | Furkan | 🟠 | 2 | — | ✅ |
| T01 | **Telemetri sözlüğü channels.yaml v0 + codegen**<br/><sub>~50 kanal (ad, birim, alt sistem, hız, nominal aralık, sigma_ref, kind). gen_channels.py -> C++ header + Python şema. Büşra onaylar.</sub> | Furkan | 🟠 | 2 | — | ▶ başladı |
| T02 | **Model arayüz sözleşmesi + job sıralaması**<br/><sub>init()/step(dt)/ölçüm yapıları, birim kuralları, S_define iskeleti ve P10..P80 fazları (ARCHITECTURE §4.2).</sub> | Furkan | 🟢 | 1 | T01 | ⏳ |
| T04 | **Trick eğitimi (SIM_cannon tutorial) — ikimiz**<br/><sub>Docker imajında Trick tutorial'ının ilk bölümleri: S_define, input.py, DR. Hedef: ikimiz de job/DR mantığını biliyoruz.</sub> | Furkan + Büşra | 🟢 | 2 | T00 | ⏳ |
| T03 | **Literatür taraması (≥15 kaynak) + ilgili çalışmalar notu**<br/><sub>Uydu telemetrisi AD (Hundman 2018, ESA-ADB 2024, OPS-SAT), TS-AD değerlendirme eleştirileri (Kim 2022, Wu&Keogh 2021, Garg 2021), AE/Transformer AD (Malhotra 2016, TranAD), OOD (Hendrycks 2017). paper/refs.bib.</sub> | Büşra | 🟠 | 5 | — | ⏳ |
| T05 | **Mock telemetri üreteci + veri yükleyici iskeleti**<br/><sub>satood.mock: şemaya uyan sinüs+gürültü+yörünge periyodu telemetri ve basit enjekte arızalar; ML hattı simülatörü beklemeden başlar.</sub> | Furkan | 🟢 | 2 | T01 | ✅ |
| T06 | **Bildiri iskeleti (IEEEtran) + hedef konferans listesi**<br/><sub>paper/ altında IEEEtran şablonu; SIU 2027, RAST 2027, IEEE Aerospace 2028 tarih/format kontrolü.</sub> | Büşra | 🟢 | 1 | — | ⏳ |

## F1 — Bağlaşık simülatör

**Hafta 3–9** (09.11.2026 – 27.12.2026) · Kilometre taşı: **M1 Simülatör v1**

Çıkış ölçütü: Tüm alt sistemler bağlaşık koşar; SIM-01..13 testleri yeşil; 2-yörünge nominal koşu ≥200× gerçek zaman

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T10 | **Ortak matematik: Vec3/Mat3/Quat, RK4, RNG akışları**<br/><sub>common/; SplitMix64 kökünden alt sistem başına mt19937_64; GoogleTest.</sub> | Furkan | 🟠 | 3 | T02 | ▶ başladı |
| T11 | **Yörünge + çevre (J2, güneş, tutulma, dipol B)**<br/><sub>SIM-02/03 testleri: periyot ve tutulma süresi analitik karşılaştırma.</sub> | Furkan | 🔴 | 5 | T10 | ⏳ |
| T12 | **ADCS dinamiği: rijit cisim + RW + MTQ + gravity gradient**<br/><sub>Açısal momentum korunumu testi (tork yok), RW doygunluğu, sürtünme kancası.</sub> | Furkan | 🔴 | 6 | T10, T11 | ⏳ |
| T13 | **ADCS sensörleri: gyro, mag, güneş, RW tako**<br/><sub>Gürültü modelleri (ARW, bias RW), geçerlilik bayrakları; Measurements yapısı.</sub> | Furkan | 🟠 | 3 | T12 | ⏳ |
| T14 | **ADCS FSW: kestirim (gyro+TRIAD) + PD/B-dot + momentum boşaltma**<br/><sub>SIM-04: 600 s içinde <1° hata. MEKF esnek hedef (SIM-15).</sub> | Furkan | 🔴 | 7 | T13 | ⏳ |
| T15 | **EPS: paneller, Li-ion ECM, bus, yükler, coulomb sayacı**<br/><sub>SIM-06/07: enerji dengesi testi. Arıza kancaları: panel degradasyon, kapasite fade, R_int. Furkan inceler.</sub> | Büşra | 🟠 | 6 | T10 | ⏳ |
| T16 | **Isıl düğüm modeli (10 düğüm) + termostatlı ısıtıcı**<br/><sub>SIM-08; kararlı-hal analitik karşılaştırma (tek düğüm radyatör); ısıtıcı-takılı ve kaplama kancaları.</sub> | Büşra | 🟠 | 5 | T10 | ⏳ |
| T17 | **Faydalı yük + iletişim: takvim, güç/ısı, veri tamponu, downlink**<br/><sub>SIM-09; latch-up kancası; iletişim (LOAD_COMMS, com.tx_on) bu modelde (ADR-009).</sub> | Büşra | 🟢 | 3 | T10 | ⏳ |
| T18 | **FSW mod yöneticisi (NOMINAL_SUN/IMAGING/SAFE)**<br/><sub>SIM-10; histerezisli geçişler; onboard kaba limit kontrolü.</sub> | Furkan | 🟠 | 3 | T14, T15, T17 | ⏳ |
| T19 | **Bağlaşım entegrasyonu: S_define, job fazları, DR, TelemetryBus**<br/><sub>Tüm sim object'ler; 1 Hz DRAscii; determinism testi (SIM-13); performans (SIM-14).</sub> | Furkan | 🔴 | 5 | T11, T14, T15, T16, T17, T18 | ⏳ |
| T1A | **Simülatör V&V: bağlaşım testleri + fiziksel akıl sağlığı defteri**<br/><sub>SIM-11: ARCHITECTURE §4.4 matrisindeki her satır için test; nominal koşu grafik defteri. (Başkasının kodunu test etmek = çapraz kontrol.)</sub> | Büşra | 🟠 | 4 | T19 | ⏳ |

## F2 — Hata enjeksiyon çerçevesi

**Hafta 8–11** (14.12.2026 – 10.01.2027) · Kilometre taşı: **M2 Hata enjeksiyonu**

Çıkış ölçütü: 12 aile uygulanır; FI-01..07 testleri yeşil; kampanya koşucusu resume ile çalışır

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T20 | **FaultInjector çekirdeği + 6 sensör ailesi + etiket akışı**<br/><sub>FI-01/03/04/05/07; FaultSpec dizisi input.py'dan; severity=0 yan etkisizlik testi.</sub> | Furkan | 🔴 | 5 | T19 | ⏳ |
| T21a | **Bileşen arızaları — ADCS (RW sürtünme)**<br/><sub>C3; beklenen bağlaşım imzası testi.</sub> | Furkan | 🟠 | 2 | T20 | ⏳ |
| T21b | **Bileşen arızaları — EPS/ısıl/faydalı yük (C1,C2,C4,C5,C6)**<br/><sub>Model kancalarının FaultInjector'a bağlanması + imza testleri.</sub> | Büşra | 🟠 | 4 | T20 | ⏳ |
| T22 | **Kampanya üreteci + paralel/resume koşucu**<br/><sub>DS-01/02; campaign/*.yaml -> params.json; N süreç; atomik rename; ilerleme/log.</sub> | Furkan | 🔴 | 5 | T20 | ⏳ |
| T23 | **CSV→Parquet dönüştürücü + index + manifest/hash**<br/><sub>DS-03; şema doğrulama (schema_gen), float32+zstd.</sub> | Büşra | 🟠 | 3 | T19 | ⏳ |

## F3 — Veri kümesi v1.0

**Hafta 11–12** (04.01.2027 – 17.01.2027) · Kilometre taşı: **M3 Veri kümesi v1.0**

Çıkış ölçütü: small + full üretildi; manifest/hash; dataset card; EDA defteri; splits.yaml çözümleniyor

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T30 | **Veri kümesi v1.0 üretimi (small + full) + sigma_ref kalibrasyonu**<br/><sub>ADR-005: nominal'den sigma_ref; ardından arızalı koşular. Disk planı (R4).</sub> | Furkan | 🟠 | 3 | T21a, T21b, T22, T23 | ⏳ |
| T31 | **Dataset card + EDA defteri (aile imzaları, affected_channels)**<br/><sub>DS-05; her aile için örnek imza grafikleri (bildiri şekli adayı).</sub> | Büşra | 🟠 | 3 | T30 | ⏳ |
| T32 | **OOD bölme motoru (splits.yaml → run listeleri) + sızıntı testleri**<br/><sub>ML-01/02; E1–E5, LOFO katlamaları, deterministik.</sub> | Furkan | 🟠 | 3 | T23 | ⏳ |

## F4 — Modeller ve değerlendirme hattı

**Hafta 5–16** (23.11.2026 – 14.02.2027) · Kilometre taşı: **M4 Modeller**

Çıkış ölçütü: 8 yöntem E1'de uçtan uca koşar; metrik modülü testli; sızıntı testleri yeşil

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T40 | **Dataset/pencereleme/normalizasyon (sonu-hizalı)**<br/><sub>ML-03; mock veriyle başla, T23 sonrası gerçek veriye geç.</sub> | Büşra | 🟠 | 4 | T05 | ⏳ |
| T41 | **Klasik baz çizgiler: limit kontrolü, Isolation Forest, OC-SVM**<br/><sub>ML-04; pencere öznitelikleri (ortalama, std, eğim, min/max, fark-std).</sub> | Büşra | 🟢 | 3 | T40 | ⏳ |
| T42 | **LSTM-AE**<br/><sub>ML-05; kanal-ağırlıklı MSE skoru; checkpoint.</sub> | Büşra | 🟠 | 4 | T40 | ⏳ |
| T43 | **Transformer-AE**<br/><sub>ML-05; zaman ekseninde enkoder, darboğaz, maskeli/maskesiz varyant.</sub> | Furkan | 🔴 | 5 | T40 | ⏳ |
| T44 | **Denetimli sınıflandırıcılar: 1D-CNN, LSTM, GBDT**<br/><sub>ML-06; ikili skor 1-p(nominal) + aile teşhisi; sınıf dengesizliği ağırlıkları.</sub> | Büşra | 🟠 | 5 | T40 | ⏳ |
| T45 | **Skorlama, FAR-hedefli eşik, kalıcılık filtresi**<br/><sub>ML-07; POT esnek.</sub> | Furkan | 🟠 | 3 | T40 | ⏳ |
| T46 | **Metrik modülü + birim testleri**<br/><sub>EV-01; composite F1, olay P/R, AUROC/AUPRC, gecikme, FAR, Gap/RelRob. Furkan bağımsız elle-örnekle doğrular.</sub> | Büşra | 🟠 | 4 | T40 | ⏳ |
| T47 | **Deney koşucusu + sonuç kayıt şeması + report**<br/><sub>EV-03; YAML → results/…/metrics.json; tablo/şekil üretimi.</sub> | Furkan | 🟠 | 4 | T32, T45, T46 | ⏳ |

## F5 — Deneyler ve analiz

**Hafta 16–20** (08.02.2027 – 14.03.2027) · Kilometre taşı: **M5 Sonuçlar**

Çıkış ölçütü: E1–E6 × 5 tohum tamam; istatistikler; bildiri şekil/tabloları otomatik üretiliyor

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T50 | **E1 dağılım-içi deneyleri**<br/><sub></sub> | Büşra | 🟢 | 2 | T47 | ⏳ |
| T51 | **E2/E2b aile-dışı (LOFO) — merkezî deney**<br/><sub></sub> | Furkan | 🔴 | 5 | T47 | ⏳ |
| T52 | **E3 şiddet dışkestirimi + E4 hedef transferi**<br/><sub></sub> | Büşra | 🟠 | 3 | T47 | ⏳ |
| T53 | **E5 operasyonel kayma (FAR dayanıklılığı)**<br/><sub></sub> | Furkan | 🟠 | 3 | T47 | ⏳ |
| T54 | **E6 ablasyonlar**<br/><sub></sub> | Büşra | 🟠 | 3 | T51 | ⏳ |
| T55 | **İstatistiksel analiz + bildiri şekilleri**<br/><sub></sub> | Furkan | 🟠 | 3 | T50, T51, T52, T53 | ⏳ |
| T56 | **(Esnek) Gerçek veri akıl sağlığı: ESA-ADB veya SMAP/MSL**<br/><sub></sub> | Büşra | 🟢 | 3 | T47 | ⏳ |

## F6 — Bildiri ve açık kaynak sürüm

**Hafta 18–24** (22.02.2027 – 11.04.2027) · Kilometre taşı: **M6 Bildiri + v1.0**

Çıkış ölçütü: Bildiri gönderildi; repo public; v1.0 etiketi; Zenodo DOI

| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |
|---|---|---|---|---|---|---|
| T60 | **Bildiri: Yöntem (simülatör + hata enjeksiyonu + protokol)**<br/><sub></sub> | Furkan | 🟠 | 4 | T30 | ⏳ |
| T61 | **Bildiri: Giriş, ilgili çalışmalar, deneyler, sonuç**<br/><sub></sub> | Büşra | 🟠 | 4 | T55 | ⏳ |
| T62 | **İç hakem turu + revizyon + gönderim**<br/><sub></sub> | Furkan + Büşra | 🟢 | 2 | T60, T61 | ⏳ |
| T63 | **Açık kaynak sürüm: public repo, v1.0, Zenodo DOI**<br/><sub></sub> | Furkan | 🟢 | 2 | T62 | ⏳ |
| T64 | **PHM 2027 özeti (≤300 kelime)** · Hafta 4–5 · **son tarih 29.11.2026**<br/><sub>PHM Society 2027 özet gönderimi: araştırma sorusu, yöntem (simülatör + 12 aile + LOFO + Gap/RelRob), beklenen katkılar. Sonuç rakamı yok.</sub> | Furkan + Büşra | 🟢 | 1 | T03, T06 | ⏳ |

## Çalışma düzeni

- **Haftalık senkron** (30 dk, pazartesi): geçen hafta / bu hafta / engeller; `tasks.yaml` güncellenir.
- Her görev = 1 issue = 1 dal (`feat/T15-eps-model`) = 1 PR; PR'ı **diğer kişi** inceler.
- Ağır (🔴) görevler Furkan'da; Büşra'nın görevleri ağır görevlerin arayüzlerine bağlı olduğunda,
  arayüz (başlık dosyası + test iskeleti) **önce** birleştirilir, gövde sonra yazılır.
- Bir görev 2 günden fazla bloke olursa issue'ya `blocked` etiketi + haftalık senkronda yeniden dağıtım.
