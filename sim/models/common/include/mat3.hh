/********************************* TRICK HEADER *******************************
PURPOSE: (Small value-type 3x3 matrix for model internals)
ICG: (No)
*******************************************************************************/
#ifndef SATOOD_MAT3_HH
#define SATOOD_MAT3_HH

#include "common/include/vec.hh"

namespace satood {

struct Mat3 {
    double m[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

    static Mat3 identity() { return diag(1.0, 1.0, 1.0); }
    static Mat3 diag(double a, double b, double c) {
        Mat3 r;
        r.m[0][0] = a; r.m[1][1] = b; r.m[2][2] = c;
        return r;
    }
    static Mat3 from_rows(const Vec3& r0, const Vec3& r1, const Vec3& r2) {
        Mat3 r;
        const Vec3 rows[3] = {r0, r1, r2};
        for (int i = 0; i < 3; ++i) { r.m[i][0] = rows[i].x; r.m[i][1] = rows[i].y; r.m[i][2] = rows[i].z; }
        return r;
    }
    static Mat3 from_cols(const Vec3& c0, const Vec3& c1, const Vec3& c2) {
        return from_rows(c0, c1, c2).transpose();
    }
    // skew(a) * b == a x b
    static Mat3 skew(const Vec3& a) {
        return from_rows({0.0, -a.z, a.y}, {a.z, 0.0, -a.x}, {-a.y, a.x, 0.0});
    }

    Vec3 row(int i) const { return {m[i][0], m[i][1], m[i][2]}; }
    Vec3 col(int j) const { return {m[0][j], m[1][j], m[2][j]}; }

    Mat3 transpose() const {
        Mat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
        return r;
    }
    Mat3 operator*(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) r.m[i][j] += m[i][k] * o.m[k][j];
        return r;
    }
    Vec3 operator*(const Vec3& v) const { return {row(0).dot(v), row(1).dot(v), row(2).dot(v)}; }
    Mat3 operator*(double s) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] * s;
        return r;
    }
    Mat3 operator+(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] + o.m[i][j];
        return r;
    }
    double det() const { return row(0).dot(row(1).cross(row(2))); }
    // Inverse via cofactors; caller guarantees non-singular (e.g. an inertia matrix).
    Mat3 inverse() const {
        const Vec3 r0 = row(0), r1 = row(1), r2 = row(2);
        return from_cols(r1.cross(r2), r2.cross(r0), r0.cross(r1)) * (1.0 / det());
    }
};

}  // namespace satood

#endif
