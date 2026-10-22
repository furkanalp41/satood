/********************************* TRICK HEADER *******************************
PURPOSE: (Small value-type 3-vector and quaternion helpers for model internals)
ICG: (No)
*******************************************************************************/
// Convention: Trick-visible model state is stored as plain `double x[3]` / `double q[4]`
// members; Vec3/Quat are used only inside model computations (see CONTRIBUTING.md).
// Quaternion: scalar-first [w, x, y, z], Hamilton product, q_b_i rotates inertial -> body.
#ifndef SATOOD_VEC_HH
#define SATOOD_VEC_HH

#include <cmath>

namespace satood {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;

    static Vec3 from(const double a[3]) { return {a[0], a[1], a[2]}; }
    void to(double a[3]) const { a[0] = x; a[1] = y; a[2] = z; }

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }

    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double norm() const { return std::sqrt(dot(*this)); }
    Vec3 unit() const { const double n = norm(); return n > 0.0 ? *this / n : Vec3{}; }
};

inline Vec3 operator*(double s, const Vec3& v) { return v * s; }

struct Quat {
    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;

    static Quat from(const double a[4]) { return {a[0], a[1], a[2], a[3]}; }
    void to(double a[4]) const { a[0] = w; a[1] = x; a[2] = y; a[3] = z; }

    Quat operator*(const Quat& o) const {
        return {w * o.w - x * o.x - y * o.y - z * o.z,
                w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w};
    }
    Quat conj() const { return {w, -x, -y, -z}; }
    double norm() const { return std::sqrt(w * w + x * x + y * y + z * z); }
    Quat normalized() const { const double n = norm(); return {w / n, x / n, y / n, z / n}; }
    Vec3 vec() const { return {x, y, z}; }

    // q = attitude of body w.r.t. inertial (body axes are inertial axes rotated by q).
    // Coordinates of an inertial vector in the body frame: v_b = q^* (x) v_i (x) q.
    Vec3 to_body(const Vec3& v) const {
        const Quat p{0.0, v.x, v.y, v.z};
        return (conj() * p * (*this)).vec();
    }
    Vec3 to_inertial(const Vec3& v) const {
        const Quat p{0.0, v.x, v.y, v.z};
        return ((*this) * p * conj()).vec();
    }
};

}  // namespace satood

#endif
