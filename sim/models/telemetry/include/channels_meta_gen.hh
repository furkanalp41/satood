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
};

inline constexpr ChannelMeta kChannelMeta[CH_COUNT] = {
    {"adcs.gyro_x", "rad/s", 0, -0.05, 0.05, 0.0002},
    {"adcs.gyro_y", "rad/s", 0, -0.05, 0.05, 0.0002},
    {"adcs.gyro_z", "rad/s", 0, -0.05, 0.05, 0.0002},
    {"adcs.mag_x", "T", 0, -6e-05, 6e-05, 2e-07},
    {"adcs.mag_y", "T", 0, -6e-05, 6e-05, 2e-07},
    {"adcs.mag_z", "T", 0, -6e-05, 6e-05, 2e-07},
    {"adcs.sun_x", "1", 0, -1.0, 1.0, 0.005},
    {"adcs.sun_y", "1", 0, -1.0, 1.0, 0.005},
    {"adcs.sun_z", "1", 0, -1.0, 1.0, 0.005},
    {"adcs.sun_valid", "1", 3, 0.0, 1.0, 0.0},
    {"adcs.rw1_speed", "rad/s", 0, -630.0, 630.0, 0.5},
    {"adcs.rw2_speed", "rad/s", 0, -630.0, 630.0, 0.5},
    {"adcs.rw3_speed", "rad/s", 0, -630.0, 630.0, 0.5},
    {"adcs.rw1_current", "A", 0, 0.0, 0.4, 0.005},
    {"adcs.rw2_current", "A", 0, 0.0, 0.4, 0.005},
    {"adcs.rw3_current", "A", 0, 0.0, 0.4, 0.005},
    {"adcs.mtq_x_cmd", "A*m2", 2, -0.2, 0.2, 0.0},
    {"adcs.mtq_y_cmd", "A*m2", 2, -0.2, 0.2, 0.0},
    {"adcs.mtq_z_cmd", "A*m2", 2, -0.2, 0.2, 0.0},
    {"adcs.att_err", "rad", 1, 0.0, 3.1416, 0.0},
    {"eps.sa_px_current", "A", 0, 0.0, 3.0, 0.005},
    {"eps.sa_py_current", "A", 0, 0.0, 1.5, 0.005},
    {"eps.sa_my_current", "A", 0, 0.0, 1.5, 0.005},
    {"eps.sa_dep_current", "A", 0, 0.0, 2.2, 0.008},
    {"eps.bus_voltage", "V", 0, 6.4, 8.4, 0.01},
    {"eps.batt_voltage", "V", 0, 6.4, 8.4, 0.01},
    {"eps.batt_current", "A", 0, -2.0, 2.6, 0.01},
    {"eps.batt_soc_est", "1", 1, 0.3, 1.0, 0.002},
    {"eps.load_current", "A", 0, 0.2, 2.0, 0.008},
    {"eps.obc_current", "A", 0, 0.05, 0.2, 0.002},
    {"eps.adcs_current", "A", 0, 0.05, 1.0, 0.005},
    {"eps.heater_current", "A", 0, 0.0, 0.6, 0.003},
    {"eps.payload_current", "A", 0, 0.0, 0.9, 0.005},
    {"eps.comms_current", "A", 0, 0.0, 0.7, 0.005},
    {"th.t_px", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_mx", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_py", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_my", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_pz", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_mz", "degC", 0, -40.0, 80.0, 0.2},
    {"th.t_batt", "degC", 0, 0.0, 40.0, 0.1},
    {"th.t_obc", "degC", 0, -10.0, 50.0, 0.1},
    {"th.t_payload", "degC", 0, -10.0, 45.0, 0.1},
    {"th.t_rw", "degC", 0, -10.0, 50.0, 0.1},
    {"th.heater_on", "1", 3, 0.0, 1.0, 0.0},
    {"pl.state", "1", 3, 0.0, 2.0, 0.0},
    {"pl.detector_temp", "degC", 0, -10.0, 40.0, 0.1},
    {"pl.buffer_fill", "1", 1, 0.0, 1.0, 0.0},
    {"fsw.mode", "1", 3, 0.0, 2.0, 0.0},
    {"com.tx_on", "1", 3, 0.0, 1.0, 0.0},
};

}  // namespace satood

#endif
