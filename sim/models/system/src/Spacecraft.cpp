/********************************* TRICK HEADER *******************************
PURPOSE: (Trick-free scheduler of the coupled spacecraft: mirror of the S_define job table)
*******************************************************************************/
#include "system/include/Spacecraft.hh"

Spacecraft::Spacecraft() : frame(0) {}

void Spacecraft::set_seed(unsigned long long seed) {
    injector.seed = seed;
    adcs_sensors.seed = seed;
    eps.p.seed = seed;
    thermal.p.seed = seed;
    payload.seed = seed;
}

void Spacecraft::init() {
    frame = 0;
    // "initialization" jobs, in the phase order of S_define (P1 ... P7).
    injector.init();                                      // P1: fault table, then the t = 0 component hooks:
    injector.apply_component(0.0, faults);                //     the models' t = 0 state sees a fault active from 0
    mode_manager.init(cmd);                               // P1: t = 0 command (heater thresholds)
    environment.init(env);                                // P2
    adcs_dyn.init(env, power, att, demand);               // P3
    adcs_sensors.init();                                  // P3
    thermal.init(cmd, faults, demand, thermal_state);     // P4: thermostat decision at t = 0
    payload.init(thermal_state, demand);                  // P5: standby demand at t = 0
    eps.init(env, att, thermal_state, demand, power);     // P6: operating point at t = 0
    telemetry.clear();                                    // P7
    // Jobs scheduled at t = 0: everything except the propagate jobs, which start at t = dt.
    scheduled_jobs(false);
}

void Spacecraft::advance() {
    ++frame;
    scheduled_jobs(true);
}

void Spacecraft::run_until(double t_end) {
    while (time() < t_end - 1e-9) advance();
}

void Spacecraft::scheduled_jobs(bool propagate) {
    const bool slow = slow_frame();  // 1 Hz jobs
    const double t = time();
    const double dt_fast = 1.0 / kFramesPerSecond;

    // P10 environment (1 Hz, propagate): orbit over [t - 1, t], Sun, eclipse, field.
    if (propagate && slow) environment.step(1.0, env);
    // P20 component faults (1 Hz, from t = 0).
    if (slow) {
        injector.apply_component(t, faults);
        if (component_fault_hook) component_fault_hook(t, faults);
    }
    // P30 propagate, in the S_define order ADCS -> EPS -> thermal (INTERFACES 3).
    if (propagate) {
        adcs_dyn.step(dt_fast, env, act, faults, power, att, demand);
        if (slow) {
            eps.step(1.0, env, att, thermal_state, faults, demand, power);
            thermal.step(1.0, env, att, power, cmd, faults, demand, thermal_state);
        }
    }
    // P40 sensors (from t = 0).
    adcs_sensors.measure(dt_fast, env, att, adcs_dyn, meas);
    if (slow) {
        eps.measure(meas);
        thermal.measure(meas);
    }
    // P50 sensor faults (10 Hz, from t = 0).
    injector.apply_sensor(t, meas);
    if (sensor_fault_hook) sensor_fault_hook(t, slow, meas);
    // P60 coulomb counter -> P61 mode manager -> P62 ADCS estimator + control law.
    if (slow) {
        eps.count(1.0, meas);
        mode_manager.step(1.0, payload_req, meas, cmd);
    }
    adcs_fsw.step(dt_fast, env, cmd, meas, act);
    // P70 payload + communications, P80 telemetry (1 Hz, from t = 0).
    if (slow) {
        payload.step(1.0, t, cmd, power, thermal_state, faults, demand, payload_req, meas);
        telemetry.pack(meas);
        injector.label(t, telemetry);
    }
}
