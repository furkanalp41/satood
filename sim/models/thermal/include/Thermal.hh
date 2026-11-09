/********************************* TRICK HEADER *******************************
PURPOSE: (Lumped-capacitance thermal model, 10 nodes: absorbed solar, Earth albedo and IR on the
          six faces, radiation to space, conduction, linearised internal radiation, electrical
          dissipation from the EPS, panel electrical power removed from its face, thermostat-
          controlled battery heater. RK4, P30 1 Hz after EPS; sensors P40 1 Hz.
          docs/notes/THERMAL_MODEL.md)
LIBRARY DEPENDENCIES: ((thermal/src/Thermal.cpp))
*******************************************************************************/
#ifndef SATOOD_THERMAL_HH
#define SATOOD_THERMAL_HH

#include "common/include/interfaces.hh"
#include "common/include/rng.hh"
#include "thermal/include/ThermalParams.hh"

class Thermal {
public:
    ThermalParams p;                           /* -- parameters (input.py / params.json) */

    // --- state (truth) ---
    double temp[TH_NODE_COUNT];                /* (K) node temperatures */
    int heater_on;                             /* (--) battery heater switch over the next interval */
    double g_eff[TH_NODE_COUNT][TH_NODE_COUNT]; /* (W/K) conduction + linearised internal radiation */

    // --- external heat over the last interval (W; diagnostic) ---
    double q_solar[TH_FACE_COUNT];             /* (W) absorbed direct solar per face */
    double q_albedo[TH_FACE_COUNT];            /* (W) absorbed Earth albedo per face */
    double q_ir[TH_FACE_COUNT];                /* (W) absorbed Earth IR per face */
    double q_panel[TH_FACE_COUNT];             /* (W) panel electrical power leaving each face */
    double q_space[TH_FACE_COUNT];             /* (W) radiation to space per face, end of interval */

    satood::Rng rng;                           /* ** deterministic stream (Stream::Thermal) */

    Thermal();

    // ("initialization"): temperatures from temp0, thermostat decision at t = 0. Writes
    // demand.power[LOAD_HEATER] and out.
    void init(const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand, ThermalState& out);

    // (dt, dt, "scheduled") at P30 after EPS: integrate [t - dt, t] (RK4) with the EPS heat of the interval,
    // then decide the heater for [t, t + dt] (zero-order hold) and publish the state at t.
    void step(double dt, const EnvironmentOut& env, const AttitudeState& att, const PowerState& power,
              const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand, ThermalState& out);

    // (dt, "scheduled") at P40 from t = 0: th.* channels (degC) and th.heater_on.
    void measure(MeasurementFrame& meas);

    // Earth view factor of a one-sided flat face whose outward normal makes cos_nadir with the nadir
    // direction (exact plate - sphere form: full view cos(theta)/H^2, partial view, no view 0).
    static double earth_view_factor(double cos_nadir, double r_norm);
    // Total stored heat sum(C_i T_i) (J), for conservation tests.
    double stored_heat() const;
    // Smallest node time constant C_i / sum_j g_eff_ij (s), stability check of the 1 s step.
    double min_time_constant() const;

private:
    void thermostat(const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand);
    void derivative(const double* t, const double* q_ext, const double* eps, double* dt_out) const;
};

#endif
