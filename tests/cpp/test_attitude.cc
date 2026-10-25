// T10: Mat3, quaternion/DCM conversions, kinematics, frames and pointing targets.
#include <gtest/gtest.h>

#include <array>
#include <cmath>

#include "common/include/attitude.hh"
#include "common/include/constants.hh"
#include "common/include/mat3.hh"
#include "common/include/ode.hh"
#include "common/include/rng.hh"
#include "environment/include/Orbit.hh"

using namespace satood;

namespace {

Quat random_quat(Rng& rng) {
    return Quat{rng.normal(), rng.normal(), rng.normal(), rng.normal()}.normalized();
}
Vec3 random_vec(Rng& rng) { return {rng.normal(), rng.normal(), rng.normal()}; }

void expect_vec_near(const Vec3& a, const Vec3& b, double tol) {
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}

// q and -q are the same rotation.
void expect_same_rotation(const Quat& a, const Quat& b, double tol) {
    const double d = std::abs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
    EXPECT_NEAR(d, 1.0, tol);
}

}  // namespace

TEST(Mat3, AlgebraIdentities) {
    Rng rng(1, Stream::Sensors);
    const Mat3 j = Mat3::from_rows({0.12, 0.001, -0.002}, {0.001, 0.13, 0.003}, {-0.002, 0.003, 0.04});
    const Mat3 i = j * j.inverse();
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) EXPECT_NEAR(i.m[r][c], r == c ? 1.0 : 0.0, 1e-12);
    const Vec3 a = random_vec(rng), b = random_vec(rng);
    expect_vec_near(Mat3::skew(a) * b, a.cross(b), 1e-14);
    EXPECT_NEAR(Mat3::diag(2, 3, 4).det(), 24.0, 1e-14);
    expect_vec_near(j.transpose().row(1), j.col(1), 0.0);
}

TEST(Attitude, DcmMatchesQuaternionRotation) {
    Rng rng(2, Stream::Adcs);
    for (int k = 0; k < 200; ++k) {
        const Quat q = random_quat(rng);
        const Vec3 v = random_vec(rng);
        const Mat3 c = quat_to_dcm(q);
        expect_vec_near(c * v, q.to_body(v), 1e-12);
        EXPECT_NEAR(c.det(), 1.0, 1e-12);
    }
}

TEST(Attitude, DcmToQuatRoundTripAllShepperdBranches) {
    Rng rng(3, Stream::Adcs);
    // Random rotations plus 180-degree rotations about each axis (trace = -1: exercises x/y/z branches).
    for (int k = 0; k < 200; ++k) {
        const Quat q = random_quat(rng);
        expect_same_rotation(dcm_to_quat(quat_to_dcm(q)), q, 1e-12);
    }
    for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{1, 1, 0}}) {
        const Quat q = axis_angle_to_quat(axis, kPi);
        expect_same_rotation(dcm_to_quat(quat_to_dcm(q)), q, 1e-12);
    }
    EXPECT_GE(dcm_to_quat(quat_to_dcm(Quat{-0.5, 0.5, 0.5, 0.5})).w, 0.0);  // canonical sign
}

TEST(Attitude, KinematicsMatchClosedFormForConstantRate) {
    // Constant body rate: q(t) = q0 (x) exp(1/2 w t). RK4 on quat_derivative must reproduce it.
    const Quat q0 = axis_angle_to_quat({0.3, -0.5, 0.8}, 0.7);
    const Vec3 w{0.02, -0.01, 0.015};
    std::array<double, 4> x{q0.w, q0.x, q0.y, q0.z};
    auto f = [&w](double, const std::array<double, 4>& s, std::array<double, 4>& d) {
        const Quat dq = quat_derivative(Quat{s[0], s[1], s[2], s[3]}, w);
        d = {dq.w, dq.x, dq.y, dq.z};
    };
    const double dt = 0.1, t_end = 600.0;
    for (int k = 0; k < static_cast<int>(t_end / dt); ++k) rk4_step<4>(f, 0.0, dt, x);
    const Quat num = Quat{x[0], x[1], x[2], x[3]}.normalized();
    const Quat exact = q0 * axis_angle_to_quat(w, w.norm() * t_end);
    expect_same_rotation(num, exact, 1e-12);
}

TEST(Attitude, BodyRateRotatesInertialVectorAsExpected) {
    // Spinning about body z: an inertial vector seen from the body turns the opposite way.
    const Quat q = axis_angle_to_quat({0, 0, 1}, 0.5 * kPi);  // after 90 deg of +z rotation
    expect_vec_near(q.to_body({1, 0, 0}), {0, -1, 0}, 1e-12);
}

TEST(Attitude, AxisAngleAndErrorAngle) {
    Vec3 axis;
    const Quat q = axis_angle_to_quat({0, 2, 0}, 1.2);
    EXPECT_NEAR(quat_to_axis_angle(q, axis), 1.2, 1e-12);
    expect_vec_near(axis, {0, 1, 0}, 1e-12);

    Rng rng(4, Stream::Fsw);
    const Quat ref = random_quat(rng);
    const Quat actual = ref * axis_angle_to_quat({1, -1, 2}, 0.05);
    EXPECT_NEAR(quat_error_angle(actual, ref), 0.05, 1e-12);
    // q and -q describe the same attitude: the shortest-path error must be zero, not 2*pi.
    const Quat neg{-ref.w, -ref.x, -ref.y, -ref.z};
    EXPECT_NEAR(quat_error_angle(neg, ref), 0.0, 1e-12);
    EXPECT_GE(quat_error(neg, ref).w, 0.0);
}

TEST(Attitude, AlignTwoAxesSatisfiesPrimaryExactlyAndSecondaryBest) {
    Rng rng(5, Stream::Fsw);
    for (int k = 0; k < 100; ++k) {
        const Vec3 b1 = random_vec(rng).unit(), b2 = random_vec(rng).unit();
        const Vec3 v1 = random_vec(rng).unit(), v2 = random_vec(rng).unit();
        const Quat q = align_two_axes(b1, b2, v1, v2);
        expect_vec_near(q.to_body(v1), b1, 1e-10);
        // v2 lands in the plane spanned by b1 and b2, on b2's side.
        const Vec3 v2b = q.to_body(v2);
        EXPECT_NEAR(v2b.dot(b1.cross(b2).unit()), 0.0, 1e-10);
        EXPECT_GT(v2b.dot(b1.cross(b2).cross(b1)), 0.0);
    }
}

TEST(Frames, LvlhIsRightHandedAndAlignedWithOrbit) {
    Orbit o;
    o.init();
    for (int k = 0; k < 1000; ++k) o.step(1.0);
    const Vec3 r = Vec3::from(o.r_eci), v = Vec3::from(o.v_eci);
    const Mat3 c = lvlh_from_eci(r, v);
    const Mat3 i = c * c.transpose();
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) EXPECT_NEAR(i.m[a][b], a == b ? 1.0 : 0.0, 1e-12);
    EXPECT_NEAR(c.det(), 1.0, 1e-12);
    EXPECT_NEAR(c.row(2).dot(-r.unit()), 1.0, 1e-12);  // z = nadir
    EXPECT_GT(c.row(0).dot(v.unit()), 0.9999);         // x ~ velocity (near-circular)
}

TEST(Frames, PointingTargets) {
    Orbit o;
    o.init();
    const Vec3 r = Vec3::from(o.r_eci), v = Vec3::from(o.v_eci);
    const Vec3 boresight{0, 0, -1}, ram{1, 0, 0};
    const Quat qn = nadir_target(r, v, boresight, ram);
    expect_vec_near(qn.to_body(-r.unit()), boresight, 1e-12);
    EXPECT_GT(qn.to_body(v.unit()).dot(ram), 0.9999);

    const Vec3 sun{0.3, 0.9, 0.1}, normal = r.cross(v).unit();
    const Quat qs = sun_target(sun, normal, {0, 0, 1}, {0, 1, 0});
    expect_vec_near(qs.to_body(sun.unit()), {0, 0, 1}, 1e-12);
}
