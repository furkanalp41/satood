// SIM-02: two-body period vs analytic, energy conservation; J2 nodal regression sign for SSO.
#include <gtest/gtest.h>

#include <cmath>

#include "common/include/constants.hh"
#include "environment/include/Orbit.hh"

TEST(Orbit, TwoBodyReturnsAfterOnePeriodAndConservesEnergy) {
    Orbit o;
    o.use_j2 = 0;
    o.init();
    const double a = satood::kREarth + o.altitude;
    const double period = 2.0 * satood::kPi * std::sqrt(a * a * a / satood::kMuEarth);
    const double r0[3] = {o.r_eci[0], o.r_eci[1], o.r_eci[2]};
    const double e0 = o.specific_energy();
    const double dt = 1.0;
    const int n = static_cast<int>(period / dt);
    for (int i = 0; i < n; ++i) o.step(dt);
    o.step(period - n * dt);
    const double dr = std::hypot(o.r_eci[0] - r0[0], o.r_eci[1] - r0[1], o.r_eci[2] - r0[2]);
    EXPECT_LT(dr / a, 1e-3);  // < 0.1 % of semi-major axis
    EXPECT_NEAR(o.specific_energy(), e0, std::abs(e0) * 1e-9);
    EXPECT_NEAR(o.radius(), a, 1.0);
}

TEST(Orbit, J2NodalRegressionMatchesSecularTheory) {
    Orbit o;
    o.init();
    const double a = satood::kREarth + o.altitude;
    const double n = std::sqrt(satood::kMuEarth / (a * a * a));
    const double t_end = 2.0 * 2.0 * satood::kPi / n;  // two Keplerian periods
    const int steps = static_cast<int>(t_end);
    for (int i = 0; i < steps; ++i) o.step(1.0);
    o.step(t_end - steps);
    EXPECT_NEAR(o.radius(), a, 30.0e3);
    // Node from angular momentum direction: raan = atan2(h_x, -h_y).
    const double* r = o.r_eci;
    const double* v = o.v_eci;
    const double hx = r[1] * v[2] - r[2] * v[1];
    const double hy = r[2] * v[0] - r[0] * v[2];
    const double raan = std::atan2(hx, -hy);
    // Secular rate: dRAAN/dt = -1.5 n J2 (R/a)^2 cos i  (> 0 for SSO, ~0.986 deg/day)
    const double rate = -1.5 * n * satood::kJ2 * std::pow(satood::kREarth / a, 2) * std::cos(o.inclination);
    EXPECT_GT(raan, 0.0);
    EXPECT_NEAR(raan, rate * t_end, 0.05 * rate * t_end);
}
