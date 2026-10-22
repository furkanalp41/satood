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
