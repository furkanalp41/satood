/********************************* TRICK HEADER *******************************
PURPOSE: (External torque models for the ADCS truth dynamics)
ICG: (No)
*******************************************************************************/
#ifndef SATOOD_ADCS_TORQUES_HH
#define SATOOD_ADCS_TORQUES_HH

#include <algorithm>
#include <cmath>

#include "common/include/constants.hh"
#include "common/include/mat3.hh"
#include "common/include/vec.hh"

namespace satood {

// Gravity-gradient torque (N*m): 3 mu / r^3 (r_hat_b x J r_hat_b); r_b = position in body frame (m).
inline Vec3 gravity_gradient_torque(const Vec3& r_b, const Mat3& inertia) {
    const double r = r_b.norm();
    const Vec3 rh = r_b / r;
    return rh.cross(inertia * rh) * (3.0 * kMuEarth / (r * r * r));
}

// Magnetic torque (N*m) of a dipole m (A*m2) in a field B (T), both in body frame.
inline Vec3 magnetic_torque(const Vec3& dipole, const Vec3& b_b) { return dipole.cross(b_b); }

inline double clamp_abs(double v, double limit) { return std::max(-limit, std::min(limit, v)); }

// Smooth Coulomb + viscous bearing friction (N*m) opposing the wheel speed w (rad/s).
inline double wheel_friction(double w, double viscous, double coulomb, double eps) {
    return viscous * w + coulomb * std::tanh(w / eps);
}

}  // namespace satood

#endif
