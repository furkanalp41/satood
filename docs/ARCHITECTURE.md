# SatOOD — Sistem Mimarisi

> **Kapsam:** Fizik tabanlı uydu simülatörü (NASA Trick, C++) + parametrik hata enjeksiyonu +
> etiketli sentetik telemetri + denetimsiz/denetimli arıza tespiti ve **dağılım dışı (OOD)
> genelleme** değerlendirmesi.
> **Durum:** v0.1 (2026-10-22) — Faz 0. Değişiklikler PR ile, kararlar [`DECISIONS.md`](DECISIONS.md)'ye.

İlgili dokümanlar: [Gereksinimler](REQUIREMENTS.md) · [Arıza modeli ve OOD protokolü](FAULT_MODEL.md) ·
[Değerlendirme protokolü](EVALUATION_PROTOCOL.md) · [Yol haritası](ROADMAP.md) · [Görevler](TASKS.md)

---

## 1. Araştırma sorusu → mimari izlenebilirliği

**AS (merkezî):** Yalnızca nominal veriyle eğitilen denetimsiz özkodlayıcılar, eğitimde görülmemiş
arıza modlarına denetimli sınıflandırıcılara kıyasla ne ölçüde dayanıklıdır?

Bu sorunun cevaplanabilmesi için mimarinin garanti etmesi gerekenler:

| Gereken | Neden | Mimarideki karşılığı |
|---|---|---|
| Arızanın **ne zaman, nerede, ne şiddette** başladığının kesin bilinmesi | Etiket ve tespit gecikmesi ölçümü | `FaultInjector` + zaman damgalı etiket akışı (§5) |
| Arıza ailelerinin **zorluk açısından karşılaştırılabilir** olması | Gap farkı "aile zorluğu" yerine "yöntemin genellemesi"ni ölçmeli | Şiddet, kanalın nominal σ'sı cinsinden normalize (§5.3) |
| Arıza etkisinin **bağlaşımlar üzerinden yayılması** | Gerçekçi imza (ör. gyro sapması → yönelim hatası → güç düşüşü) | Kapalı çevrim FSW; sensör arızası FSW'den *önce* uygulanır (§4.2) |
| **Tekrarlanabilirlik** | Aynı tohum → bit-aynı veri; hakem/okuyucu doğrulaması | Deterministik RNG akışları, manifest + hash (§6) |
| Eğitim/test **sızıntısının olmaması** | Genelleme farkının şişmemesi | Koşu (run) seviyesinde bölme, normalizasyon yalnız train-nominal (§7.2) |
| Eşiklerin **test verisi görmeden** seçilmesi | Adil karşılaştırma | Eşik = nominal-validasyon üzerinde hedef yanlış alarm oranı (§7.4) |

---

## 2. Üst seviye görünüm

```mermaid
flowchart LR
    subgraph SIM["① Simülatör (C++ / NASA Trick)"]
        ENV[Yörünge + Çevre] --> DYN[ADCS Dinamiği]
        ENV --> EPS
        ENV --> TH[Isıl]
        DYN --> SEN[Sensörler]
        SEN --> FI{{FaultInjector<br/>sensör katmanı}}
        FI --> FSW[FSW: kestirim, kontrol,<br/>mod yöneticisi]
        FSW --> ACT[Aktüatörler] --> DYN
        FSW --> PL[Faydalı yük]
        PL --> EPS
        ACT --> EPS
        EPS --> TH
        TH --> EPS
        FIC{{FaultInjector<br/>bileşen katmanı}} -.parametre.-> EPS & TH & ACT & PL
        FSW --> TLM[TelemetryBus]
        FI --> LBL[Etiket akışı]
    end
    subgraph GEN["② Hata kampanyası (Python)"]
        CFG[faults.yaml<br/>campaign.yaml] --> CG[Kampanya üreteci] --> PJ[run_xxxxx/params.json]
        PJ --> RUNNER[Paralel koşucu<br/>resume destekli]
    end
    RUNNER -->|S_main exe + input.py| SIM
    TLM & LBL -->|Trick DRAscii CSV| CONV[CSV→Parquet<br/>manifest+hash]
    subgraph DS["③ Veri kümesi"]
        CONV --> PQ[(telemetry.parquet<br/>labels.parquet<br/>meta.json)]
    end
    subgraph ML["④ ML + Değerlendirme (Python / PyTorch)"]
        PQ --> SPL[OOD bölme motoru<br/>splits.yaml] --> WIN[Pencereleme +<br/>normalizasyon]
        WIN --> UNS[Denetimsiz: LSTM-AE,<br/>Transformer-AE]
        WIN --> SUP[Denetimli: 1D-CNN,<br/>LSTM, GBDT]
        WIN --> BASE[Klasik: limit, IF, OC-SVM]
        UNS & SUP & BASE --> SCR[Skor → eşik → alarm]
        SCR --> MET[Metrikler + genelleme farkı]
        MET --> REP[Tablolar, şekiller, bildiri]
    end
```

Dört katman birbirine **yalnızca dosya/şema sözleşmeleriyle** bağlıdır:

| Sınır | Sözleşme | Sahibi |
|---|---|---|
| ①↔② | `params.json` şeması + `sim/RUN_campaign/input.py` | Furkan |
| ①→③ | `configs/channels.yaml` (tek doğruluk kaynağı; C++ ve Python kodu buradan **üretilir**) | Furkan (Büşra onaylar) |
| ③→④ | Veri kümesi dizin düzeni + Parquet şeması (§6) | Büşra (Furkan onaylar) |
| ④ iç | `splits.yaml`, `experiments/*.yaml`, `results/*.json` şeması | Ortak |

Bu sayede Büşra ML hattını **simülatör bitmeden** `satood.mock` (şemaya uyan sahte telemetri) ile
geliştirmeye başlayabilir; simülatör hazır olunca yalnızca veri yolu değişir.

---

## 3. Depo düzeni

```
satood/
├── configs/                 # TEK DOĞRULUK KAYNAKLARI
│   ├── channels.yaml        # telemetri sözlüğü → C++ header + Python şema üretilir
│   ├── faults.yaml          # arıza aileleri, hedefler, şiddet aralıkları
│   ├── campaign/*.yaml      # veri kümesi üretim reçeteleri (full / small / smoke)
│   └── splits.yaml          # OOD bölme protokolleri (E1–E5)
├── sim/                     # NASA Trick simülasyonu
│   ├── S_define             # sim object'ler + job sıralaması
│   ├── S_overrides.mk
│   ├── models/              # Trick'ten BAĞIMSIZ derlenebilir C++17 modeller
│   │   ├── common/          # Vec3, Quat, Mat3, RK4, RNG akışları, sabitler
│   │   ├── environment/     # yörünge, güneş, tutulma, manyetik alan
│   │   ├── adcs/            # dinamik, sensörler, aktüatörler
│   │   ├── eps/             # güneş paneli, batarya, bus, yükler
│   │   ├── thermal/         # düğüm modeli, ısıtıcılar
│   │   ├── payload/         # görüntüleme, veri tamponu, downlink
│   │   ├── fsw/             # kestirim, kontrol, mod yöneticisi
│   │   ├── faults/          # FaultInjector (sensör + bileşen)
│   │   └── telemetry/       # TelemetryBus, channels_gen.hh (ÜRETİLMİŞ)
│   ├── RUN_nominal/input.py # elle deneme koşusu
│   ├── RUN_campaign/input.py# params.json okuyan genel giriş dosyası
│   └── Modified_data/       # DR (data recording) yapılandırmaları; campaign_params.py: params.json → Trick
├── tests/cpp/               # GoogleTest — modeller Trick'siz test edilir (CMake)
├── python/satood/           # Python paketi
│   ├── schema_gen.py        # ÜRETİLMİŞ (channels.yaml'dan)
│   ├── mock.py              # şemaya uygun sahte telemetri (erken ML geliştirme)
│   ├── campaign/            # kampanya üreteci + paralel koşucu
│   ├── io/                  # CSV→Parquet, manifest, hash
│   ├── data/                # Dataset, pencereleme, normalizasyon, bölmeler
│   ├── models/              # lstm_ae, transformer_ae, classifiers
│   ├── baselines/           # limit, isolation forest, ocsvm
│   ├── scoring/             # skor birleştirme, eşik, kalıcılık filtresi
│   ├── metrics/             # nokta/olay metrikleri, gecikme, gap
│   └── experiments/         # YAML → eğitim/değerlendirme → results JSON
├── experiments/             # deney YAML'ları (E1..E6)
├── notebooks/               # EDA, şekiller (çıktısı temizlenmiş)
├── paper/                   # IEEEtran LaTeX
├── docker/Dockerfile.trick
├── scripts/                 # codegen, görev render, gh bootstrap
└── docs/
```

**Kural:** `sim/models/**` içindeki hiçbir dosya Trick başlığı `#include` etmez. Trick'e özgü her
şey `S_define`, `input.py` ve `Modified_data/` içindedir. Modeller düz C++ sınıflarıdır; Trick ICG
onları başlık yorumlarından (`/* (V) bus voltage */`) okur. Bu, modellerin CMake + GoogleTest ile
Trick olmadan test edilmesini sağlar (bkz. DECISIONS ADR-001).

---

## 4. Simülatör (①)

### 4.1 Referans uydu

6U sınıfı LEO yer gözlem uydusu (gerçek bir uyduya bağlı değil, parametreler `sim/models/*/params`
içinde açıkça belgelenir):

| Parametre | Değer (başlangıç) |
|---|---|
| Yörünge | 500 km dairesel, SSO (i ≈ 97.4°); RAAN yerel düğüm saatinden (LTAN, varsayılan 10:30) türetilir → β |
| Platform | **6U**: 0.1 × 0.226 × 0.366 m (x × y × z; z uzun eksen) — PR #61 incelemesinde sabitlendi |
| Kütle / atalet | 8 kg, J = diag(0.12, 0.13, 0.04) kg·m² (6U kutu, düzgün kütle: 0.123 / 0.096 / 0.041) |
| Güç | Gövde panelleri (+X, ±Y) + 2 açılır panel (+Z yüzü, **tek dizi**: tek akım sensörü `eps.sa_dep_current`), GaAs η≈0.29 |
| Batarya | Li-ion 2S2P, 7.4 V nominal, 5.2 Ah |
| ADCS | 3 tepki tekeri (RW), 3 manyetorkör (MTQ), 3-eksen gyro, magnetometre, güneş sensörü |
| Faydalı yük | Çok bantlı kamera, görüntüleme 5 W, nadir yönelim gerektirir |
| İletişim | S-band verici, yer istasyonu geçişlerinde 4 W |

### 4.2 Çevrim içi job sıralaması (her adım)

Trick, aynı hızdaki job'ları `S_define`'daki sıraya ve `P<n>` faz önekine göre yürütür. Bağlaşımın
doğru ve **nedensel** olması için sıra sabittir:

```
P10  env.update()            yörünge(RK4,J2) → güneş vektörü, tutulma, B alanı
P20  faults.apply_component() bileşen arızaları → model parametreleri (ör. panel η çarpanı)
P30  adcs.propagate()        rijit cisim + RW momentumu (RK4, 0.1 s)
P30  eps.propagate()         panel gücü, batarya SoC/gerilim, bus (1 s)
P30  thermal.propagate()     düğüm sıcaklıkları (1 s) — sıra ADCS → EPS → ısıl (INTERFACES §3)
P40  sensors.measure()       gerçek durum → gürültülü ölçüm (gyro, mag, güneş, RW tako, EPS/ısıl sensörler)
P50  faults.apply_sensor()   ölçüm katmanı arızaları (bias, drift, stuck, noise, scale, intermittent)
P60  eps.count()             coulomb sayacı: ölçülen (arızalı olabilir) akımdan SoC tahmini
P61  fsw.mode()              mod yöneticisi: onboard limitler, NOMINAL_SUN / IMAGING / SAFE → ModeCommand
P62  adcs.fsw()              kestirim → kontrol yasası → aktüatör komutları
P70  payload.step()          takvim, güç/ısı talebi, veri tamponu
P80  telemetry.pack()        TelemetryBus doldur + etiket akışı (fault_active, family, target, severity)
```

**Zaman semantiği** ([INTERFACES §2](INTERFACES.md)): durumu ilerleten job'lar t = dt'den başlar ve
[t − dt, t] aralığını entegre eder; anlık job'lar t = 0'dan başlar; FSW komutu bir sonraki aralıkta
sabit tutulur (ZOH). Böylece t anındaki kayıt t anındaki durumu gösterir.

Hızlar: ADCS dinamiği/sensör/FSW **10 Hz**, yörünge/EPS/ısıl/faydalı yük **1 Hz**, telemetri kaydı
**1 Hz** (ADCS kanalları 1 Hz'e indirgenir — son örnek). Hepsi `trick.exec_set_software_frame(0.1)` ile.

> **Neden sensör arızası FSW'den önce?** Yer istasyonunun gördüğü telemetri, uydudaki yazılımın
> gördüğü ölçümdür. Bozuk gyro ölçümü kontrolcüye girer, gerçek yönelimi bozar, panel açısı değişir,
> güç düşer, sıcaklık değişir. Arıza imzası bu bağlaşım zinciri boyunca **doğal olarak** yayılır;
> aksi hâlde sadece tek kanalda yapay bir sıçrama olurdu.

### 4.3 Alt sistem modelleri

#### Yörünge + çevre (`environment/`)
- **Yörünge:** iki-cisim + J2, RK4, dt = 1 s; ECI çerçevesinde r, v.
- **Güneş:** düşük hassasiyetli analitik güneş konumu (Vallado), epoch parametresi.
- **Tutulma:** silindirik gölge (v1); konik yarı-gölge (penumbra) v2 için açık.
- **Manyetik alan:** eğik dipol, IGRF-13 (2020.0) birinci derece katsayıları (B₀ ≈ 29.8 µT, eğim 9.4°), Dünya dönüşüyle (GMST).
- **Albedo / Dünya IR:** sabit katsayılar; albedo akısını ısıl model aydınlık tarafta zenit açısı kosinüsüyle uygular, IR gece-gündüz aynı.
- Kaynaklar ve doğrulama (astropy ile bağımsız karşılaştırma dahil): [`docs/notes/ENVIRONMENT.md`](notes/ENVIRONMENT.md).

#### ADCS (`adcs/`, `fsw/`)
- **Dinamik:** `J ω̇ = τ_gg + τ_mtq − ω × (Jω + h_rw) − τ_rw`; kuaterniyon kinematiği
  `q̇ = ½ Ω(ω) q` (her adım normalize). Gravity-gradient tork `3μ/r³ · r̂_b × J r̂_b`.
- **RW:** tork komutu ±τ_max ile sınırlı, hız doygunluğu, viskoz + Coulomb sürtünme (arıza kancası),
  akım `I = τ/k_t + I_idle` → EPS yükü.
- **MTQ:** momentum boşaltma `m = −k (B × Δh)/|B|²`, dipol sınırı.
- **Sensörler:** gyro (ARW + bias random walk), magnetometre (gürültü + hizasızlık), güneş sensörü
  (birim vektör + geçerli bayrağı; tutulmada geçersiz), RW takometre.
- **Kestirim (v1):** gyro ile yayılım + güneş/mag TRIAD düzeltmesi (tamamlayıcı filtre).
  **v2 (esnek hedef):** MEKF. Kestirim, sensör arızalarının kontrol çevrimine taşınmasını sağlar.
- **Kontrol:** kuaterniyon PD (`τ = −Kp q_e,vec − Kd ω_e`); modlar: güneş yönelimi, nadir yönelimi,
  B-dot (SAFE'te).

#### EPS (`eps/`)
- **Panel gücü:** `P_i = η(T_i) · A_i · S · max(0, n̂_i·ŝ) · (1 − d_i) · (1 − ecl)`,
  `η(T) = η₀ [1 + β_T (T − 28 °C)]`, `d_i` = degradasyon (arıza kancası). Panel sıcaklığı ısıl modelden;
  açılır panel dizisinin ayrı düğümü yoktur, v1'de η(T) için +Z yüz düğümünün sıcaklığı kullanılır. Dizi ısıl olarak
  yalıtılmış kabul edilir: ne soğurduğu güneş +Z'ye eklenir ne de çekilen gücü +Z'den düşülür
  ([INTERFACES §4.3](INTERFACES.md), [THERMAL_MODEL](notes/THERMAL_MODEL.md) §2).
- **Batarya:** Li-ion eşdeğer devre: OCV(SoC) eğrisi + R_int(T) + tek RC çifti; kapasite fade ve
  direnç artışı arıza kancası. SoC gerçek değer ve **coulomb sayacı tahmini** (telemetri) ayrı.
- **Bus:** doğrudan enerji transferi + MPPT verimi; `P_net = η_mppt ΣP_i − ΣP_load`.
- **Yükler:** OBC (sabit), ADCS (RW + MTQ, dinamik), ısıtıcılar (termostat), faydalı yük, iletişim.
- **Güç dağılımı:** her yük kanalı için akım telemetrisi; kayıp güç → ilgili ısıl düğüme ısı.

#### Isıl (`thermal/`)
- **Toplanmış kapasite düğüm modeli**, 10 düğüm: 6 dış yüz (+X…−Z) + batarya, OBC, faydalı yük,
  RW grubu.
- Dış yüz: `α S A max(0,n̂·ŝ)(1−ecl) + albedo + Dünya IR − εσA T⁴ + Σ G_ij (T_j − T_i)`.
- İç düğüm: elektriksel kayıp gücü + iletim + iç ışınım (lineerleştirilmiş).
- Batarya ısıtıcısı: histerezisli termostat (ör. 5 °C açık / 10 °C kapalı); "ısıtıcı açık kaldı" arıza kancası.
- Entegrasyon: RK4, dt = 1 s (en küçük zaman sabiti ≫ 1 s olacak şekilde parametre kontrolü testte).

#### Faydalı yük (`payload/`)
- Zaman/hedef tabanlı görüntüleme takvimi (params'ta); görüntüleme sırasında FSW nadir yönelime geçer.
  → **Bağlaşım:** nadir yönelim panel açısını değiştirir, güç üretimi düşer, batarya deşarj olur.
- Güç/ısı talebi, dedektör sıcaklığı, veri tamponu doluluğu; yer istasyonu geçişlerinde downlink
  (iletişim gücü + tampon boşalması).
- Arıza kancaları: latch-up (akım sıçraması), dedektör aşırı ısınma.

#### FSW mod yöneticisi (`fsw/`)
```mermaid
stateDiagram-v2
    [*] --> NOMINAL_SUN
    NOMINAL_SUN --> IMAGING: takvim penceresi && SoC > 50%
    IMAGING --> NOMINAL_SUN: pencere bitti
    NOMINAL_SUN --> SAFE: SoC < 30% || onboard limit ihlali
    IMAGING --> SAFE: SoC < 30% || onboard limit ihlali
    SAFE --> NOMINAL_SUN: SoC > 60% && limitler normal (≥ 300 s)
```
SAFE: faydalı yük kapalı, ısıtıcı eşiği düşürülür, B-dot/güneş yönelimi. Onboard limit kontrolü
**kasıtlı olarak kaba** tutulur (gerçek uydulardaki OOL kontrolleri gibi) — "limit kontrolü" baz
çizgisinin neden yetersiz kaldığını göstermek için.

### 4.4 Bağlaşım matrisi (doğrulama testlerinin kontrol listesi)

| Kaynak → Hedef | Mekanizma |
|---|---|
| Yörünge → EPS | tutulma, güneş açısı → panel gücü |
| Yörünge → Isıl | güneş/albedo/IR akısı |
| ADCS → EPS | yönelim → panel geliş açısı; RW/MTQ akımı → yük |
| ADCS → Isıl | yüzey yönelimi → emilen akı; RW kayıp ısısı |
| EPS → Isıl | elektriksel kayıplar, ısıtıcı gücü |
| Isıl → EPS | panel η(T), batarya R_int(T) ve kapasite(T) |
| Faydalı yük → ADCS | görüntüleme → nadir yönelim |
| Faydalı yük → EPS/Isıl | güç talebi, ısı |
| EPS → FSW | SoC → mod geçişi (yük atma) |

Her satır için `tests/cpp/test_coupling_*.cc` veya Trick seviyesinde bir senaryo testi bulunur
(ör. "panel %50 degradasyon → SoC eğimi beklenen oranda düşer").

### 4.5 Determinizm ve RNG

- `common/rng.hh`: tek kök tohum (`params.json:seed`) → **alt sistem başına bağımsız akış**
  (SplitMix64 ile türetilmiş `std::mt19937_64`). Bir alt sisteme gürültü eklemek diğerlerinin
  dizisini değiştirmez.
- Aynı `params.json` + aynı commit + aynı imaj ⇒ **bit-aynı** CSV (CI'da kontrol edilir).
- Gerçek zaman kapalı (`trick.real_time_disable()`); hedef ≥ 200× gerçek zaman.

### 4.6 Trick entegrasyonu

- **Trick'in kullandığımız özellikleri:** job zamanlaması/sıralama, Python giriş dosyası ile parametre
  enjeksiyonu (`params.json` → sim değişkenleri), `trick.add_read` ile zamanlı olaylar, Data
  Recording (`DRAscii`, 1 Hz), checkpoint (hata ayıklama), variable server (canlı izleme, opsiyonel).
- **Kendi integratörümüz:** modeller kendi sabit adımlı RK4'ünü yapar (ADR-001). Trick `IntegLoop`
  kullanılmaz; böylece modeller Trick dışında birebir aynı sonuçla test edilir.
- **Trick'siz zamanlayıcı (T19):** `sim/models/system/Spacecraft`, `S_define`'daki job tablosunun kopyasıdır
  (host bağlaşım testleri, web sürümü). `make run-nominal` her koşuda Trick telemetrisini bu zamanlayıcıyla
  50 kanalda karşılaştırır; ikisi bit-aynıdır ([INTEGRATION](notes/INTEGRATION.md)). Veri kümesi yalnız Trick
  ile üretilir.
- **Monte Carlo:** Trick MC yerine kendi kampanya koşucumuz (ADR-003, T22): her koşu bağımsız süreç,
  `run_xxxxx/` dizini, tamamlanma işareti ile **kaldığı yerden devam** (laptop kapanmalarına dayanıklı).
  Koşunun bütün parametreleri tek dosyadan gelir (`params.json`): Trick'e `sim/Modified_data/campaign_params.py`,
  Trick'siz zamanlayıcıya `satood_run --params` uygular; `make run-campaign` ikisini bit düzeyinde karşılaştırır.
- **Başlangıç durumu:** her koşu, arızasız 15 yörüngelik bir ön koşunun bıraktığı durumdan başlar (ADR-011):
  periyodik ısıl / güç rejimi, rastgele yörünge fazı. Ayrıntı: [CAMPAIGN](notes/CAMPAIGN.md).

---

## 5. Hata enjeksiyon çerçevesi

Ayrıntılı aile tanımları ve OOD bölmeleri: [`FAULT_MODEL.md`](FAULT_MODEL.md). Uygulama, zaman semantiği ve
doğrulama: [`notes/FAULT_INJECTOR.md`](notes/FAULT_INJECTOR.md) (T20).

### 5.1 Veri modeli

```cpp
struct FaultSpec {               // sim/models/faults/include/FaultSpec.hh
    int    id;                   // koşu içi benzersiz
    int    family;               // FaultFamily enum (faults.yaml'dan üretilir)
    int    target;               // ChannelId (sensör, 0…49) veya ComponentId (bileşen, 100'den başlar)
    double t_onset;              /* (s) */
    double t_end;                /* (s) etkin aralık [t_onset, t_end); negatif = koşu sonuna kadar */
    double severity;             /* (--) işaretli, normalize şiddet, bkz. §5.3 */
    int    profile;              // bileşen aileleri: FP_STEP | FP_RAMP
    double p[4];                 // aile parametreleri (intermittent: p[0] olasılık; rampa: p[0] süre)
};
class FaultInjector {            // sim/models/faults/include/FaultInjector.hh
public:
    FaultSpec specs[8]; int n_specs;     // Trick input.py'dan doldurulur
    int  init();                                           // kayıtları doğrular; reddedilen sayısını döndürür
    void apply_component(double t, ComponentFaults& c);    // P20, 1 Hz
    void apply_sensor(double t, MeasurementFrame& m);      // P50, 10 Hz: sensörlerden sonra, FSW'den önce
    void label(double t, TelemetryBus& bus) const;         // P80: fault_active, id, family, target, severity
    bool write_events(double t_run_end) const;             // koşu sonu: events.json
};
```

### 5.2 Sensör katmanı aileleri (her ölçüm kanalına uygulanabilir)

| Aile | Uygulama (`y` = nominal ölçüm, `σ` = kanalın nominal gürültü/oynaklık ölçeği) |
|---|---|
| `bias` | `y + s·σ` (adım) |
| `drift` | `y + s·σ·(t − t₀)/τ_ref` (rampa, τ_ref = 600 s) |
| `stuck` | `y(t₀)` sabit: başlangıç karesindeki okuma (s kullanılmaz; süre parametresi) |
| `noise` | `y + (s)·σ·N(0,1)` ek gürültü |
| `scale` | `y + s·(y − y_ref)` (kazanç hatası; `y_ref` kalibrasyon noktası: 0, °C kanallarında 25 °C) |
| `intermittent` | her saniye olasılık p ile o saniye boyunca `y ± s·σ` (spike; dropout v2 adayı) |

### 5.3 Şiddet normalizasyonu (zorluk kontrolü)

Şiddet `s`, hedef kanalın **nominal koşulardan tahmin edilen ölçeği σ_c** cinsindendir
(`configs/channels.yaml:sigma_ref`, Faz 3'te nominal veri kümesinden yeniden hesaplanır). Böylece
"gyro bias s=3" ile "batarya akımı bias s=3" benzer görünürlükte olur ve aileler arası karşılaştırma
anlamlı hâle gelir. Bileşen arızalarında şiddet fiziksel parametrenin oransal değişimidir (ör. panel
η'sında %s kayıp).

### 5.4 Etiketleme

Her telemetri satırı için:
`fault_active ∈ {0,1}`, `fault_id`, `fault_family`, `fault_target`, `fault_severity`
(`t_since_onset` sütun değildir; olay listesinden türetilir). Aynı anda birden çok arıza etkinse satır en erken
başlayanı gösterir. Ayrıca koşu başına `events.json`: her arıza için `[t_onset, t_end)` aralığı ve parametreleri
(olay-tabanlı metrikler için).
**Not:** etiket "kök neden aktif"tir; bağlaşım üzerinden etkilenen kanallar ayrıca
`affected_channels` analizinde (Faz 3 EDA) türetilir, model girdisi değildir.

---

## 6. Veri kümesi (③)

```
data/satood-v1.0/
├── manifest.json            # sürüm, sim commit, Trick sürümü, imaj digest, kampanya hash, kanal listesi
├── runs/
│   └── run_00042/
│       ├── params.json      # tohum, yörünge, takvim, FaultSpec listesi
│       ├── telemetry.parquet# t + ~50 kanal (float32), 1 Hz
│       ├── labels.parquet   # t + etiket sütunları
│       ├── events.json
│       └── truth.parquet    # (opsiyonel) gerçek durum — SADECE analiz, model girdisi DEĞİL
└── index.parquet            # run_id, nominal/faulty, family, target, severity, β, süre, ...
```

- Koşu süresi: 2 yörünge ≈ 11 400 s (ilk 600 s ısınma/yerleşme, etiketsiz ve değerlendirme dışı). Koşu soğuk
  başlamaz: `params.json: initial` bir ön koşunun son durumudur (ADR-011).
- **v1.0 boyutu** (`configs/campaign/full.yaml`): standart rejim 300 nominal + 12 aile × 200 arızalı = 2 700 koşu
  (E1–E4), kaymış rejim (E5 testi: \|β\| 50°–70°, yoğun takvim) 60 + 12 × 20 = 300 koşu; toplam **3 000 koşu,
  ~4,7 GB Parquet** (ölçülen ~1,6 MB/koşu). Kaymış rejimin sayıları öneri, T32 / T54 ile kesinleşir.
  **small** reçetesi (~%10) geliştirme için; tam sürüm üretimi disk planı ile (bkz. risk R4): ham CSV koşu başına
  10–13 MB olduğu için koşucu partiler hâlinde koşturur, dönüştürür ve hamı siler (`make campaign … OUT=…`).
  Üretim süresi bu makinede (12 çekirdek, Trick) ~40 dk; ayrıntı docs/notes/CAMPAIGN.md.
- Ham koşu dizini (`raw/<run_id>/`, T22 → T23 sözleşmesi) ve dönüştürücünün denetimleri: docs/notes/DATA_PIPELINE.md.
- Yayın: Zenodo (DOI) + dataset card (`docs/DATASET_CARD.md`, Faz 3).

---

## 7. ML ve değerlendirme hattı (④)

### 7.1 Veri akışı

```mermaid
flowchart LR
    IDX[index.parquet] --> SPL[splits.yaml protokolü<br/>→ train/val/test run listeleri]
    SPL --> NORM[z-score istatistikleri<br/>SADECE train-nominal]
    NORM --> WIN[Sonu-hizalı pencereler<br/>L=128 s, stride 8 eğitim / 1 test]
    WIN --> M[Model]
    M --> S[pencere skoru → t anına atanır]
    S --> TH[eşik: val-nominal FAR hedefi]
    TH --> PF[kalıcılık filtresi k ardışık]
    PF --> ALARM[alarm zaman serisi]
    ALARM --> MET[metrikler]
```

### 7.2 Sızıntı önleme kuralları (CI'da test edilir)

1. Bölme **koşu seviyesinde**; aynı koşudan pencere iki kümede bulunamaz.
2. Normalizasyon istatistikleri, eşikler ve hiperparametre seçimi yalnız train/val ile.
3. OOD test aileleri **hiçbir** denetimli eğitim/validasyon koşusunda bulunmaz (validasyon dâhil!).
4. `truth.parquet` ve `labels.parquet` sütunları hiçbir model girdisine giremez (şema seviyesinde engel).

### 7.3 Modeller

| Aile | Model | Eğitim verisi | Anomali skoru |
|---|---|---|---|
| Klasik | Limit kontrolü (statik min/max ± pay) | train-nominal | ihlal büyüklüğü |
| Klasik | Isolation Forest (pencere istatistikleri) | train-nominal | −score |
| Klasik | One-Class SVM (RBF, alt örneklenmiş) | train-nominal | −decision |
| Denetimsiz | LSTM-AE (enkoder-dekoder) | train-nominal | yeniden-kurma MSE (kanal-ağırlıklı) |
| Denetimsiz | Transformer-AE | train-nominal | yeniden-kurma MSE |
| Denetimli | 1D-CNN sınıflandırıcı | nominal + görülen aileler | `1 − p(nominal)`¹ |
| Denetimli | LSTM sınıflandırıcı | nominal + görülen aileler | `1 − p(nominal)`¹ |
| Denetimli | GBDT (pencere öznitelikleri) | nominal + görülen aileler | `1 − p(nominal)`¹ |

¹ Kodda log-oran olarak: `log(1 − p₀) − log p₀`. Monoton dönüşüm, sıralama aynı → AUROC/AUPRC ve FAR eşiği aynı;
ama `1 − p₀` float'ta iki uçta da doyar (p₀ → 1'de 0'a, p₀ → 0'da 1'e), log-oran doymaz (T44,
docs/notes/SUPERVISED.md). Eşdeğerlik yalnız **sıra** eşdeğerliğidir: kalıcılık filtresinin yumuşatması (T45) ve
varsa skor birleştirme log-oran uzayında yapılır; `1 − p₀` uzayında aynı alarmları vermez.

Denetimli modeller ayrıca aile sınıfını kestirir (teşhis); OOD'de bu tahmin zorunlu olarak yanlıştır,
bu yüzden **tespit** değerlendirmesi ikili skorla, **teşhis** ayrıca (yalnız ID) raporlanır.
Esnek hedef: denetimli modele max-softmax / enerji tabanlı OOD skoru eklenerek "bilinmeyen arıza"
tespiti (hibrit).

### 7.4 Eşik ve alarm

- Eşik: val-nominal koşularda **hedef yanlış alarm oranını** (varsayılan 1 alarm / 24 saat) aşmayan en küçük
  değer; oran eşik + kalıcılık filtresinden **sonra** sayılan alarm segmentleriyle ölçülür (ADR-010,
  `docs/notes/ALARMS.md`). Tüm yöntemler aynı FAR hedefiyle → adil.
- Kalıcılık: k ardışık eşik üstü (varsayılan k = 5 s); alarm → olay eşleme §EVALUATION.
- Eşiksiz metrikler (AUROC, AUPRC) ayrıca raporlanır.

### 7.5 Deney koşucusu

`python -m satood.experiments run experiments/E2_lofo.yaml` →
`results/<deney>/<model>/<fold>/<seed>/{metrics.json, scores.parquet, config.yaml, git.txt}`.
Her sonuç; veri kümesi sürümü, kod commit'i ve tohumla etiketlenir. `satood.experiments report`
tüm sonuçları tablolara/şekillere toplar (bildirideki her sayı buradan, elle kopyalama yok).

---

## 8. Ortam ve araçlar

| Katman | Araç |
|---|---|
| Simülasyon | NASA Trick **25.1.1** (Docker imajı `satood/trick:25.1.1`, headless) |
| C++ | C++17, g++ (Ubuntu 24.04), CMake + GoogleTest (Trick'siz model testleri) |
| Python | 3.12, `uv`, PyTorch, scikit-learn, pandas/pyarrow, PyYAML, matplotlib |
| Kalite | ruff, pytest, clang-format; GitHub Actions CI |
| Bildiri | LaTeX `IEEEtran` (Overleaf ↔ `paper/` senkron) |
| Donanım | Ek donanım yok: CPU ile simülasyon; eğitim yerel GPU veya Colab |

Komutlar `Makefile` üzerinden: `make image`, `make shell`, `make sim`, `make test-cpp`, `make test-py`,
`make codegen`, `make dataset-small`.

---

## 9. Riskler

| # | Risk | Etki | Önlem |
|---|---|---|---|
| R1 | Trick öğrenme eğrisi / derleme sorunları | Faz 1 gecikir | Docker imajı sabit; modeller Trick'siz test edilir; erken "hello sim" |
| R2 | Simülasyon gerçekçilik eleştirisi (hakem) | Bildiri zayıflar | Parametre kaynakları belgelenir; V&V testleri; opsiyonel gerçek veri (ESA-ADB/SMAP) akıl sağlığı deneyi |
| R3 | Aileler arası zorluk farkı gap'i baskılar | AS cevabı belirsiz | σ-normalize şiddet; ID/OOD aynı şiddet dağılımı; LOFO çapraz katlama |
| R4 | Disk (hostta ~15 GB boş) | Tam veri kümesi üretilemez | small reçete; float32 + zstd; tam üretim harici disk/Drive |
| R5 | Laptop ani kapanmaları | Uzun kampanyalar yarıda kalır | Koşu başına atomik çıktı + resume; eğitimde checkpoint |
| R6 | İki kişilik ekipte darboğaz | Bekleme | Şema-öncelikli sözleşmeler + mock veri; haftalık senkron |
