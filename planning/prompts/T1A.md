---
id: T1A
detail: full
---
# T1A — Simülatör V&V: bağlaşım testleri + fiziksel akıl sağlığı defteri

**Sahip:** Büşra · **Faz:** F1 · **Ağırlık:** 🟠 · **Tahmin:** 4 gün · **Bağımlılık:** T19

## Amaç
SIM-11'i kapatmak: ARCHITECTURE §4.4 bağlaşım matrisinin **her satırı** için, bağlaşık sistem (`Spacecraft`) üzerinde
en az bir test. Ayrıca nominal koşunun fiziksel akıl sağlığını grafiklerle gösteren bir defter. Furkan'ın
ADCS/FSW/entegrasyon kodunu Büşra'nın, Büşra'nın EPS/ısıl/faydalı yük kodunu bağlaşık bağlamda sınamak bir
**çapraz kontroldür**: birim testleri her modeli tek başına sınıyor, burada modeller arasındaki okları sınıyoruz.

## Yöntem: aynı tohumlu karşı-olgusal (counterfactual) test
Her bağlaşım satırı için iki koşu: **referans** ve **müdahale** (yalnız kaynak tarafta tek bir şey değişir; tohum,
başlangıç durumu ve diğer her şey aynı). Hedef tarafta beklenen **yön** ve mümkünse **büyüklük** (elle hesap ya da
model denklemi) sınanır. Aynı tohum sayesinde fark yalnız müdahaleden gelir; gürültü testi bulandırmaz. Müdahale,
mümkünse arıza kancalarıyla (`component_fault_hook`, `sensor_fault_hook`) ya da `Spacecraft` alanlarına
parametre olarak yapılır; model kaynağına test için kod eklenmez.

## Önce oku
docs/ARCHITECTURE.md §4 (özellikle §4.2 faz sırası, §4.4 matris), docs/INTERFACES.md (§3 P30 sırası, zaman
semantiği), docs/notes/INTEGRATION.md, docs/notes/{EPS,THERMAL,PAYLOAD}_MODEL.md, docs/notes/FSW_MODES.md,
`sim/models/system/Spacecraft.{hh,cpp}`, `tests/cpp/test_system.cc` (mevcut sistem testleri — tekrar etme),
CONTRIBUTING.md C++ kuralları ("ifade başına bir rastgele çekiş"); docs/REQUIREMENTS.md SIM-06..11.

## Teslimatlar
1. **`tests/cpp/test_coupling.cc`** — matrisin 9 satırı, satır başına ≥ 1 test (adlar satırı söylesin):

   | Satır | Müdahale | Beklenen (sınanacak) |
   |---|---|---|
   | Yörünge → EPS | tutulma girişi/çıkışı | panel gücü tutulmada 0, çıkışta geri gelir; β farkı (örn. 0° vs 60°) panel enerjisini/tutulma oranını beklenen yönde değiştirir |
   | Yörünge → Isıl | tutulma | yüz sıcaklıkları tutulmada düşer, güneşte yükselir; tutulmasız β'da gövde daha sıcak |
   | ADCS → EPS | (a) yönelim ofseti (görüntüleme/nadir vs güneş), (b) RW akımı | (a) panel gücü ≈ cos(geliş açısı) oranında düşer, (b) RW yükü `eps.adcs_current`'a ve yük toplamına geçer |
   | ADCS → Isıl | RW gücü artışı | `TH_RW` düğümü referanstan sıcak; yön ve mertebe |
   | EPS → Isıl | yük/ısıtıcı gücü, kayıplar | `heat_to_node` artışı ilgili düğümü ısıtır; ısıtıcı açıkken batarya ısınır |
   | Isıl → EPS | panel / batarya sıcaklığı | soğuk panelde η(T) daha yüksek → güç artar (β_T işaretiyle); soğuk bataryada R_int ↑ → aynı akımda gerilim düşümü ↑ |
   | Faydalı yük → ADCS | görüntüleme penceresi | pencere öncesi nadir dönüş başlar, pencerede yönelim hedefi nadir |
   | Faydalı yük → EPS/Isıl | görüntüleme / latch-up (C5) | `eps.payload_current` ↑, `TH_PAYLOAD` ve `pl.detector_temp` ↑ |
   | EPS → FSW | düşük SoC | SAFE'e giriş, yük atma, SoC > 0,60 + 300 s sonra çıkış (mevcut sistem testinden farklı açıdan: eşik ve süre) |
   | (örnek, §4.4) | panel %50 degradasyon (C1) | SoC eğimi beklenen oranda düşer (elle hesaplanan oran ± tolerans) |

   Ek: **P30 sırası testi** (#71 incelemesi): her 1 Hz adım sonunda `thermal.q_panel[TH_PX] == eps.panel_power[PANEL_PX]`
   — sıra bozulursa ısıl önceki adımın değerini görür.
2. **Mutasyon kanıtı:** her satır için en az bir mutasyon (ilgili bağlantıyı koparmak) testin kırıldığını
   göstersin; sonuçlar `docs/notes/VV.md` tablosunda (mutasyonlar commit edilmez).
3. **`docs/notes/VV.md`** — SIM-11 izlenebilirlik tablosu (satır → test adı → ne sınanıyor → mutasyon sonucu)
   ve SIM-06..10 için mevcut testlere işaretçi.
4. **Akıl sağlığı defteri** `notebooks/T1A_nominal_sanity.ipynb` (çıktısı temizlenmiş; CONTRIBUTING: defter sonuç
   üretmez, görselleştirir): `satood_run` ile 2 yörünge (ve 22 yörünge denge) koşusu → alt sistem başına grafikler
   (yörünge/tutulma, yönelim, güç/SoC, sıcaklıklar, faydalı yük çizelgesi, mod), her grafiğin altında
   "beklenen ne, görülen ne" notu. Sayısal kontrolleri yapan fonksiyonlar `python/satood/vv.py`'de, pytest ile
   sınanır; defter yalnız onları çağırıp çizer.
5. **#71 incelemesinden kalan iki iş:**
   - `THERMAL_MODEL.md` denge tablosunu bağlaşık `Spacecraft` koşusuyla (22 yörünge) yeniden üret; sabit-ısı
     tablosu "model tek başına" olarak kalsın, yanına "bağlaşık sistem" tablosu.
   - t = 0'da `pl.state` STANDBY iken `eps.payload_current` 0 tutarsızlığı: `Payload::init` başlangıç talebini
     yazsın ya da EPS başlangıç talebi faydalı yükten sonra okunsun (hangisi INTERFACES'e uygunsa; gerekirse Furkan'a sor).

## Testler / Kabul ölçütleri
- [ ] Matrisin 9 satırının her biri için ≥ 1 test `test_coupling.cc`'de, hepsi yeşil (`make test-cpp`, macOS + Linux).
- [ ] Her test için ≥ 1 mutasyon testi kırıyor; sonuçlar VV.md'de.
- [ ] Testler hızlı: `test_coupling.cc` toplam < 10 s (Release).
- [ ] `python/satood/vv.py` + pytest; defter temiz çıktılı, `uv run --with jupyter` ile baştan sona koşuyor.
- [ ] THERMAL_MODEL bağlaşık tablo + t = 0 tutarlılığı düzeltildi (sistem testi `TimeZeroTelemetryIsTheInitialState` genişletildi).
- [ ] `make check` yeşil (CI çalışmıyorsa yerel çıktı PR'a eklenir).
- [ ] Furkan'ın PR onayı.

## Teslim
Dal: `feat/T1A-coupling-vv-busra` · `Closes #18` · İnceleyen: @furkanalp41.
