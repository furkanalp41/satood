"""Yörünge geometrisi (kampanya planı için): güneş yönü, LTAN → RAAN, β açısı, yörünge öğlesi, periyot.

Simülatörün çevre modelindeki (sim/models/environment/include/ephemeris.hh, Environment.cpp) formüllerin Python
karşılığı. Plan saf Python kalsın diye burada yinelendi: plan hiçbir ikiliye bağlı değil ve her makinede aynı çıkıyor
(DS-01). İki kopyanın ayrışmasını `tests/python/test_campaign.py` yakalar: planın β'sı ve tutulma ortası, gerçek
koşunun telemetrisinden ölçülenle karşılaştırılır.

Yalnız planlama doğruluğu gerekir (pencereleri güneşli yaya yerleştirmek, β aralığını tutturmak); simülatörün
kendisi bu modülü kullanmaz.
"""

from __future__ import annotations

import math

MU_EARTH = 3.986004418e14  # m^3/s^2   (constants.hh)
R_EARTH = 6378137.0  # m
J2000_JD = 2451545.0
DEG = math.pi / 180.0


def julian_date(year: int, month: int, day: int, hour: int = 0, minute: int = 0, second: float = 0.0) -> float:
    """Gregoryen tarih → Jülyen günü (1900–2100; ephemeris.hh `julian_date`)."""
    return (367.0 * year - math.floor(7.0 * (year + math.floor((month + 9) / 12.0)) / 4.0)
            + math.floor(275.0 * month / 9.0) + day + 1721013.5 + ((second / 60.0 + minute) / 60.0 + hour) / 24.0)


def sun_unit_eci(jd: float) -> tuple[float, float, float]:
    """Dünya → Güneş birim vektörü (ephemeris.hh `sun_position_eci`, Vallado Alg. 29)."""
    t = (jd - J2000_JD) / 36525.0
    lambda_m = 280.460 + 36000.771 * t
    m = (357.5291092 + 35999.05034 * t) * DEG
    lam = (lambda_m + 1.914666471 * math.sin(m) + 0.019994643 * math.sin(2.0 * m)) * DEG
    eps = (23.439291 - 0.0130042 * t) * DEG
    return math.cos(lam), math.cos(eps) * math.sin(lam), math.sin(eps) * math.sin(lam)


def raan_for_ltan(ltan_hours: float, jd: float) -> float:
    """Çıkış düğümünün sağ açıklığı (rad): düğüm, güneşin sağ açıklığının (LTAN − 12 h)·15° doğusunda."""
    sx, sy, _ = sun_unit_eci(jd)
    return (math.atan2(sy, sx) + (ltan_hours - 12.0) * 15.0 * DEG) % (2.0 * math.pi)


def _plane(ltan_hours: float, inclination_deg: float, jd: float):
    """Yörünge düzleminin tabanı: p̂ (çıkış düğümü), q̂ (düzlemde, hareket yönünde 90° ileri), n̂ (normal)."""
    raan, inc = raan_for_ltan(ltan_hours, jd), inclination_deg * DEG
    co, so, ci, si = math.cos(raan), math.sin(raan), math.cos(inc), math.sin(inc)
    return (co, so, 0.0), (-so * ci, co * ci, si), (so * si, -co * si, ci)


def _dot(a, b) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def beta_deg(ltan_hours: float, inclination_deg: float, jd: float) -> float:
    """İşaretli β (derece): güneş yönü ile yörünge düzlemi arasındaki açı (ephemeris.hh `beta_angle`)."""
    _, _, n = _plane(ltan_hours, inclination_deg, jd)
    return math.asin(max(-1.0, min(1.0, _dot(n, sun_unit_eci(jd))))) / DEG


def noon_arg_lat_deg(ltan_hours: float, inclination_deg: float, jd: float) -> float:
    """Yörünge öğlesinin enlem argümanı (derece, [0, 360)): uydunun güneşe en yakın olduğu nokta. Tutulma varsa
    ortası bunun 180° karşısındadır."""
    p, q, _ = _plane(ltan_hours, inclination_deg, jd)
    s = sun_unit_eci(jd)
    return (math.atan2(_dot(s, q), _dot(s, p)) / DEG) % 360.0


def period_s(altitude_m: float) -> float:
    """İki-cisim periyodu (s). J2 düğüm periyodunu ‰1–2 değiştirir; iki yörüngede < 20 s (pencere payları yüzlerce
    saniye; ön koşunun faz hizasını simülatör kendi yayıcısıyla yapar)."""
    a = R_EARTH + altitude_m
    return 2.0 * math.pi * math.sqrt(a ** 3 / MU_EARTH)


def eclipse_fraction(altitude_m: float, beta_deg_: float) -> float:
    """Dairesel yörüngede tutulma kesri (silindirik gölge; ephemeris.hh `eclipse_fraction_circular`)."""
    a = R_EARTH + altitude_m
    h = altitude_m
    c = math.sqrt(h * h + 2.0 * R_EARTH * h) / (a * math.cos(beta_deg_ * DEG))
    return 0.0 if c >= 1.0 else math.acos(c) / math.pi


def beta_range_deg(inclination_deg: float, jd: float) -> tuple[float, float]:
    """LTAN 6 h … 18 h taranınca ulaşılan [β_min, β_max] (derece). Bu aralıkta β, LTAN ile tekdüze artar."""
    return beta_deg(6.0, inclination_deg, jd), beta_deg(18.0, inclination_deg, jd)


def ltan_for_beta(beta_target_deg: float, inclination_deg: float, jd: float) -> float:
    """İşaretli β hedefini veren LTAN (saat, 6 … 18). Ulaşılamayan hedef hata: güneşin dik açıklığı yüzünden iki
    işaretin ulaştığı en büyük |β| aynı değildir (`beta_range_deg`)."""
    lo, hi = 6.0, 18.0
    b_lo, b_hi = beta_deg(lo, inclination_deg, jd), beta_deg(hi, inclination_deg, jd)
    if not min(b_lo, b_hi) <= beta_target_deg <= max(b_lo, b_hi):
        raise ValueError(f"β = {beta_target_deg:.2f}° bu epoch ve eğimde ulaşılamaz (aralık {b_lo:.2f}° … {b_hi:.2f}°)")
    rising = b_hi > b_lo
    for _ in range(60):
        mid = 0.5 * (lo + hi)
        if (beta_deg(mid, inclination_deg, jd) < beta_target_deg) == rising:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)
