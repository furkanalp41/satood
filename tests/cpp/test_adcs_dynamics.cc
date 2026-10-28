// T12: ADCS truth dynamics — conservation laws, Euler-equation physics, wheel/MTQ models, hooks.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "adcs/include/AdcsDynamics.hh"
#include "adcs/include/adcs_torques.hh"
#include "common/include/attitude.hh"
#include "common/include/constants.hh"
#include "common/include/rng.hh"

using namespace satood;

namespace {

// Environment far from Earth's field and gravity: isolates internal dynamics when needed.
EnvironmentOut quiet_env() {
    EnvironmentOut e;
    e.r_eci[0] = kREarth + 500.0e3;
    return e;  // b_eci = 0
}

// No external torques, no friction: a pure rigid body with wheels.
AdcsDynamics ideal() {
    AdcsDynamics d;
    d.gravity_gradient = 0;
    for (double& m : d.residual_dipole) m = 0.0;
    d.wheel_viscous = 0.0;
    d.wheel_coulomb = 0.0;
    return d;
}

struct Rig {
    AdcsDynamics dyn;
    EnvironmentOut env = quiet_env();
    ActuatorCommand cmd;
    ComponentFaults faults;
    PowerState power;
    AttitudeState att;
    PowerDemand demand;
    explicit Rig(const AdcsDynamics& d) : dyn(d) { dyn.init(env, power, att, demand); }
    void step(int n, double dt = 0.1) {
        for (int k = 0; k < n; ++k) dyn.step(dt, env, cmd, faults, power, att, demand);
    }
    Vec3 h() const {
        double v[3];
        dyn.angular_momentum_inertial(v);
        return Vec3::from(v);
    }
};

}  // namespace

TEST(AdcsDynamics, TorqueFreeConservesEnergyAndInertialMomentum) {
    AdcsDynamics d = ideal();
    d.w0[0] = 0.01; d.w0[1] = -0.02; d.w0[2] = 0.015;
    d.wheel_speed0[0] = 50.0; d.wheel_speed0[2] = -30.0;
    Rig rig(d);
    const Vec3 h0 = rig.h();
    const double e0 = rig.dyn.kinetic_energy();
    rig.step(6000);  // 600 s
    EXPECT_LT((rig.h() - h0).norm() / h0.norm(), 1e-10);
    EXPECT_NEAR(rig.dyn.kinetic_energy(), e0, 1e-10 * e0);
    EXPECT_NEAR(Quat::from(rig.dyn.q_b_i).norm(), 1.0, 1e-12);
}

namespace {

// 600 s of random wheel commands (new command every second) with friction on and no external torque.
// Returns |H_end - H_0| and the largest wheel momentum reached (the scale of the momentum exchanged).
std::pair<double, double> random_internal_torques(double dt) {
    AdcsDynamics d = ideal();
    d.wheel_viscous = 1e-8;  // friction is internal too (wheel <-> body)
    d.wheel_coulomb = 2e-6;
    d.w0[0] = 0.003; d.w0[1] = 0.001; d.w0[2] = -0.002;
    Rig rig(d);
    const Vec3 h0 = rig.h();
    Rng rng(11, Stream::Adcs);
    double hw_max = 0.0;
    const int per_second = static_cast<int>(std::lround(1.0 / dt));
    for (int s = 0; s < 600; ++s) {
        for (double& t : rig.cmd.rw_torque_cmd) t = rng.uniform(-1e-3, 1e-3);
        rig.step(per_second, dt);
        for (double w : rig.dyn.wheel_speed) hw_max = std::max(hw_max, std::abs(w) * d.wheel_inertia);
    }
    return {(rig.h() - h0).norm(), hw_max};
}

}  // namespace

TEST(AdcsDynamics, InternalWheelTorquesAndFrictionConserveTotalMomentum) {
    const auto [dh, hw_max] = random_internal_torques(0.1);
    EXPECT_GT(hw_max, 5e-3);           // momentum really moved into the wheels (not vacuous)
    EXPECT_LT(dh / hw_max, 1e-8);      // relative to the momentum exchanged
}

TEST(AdcsDynamics, MomentumErrorIsPureRk4TruncationFourthOrder) {
    // The equations conserve H exactly; any drift must be integration error converging as dt^4.
    const double e1 = random_internal_torques(0.1).first;
    const double e2 = random_internal_torques(0.05).first;
    EXPECT_GT(e1 / e2, 12.0);
    EXPECT_LT(e1 / e2, 20.0);
}

TEST(AdcsDynamics, DzhanibekovIntermediateAxisFlipsMajorMinorAreStable) {
    // J = diag(0.12, 0.13, 0.04): x is the intermediate axis, y major, z minor.
    auto min_ratio = [](int axis, double t_end) {
        AdcsDynamics d = ideal();
        for (int i = 0; i < 3; ++i) d.w0[i] = 1e-4;
        d.w0[axis] = 0.5;
        Rig rig(d);
        double lo = 1.0;
        for (int k = 0; k < static_cast<int>(t_end / 0.05); ++k) {
            rig.step(1, 0.05);
            lo = std::min(lo, rig.dyn.w_b[axis] / 0.5);
        }
        return lo;
    };
    EXPECT_LT(min_ratio(0, 300.0), -0.8);  // spin about x reverses (tumbles) within minutes
    EXPECT_GT(min_ratio(1, 300.0), 0.99);  // major axis: stable
    EXPECT_GT(min_ratio(2, 300.0), 0.99);  // minor axis: stable without energy dissipation
}

TEST(AdcsDynamics, MomentumExchangeMatchesClosedForm) {
    AdcsDynamics d = ideal();
    Rig rig(d);
    const double tau = 5e-4;
    rig.cmd.rw_torque_cmd[RW_3] = tau;
    rig.step(10);  // 1 s
    const double js_z = 0.04 - d.wheel_inertia;
    EXPECT_NEAR(rig.dyn.w_b[2], -tau / js_z, 1e-9);                          // body spins opposite
    EXPECT_NEAR(rig.dyn.wheel_speed[RW_3], tau / d.wheel_inertia + tau / js_z, 1e-6);
    EXPECT_NEAR(rig.h().norm(), 0.0, 1e-12);
}

TEST(AdcsDynamics, WheelTorqueAndSpeedSaturation) {
    AdcsDynamics d = ideal();
    d.wheel_speed0[RW_1] = d.wheel_speed_max;
    Rig rig(d);
    rig.cmd.rw_torque_cmd[RW_1] = 0.01;   // would accelerate past the limit
    rig.cmd.rw_torque_cmd[RW_2] = 0.01;   // 10x the motor limit
    rig.step(1);
    EXPECT_EQ(rig.dyn.wheel_torque[RW_1], 0.0);
    EXPECT_LE(rig.dyn.wheel_speed[RW_1], d.wheel_speed_max + 1e-9);
    EXPECT_DOUBLE_EQ(rig.dyn.wheel_torque[RW_2], d.wheel_torque_max);
    rig.cmd.rw_torque_cmd[RW_1] = -0.01;  // braking is always allowed
    rig.step(1);
    EXPECT_DOUBLE_EQ(rig.dyn.wheel_torque[RW_1], -d.wheel_torque_max);
}

TEST(AdcsDynamics, FrictionHookScalesSpinDownAndOtherHooksDoNotLeak) {
    auto spin_down = [](double mult, ComponentFaults extra) {
        AdcsDynamics d;
        d.gravity_gradient = 0;
        d.wheel_speed0[RW_1] = 300.0;
        Rig rig(d);
        rig.faults = extra;
        rig.faults.rw_friction_mult[RW_1] = mult;
        rig.step(10);
        return 300.0 - rig.dyn.wheel_speed[RW_1];
    };
    const double base = spin_down(1.0, ComponentFaults());
    EXPECT_GT(base, 0.0);
    EXPECT_NEAR(spin_down(5.0, ComponentFaults()) / base, 5.0, 0.01);  // C3: rw_friction
    // Hooks of other subsystems must not change ADCS (FI-07 at model level).
    ComponentFaults others;
    others.panel_eta_mult[PANEL_DEP] = 0.3;
    others.heater_stuck_on = 1;
    others.batt_capacity_mult = 0.7;
    EXPECT_EQ(spin_down(1.0, others), base);
}

TEST(AdcsTorques, GravityGradientFormulaAndEquilibrium) {
    const Mat3 j = Mat3::diag(0.12, 0.13, 0.04);
    const double r = kREarth + 500.0e3, th = 30.0 * kPi / 180.0;
    const Vec3 tau = gravity_gradient_torque(Vec3{std::sin(th), 0.0, std::cos(th)} * r, j);
    const double expected = 3.0 * kMuEarth / (r * r * r) * std::sin(th) * std::cos(th) * (0.12 - 0.04);
    EXPECT_NEAR(tau.y, expected, 1e-15);
    EXPECT_NEAR(tau.x, 0.0, 1e-18);
    EXPECT_NEAR(tau.z, 0.0, 1e-18);
    EXPECT_NEAR(gravity_gradient_torque({0, 0, r}, j).norm(), 0.0, 1e-20);  // principal axis to nadir
    EXPECT_LT(std::abs(expected), 1e-6);  // ~1e-7 N*m: tiny but not negligible over hours
}

TEST(AdcsTorques, MagnetorquerTorqueAndDipoleLimit) {
    AdcsDynamics d = ideal();
    Rig rig(d);
    rig.env.b_eci[0] = 2e-5; rig.env.b_eci[1] = -1e-5; rig.env.b_eci[2] = 3e-5;
    rig.cmd.mtq_dipole_cmd[0] = 0.5; rig.cmd.mtq_dipole_cmd[1] = -0.5; rig.cmd.mtq_dipole_cmd[2] = 0.1;
    rig.step(1);
    EXPECT_DOUBLE_EQ(rig.dyn.mtq_dipole[0], 0.2);
    EXPECT_DOUBLE_EQ(rig.dyn.mtq_dipole[1], -0.2);
    EXPECT_DOUBLE_EQ(rig.dyn.mtq_dipole[2], 0.1);
    const Vec3 tau = Vec3::from(rig.dyn.torque_ext);
    EXPECT_NEAR(tau.dot(Vec3::from(rig.att.b_b)), 0.0, 1e-18);  // m x B is perpendicular to B
    EXPECT_GT(tau.norm(), 1e-6);
}

TEST(AdcsDynamics, PowerDemandFollowsWheelTorqueAndMtq) {
    AdcsDynamics d = ideal();
    Rig rig(d);
    rig.demand.power[LOAD_PAYLOAD] = 3.0;  // other loads must not be touched
    rig.step(1);
    const double v = rig.power.bus_voltage;
    const double idle = v * 3 * d.wheel_idle_current + d.electronics_power;
    EXPECT_NEAR(rig.demand.power[LOAD_ADCS], idle, 1e-12);
    rig.cmd.rw_torque_cmd[RW_2] = d.wheel_torque_max;
    rig.cmd.mtq_dipole_cmd[0] = 0.1;
    rig.step(1);
    const double loaded = idle + v * d.wheel_torque_max / d.wheel_kt + 0.5 * d.mtq_power_max;
    EXPECT_NEAR(rig.dyn.power_now, loaded, 1e-12);  // instantaneous: this step
    rig.step(10);                                    // a full 1 s window at the loaded level
    EXPECT_NEAR(rig.demand.power[LOAD_ADCS], loaded, 1e-12);
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], 3.0);
    EXPECT_NEAR(rig.dyn.wheel_current[RW_2], d.wheel_idle_current + d.wheel_torque_max / d.wheel_kt, 1e-15);
}

TEST(AdcsDynamics, PowerDemandIsTheMeanOverTheEpsInterval) {  // review #53 point 1
    AdcsDynamics d = ideal();
    Rig rig(d);
    const double v = rig.power.bus_voltage;
    const double idle = v * 3 * d.wheel_idle_current + d.electronics_power;
    const double extra = v * d.wheel_torque_max / d.wheel_kt;
    for (int k = 0; k < 20; ++k) {  // torque on every other 0.1 s step
        rig.cmd.rw_torque_cmd[RW_1] = (k % 2 == 0) ? d.wheel_torque_max : 0.0;
        rig.step(1);
    }
    EXPECT_NEAR(rig.demand.power[LOAD_ADCS], idle + 0.5 * extra, 1e-12);
    EXPECT_NEAR(rig.dyn.power_now, idle, 1e-12);  // the last step alone would mislead EPS
}

TEST(AdcsDynamics, EnergySeenByOneHertzEpsEqualsTrueEnergy) {
    AdcsDynamics d = ideal();
    Rig rig(d);
    Rng rng(21, Stream::Adcs);
    double e_true = 0.0, e_eps = 0.0;
    for (int s = 0; s < 60; ++s) {      // EPS integrates [s, s + 1] with the demand it reads at s + 1
        for (int k = 0; k < 10; ++k) {  // ADCS commands change every 0.1 s
            rig.cmd.rw_torque_cmd[RW_3] = rng.uniform(-1e-3, 1e-3);
            rig.cmd.mtq_dipole_cmd[1] = rng.uniform(-0.2, 0.2);
            rig.step(1);
            e_true += rig.dyn.power_now * 0.1;
        }
        e_eps += rig.demand.power[LOAD_ADCS] * 1.0;
    }
    EXPECT_NEAR(e_eps, e_true, 1e-9 * e_true);
}

TEST(AdcsDynamics, AttitudeOutputsConsistentWithQuaternion) {
    AdcsDynamics d;
    const Quat q0 = axis_angle_to_quat({1, 2, 3}, 0.8);
    q0.to(d.q0);
    EnvironmentOut env = quiet_env();
    env.sun_eci[0] = 0.0; env.sun_eci[1] = 1.0; env.sun_eci[2] = 0.0;
    env.b_eci[2] = 3e-5;
    PowerState power;
    AttitudeState att;
    PowerDemand demand;
    d.init(env, power, att, demand);
    const Quat q = Quat::from(att.q_b_i);
    const Vec3 sun_b = q.to_body({0, 1, 0}), nadir_b = q.to_body({-1, 0, 0}), b_b = q.to_body({0, 0, 3e-5});
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(att.sun_b[i], (&sun_b.x)[i], 1e-12);
        EXPECT_NEAR(att.nadir_b[i], (&nadir_b.x)[i], 1e-12);
        EXPECT_NEAR(att.b_b[i], (&b_b.x)[i], 1e-18);
    }
}

TEST(AdcsDynamics, Deterministic) {
    AdcsDynamics d;
    d.w0[0] = 0.01;
    Rig a(d), b(d);
    a.cmd.rw_torque_cmd[0] = b.cmd.rw_torque_cmd[0] = 2e-4;
    a.step(3000);
    b.step(3000);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(a.dyn.q_b_i[i], b.dyn.q_b_i[i]);
    for (int k = 0; k < RW_COUNT; ++k) EXPECT_EQ(a.dyn.wheel_speed[k], b.dyn.wheel_speed[k]);
}

namespace {

// 60 s with gravity gradient, residual dipole and random MTQ / wheel commands held per 0.1 s.
// Returns (|H(t) - H(0) - impulse|, |impulse|) for integration step dt (0.1 / n).
std::pair<double, double> impulse_mismatch(double dt) {
    AdcsDynamics d;
    d.w0[0] = 0.01; d.w0[1] = -0.005;
    EnvironmentOut env;
    env.r_eci[0] = kREarth + 500.0e3; env.b_eci[1] = 2e-5; env.b_eci[2] = -3e-5;
    PowerState power; AttitudeState att; PowerDemand demand; ActuatorCommand cmd; ComponentFaults faults;
    d.init(env, power, att, demand);
    double h0[3];
    d.angular_momentum_inertial(h0);
    Rng rng(5, Stream::Adcs);
    const int sub = static_cast<int>(std::lround(0.1 / dt));
    for (int k = 0; k < 600; ++k) {
        for (double& m : cmd.mtq_dipole_cmd) m = rng.uniform(-0.2, 0.2);
        for (double& t : cmd.rw_torque_cmd) t = rng.uniform(-1e-3, 1e-3);
        for (int j = 0; j < sub; ++j) d.step(dt, env, cmd, faults, power, att, demand);
    }
    const Vec3 imp = Vec3::from(d.impulse_inertial);
    return {(Vec3::from(d.h_inertial) - Vec3::from(h0) - imp).norm(), imp.norm()};
}

}  // namespace

TEST(AdcsDynamics, MomentumChangeEqualsExternalImpulse) {
    // Angular impulse theorem with all external torques on: H(t) - H(0) = integral of tau_ext dt.
    const auto [e1, imp] = impulse_mismatch(0.1);
    const auto [e2, imp2] = impulse_mismatch(0.05);
    EXPECT_GT(imp, 1e-6);                 // external torques really acted (non-vacuous)
    EXPECT_LT(e1 / imp, 1e-6);
    EXPECT_GT(e1 / e2, 12.0);             // the mismatch is RK4 truncation error (~dt^4) ...
    EXPECT_LT(e1 / e2, 20.0);             // ... not a modelling error
    EXPECT_NEAR(imp2, imp, 1e-3 * imp);
}
