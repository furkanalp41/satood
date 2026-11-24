/********************************* TRICK HEADER *******************************
PURPOSE: (Thermal model implementation)
*******************************************************************************/
#include "thermal/include/Thermal.hh"

#include <algorithm>
#include <cmath>

#include "common/include/constants.hh"
#include "common/include/vec.hh"

using satood::Vec3;

namespace {
constexpr double kCelsius = 273.15;  // K
// Outward normals of the faces in ThermalNode order.
constexpr double kFaceNormal[TH_FACE_COUNT][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
                                                  {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
void link(double (&g)[TH_NODE_COUNT][TH_NODE_COUNT], int i, int j, double value) {
    g[i][j] = value;
    g[j][i] = value;
}
}  // namespace

ThermalParams::ThermalParams()
    // 6U body 0.1 x 0.226 x 0.366 m (x, y, z; z long axis), 8 kg (ARCHITECTURE 4.1). Cell faces: area-
    // weighted mix of solar cells (0.91/0.85) and chromic anodise (0.32/0.16) by cell coverage (+X 0.5838,
    // +-Y 0.6597). -X low-emittance VDA tape, +Z (sun-facing in sun pointing) black anodise, -Z chromic
    // anodise. Capacities: 7.35 kg thermally effective mass. docs/notes/THERMAL_MODEL.md section 3.
    : face_area{0.082716, 0.082716, 0.036600, 0.036600, 0.022600, 0.022600},
      face_alpha{0.6644, 0.12, 0.7092, 0.7092, 0.88, 0.32},
      face_eps{0.5628, 0.04, 0.6152, 0.6152, 0.88, 0.16},
      subtract_panel{1, 1, 1, 0},
      capacity{538.0, 538.0, 269.0, 269.0, 179.0, 179.0, 333.0, 720.0, 2512.0, 840.0},
      conductance{},
      internal_rad_area{0.02, 0.035, 0.06, 0.025},
      internal_rad_t_ref(293.15),
      temp0{293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15},
      heater_power(3.0),
      seed(1),
      face_temp_noise(0.2),
      internal_temp_noise(0.1) {
    // Faces: bolted frame joints between neighbouring faces (not between opposite faces).
    constexpr double kFaceJoint = 0.4;
    for (int i = 0; i < TH_FACE_COUNT; ++i)
        for (int j = i + 1; j < TH_FACE_COUNT; ++j)
            if (j != (i ^ 1)) link(conductance, i, j, kFaceJoint);  // i ^ 1 = opposite face
    // Internal nodes on the four long faces through the rails; payload also on its -Z mount.
    const int long_faces[4] = {TH_PX, TH_MX, TH_PY, TH_MY};
    for (int f : long_faces) {
        link(conductance, TH_BATT, f, 0.08 / 4);  // battery on low-conductance standoffs
        link(conductance, TH_OBC, f, 0.20 / 4);
        link(conductance, TH_PAYLOAD, f, 0.20 / 4);
        link(conductance, TH_RW, f, 0.12 / 4);
    }
    link(conductance, TH_PAYLOAD, TH_MZ, 0.50);
    // Stack: battery - OBC/EPS boards - reaction wheel bracket.
    link(conductance, TH_BATT, TH_OBC, 0.05);
    link(conductance, TH_OBC, TH_RW, 0.10);
}

Thermal::Thermal() : temp{}, heater_on(0), g_eff{}, q_solar{}, q_albedo{}, q_ir{}, q_panel{}, q_space{} {}

double Thermal::earth_view_factor(double cos_nadir, double r_norm) {
    // Flat plate - sphere view factor (one-sided plate at distance r from the Earth centre, normal at angle
    // theta from nadir; H = r / R_E, Earth half-angle phi = asin(1/H)). docs/notes/THERMAL_MODEL.md section 2.
    //   full view     theta <= pi/2 - phi:  F = cos(theta) / H^2
    //   partial view  |theta - pi/2| < phi: closed form below (edge-on, theta = pi/2: 0.267 at 500 km)
    //   no view       theta >= pi/2 + phi:  F = 0
    const double h = r_norm / satood::kREarth;
    if (h <= 1.0) return 0.0;
    const double c = std::clamp(cos_nadir, -1.0, 1.0);
    const double h2 = h * h;
    const double x = std::sqrt(h2 - 1.0);  // H cos(phi)
    if (c >= 1.0 / h) return c / h2;       // cos(theta) >= cos(pi/2 - phi) = sin(phi) = 1/H
    if (c <= -1.0 / h) return 0.0;
    const double s = std::sqrt(1.0 - c * c);  // sin(theta) > cos(phi) = x/H in the partial region
    const double f = 0.5 - std::asin(std::min(1.0, x / (h * s))) / satood::kPi +
                     (c * std::acos(std::clamp(-x * c / s, -1.0, 1.0)) -
                      x * std::sqrt(std::max(0.0, 1.0 - h2 * c * c))) /
                         (satood::kPi * h2);
    return std::max(0.0, f);
}

double Thermal::stored_heat() const {
    double s = 0.0;
    for (int i = 0; i < TH_NODE_COUNT; ++i) s += p.capacity[i] * temp[i];
    return s;
}

double Thermal::min_time_constant() const {
    double tau = HUGE_VAL;
    for (int i = 0; i < TH_NODE_COUNT; ++i) {
        double g = 0.0;
        for (int j = 0; j < TH_NODE_COUNT; ++j) g += g_eff[i][j];
        if (g > 0.0) tau = std::min(tau, p.capacity[i] / g);
    }
    return tau;
}

void Thermal::thermostat(const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand) {
    // Hysteresis on the TRUE battery temperature (mechanical/analogue thermostat on the pack): a th.t_batt
    // sensor fault does not reach the heater, and heater_on stays 1 while EPS sheds the heater load.
    // Thresholds are FSW-commanded (ModeCommand).
    if (temp[TH_BATT] < cmd.heater_on_temp) heater_on = 1;
    else if (temp[TH_BATT] > cmd.heater_off_temp) heater_on = 0;
    if (faults.heater_stuck_on) heater_on = 1;  // C4: switch welded closed
    // Heater heat reaches TH_BATT through the EPS (heat_to_node), so it is also shed with the bus.
    demand.power[LOAD_HEATER] = heater_on ? p.heater_power : 0.0;
}

void Thermal::init(const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand,
                   ThermalState& out) {
    rng.seed(p.seed, satood::Stream::Thermal);
    for (int i = 0; i < TH_NODE_COUNT; ++i) temp[i] = p.temp0[i];

    // Effective conductance: conduction + internal radiation linearised at internal_rad_t_ref,
    // each internal node radiating to the walls in proportion to their area.
    double wall_area = 0.0;
    for (double a : p.face_area) wall_area += a;
    const double h_rad = 4.0 * satood::kStefanBoltzmann * std::pow(p.internal_rad_t_ref, 3);
    for (int i = 0; i < TH_NODE_COUNT; ++i)
        for (int j = 0; j < TH_NODE_COUNT; ++j) g_eff[i][j] = i == j ? 0.0 : p.conductance[i][j];
    for (int k = 0; k < TH_INTERNAL_COUNT; ++k) {
        const int n = TH_FACE_COUNT + k;
        for (int f = 0; f < TH_FACE_COUNT; ++f) {
            const double g = h_rad * p.internal_rad_area[k] * p.face_area[f] / wall_area;
            g_eff[n][f] += g;
            g_eff[f][n] += g;
        }
    }

    heater_on = 0;
    thermostat(cmd, faults, demand);
    for (int i = 0; i < TH_NODE_COUNT; ++i) out.temp[i] = temp[i];
    out.heater_on = heater_on;
}

// dT_i/dt = [q_ext_i - eps_i sigma A_i T_i^4 + sum_j g_ij (T_j - T_i)] / C_i
void Thermal::derivative(const double* t, const double* q_ext, const double* eps, double* dt_out) const {
    for (int i = 0; i < TH_NODE_COUNT; ++i) {
        double q = q_ext[i];
        if (i < TH_FACE_COUNT) q -= eps[i] * satood::kStefanBoltzmann * p.face_area[i] * std::pow(t[i], 4);
        for (int j = 0; j < TH_NODE_COUNT; ++j) q += g_eff[i][j] * (t[j] - t[i]);
        dt_out[i] = q / p.capacity[i];
    }
}

void Thermal::step(double dt, const EnvironmentOut& env, const AttitudeState& att, const PowerState& power,
                   const ModeCommand& cmd, const ComponentFaults& faults, PowerDemand& demand,
                   ThermalState& out) {
    // External heat, constant over the interval (geometry at t, EPS heat of [t - dt, t]).
    const Vec3 sun = Vec3::from(att.sun_b);
    const Vec3 nadir = Vec3::from(att.nadir_b);
    const double r_norm = Vec3::from(env.r_eci).norm();
    // Albedo only from the sunlit Earth: cosine of the solar zenith angle below the spacecraft.
    const double albedo_flux = env.albedo_coeff * env.solar_flux * std::max(0.0, -nadir.dot(sun));
    double q_ext[TH_NODE_COUNT];
    for (int i = 0; i < TH_NODE_COUNT; ++i) q_ext[i] = power.heat_to_node[i];
    for (int f = 0; f < TH_FACE_COUNT; ++f) {
        const Vec3 n = Vec3::from(kFaceNormal[f]);
        // C6 hook: the coating loses a fraction d of its remaining absorptance (T21b); never above 1, no clipping.
        const double alpha = p.face_alpha[f] + faults.face_alpha_darkening[f] * (1.0 - p.face_alpha[f]);
        const double view = r_norm > satood::kREarth ? earth_view_factor(n.dot(nadir), r_norm) : 0.0;
        q_solar[f] =
            alpha * env.solar_flux * p.face_area[f] * std::max(0.0, n.dot(sun)) * (1.0 - env.eclipse);
        q_albedo[f] = alpha * albedo_flux * p.face_area[f] * view;
        q_ir[f] = p.face_eps[f] * env.earth_ir_flux * p.face_area[f] * view;
        q_panel[f] = 0.0;
        q_ext[f] += q_solar[f] + q_albedo[f] + q_ir[f];
    }
    // Electrical power drawn from a panel leaves its face (INTERFACES 4.3) and returns as load heat.
    for (int k = 0; k < PANEL_COUNT; ++k) {
        if (!p.subtract_panel[k]) continue;
        const int f = panel_thermal_node(k);
        q_panel[f] += power.panel_power[k];
        q_ext[f] -= power.panel_power[k];
    }

    // RK4 on the ten temperatures.
    double k1[TH_NODE_COUNT], k2[TH_NODE_COUNT], k3[TH_NODE_COUNT], k4[TH_NODE_COUNT], x[TH_NODE_COUNT];
    derivative(temp, q_ext, p.face_eps, k1);
    for (int i = 0; i < TH_NODE_COUNT; ++i) x[i] = temp[i] + 0.5 * dt * k1[i];
    derivative(x, q_ext, p.face_eps, k2);
    for (int i = 0; i < TH_NODE_COUNT; ++i) x[i] = temp[i] + 0.5 * dt * k2[i];
    derivative(x, q_ext, p.face_eps, k3);
    for (int i = 0; i < TH_NODE_COUNT; ++i) x[i] = temp[i] + dt * k3[i];
    derivative(x, q_ext, p.face_eps, k4);
    for (int i = 0; i < TH_NODE_COUNT; ++i) temp[i] += dt / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    for (int f = 0; f < TH_FACE_COUNT; ++f)
        q_space[f] = p.face_eps[f] * satood::kStefanBoltzmann * p.face_area[f] * std::pow(temp[f], 4);

    thermostat(cmd, faults, demand);
    for (int i = 0; i < TH_NODE_COUNT; ++i) out.temp[i] = temp[i];
    out.heater_on = heater_on;
}

void Thermal::measure(MeasurementFrame& meas) {
    // Every noise sample is drawn on every call (determinism across fault / no-fault runs).
    for (int i = 0; i < TH_NODE_COUNT; ++i) {
        const double sigma = i < TH_FACE_COUNT ? p.face_temp_noise : p.internal_temp_noise;
        meas.value[CH_TH_T_PX + i] = temp[i] - kCelsius + sigma * rng.normal();
    }
    meas.value[CH_TH_HEATER_ON] = heater_on;
}
