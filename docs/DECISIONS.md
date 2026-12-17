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
**Durum:** Değiştirildi (2026-12-18) — ilk karar: Kabul (2026-10-22)
**İlk karar:** Yayın öncesi bulguların erken ifşasını önlemek için GitHub deposu private başlar;
bildiri gönderimi / v1.0 etiketinde public yapılır (`gh repo edit --visibility public`).
**Değişiklik (2026-12-18, Furkan):** depo **herkese açık** yapıldı. Neden: GitHub Actions hesabın fatura sınırına
takıldığı için CI 12 Kasım'dan beri hiçbir işi başlatmıyordu ("recent account payments have failed or your spending
limit needs to be increased"); herkese açık depolarda standart Actions koşucuları ücretsiz. Geçişten hemen sonra açık
yedi PR dalının hepsinde CI yeniden koştu ve yeşil.
**Geçişten önce bakılanlar:** bütün git geçmişinde (her dal) gizli anahtar, token, `.env` / anahtar dosyası yok;
`web/.vercel` ve `.claude/settings.local.json` git dışı; lisans Apache-2.0.
**Sonuçlar:**
- Kod, belgeler, issue ve PR tartışmaları artık herkese açık. Commit üstverisindeki e-posta adresleri (ikimizin) ve
  `paper/phm2027_abstract.md`'deki yazar satırı da görünür.
- İlk kararın gerekçesi (bulguların erken ifşası) şu an için boş: depoda henüz deney sonucu yok. **F5'ten (T50+)
  itibaren sonuçların depoya nasıl gireceği ayrıca kararlaştırılmalı** (ör. `results/` bildiri gönderimine kadar git
  dışında kalır, yalnız kod ve protokol açık olur). Açık konu; ikimizin kararı.
- T63 "depoyu aç" adımını artık içermiyor: geriye v1.0 etiketi ve Zenodo DOI kalıyor.
- Geri alınabilir mi: görünürlük tekrar private yapılabilir, ama bu arada alınmış kopya ve çatallar geri gelmez.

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

