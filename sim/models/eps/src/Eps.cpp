/********************************* TRICK HEADER *******************************
PURPOSE: (EPS model implementation)
*******************************************************************************/
#include "eps/include/Eps.hh"

#include <algorithm>
#include <cmath>

EpsParams::EpsParams()
    // Provisional values for the interface PR; each is sourced in docs/notes/EPS_MODEL.md with the model.
    : panel_area{0.0181, 0.0181, 0.0181, 0.0362},
      panel_normal_b{{1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}},
      cell_eta0(0.29),
      cell_eta_temp_coeff(-0.0023),
      cell_t_ref(301.15),
      mppt_eta(0.92),
      cells_series(2),
      cells_parallel(2),
      cell_capacity(2.6 * 3600.0),
      ocv_table{3.00, 3.45, 3.58, 3.65, 3.71, 3.77, 3.84, 3.92, 4.00, 4.08, 4.20},
      cell_r_int_ref(0.045),
      r_int_t_ref(298.15),
      r_int_activation(3000.0),
      cell_r_rc(0.020),
      cell_c_rc(2000.0),
      cell_v_charge_max(4.20),
      charge_current_max(2.6),
      soc_min(0.05),
      soc0(0.80),
      obc_power(1.0),
      load_heat_node{TH_OBC, TH_RW, TH_BATT, TH_PAYLOAD, TH_OBC},
      mppt_heat_node(TH_OBC),
      batt_heat_node(TH_BATT),
      seed(1),
      sa_current_noise(5.0e-3),
      dep_current_noise(8.0e-3),
      voltage_noise(1.0e-2),
      batt_current_noise(1.0e-2),
      batt_current_offset_sigma(2.0e-3),
      load_current_noise(2.0e-3),
      counter_capacity(2 * 2.6 * 3600.0) {}

Eps::Eps()
    : soc(0.0), v_rc(0.0), batt_current(0.0), batt_voltage(0.0), panel_current{0, 0, 0, 0},
      load_current{0, 0, 0, 0, 0}, load_shed(0.0), p_available(0.0), p_extracted(0.0), p_load(0.0),
      p_mppt_loss(0.0), p_batt_loss(0.0), p_batt_stored(0.0), soc_est(0.0), batt_current_offset(0.0) {}

double Eps::cell_ocv(double s) const {
    const double x = std::clamp(s, 0.0, 1.0) * (EPS_OCV_POINTS - 1);
    const int i = std::min(static_cast<int>(x), EPS_OCV_POINTS - 2);
    return p.ocv_table[i] + (x - i) * (p.ocv_table[i + 1] - p.ocv_table[i]);
}

double Eps::cell_r_int(double temp_k) const {
    return p.cell_r_int_ref * std::exp(p.r_int_activation * (1.0 / temp_k - 1.0 / p.r_int_t_ref));
}

// TODO(T15 model PR): panel power, MPPT/curtailment, battery ECM, load shedding, heat table, sensors.
void Eps::init(const EnvironmentOut&, const AttitudeState&, const ThermalState&, PowerDemand& demand,
               PowerState& out) {
    rng.seed(p.seed, satood::Stream::Eps);
    soc = p.soc0;
    soc_est = p.soc0;
    v_rc = 0.0;
    batt_voltage = p.cells_series * cell_ocv(soc);
    demand.power[LOAD_OBC] = p.obc_power;
    out.bus_voltage = batt_voltage;
    out.soc_true = soc;
}

void Eps::step(double, const EnvironmentOut&, const AttitudeState&, const ThermalState&, const ComponentFaults&,
               PowerDemand& demand, PowerState&) {
    demand.power[LOAD_OBC] = p.obc_power;
}

void Eps::measure(MeasurementFrame&) {}

void Eps::count(double, MeasurementFrame&) {}
