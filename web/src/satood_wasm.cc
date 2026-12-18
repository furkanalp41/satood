// C interface of the browser build: the Trick-free Spacecraft scheduler (sim/models/system) behind a
// handful of exported functions. Compiled with Emscripten by web/build.sh; also builds natively.
//
// The page drives it one whole second at a time: sat_step(n) advances n seconds and writes one row per
// second (layout: SatRow below) into a buffer the page reads through the WASM heap.
//
// The fault controls here are a DEMO injector for the page, not the dataset's FaultInjector (T20). It follows
// the sensor-family formulas of docs/ARCHITECTURE.md 5.2 (bias, drift, stuck, noise; severity in sigma_ref) and
// writes the ComponentFaults hooks directly.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "common/include/attitude.hh"
#include "common/include/rng.hh"
#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define SAT_API extern "C" EMSCRIPTEN_KEEPALIVE
#else
#define SAT_API extern "C"
#endif

namespace {

using satood::Quat;
using satood::Vec3;

// Row written per simulated second. Keep in step with web/app.js (ROW offsets come from sat_row_layout()).
enum RowField {
    ROW_TIME = 0,
    ROW_CHANNELS = 1,                       // CH_COUNT measured channels (telemetry frame)
    ROW_SOC_TRUE = ROW_CHANNELS + CH_COUNT, // truth and diagnostics follow
    ROW_TRUE_ATT_ERR,                       // rad, true attitude vs. FSW target
    ROW_EST_ATT_ERR,                        // rad, true attitude vs. FSW estimate
    ROW_ECLIPSE,
    ROW_BETA,                               // rad
    ROW_R_ECI,                              // 3
    ROW_V_ECI = ROW_R_ECI + 3,              // 3
    ROW_SUN_ECI = ROW_V_ECI + 3,            // 3
    ROW_Q_B_I = ROW_SUN_ECI + 3,            // 4 (scalar first)
    ROW_PANEL_POWER = ROW_Q_B_I + 4,        // PANEL_COUNT (W)
    ROW_LOAD_POWER = ROW_PANEL_POWER + PANEL_COUNT,  // LOAD_COUNT (W)
    ROW_TEMP_TRUE = ROW_LOAD_POWER + LOAD_COUNT,     // TH_NODE_COUNT (degC)
    ROW_LOAD_SHED = ROW_TEMP_TRUE + TH_NODE_COUNT,
    ROW_POINTING,
    ROW_PAYLOAD_ENABLE,
    ROW_SAFE_ENTRIES,
    ROW_SAFE_REASON,
    ROW_BUFFER_MBIT,
    ROW_DATA_GENERATED,
    ROW_DATA_DOWNLINKED,
    ROW_FAULT_ACTIVE,                       // 1 while any demo fault is active
    ROW_SIZE
};

enum SensorFaultKind { SF_BIAS = 0, SF_DRIFT = 1, SF_STUCK = 2, SF_NOISE = 3 };
enum ComponentFaultKind {
    CF_PANEL_ETA = 0, CF_BATT_CAPACITY = 1, CF_BATT_RINT = 2, CF_RW_FRICTION = 3,
    CF_HEATER_STUCK = 4, CF_PAYLOAD_LATCHUP = 5, CF_FACE_ALPHA = 6
};

struct SensorFault {
    int id, channel, kind;
    double severity;   // multiples of the channel's sigma_ref (unused for stuck)
    double t_on, t_off;
    bool latched;      // stuck: value captured at onset
    double held;
};

struct ComponentFault {
    int id, kind, index;
    double value;
    double t_on, t_off;
};

struct Sim {
    Spacecraft sc;
    std::vector<SensorFault> sensor_faults;
    std::vector<ComponentFault> component_faults;
    satood::Rng fault_rng;
    int next_id = 1;
    std::vector<double> rows;
};

// Configuration that survives sat_reset().
double g_seed = 1.0;
double g_ltan_hours = 10.5;
double g_soc0 = 0.80;
std::unique_ptr<Sim> g_sim;

bool active(double t, double t_on, double t_off) { return t >= t_on && (t_off < 0.0 || t < t_off); }

// ADCS sensor channels are rewritten every 0.1 s frame; EPS and thermal sensor channels once per second.
bool fast_channel(int c) { return c >= CH_ADCS_GYRO_X && c <= CH_ADCS_RW3_CURRENT; }

void apply_sensor_faults(Sim& s, double t, bool slow_frame, MeasurementFrame& m) {
    for (SensorFault& f : s.sensor_faults) {
        if (!active(t, f.t_on, f.t_off)) {
            f.latched = false;
            continue;
        }
        if (!fast_channel(f.channel) && !slow_frame) continue;  // only when its sensor has just written it
        const double sigma = satood::kChannelMeta[f.channel].sigma_ref;
        double& y = m.value[f.channel];
        switch (f.kind) {
            case SF_BIAS: y += f.severity * sigma; break;
            case SF_DRIFT: y += f.severity * sigma * (t - f.t_on) / 600.0; break;
            case SF_STUCK:
                if (!f.latched) {
                    f.held = y;
                    f.latched = true;
                }
                y = f.held;
                break;
            case SF_NOISE: y += f.severity * sigma * s.fault_rng.normal(); break;
            default: break;
        }
    }
}

void apply_component_faults(Sim& s, double t, ComponentFaults& c) {
    c.reset();
    for (const ComponentFault& f : s.component_faults) {
        if (!active(t, f.t_on, f.t_off)) continue;
        switch (f.kind) {
            case CF_PANEL_ETA: if (f.index >= 0 && f.index < PANEL_COUNT) c.panel_eta_mult[f.index] = f.value; break;
            case CF_BATT_CAPACITY: c.batt_capacity_mult = f.value; break;
            case CF_BATT_RINT: c.batt_rint_mult = f.value; break;
            case CF_RW_FRICTION: if (f.index >= 0 && f.index < RW_COUNT) c.rw_friction_mult[f.index] = f.value; break;
            case CF_HEATER_STUCK: c.heater_stuck_on = f.value != 0.0; break;
            case CF_PAYLOAD_LATCHUP: c.payload_extra_current = f.value; break;
            case CF_FACE_ALPHA: if (f.index >= 0 && f.index < TH_FACE_COUNT) c.face_alpha_darkening[f.index] = f.value; break;
            default: break;
        }
    }
}

bool any_fault_active(const Sim& s, double t) {
    for (const SensorFault& f : s.sensor_faults) if (active(t, f.t_on, f.t_off)) return true;
    for (const ComponentFault& f : s.component_faults) if (active(t, f.t_on, f.t_off)) return true;
    return false;
}

void write_row(const Sim& s, double* row) {
    const Spacecraft& sc = s.sc;
    row[ROW_TIME] = sc.time();
    for (int c = 0; c < CH_COUNT; ++c) row[ROW_CHANNELS + c] = sc.telemetry.value[c];
    row[ROW_SOC_TRUE] = sc.eps.soc;
    const Quat q = Quat::from(sc.adcs_dyn.q_b_i);
    row[ROW_TRUE_ATT_ERR] = satood::quat_error_angle(q, Quat::from(sc.adcs_fsw.q_ref));
    row[ROW_EST_ATT_ERR] = satood::quat_error_angle(q, Quat::from(sc.adcs_fsw.q_est));
    row[ROW_ECLIPSE] = sc.env.eclipse;
    row[ROW_BETA] = sc.env.beta;
    for (int i = 0; i < 3; ++i) {
        row[ROW_R_ECI + i] = sc.env.r_eci[i];
        row[ROW_V_ECI + i] = sc.env.v_eci[i];
        row[ROW_SUN_ECI + i] = sc.env.sun_eci[i];
    }
    for (int i = 0; i < 4; ++i) row[ROW_Q_B_I + i] = sc.adcs_dyn.q_b_i[i];
    for (int i = 0; i < PANEL_COUNT; ++i) row[ROW_PANEL_POWER + i] = sc.eps.panel_power[i];
    for (int i = 0; i < LOAD_COUNT; ++i) row[ROW_LOAD_POWER + i] = sc.eps.load_power[i];
    for (int i = 0; i < TH_NODE_COUNT; ++i) row[ROW_TEMP_TRUE + i] = sc.thermal.temp[i] - 273.15;
    row[ROW_LOAD_SHED] = sc.eps.load_shed;
    row[ROW_POINTING] = sc.cmd.pointing;
    row[ROW_PAYLOAD_ENABLE] = sc.cmd.payload_enable;
    row[ROW_SAFE_ENTRIES] = sc.mode_manager.safe_entries;
    row[ROW_SAFE_REASON] = sc.mode_manager.safe_reason;
    row[ROW_BUFFER_MBIT] = sc.payload.buffer;
    row[ROW_DATA_GENERATED] = sc.payload.data_generated;
    row[ROW_DATA_DOWNLINKED] = sc.payload.data_downlinked;
    row[ROW_FAULT_ACTIVE] = any_fault_active(s, sc.time()) ? 1.0 : 0.0;
}

Sim& sim() {
    if (!g_sim) {
        g_sim.reset(new Sim());
        Sim& s = *g_sim;
        const unsigned long long seed = static_cast<unsigned long long>(g_seed);
        s.sc.set_seed(seed);
        s.sc.environment.ltan_hours = g_ltan_hours;
        s.sc.eps.p.soc0 = g_soc0;
        s.fault_rng.seed(seed, satood::Stream::Faults);
        Sim* raw = g_sim.get();
        s.sc.component_fault_hook = [raw](double t, ComponentFaults& c) { apply_component_faults(*raw, t, c); };
        s.sc.sensor_fault_hook = [raw](double t, bool slow, MeasurementFrame& m) {
            apply_sensor_faults(*raw, t, slow, m);
        };
        s.sc.init();
        s.rows.assign(ROW_SIZE, 0.0);
        write_row(s, s.rows.data());
    }
    return *g_sim;
}

}  // namespace

// ---- configuration (takes effect at the next sat_reset) ----
SAT_API void sat_configure(double seed, double ltan_hours, double soc0) {
    g_seed = std::max(0.0, std::floor(seed));
    g_ltan_hours = ltan_hours;
    g_soc0 = std::min(1.0, std::max(0.0, soc0));
}

// Start over at t = 0 with the current configuration; demo faults are cleared.
SAT_API void sat_reset() {
    g_sim.reset();
    sim();
}

// ---- stepping ----
// Advance `seconds` whole seconds. Rows for t0 + 1 ... t0 + seconds are available through sat_rows().
SAT_API int sat_step(int seconds) {
    Sim& s = sim();
    seconds = std::max(0, std::min(seconds, 100000));
    s.rows.assign(static_cast<size_t>(std::max(seconds, 1)) * ROW_SIZE, 0.0);
    for (int k = 0; k < seconds; ++k) {
        for (int f = 0; f < Spacecraft::kFramesPerSecond; ++f) s.sc.advance();
        write_row(s, s.rows.data() + static_cast<size_t>(k) * ROW_SIZE);
    }
    if (seconds == 0) write_row(s, s.rows.data());
    return seconds;
}

SAT_API double* sat_rows() { return sim().rows.data(); }
SAT_API int sat_row_size() { return ROW_SIZE; }
SAT_API double sat_time() { return sim().sc.time(); }

// Offset of a named field inside a row (-1 if unknown), so the page never hard-codes the layout.
SAT_API int sat_row_offset(const char* name) {
    struct Entry { const char* name; int offset; };
    static const Entry table[] = {
        {"time", ROW_TIME}, {"channels", ROW_CHANNELS}, {"soc_true", ROW_SOC_TRUE},
        {"true_att_err", ROW_TRUE_ATT_ERR}, {"est_att_err", ROW_EST_ATT_ERR}, {"eclipse", ROW_ECLIPSE},
        {"beta", ROW_BETA}, {"r_eci", ROW_R_ECI}, {"v_eci", ROW_V_ECI}, {"sun_eci", ROW_SUN_ECI},
        {"q_b_i", ROW_Q_B_I}, {"panel_power", ROW_PANEL_POWER}, {"load_power", ROW_LOAD_POWER},
        {"temp_true", ROW_TEMP_TRUE}, {"load_shed", ROW_LOAD_SHED}, {"pointing", ROW_POINTING},
        {"payload_enable", ROW_PAYLOAD_ENABLE}, {"safe_entries", ROW_SAFE_ENTRIES},
        {"safe_reason", ROW_SAFE_REASON}, {"buffer_mbit", ROW_BUFFER_MBIT},
        {"data_generated", ROW_DATA_GENERATED}, {"data_downlinked", ROW_DATA_DOWNLINKED},
        {"fault_active", ROW_FAULT_ACTIVE},
    };
    for (const Entry& e : table) if (std::strcmp(e.name, name) == 0) return e.offset;
    return -1;
}

// ---- channel metadata (configs/channels.yaml through the generated header) ----
SAT_API int sat_channel_count() { return CH_COUNT; }
SAT_API const char* sat_channel_name(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].name : ""; }
SAT_API const char* sat_channel_unit(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].unit : ""; }
SAT_API double sat_channel_sigma(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].sigma_ref : 0.0; }
SAT_API double sat_channel_lo(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].range_lo : 0.0; }
SAT_API double sat_channel_hi(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].range_hi : 0.0; }
SAT_API int sat_channel_kind(int c) { return c >= 0 && c < CH_COUNT ? satood::kChannelMeta[c].kind : -1; }

// ---- mission schedule (for drawing the timeline) ----
SAT_API int sat_window_count(int passes) {
    const Payload& p = sim().sc.payload;
    return passes ? p.pass_count : p.imaging_count;
}
SAT_API double sat_window_start(int passes, int i) {
    const Payload& p = sim().sc.payload;
    return passes ? p.pass_start[i] : p.imaging_start[i];
}
SAT_API double sat_window_end(int passes, int i) {
    const Payload& p = sim().sc.payload;
    return passes ? p.pass_end[i] : p.imaging_end[i];
}

// ---- geometry of the reference spacecraft (for the 3D scene) ----
// web/scene3d.js builds the body and the solar panels from these, i.e. from the model parameters themselves, so the
// drawing cannot drift from what is simulated (PR #74 review). Faces and panels come in interface order; the scene
// relies on that order, hence the asserts.
static_assert(PANEL_PX == 0 && PANEL_PY == 1 && PANEL_MY == 2 && PANEL_DEP == 3 && PANEL_COUNT == 4,
              "web/scene3d.js draws the panels in this order (the last one as two deployable wings)");
static_assert(TH_PX == 0 && TH_MX == 1 && TH_PY == 2 && TH_MY == 3 && TH_PZ == 4 && TH_MZ == 5 && TH_FACE_COUNT == 6,
              "web/scene3d.js derives the body box from the face areas in this order");
SAT_API int sat_panel_count() { return PANEL_COUNT; }
// Active cell area of a panel (m2).
SAT_API double sat_panel_area(int i) { return i >= 0 && i < PANEL_COUNT ? sim().sc.eps.p.panel_area[i] : 0.0; }
// Component `axis` (0..2) of a panel's outward cell normal, body frame.
SAT_API double sat_panel_normal(int i, int axis) {
    return i >= 0 && i < PANEL_COUNT && axis >= 0 && axis < 3 ? sim().sc.eps.p.panel_normal_b[i][axis] : 0.0;
}
SAT_API int sat_face_count() { return TH_FACE_COUNT; }
// Outer area of a body face (m2), faces +X, -X, +Y, -Y, +Z, -Z.
SAT_API double sat_face_area(int f) { return f >= 0 && f < TH_FACE_COUNT ? sim().sc.thermal.p.face_area[f] : 0.0; }

// ---- demo faults ----
// Sensor fault on a measured channel from t_on to t_off (t_off < 0: until removed). Returns its id, or -1.
SAT_API int sat_add_sensor_fault(int channel, int kind, double severity, double t_on, double t_off) {
    Sim& s = sim();
    if (channel < 0 || channel >= CH_COUNT || kind < SF_BIAS || kind > SF_NOISE) return -1;
    // Only channels the sensors write before the fault phase (P40 -> P50): payload and FSW channels are
    // written later in the frame and would overwrite the fault.
    if (satood::kChannelMeta[channel].kind != satood::KIND_SENSOR || channel >= CH_PL_STATE) return -1;
    s.sensor_faults.push_back({s.next_id, channel, kind, severity, t_on, t_off, false, 0.0});
    return s.next_id++;
}

// Component fault (ComponentFaults hook) from t_on to t_off. `index` selects the panel / wheel / face.
SAT_API int sat_add_component_fault(int kind, int index, double value, double t_on, double t_off) {
    Sim& s = sim();
    if (kind < CF_PANEL_ETA || kind > CF_FACE_ALPHA) return -1;
    // The coating hook is the fraction of the remaining absorptance that is lost (T21b): outside [0, 1] a face would
    // absorb more than all, or less than none, of the incident light. The dataset injector rejects such a severity;
    // the demo has a free severity box, so it clamps (NaN becomes 0).
    if (kind == CF_FACE_ALPHA) value = std::min(1.0, std::max(0.0, value));
    s.component_faults.push_back({s.next_id, kind, index, value, t_on, t_off});
    return s.next_id++;
}

SAT_API void sat_remove_fault(int id) {
    Sim& s = sim();
    auto& sf = s.sensor_faults;
    sf.erase(std::remove_if(sf.begin(), sf.end(), [id](const SensorFault& f) { return f.id == id; }), sf.end());
    auto& cf = s.component_faults;
    cf.erase(std::remove_if(cf.begin(), cf.end(), [id](const ComponentFault& f) { return f.id == id; }), cf.end());
}

SAT_API void sat_clear_faults() {
    Sim& s = sim();
    s.sensor_faults.clear();
    s.component_faults.clear();
}
