// EPS model tests (T15). Interface PR: parameter sanity + skeleton of the model tests (planning/prompts/T15.md).
#include <gtest/gtest.h>

#include <cmath>

#include "eps/include/Eps.hh"

namespace {
constexpr const char* kModelPr = "T15 model PR";
}

TEST(EpsParams, PanelNormalsAreUnitAndAreasPositive) {
    const EpsParams p;
    for (int i = 0; i < PANEL_COUNT; ++i) {
        const double* n = p.panel_normal_b[i];
        EXPECT_NEAR(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1.0, 1e-12) << i;
        EXPECT_GT(p.panel_area[i], 0.0) << i;
    }
}

TEST(EpsParams, OcvTableIsStrictlyMonotonicWithinCellLimits) {
    const EpsParams p;
    EXPECT_GE(p.ocv_table[0], 3.0);
    EXPECT_LE(p.ocv_table[EPS_OCV_POINTS - 1], p.cell_v_charge_max + 1e-12);
    for (int i = 1; i < EPS_OCV_POINTS; ++i) EXPECT_GT(p.ocv_table[i], p.ocv_table[i - 1]) << i;
}

TEST(EpsParams, HeatTableTargetsValidThermalNodes) {
    const EpsParams p;
    for (int node : p.load_heat_node) EXPECT_TRUE(node >= 0 && node < TH_NODE_COUNT);
    EXPECT_TRUE(p.mppt_heat_node >= 0 && p.mppt_heat_node < TH_NODE_COUNT);
    EXPECT_TRUE(p.batt_heat_node >= 0 && p.batt_heat_node < TH_NODE_COUNT);
}

TEST(EpsBattery, OcvInterpolatesAndClamps) {
    const Eps eps;
    EXPECT_DOUBLE_EQ(eps.cell_ocv(0.0), eps.p.ocv_table[0]);
    EXPECT_DOUBLE_EQ(eps.cell_ocv(1.0), eps.p.ocv_table[EPS_OCV_POINTS - 1]);
    EXPECT_DOUBLE_EQ(eps.cell_ocv(-0.5), eps.p.ocv_table[0]);
    EXPECT_NEAR(eps.cell_ocv(0.55), 0.5 * (eps.p.ocv_table[5] + eps.p.ocv_table[6]), 1e-12);
}

TEST(EpsBattery, ColdRaisesInternalResistance) {
    const Eps eps;
    EXPECT_DOUBLE_EQ(eps.cell_r_int(eps.p.r_int_t_ref), eps.p.cell_r_int_ref);
    EXPECT_GT(eps.cell_r_int(273.15), eps.cell_r_int(298.15));
}

// --- model tests, filled in by the model PR ---
TEST(Eps, PanelPowerZeroInEclipseAndHandComputedWhenNormal) { GTEST_SKIP() << kModelPr; }
TEST(Eps, Sim07OrbitEnergyBalanceWithinOnePercent) { GTEST_SKIP() << kModelPr; }
TEST(Eps, EveryStepPanelPowerEqualsHeatPlusStoredEnergy) { GTEST_SKIP() << kModelPr; }
TEST(Eps, SocStaysInUnitIntervalAndChargeCurrentTapersWhenFull) { GTEST_SKIP() << kModelPr; }
TEST(Eps, ColdBatteryDropsMoreVoltageUnderSameLoad) { GTEST_SKIP() << kModelPr; }
TEST(Eps, DefaultFaultsAreBitIdenticalToNoHooks) { GTEST_SKIP() << kModelPr; }
TEST(Eps, HookSignaturesPanelHalfAndCapacityFade) { GTEST_SKIP() << kModelPr; }
TEST(Eps, CoulombCounterIntegratesMeasuredCurrent) { GTEST_SKIP() << kModelPr; }
