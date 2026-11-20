/********************************* TRICK HEADER *******************************
PURPOSE: (Channel metadata. GENERATED FILE - do not edit. Source: configs/channels.yaml, configs/faults.yaml via make codegen)
ICG: (No)
*******************************************************************************/
#ifndef SATOOD_CHANNELS_META_GEN_HH
#define SATOOD_CHANNELS_META_GEN_HH

#include "telemetry/include/channels_gen.hh"

namespace satood {

enum ChannelKind { KIND_SENSOR = 0, KIND_STATE = 1, KIND_CMD = 2, KIND_FLAG = 3 };

struct ChannelMeta {
    const char* name;
    const char* unit;
    int kind;
    double range_lo;
    double range_hi;
    double sigma_ref;
    double scale_ref;  // calibration point of the scale fault family (configs/faults.yaml)
};

inline constexpr ChannelMeta kChannelMeta[CH_COUNT] = {
    {"adcs.gyro_x", "rad/s", 0, -0.1, 0.1, 0.0002, 0.0},
    {"adcs.gyro_y", "rad/s", 0, -0.1, 0.1, 0.0002, 0.0},
    {"adcs.gyro_z", "rad/s", 0, -0.1, 0.1, 0.0002, 0.0},
    {"adcs.mag_x", "T", 0, -6e-05, 6e-05, 2e-07, 0.0},
    {"adcs.mag_y", "T", 0, -6e-05, 6e-05, 2e-07, 0.0},
    {"adcs.mag_z", "T", 0, -6e-05, 6e-05, 2e-07, 0.0},
    {"adcs.sun_x", "1", 0, -1.0, 1.0, 0.005, 0.0},
    {"adcs.sun_y", "1", 0, -1.0, 1.0, 0.005, 0.0},
    {"adcs.sun_z", "1", 0, -1.0, 1.0, 0.005, 0.0},
    {"adcs.sun_valid", "1", 3, 0.0, 1.0, 0.0, 0.0},
    {"adcs.rw1_speed", "rad/s", 0, -640.0, 640.0, 0.5, 0.0},
    {"adcs.rw2_speed", "rad/s", 0, -640.0, 640.0, 0.5, 0.0},
    {"adcs.rw3_speed", "rad/s", 0, -640.0, 640.0, 0.5, 0.0},
    {"adcs.rw1_current", "A", 0, 0.0, 0.4, 0.005, 0.0},
    {"adcs.rw2_current", "A", 0, 0.0, 0.4, 0.005, 0.0},
    {"adcs.rw3_current", "A", 0, 0.0, 0.4, 0.005, 0.0},
    {"adcs.mtq_x_cmd", "A*m2", 2, -0.2, 0.2, 0.0, 0.0},
    {"adcs.mtq_y_cmd", "A*m2", 2, -0.2, 0.2, 0.0, 0.0},
    {"adcs.mtq_z_cmd", "A*m2", 2, -0.2, 0.2, 0.0, 0.0},
    {"adcs.att_err", "rad", 1, 0.0, 3.1416, 0.0, 0.0},
    {"eps.sa_px_current", "A", 0, 0.0, 3.0, 0.005, 0.0},
    {"eps.sa_py_current", "A", 0, 0.0, 1.5, 0.005, 0.0},
    {"eps.sa_my_current", "A", 0, 0.0, 1.5, 0.005, 0.0},
    {"eps.sa_dep_current", "A", 0, 0.0, 2.2, 0.008, 0.0},
    {"eps.bus_voltage", "V", 0, 6.4, 8.5, 0.01, 0.0},
    {"eps.batt_voltage", "V", 0, 6.4, 8.5, 0.01, 0.0},
    {"eps.batt_current", "A", 0, -2.0, 2.6, 0.01, 0.0},
    {"eps.batt_soc_est", "1", 1, 0.3, 1.0, 0.002, 0.0},
    {"eps.load_current", "A", 0, 0.2, 2.0, 0.008, 0.0},
    {"eps.obc_current", "A", 0, 0.05, 0.2, 0.002, 0.0},
    {"eps.adcs_current", "A", 0, 0.05, 1.0, 0.005, 0.0},
    {"eps.heater_current", "A", 0, 0.0, 0.6, 0.003, 0.0},
    {"eps.payload_current", "A", 0, 0.0, 0.9, 0.005, 0.0},
    {"eps.comms_current", "A", 0, 0.0, 0.7, 0.005, 0.0},
    {"th.t_px", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_mx", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_py", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_my", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_pz", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_mz", "degC", 0, -40.0, 80.0, 0.2, 25.0},
    {"th.t_batt", "degC", 0, 0.0, 40.0, 0.1, 25.0},
    {"th.t_obc", "degC", 0, -10.0, 50.0, 0.1, 25.0},
    {"th.t_payload", "degC", 0, -10.0, 45.0, 0.1, 25.0},
    {"th.t_rw", "degC", 0, -10.0, 50.0, 0.1, 25.0},
    {"th.heater_on", "1", 3, 0.0, 1.0, 0.0, 0.0},
    {"pl.state", "1", 3, 0.0, 2.0, 0.0, 0.0},
    {"pl.detector_temp", "degC", 0, -10.0, 40.0, 0.1, 25.0},
    {"pl.buffer_fill", "1", 1, 0.0, 1.0, 0.0, 0.0},
    {"fsw.mode", "1", 3, 0.0, 2.0, 0.0, 0.0},
    {"com.tx_on", "1", 3, 0.0, 1.0, 0.0, 0.0},
};

enum FaultLayer { LAYER_NONE = 0, LAYER_SENSOR = 1, LAYER_COMPONENT = 2 };

// Component families list their targets: target_first ... target_first + target_count - 1 (ComponentId).
// Sensor families take any sensor channel: target_first = -1.
struct FaultFamilyMeta {
    const char* name;
    int layer;
    int target_first;
    int target_count;
};

inline constexpr FaultFamilyMeta kFaultFamilyMeta[FF_COUNT] = {
    {"none", LAYER_NONE, -1, 0},
    {"bias", LAYER_SENSOR, -1, 0},
    {"drift", LAYER_SENSOR, -1, 0},
    {"stuck", LAYER_SENSOR, -1, 0},
    {"noise", LAYER_SENSOR, -1, 0},
    {"scale", LAYER_SENSOR, -1, 0},
    {"intermittent", LAYER_SENSOR, -1, 0},
    {"solar_degradation", LAYER_COMPONENT, 100, 4},
    {"battery_fade", LAYER_COMPONENT, 104, 1},
    {"rw_friction", LAYER_COMPONENT, 105, 3},
    {"heater_stuck_on", LAYER_COMPONENT, 108, 1},
    {"payload_latchup", LAYER_COMPONENT, 109, 1},
    {"coating_degradation", LAYER_COMPONENT, 110, 6},
};

// kComponentName[id - kComponentFirst]. (The enum itself has no CT_FIRST: two enumerators with the same
// value would be ambiguous in Trick's enum tables.)
inline constexpr int kComponentFirst = 100;
inline constexpr const char* kComponentName[CT_END - kComponentFirst] = {
    "panel_px",
    "panel_py",
    "panel_my",
    "panel_dep",
    "battery",
    "rw1",
    "rw2",
    "rw3",
    "batt_heater",
    "payload",
    "face_px",
    "face_mx",
    "face_py",
    "face_my",
    "face_pz",
    "face_mz",
};

}  // namespace satood

#endif
