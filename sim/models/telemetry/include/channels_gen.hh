/********************************* TRICK HEADER *******************************
PURPOSE: (Telemetry channel ids and fault families. GENERATED FILE - do not edit. Source: configs/channels.yaml, configs/faults.yaml via make codegen)
*******************************************************************************/
#ifndef SATOOD_CHANNELS_GEN_HH
#define SATOOD_CHANNELS_GEN_HH

enum ChannelId {
    CH_ADCS_GYRO_X = 0,
    CH_ADCS_GYRO_Y = 1,
    CH_ADCS_GYRO_Z = 2,
    CH_ADCS_MAG_X = 3,
    CH_ADCS_MAG_Y = 4,
    CH_ADCS_MAG_Z = 5,
    CH_ADCS_SUN_X = 6,
    CH_ADCS_SUN_Y = 7,
    CH_ADCS_SUN_Z = 8,
    CH_ADCS_SUN_VALID = 9,
    CH_ADCS_RW1_SPEED = 10,
    CH_ADCS_RW2_SPEED = 11,
    CH_ADCS_RW3_SPEED = 12,
    CH_ADCS_RW1_CURRENT = 13,
    CH_ADCS_RW2_CURRENT = 14,
    CH_ADCS_RW3_CURRENT = 15,
    CH_ADCS_MTQ_X_CMD = 16,
    CH_ADCS_MTQ_Y_CMD = 17,
    CH_ADCS_MTQ_Z_CMD = 18,
    CH_ADCS_ATT_ERR = 19,
    CH_EPS_SA_PX_CURRENT = 20,
    CH_EPS_SA_PY_CURRENT = 21,
    CH_EPS_SA_MY_CURRENT = 22,
    CH_EPS_SA_DEP_CURRENT = 23,
    CH_EPS_BUS_VOLTAGE = 24,
    CH_EPS_BATT_VOLTAGE = 25,
    CH_EPS_BATT_CURRENT = 26,
    CH_EPS_BATT_SOC_EST = 27,
    CH_EPS_LOAD_CURRENT = 28,
    CH_EPS_OBC_CURRENT = 29,
    CH_EPS_ADCS_CURRENT = 30,
    CH_EPS_HEATER_CURRENT = 31,
    CH_EPS_PAYLOAD_CURRENT = 32,
    CH_EPS_COMMS_CURRENT = 33,
    CH_TH_T_PX = 34,
    CH_TH_T_MX = 35,
    CH_TH_T_PY = 36,
    CH_TH_T_MY = 37,
    CH_TH_T_PZ = 38,
    CH_TH_T_MZ = 39,
    CH_TH_T_BATT = 40,
    CH_TH_T_OBC = 41,
    CH_TH_T_PAYLOAD = 42,
    CH_TH_T_RW = 43,
    CH_TH_HEATER_ON = 44,
    CH_PL_STATE = 45,
    CH_PL_DETECTOR_TEMP = 46,
    CH_PL_BUFFER_FILL = 47,
    CH_FSW_MODE = 48,
    CH_COM_TX_ON = 49,
    CH_COUNT = 50
};

enum FaultFamily {
    FF_NONE = 0,
    FF_BIAS = 1,
    FF_DRIFT = 2,
    FF_STUCK = 3,
    FF_NOISE = 4,
    FF_SCALE = 5,
    FF_INTERMITTENT = 6,
    FF_SOLAR_DEGRADATION = 7,
    FF_BATTERY_FADE = 8,
    FF_RW_FRICTION = 9,
    FF_HEATER_STUCK_ON = 10,
    FF_PAYLOAD_LATCHUP = 11,
    FF_COATING_DEGRADATION = 12,
    FF_COUNT = 13
};

// Targets of the component-layer fault families. Sensor-layer families target a ChannelId (0 ... CH_COUNT - 1),
// so a fault_target label identifies its target on its own: below 100 a channel, from 100 a component.
enum ComponentId {
    CT_PANEL_PX = 100,
    CT_PANEL_PY = 101,
    CT_PANEL_MY = 102,
    CT_PANEL_DEP = 103,
    CT_BATTERY = 104,
    CT_RW1 = 105,
    CT_RW2 = 106,
    CT_RW3 = 107,
    CT_BATT_HEATER = 108,
    CT_PAYLOAD = 109,
    CT_FACE_PX = 110,
    CT_FACE_MX = 111,
    CT_FACE_PY = 112,
    CT_FACE_MY = 113,
    CT_FACE_PZ = 114,
    CT_FACE_MZ = 115,
    CT_END = 116
};

#endif
