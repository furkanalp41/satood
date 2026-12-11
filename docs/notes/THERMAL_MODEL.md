# Isıl model — düğüm ağı, denklemler, parametreler, doğrulama (T16)

Kod: `sim/models/thermal/` (`Thermal`, `ThermalParams`) · Testler: `tests/cpp/test_thermal.cc` · Arayüz:
[INTERFACES](../INTERFACES.md) §3, §4.3 · S_define bağlantısı T19'da yapıldı (`ThermalSimObject`: P30 step, P40 measure; [INTEGRATION](INTEGRATION.md)).

## 1. Düğüm ağı

```mermaid
graph LR
  subgraph Dis[Dış yüzler: güneş, albedo, Dünya IR, uzaya ışınım]
    PX[+X panel] --- PY[+Y panel]
    PX --- MY[-Y panel]
    PX --- PZ[+Z uç]
    PX --- MZ[-Z uç]
    MX[-X] --- PY
    MX --- MY
    MX --- PZ
    MX --- MZ
    PY --- PZ
    PY --- MZ
    MY --- PZ
    MY --- MZ
  end
  BATT[Batarya + ısıtıcı] -. 0,08 W/K .- PX & MX & PY & MY
  OBC[OBC/EPS/iletişim yığını] -. 0,20 W/K .- PX & MX & PY & MY
  RW[RW grubu] -. 0,12 W/K .- PX & MX & PY & MY
  PL[Faydalı yük] -. 0,20 W/K .- PX & MX & PY & MY
  PL == 0,50 W/K ==> MZ
  BATT --- OBC
  OBC --- RW
```
Komşu yüzler arası 0,4 W/K (karşılıklı yüzler bağlı değil). İç düğümler ayrıca duvarlara doğrusallaştırılmış iç
ışınımla bağlı. EPS'nin `heat_to_node` ısısı her düğüme, ısıtıcınınki batarya düğümüne EPS üzerinden gelir.

| Job | Faz / hız | Okur | Yazar |
|---|---|---|---|
| `init` | initialization | cmd, faults | `ThermalState`, `demand.power[LOAD_HEATER]` (t = 0) |
| `step(dt)` | P30 (1.0, 1.0), **EPS'ten sonra** | env, att (t), `PowerState` (t: [t − dt, t] ısısı), cmd, faults | `ThermalState`, `LOAD_HEATER` ([t, t + dt] için) |
| `measure` | P40 (1.0), t = 0'dan | iç durum | `th.*` (°C), `th.heater_on` |

## 2. Denklemler

**Dış yüz `i`** (gövde normali n̂ᵢ; ŝ, n̂_nadir gövde çerçevesinde, `AttitudeState`'ten):
```
C_i dT_i/dt = α_i k_α,i S A_i max(0, n̂_i·ŝ)(1 − ecl)           doğrudan güneş
            + α_i k_α,i a S A_i F_E,i max(0, r̂·ŝ)               albedo (yalnız aydınlık Dünya)
            + ε_i q_IR A_i F_E,i                                  Dünya IR
            − Σ_{p: panel_thermal_node(p)=i, p≠DEP} P_el,p        panelden çekilen elektrik (§4.3)
            − ε_i σ A_i T_i⁴                                       uzaya ışınım
            + Σ_j G_ij (T_j − T_i) + heat_to_node_i
```
- C6 kaplama kancası `face_alpha_darkening` (d): `α' = α + d (1 − α)`, d ∈ [0, 1]. Kalan soğurma payına göre olduğu
  için hiçbir yüzde 1'i aşmaz, kırpma yok (T21b; eski `α·k_α`, α = 0,88 olan +Z'de k_α > 1,14'te doyuyordu).
- **Albedo** anlık katsayı `a = env.albedo_coeff` (0,30; yörünge ortalaması değil, T11 / #52) × alt-uydu
  noktasındaki güneş zenit açısının kosinüsü `r̂·ŝ = −n̂_nadir·ŝ`. Alt-uydu noktası terminatörün ötesindeyse
  (`r̂·ŝ < 0`) uydu güneşte olsa bile albedo sıfır; Dünya IR'si gece-gündüz aynı.
- **Dünya görüş faktörü** — standart düz plaka–küre görüş faktörü (tek yüzlü levha, Dünya merkezine uzaklık r).
  `H = r/R_E` (500 km'de 1,0784), Dünya'nın görünen yarı açısı `φ = asin(1/H)` (68,0°), `θ` levha normali ile nadir
  arasındaki açı (`cos θ = n̂·n̂_nadir`):

  | Bölge | Koşul | F_E |
  |---|---|---|
  | Tam görüş | θ ≤ 90° − φ (`cos θ ≥ 1/H`) | `cos θ / H²` |
  | Kısmi görüş | 90° − φ < θ < 90° + φ | `½ − (1/π)·asin(√(H²−1)/(H sin θ)) + [cos θ · acos(−√(H²−1) cot θ) − √(H²−1)·√(1 − H² cos²θ)] / (π H²)` |
  | Görmeme | θ ≥ 90° + φ (`cos θ ≤ −1/H`) | 0 |

  500 km'de: nadir 1/H² = 0,860; **kenardan bakış (θ = 90°) 0,267**; θ = 110° 0,134; zenit 0. Kısmi bölge formülü
  Dünya diski üzerinde bağımsız sayısal integralle (kosinüs ağırlıklı katı açı, 1500×1500 nokta) θ = 0…180°
  boyunca 1e-5 içinde doğrulandı; bölge sınırlarında süreklidir.
  **Eski yaklaşım neden yanlıştı (PR #61 incelemesi):** önceki `ρ²(1 + cos θ)/2` nadirde doğru (0,86) ama kenardan
  bakan yüzde 0,43 veriyordu, yani gerçek değerin 1,6 katı. Güneş yöneliminde dört uzun yüz hep kenardan baktığı
  için bu tipik durumdu; albedo + Dünya IR ~2,9 W fazla sayılıyordu ve kaplamalar bu hatanın üstüne ayarlanmıştı.
- **Açılır dizi neden düşülmüyor?** Açılır paneller menteşeyle bağlı ve ısıl olarak gövdeden yalıtık. Üzerlerine
  düşen güneş ısıl ağa hiç girmiyor, bu yüzden çektikleri elektriği +Z yüzünden düşmek, eklenmemiş bir enerjiyi
  çıkarmak olurdu ve +Z yüzünü yapay olarak soğuturdu. Elektrikleri gövdeye gerçekten yeni enerji olarak girer
  (yüklerde ısı). HOKUSHIN-1 3U analizi de menteşe iletimini ihmal ediyor. PR #50 incelemesindeki açık nokta
  böylece kapandı (INTERFACES §4.3 istisnası).

**İç düğüm:** `C dT/dt = heat_to_node + Σ_j G_ij (T_j − T_i)`. İç ışınım `G_rad = 4σT_ref³ (εA)_iç · A_yüz/ΣA_yüz`
(T_ref = 293 K'de doğrusallaştırılmış, duvar alanlarıyla orantılı). `g_eff` = iletim + iç ışınım, `init`'te kurulur.

**Batarya ısıtıcısı (termostat):** T_bat < `cmd.heater_on_temp` (5 °C) → aç, > `cmd.heater_off_temp` (10 °C)
→ kapat, arada önceki durumu korur (histerezis, gevezelik yok). Karar t anındaki sıcaklıkla verilir ve güç talebi
`PowerDemand[LOAD_HEATER]` olarak bir sonraki aralığa (ZOH) gider. Isı batarya düğümüne EPS üzerinden döner,
böylece yük atmada (T15) ısıtıcı da kesilir. **C4 `heater_stuck_on`:** anahtar kapalı kaynamış → sürekli açık,
talep sabit, batarya ısınmaya devam eder, SoC düşer.

**Termostat neyi okur? (bilinçli seçim)** Termostat **gerçek** batarya sıcaklığını (`temp[TH_BATT]`) okur, telemetri
kanalı `th.t_batt`'ı değil. Bu, paket üzerindeki mekanik/analog bir termostata karşılık gelir. Sonuçları:
- `th.t_batt` üzerindeki bir **sensör arızası** (bias, stuck, drift…) ısıtıcıyı etkilemez; arıza yalnız telemetride
  görünür, ısıl/güç bağlaşımına yayılmaz.
- EPS yük attığında (T15) ısıtıcı gücü kesilir ama termostatın kararı değişmez: **`th.heater_on` 1 kalır** (bayrak
  "termostat ısı istiyor" demektir, "ısıtıcı akım çekiyor" değil). Gerçek akım `eps.heater_current`'tan okunur;
  ikisinin ayrışması yük atmanın imzasıdır.

**Entegrasyon:** 10 sıcaklık üzerinde RK4, dt = 1 s. Dış ısı aralık boyunca sabit, T⁴ ve iletim RK4 içinde.
En küçük zaman sabiti `min C_i/ΣG_ij` = 83 s (−Z yüzü) ≫ 1 s (testli).

**Sensörler** (`Stream::Thermal`): 10 sıcaklık °C + gürültü (yüzler 0,2 K, iç düğümler 0,1 K, `sigma_ref`),
`th.heater_on` gürültüsüz bayrak. Gürültü her çağrıda, 10 düğümün hepsi için, düğüm sırasıyla koşulsuz çekilir
(`SensorNoiseDrawnForEveryNodeOnEverySample` bunu referans akışla sabitler).

## 3. Parametreler

**Platform: 6U** (PR #61 incelemesinde sabitlendi; ARCHITECTURE §4.1). Gövde 0,1 × 0,226 × 0,366 m (x × y × z;
z uzun eksen), 8 kg. ADCS'nin J = diag(0,12; 0,13; 0,04) kg·m²'si bu kutuyla tutarlı (düzgün kutu: 0,123 / 0,096 /
0,041); 3U olsaydı 0,084 / 0,084 / 0,013 olurdu ve 8 kg 3U kütle sınırını aşardı. EPS (T15) aynı yüz ve hücre
alanlarını kullanır.

**Yüzler ve hücre kaplaması** (Azur 3G30, 30,18 cm²/hücre):

| Yüz | Alan (m²) | Hücre | Hücre alanı (m²) | Kaplama oranı f |
|---|---|---|---|---|
| ±X | 0,226 × 0,366 = 0,082716 | +X: 16, −X: yok | 0,048288 | +X 0,5838 |
| ±Y | 0,1 × 0,366 = 0,036600 | +Y ve −Y: 8'er | 0,024144 | 0,6597 |
| ±Z | 0,1 × 0,226 = 0,022600 | yok | — | — |

Açılır dizi (+Z'ye menteşeli 2 kanat × 6 hücre = 0,036216 m²) ısıl ağın dışında (§2), hiçbir yüze eklenmez.

**Hücreli yüzlerin α/ε karışımı** (alan ağırlıklı, HOKUSHIN-1 yöntemi): `α = f·α_hücre + (1 − f)·α_alt`,
hücre 0,91 / 0,85 (GaAs + kapak camı), hücresiz kısım kromik eloksal 0,32 / 0,16:
- +X (f = 0,5838): α = 0,5838·0,91 + 0,4162·0,32 = 0,5312 + 0,1332 = **0,6644**;
  ε = 0,5838·0,85 + 0,4162·0,16 = 0,4962 + 0,0666 = **0,5628**
- ±Y (f = 0,6597): α = 0,6003 + 0,1089 = **0,7092**; ε = 0,5607 + 0,0544 = **0,6152**

(Önceki sürümdeki hata: %53 / %47 karışım 0,633 / 0,527 verir, tabloda yazan 0,58 / 0,50 değil. Artık kaplama oranları
6U hücre yerleşiminden geliyor ve hesap yukarıda açık.)

| Parametre | Değer | Kaynak / gerekçe |
|---|---|---|
| +X, ±Y α / ε | 0,6644 / 0,5628; 0,7092 / 0,6152 | Yukarıdaki karışım. Hücre değerleri tipik el kitabı değeri, ölçülmüş değil |
| −X α / ε | **0,12 / 0,04** | Düşük yayınımlı VDA (buharla kaplanmış alüminyum) bant. Tipik el kitabı değeri (VDA α ≈ 0,08–0,17, ε ≈ 0,02–0,05; Gilmore, *Spacecraft Thermal Control Handbook* Vol. I, optik özellik ekleri) — tablo/sayfa numarası teyit edilecek |
| +Z α / ε | **0,88 / 0,88** | Siyah eloksal. Tipik el kitabı değeri (aynı kaynak) — tablo/sayfa numarası teyit edilecek |
| −Z α / ε; hücreli yüzlerin hücresiz kısmı | 0,32 / 0,16 | Kromik asit eloksal (6061 Al). **Tipik eloksal değeri, kaynak teyit edilecek**: Golden (1993, NTRS 19940026512) LDEF eloksal ölçümlerini raporluyor, ama bu değerin geçtiği tablo/sayfa henüz bulunamadı (özette sayı yok) |
| Kapasiteler, ısıl olarak etkin kütle | aşağıdaki tablo; ΣC = 6377 J/K | 8 kg'ın 7,35 kg'ı düğümlerde |
| G komşu yüz | 0,4 W/K | Cıvatalı çerçeve birleşimi, CubeSat'larda tipik 0,1–1 W/K (tasarım tahmini) |
| G iç bağlantılar | batarya 0,08 (izolatör ayaklar), OBC 0,20, RW 0,12, faydalı yük 0,20 (dört uzun yüze eşit) + −Z 0,50, batarya–OBC 0,05, OBC–RW 0,10 W/K | Tasarım tahmini. Batarya ısıyı tutmak için zayıf bağlı |
| İç ışınım (εA) | batarya 0,02, OBC 0,035, faydalı yük 0,06, RW 0,025 m² | Kutu dış yüzeyi × ε ≈ 0,85: PC/104 yığını (~9,5 × 9 × 6 cm) ≈ 0,04 m², batarya paketi ≈ 0,027 m², kamera (~2U) yarısı açık ≈ 0,07 m², teker grubu yarısı ≈ 0,03 m² |
| Isıtıcı | **3,0 W**; 5 °C aç / 10 °C kapat | ARCHITECTURE §4.3 eşikleri (`ModeCommand`). 7,4 V'ta 0,41 A (6 V'ta 0,5 A) ≤ `eps.heater_current` aralığı 0,6 A |
| Albedo / IR | `env` (0,30 anlık / 237 W/m²) | T11 |
| Sensör gürültüsü | 0,2 K / 0,1 K | `channels.yaml` `sigma_ref` (ADR-005) |

**Isıl kütle dökümü (ΣC ile 8 kg tutarlılığı):**

| Düğüm | Kütle (kg) | c_p (J/kg·K) | C (J/K) | Not |
|---|---|---|---|---|
| ±X yüz (her biri) | 0,60 | 897 | 538 | 2 mm Al levha (0,45 kg) + ray payı / +X'te hücre kartı |
| ±Y yüz (her biri) | 0,30 | 897 | 269 | 2 mm Al (0,20 kg) + hücre kartı / ray payı |
| ±Z uç (her biri) | 0,20 | 897 | 179 | Uç plakalar (kalın, menteşe/arayüz) |
| Batarya | 0,35 | 950 | 333 | 4 × 18650 (≈ 0,19 kg) + kart/braket; 18650 c_p ≈ 900–1000 (kalorimetri: 896 ± 31) |
| OBC/EPS/iletişim yığını | 0,80 | 900 | 720 | PCB + Al çerçeve (tasarım tahmini) |
| Faydalı yük | 2,80 | 897 | 2512 | Al gövdeli kamera + elektronik (tasarım tahmini) |
| RW grubu | 1,20 | 700 | 840 | 3 teker + MTQ + braket, çelik/Al karışımı (tasarım tahmini) |
| **Düğümlerde toplam** | **7,35** | | **6377** | ısıl olarak etkin kütle |
| Ağ dışında | 0,65 | | — | açılır kanatlar ≈ 0,3 kg (ısıl yalıtık, §2) + kablaj/bağlantı/antenler ≈ 0,35 kg (dağınık, ihmal) |
| **Toplam** | **8,00** | | | ARCHITECTURE §4.1 |

(Önceki sürüm "8 kg düğümlere dağıtıldı" diyordu ama ΣC = 3264 J/K ≈ 3,6 kg'a karşılık geliyordu.)

**Yeniden ayar (yeni görüş faktörü + 6U): neyi neden değiştirdim?** Tam plaka–küre formülü ve 6U ile, eski kaplamalar
(−X, ±Z 0,32 / 0,16) ve 2,5 W ısıtıcıyla ısıtıcı her β'da **%100** çalışıyor, batarya −5…+2 °C, OBC/RW −11…−3 °C,
faydalı yük −13…−6 °C kalıyordu (aralık dışı). Fizik: güneş yöneliminde (+Z güneşe, +X yörünge normaline yakın)
güneşi gövdede yalnız 0,0226 m²'lik +Z görür; dört uzun yüz kenardan bakar ve hücreli yüzlerin yüksek ε'u
(ΣεA ≈ 0,09 m²) ısının çoğunu uzaya verir. Denenenler (yerel ayar betiği, aynı test düzeneği):
- Yalnız ısıtıcıyı artırmak yetmiyor: 6 W'ta batarya çevrime giriyor ama OBC/RW yine −7…−2 °C. Isıtıcı yalnız
  bataryayı ısıtır, batarya da bilerek zayıf bağlı (ΣG ≈ 0,24 W/K).
- Yalnız −X ve ±Z ε'unu 0,05'e indirmek de yetmiyor (≈ +1 K): ışınımı belirleyen hücreli yüzler, onlara dokunmuyoruz
  (hücre kaplaması EPS ile ortak ve sabit).
- Seçilen çözüm, üç gerekçeli değişiklik:
  1. **+Z siyah eloksal (0,88 / 0,88):** güneş yöneliminde güneşi gören tek gövde yüzü. Soğuk taraflı bir gövdeyi pasif
     ısıtmanın olağan yolu güneşe bakan yüzü yüksek α'lı yapmaktır (+Z'nin üstünde açılır kanatların menteşesi var,
     hücre yok). Ortalama doğrudan güneş 6,1 → 16,8 W (β = 0).
  2. **−X VDA bant (0,12 / 0,04):** hücresiz en büyük yüz (0,0827 m²); güneş yöneliminde yörünge normalinin tersine
     bakar, hiç güneş görmez, yalnız ışınımla ısı kaybeder. Düşük ε bu kaybı keser.
  3. **Isıtıcı 2,5 → 3,0 W:** batarya en soğuk β'da da kapanma eşiğine ulaşsın ve görev oranı doymasın
     (periyodik dengede %58–66).
  −Z'yi kromik eloksal bıraktım (faydalı yük açıklığı, nadir yöneliminde Dünya'ya bakar). İç ışınım alanlarını kutu
  boyutlarından yeniden tahmin ettim (§3 tablosu); iletkenlikler değişmedi.

Kaynak bağlantıları: [HOKUSHIN-1 3U açılır panel analizi](https://arxiv.org/pdf/2601.12851),
[Golden (1993), "Anodized aluminum on LDEF", Boeing — NASA NTRS](https://ntrs.nasa.gov/citations/19940026512)
(tablo/sayfa teyit edilecek),
[18650 özgül ısı (kalorimetri)](https://peeref.com/works/961202), [Sony 18650 ısıl özellikler (OSTI)](https://www.osti.gov/biblio/345380).

## 4. Doğrulama (`test_thermal.cc`)

| Kontrol | Sonuç |
|---|---|
| Dünya görüş faktörü | nadir 1/H² (1e-12), kenardan 0,267 (kapalı form 1e-12, sayı 1e-3), θ = 80/110/150° bağımsız quadratürle 1e-4, bölge sınırlarında sürekli, θ'ya göre monoton, zenit 0 |
| Tutulma | `eclipse = 1` iken altı yüzün hepsinde `q_solar = 0` (güneş üç yüze birden vururken) |
| Alt-güneş noktası | nadir (−Z) yüzün albedosu = α·a·S·A/H² (1e-12 bağıl); IR = ε·q_IR·A/H² |
| Karanlık alt-uydu noktası | uydu güneşte, alt-uydu güneş zenit açısı 100°: bütün yüzlerde `q_albedo = 0`, `q_ir` gündüzle bit-aynı |
| Tek düğüm radyatör (güneş +X'e dik, iletim yok) | `T = (αS/(εσ))^{1/4}` ile < 0,5 K; soğurulan = yayılan (1e-3 W) |
| Kapalı ağ (ışınım yok) | `Σ C_i T_i` 20 000 adımda 1e-9 bağıl sabit, tek sıcaklığa gevşer |
| Panel elektrik çekimi | 7 W çekilen +X, 3,5 W'lık (C1) yüzden > 1 K soğuk; o da hiç çekilmeyenden > 1 K soğuk. Açılır dizi +Z'yi etkilemiyor |
| Termostat | 5–10 °C arasında ≥ 2 açma/kapama; geçişler yalnız eşik ötesinde; uç değerler eşiklerde (0,2 K) |
| C4 `heater_stuck_on` | ısıtıcı hep açık, talep sabit 3,0 W, batarya kapanma eşiğinin > 10 K üstüne çıkıyor |
| FI-07 + C6 | bozulup `reset()` edilen kanca 6000 adım bit-aynı (sıcaklıklar + kanallar); k_α = 1,3 → q_solar tam ×1,3, yüz > 5 K sıcak |
| 2 yörünge nominal profil (periyodik denge) | 20 yörünge ısınmadan sonra; β = 0, 17,4, 30, 70°: bütün düğümler `channels.yaml` aralıklarının **≥ 2 K içinde**; β ≤ 30°'de ısıtıcı görev oranı 0 < d < 0,9 ve termostat ≥ 2 kez kapanıyor (batarya 10 °C'ye ulaşıyor); β = 70°'de ısıtıcı hiç çalışmıyor. Eski 0 °C OBC/RW alt sınırıyla bu test kırılıyor (RW β = 0'da 0,2 °C) |
| Kararlılık | min C/ΣG = 83 s |
| Sensörler | aynı tohum → bit-aynı; yalnız `th.*` kanalları; her çağrıda 10 düğümün hepsi için gürültü (referans akışla 1e-9) |

Mutasyon kontrolü (incelemede kaçanlar): doğrudan güneşten `(1 − eclipse)` silinince `EclipseZeroesDirectSolarOnEveryFace`
ve nominal profil, albedo işareti ters çevrilince iki albedo testi, gürültü yalnız 0. düğüme çekilince
`SensorNoiseDrawnForEveryNodeOnEverySample` kırılıyor.

**Periyodik denge sıcaklıkları** (güneşe yönelim, nominal ısı: OBC 2 W, RW 1,07 W, faydalı yük 0,5 W, batarya 0,1 W
+ ısıtıcı; 20 °C başlangıçtan 20 yörünge ısınmadan sonra 2 yörünge; °C). En yavaş iç düğümler dengeye ~15 yörüngede
geliyor; 20 ve 30 yörünge ısınma aynı uç değerleri veriyor (0,1 K içinde). İlk sürümdeki tablo 3. yörüngeden ölçülmüştü,
ağ o noktada hâlâ soğuyordu ve OBC/RW'yi ~2 K sıcak gösteriyordu (#61 incelemesi).

| β | +X | −X | ±Y | +Z | −Z | batarya | OBC | faydalı yük | RW | ısıtıcı görev oranı |
|---|---|---|---|---|---|---|---|---|---|---|
| 0° (tutulma %38) | −12,0 … 0,9 | −7,6 … 4,8 | −11,2 … 5,2 | −11,1 … 15,1 | −8,4 … 2,1 | 5,0 … 10,0 | 0,1 … 5,6 | −4,0 … 0,2 | 0,2 … 3,9 | %66 |
| 17,4° (nominal) | −12,2 … 3,1 | −7,4 … 5,7 | −11,1 … 6,2 | −11,0 … 16,1 | −8,2 … 3,1 | 5,0 … 10,0 | 0,4 … 6,4 | −3,6 … 0,9 | 0,6 … 4,7 | %61 |
| 30° | −12,2 … 4,3 | −7,1 … 6,0 | −10,9 … 6,5 | −10,9 … 16,6 | −8,0 … 3,5 | 5,0 … 10,0 | 0,7 … 6,9 | −3,2 … 1,3 | 1,0 … 5,1 | %58 |
| 70° (tutulmasız, E5 testi) | 1,8 … 9,9 | 8,6 … 11,5 | 4,7 … 10,8 | 18,0 … 21,7 | 5,7 … 9,2 | 8,3 … 10,4 | 11,5 … 13,4 | 7,5 … 8,9 | 11,5 … 12,8 | %0 |

Okuma: güneşe yönelimde gövde **soğuk taraflı**, batarya ısıtıcıyla 5–10 °C arasında tutuluyor; ortalama ısıtıcı
gücü ~1,7–2,0 W, EPS bütçesinde görünür bir yük, bu yüzden C4 (`heater_stuck_on`) SoC'de iz bırakır. β = 70°'de
tutulma yok, gövde ~10 K ısınıyor ve ısıtıcı hiç çalışmıyor. Bu, **arıza olmayan bir operasyonel kaymadır** (E5'te
OOD modellerin yanlış alarm vermemesi gereken türden). Grafik betiği: yerel defter (PNG commit edilmez).

**OBC/RW kanal alt sınırı 0 → −10 °C (2026-11, #61 incelemesi).** Dengede OBC ve RW en soğuk β'da 0,1–0,2 °C'ye
iniyor; 0 °C alt sınırla σ = 0,1 K sensör gürültüsü uzun koşularda `th.t_obc`/`th.t_rw`'yi düzenli olarak aralık dışına
iterdi. 0 °C bu bileşenler için fiziksel bir sınır değil: CubeSat OBC ve tepki tekeri elektroniğinin tipik çalışma
aralığı −20…+60 °C (bileşen veri sayfaları, T19'da somut kaynak eklenecek), Li-ion batarya ise şarj için 0 °C'nin
altına inmemeli (o yüzden `th.t_batt` alt sınırı 0 °C kaldı ve ısıtıcı onu 5 °C'de tutuyor). −10 °C, tipik alt sınıra
10 K pay bırakan ihtiyatlı bir seçim ve dengede ~10 K pay veriyor. Yeniden ayar (iç düğümleri +Z'ye daha güçlü bağlamak)
yerine bu yol seçildi: model değişmiyor, yalnız kanal aralığının fiziksel anlamı düzeltiliyor. Aralıklar
`channels.lock`'ta değil (sıra değişmedi), `make codegen` çalıştırıldı. Gerçek EPS ısısıyla bakıldı: aşağıdaki tablo (T1A).

**Bağlaşık sistemde denge (T1A, 2026-11-16).** Yukarıdaki tablo ısıl modeli **tek başına**, sabit iç ısıyla
(OBC 2 W) koşturur. Bağlaşık `Spacecraft`'ta (T19) iç ısıyı EPS verir: OBC 1 W + MPPT kaybı (yalnız güneşte) +
ortalama iletişim, ısıtıcı EPS üzerinden. β = −17,4° (LTAN 10:30), 22 yörünge, son 2 yörünge; telemetriden 60 s
hareketli ortalama (sensör gürültüsü 0,1–0,2 K); `notebooks/T1A_nominal_sanity.ipynb` §6, `satood.vv.thermal_table`:

| | +X | −X | +Y | −Y | +Z | −Z | batarya | OBC | faydalı yük | RW | ısıtıcı görev oranı |
|---|---|---|---|---|---|---|---|---|---|---|---|
| bağlaşık, β = −17,4° | −11,7 … −0,5 | −7,7 … 4,5 | −11,2 … 4,6 | −9,2 … 1,1 | −10,9 … 15,0 | −8,4 … 1,4 | 5,0 … 9,9 | −1,0 … 4,2 | −4,1 … −0,2 | 0,0 … 3,7 | %73 |
| tek başına (yukarıda), β = +17,4° | −12,2 … 3,1 | −7,4 … 5,7 | −9,1 … 2,4 | −11,1 … 6,2 | −11,0 … 16,1 | −8,2 … 3,1 | 5,0 … 10,0 | 0,4 … 6,4 | −3,6 … 0,9 | 0,6 … 4,7 | %61 |

±Y ayrı: β ≠ 0 iken iki yüz simetrik değil (#76 incelemesi). Tek başına düzenek (`test_thermal.cc` `orbit_geometry`)
β'yı pozitif aldığı, gerçek yörünge ise β = −17,4° olduğu için +Y ile −Y'nin rolleri iki satırda yer değiştiriyor
(aynalanma); yukarıdaki tek başına tablonun "±Y" sütunu iki yüzün birleşik aralığıdır.

Bağlaşık sistem iç düğümlerde ~1–2 K soğuk, ısıtıcı daha çok çalışıyor (ortalama ~2,2 W); fark beklenen yönde: OBC
düğümüne giden ısı ortalamada 2 W'tan az. Kanal alt sınırlarına pay hâlâ ≥ 5 K (OBC −10 °C'ye 9 K, RW 10 K, faydalı
yük 6 K, batarya 5 K). Kampanya başlangıç durumu (T22) bu bağlaşık dengeden alınmalı, tek başına tablodan değil.

## 5. Varsayımlar ve sınırlamalar (bildiride belirtilecek)
- Toplanmış kapasite: yüz içi sıcaklık gradyanı yok. İç ışınım doğrusallaştırılmış (T_ref = 293 K).
- Dünya görüş faktörü tam plaka–küre formülü, ama albedo için aynı F kullanılıyor: aydınlık bölgenin levhanın
  gördüğü kısmı ayrıca hesaplanmıyor, alt-uydu noktasının zenit kosinüsüyle ölçekleniyor (terminatör yakınında
  yaklaşık). Albedo (0,30) ve IR (237 W/m²) sabit anlık katsayılar.
- Yüzler arası güneş gölgelemesi ve açılır panellerin gövdeye gölgesi yok. Açılır dizi ısıl ağın dışında.
- Optik özellikler ölçülmüş değil; hücre, VDA ve siyah eloksal değerleri tipik el kitabı değeri, kromik eloksal
  değerinin kaynağı (Golden 1993) tablo/sayfa düzeyinde teyit edilecek. İletkenlikler ve kütle dağılımı tasarım
  tahmini. T1A'da duyarlılık analizi önerilir (özellikle dengede ~0 °C'ye inen OBC/RW sıcaklıkları; kanal alt sınırı −10 °C).
- Termostat gerçek batarya sıcaklığını okur (§2): `th.t_batt` sensör arızası ısıtıcıyı etkilemez; yük atmada
  `th.heater_on` 1 kalır.
- Isıtıcı yalnız bataryada. Faydalı yük dedektör sıcaklığı T17'de bu modelin faydalı yük düğümünden türetilecek.
