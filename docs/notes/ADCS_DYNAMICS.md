# ADCS gerçek dinamiği — denklemler, parametreler, doğrulama (T12)

Kod: `sim/models/adcs/` (`AdcsDynamics`, `adcs_torques.hh`) · Testler: `tests/cpp/test_adcs_dynamics.cc` ·
Trick: `AdcsSimObject` (P30, 10 Hz), `Modified_data/adcs_dr.py`, duman testi `scripts/sim_smoke_check.py`.

## Denklemler

Durum: q (gövdenin inertiale göre yönelimi, skaler-önce Hamilton), ω_b, teker hızları Ω_j (gövdeye göre).
A = teker eksenleri (sütunlar), J = toplam eylemsizlik (tekerler dahil), I_w = teker dönme eylemsizliği,
**J_s = J − I_w A Aᵀ**, teker net torku u_j = τ_m,j − τ_f,j:

```
ω̇ = J_s⁻¹ [ τ_ext − ω × (J ω + A I_w Ω) − A u ]
Ω̇ = u / I_w − Aᵀ ω̇
q̇ = ½ q ⊗ (0, ω)
```

Bu biçim yaklaşıksızdır: H_b = Jω + A I_w Ω için dH_b/dt = J_s ω̇ + A u = τ_ext − ω × H_b, yani dış tork yokken
inertial çerçevede **H korunur — teker motoru ve yatak sürtünmesi iç tork olduğu için hiçbir değeri bunu bozmaz.**
(Sık yapılan yaklaşım "teker denklemindeki aᵀω̇ terimini atmak" bu korunumu bozar; burada kullanılmadı.)

Dış torklar: gravity gradient `3μ/r³ (r̂_b × J r̂_b)`; manyetik `(m_MTQ + m_res) × B_b`.
Komutlar (RW torku, MTQ dipolü) ve çevre girdileri (r, B; 1 Hz) adım boyunca sabittir (ZOH).
**Motor torku da adımın başında belirlenir** (hız sınırı dahil): sınır kontrolü RK4 ara adımlarında yapılsaydı
türev süreksizleşir ve RK4 o anlarda birinci mertebeye düşerdi; bedeli sınırın en fazla τ_max·dt/I_w ≈ 6 rad/s
(%1) aşılabilmesi (testte 633 rad/s gözlendi).

## Parametreler (varsayılanlar)

| Parametre | Değer | Gerekçe |
|---|---|---|
| J | diag(0,12; 0,13; 0,04) kg·m² | ARCHITECTURE §4.1 referans 6U sınıfı (~8 kg); z uzun eksen (minör) |
| Teker eksenleri | gövde x, y, z | 3 dik teker (en basit tam kontrol düzeni) |
| I_w | 1,6×10⁻⁵ kg·m² | ~10 mN·m·s momentum @ ~6000 rpm — CubeSat tekerlerinde tipik sınıf |
| τ_max / Ω_max | 1 mN·m / 628,3 rad/s (6000 rpm) | aynı sınıfın tipik değerleri; `adcs.rw*_speed` kanal aralığı ±630 rad/s |
| Sürtünme | c_v = 1×10⁻⁸ N·m·s, c_c = 2×10⁻⁶ N·m, ε = 1 rad/s | 600 rad/s'de ~8 μN·m (motor sınırının ~%1'i); C3 arızası bunu ×5–×50 büyütür |
| k_t, I_idle | 4×10⁻³ N·m/A, 0,03 A | tam torkta ~0,28 A/teker; `adcs.rw*_current` aralığı [0, 0,4] A |
| MTQ | m_max = 0,2 A·m², 0,2 W/eksen (tam dipolde) | `adcs.mtq_*_cmd` aralığı |
| Artık dipol | 1×10⁻³ A·m² (her eksen) | küçük uydular için 10⁻³–10⁻² A·m² mertebesi varsayımı; alt sınır seçildi |
| ADCS elektroniği | 0,4 W | bilgisayar + sensörler; boşta toplam ~1,07 W (7,4 V bus) |

> Teker/MTQ değerleri belirli bir ürünün datasheet'inden değil, sınıf tipiklerinden seçildi. Veri kümesi
> üretiminden (T30) önce gerçek bir CubeSat tekeri datasheet'iyle karşılaştırılıp kaynak eklenecek.

**Güç talebi** (`PowerDemand.power[LOAD_ADCS]`): EPS'nin 1 Hz'te entegre ettiği aralığın ortalaması — son
`demand_window` = 1 s içindeki 10 alt adımın gücünün ortalaması (#53 incelemesi; INTERFACES §4.2). Anlık güç
`power_now`'da. Böylece teker torku 10 Hz'te değişse de batarya enerjisi ve coulomb sayacı yanlılaşmaz.

**Güç modelinin sınırlamaları (bildiri):** teker gücü `V_bus·(I_idle + |τ|/k_t)` hızdan bağımsızdır ve
rejeneratif frenleme yoktur; gerçek mekanik güç `τ·Ω` en fazla ~0,63 W iken model tam torkta ~1,85 W/teker verir
(muhafazakâr). MTQ gücü dipolle doğrusaldır (gerçek bobinde `I²R ∝ m²`). Olumlu yan etkisi: C3 sürtünme arızası
teker akımını artırır ve `eps.adcs_current`'a yayılır — istenen alt sistemler arası yayılım.

İhmaller (bildiride belirtilecek): aerodinamik ve güneş basıncı torkları, yakıt/esneklik, teker dengesizliği
ve titreşim, MTQ'nun bobin dinamiği (dipol anlık), motor elektriksel dinamiği.

## Doğrulama

| Kontrol | Sonuç |
|---|---|
| Torksuz rijit cisim (600 s): kinetik enerji ve inertial H | göreli < 1×10⁻¹⁰ |
| **İç torklar (rastgele teker komutları + sürtünme, 600 s)**: H korunumu | aktarılan teker momentumuna göre < 1×10⁻⁸ |
| **Hata yakınsaması**: dt 0,1 → 0,05 → 0,025 s | 5,2e-11 → 3,2e-12 → 2,0e-13 N·m·s (×16 = dt⁴): sapma yalnız RK4 kesme hatası |
| **Dzhanibekov etkisi** (ω = 0,5 rad/s) | ara eksen (x) dakikalar içinde ters döner; büyük (y) ve küçük (z) eksen kararlı |
| Momentum alışverişi (1 s, 0,5 mN·m) | ω_z = −τ/J_s,z, Ω = τ/I_w + τ/J_s,z — kapalı formla birebir |
| Tork / hız doygunluğu, frenleme | geçti |
| C3 sürtünme kancası ×5 | yavaşlama oranı 5,00; diğer alt sistem kancaları ADCS'yi değiştirmiyor (FI-07) |
| Gravity gradient | analitik `3μ/r³ sinθ cosθ (J_x − J_z)` birebir; asal eksen nadir'e hizalıyken 0 |
| MTQ | tork ⟂ B; dipol doygunluğu |
| Güç talebi | boşta 7,4·3·0,03 + 0,4 = 1,066 W; tam tork + MTQ ile beklenen artış; diğer yükler değişmiyor |
| Mutasyon testi | gövde denkleminden `−A u` çıkarılınca 3 test kırılıyor |
| **Trick koşusu** (kontrolcüsüz serbest sürüklenme, 11 400 s) | |q| = 1; **açısal impuls teoremi ΔH_i = ∫τ_i dt %0,24 farkla** (1 Hz kayıt, trapez); max|ω| 2,1×10⁻³ rad/s; boştaki tekerler yatak sürtünmesiyle gövdeye kilitli (|Ω| ~10⁻⁵ rad/s, zaman sabiti I_w ε / c_c ≈ 8 s) |
