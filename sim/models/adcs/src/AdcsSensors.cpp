/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS sensor models implementation)
*******************************************************************************/
#include "adcs/include/AdcsSensors.hh"

#include <cmath>

#include "common/include/mat3.hh"
#include "common/include/vec.hh"

using satood::Mat3;
using satood::Vec3;

AdcsSensors::AdcsSensors()
    // MEMS-class values; rationale and the link to channels.yaml sigma_ref in docs/notes/ADCS_SENSORS.md.
    : seed(1), gyro_arw(4.4e-5), gyro_rrw(3.0e-7), gyro_bias0_sigma(1.0e-4), mag_noise(1.5e-7),
      mag_bias_sigma(5.0e-8), mag_misalign_sigma(0.1 * 3.14159265358979323846 / 180.0), mag_scale_sigma(1e-3),
      sun_noise(3.0e-3), rw_speed_noise(0.5), rw_current_noise(3.0e-3), gyro_bias{0, 0, 0}, mag_bias{0, 0, 0},
      mag_matrix{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}} {}

void AdcsSensors::init() {
    rng.seed(seed, satood::Stream::Adcs);
    for (double& b : gyro_bias) b = rng.normal(0.0, gyro_bias0_sigma);
    for (double& b : mag_bias) b = rng.normal(0.0, mag_bias_sigma);
    const Vec3 tilt{rng.normal(0.0, mag_misalign_sigma), rng.normal(0.0, mag_misalign_sigma),
                    rng.normal(0.0, mag_misalign_sigma)};
    // One draw per statement: the evaluation order of function arguments is unspecified in C++ (GCC goes
    // right to left, Clang left to right), so three draws inside one call gave a different spacecraft per
    // compiler for the same seed. The order below (z, y, x) is the one GCC produced, so every Linux / Trick
    // result is unchanged.
    const double scale_z = rng.normal(0.0, mag_scale_sigma);
    const double scale_y = rng.normal(0.0, mag_scale_sigma);
    const double scale_x = rng.normal(0.0, mag_scale_sigma);
    const Mat3 m = Mat3::identity() + Mat3::skew(tilt) + Mat3::diag(scale_x, scale_y, scale_z);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) mag_matrix[r][c] = m.m[r][c];
}

void AdcsSensors::measure(double dt, const EnvironmentOut& env, const AttitudeState& att, const AdcsDynamics& dyn,
                          MeasurementFrame& meas) {
    double* v = meas.value;

    // Gyro: bias random walk, then white angle-random-walk noise at the sample rate.
    const double arw_sigma = gyro_arw / std::sqrt(dt);
    const double rrw_step = gyro_rrw * std::sqrt(dt);
    for (int i = 0; i < 3; ++i) {
        gyro_bias[i] += rrw_step * rng.normal();
        v[CH_ADCS_GYRO_X + i] = att.w_b[i] + gyro_bias[i] + arw_sigma * rng.normal();
    }

    // Magnetometer: constant misalignment/scale/bias + white noise.
    Mat3 m;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) m.m[r][c] = mag_matrix[r][c];
    const Vec3 b_m = m * Vec3::from(att.b_b);
    const double b_arr[3] = {b_m.x, b_m.y, b_m.z};
    for (int i = 0; i < 3; ++i) v[CH_ADCS_MAG_X + i] = b_arr[i] + mag_bias[i] + mag_noise * rng.normal();

    // Sun sensor cluster: full-sphere coverage, invalid in eclipse. Noise is drawn every sample so the
    // random sequence does not depend on the eclipse state (determinism across fault/no-fault runs).
    const Vec3 noise{rng.normal(), rng.normal(), rng.normal()};
    if (env.eclipse < 0.5) {
        const Vec3 s = (Vec3::from(att.sun_b) + noise * sun_noise).unit();
        v[CH_ADCS_SUN_X] = s.x;
        v[CH_ADCS_SUN_Y] = s.y;
        v[CH_ADCS_SUN_Z] = s.z;
        v[CH_ADCS_SUN_VALID] = 1.0;
    } else {
        v[CH_ADCS_SUN_X] = v[CH_ADCS_SUN_Y] = v[CH_ADCS_SUN_Z] = 0.0;
        v[CH_ADCS_SUN_VALID] = 0.0;
    }

    // Reaction wheels: tachometer and motor current sensor.
    for (int k = 0; k < RW_COUNT; ++k) {
        v[CH_ADCS_RW1_SPEED + k] = dyn.wheel_speed[k] + rw_speed_noise * rng.normal();
        v[CH_ADCS_RW1_CURRENT + k] = dyn.wheel_current[k] + rw_current_noise * rng.normal();
    }
}
