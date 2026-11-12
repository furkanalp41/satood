// T13: ADCS sensor models — noise statistics (incl. Allan deviation), constant errors, validity, scope.
#include <gtest/gtest.h>

#include <cmath>
#include <set>
#include <vector>

#include "adcs/include/AdcsSensors.hh"
#include "common/include/mat3.hh"
#include "common/include/vec.hh"
#include "telemetry/include/TelemetryBus.hh"

using namespace satood;

namespace {

constexpr double kDt = 0.1;

struct SensorRig {
    AdcsSensors s;
    AdcsDynamics dyn;
    EnvironmentOut env;
    AttitudeState att;
    MeasurementFrame meas;
    SensorRig() {
        att.w_b[0] = 0.01; att.w_b[1] = -0.02; att.w_b[2] = 0.005;
        att.b_b[0] = 2e-5; att.b_b[1] = -1e-5; att.b_b[2] = 3e-5;
        const Vec3 sun = Vec3{0.3, -0.5, 0.8}.unit();
        sun.to(att.sun_b);
    }
    void init() { s.init(); }
    void measure() { s.measure(kDt, env, att, dyn, meas); }
};

double mean(const std::vector<double>& x) {
    double m = 0.0;
    for (double v : x) m += v;
    return m / static_cast<double>(x.size());
}

double stddev(const std::vector<double>& x) {
    const double m = mean(x);
    double s = 0.0;
    for (double v : x) s += (v - m) * (v - m);
    return std::sqrt(s / static_cast<double>(x.size() - 1));
}

// Non-overlapping Allan deviation of rate samples y (period dt) at cluster size m (tau = m * dt).
double allan_deviation(const std::vector<double>& y, int m) {
    std::vector<double> avg;
    for (std::size_t k = 0; k + m <= y.size(); k += m) {
        double s = 0.0;
        for (int j = 0; j < m; ++j) s += y[k + j];
        avg.push_back(s / m);
    }
    double acc = 0.0;
    for (std::size_t k = 1; k < avg.size(); ++k) acc += (avg[k] - avg[k - 1]) * (avg[k] - avg[k - 1]);
    return std::sqrt(0.5 * acc / static_cast<double>(avg.size() - 1));
}

}  // namespace

TEST(AdcsSensors, GyroWhiteNoiseAndAllanDeviationMatchArw) {
    SensorRig rig;
    rig.s.gyro_rrw = 0.0;  // isolate angle random walk
    rig.init();
    const double bias = rig.s.gyro_bias[0];
    std::vector<double> y;
    for (int k = 0; k < 36000; ++k) {  // 1 h at 10 Hz
        rig.measure();
        y.push_back(rig.meas.value[CH_ADCS_GYRO_X] - rig.att.w_b[0]);
    }
    const double arw = rig.s.gyro_arw;
    EXPECT_NEAR(mean(y), bias, 4.0 * arw / std::sqrt(kDt) / std::sqrt(36000.0));
    EXPECT_NEAR(stddev(y), arw / std::sqrt(kDt), 0.02 * arw / std::sqrt(kDt));
    // White rate noise: sigma_A(tau) = ARW / sqrt(tau)  (slope -1/2 on the Allan plot).
    EXPECT_NEAR(allan_deviation(y, 10), arw / std::sqrt(1.0), 0.05 * arw);
    EXPECT_NEAR(allan_deviation(y, 100), arw / std::sqrt(10.0), 0.10 * arw / std::sqrt(10.0));
}

TEST(AdcsSensors, GyroBiasRandomWalkVarianceGrowsLinearly) {
    std::vector<double> drift;
    for (unsigned long long seed = 1; seed <= 200; ++seed) {
        SensorRig rig;
        rig.s.seed = seed;
        rig.s.gyro_arw = 0.0;
        rig.init();
        const double b0[3] = {rig.s.gyro_bias[0], rig.s.gyro_bias[1], rig.s.gyro_bias[2]};
        for (int k = 0; k < 1000; ++k) rig.measure();  // 100 s
        for (int i = 0; i < 3; ++i) drift.push_back(rig.s.gyro_bias[i] - b0[i]);
    }
    const double k = AdcsSensors().gyro_rrw;
    const double expected_var = k * k * 100.0;
    const double var = stddev(drift) * stddev(drift);
    EXPECT_NEAR(var / expected_var, 1.0, 0.15);  // 600 samples: ~6 % std of the variance estimate
}

TEST(AdcsSensors, ConstantErrorsAreDrawnInAFixedOrderOnEveryCompiler) {
    // Regression: the three magnetometer scale errors were drawn as the arguments of ONE function call. C++
    // leaves the evaluation order of arguments unspecified (GCC right to left, Clang left to right), so the same
    // seed built a different spacecraft per compiler (found when the WebAssembly build, compiled with Clang,
    // disagreed with the native one). The draw sequence is now explicit: gyro bias x y z, magnetometer bias
    // x y z, misalignment x y z, scale z y x.
    for (unsigned long long seed : {1ULL, 2ULL, 99ULL}) {
        AdcsSensors s;
        s.seed = seed;
        s.init();
        satood::Rng ref(seed, satood::Stream::Adcs);
        for (int i = 0; i < 3; ++i) EXPECT_EQ(s.gyro_bias[i], ref.normal(0.0, s.gyro_bias0_sigma)) << seed;
        for (int i = 0; i < 3; ++i) EXPECT_EQ(s.mag_bias[i], ref.normal(0.0, s.mag_bias_sigma)) << seed;
        double tilt[3];
        for (double& t : tilt) t = ref.normal(0.0, s.mag_misalign_sigma);
        const double scale_z = ref.normal(0.0, s.mag_scale_sigma);
        const double scale_y = ref.normal(0.0, s.mag_scale_sigma);
        const double scale_x = ref.normal(0.0, s.mag_scale_sigma);
        EXPECT_EQ(s.mag_matrix[0][0], 1.0 + scale_x) << seed;
        EXPECT_EQ(s.mag_matrix[1][1], 1.0 + scale_y) << seed;
        EXPECT_EQ(s.mag_matrix[2][2], 1.0 + scale_z) << seed;
        // Skew part [tilt]x: m[2][1] = tilt_x, m[0][2] = tilt_y, m[1][0] = tilt_z.
        EXPECT_EQ(s.mag_matrix[2][1], tilt[0]) << seed;
        EXPECT_EQ(s.mag_matrix[0][2], tilt[1]) << seed;
        EXPECT_EQ(s.mag_matrix[1][0], tilt[2]) << seed;
    }
}

TEST(AdcsSensors, MagnetometerConstantErrorsAndNoise) {
    SensorRig rig;
    rig.init();
    Mat3 m;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) m.m[r][c] = rig.s.mag_matrix[r][c];
    const Vec3 expected = m * Vec3::from(rig.att.b_b) + Vec3::from(rig.s.mag_bias);
    std::vector<double> x;
    for (int k = 0; k < 20000; ++k) {
        rig.measure();
        x.push_back(rig.meas.value[CH_ADCS_MAG_X]);
    }
    EXPECT_NEAR(mean(x), expected.x, 4.0 * rig.s.mag_noise / std::sqrt(20000.0));
    EXPECT_NEAR(stddev(x), rig.s.mag_noise, 0.03 * rig.s.mag_noise);
    // Misalignment and scale stay small: the measured field is within a few sigma of the truth direction.
    const Vec3 b = Vec3::from(rig.att.b_b), mb = m * b;
    const double angle = std::acos(mb.dot(b) / (mb.norm() * b.norm()));
    EXPECT_LT(angle, 5.0 * rig.s.mag_misalign_sigma * std::sqrt(3.0));
    EXPECT_NEAR(mb.norm() / b.norm(), 1.0, 5.0 * rig.s.mag_scale_sigma);
}

TEST(AdcsSensors, SunSensorValidityAndRayleighAngularError) {
    SensorRig rig;
    rig.init();
    rig.env.eclipse = 1.0;
    rig.measure();
    EXPECT_EQ(rig.meas.value[CH_ADCS_SUN_VALID], 0.0);
    EXPECT_EQ(rig.meas.value[CH_ADCS_SUN_X], 0.0);
    EXPECT_EQ(rig.meas.value[CH_ADCS_SUN_Z], 0.0);

    rig.env.eclipse = 0.0;
    const Vec3 truth = Vec3::from(rig.att.sun_b);
    std::vector<double> err;
    for (int k = 0; k < 20000; ++k) {
        rig.measure();
        const Vec3 s{rig.meas.value[CH_ADCS_SUN_X], rig.meas.value[CH_ADCS_SUN_Y], rig.meas.value[CH_ADCS_SUN_Z]};
        ASSERT_EQ(rig.meas.value[CH_ADCS_SUN_VALID], 1.0);
        ASSERT_NEAR(s.norm(), 1.0, 1e-12);
        err.push_back(std::acos(std::min(1.0, s.dot(truth))));
    }
    // Angular error from 2 perpendicular Gaussian components: Rayleigh, mean = sigma * sqrt(pi / 2).
    EXPECT_NEAR(mean(err), rig.s.sun_noise * std::sqrt(3.14159265358979323846 / 2.0), 0.03 * rig.s.sun_noise);
}

TEST(AdcsSensors, WheelTachometerAndCurrent) {
    SensorRig rig;
    rig.dyn.wheel_speed[RW_2] = 250.0;
    rig.dyn.wheel_current[RW_2] = 0.12;
    rig.init();
    std::vector<double> w, i;
    for (int k = 0; k < 20000; ++k) {
        rig.measure();
        w.push_back(rig.meas.value[CH_ADCS_RW2_SPEED]);
        i.push_back(rig.meas.value[CH_ADCS_RW2_CURRENT]);
    }
    EXPECT_NEAR(mean(w), 250.0, 4.0 * rig.s.rw_speed_noise / std::sqrt(20000.0));
    EXPECT_NEAR(stddev(w), rig.s.rw_speed_noise, 0.03 * rig.s.rw_speed_noise);
    EXPECT_NEAR(mean(i), 0.12, 4.0 * rig.s.rw_current_noise / std::sqrt(20000.0));
    EXPECT_NEAR(stddev(i), rig.s.rw_current_noise, 0.03 * rig.s.rw_current_noise);
}

TEST(AdcsSensors, WritesOnlyItsOwnChannels) {
    SensorRig rig;
    rig.init();
    for (double& v : rig.meas.value) v = -999.0;
    rig.measure();
    const std::set<int> own = {CH_ADCS_GYRO_X, CH_ADCS_GYRO_Y, CH_ADCS_GYRO_Z, CH_ADCS_MAG_X, CH_ADCS_MAG_Y,
                               CH_ADCS_MAG_Z, CH_ADCS_SUN_X, CH_ADCS_SUN_Y, CH_ADCS_SUN_Z, CH_ADCS_SUN_VALID,
                               CH_ADCS_RW1_SPEED, CH_ADCS_RW2_SPEED, CH_ADCS_RW3_SPEED, CH_ADCS_RW1_CURRENT,
                               CH_ADCS_RW2_CURRENT, CH_ADCS_RW3_CURRENT};
    for (int c = 0; c < CH_COUNT; ++c) {
        if (own.count(c)) {
            EXPECT_NE(rig.meas.value[c], -999.0) << c;
        } else {
            EXPECT_EQ(rig.meas.value[c], -999.0) << c;  // e.g. mtq_*_cmd and att_err belong to T14
        }
    }
}

TEST(AdcsSensors, DeterministicSeededAndIndependentOfEclipseState) {
    auto gyro_trace = [](unsigned long long seed, bool toggle_eclipse) {
        SensorRig rig;
        rig.s.seed = seed;
        rig.init();
        std::vector<double> out;
        for (int k = 0; k < 500; ++k) {
            rig.env.eclipse = (toggle_eclipse && (k / 37) % 2) ? 1.0 : 0.0;
            rig.measure();
            out.push_back(rig.meas.value[CH_ADCS_GYRO_Y]);
        }
        return out;
    };
    EXPECT_EQ(gyro_trace(7, false), gyro_trace(7, false));
    EXPECT_NE(gyro_trace(7, false), gyro_trace(8, false));
    // The random sequence must not depend on eclipse transitions (fault vs no-fault runs stay comparable).
    EXPECT_EQ(gyro_trace(7, false), gyro_trace(7, true));
}

TEST(Telemetry, PackCopiesTheMeasurementFrame) {
    MeasurementFrame m;
    for (int c = 0; c < CH_COUNT; ++c) m.value[c] = 0.5 * c;
    TelemetryBus bus;
    bus.pack(m);
    for (int c = 0; c < CH_COUNT; ++c) EXPECT_EQ(bus.value[c], 0.5 * c);
    EXPECT_EQ(bus.fault_family, FF_NONE);  // labels are the FaultInjector's (T20), untouched
}
