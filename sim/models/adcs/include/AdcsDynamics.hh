/********************************* TRICK HEADER *******************************
PURPOSE: (ADCS truth dynamics: quaternion kinematics, rigid body with three reaction wheels,
          magnetorquers, gravity-gradient and residual-dipole torques. P30, 10 Hz.
          Equations and parameters: docs/notes/ADCS_DYNAMICS.md)
LIBRARY DEPENDENCIES: ((adcs/src/AdcsDynamics.cpp))
*******************************************************************************/
#ifndef SATOOD_ADCS_DYNAMICS_HH
#define SATOOD_ADCS_DYNAMICS_HH

#include "common/include/interfaces.hh"

enum { ADCS_POWER_HISTORY = 64 };  // max sub-steps averaged into one published power demand

class AdcsDynamics {
public:
    // --- parameters (input.py / params.json) ---
    double inertia[3][3];              /* (kg*m2) total inertia incl. wheels, body frame */
    double wheel_axis[RW_COUNT][3];    /* (--) unit spin axis of each wheel, body frame */
    double wheel_inertia;              /* (kg*m2) wheel spin-axis inertia */
    double wheel_torque_max;           /* (N*m) motor torque limit */
    double wheel_speed_max;            /* (rad/s) speed limit (back-EMF) */
    double wheel_viscous;              /* (N*m*s) viscous bearing friction coefficient */
    double wheel_coulomb;              /* (N*m) Coulomb bearing friction */
    double wheel_coulomb_eps;          /* (rad/s) tanh smoothing of the Coulomb term */
    double wheel_kt;                   /* (N*m/A) motor torque constant */
    double wheel_idle_current;         /* (A) per-wheel electronics current */
    double mtq_dipole_max;             /* (A*m2) per-axis magnetorquer dipole limit */
    double mtq_power_max;              /* (W) per-axis power at full dipole */
    double electronics_power;          /* (W) ADCS computer + sensors */
    double demand_window;              /* (s) PowerDemand is the mean over this window (= EPS step) */
    double residual_dipole[3];         /* (A*m2) spacecraft residual magnetic dipole, body frame */
    int gravity_gradient;              /* (--) 1 = include gravity-gradient torque */
    double q0[4];                      /* (--) initial attitude, scalar first */
    double w0[3];                      /* (rad/s) initial body rate */
    double wheel_speed0[RW_COUNT];     /* (rad/s) initial wheel speeds relative to body */

    // --- state (truth) ---
    double q_b_i[4];                   /* (--) attitude, scalar first, inertial -> body */
    double w_b[3];                     /* (rad/s) body rate */
    double wheel_speed[RW_COUNT];      /* (rad/s) wheel speed relative to body */
    double wheel_torque[RW_COUNT];     /* (N*m) motor torque applied over the last step (after limits) */
    double wheel_friction_torque[RW_COUNT]; /* (N*m) bearing friction (end of step) */
    double wheel_current[RW_COUNT];    /* (A) motor current */
    double mtq_dipole[3];              /* (A*m2) applied magnetorquer dipole */
    double torque_ext[3];              /* (N*m) external torque, body frame (end of step) */
    double h_inertial[3];              /* (N*m*s) total angular momentum, inertial frame (diagnostic) */
    double impulse_inertial[3];        /* (N*m*s) external angular impulse since t = 0, inertial (diagnostic,
                                          integrated with the same RK4: dH/dt = tau_ext must hold) */
    double power_now;                  /* (W) ADCS electrical power over the last step (exact under ZOH) */
    double power_history[ADCS_POWER_HISTORY]; /* (W) ring buffer of per-step powers */
    int power_history_count;           /* (--) valid entries in power_history */
    int power_history_next;            /* (--) next write index in power_history */
    double time;                       /* (s) */

    AdcsDynamics();
    void init(const EnvironmentOut& env, const PowerState& power, AttitudeState& att, PowerDemand& demand);
    // (0.1, 0.1, "scheduled"): integrates [t - dt, t] with the commands held from t - dt.
    void step(double dt, const EnvironmentOut& env, const ActuatorCommand& cmd, const ComponentFaults& faults,
              const PowerState& power, AttitudeState& att, PowerDemand& demand);

    // Diagnostics (tests, V&V): total angular momentum in the inertial frame and kinetic energy.
    void angular_momentum_inertial(double h[3]) const;
    double kinetic_energy() const;

private:
    void write_outputs(const EnvironmentOut& env, const PowerState& power, AttitudeState& att);
    double windowed_power(double dt);
};

#endif
