/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS truth dynamics implementation)
*******************************************************************************/
#include "adcs/include/AdcsDynamics.hh"

#include <array>
#include <cmath>

#include "adcs/include/adcs_torques.hh"
#include "common/include/attitude.hh"
#include "common/include/mat3.hh"
#include "common/include/ode.hh"

using satood::Mat3;
using satood::Quat;
using satood::Vec3;

namespace {

Mat3 to_mat(const double m[3][3]) {
    Mat3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j];
    return r;
}

Vec3 axis_of(const double a[RW_COUNT][3], int j) { return Vec3{a[j][0], a[j][1], a[j][2]}.unit(); }

}  // namespace

AdcsDynamics::AdcsDynamics()
    // Reference 6U-class values; rationale per parameter in docs/notes/ADCS_DYNAMICS.md.
    : inertia{{0.12, 0.0, 0.0}, {0.0, 0.13, 0.0}, {0.0, 0.0, 0.04}},
      wheel_axis{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
      wheel_inertia(1.6e-5), wheel_torque_max(1.0e-3), wheel_speed_max(628.3), wheel_viscous(1.0e-8),
      wheel_coulomb(2.0e-6), wheel_coulomb_eps(1.0), wheel_kt(4.0e-3), wheel_idle_current(0.03),
      mtq_dipole_max(0.2), mtq_power_max(0.2), electronics_power(0.4), demand_window(1.0),
      residual_dipole{1e-3, 1e-3, 1e-3},
      gravity_gradient(1), q0{1, 0, 0, 0}, w0{0, 0, 0}, wheel_speed0{0, 0, 0}, q_b_i{1, 0, 0, 0},
      w_b{0, 0, 0}, wheel_speed{0, 0, 0}, wheel_torque{0, 0, 0}, wheel_friction_torque{0, 0, 0},
      wheel_current{0, 0, 0}, mtq_dipole{0, 0, 0}, torque_ext{0, 0, 0}, h_inertial{0, 0, 0}, impulse_inertial{0, 0, 0}, power_now(0.0),
      power_history{}, power_history_count(0), power_history_next(0), time(0.0) {}

void AdcsDynamics::init(const EnvironmentOut& env, const PowerState& power, AttitudeState& att,
                        PowerDemand& demand) {
    Quat::from(q0).normalized().to(q_b_i);
    for (int i = 0; i < 3; ++i) w_b[i] = w0[i];
    for (int j = 0; j < RW_COUNT; ++j) {
        wheel_speed[j] = wheel_speed0[j];
        wheel_torque[j] = 0.0;
        wheel_friction_torque[j] = satood::wheel_friction(wheel_speed[j], wheel_viscous, wheel_coulomb,
                                                          wheel_coulomb_eps);
        wheel_current[j] = wheel_idle_current;
    }
    for (double& m : mtq_dipole) m = 0.0;
    for (double& j : impulse_inertial) j = 0.0;
    time = 0.0;
    power_history_count = 0;
    power_history_next = 0;
    write_outputs(env, power, att);
    demand.power[LOAD_ADCS] = power_now;  // nothing to average yet; EPS first integrates at t = 1 s
}

void AdcsDynamics::step(double dt, const EnvironmentOut& env, const ActuatorCommand& cmd,
                        const ComponentFaults& faults, const PowerState& power, AttitudeState& att,
                        PowerDemand& demand) {
    const Mat3 j_total = to_mat(inertia);
    Vec3 axes[RW_COUNT];
    // J_s = J - I_w * sum(a a^T): inertia of the body without the wheels' spin-axis inertia.
    Mat3 j_s = j_total;
    for (int k = 0; k < RW_COUNT; ++k) {
        axes[k] = axis_of(wheel_axis, k);
        const double a[3] = {axes[k].x, axes[k].y, axes[k].z};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) j_s.m[r][c] -= wheel_inertia * a[r] * a[c];
    }
    const Mat3 j_s_inv = j_s.inverse();

    // Commands and environment are held over [t - dt, t] (zero-order hold).
    double tau_cmd[RW_COUNT], k_f[RW_COUNT];
    for (int k = 0; k < RW_COUNT; ++k) {
        tau_cmd[k] = satood::clamp_abs(cmd.rw_torque_cmd[k], wheel_torque_max);
        k_f[k] = faults.rw_friction_mult[k];
    }
    const Vec3 m_cmd{satood::clamp_abs(cmd.mtq_dipole_cmd[0], mtq_dipole_max),
                     satood::clamp_abs(cmd.mtq_dipole_cmd[1], mtq_dipole_max),
                     satood::clamp_abs(cmd.mtq_dipole_cmd[2], mtq_dipole_max)};
    const Vec3 m_total = m_cmd + Vec3::from(residual_dipole);
    const Vec3 r_eci = Vec3::from(env.r_eci), b_eci = Vec3::from(env.b_eci);
    const bool gg = gravity_gradient != 0;

    // Motor torque with the back-EMF speed limit, decided at the start of the interval and held (ZOH)
    // like the command itself: no torque that would push |w| beyond the limit. Deciding it inside the
    // RK4 stages would make the derivative discontinuous and degrade RK4 to first order there; the
    // price is an overshoot of at most wheel_torque_max * dt / wheel_inertia (~6 rad/s, 1 %).
    double tau_motor[RW_COUNT];
    for (int k = 0; k < RW_COUNT; ++k) {
        const double w = wheel_speed[k];
        tau_motor[k] = (std::abs(w) >= wheel_speed_max && tau_cmd[k] * w > 0.0) ? 0.0 : tau_cmd[k];
    }
    auto friction = [&](int k, double w) {
        return k_f[k] * satood::wheel_friction(w, wheel_viscous, wheel_coulomb, wheel_coulomb_eps);
    };
    auto external = [&](const Quat& q_unit) {
        Vec3 tau = satood::magnetic_torque(m_total, q_unit.to_body(b_eci));
        if (gg) tau += satood::gravity_gradient_torque(q_unit.to_body(r_eci), j_total);
        return tau;
    };

    // States 10..12 accumulate the external angular impulse in the inertial frame (diagnostic only).
    auto f = [&](double, const std::array<double, 13>& x, std::array<double, 13>& dx) {
        const Quat q{x[0], x[1], x[2], x[3]};
        const Vec3 w{x[4], x[5], x[6]};
        Vec3 h_wheels, a_u;
        double u[RW_COUNT];
        for (int k = 0; k < RW_COUNT; ++k) {
            u[k] = tau_motor[k] - friction(k, x[7 + k]);  // net torque on wheel k (internal)
            h_wheels += axes[k] * (wheel_inertia * x[7 + k]);
            a_u += axes[k] * u[k];
        }
        const Quat q_unit = q.normalized();
        const Vec3 tau_ext = external(q_unit);
        const Vec3 w_dot = j_s_inv * (tau_ext - w.cross(j_total * w + h_wheels) - a_u);
        const Quat q_dot = satood::quat_derivative(q, w);
        const Vec3 tau_i = q_unit.to_inertial(tau_ext);
        dx = {q_dot.w, q_dot.x, q_dot.y, q_dot.z, w_dot.x, w_dot.y, w_dot.z,
              u[0] / wheel_inertia - axes[0].dot(w_dot), u[1] / wheel_inertia - axes[1].dot(w_dot),
              u[2] / wheel_inertia - axes[2].dot(w_dot), tau_i.x, tau_i.y, tau_i.z};
    };

    std::array<double, 13> x{q_b_i[0], q_b_i[1], q_b_i[2], q_b_i[3], w_b[0], w_b[1], w_b[2],
                             wheel_speed[0], wheel_speed[1], wheel_speed[2],
                             impulse_inertial[0], impulse_inertial[1], impulse_inertial[2]};
    satood::rk4_step<13>(f, time, dt, x);
    for (int i = 0; i < 3; ++i) impulse_inertial[i] = x[10 + i];
    const Quat q = Quat{x[0], x[1], x[2], x[3]}.normalized();
    q.to(q_b_i);
    for (int i = 0; i < 3; ++i) w_b[i] = x[4 + i];
    for (int k = 0; k < RW_COUNT; ++k) {
        wheel_speed[k] = x[7 + k];
        wheel_torque[k] = tau_motor[k];
        wheel_friction_torque[k] = friction(k, wheel_speed[k]);
        wheel_current[k] = wheel_idle_current + std::abs(wheel_torque[k]) / wheel_kt;
    }
    m_cmd.to(mtq_dipole);
    external(q).to(torque_ext);
    time += dt;
    write_outputs(env, power, att);
    demand.power[LOAD_ADCS] = windowed_power(dt);
}

// PowerDemand semantics (INTERFACES 4.2): mean power over the interval the consumer integrates.
// Per-step power is exact over its step (commands held), so the mean of the last N = window/dt steps is
// the exact average over [t - window, t] that EPS integrates at its 1 Hz step.
double AdcsDynamics::windowed_power(double dt) {
    power_history[power_history_next] = power_now;
    power_history_next = (power_history_next + 1) % ADCS_POWER_HISTORY;
    if (power_history_count < ADCS_POWER_HISTORY) ++power_history_count;
    long n = std::lround(demand_window / dt);
    if (n < 1) n = 1;
    if (n > power_history_count) n = power_history_count;
    double sum = 0.0;
    for (long k = 1; k <= n; ++k) {
        sum += power_history[(power_history_next - k + ADCS_POWER_HISTORY) % ADCS_POWER_HISTORY];
    }
    return sum / static_cast<double>(n);
}

void AdcsDynamics::write_outputs(const EnvironmentOut& env, const PowerState& power, AttitudeState& att) {
    const Quat q = Quat::from(q_b_i);
    for (int i = 0; i < 4; ++i) att.q_b_i[i] = q_b_i[i];
    for (int i = 0; i < 3; ++i) att.w_b[i] = w_b[i];
    q.to_body(Vec3::from(env.sun_eci)).to(att.sun_b);
    q.to_body(-Vec3::from(env.r_eci).unit()).to(att.nadir_b);
    q.to_body(Vec3::from(env.b_eci)).to(att.b_b);

    double current = 0.0, p_mtq = 0.0;
    for (int k = 0; k < RW_COUNT; ++k) current += wheel_current[k];
    for (double m : mtq_dipole) p_mtq += std::abs(m) / mtq_dipole_max * mtq_power_max;
    power_now = power.bus_voltage * current + p_mtq + electronics_power;
    angular_momentum_inertial(h_inertial);
}

void AdcsDynamics::angular_momentum_inertial(double h[3]) const {
    Vec3 h_b = to_mat(inertia) * Vec3::from(w_b);
    for (int k = 0; k < RW_COUNT; ++k) h_b += axis_of(wheel_axis, k) * (wheel_inertia * wheel_speed[k]);
    Quat::from(q_b_i).to_inertial(h_b).to(h);
}

double AdcsDynamics::kinetic_energy() const {
    const Vec3 w = Vec3::from(w_b);
    double e = 0.5 * w.dot(to_mat(inertia) * w);
    for (int k = 0; k < RW_COUNT; ++k) {
        const Vec3 a = axis_of(wheel_axis, k);
        const double abs_rate = wheel_speed[k] + a.dot(w);  // wheel absolute spin rate
        // J already contains I_w a a^T; replace that term by the wheel's absolute spin energy.
        e += 0.5 * wheel_inertia * (abs_rate * abs_rate - a.dot(w) * a.dot(w));
    }
    return e;
}
