# Hedef konferans analizi (T06)

Tüm tarih ve kurallar **resmî konferans sayfalarından** alındı; erişim tarihi **2026-10-22**. Resmî sayfada
olmayan bilgi "duyurulmadı" olarak yazıldı. Arama motorları yalnız resmî adresi bulmak için kullanıldı.

Proje takvimi (tasks.yaml): F5 deneyler 2027-02-08 → 2027-03-15 · F6 bildiri 2027-02-22 → 2027-04-11.

## Adaylar

| Konferans | Tarih / yer | Gönderim son tarihi | Sayfa | Dil | Format | Hakemlik | İndeks | Kaynak |
|---|---|---|---|---|---|---|---|---|
| **IEEE SİU 2027** (35.) | 4–7 Tem 2027, İstanbul Medipol Üni. | **Bildiri 1 Şub 2027**; kabul 30 Nis; son sürüm 24 May; özel oturum önerisi 16 Kas 2026 | ≤ 4 | **Türkçe** (İngilizce yalnız yazarlardan biri anadili Türkçe değilse) | IEEE 2 sütun A4, anonim Türkçe şablon, CMT | Çift kör | IEEE Xplore'a gönderilmesi "planlanmaktadır" | [siu2027.medipol.edu.tr](https://siu2027.medipol.edu.tr/), [/yazarlar](https://siu2027.medipol.edu.tr/yazarlar) |
| **RAST 2027** | **2027 baskısı yok.** Seri iki yılda bir; son baskı RAST2026 (13–15 May 2026, İstanbul) | 2027/2028 duyurulmadı (RAST2026: 15 Mar → 19 Mar 2026) | 6 (RAST2026) | İngilizce (RAST2026) | IEEE konferans şablonu (RAST2026) | Hakemli; kör/değil duyurulmadı | IEEE Xplore (RAST2026) | [rast.org.tr](https://rast.org.tr/), [RAST2026 CFP](https://rast.org.tr/docs/RAST2026_CFP.pdf) |
| **IEEE Aerospace 2027** (48.) | 6–13 Mar 2027, Big Sky, MT | **Kapandı:** özet 1 Tem 2026, bildiri 2 Eki 2026 | 6–20 | duyurulmadı | Aeroconf şablonu | Hakemli; kör/değil duyurulmadı | IEEE Xplore | [aeroconf.org/key-dates](https://www.aeroconf.org/key-dates) |
| **IEEE Aerospace 2028** | duyurulmadı (sitede yalnız 2027) | duyurulmadı | duyurulmadı | duyurulmadı | duyurulmadı | duyurulmadı | duyurulmadı | [aeroconf.org](https://www.aeroconf.org/) |
| **PHM Society 2027** (19.) | 27–29 Eyl 2027, Long Beach, CA | **Özet 29 Kas 2026**; **tam bildiri 18 Nis 2027**; kabul 13 Haz 2027 (vize gerekenlere 17 May); son sürüm 15 Ağu 2027 | Öneri 6–10 (kesin sınır yok) | duyurulmadı (fiilen İngilizce) | PHM Society Word/LaTeX şablonu (APA atıf) | "Rigorous peer review"; kör/değil duyurulmadı | Açık erişim (CC BY 3.0); Xplore/Scopus duyurulmadı | [PHM2027 duyurusu](https://phm2026.phmsociety.org/phm2027/), [gönderim kuralları](https://papers.phmsociety.org/index.php/phmconf/about/submissions) |
| **IAC 2027** (78.) | 27 Eyl – 1 Eki 2027, Poznań | **Özet (400 kelime) 9 Kas 2026 – 28 Şub 2027**; tam bildiri 20 Eyl 2027 | duyurulmadı (talimat Nisan ortası) | İngilizce | Özette tablo/şekil yok | Özet oturum başkanlarınca | IAF Digital Library | [IAC 2027](https://www.iafastro.org/events/iac/international-astronautical-congress-2027.html) |
| SpaceOps 2027 *(elendi)* | 10–14 May 2027, Münih | Çağrı kapandı | – | – | – | – | – | [spaceops2027.org](https://spaceops2027.org/programme) |

### Notlar
- **SİU:** Konu uyumu: "Denetimsiz ve Üretken Modeller" ve "Uydu ve Derin Uzay İletişimi" kulvarları. Kural: değerlendirmedeki
  bir bildirinin büyük ölçüde aynısı başka kurultaya gönderilemez → SİU ile PHM'ye **aynı içeriği eşzamanlı** göndermek
  kurala aykırı (SİU kararı 30 Nis, PHM tam bildirisi 18 Nis — dönemler çakışır).
- **RAST:** Site hâlâ RAST2026'yı gösteriyor. "Biennially" ifadesinden sonraki baskının 2028 olacağı **bizim çıkarımımız**.
  RAST2026 sitesi ile CFP PDF'indeki son tarih farklı (site güncellenmiş).
- **IEEE Aerospace:** 11. kulvar "Diagnostics, Prognostics, and Health Management (PHM)" konumuza çok uygun. 2028 için
  2027 düzenine göre özet ~Temmuz 2027, bildiri ~Ekim 2027 *olabilir* — bu bir tahmin, resmî değil.
- **PHM Society:** Özet kabul/ret kararı değil, yön göstermek için okunuyor; yöntemimiz (arıza tespiti + sağlık yönetimi + ML)
  konferansın tam odağı.

## Öneri

**1. tercih — PHM Society 2027.**
- Takvim uyumu: tam bildiri 18 Nis 2027, planda bildiri 11 Nis 2027'de hazır → **F5/F6 kaydırma gerekmez**, 1 hafta pay.
- Tek ek iş: **29 Kasım 2026'ya kadar ~300 kelimelik özet** (tasarım ve beklenen katkılara dayanarak yazılabilir).
- Konu tam örtüşüyor; açık erişim.
- Riskler: ABD seyahati/vize ve maliyet; IEEE Xplore/Scopus indekslemesi resmî sayfada belirtilmemiş; şablon IEEEtran
  değil (PHM şablonuna geçiş bölüm yapısını etkilemez, yalnız sınıf dosyası ve atıf stili değişir).

**Yedek — IAC 2027** (özet 28 Şub 2027'ye kadar; ön sonuçlarla yazılabilir; tam bildiri Eylül → plan kaymaz) veya
**IEEE Aerospace 2028** (PHM reddedilirse; özet ~Temmuz 2027, duyurulunca teyit edilmeli).

**Yurt içi seçenek — SİU 2027** plan değişmeden yetişmez (1 Şub 2027 son tarih; deneyler 15 Mar'da bitiyor):
- (i) Ana LOFO karşılaştırmasını ~Ocak ortasına çekip 4 sayfalık **Türkçe** ön bildiri → F5'i ~6–8 hafta, F6 başlangıcını ~10 hafta öne almak;
- (ii) SİU'yu ayrı, dar kapsamlı bir çalışma için kullanmak (ör. yalnız simülatör + veri kümesi tanıtımı) — PHM ile içerik çakışmamalı.

**Önerilmeyen:** RAST 2027 (baskı yok), IEEE Aerospace 2027 ve SpaceOps 2027 (kapandı).

## Ekip kararı gereken noktalar

1. PHM 2027'yi 1. tercih olarak kabul ediyor muyuz? → Evetse **29 Kasım 2026 özet** son tarihi `tasks.yaml`'a görev olarak eklenmeli.
2. SİU 2027'ye ayrı/dar bir bildiri gönderilecek mi? → Evetse F5'in öne çekilmesi senkronda konuşulmalı.

`planning/tasks.yaml` bu PR'da **değiştirilmedi** (prompt gereği; Furkan'la birlikte karar).
