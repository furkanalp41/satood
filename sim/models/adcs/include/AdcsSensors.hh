/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS sensor models: gyro (ARW + bias random walk), magnetometer (misalignment, scale,
          bias, noise), sun sensor (validity in eclipse), reaction-wheel tachometer and current.
          Writes the adcs.* channels of the MeasurementFrame. P40, 10 Hz, from t = 0.
          Parameters and rationale: docs/notes/ADCS_SENSORS.md)
LIBRARY DEPENDENCIES: ((adcs/src/AdcsSensors.cpp))
*******************************************************************************/
#ifndef SATOOD_ADCS_SENSORS_HH
#define SATOOD_ADCS_SENSORS_HH

#include "adcs/include/AdcsDynamics.hh"
#include "common/include/interfaces.hh"
#include "common/include/rng.hh"

class AdcsSensors {
public:
    // --- parameters ---
    unsigned long long seed;      /* (--) root random seed (params.json:seed) */
    double gyro_arw;              /* (--) angle random walk [rad/sqrt(s)] */
    double gyro_rrw;              /* (--) rate random walk of the bias [rad/s/sqrt(s)] */
    double gyro_bias0_sigma;      /* (rad/s) 1-sigma turn-on bias after calibration */
    double mag_noise;             /* (T) 1-sigma white noise per axis and sample */
    double mag_bias_sigma;        /* (T) 1-sigma constant bias per axis */
    double mag_misalign_sigma;    /* (rad) 1-sigma small-angle misalignment per axis */
    double mag_scale_sigma;       /* (--) 1-sigma scale-factor error per axis */
    double sun_noise;             /* (--) 1-sigma noise per unit-vector component */
    double rw_speed_noise;        /* (rad/s) 1-sigma tachometer noise */
    double rw_current_noise;      /* (A) 1-sigma motor current sensor noise */

    // --- sensor error state (truth, for analysis only) ---
    double gyro_bias[3];          /* (rad/s) current gyro bias */
    double mag_bias[3];           /* (T) constant magnetometer bias */
    double mag_matrix[3][3];      /* (--) I + misalignment + scale error */

    satood::Rng rng;              /* ** deterministic stream (Stream::Adcs) */

    AdcsSensors();
    // ("initialization"): draw the constant error terms from the seed.
    void init();
    // (0.1, "scheduled") at P40 from t = 0: measurement of the truth at t.
    void measure(double dt, const EnvironmentOut& env, const AttitudeState& att, const AdcsDynamics& dyn,
                 MeasurementFrame& meas);
};

#endif
