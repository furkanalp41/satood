/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS flight software implementation)
*******************************************************************************/
#include "adcs/include/AdcsFsw.hh"

#include <algorithm>
#include <cmath>

#include "common/include/attitude.hh"
#include "common/include/constants.hh"
#include "common/include/mat3.hh"
#include "common/include/vec.hh"

using satood::Mat3;
using satood::Quat;
using satood::Vec3;

namespace {

Vec3 row3(const double a[3]) { return Vec3{a[0], a[1], a[2]}; }

// Scale a dipole vector so that no axis exceeds the limit (keeps the torque direction).
Vec3 limit_dipole(const Vec3& m, double limit) {
    const double peak = std::max({std::abs(m.x), std::abs(m.y), std::abs(m.z)});
    return peak > limit ? m * (limit / peak) : m;
}

// Rotation by the rate vector w over dt (exact for constant w), right-multiplied: q (x) exp(w dt / 2).
Quat propagate(const Quat& q, const Vec3& w, double dt) {
    const double angle = w.norm() * dt;
    if (angle < 1e-15) return q;
    return (q * satood::axis_angle_to_quat(w, angle)).normalized();
}

}  // namespace

AdcsFsw::AdcsFsw()
    // Gains and their rationale: docs/notes/ADCS_FSW.md.
    : inertia{{0.12, 0.0, 0.0}, {0.0, 0.13, 0.0}, {0.0, 0.0, 0.04}},
      wheel_axis{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}, wheel_inertia(1.6e-5),
      wheel_torque_max(1.0e-3), mtq_dipole_max(0.2), est_kp(0.05), est_ki(6.0e-4), est_w_sun(1.0),
      est_w_mag(0.3), est_min_vector_angle(25.0 * 3.14159265358979323846 / 180.0), ctrl_wn(0.1), ctrl_zeta(0.8), ctrl_slew_rate_max(0.06), dump_gain(5.0e-3), bdot_gain(1.0e5), bdot_window(1.0),
      detumble_on_rate(0.1), detumble_off_rate(0.02), sun_axis_b{0, 0, 1}, sun_secondary_b{1, 0, 0},
      boresight_b{0, 0, -1}, ram_b{1, 0, 0}, initialized(0), ctrl_mode(ADCS_CTRL_POINTING), q_est{1, 0, 0, 0},
      bias_est{0, 0, 0}, w_est{0, 0, 0}, w_prop{0, 0, 0}, q_ref{1, 0, 0, 0}, w_ref{0, 0, 0}, att_err(0.0),
      h_wheels{0, 0, 0}, torque_cmd{0, 0, 0}, mtq_cmd{0, 0, 0}, r_onboard{0, 0, 0}, v_onboard{0, 0, 0}, time(0.0),
      q_ref_prev{1, 0, 0, 0}, q_ref_prev_valid(0), fix_r{0, 0, 0}, fix_v{0, 0, 0}, fix_age(0.0), fix_valid(0),
      b_hist{}, b_hist_count(0), b_hist_next(0) {}

void AdcsFsw::step(double dt, const EnvironmentOut& env, const ModeCommand& mode, MeasurementFrame& meas,
                   ActuatorCommand& act) {
    const double* v = meas.value;
    const Vec3 w_m{v[CH_ADCS_GYRO_X], v[CH_ADCS_GYRO_Y], v[CH_ADCS_GYRO_Z]};
    const Vec3 b_m{v[CH_ADCS_MAG_X], v[CH_ADCS_MAG_Y], v[CH_ADCS_MAG_Z]};
    const Vec3 s_m{v[CH_ADCS_SUN_X], v[CH_ADCS_SUN_Y], v[CH_ADCS_SUN_Z]};
    const bool sun_ok = v[CH_ADCS_SUN_VALID] > 0.5 && s_m.norm() > 0.5;
    const bool mag_ok = b_m.norm() > 1e-9;

    // Onboard references (GPS-like orbit, Sun ephemeris, field model; model error neglected).
    // The orbit fix arrives at 1 Hz; between fixes it is propagated (2nd-order Taylor, ~1.5 mm after 1 s)
    // so that the target attitude moves smoothly at 10 Hz. Without this, the target jumps once per
    // second and its finite-difference rate is 0 nine times and 10x the orbit rate once (torque spikes).
    const Vec3 sun_i = row3(env.sun_eci).unit();
    const Vec3 b_i = row3(env.b_eci);
    const bool new_fix = !fix_valid || env.r_eci[0] != fix_r[0] || env.r_eci[1] != fix_r[1] ||
                         env.r_eci[2] != fix_r[2];
    if (new_fix) {
        for (int i = 0; i < 3; ++i) {
            fix_r[i] = env.r_eci[i];
            fix_v[i] = env.v_eci[i];
        }
        fix_age = 0.0;
        fix_valid = 1;
    } else {
        fix_age += dt;
    }
    const Vec3 r_fix = row3(fix_r), v_fix = row3(fix_v);
    const Vec3 a_grav = r_fix * (-satood::kMuEarth / std::pow(r_fix.norm(), 3));
    const Vec3 r_i = r_fix + v_fix * fix_age + a_grav * (0.5 * fix_age * fix_age);
    const Vec3 v_i = v_fix + a_grav * fix_age;
    r_i.to(r_onboard);
    v_i.to(v_onboard);

    // ---- Estimation: propagate to t with the rate held from the previous step, then correct.
    Quat q = Quat::from(q_est);
    if (initialized) q = propagate(q, row3(w_prop), dt);
    if (!initialized && sun_ok && mag_ok) {
        q = satood::align_two_axes(s_m.unit(), b_m.unit(), sun_i, b_i.unit());  // TRIAD
        initialized = 1;
    }
    Vec3 e;  // Mahony residual: sum of measured x predicted body vectors
    if (initialized) {
        if (sun_ok) e += s_m.unit().cross(q.to_body(sun_i)) * est_w_sun;
        if (mag_ok && b_i.norm() > 1e-12) e += b_m.unit().cross(q.to_body(b_i.unit())) * est_w_mag;
    }
    // Gyro-bias integration only when the attitude is fully observable: Sun AND field measured and not
    // nearly parallel. With one vector (eclipse) or two near-collinear vectors, rotation about that
    // direction is unobservable and magnetometer misalignment/bias look like gyro bias: integrating them
    // made the estimate diverge (15-48 deg per eclipse; ~3 deg when Sun and B came within ~10 deg).
    // The proportional correction still uses every valid vector. docs/notes/ADCS_FSW.md.
    bool observable = sun_ok && mag_ok;
    if (observable) {
        const double c = std::abs(s_m.unit().dot(b_m.unit()));
        observable = c < std::cos(est_min_vector_angle);
    }
    const double ki = observable ? est_ki : 0.0;
    Vec3 bias = row3(bias_est) - e * (ki * dt);
    const Vec3 w_hat = w_m - bias;
    const Vec3 w_next = w_hat + e * est_kp;
    q.to(q_est);
    bias.to(bias_est);
    w_hat.to(w_est);
    w_next.to(w_prop);

    // ---- Controller sub-mode with hysteresis.
    const double rate = w_hat.norm();
    if (ctrl_mode == ADCS_CTRL_POINTING && rate > detumble_on_rate) ctrl_mode = ADCS_CTRL_DETUMBLE;
    if (ctrl_mode == ADCS_CTRL_DETUMBLE && rate < detumble_off_rate) ctrl_mode = ADCS_CTRL_POINTING;

    // ---- Target attitude and rate.
    const Quat qr = mode.pointing == POINT_NADIR
                        ? satood::nadir_target(r_i, v_i, row3(boresight_b), row3(ram_b))
                        : satood::sun_target(sun_i, r_i.cross(v_i).unit(), row3(sun_axis_b), row3(sun_secondary_b));
    Vec3 w_ref_ref;  // target rate in the target frame (finite difference of the target attitude)
    if (q_ref_prev_valid) w_ref_ref = satood::quat_error(qr, Quat::from(q_ref_prev)).vec() * (2.0 / dt);
    const Quat q_err = satood::quat_error(q, qr);  // body relative to target
    const Vec3 w_ref_b = q_err.to_body(w_ref_ref);
    qr.to(q_ref);
    qr.to(q_ref_prev);
    q_ref_prev_valid = 1;
    w_ref_b.to(w_ref);
    att_err = initialized ? satood::quat_error_angle(q, qr) : satood::kPi;

    // ---- Wheel momentum from the tachometers.
    Vec3 axes[RW_COUNT];
    Vec3 h_w;
    for (int k = 0; k < RW_COUNT; ++k) {
        axes[k] = Vec3{wheel_axis[k][0], wheel_axis[k][1], wheel_axis[k][2]}.unit();
        h_w += axes[k] * (wheel_inertia * v[CH_ADCS_RW1_SPEED + k]);
    }
    h_w.to(h_wheels);

    // ---- Magnetometer history for B-dot (finite difference over bdot_window).
    b_hist[b_hist_next][0] = b_m.x;
    b_hist[b_hist_next][1] = b_m.y;
    b_hist[b_hist_next][2] = b_m.z;
    b_hist_next = (b_hist_next + 1) % ADCS_BDOT_HISTORY;
    if (b_hist_count < ADCS_BDOT_HISTORY) ++b_hist_count;

    Vec3 tau, m;
    if (ctrl_mode == ADCS_CTRL_DETUMBLE || !initialized) {
        long lag = std::lround(bdot_window / dt);
        lag = std::min<long>(std::max<long>(lag, 1), ADCS_BDOT_HISTORY - 1);
        if (b_hist_count > lag) {
            const int old = static_cast<int>((b_hist_next - 1 - lag + 2 * ADCS_BDOT_HISTORY) % ADCS_BDOT_HISTORY);
            const Vec3 b_old{b_hist[old][0], b_hist[old][1], b_hist[old][2]};
            m = (b_m - b_old) * (-bdot_gain / (lag * dt));  // B-dot: damps the rate perpendicular to B
        }
    } else {
        Mat3 j;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) j.m[r][c] = inertia[r][c];
        const double wn2 = ctrl_wn * ctrl_wn;
        // Rate-limited slew. Far from the target the PD law settles at the rate where its two terms cancel,
        // kp |e| = kd |w|, i.e. w = wn |e| / zeta: 0.125 rad/s for a 180 deg error, more than the wheels can
        // absorb (h_max / J = 0.077 rad/s) and above the detumble threshold. Saturating the error vector caps
        // that rate at ctrl_slew_rate_max; near the target (|e| below the cap) the law is unchanged.
        Vec3 ev = q_err.vec();
        const double e_cap = ctrl_slew_rate_max * ctrl_zeta / ctrl_wn, e_norm = ev.norm();
        if (e_norm > e_cap) ev = ev * (e_cap / e_norm);
        const Vec3 w_err = w_hat - w_ref_b;
        const Vec3 kp{2.0 * j.m[0][0] * wn2, 2.0 * j.m[1][1] * wn2, 2.0 * j.m[2][2] * wn2};
        const Vec3 kd{2.0 * ctrl_zeta * ctrl_wn * j.m[0][0], 2.0 * ctrl_zeta * ctrl_wn * j.m[1][1],
                      2.0 * ctrl_zeta * ctrl_wn * j.m[2][2]};
        tau = Vec3{-kp.x * ev.x - kd.x * w_err.x, -kp.y * ev.y - kd.y * w_err.y, -kp.z * ev.z - kd.z * w_err.z} +
              w_hat.cross(j * w_hat + h_w);  // gyroscopic feed-forward
        if (mag_ok) m = h_w.cross(b_m) * (dump_gain / b_m.dot(b_m));  // m x B = -k h_w(perp)
    }
    m = limit_dipole(m, mtq_dipole_max);

    // Body torque tau is produced by the wheels' reaction: wheel motor torque u = -A^T tau.
    for (int k = 0; k < RW_COUNT; ++k) {
        const double u = ctrl_mode == ADCS_CTRL_POINTING && initialized ? -axes[k].dot(tau) : 0.0;
        act.rw_torque_cmd[k] = std::max(-wheel_torque_max, std::min(wheel_torque_max, u));
    }
    m.to(act.mtq_dipole_cmd);
    tau.to(torque_cmd);
    m.to(mtq_cmd);

    meas.value[CH_ADCS_MTQ_X_CMD] = m.x;
    meas.value[CH_ADCS_MTQ_Y_CMD] = m.y;
    meas.value[CH_ADCS_MTQ_Z_CMD] = m.z;
    meas.value[CH_ADCS_ATT_ERR] = att_err;
    time += dt;
}
