// T02: interface contracts are neutral by default and index enums match the channel order.
#include <gtest/gtest.h>

#include "common/include/interfaces.hh"

TEST(Interfaces, ComponentFaultsDefaultIsNeutral) {  // basis of FI-07
    ComponentFaults f;
    EXPECT_TRUE(f.is_neutral());
    f.panel_eta_mult[PANEL_DEP] = 0.5;
    f.heater_stuck_on = 1;
    EXPECT_FALSE(f.is_neutral());
    f.reset();
    EXPECT_TRUE(f.is_neutral());
}

TEST(Interfaces, EveryHookBreaksNeutrality) {
    auto changed = [](auto mutate) {
        ComponentFaults f;
        mutate(f);
        return !f.is_neutral();
    };
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.panel_eta_mult[PANEL_PX] = 0.9; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.batt_capacity_mult = 0.8; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.batt_rint_mult = 1.5; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.rw_friction_mult[RW_3] = 4.0; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.heater_stuck_on = 1; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.payload_extra_current = 0.5; }));
    EXPECT_TRUE(changed([](ComponentFaults& f) { f.face_alpha_darkening[TH_MZ] = 0.2; }));
}

TEST(Interfaces, DefaultsAreNominal) {
    PowerDemand d;
    EXPECT_EQ(d.total(), 0.0);
    MeasurementFrame m;
    for (double v : m.value) EXPECT_EQ(v, 0.0);
    ModeCommand c;
    EXPECT_EQ(c.mode, MODE_NOMINAL_SUN);
    EXPECT_LT(c.heater_on_temp, c.heater_off_temp);  // thermostat hysteresis
    AttitudeState a;
    EXPECT_EQ(a.q_b_i[0], 1.0);
    // T18 additions: neutral defaults (every load powered, no imaging window known).
    PowerState power;
    for (int enabled : power.load_enabled) EXPECT_EQ(enabled, 1);
    PayloadRequest request;
    EXPECT_EQ(request.imaging_window, 0);
    EXPECT_LT(request.time_to_imaging, 0.0);
}

TEST(Interfaces, IndexEnumsFollowChannelOrder) {
    // A model writes channel (first + index); these offsets must stay in lock-step with channels.yaml.
    EXPECT_EQ(CH_TH_T_PX + TH_PX, CH_TH_T_PX);
    EXPECT_EQ(CH_TH_T_PX + TH_MZ, CH_TH_T_MZ);
    EXPECT_EQ(CH_TH_T_PX + TH_BATT, CH_TH_T_BATT);
    EXPECT_EQ(CH_TH_T_PX + TH_RW, CH_TH_T_RW);
    EXPECT_EQ(CH_TH_T_PX + TH_NODE_COUNT, CH_TH_HEATER_ON);
    EXPECT_EQ(CH_EPS_SA_PX_CURRENT + PANEL_DEP, CH_EPS_SA_DEP_CURRENT);
    EXPECT_EQ(CH_ADCS_RW1_SPEED + RW_3, CH_ADCS_RW3_SPEED);
    EXPECT_EQ(CH_ADCS_RW1_CURRENT + RW_3, CH_ADCS_RW3_CURRENT);
    EXPECT_EQ(CH_EPS_OBC_CURRENT + LOAD_COMMS, CH_EPS_COMMS_CURRENT);
}

TEST(Interfaces, PanelPowerDefaultsAndPanelToFaceMapping) {  // review #50 point 1
    PowerState p;
    for (double w : p.panel_power) EXPECT_EQ(w, 0.0);
    EXPECT_EQ(panel_thermal_node(PANEL_PX), TH_PX);
    EXPECT_EQ(panel_thermal_node(PANEL_PY), TH_PY);
    EXPECT_EQ(panel_thermal_node(PANEL_MY), TH_MY);
    EXPECT_EQ(panel_thermal_node(PANEL_DEP), TH_PZ);  // deployable string on the +Z face
    for (int k = 0; k < PANEL_COUNT; ++k) EXPECT_LT(panel_thermal_node(k), TH_FACE_COUNT);  // always a face
}
