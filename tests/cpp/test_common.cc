#include <gtest/gtest.h>

#include <cmath>

#include "common/include/constants.hh"
#include "common/include/ode.hh"
#include "common/include/rng.hh"
#include "common/include/vec.hh"

using namespace satood;

TEST(Vec3, CrossAndNorm) {
    const Vec3 x{1, 0, 0}, y{0, 1, 0};
    const Vec3 z = x.cross(y);
    EXPECT_DOUBLE_EQ(z.z, 1.0);
    EXPECT_DOUBLE_EQ(Vec3({3, 4, 0}).norm(), 5.0);
}

TEST(Quat, RotationIsPassiveAndInvertible) {
    // Body rotated +90 deg about inertial Z: inertial X appears as body -Y.
    const double h = std::sqrt(0.5);
    const Quat q{h, 0, 0, h};
    const Vec3 vb = q.to_body({1, 0, 0});
    EXPECT_NEAR(vb.x, 0.0, 1e-12);
    EXPECT_NEAR(vb.y, -1.0, 1e-12);
    const Vec3 vi = q.to_inertial(vb);
    EXPECT_NEAR(vi.x, 1.0, 1e-12);
    EXPECT_NEAR(vi.y, 0.0, 1e-12);
}

TEST(Rk4, HarmonicOscillatorEnergy) {
    std::array<double, 2> x{1.0, 0.0};
    auto f = [](double, const std::array<double, 2>& s, std::array<double, 2>& d) { d = {s[1], -s[0]}; };
    for (int i = 0; i < 6283; ++i) rk4_step<2>(f, 0.0, 1e-3, x);  // ~one period
    EXPECT_NEAR(x[0], std::cos(6.283), 1e-9);
    EXPECT_NEAR(x[0] * x[0] + x[1] * x[1], 1.0, 1e-9);
}

TEST(Rng, StreamsAreDeterministicAndIndependent) {
    Rng a(42, Stream::Adcs), b(42, Stream::Adcs), c(42, Stream::Eps);
    for (int i = 0; i < 100; ++i) {
        const double va = a.normal();
        EXPECT_EQ(va, b.normal());
        EXPECT_NE(va, c.normal());
    }
}

TEST(Rng, NormalMoments) {
    Rng r(7, Stream::Sensors);
    double s = 0.0, s2 = 0.0;
    const int n = 200000;
    for (int i = 0; i < n; ++i) { const double v = r.normal(); s += v; s2 += v * v; }
    EXPECT_NEAR(s / n, 0.0, 0.01);
    EXPECT_NEAR(s2 / n, 1.0, 0.01);
}
