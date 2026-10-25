// T11: environment models — time, Sun, eclipse (SIM-03), geomagnetic dipole, beta, integration.
#include <gtest/gtest.h>

#include <cmath>

#include "common/include/constants.hh"
#include "common/include/vec.hh"
#include "environment/include/Environment.hh"
#include "environment/include/ephemeris.hh"

using namespace satood;

namespace {
double declination_deg(const Vec3& sun) { return std::asin(sun.unit().z) / kDeg; }
}  // namespace

TEST(Time, JulianDateReferenceValues) {
    EXPECT_DOUBLE_EQ(julian_date(2000, 1, 1, 12, 0, 0.0), 2451545.0);           // J2000.0
    EXPECT_NEAR(julian_date(1996, 10, 26, 14, 20, 0.0), 2450383.09722222, 1e-8);  // Vallado Ex. 3-4
    EXPECT_DOUBLE_EQ(julian_date(2027, 1, 1, 0, 0, 0.0), 2461406.5);           // default epoch
    EXPECT_DOUBLE_EQ(Environment().epoch_jd, 2461406.5);
}

TEST(Time, GmstVallado35) {
    // Vallado Ex. 3-5: 1992-08-20 12:14:00 UT1 -> GMST = 152.578787810 deg.
    EXPECT_NEAR(gmst(julian_date(1992, 8, 20, 12, 14, 0.0)) / kDeg, 152.578787810, 1e-6);
}

TEST(Sun, SolsticeDeclinationAndEquinox2024) {
    // 2024 solstices / equinox (UTC); low-precision model is good to ~0.01 deg.
    EXPECT_NEAR(declination_deg(sun_position_eci(julian_date(2024, 6, 20, 20, 51, 0))), 23.437, 0.02);
    EXPECT_NEAR(declination_deg(sun_position_eci(julian_date(2024, 12, 21, 9, 20, 0))), -23.437, 0.02);
    EXPECT_NEAR(declination_deg(sun_position_eci(julian_date(2024, 3, 20, 3, 6, 0))), 0.0, 0.05);
}

TEST(Sun, PerihelionAphelionDistance2024) {
    EXPECT_NEAR(sun_position_eci(julian_date(2024, 1, 3, 0, 39, 0)).norm() / kAu, 0.98331, 2e-4);
    EXPECT_NEAR(sun_position_eci(julian_date(2024, 7, 5, 5, 6, 0)).norm() / kAu, 1.01673, 2e-4);
}

// SIM-03: eclipse time per orbit vs the analytic cylindrical-shadow fraction for several betas.
class EclipseVsBeta : public ::testing::TestWithParam<double> {};

TEST_P(EclipseVsBeta, MatchesAnalyticFraction) {
    const double beta = GetParam() * kDeg;
    Orbit o;
    o.use_j2 = 0;  // fixed orbit plane over one period
    o.init();
    const Vec3 r0 = Vec3::from(o.r_eci), n = r0.cross(Vec3::from(o.v_eci)).unit();
    const Vec3 sun = r0.unit() * std::cos(beta) + n * std::sin(beta);
    const double a = kREarth + o.altitude;
    const double period = 2.0 * kPi * std::sqrt(a * a * a / kMuEarth);
    double shadow = 0.0;
    const int steps = static_cast<int>(period);
    for (int k = 0; k < steps; ++k) {
        o.step(1.0);
        shadow += cylindrical_eclipse(Vec3::from(o.r_eci), sun);
    }
    const double expected = eclipse_fraction_circular(a, beta);
    EXPECT_NEAR(shadow / steps, expected, 0.02 * expected + 2.0 / steps);  // SIM-03: +-2 %
    EXPECT_NEAR(beta_angle(Vec3::from(o.r_eci), Vec3::from(o.v_eci), sun), beta, 1e-9);
}

INSTANTIATE_TEST_SUITE_P(Betas, EclipseVsBeta, ::testing::Values(0.0, 20.0, 40.0, 60.0, 75.0));

TEST(Eclipse, AnalyticFractionSanity) {
    const double a = kREarth + 500.0e3;
    EXPECT_NEAR(eclipse_fraction_circular(a, 0.0), 0.3780, 5e-4);  // ~35.8 min of 94.6 min
    EXPECT_EQ(eclipse_fraction_circular(a, 75.0 * kDeg), 0.0);    // beyond beta* ~ 68 deg
}

TEST(MagField, DipoleGeometryAndMagnitude) {
    const double g10 = -29404.8e-9, g11 = -1450.9e-9, h11 = 4652.5e-9;
    const Vec3 g{g11, h11, g10};
    const double r = kREarth + 500.0e3;
    // Along the dipole axis the field is exactly twice the field on the magnetic equator.
    const Vec3 axis = g.unit();
    const Vec3 perp = axis.cross(Vec3{1, 0, 0}).unit();
    const double b_pole = dipole_field_ecef(axis * r, g10, g11, h11).norm();
    const double b_eq = dipole_field_ecef(perp * r, g10, g11, h11).norm();
    EXPECT_NEAR(b_pole / b_eq, 2.0, 1e-12);
    EXPECT_NEAR(b_eq, g.norm() * std::pow(kREarth / r, 3), 1e-15);
    EXPECT_GT(b_eq, 20e-6);
    EXPECT_LT(b_pole, 55e-6);
    // Dipole tilt ~9.4 deg; field on the geographic equator points north (+z).
    EXPECT_NEAR(std::acos(-axis.z) / kDeg, 9.41, 0.05);
    EXPECT_GT(dipole_field_ecef({r, 0, 0}, g10, g11, h11).z, 0.0);
}

TEST(Environment, InitGivesTimeZeroOutputsAndStepIsDeterministic) {
    Environment e1, e2;
    EnvironmentOut o1, o2;
    e1.init(o1);
    // t = 0 state (at the ascending node), not t = dt: |r| = a and r_z = 0 whatever the RAAN.
    EXPECT_NEAR(Vec3::from(o1.r_eci).norm(), kREarth + e1.orbit.altitude, 1e-6);
    EXPECT_NEAR(o1.r_eci[2], 0.0, 1e-6);
    EXPECT_DOUBLE_EQ(e1.jd, e1.epoch_jd);
    EXPECT_NEAR(Vec3::from(o1.sun_eci).norm(), 1.0, 1e-12);
    EXPECT_GT(o1.solar_flux, 1400.0);  // early January: near perihelion (1361 / 0.983^2 ~ 1408)
    EXPECT_LT(o1.solar_flux, 1415.0);
    EXPECT_TRUE(o1.eclipse == 0.0 || o1.eclipse == 1.0);
    const double b = Vec3::from(o1.b_eci).norm();
    EXPECT_GT(b, 20e-6);
    EXPECT_LT(b, 55e-6);

    e2.init(o2);
    for (int k = 0; k < 3000; ++k) {
        e1.step(1.0, o1);
        e2.step(1.0, o2);
    }
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(o1.r_eci[i], o2.r_eci[i]);
        EXPECT_EQ(o1.b_eci[i], o2.b_eci[i]);
    }
    EXPECT_EQ(o1.beta, o2.beta);
    EXPECT_NEAR(e1.jd, e1.epoch_jd + 3000.0 / 86400.0, 1e-9);
}

TEST(Environment, EclipseFractionOverTwoOrbitsMatchesBetaAtEpoch) {
    // Whole-model check: real Sun + J2 orbit; eclipse fraction vs analytic at the mean beta.
    Environment e;
    EnvironmentOut out;
    e.init(out);
    double shadow = 0.0, beta_sum = 0.0;
    const int steps = 11400;
    for (int k = 0; k < steps; ++k) {
        e.step(1.0, out);
        shadow += out.eclipse;
        beta_sum += out.beta;
    }
    const double expected = eclipse_fraction_circular(kREarth + e.orbit.altitude, beta_sum / steps);
    EXPECT_NEAR(shadow / steps, expected, 0.02 * expected + 0.005);
}

TEST(Environment, LtanControlsBetaAndEclipses) {
    auto beta_at = [](double ltan) {
        Environment e;
        e.ltan_hours = ltan;
        EnvironmentOut out;
        e.init(out);
        return out.beta / kDeg;
    };
    EXPECT_LT(std::abs(beta_at(12.0)), 30.0);  // noon-midnight orbit: Sun near the orbit plane
    // Dawn-dusk orbit: Sun near the orbit normal. In early January |beta| ~ 90 - (i - 90) - |dec| ~ 59.6 deg.
    EXPECT_GT(std::abs(beta_at(6.0)), 50.0);
    const double b1030 = std::abs(beta_at(10.5));
    EXPECT_GT(b1030, 10.0);
    EXPECT_LT(b1030, 35.0);
    // The 10:30 default must have eclipses (EPS/thermal coupling depends on them).
    EXPECT_GT(eclipse_fraction_circular(kREarth + 500.0e3, b1030 * kDeg), 0.3);
}

TEST(Environment, NegativeLtanKeepsUserRaan) {
    Environment e;
    e.ltan_hours = -1.0;
    e.orbit.raan = 1.234;
    EnvironmentOut out;
    e.init(out);
    EXPECT_DOUBLE_EQ(e.orbit.raan, 1.234);
}
