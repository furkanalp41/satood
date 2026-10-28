// T14: ADCS flight software in a Trick-free closed loop
// (Environment P10 -> AdcsDynamics P30 -> AdcsSensors P40 -> [fault hook P50] -> AdcsFsw P60).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

#include "adcs/include/AdcsDynamics.hh"
#include "adcs/include/AdcsFsw.hh"
#include "adcs/include/AdcsSensors.hh"
#include "common/include/attitude.hh"
#include "common/include/constants.hh"
#include "environment/include/Environment.hh"

using namespace satood;

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;

struct ClosedLoop {
    Environment env_model;
    EnvironmentOut env;
    AdcsDynamics dyn;
    AdcsSensors sens;
    AdcsFsw fsw;
    ModeCommand mode;
    ActuatorCommand act;
    ComponentFaults faults;
    PowerState power;
    AttitudeState att;
    PowerDemand demand;
    MeasurementFrame meas;
    long k = 0;                                   // 10 Hz tick
    std::function<void(double, MeasurementFrame&)> fault_hook;  // stands in for the P50 FaultInjector

    // Start with the attitude rotated by `offset_deg` about `axis` from the target of `pointing`.
    void init(int pointing, double offset_deg, const Vec3& axis = {1, 1, 0}) {
        mode.pointing = pointing;
        env_model.init(env);
        const Vec3 r = Vec3::from(env.r_eci), v = Vec3::from(env.v_eci);
        const Quat target = pointing == POINT_NADIR
                                ? nadir_target(r, v, {0, 0, -1}, {1, 0, 0})
                                : sun_target(Vec3::from(env.sun_eci), r.cross(v).unit(), {0, 0, 1}, {1, 0, 0});
        (target * axis_angle_to_quat(axis, offset_deg * kDeg)).to(dyn.q0);
        dyn.init(env, power, att, demand);
        sens.init();
        tick();  // t = 0: P40 + P60
    }
    void tick() {
        const double t = 0.1 * static_cast<double>(k);
        if (k > 0) {
            if (k % 10 == 0) env_model.step(1.0, env);
            dyn.step(0.1, env, act, faults, power, att, demand);
        }
        sens.measure(0.1, env, att, dyn, meas);
        if (fault_hook) fault_hook(t, meas);
        fsw.step(0.1, env, mode, meas, act);
        ++k;
    }
    void run_until(double t_end) {
        while (0.1 * static_cast<double>(k) <= t_end + 1e-9) tick();
    }
    double true_error() const { return quat_error_angle(Quat::from(dyn.q_b_i), Quat::from(fsw.q_ref)); }
    double estimation_error() const { return quat_error_angle(Quat::from(dyn.q_b_i), Quat::from(fsw.q_est)); }
    // Max true pointing error over [t0, t1].
    double max_error(double t0, double t1) {
        run_until(t0);
        double worst = 0.0;
        while (0.1 * static_cast<double>(k) <= t1 + 1e-9) {
            tick();
            worst = std::max(worst, true_error());
        }
        return worst;
    }
};

}  // namespace

TEST(AdcsFsw, TriadInitialisationIsExactWithPerfectSensors) {
    ClosedLoop cl;
    cl.sens.gyro_arw = cl.sens.gyro_rrw = cl.sens.gyro_bias0_sigma = 0.0;
    cl.sens.mag_noise = cl.sens.mag_bias_sigma = cl.sens.mag_misalign_sigma = cl.sens.mag_scale_sigma = 0.0;
    cl.sens.sun_noise = 0.0;
    cl.init(POINT_SUN, 40.0);
    EXPECT_EQ(cl.fsw.initialized, 1);
    EXPECT_LT(cl.estimation_error(), 1e-9);
}

TEST(AdcsFsw, Sim04SunPointingConvergesWithinOneDegreeIn600s) {
    ClosedLoop cl;
    cl.init(POINT_SUN, 60.0);
    EXPECT_GT(cl.true_error(), 55.0 * kDeg);
    const double worst_late = cl.max_error(540.0, 600.0);
    EXPECT_LT(worst_late, 1.0 * kDeg);                    // SIM-04
    EXPECT_LT(cl.estimation_error(), 0.5 * kDeg);
    EXPECT_EQ(cl.fsw.ctrl_mode, ADCS_CTRL_POINTING);      // the slew never tripped detumble
}

TEST(AdcsFsw, Sim04NadirPointingConvergesWithinOneDegreeIn600s) {
    ClosedLoop cl;
    cl.init(POINT_NADIR, 60.0, {0, 1, 1});
    EXPECT_LT(cl.max_error(540.0, 600.0), 1.0 * kDeg);
    // Nadir pointing rotates once per orbit: the target rate must be ~n at EVERY 10 Hz step (no jumps
    // when the 1 Hz orbit fix arrives; previously 0 nine times and 10 n once).
    const double n = std::sqrt(kMuEarth / std::pow(kREarth + 500e3, 3));
    for (int s = 0; s < 25; ++s) {
        cl.tick();
        EXPECT_NEAR(Vec3::from(cl.fsw.w_ref).norm(), n, 0.05 * n) << "step " << s;
    }
}

TEST(AdcsFsw, EstimatorStaysBoundedThroughEclipse) {
    // Regression: integrating the gyro bias on the magnetometer alone diverged to 15-48 deg per eclipse.
    for (unsigned long long seed : {1ULL, 2ULL, 3ULL}) {
        ClosedLoop cl;
        cl.sens.seed = seed;
        cl.init(POINT_SUN, 0.0);
        double worst_true = 0.0, worst_est = 0.0, eclipse_time = 0.0;
        while (cl.k * 0.1 <= 5700.0) {  // one orbit, ~35 min of eclipse
            cl.tick();
            if (cl.k * 0.1 < 600.0) continue;
            worst_true = std::max(worst_true, cl.true_error());
            worst_est = std::max(worst_est, cl.estimation_error());
            if (cl.env.eclipse > 0.5) eclipse_time += 0.1;
        }
        EXPECT_GT(eclipse_time, 1800.0) << seed;   // the test really crossed an eclipse
        EXPECT_LT(worst_true, 6.0 * kDeg) << seed;  // magnetometer-only: a few degrees, bounded
        EXPECT_LT(worst_est, 6.0 * kDeg) << seed;
    }
}

TEST(AdcsFsw, GyroBiasEstimateConvergesToTheTrueBias) {
    ClosedLoop cl;
    cl.sens.gyro_rrw = 0.0;
    cl.init(POINT_SUN, 10.0);
    cl.sens.gyro_bias[0] = 2e-4;
    cl.sens.gyro_bias[1] = -1e-4;
    cl.sens.gyro_bias[2] = 1.5e-4;
    cl.run_until(600.0);  // converge (sunlit: sun and magnetic residuals available)
    // Systematic error: mean estimate over the next 600 s. About the Sun line (body z) only the
    // magnetometer observes rotation, so the instantaneous estimate wanders by a few 1e-5 rad/s
    // (magnetometer noise ~0.3 deg per sample); its effect on pointing is ~b_err / kp ~ 0.05 deg.
    double sum[3] = {0, 0, 0};
    int n = 0;
    double worst[3] = {0, 0, 0};
    while (cl.k * 0.1 <= 1200.0) {
        cl.tick();
        for (int i = 0; i < 3; ++i) {
            sum[i] += cl.fsw.bias_est[i];
            worst[i] = std::max(worst[i], std::abs(cl.fsw.bias_est[i] - cl.sens.gyro_bias[i]));
        }
        ++n;
    }
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(sum[i] / n, cl.sens.gyro_bias[i], 2.5e-5) << i;
        EXPECT_LT(worst[i], 8e-5) << i;  // bounded wander
    }
}

TEST(AdcsFsw, MomentumDumpingKeepsWheelMomentumSmall) {
    auto wheel_momentum_after_orbit = [](double dump_gain) {
        ClosedLoop cl;
        cl.fsw.dump_gain = dump_gain;
        cl.dyn.residual_dipole[0] = 5e-3;  // a stronger disturbance makes the effect clear
        cl.init(POINT_SUN, 5.0);
        cl.run_until(5700.0);  // ~1 orbit, including an eclipse
        return Vec3::from(cl.fsw.h_wheels).norm();
    };
    const double with = wheel_momentum_after_orbit(5e-3);
    const double without = wheel_momentum_after_orbit(0.0);
    EXPECT_LT(with, 0.5 * without);
    EXPECT_LT(with, 2e-3);  // well within the ~1e-2 N*m*s wheel capacity
}

TEST(AdcsFsw, BdotDetumblesAHighRate) {
    ClosedLoop cl;
    cl.dyn.w0[0] = 0.10; cl.dyn.w0[1] = -0.08; cl.dyn.w0[2] = 0.06;  // |w| ~ 0.14 rad/s
    cl.init(POINT_SUN, 0.0);
    const double w0 = Vec3::from(cl.dyn.w_b).norm();
    cl.run_until(1.0);
    EXPECT_EQ(cl.fsw.ctrl_mode, ADCS_CTRL_DETUMBLE);
    cl.run_until(3000.0);
    EXPECT_LT(Vec3::from(cl.dyn.w_b).norm(), 0.5 * w0);
}

TEST(AdcsFsw, GyroBiasFaultPropagatesThenIsAbsorbed) {
    // S1 bias of 8 sigma_ref on gyro x from t = 300 s (applied after the sensors, like the P50 injector).
    const double fault = 8.0 * 2.0e-4;
    ClosedLoop base, faulty;
    faulty.fault_hook = [fault](double t, MeasurementFrame& m) {
        if (t >= 300.0) m.value[CH_ADCS_GYRO_X] += fault;
    };
    base.init(POINT_SUN, 2.0);
    faulty.init(POINT_SUN, 2.0);
    const double before = faulty.max_error(200.0, 299.0);
    const double peak = faulty.max_error(300.0, 420.0);
    const double base_peak = base.max_error(300.0, 420.0);
    const double late = faulty.max_error(1000.0, 1100.0);
    EXPECT_GT(peak, 3.0 * std::max(before, base_peak));  // the fault reaches the true attitude
    EXPECT_LT(late, 1.0 * kDeg);                          // ... and the estimator absorbs it
    EXPECT_NEAR(faulty.fsw.bias_est[0] - base.fsw.bias_est[0], fault, 0.1 * fault);
}

TEST(AdcsFsw, WritesOnlyItsOwnChannels) {
    ClosedLoop cl;
    cl.init(POINT_SUN, 10.0);
    cl.run_until(5.0);
    MeasurementFrame before = cl.meas;
    for (int c = 0; c < CH_COUNT; ++c) {
        if (c < CH_ADCS_GYRO_X || c > CH_ADCS_ATT_ERR) before.value[c] = -999.0;
    }
    MeasurementFrame frame = before;
    cl.fsw.step(0.1, cl.env, cl.mode, frame, cl.act);
    const std::set<int> own = {CH_ADCS_MTQ_X_CMD, CH_ADCS_MTQ_Y_CMD, CH_ADCS_MTQ_Z_CMD, CH_ADCS_ATT_ERR};
    for (int c = 0; c < CH_COUNT; ++c) {
        if (!own.count(c)) {
            EXPECT_EQ(frame.value[c], before.value[c]) << c;
        }
    }
    EXPECT_NEAR(frame.value[CH_ADCS_ATT_ERR], cl.fsw.att_err, 0.0);
}

TEST(AdcsFsw, ClosedLoopIsDeterministic) {
    ClosedLoop a, b;
    a.init(POINT_SUN, 30.0);
    b.init(POINT_SUN, 30.0);
    a.run_until(120.0);
    b.run_until(120.0);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(a.dyn.q_b_i[i], b.dyn.q_b_i[i]);
    for (int i = 0; i < 3; ++i) EXPECT_EQ(a.fsw.bias_est[i], b.fsw.bias_est[i]);
}
