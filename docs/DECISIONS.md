# Mimari Karar Kaydı (ADR)

Yeni karar: en alta `ADR-NNN` ekle, PR'da diğer kişinin onayını al. Eski kararlar silinmez,
"Yerini aldı: ADR-NNN" diye işaretlenir.

## ADR-001 — Modeller Trick'ten bağımsız C++; Trick zamanlama/kayıt/giriş için
**Durum:** Kabul (2026-10-22)
**Bağlam:** Trick `IntegLoop` + `derivative/integration` job'ları kullanılabilir, ancak bu modelleri
Trick çalışma zamanına bağlar ve Trick'siz birim test yapılamaz.
**Karar:** Her model kendi sabit adımlı RK4'ünü içeren düz bir C++ sınıfıdır (`init()`, `step(dt)`).
Trick; job sıralaması, Python giriş dosyası, zamanlı olaylar, Data Recording ve checkpoint için
kullanılır. Modeller Trick ICG uyumlu başlık yorumları taşır.
**Sonuç:** + CMake/GoogleTest ile hızlı test, + Büşra Trick kurmadan model geliştirebilir,
− Trick'in değişken adımlı integratörlerinden yararlanılmaz (sabit adım bu problem için yeterli).

## ADR-002 — Şema-öncelikli telemetri sözlüğü ve kod üretimi
**Durum:** Kabul (2026-10-22)
**Karar:** `configs/channels.yaml` tek doğruluk kaynağıdır. `scripts/gen_channels.py`
→ `sim/models/telemetry/include/channels_gen.hh` (ChannelId enum + meta) ve
`python/satood/schema_gen.py` üretir. Üretilmiş dosyalar commit edilir; CI tutarlılığı kontrol eder.
**Sonuç:** C++ ve Python arasında kanal adı/sırası/birim uyuşmazlığı imkânsız hâle gelir.

## ADR-003 — Trick Monte Carlo yerine kendi kampanya koşucumuz
**Durum:** Kabul (2026-10-22)
**Karar:** Python üreteci her koşu için `params.json` yazar; genel `RUN_campaign/input.py` bunu okur.
Koşucu `concurrent.futures` ile N paralel `S_main` süreci başlatır; her koşu geçici dizine yazar,
bitince atomik `rename` ile `run_xxxxx/` olur → yarıda kalanlar tekrar koşar.
**Sonuç:** + Determinizm ve resume basit, + Trick sürümünden bağımsız; − Trick MC'nin dağıtık
(çok makine) özelliği kullanılmaz (gerek yok).

## ADR-004 — Depolama: Parquet (float32, zstd), koşu-seviyesi dosyalar
**Durum:** Kabul (2026-10-22)
**Karar:** Trick `DRAscii` CSV → dönüştürücü → Parquet. HDF5 (Trick DRHDF5) kullanılmaz (Docker
imajında HDF5 bağımlılığı yok, Python tarafında Parquet daha pratik).

## ADR-005 — Şiddet, kanalın nominal ölçeği (σ_ref) cinsinden
**Durum:** Kabul (2026-10-22)
**Karar:** Sensör arızalarının şiddeti `s·σ_ref` ile uygulanır; `σ_ref` Faz 3'te nominal veri
kümesinden kanal başına (fark-serisi std'si, sağlam tahmin) yeniden hesaplanır ve `channels.yaml`'a
yazılır. Bileşen arızalarında oransal parametre değişimi.
**Sonuç:** Aileler/kanallar arası zorluk karşılaştırılabilir → genelleme farkı yorumlanabilir.

## ADR-006 — Ana metrik: composite F1 @ sabit FAR; point-adjust yok
**Durum:** Kabul (2026-10-22)
**Karar:** EVALUATION_PROTOCOL'a bakınız. Tüm yöntemler aynı val-nominal FAR hedefiyle eşiklenir.

## ADR-007 — Depo özel (private) başlar, bildiri gönderiminde herkese açık
**Durum:** Kabul (2026-10-22)
**Karar:** Yayın öncesi bulguların erken ifşasını önlemek için GitHub deposu private başlar;
bildiri gönderimi / v1.0 etiketinde public yapılır (`gh repo edit --visibility public`).

## ADR-008 — Hedef konferans: PHM Society 2027
**Durum:** Kabul (2026-10-24, Furkan; öneri: Büşra, T06 / PR #49)
**Bağlam:** Adaylar `docs/notes/VENUES.md`'de resmî kaynaklarla karşılaştırıldı. RAST'ın 2027 baskısı yok,
IEEE Aerospace 2027 kapandı, SİU 2027 (1 Şub 2027) mevcut planla yetişmiyor.
**Karar:** 1. tercih **PHM Society Annual Conference 2027** (27–29 Eyl 2027, Long Beach): özet
**29 Kas 2026** (görev T64), tam bildiri **18 Nis 2027** — F5/F6 takvimi kaymaz (bildiri planda 11 Nis).
Yedek: IEEE Aerospace 2028 (IEEE formatı; tarihler duyurulunca) veya IAC 2027 (özet 28 Şub 2027).
**Sonuçlar:**
- PHM şablonu IEEEtran değil (PHM LaTeX sınıfı, APA atıf). Bölüm yapısı korunur; T60/T61 başında
  `paper/` PHM şablonuna geçirilir, `refs.bib` aynen kullanılır.
- ⚠️ Proje önerisi çıktıyı "IEEE formatında bildiri" olarak tanımlıyor. PHM kabul edilirse proje
  raporu için IEEE formatlı bir sürüm (aynı içerik, IEEEtran iskeleti hazır) ayrıca üretilebilir ya da
  yedek olarak IEEE Aerospace 2028 hedeflenir; danışman/fon kurumu gerekliliği teyit edilmeli.
- SİU'ya aynı içerik eşzamanlı gönderilemez (SİU kuralı); ayrı, dar kapsamlı bir bildiri haftalık senkronda değerlendirilir.

## ADR-009 — İletişim (verici) faydalı yük modelinin parçası (T17)
**Durum:** Kabul (2026-10-25; PR #50 incelemesinde Büşra'nın sorusu üzerine)
**Bağlam:** `LOAD_COMMS` ve `com.tx_on` için üretici tanımlı değildi. Seçenekler: FSW (T18) karar verip
`ModeCommand`'a koysun, ya da faydalı yük modeli (T17) sahiplensin.
**Karar:** T17 "faydalı yük + iletişim" modeli; yer istasyonu geçiş takvimi (params), verici açık/kapalı,
`demand.power[LOAD_COMMS]`, `com.tx_on` kanalı ve tampon boşaltma tek modelde. FSW yalnız mod üzerinden kısıtlar:
`ModeCommand.mode == MODE_SAFE` iken verici kapalı.
**Gerekçe:** downlink tamponu boşaltır (veri tamponu T17'de) → aynı modelde tutarlı; T18 8. haftada gelirken T17
3. haftada başlayabilir (FSW'ye bağımlılık yok); T17 talimatı downlink ve 4 W iletişim gücünü zaten içeriyordu.
**Sonuç:** `PayloadRequest.downlink_window` FSW için bilgidir (verici kararı değil). İleride SAFE'te düşük güçlü
işaret (beacon) istenirse T17'de bir parametreyle eklenir.

## ADR-010 — Eşik bütün alarm hattı üzerinden ayarlanır (T45)
**Durum:** Kabul (2026-12-14; öneri Furkan 2026-12-11, onay Büşra, PR #84 incelemesi)
**Bağlam:** ADR-006 "tüm yöntemler aynı val-nominal FAR hedefiyle eşiklenir" der; ARCHITECTURE §7.4 eşiği "hedef FAR'ı
sağlayan skor yüzdeliği" olarak tarif ediyordu. Oysa FAR alarm **segmenti** / saat olarak ölçülür (T46) ve alarm,
eşikten sonra kalıcılık filtresinden (k = 5 s) geçer. Filtre dikenli bir skorun tek saniyelik aşımlarını siler, yavaş
değişen bir skorun aşımlarını silmez: aynı skor yüzdeliği iki yöntemi farklı gerçek FAR'a ayarlar.
**Karar:** τ, val-nominal koşularda **eşik + kalıcılık filtresinden sonra** sayılan alarm segmentleri bütçeyi
(⌊hedef × süre⌋) aşmayacak biçimde seçilir: τ* = her τ' ≥ τ için bütçe aşılmayan en küçük τ; yani segment sayısının
tekdüze zarfı S̄(τ) = max_{τ' ≥ τ} S(τ') bütçeyi aşmaz. "Her τ' ≥ τ" şartı,
segment sayısı eşikte tekdüze olmadığı için gerekir (çok düşük eşikte koşu başına tek segment kalır; hep alarm veren
dedektör "az alarm" vermiş görünürdü).
**Sonuçlar:**
- Yöntemler ölçülen FAR tanımıyla aynı hedefe ayarlanır; test-nominal FAR ana tabloda eşik doğrulaması olarak kalır.
- Ölçülebilen en küçük FAR 1 segment / val-nominal süresidir; süre 24 saatten kısaysa bütçe 0 olur ve τ "doğrulamada
  hiç alarm yok" eşiğine iner. **Bütçe 0'da test FAR hedefi aşabilir** (mock, Isolation Forest, 1 / gün hedefi:
  doğrulamada 0 segment, test-nominal'de 2,02 / gün; #84 incelemesi). Gerçek veri kümesinde (T30) val-nominal süresi
  yüzlerce saat olacağı için küçülür; yetersiz kalırsa uç değer (POT) dışkestirimi ayrı iş.
- Kalıcılık k ve yumuşatma penceresi eşikten önce sabitlenir; değişirlerse eşik yeniden ayarlanır (T47).

## ADR-011 — Koşular arızasız bir ön koşunun bıraktığı durumdan başlar (T22)
**Durum:** Kabul (Furkan, 2026-12-21); Büşra'nın onayı T22 PR incelemesinde (#22'de "karar birlikte verilmeli" diye
açılmıştı)
**Bağlam:** Modeller 20 °C ve SoC 0,80'den başlıyor; ısıl periyodik rejime ~10 yörüngede varılıyor (T19 bulgusu,
INTEGRATION.md). İki yörüngelik koşu baştan sona geçiş rejimindeydi: iç düğümler tek yönde soğuyor (batarya 20 → 5 °C),
SoC doluyordu. Arızalar yalnız t ≥ 1 200 s'de başladığı için bir dedektör "koşunun neresindeyiz"i sıcaklıktan okuyup
arıza olasılığına bağlayabilirdi; ısıl arızaların imzası da bu eğilimin üstüne binerdi. Aynı nedenle tutulma her
koşuda aynı saniyelere düşüyordu (yörünge fazı sabit).
**Seçenekler:** (a) başlangıç sıcaklıklarını β'ya göre bir denge tablosundan vermek; (b) her koşudan önce ön koşu;
(c) koşuyu uzatmak. (a) takvimi, fazı ve ısıtıcının çevrimdeki yerini tabloya sığdıramaz; (c) veri kümesini büyütür
ama geçiş rejimini içinde bırakır.
**Karar:** (b). Her koşudan önce aynı uydu, aynı yörünge ve aynı tür takvimle 15 yörüngelik **arızasız ön koşu**
yapılır; ön koşu koşunun başladığı yörünge fazında biter ve son durumu `params.json: initial` olarak yazılır.
Aktarılan: düğüm sıcaklıkları, SoC, teker hızları, gerçek yönelim ve hız, **uçuş yazılımı kestiricisinin yönelim ve
gyro sapması kestirimi**. Yörünge fazı koşu başına rastgeledir; takvim yörünge öğlesine göre kurulur. Ön koşu
Trick'siz zamanlayıcıyla, yayınlanan veri kümesinde Trick imajının içinde yapılır.
**Sonuçlar:**
- Koşu boyunca iç düğüm sıcaklıklarının kayması > 5 K'den < 0,3 K'e iniyor (batarya termostat çevrimiyle < 1 K);
  tutulmanın koşu içindeki yeri düzgün dağılıyor. Maliyet koşu başına 1,6 s.
- `params.json` koşuyu tek başına belirler: başlangıç durumu dosyadadır, koşuyu yeniden üretmek için ön koşu gerekmez.
  Ön koşunun kendisi derleyiciye ve libm'e son bitte bağlıdır; imaj sabit olduğu için dosya da sabittir.
- Kestirici durumu aktarılmazsa tutulmada başlayan arızasız koşu SAFE'e giriyor (güneş doğana kadar yönelim çözümü
  yok; 300 s'lik gemideki yönelim limiti). Aktarılan durum listesi bu yüzden "ısınmadan uzun süren her şey"dir.
- Coulomb sayacı gerçek SoC'den, veri tamponu boş başlar; birikmiş sayaç hatası veri kümesinde yoktur.
- **Dengedeki nominal işletim T16–T21 ölçümlerinden farklı:** ısıtıcı görev oranı %7 değil %31–56 (standart rejim),
  batarya termostat bandında çevrim yapıyor. Aile imzaları ve `sigma_ref` bu rejimde yeniden ölçülmeli (T30, T31).
- Ayrıntı, ölçümler ve sağlık ölçüleri: docs/notes/CAMPAIGN.md §4.
