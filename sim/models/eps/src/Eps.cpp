/********************************* TRICK HEADER *******************************
PURPOSE: (EPS model implementation)
*******************************************************************************/
#include "eps/include/Eps.hh"

#include <algorithm>
#include <cmath>

#include "common/include/vec.hh"

using satood::Vec3;

namespace {
constexpr double kOcvStep = 1.0 / (EPS_OCV_POINTS - 1);  // SoC spacing of ocv_table

double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }

// Loads disconnected by undervoltage protection; OBC and ADCS stay on (spacecraft survival).
bool is_nonessential(int load) { return load == LOAD_HEATER || load == LOAD_PAYLOAD || load == LOAD_COMMS; }
}  // namespace

EpsParams::EpsParams()
    // Values and sources: docs/notes/EPS_MODEL.md section 3.
    // 6U body 0.1 x 0.226 x 0.366 m (ARCHITECTURE 4.1, PR #61): 16 / 8 / 8 / 2 x 6 cells of 30.18 cm2
    : panel_area{0.048288, 0.024144, 0.024144, 0.036216},
      panel_normal_b{{1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}},
      cell_eta0(0.292),
      cell_eta_temp_coeff(-0.0023),
      cell_t_ref(301.15),
      mppt_eta(0.92),
      cells_series(2),
      cells_parallel(2),
      cell_capacity(2.6 * 3600.0),
      ocv_table{3.00, 3.45, 3.58, 3.65, 3.71, 3.77, 3.84, 3.92, 4.00, 4.08, 4.20},
      r_t_ref(298.15),
      cell_r0_ref(0.070),
      r0_activation(400.0),
      cell_rct_ref(0.030),
      rct_activation(5000.0),
      cell_c_rc(1500.0),
      cell_v_charge_max(4.20),
      charge_current_max(2.6),
      soc_min(0.20),
      shed_hysteresis(0.05),
      dead_bus_reconnect(0.02),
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
      load_total_current_noise(8.0e-3),
      load_current_noise{2.0e-3, 5.0e-3, 3.0e-3, 5.0e-3, 5.0e-3},
      counter_capacity(2 * 2.6 * 3600.0) {}

Eps::Eps()
    : soc(0.0), v_rc(0.0), batt_current(0.0), batt_voltage(0.0), pack_capacity(0.0), pack_r0(0.0),
      pack_rct(0.0), pack_c_rc(0.0), panel_power{0, 0, 0, 0}, panel_current{0, 0, 0, 0},
      load_power{0, 0, 0, 0, 0}, load_current{0, 0, 0, 0, 0},
      load_shed(SHED_NONE), p_available(0.0), p_extracted(0.0), p_load(0.0), p_mppt_loss(0.0),
      p_batt_terminal(0.0), p_batt_loss(0.0), p_batt_stored(0.0), soc_est(0.0), batt_current_offset(0.0) {}

double Eps::cell_ocv(double s) const {
    const double x = clamp01(s) * (EPS_OCV_POINTS - 1);
    const int i = std::min(static_cast<int>(x), EPS_OCV_POINTS - 2);
    return p.ocv_table[i] + (x - i) * (p.ocv_table[i + 1] - p.ocv_table[i]);
}

double Eps::cell_ocv_integral(double s) const {
    const double x = clamp01(s) * (EPS_OCV_POINTS - 1);
    const int n = std::min(static_cast<int>(x), EPS_OCV_POINTS - 2);
    double sum = 0.0;
    for (int i = 0; i < n; ++i) sum += 0.5 * (p.ocv_table[i] + p.ocv_table[i + 1]) * kOcvStep;
    const double h = (x - n) * kOcvStep;  // trapezoid of the partial segment (OCV is linear on it)
    return sum + h * p.ocv_table[n] + 0.5 * h * h * (p.ocv_table[n + 1] - p.ocv_table[n]) / kOcvStep;
}

double Eps::ocv_slope(double s, bool rising) const {
    // dOCV/dSoC (V per unit SoC) of the segment that s moves into: at a breakpoint the upper segment when
    // charging, the lower one when discharging.
    const double x = clamp01(s) * (EPS_OCV_POINTS - 1);
    int seg = static_cast<int>(x);
    if (!rising && x == seg) seg -= 1;
    seg = std::clamp(seg, 0, EPS_OCV_POINTS - 2);
    return (p.ocv_table[seg + 1] - p.ocv_table[seg]) / kOcvStep;
}

double Eps::cell_r0(double temp_k) const {
    return p.cell_r0_ref * std::exp(p.r0_activation * (1.0 / temp_k - 1.0 / p.r_t_ref));
}

double Eps::cell_rct(double temp_k) const {
    return p.cell_rct_ref * std::exp(p.rct_activation * (1.0 / temp_k - 1.0 / p.r_t_ref));
}

double Eps::stored_energy() const {
    return pack_capacity * p.cells_series * cell_ocv_integral(soc) + 0.5 * pack_c_rc * v_rc * v_rc;
}

// Power balance at the bus over the coming interval (constant current I, ZOH):
//   eta_mppt * P_extracted = P_load + P_batt,   P_batt = (E_mean + R0 I) I
// with the interval-MEAN EMF E_mean = mean of Ns OCV(SoC(t)) + V_rc(t). OCV is linear on the segment and the
// RC pair is solved exactly, so E_mean = Ns OCV0 + V_rc0 b + k I with b = tau (1 - e^{-dt/tau}) / dt and
// k = Ns OCV' dt / (2 Q) + R_ct (1 - b); the root uses R0 + k. The terminal energy then equals the change of
// stored_energy() plus the R0 and R_ct dissipation, up to round-off, except when SoC crosses an OCV
// breakpoint within the interval (docs/notes/EPS_MODEL.md 2).
// Charging is limited by CC (charge_current_max) and CV (terminal voltage <= cells_series * v_max); surplus
// that the battery cannot take is left on the panels (MPPT moves off the maximum power point = curtailment).
void Eps::operating_point(double dt, const EnvironmentOut& env, const AttitudeState& att,
                          const ThermalState& thermal, const ComponentFaults& faults, PowerDemand& demand) {
    demand.power[LOAD_OBC] = p.obc_power;

    // Solar panels: P = eta(T) A S max(0, n.s) (1 - eclipse) k
    const Vec3 sun_b = Vec3::from(att.sun_b);
    double avail[PANEL_COUNT];
    p_available = 0.0;
    for (int i = 0; i < PANEL_COUNT; ++i) {
        const double cos_inc = std::max(0.0, Vec3::from(p.panel_normal_b[i]).dot(sun_b));
        const double temp = thermal.temp[panel_thermal_node(i)];
        const double eta = std::max(0.0, p.cell_eta0 * (1.0 + p.cell_eta_temp_coeff * (temp - p.cell_t_ref)));
        avail[i] = eta * p.panel_area[i] * env.solar_flux * cos_inc * (1.0 - env.eclipse) *
                   faults.panel_eta_mult[i];
        p_available += avail[i];
    }

    // Battery equivalent circuit at the battery temperature, with the battery_fade hooks.
    const double series_parallel = static_cast<double>(p.cells_series) / p.cells_parallel;
    const double t_batt = thermal.temp[TH_BATT];
    pack_capacity = p.cells_parallel * p.cell_capacity * faults.batt_capacity_mult;
    pack_r0 = series_parallel * cell_r0(t_batt) * faults.batt_rint_mult;
    pack_rct = series_parallel * cell_rct(t_batt) * faults.batt_rint_mult;
    pack_c_rc = p.cell_c_rc / series_parallel;
    const double tau = pack_rct * pack_c_rc;
    const double a = std::exp(-dt / tau);
    const double b = tau * (1.0 - a) / dt;  // mean of exp(-t / tau) over [0, dt]

    // Undervoltage protection with hysteresis on the true SoC (hardware comparator on the battery).
    // A dead bus stays dead until the panels have recharged the battery to dead_bus_reconnect; without this
    // hysteresis OBC/ADCS would toggle every interval at SoC ~ 0 (charge one interval, drain the next).
    if (load_shed == SHED_ALL && soc >= p.dead_bus_reconnect) load_shed = SHED_NONESSENTIAL;
    if (load_shed != SHED_ALL) {
        if (soc < p.soc_min) load_shed = SHED_NONESSENTIAL;
        else if (soc > p.soc_min + p.shed_hysteresis) load_shed = SHED_NONE;
    }

    for (int pass = 0; pass < 2; ++pass) {
        p_load = 0.0;
        for (int k = 0; k < LOAD_COUNT; ++k) {
            const bool off = load_shed == SHED_ALL || (load_shed == SHED_NONESSENTIAL && is_nonessential(k));
            load_power[k] = off ? 0.0 : std::max(0.0, demand.power[k]);
            p_load += load_power[k];
        }

        // Battery current that balances the bus: (R0 + k) I^2 + E0 I - P_net = 0 (stable root form).
        p_extracted = p_available;
        double p_net = p.mppt_eta * p_extracted - p_load;
        const double slope = ocv_slope(soc, p_net >= 0.0);  // segment the SoC moves into
        const double e0 = p.cells_series * cell_ocv(soc) + v_rc * b;
        const double r_bal = pack_r0 + p.cells_series * slope * dt / (2.0 * pack_capacity) + pack_rct * (1.0 - b);
        const double disc = e0 * e0 + 4.0 * r_bal * p_net;
        double current = disc > 0.0 ? 2.0 * p_net / (e0 + std::sqrt(disc)) : -HUGE_VAL;

        if (current > 0.0) {
            // CV limit on the END-of-interval terminal voltage, which keeps rising while charging:
            // V_end(I) ~ Ns (OCV + dOCV/dSoC I dt / Q) + V_rc0 a + R_ct (1 - a) I + R0 I, a = exp(-dt / tau).
            const double v_open = p.cells_series * cell_ocv(soc) + v_rc * a;
            const double r_eff = pack_r0 + pack_rct * (1.0 - a) + p.cells_series * slope * dt / pack_capacity;
            const double v_max = p.cells_series * p.cell_v_charge_max;
            double limit = std::min(p.charge_current_max, (v_max - v_open) / r_eff);
            if (soc >= 1.0) limit = 0.0;
            limit = std::max(0.0, limit);
            if (current > limit) {  // curtail: extract only what loads + battery accept
                current = limit;
                p_net = (e0 + r_bal * current) * current;
                p_extracted = (p_load + p_net) / p.mppt_eta;
            }
        }
        // Battery cannot carry the load through the interval (empty or beyond maximum power): dead bus.
        if (pass == 0 && current < 0.0 && (soc + current * dt / pack_capacity < 0.0 || disc <= 0.0)) {
            load_shed = SHED_ALL;
            continue;
        }
        batt_current = current;
        p_batt_terminal = p_net;
        break;
    }

    const double scale = p_available > 0.0 ? p_extracted / p_available : 0.0;
    for (int i = 0; i < PANEL_COUNT; ++i) panel_power[i] = avail[i] * scale;
    p_mppt_loss = (1.0 - p.mppt_eta) * p_extracted;
}

void Eps::publish(PowerState& out) {
    // Terminal voltage at the end of the interval with the interval's current (ZOH).
    batt_voltage = p.cells_series * cell_ocv(soc) + v_rc + pack_r0 * batt_current;

    for (double& h : out.heat_to_node) h = 0.0;
    for (int i = 0; i < PANEL_COUNT; ++i) {
        out.panel_power[i] = panel_power[i];
        panel_current[i] = p.mppt_eta * panel_power[i] / batt_voltage;
    }
    for (int k = 0; k < LOAD_COUNT; ++k) {
        load_current[k] = load_power[k] / batt_voltage;
        out.heat_to_node[p.load_heat_node[k]] += load_power[k];
        // Load switch state over the interval: the payload model must not image or transmit unpowered.
        out.load_enabled[k] = !(load_shed == SHED_ALL || (load_shed == SHED_NONESSENTIAL && is_nonessential(k)));
    }
    out.heat_to_node[p.mppt_heat_node] += p_mppt_loss;
    out.heat_to_node[p.batt_heat_node] += p_batt_loss;
    out.bus_voltage = batt_voltage;
    out.soc_true = soc;
}

void Eps::init(const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
               PowerDemand& demand, PowerState& out) {
    rng.seed(p.seed, satood::Stream::Eps);
    batt_current_offset = rng.normal(0.0, p.batt_current_offset_sigma);
    soc = clamp01(p.soc0);
    soc_est = soc;
    v_rc = 0.0;
    load_shed = SHED_NONE;
    const ComponentFaults healthy;
    operating_point(1.0, env, att, thermal, healthy, demand);
    // Instantaneous losses at t = 0 (V_rc = 0, so only the ohmic term).
    p_batt_loss = pack_r0 * batt_current * batt_current;
    p_batt_stored = p_batt_terminal - p_batt_loss;
    publish(out);
}

void Eps::step(double dt, const EnvironmentOut& env, const AttitudeState& att, const ThermalState& thermal,
               const ComponentFaults& faults, PowerDemand& demand, PowerState& out) {
    const double e_start = stored_energy();
    operating_point(dt, env, att, thermal, faults, demand);
    const double i = batt_current;

    // RC pair under constant current, exact: V(t) = V_inf + (V0 - V_inf) exp(-t / tau).
    const double tau = pack_rct * pack_c_rc;
    const double v_inf = i * pack_rct;
    const double d0 = v_rc - v_inf;
    const double a = std::exp(-dt / tau);
    // Dissipation in R_ct over the interval: integral of V^2 / R_ct.
    const double rc_loss = (v_inf * v_inf * dt + 2.0 * v_inf * d0 * tau * (1.0 - a) +
                            0.5 * d0 * d0 * tau * (1.0 - a * a)) / pack_rct;
    p_batt_loss = (pack_r0 * i * i * dt + rc_loss) / dt;

    v_rc = v_inf + d0 * a;
    soc = clamp01(soc + i * dt / pack_capacity);
    // Actual change of stored_energy(), NOT terminal - loss: p_batt_terminal - p_batt_loss - p_batt_stored is
    // the residual of the interval-mean bus balance (EPS_MODEL.md 2).
    p_batt_stored = (stored_energy() - e_start) / dt;
    publish(out);
}

void Eps::measure(MeasurementFrame& meas) {
    double* v = meas.value;
    // Every noise sample is drawn on every call, so the stream never depends on the state (determinism).
    for (int i = 0; i < PANEL_COUNT; ++i) {
        const double sigma = i == PANEL_DEP ? p.dep_current_noise : p.sa_current_noise;
        v[CH_EPS_SA_PX_CURRENT + i] = panel_current[i] + sigma * rng.normal();
    }
    v[CH_EPS_BUS_VOLTAGE] = batt_voltage + p.voltage_noise * rng.normal();
    v[CH_EPS_BATT_VOLTAGE] = batt_voltage + p.voltage_noise * rng.normal();
    v[CH_EPS_BATT_CURRENT] = batt_current + batt_current_offset + p.batt_current_noise * rng.normal();
    double total = 0.0;
    for (double c : load_current) total += c;
    v[CH_EPS_LOAD_CURRENT] = total + p.load_total_current_noise * rng.normal();
    for (int k = 0; k < LOAD_COUNT; ++k)
        v[CH_EPS_OBC_CURRENT + k] = load_current[k] + p.load_current_noise[k] * rng.normal();
}

void Eps::count(double dt, MeasurementFrame& meas) {
    meas.value[CH_EPS_BATT_SOC_EST] = soc_est;
    soc_est = clamp01(soc_est + meas.value[CH_EPS_BATT_CURRENT] * dt / p.counter_capacity);
}
