/********************************* TRICK HEADER *******************************
PURPOSE: (Environment model implementation)
*******************************************************************************/
#include "environment/include/Environment.hh"

#include <cmath>

#include "common/include/vec.hh"
#include "environment/include/ephemeris.hh"

using satood::Vec3;

namespace {
constexpr double kNanoTesla = 1.0e-9;
}

Environment::Environment()
    // Default epoch 2027-01-01 00:00 UT1, 10:30 LTAN (typical Earth-observation SSO, has eclipses);
    // IGRF-13 2020.0 dipole terms (nT).
    : epoch_jd(2461406.5), ltan_hours(10.5), albedo_coeff(0.30), earth_ir_flux(237.0), igrf_g10(-29404.8),
      igrf_g11(-1450.9), igrf_h11(4652.5), jd(2461406.5), gmst(0.0) {}

double Environment::calendar_to_jd(int year, int month, int day, int hour, int minute, double second) {
    return satood::julian_date(year, month, day, hour, minute, second);
}

double Environment::raan_for_ltan(double ltan_hours, double jd) {
    // The ascending node sits (LTAN - 12 h) * 15 deg east of the Sun's right ascension.
    const Vec3 sun = satood::sun_position_eci(jd);
    const double raan = std::atan2(sun.y, sun.x) + (ltan_hours - 12.0) * 15.0 * satood::kDeg;
    return std::fmod(raan + 4.0 * satood::kPi, 2.0 * satood::kPi);
}

void Environment::init(EnvironmentOut& out) {
    if (ltan_hours >= 0.0) orbit.raan = raan_for_ltan(ltan_hours, epoch_jd);
    orbit.init();
    update_outputs(out);
}

void Environment::step(double dt, EnvironmentOut& out) {
    orbit.step(dt);
    update_outputs(out);
}

void Environment::update_outputs(EnvironmentOut& out) {
    jd = epoch_jd + orbit.time / 86400.0;
    gmst = satood::gmst(jd);

    const Vec3 r = Vec3::from(orbit.r_eci);
    const Vec3 v = Vec3::from(orbit.v_eci);
    const Vec3 sun_earth = satood::sun_position_eci(jd);   // Earth -> Sun
    const Vec3 sun_sc = sun_earth - r;                     // spacecraft -> Sun
    const Vec3 sun_earth_unit = sun_earth.unit();

    r.to(out.r_eci);
    v.to(out.v_eci);
    sun_sc.unit().to(out.sun_eci);
    out.sun_dist = sun_sc.norm();
    out.solar_flux = satood::kSolarFlux * (satood::kAu / out.sun_dist) * (satood::kAu / out.sun_dist);
    out.eclipse = satood::cylindrical_eclipse(r, sun_earth_unit);

    const Vec3 b_ecef = satood::dipole_field_ecef(satood::rotate_z(r, gmst), igrf_g10 * kNanoTesla,
                                                  igrf_g11 * kNanoTesla, igrf_h11 * kNanoTesla);
    satood::rotate_z(b_ecef, -gmst).to(out.b_eci);

    out.albedo_coeff = albedo_coeff;
    out.earth_ir_flux = earth_ir_flux;
    out.beta = satood::beta_angle(r, v, sun_earth_unit);
}
