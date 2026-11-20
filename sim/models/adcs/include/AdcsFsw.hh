/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS flight software: Mahony complementary attitude/gyro-bias estimator with TRIAD
          initialisation, quaternion PD pointing control on the reaction wheels, magnetorquer momentum
          dumping and B-dot detumbling. P60, 10 Hz, from t = 0. docs/notes/ADCS_FSW.md)
LIBRARY DEPENDENCIES: ((adcs/src/AdcsFsw.cpp))
*******************************************************************************/
#ifndef SATOOD_ADCS_FSW_HH
#define SATOOD_ADCS_FSW_HH

#include "common/include/interfaces.hh"

enum AdcsCtrlMode { ADCS_CTRL_POINTING = 0, ADCS_CTRL_DETUMBLE = 1 };
enum { ADCS_BDOT_HISTORY = 32 };

class AdcsFsw {
public:
    // --- onboard knowledge (copies of the spacecraft parameters) ---
    double inertia[3][3];          /* (kg*m2) */
    double wheel_axis[RW_COUNT][3];/* (--) */
    double wheel_inertia;          /* (kg*m2) */
    double wheel_torque_max;       /* (N*m) */
    double mtq_dipole_max;         /* (A*m2) */

    // --- estimator (Mahony) ---
    double est_kp;                 /* (rad/s) proportional correction gain */
    double est_ki;                 /* (--) integral (bias) gain [rad/s2] */
    double est_w_sun;              /* (--) weight of the sun-vector residual */
    double est_w_mag;              /* (--) weight of the magnetic-vector residual */
    double est_min_vector_angle;   /* (rad) bias is learned only if the Sun-field angle exceeds this */

    // --- controller ---
    double ctrl_wn;                /* (rad/s) closed-loop natural frequency */
    double ctrl_zeta;              /* (--) damping ratio */
    double ctrl_slew_rate_max;     /* (rad/s) rate limit of large-angle slews: the attitude error fed to the
                                      PD law is saturated so that it never asks for a faster rotation */
    double dump_gain;              /* (--) momentum dumping gain [1/s] */
    double bdot_gain;              /* (--) B-dot gain [A*m2*s/T] */
    double bdot_window;            /* (s) finite-difference window of the B-dot derivative */
    double detumble_on_rate;       /* (rad/s) enter detumble above this rate */
    double detumble_off_rate;      /* (rad/s) leave detumble below this rate */
    double sun_axis_b[3];          /* (--) body axis pointed at the Sun (deployable panels) */
    double sun_secondary_b[3];     /* (--) body axis kept near the orbit normal in sun pointing */
    double boresight_b[3];         /* (--) payload boresight, pointed at nadir */
    double ram_b[3];               /* (--) body axis kept near the velocity in nadir pointing */

    // --- state ---
    int initialized;               /* (--) 1 after TRIAD initialisation */
    int ctrl_mode;                 /* (--) AdcsCtrlMode */
    double q_est[4];               /* (--) estimated attitude */
    double bias_est[3];            /* (rad/s) estimated gyro bias */
    double w_est[3];               /* (rad/s) estimated body rate (gyro - bias) */
    double w_prop[3];              /* (rad/s) rate used to propagate q_est to the next step */
    double q_ref[4];               /* (--) target attitude */
    double w_ref[3];               /* (rad/s) target rate, body frame */
    double att_err;                /* (rad) estimated pointing error */
    double h_wheels[3];            /* (N*m*s) wheel momentum from the tachometers, body frame */
    double torque_cmd[3];          /* (N*m) commanded body torque */
    double mtq_cmd[3];             /* (A*m2) commanded magnetorquer dipole */
    double r_onboard[3];           /* (m) onboard position: last GPS-like fix propagated to t */
    double v_onboard[3];           /* (m/s) onboard velocity */
    double time;                   /* (s) */

    AdcsFsw();
    // (0.1, "scheduled") at P60 from t = 0: estimate, then command the interval [t, t + dt].
    void step(double dt, const EnvironmentOut& env, const ModeCommand& mode, MeasurementFrame& meas,
              ActuatorCommand& act);

private:
    double q_ref_prev[4];          /* ** */
    int q_ref_prev_valid;          /* ** */
    double fix_r[3];               /* ** last orbit fix (EnvironmentOut, 1 Hz) */
    double fix_v[3];               /* ** */
    double fix_age;                /* ** time since the last fix (s) */
    int fix_valid;                 /* ** */
    double b_hist[ADCS_BDOT_HISTORY][3]; /* ** magnetometer history for B-dot */
    int b_hist_count;              /* ** */
    int b_hist_next;               /* ** */
};

#endif
