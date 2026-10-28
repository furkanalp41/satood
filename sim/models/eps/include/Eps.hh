/********************************* TRICK HEADER *******************************
PURPOSE: (Electrical power subsystem: solar panels with temperature-dependent efficiency, MPPT,
          direct-energy-transfer bus, 2S2P Li-ion equivalent circuit (OCV + R0(T) + one RC pair),
          CC/CV charge limits with curtailment, load shedding, dissipation per thermal node,
          EPS sensors and coulomb counter. P30 1 Hz (step), P40 1 Hz (measure), P60 1 Hz (count).
          docs/notes/EPS_MODEL.md)
LIBRARY DEPENDENCIES: ((eps/src/Eps.cpp))
*******************************************************************************/
#ifndef SATOOD_EPS_HH
#define SATOOD_EPS_HH

#include "common/include/interfaces.hh"
#include "common/include/rng.hh"
#include "eps/include/EpsParams.hh"

enum EpsLoadShed { SHED_NONE = 0, SHED_NONESSENTIAL = 1, SHED_ALL = 2 };

class Eps {
public:
    EpsParams p;                            /* -- parameters (input.py / params.json) */

    // --- state (truth) ---
    double soc;                             /* (--) true state of charge */
    double v_rc;                            /* (V) pack RC-pair polarisation voltage */
    double batt_current;                    /* (A) pack current over the last interval, + = charging */
    double batt_voltage;                    /* (V) pack terminal voltage (= bus voltage, DET) */
    double pack_capacity;                   /* (A*s) actual pack capacity (incl. battery_fade hook) */
    double pack_r0;                         /* (ohm) pack ohmic resistance at the battery temperature */
    double pack_rct;                        /* (ohm) pack charge-transfer resistance */
    double pack_c_rc;                       /* (A*s/V) pack RC capacitance */
    double panel_power[PANEL_COUNT];        /* (W) power drawn from each panel (after curtailment) */
    double panel_current[PANEL_COUNT];      /* (A) panel current referred to the bus: eta_mppt * P / V_bus */
    double load_power[LOAD_COUNT];          /* (W) power delivered to each load (after shedding) */
    double load_current[LOAD_COUNT];        /* (A) load currents by LoadId */
    int load_shed;                          /* (--) EpsLoadShed */

    // --- energy bookkeeping over the last interval (W; diagnostic, SIM-07) ---
    double p_available;                     /* (W) max power the panels could deliver (before curtailment) */
    double p_extracted;                     /* (W) power drawn from the panels (= sum of panel_power) */
    double p_load;                          /* (W) power delivered to loads */
    double p_mppt_loss;                     /* (W) MPPT conversion loss */
    double p_batt_terminal;                 /* (W) power into the battery terminals, + = charging */
    double p_batt_loss;                     /* (W) battery ohmic + RC dissipation */
    double p_batt_stored;                   /* (W) change of stored_energy() over the interval / dt */

    // --- coulomb counter (onboard estimate) and sensor error state ---
    double soc_est;                         /* (--) coulomb-counter SoC estimate (eps.batt_soc_est) */
    double batt_current_offset;             /* (A) constant battery current sensor offset */

    satood::Rng rng;                        /* ** deterministic stream (Stream::Eps) */

    Eps();

    // ("initialization"): state from parameters; t = 0 operating point. Writes demand.power[LOAD_OBC], out.
    void init(const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
              PowerDemand& demand, PowerState& out);

    // (dt, dt, "scheduled") at P30 after ADCS: integrate [t - dt, t]. Sun geometry is from t, thermal state
    // from t - dt (docs/INTERFACES.md 3); the demand is the mean over the interval.
    void step(double dt, const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
              const ComponentFaults& faults, PowerDemand& demand, PowerState& out);

    // (dt, "scheduled") at P40 from t = 0: eps.* sensor channels except eps.batt_soc_est.
    void measure(MeasurementFrame& meas);

    // (dt, "scheduled") at P60 from t = 0: publishes the coulomb-counter SoC and integrates the MEASURED
    // battery current over [t, t + dt] (after P50 sensor faults, so a current-sensor drift accumulates into
    // the estimate).
    void count(double dt, MeasurementFrame& meas);

    // Cell open-circuit voltage (V) at state of charge s, piecewise linear in ocv_table.
    double cell_ocv(double s) const;
    // Integral of the cell OCV over SoC from 0 to s (V); stored chemical energy = capacity * this.
    double cell_ocv_integral(double s) const;
    // Cell OCV slope dOCV/dSoC (V) of the segment that SoC s moves into (rising = charging).
    double ocv_slope(double s, bool rising) const;
    // Cell ohmic and charge-transfer resistances (ohm) at temperature temp_k, Arrhenius.
    double cell_r0(double temp_k) const;
    double cell_rct(double temp_k) const;
    // Energy stored in the pack (J) relative to SoC = 0: chemical + RC capacitor.
    double stored_energy() const;

private:
    void operating_point(double dt, const EnvironmentOut& env, const AttitudeState& att,
                         const ThermalState& thermal, const ComponentFaults& faults, PowerDemand& demand);
    void publish(PowerState& out);
};

#endif
