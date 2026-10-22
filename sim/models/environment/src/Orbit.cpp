/********************************* TRICK HEADER *******************************
PURPOSE: (Two-body + J2 orbit propagator implementation)
*******************************************************************************/
#include "environment/include/Orbit.hh"

#include <array>
#include <cmath>

#include "common/include/constants.hh"
#include "common/include/ode.hh"
#include "common/include/vec.hh"

using satood::Vec3;

Orbit::Orbit()
    : altitude(500.0e3), inclination(97.4 * satood::kPi / 180.0), raan(0.0), arg_lat0(0.0),
      use_j2(1), r_eci{0.0, 0.0, 0.0}, v_eci{0.0, 0.0, 0.0}, time(0.0) {}

void Orbit::init() {
    const double a = satood::kREarth + altitude;
    const double vc = std::sqrt(satood::kMuEarth / a);
    const double cu = std::cos(arg_lat0), su = std::sin(arg_lat0);
    const double co = std::cos(raan), so = std::sin(raan);
    const double ci = std::cos(inclination), si = std::sin(inclination);
    // Perifocal (circular, u = argument of latitude) -> ECI via R3(-raan) R1(-i).
    const Vec3 p{co * cu - so * su * ci, so * cu + co * su * ci, su * si};
    const Vec3 q{-co * su - so * cu * ci, -so * su + co * cu * ci, cu * si};
    (p * a).to(r_eci);
    (q * vc).to(v_eci);
    time = 0.0;
}

void Orbit::step(double dt) {
    const bool j2 = use_j2 != 0;
    auto f = [j2](double, const std::array<double, 6>& x, std::array<double, 6>& dx) {
        const Vec3 r{x[0], x[1], x[2]};
        const double rn = r.norm();
        Vec3 acc = r * (-satood::kMuEarth / (rn * rn * rn));
        if (j2) {
            const double k = 1.5 * satood::kJ2 * satood::kMuEarth * satood::kREarth * satood::kREarth /
                             std::pow(rn, 5);
            const double zr2 = 5.0 * (r.z * r.z) / (rn * rn);
            acc += Vec3{r.x * (zr2 - 1.0), r.y * (zr2 - 1.0), r.z * (zr2 - 3.0)} * k;
        }
        dx = {x[3], x[4], x[5], acc.x, acc.y, acc.z};
    };
    std::array<double, 6> x{r_eci[0], r_eci[1], r_eci[2], v_eci[0], v_eci[1], v_eci[2]};
    satood::rk4_step<6>(f, time, dt, x);
    for (int i = 0; i < 3; ++i) { r_eci[i] = x[i]; v_eci[i] = x[3 + i]; }
    time += dt;
}

double Orbit::specific_energy() const {
    const Vec3 v = Vec3::from(v_eci);
    return 0.5 * v.dot(v) - satood::kMuEarth / radius();
}

double Orbit::radius() const { return Vec3::from(r_eci).norm(); }
