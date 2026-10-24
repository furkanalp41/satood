# Trick primer — ortak not (T04)

Her kişi kendi bölümünü ekler; başkasının bölümünü düzenlemeyin.

## Büşra

Ortam: macOS (Apple Silicon), Docker Desktop, `make pull` ile `satood/trick:25.1.1`. Tutorial:
resmî Trick tutorial'ı, `SIM_cannon_analytic` → Data Recording (repo dışında, `~/trick-tutorial`).

### Kavramlar ve SatOOD'daki karşılıkları

| Kavram | Ne demek | SatOOD'da |
|---|---|---|
| **S_define** | Sim'in tanımı: hangi sim object'ler var, hangi fonksiyon ne zaman çağrılır. `##include` ile tipler ICG'ye tanıtılır. `trick-CP` bunu okuyup `S_main_*.exe` üretir. | `sim/S_define` — `env` (yörünge) ve `tlm` (telemetri) |
| **Sim object** | `Trick::SimObject`'ten türeyen sınıf; üyeleri modeller, kurucusu job listesi. Değişken yolu `nesne.üye.alan` (ör. `dyn.cannon.pos[0]`, `env.orbit.use_j2`). | `EnvSimObject env`, ileride ADCS/EPS/Isıl/Faydalı yük nesneleri |
| **Job sınıfları** | `default_data` → (input.py) → `initialization` bir kez; `(dt, "scheduled")` her dt'de; `shutdown` sonda. | `("initialization") orbit.init()`, `(1.0, "scheduled") orbit.step(1.0)` |
| **Faz öneki `P<n>`** | Aynı adımdaki job'ların sırası: küçük n önce; aynı n'de S_define'daki sıra. | P10 env → P20 bileşen arızası → P30 fizik → P40 sensör → P50 sensör arızası → P60 FSW → P70 faydalı yük → P80 paketleme (ARCHITECTURE §4.2) |
| **input.py** | Python; derleme gerektirmez. Sim değişkenlerine doğrudan atama, `trick.stop()`, `trick.exec_set_software_frame()`. | `sim/RUN_nominal/input.py`; ileride kampanya `params.json`'ı buradan okunacak (ADR-003) |
| **Zamanlı olay `trick.add_read(t, "kod")`** | Sim zamanı t'ye gelince Python satırını çalıştırır. | Arızaları belirli anda başlatmanın doğal yolu; J2 deneyinde kullandım |
| **Data Recording** | Grup (`DRAscii`/`DRBinary`) + `set_cycle` + `add_variable(yol, alias)` + `add_data_record_group`. Çıktı `RUN_*/log_<grup>.csv` (+ `.header`'da birimler). | `Modified_data/telemetry_dr.py` (channels.yaml'dan **üretilir**), 1 Hz, `tlm.bus.value[i]` → kanal adı alias'ı |
| **ADR-001** | Modeller Trick'siz düz C++ (`init/step`, kendi RK4'ü); Trick yalnız zamanlama/giriş/kayıt. | EPS/ısıl modellerimi `make test-cpp` ile host'ta test edebilirim |

### Gözlemler

- **Nominal koşu:** `log_telemetry.csv` 56 sütun (zaman + 50 kanal + 5 etiket) ve 11 401 veri satırı —
  Trick hem t=0'ı hem t=11400'ü kaydediyor (T04 prompt'u 11 400 diyor; çit direği farkı).
  Ortalama yarıçap 6873 km, çıkan düğümler arası 5672,7 s (Kepler: 5671 s). Hız ≈ 16 800× gerçek zaman.
- **Sıralama DR'ı etkiler:** `log_orbit.csv`'nin t=0 satırı *bir adım sonrasının* durumunu gösteriyor
  (r_y = −980 m = v_y·1 s). Çünkü aynı adımda önce P10 `orbit.step()` koşuyor, DR sonra kaydediyor.
  Telemetri yorumlarken "bu örnek hangi job'dan sonra alındı" sorusu önemli.
- **J2 deneyi** (`add_read(100, "env.orbit.use_j2 = 0")`, sonra geri alındı): J2 kapalıyken
  vis-viva *a* sabit; J2 açıkken *a* yörünge başına iki kez ~19 km salınıyor ve RAAN 2 yörüngede
  +0,130° kayıyor — güneş-eşzamanlı yörüngenin beklediği 0,9856°/gün ile birebir. Konum farkı
  2 yörünge sonunda 61 km.
- **Determinizm:** Aynı input.py ile iki koşunun `log_orbit.csv`'si byte byte aynı (SIM-13 için temel).
- **Cannon tutorial:** çarpma t = 5,096839959 s, x = 220,699644186 m (tutorial ile aynı); DR'dan
  tepe noktası y = 31,855 m ≈ v₀ᵧ²/(2g).

### Karşılaşılan sorunlar ve çözümleri

- `uv`/`gh` yoktu, `brew install uv gh`. Zip indirmek yerine `gh repo clone` (git akışı için şart).
- Docker daemon kapalıydı → Docker Desktop'ı açmak yeterli.
- Apple Silicon'da imaj `linux/amd64` → emülasyonla çalışıyor (platform uyarısı zararsız; doğrudan
  `docker run` için `--platform linux/amd64`). Derleme ~30 s, nominal koşu ~4 s.
- `trick-dre` GUI'si başsız konteynerde açılmaz → DR dosyasını elle yazdım (`DRBinary` ve
  karşılaştırma için `DRAscii`; `.trk` ikili, CSV'yi pandas doğrudan okur).
- Grafik için matplotlib projede yok → `uv run --with matplotlib` (projeye bağımlılık eklemeden).

## Furkan

Ortam: Ubuntu 24.04 (Linux host), imaj `docker/Dockerfile.trick`'ten kaynaktan derlendi ve GHCR'ye
yüklendi (`make pull`). Tutorial `SIM_cannon_analytic` → Data Recording, repo dışında: çarpma
t = 5,09683995922528 s, x = 220,6996441856 m — analitik `2·v₀ sin30°/g` ve Büşra'nın sonucuyla aynı.

> Şeffaflık: Bu bölüm Furkan'ın Claude Code oturumunda, projedeki altyapı çalışmasından çıkarılarak
> hazırlandı. Kontrol sorularının cevapları Furkan'ın kendi cevapları olarak issue #5'e eklenecek.

### Büşra'nın bölümünü tamamlayan dersler (altyapı tarafı)

| Konu | Ne oldu | Ders / SatOOD'daki karşılığı |
|---|---|---|
| **Zaman semantiği** | Cannon modeli durumu t anında *değerlendirir* (analitik çözüm) → DR kaydı doğru ana ait. Yörünge modelimiz ise t anında [t, t+dt] *ilerletiyordu* → "t=0" satırı t=1 s durumunu taşıyordu (Büşra'nın bulgusu, r_y = −980 m = v_y·1 s). | Durumu ilerleten job'lar `(dt, dt, "scheduled")` ile t=dt'den başlar ve [t−dt, t]'yi entegre eder; anlık job'lar t=0'dan. `make run-nominal` sonundaki duman testi t=0 kaydının başlangıç durumu olduğunu denetler ([INTERFACES §2](../INTERFACES.md)). |
| **Faz + sınıf + sıra** | Aynı anda: önce job'lar (P küçükten büyüğe, eşitse S_define sırası), DR en sonda. | Arıza enjektörü sensörlerden sonra (P50), FSW'den önce (P60): bozuk ölçüm kontrol çevrimine girer. |
| **ICG ne görür?** | `double value[CH_COUNT]` (enum boyutlu dizi) ICG'den geçti; `constexpr` meta tablosu `ICG: (No)` ile gizlendi. PURPOSE alanında iç içe parantez ve ASCII dışı karakterden kaçındık. | Trick'in okuyacağı üyeler düz tip/dizi + `/* (birim) */`; yardımcı tipler (`Vec3`, `Quat`, `Mat3`) `ICG: (No)` başlıklarda. |
| **Trick derlemesi bellek ister** | `make -j12` ICG'nin clang/LLVM derlemesinde OOM → cc1plus öldürüldü. | Dockerfile `MAKE_JOBS=4` (RAM < 16 GB: 2). |
| **`--no-install-recommends`** | `pkg-config` gelmedi → `configure: error`. | Trick CI'ın bağımlılık listesi kaynak alındı, eksik paketler açıkça eklendi. |
| **Locale** | Konteyner POSIX locale'inde Python `open()` ASCII okur → Türkçe yorumlu `telemetry_dr.py` `exec` edilirken `UnicodeDecodeError`, sim "Input Processor error" ile durdu. | İmajda `LANG=C.UTF-8`; input dosyaları `encoding="utf-8"` ile açar. |
| **DR alias** | `add_variable("tlm.bus.value[3]", "adcs.mag_x")` → CSV başlığı kanal adı; birimler `.header`'da. | `telemetry_dr.py` `channels.yaml`'dan üretilir; elle değişken eklenmez. |
| **trick-CP çıktıları** | `build/`, `S_source.*`, `DP_Product/`, `trick.zip`, `RUN_*/log_*` her derleme/koşuda oluşur. | Hepsi `.gitignore`'da; `DP_Product` bir kez yanlışlıkla commit'e girmişti. |

### Kontrol soruları (Furkan cevaplayacak — issue #5)
1. Aynı adımda P30 ile P60 hangi sırayla çalışır, DR ne zaman kaydeder?
2. Bir değişkeni DR'a nasıl eklersin; SatOOD'da neden elle eklemiyoruz?
3. Neden modelleri Trick'siz test ediyoruz — hangi hatayı Trick'li testte ayırt etmek zor olurdu?
