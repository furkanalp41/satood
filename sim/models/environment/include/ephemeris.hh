/********************************* TRICK HEADER *******************************
PURPOSE: (Analytic environment models: time, Sun, eclipse, geomagnetic dipole, beta angle)
ICG: (No)
*******************************************************************************/
// Sources (also in docs/notes/ENVIRONMENT.md):
//  - Julian date, GMST (IAU-82) and the low-precision Sun: Vallado, "Fundamentals of
//    Astrodynamics and Applications" (Alg. 14, Eq. 3-47, Alg. 29). Sun accuracy ~0.01 deg,
//    expressed in the mean equator/equinox of date, used here as the ECI frame.
//  - Geomagnetic dipole: first-degree Gauss coefficients of IGRF-13, epoch 2020.0
//    (Alken et al., Earth Planets Space 73, 49, 2021); secular variation neglected.
#ifndef SATOOD_EPHEMERIS_HH
#define SATOOD_EPHEMERIS_HH

#include <cmath>

#include "common/include/constants.hh"
#include "common/include/vec.hh"

namespace satood {

constexpr double kAu = 149597870700.0;        // m
constexpr double kJ2000Jd = 2451545.0;        // Julian date of J2000.0 (TT ~ UT1 here)
constexpr double kDeg = kPi / 180.0;

// Julian date for a Gregorian calendar date (valid 1900-2100).
inline double julian_date(int year, int month, int day, int hour, int minute, double second) {
    return 367.0 * year - std::floor(7.0 * (year + std::floor((month + 9) / 12.0)) / 4.0) +
           std::floor(275.0 * month / 9.0) + day + 1721013.5 +
           ((second / 60.0 + minute) / 60.0 + hour) / 24.0;
}

// Greenwich mean sidereal time (rad, [0, 2pi)), IAU-82 model.
inline double gmst(double jd_ut1) {
    const double t = (jd_ut1 - kJ2000Jd) / 36525.0;
    double sec = 67310.54841 + (876600.0 * 3600.0 + 8640184.812866) * t + 0.093104 * t * t -
                 6.2e-6 * t * t * t;
    sec = std::fmod(sec, 86400.0);
    if (sec < 0.0) sec += 86400.0;
    return sec / 240.0 * kDeg;
}

// Earth -> Sun position (m) in the mean equator/equinox of date.
inline Vec3 sun_position_eci(double jd) {
    const double t = (jd - kJ2000Jd) / 36525.0;
    const double lambda_m = 280.460 + 36000.771 * t;
    const double m = (357.5291092 + 35999.05034 * t) * kDeg;
    const double lambda = (lambda_m + 1.914666471 * std::sin(m) + 0.019994643 * std::sin(2.0 * m)) * kDeg;
    const double r_au = 1.000140612 - 0.016708617 * std::cos(m) - 0.000139589 * std::cos(2.0 * m);
    const double eps = (23.439291 - 0.0130042 * t) * kDeg;
    return Vec3{std::cos(lambda), std::cos(eps) * std::sin(lambda), std::sin(eps) * std::sin(lambda)} *
           (r_au * kAu);
}

// Cylindrical Earth shadow: 1 in shadow, 0 sunlit. sun_unit = Earth -> Sun unit vector.
inline double cylindrical_eclipse(const Vec3& r_eci, const Vec3& sun_unit) {
    const double along = r_eci.dot(sun_unit);
    if (along >= 0.0) return 0.0;
    const Vec3 perp = r_eci - sun_unit * along;
    return perp.norm() < kREarth ? 1.0 : 0.0;
}

// Geomagnetic dipole field (T) in the Earth-fixed frame from Gauss coefficients (T):
// B = (R_E / r)^3 [3 (g . r_hat) r_hat - g], with g = (g11, h11, g10).
inline Vec3 dipole_field_ecef(const Vec3& r_ecef, double g10, double g11, double h11) {
    const double r = r_ecef.norm();
    const Vec3 rh = r_ecef / r;
    const Vec3 g{g11, h11, g10};
    const double k = std::pow(kREarth / r, 3);
    return (rh * (3.0 * g.dot(rh)) - g) * k;
}

// Rotation about +z by angle a applied to coordinates: ECI -> ECEF uses a = +GMST.
inline Vec3 rotate_z(const Vec3& v, double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {c * v.x + s * v.y, -s * v.x + c * v.y, v.z};
}

// Solar beta angle (rad): angle between the Sun direction and the orbit plane.
inline double beta_angle(const Vec3& r_eci, const Vec3& v_eci, const Vec3& sun_unit) {
    return std::asin(r_eci.cross(v_eci).unit().dot(sun_unit));
}

// Analytic eclipse fraction of a circular orbit (radius a) for a given beta (cylindrical shadow).
inline double eclipse_fraction_circular(double a, double beta) {
    const double h = a - kREarth;
    const double c = std::sqrt(h * h + 2.0 * kREarth * h) / (a * std::cos(beta));
    return c >= 1.0 ? 0.0 : std::acos(c) / kPi;
}

}  // namespace satood

#endif
