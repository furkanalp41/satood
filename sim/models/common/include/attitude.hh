/********************************* TRICK HEADER *******************************
PURPOSE: (Attitude kinematics, quaternion/DCM conversions, reference frames and pointing targets)
ICG: (No)
*******************************************************************************/
// Conventions (see vec.hh): scalar-first Hamilton quaternions; q = attitude of the body w.r.t.
// inertial, so body coordinates are v_b = q^* (x) v_i (x) q = C(q) v_i with C = quat_to_dcm(q).
#ifndef SATOOD_ATTITUDE_HH
#define SATOOD_ATTITUDE_HH

#include <array>
#include <cmath>

#include "common/include/mat3.hh"
#include "common/include/vec.hh"

namespace satood {

// C such that v_b = C v_i (rows of C are the body axes expressed in inertial coordinates).
inline Mat3 quat_to_dcm(const Quat& q) {
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    // R = active rotation of q (v_i = R v_b); C = R^T.
    const Mat3 r = Mat3::from_rows({1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                                   {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                                   {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)});
    return r.transpose();
}

// Inverse of quat_to_dcm (Shepperd's method, numerically robust for any rotation). Returns w >= 0.
inline Quat dcm_to_quat(const Mat3& c) {
    const Mat3 r = c.transpose();
    const double tr = r.m[0][0] + r.m[1][1] + r.m[2][2];
    Quat q;
    if (tr >= r.m[0][0] && tr >= r.m[1][1] && tr >= r.m[2][2]) {
        q.w = 0.5 * std::sqrt(1.0 + tr);
        const double k = 0.25 / q.w;
        q.x = (r.m[2][1] - r.m[1][2]) * k;
        q.y = (r.m[0][2] - r.m[2][0]) * k;
        q.z = (r.m[1][0] - r.m[0][1]) * k;
    } else if (r.m[0][0] >= r.m[1][1] && r.m[0][0] >= r.m[2][2]) {
        q.x = 0.5 * std::sqrt(1.0 + r.m[0][0] - r.m[1][1] - r.m[2][2]);
        const double k = 0.25 / q.x;
        q.w = (r.m[2][1] - r.m[1][2]) * k;
        q.y = (r.m[0][1] + r.m[1][0]) * k;
        q.z = (r.m[0][2] + r.m[2][0]) * k;
    } else if (r.m[1][1] >= r.m[2][2]) {
        q.y = 0.5 * std::sqrt(1.0 - r.m[0][0] + r.m[1][1] - r.m[2][2]);
        const double k = 0.25 / q.y;
        q.w = (r.m[0][2] - r.m[2][0]) * k;
        q.x = (r.m[0][1] + r.m[1][0]) * k;
        q.z = (r.m[1][2] + r.m[2][1]) * k;
    } else {
        q.z = 0.5 * std::sqrt(1.0 - r.m[0][0] - r.m[1][1] + r.m[2][2]);
        const double k = 0.25 / q.z;
        q.w = (r.m[1][0] - r.m[0][1]) * k;
        q.x = (r.m[0][2] + r.m[2][0]) * k;
        q.y = (r.m[1][2] + r.m[2][1]) * k;
    }
    q = q.normalized();
    return q.w < 0.0 ? Quat{-q.w, -q.x, -q.y, -q.z} : q;
}

// Kinematics: dq/dt = 1/2 q (x) (0, w_b), w_b = body rate in body coordinates.
inline Quat quat_derivative(const Quat& q, const Vec3& w_b) {
    const Quat r = q * Quat{0.0, w_b.x, w_b.y, w_b.z};
    return {0.5 * r.w, 0.5 * r.x, 0.5 * r.y, 0.5 * r.z};
}

inline Quat axis_angle_to_quat(const Vec3& axis, double angle) {
    const Vec3 n = axis.unit();
    const double s = std::sin(0.5 * angle);
    return {std::cos(0.5 * angle), n.x * s, n.y * s, n.z * s};
}

// Rotation angle in [0, pi] and unit axis (x-axis if the angle is ~0).
inline double quat_to_axis_angle(const Quat& q_in, Vec3& axis) {
    const Quat q = q_in.w < 0.0 ? Quat{-q_in.w, -q_in.x, -q_in.y, -q_in.z} : q_in;
    const double s = q.vec().norm();
    axis = s > 1e-15 ? q.vec() / s : Vec3{1.0, 0.0, 0.0};
    return 2.0 * std::atan2(s, q.w);
}

// Error of q relative to q_ref, expressed in the reference frame, shortest path (w >= 0).
// For a PD controller the vector part is the error signal: tau = -Kp * err.vec() - Kd * w_err.
inline Quat quat_error(const Quat& q, const Quat& q_ref) {
    const Quat e = q_ref.conj() * q;
    return e.w < 0.0 ? Quat{-e.w, -e.x, -e.y, -e.z} : e;
}

inline double quat_error_angle(const Quat& q, const Quat& q_ref) {
    const Quat e = quat_error(q, q_ref);
    return 2.0 * std::atan2(e.vec().norm(), e.w);
}

// Attitude that points body axis b1 along inertial direction v1 exactly and puts body axis b2 as
// close as possible to inertial v2 (TRIAD). Used for pointing targets (FSW) and TRIAD estimation.
// Requires b1 not parallel to b2 and v1 not parallel to v2.
inline Quat align_two_axes(const Vec3& b1, const Vec3& b2, const Vec3& v1, const Vec3& v2) {
    const Vec3 tb1 = b1.unit(), tb2 = b1.cross(b2).unit(), tb3 = tb1.cross(tb2);
    const Vec3 ti1 = v1.unit(), ti2 = v1.cross(v2).unit(), ti3 = ti1.cross(ti2);
    // C maps the inertial triad onto the body triad: C = [tb][ti]^T.
    const Mat3 body = Mat3::from_cols(tb1, tb2, tb3);
    const Mat3 inertial = Mat3::from_cols(ti1, ti2, ti3);
    return dcm_to_quat(body * inertial.transpose());
}

// Local-vertical/local-horizontal frame: z = nadir, y = -orbit normal, x = y x z (~velocity for
// circular orbits). Returns C_lvlh_eci (rows = LVLH axes in ECI): v_lvlh = C v_eci.
inline Mat3 lvlh_from_eci(const Vec3& r, const Vec3& v) {
    const Vec3 z = (-r).unit();
    const Vec3 y = (-r.cross(v)).unit();
    const Vec3 x = y.cross(z);
    return Mat3::from_rows(x, y, z);
}

// Nadir pointing: payload boresight (body axis) to nadir, ram axis (body) toward the velocity.
inline Quat nadir_target(const Vec3& r_eci, const Vec3& v_eci, const Vec3& boresight_b, const Vec3& ram_b) {
    return align_two_axes(boresight_b, ram_b, -r_eci, v_eci);
}

// Sun pointing: sun axis (body) to the Sun, secondary body axis as close as possible to a secondary
// inertial direction (e.g. the orbit normal) to fix the rotation about the Sun line.
inline Quat sun_target(const Vec3& sun_eci, const Vec3& secondary_eci, const Vec3& sun_axis_b,
                       const Vec3& secondary_axis_b) {
    return align_two_axes(sun_axis_b, secondary_axis_b, sun_eci, secondary_eci);
}

}  // namespace satood

#endif
