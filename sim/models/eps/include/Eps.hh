/********************************* TRICK HEADER *******************************
PURPOSE: (Electrical power subsystem: solar panels with temperature-dependent efficiency, MPPT,
          direct-energy-transfer bus, 2S2P Li-ion equivalent circuit (OCV + R_int(T) + one RC pair),
          load currents, dissipation per thermal node, EPS sensors and coulomb counter.
          P30 1 Hz (step), P40 1 Hz (measure), P60 1 Hz (count). docs/notes/EPS_MODEL.md)
LIBRARY DEPENDENCIES: ((eps/src/Eps.cpp))
*******************************************************************************/
#ifndef SATOOD_EPS_HH
#define SATOOD_EPS_HH

#include "common/include/interfaces.hh"
#include "common/include/rng.hh"
#include "eps/include/EpsParams.hh"

class Eps {
public:
    EpsParams p;                            /* -- parameters (input.py / params.json) */

    // --- state (truth) ---
    double soc;                             /* (--) true state of charge */
    double v_rc;                            /* (V) pack RC-pair polarisation voltage */
    double batt_current;                    /* (A) pack current, + = charging */
    double batt_voltage;                    /* (V) pack terminal voltage (= bus voltage) */
    double panel_current[PANEL_COUNT];      /* (A) panel current referred to the bus */
    double load_current[LOAD_COUNT];        /* (A) load currents by LoadId */
    double load_shed;                       /* (--) 1 = undervoltage protection disconnected loads */

    // --- energy bookkeeping over the last step (W; diagnostic, SIM-07) ---
    double p_available;                     /* (W) max power the panels could deliver (before curtailment) */
    double p_extracted;                     /* (W) power actually drawn from the panels (sum of panel_power) */
    double p_load;                          /* (W) power delivered to loads */
    double p_mppt_loss;                     /* (W) MPPT conversion loss */
    double p_batt_loss;                     /* (W) battery I^2 R + RC dissipation */
    double p_batt_stored;                   /* (W) rate of change of stored battery energy */

    // --- coulomb counter (onboard estimate) and sensor error state ---
    double soc_est;                         /* (--) coulomb-counter SoC estimate (eps.batt_soc_est) */
    double batt_current_offset;             /* (A) constant battery current sensor offset */

    satood::Rng rng;                        /* ** deterministic stream (Stream::Eps) */

    Eps();

    // ("initialization"): state from parameters; t = 0 outputs. Writes demand.power[LOAD_OBC] and out.
    void init(const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
              PowerDemand& demand, PowerState& out);

    // (dt, dt, "scheduled") at P30 after ADCS: integrate [t - dt, t] with the demand of the interval.
    // Thermal state is from t - dt (docs/INTERFACES.md 3).
    void step(double dt, const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
              const ComponentFaults& faults, PowerDemand& demand, PowerState& out);

    // (dt, "scheduled") at P40 from t = 0: eps.* sensor channels except eps.batt_soc_est.
    void measure(MeasurementFrame& meas);

    // (dt, "scheduled") at P60 from t = 0: coulomb counter integrates the MEASURED battery current
    // (after P50 sensor faults, so a current-sensor drift accumulates into eps.batt_soc_est).
    void count(double dt, MeasurementFrame& meas);

    // Cell open-circuit voltage (V) at state of charge s, piecewise linear in ocv_table.
    double cell_ocv(double s) const;
    // Cell ohmic resistance (ohm) at temperature temp_k, Arrhenius.
    double cell_r_int(double temp_k) const;
};

#endif
