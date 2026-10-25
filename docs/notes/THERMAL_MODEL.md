# Isıl model — düğüm ağı, denklemler, parametreler, doğrulama (T16)

Kod: `sim/models/thermal/` (`Thermal`, `ThermalParams`) · Testler: `tests/cpp/test_thermal.cc` · Arayüz:
[INTERFACES](../INTERFACES.md) §3, §4.3 · S_define bağlantısı T19'da (bu PR yalnız `##include` ekler).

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
- `α k_α ≤ 1` ile kırpılır (C6 kaplama kancası `face_alpha_mult`; fiziksel üst sınır).
- **Albedo** sabit katsayı `a = env.albedo_coeff` × alt-uydu noktasındaki güneş zenit açısının kosinüsü
  `r̂·ŝ = −n̂_nadir·ŝ`. Gece tarafında sıfır (T11 incelemesindeki not).
- **Dünya görüş faktörü** `F_E = ρ²(1 + cos θ)/2`, `ρ = R_E/r`, `cos θ = n̂·n̂_nadir`. Nadire bakan levhada tam
  değer ρ² = 0,86 (500 km), zenite bakanda 0. Arada yaklaşık: kenardan bakan levhada gerçek değer ~0,3, model 0,43
  verir (sınırlama).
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

**Entegrasyon:** 10 sıcaklık üzerinde RK4, dt = 1 s. Dış ısı aralık boyunca sabit, T⁴ ve iletim RK4 içinde.
En küçük zaman sabiti `min C_i/ΣG_ij` = 34 s ≫ 1 s (testli).

**Sensörler** (`Stream::Thermal`): 10 sıcaklık °C + gürültü (yüzler 0,2 K, iç düğümler 0,1 K, `sigma_ref`),
`th.heater_on` gürültüsüz bayrak. Gürültü her çağrıda koşulsuz çekilir.

## 3. Parametreler

Gövde 3U: 0,1 × 0,1 × 0,34 m (uzun eksen Z; ADCS'nin J_z'si küçük eksenle tutarlı). Kütle ARCHITECTURE §4.1'deki
8 kg'ın düğümlere paylaştırılması.

| Parametre | Değer | Kaynak / gerekçe |
|---|---|---|
| Yüz alanları | ±X, ±Y 0,034 m²; ±Z 0,01 m² | 3U geometri |
| Panel yüzleri (+X, ±Y) α / ε | 0,58 / 0,50 | Alan ağırlıklı ortalama (HOKUSHIN-1 yöntemi): %53 hücre (GaAs + kapak camı, tipik α≈0,91, ε≈0,85) + %47 düşük yayınımlı alüminyum (kromik anodize). Hücre değerleri tipik el kitabı değeri, ölçülmüş değil |
| −X, ±Z α / ε | 0,32 / 0,16 | 6061 Al kromik asit anodize, LDEF uçuş ölçümü (Golden 1993) (ortalama α/ε ≈ 0,32/0,16) |
| Kaplama seçimi | (tasarım kararı) | İlk denemede yüksek ε'lu (0,86) yüzlerle bütün düğümler −30…−10 °C çıktı. Güneşe yönelimde güneşi yalnız 0,01 m²'lik +Z görür. Gerçek tasarımda da hücresiz alanlar düşük ε ile kaplanır. Değerler nominal profili kanal aralıklarına sokacak biçimde seçildi |
| C yüzler | uzun 225 J/K (0,25 kg Al, c_p = 897 J/kg·K), uç 72 J/K | Al 6061 özgül ısısı |
| C batarya | 300 J/K | 4 × 18650 (≈ 0,19 kg) + kart. 18650 c_p ≈ 900–1000 J/kg·K (kalorimetri: 896 ± 31) |
| C OBC yığını / faydalı yük / RW | 300 / 1080 / 540 J/K | 0,3 kg PCB yığını, 1,2 kg Al kamera, 0,6 kg teker grubu (tasarım tahmini) |
| G komşu yüz | 0,4 W/K | Cıvatalı çerçeve birleşimi, CubeSat'larda tipik 0,1–1 W/K (tasarım tahmini) |
| G iç bağlantılar | batarya 0,08 (izolatör ayaklar), OBC 0,20, RW 0,12, faydalı yük 0,20 + −Z 0,50, batarya–OBC 0,05, OBC–RW 0,10 W/K | Tasarım tahmini. Batarya ısıyı tutmak için zayıf bağlı |
| İç ışınım (εA) | batarya 0,02, OBC 0,03, faydalı yük 0,03, RW 0,02 m² | PCB/kutu yüzeyleri (ε ≈ 0,8–0,9) |
| Isıtıcı | 2,5 W; 5 °C aç / 10 °C kapat | ARCHITECTURE §4.3 eşikleri (`ModeCommand`). `eps.heater_current` aralığı ≤ 0,6 A |
| Albedo / IR | `env` (0,30 / 237 W/m²) | T11 |
| Sensör gürültüsü | 0,2 K / 0,1 K | `channels.yaml` `sigma_ref` (ADR-005) |

Kaynak bağlantıları: [HOKUSHIN-1 3U açılır panel analizi](https://arxiv.org/pdf/2601.12851),
[Golden (1993), "Anodized aluminum on LDEF", Boeing — NASA NTRS](https://ntrs.nasa.gov/citations/19940026512),
[18650 özgül ısı (kalorimetri)](https://peeref.com/works/961202), [Sony 18650 ısıl özellikler (OSTI)](https://www.osti.gov/biblio/345380).

## 4. Doğrulama (`test_thermal.cc`)

| Kontrol | Sonuç |
|---|---|
| Tek düğüm radyatör (güneş +X'e dik, iletim yok) | `T = (αS/(εσ))^{1/4}` ile < 0,5 K; soğurulan = yayılan (1e-3 W) |
| Kapalı ağ (ışınım yok) | `Σ C_i T_i` 20 000 adımda 1e-9 bağıl sabit, tek sıcaklığa gevşer |
| Panel elektrik çekimi | 7 W çekilen +X, 3,5 W'lık (C1) yüzden > 1 K soğuk; o da hiç çekilmeyenden > 1 K soğuk. Açılır dizi +Z'yi etkilemiyor |
| Termostat | 5–10 °C arasında ≥ 2 açma/kapama; geçişler yalnız eşik ötesinde; uç değerler eşiklerde (0,2 K) |
| C4 `heater_stuck_on` | ısıtıcı hep açık, talep sabit 2,5 W, batarya kapanma eşiğinin > 10 K üstüne çıkıyor |
| FI-07 + C6 | bozulup `reset()` edilen kanca 6000 adım bit-aynı (sıcaklıklar + kanallar); k_α = 1,3 → q_solar tam ×1,3, yüz > 5 K sıcak |
| 2 yörünge nominal profil | β = 0, 17,4, 30°: bütün düğümler `channels.yaml` aralıklarında |
| Kararlılık | min C/ΣG = 34 s |
| Sensörler | aynı tohum → bit-aynı; yalnız `th.*` kanalları |

**Bir yörünge sıcaklıkları** (güneşe yönelim, nominal ısı: OBC 2 W, RW 1,07 W, faydalı yük 0,5 W, batarya 0,1 W
+ ısıtıcı; 4 yörünge ısınmadan sonra):

| β | yüzler | batarya | OBC | faydalı yük | RW | ısıtıcı görev oranı |
|---|---|---|---|---|---|---|
| 0° (tutulma %38) | −6 … +6 °C | 5 … 10 °C | 2 … 8 °C | −3 … 2 °C | 2 … 6 °C | %67 |
| 17,4° (nominal) | −6 … +6 °C | 5 … 10 °C | 2 … 8 °C | −3 … 2 °C | 2 … 6 °C | %68 |
| 30° | −7 … +6 °C | 5 … 10 °C | 2 … 7 °C | −3 … 2 °C | 2 … 5 °C | %72 |
| 70° (tutulmasız, E5 testi) | −6 … +2 °C | 5 … 10 °C | 2 … 5 °C | −3 … −1 °C | 1 … 3 °C | %92 |

Okuma: güneşe yönelimde gövde **soğuk taraflı**, batarya ısıtıcıyla tutuluyor. Ortalama ısıtıcı gücü ~1,7 W, EPS
bütçesinde önemli bir yük; bu yüzden C4 (`heater_stuck_on`) SoC'de görünür bir iz bırakır. β = 70°'de tutulma
yok ama gövde yine soğuk, ısıtıcı neredeyse sürekli açık. Bu, **arıza olmayan bir operasyonel kaymadır** (E5'te
OOD modellerin yanlış alarm vermemesi gereken türden). Grafik betiği: yerel defter (PNG commit edilmez).

## 5. Varsayımlar ve sınırlamalar (bildiride belirtilecek)
- Toplanmış kapasite: yüz içi sıcaklık gradyanı yok. İç ışınım doğrusallaştırılmış (T_ref = 293 K).
- Dünya görüş faktörü yaklaşık (kenardan bakan yüzde fazla tahmin). Albedo ve IR yörünge-ortalamalı katsayılarla.
- Yüzler arası güneş gölgelemesi ve açılır panellerin gövdeye gölgesi yok. Açılır dizi ısıl ağın dışında.
- Optik özellikler ölçülmüş değil; hücre değerleri tipik el kitabı, alüminyum değerleri LDEF ortalaması.
  İletkenlikler tasarım tahmini. T1A'da duyarlılık analizi önerilir.
- Isıtıcı yalnız bataryada. Faydalı yük dedektör sıcaklığı T17'de bu modelin faydalı yük düğümünden türetilecek.
