// EPS model tests (T15): hand-computed panel power, SIM-07 energy balance, per-step energy bookkeeping,
// battery limits, temperature dependence, FI-07 neutrality, fault-hook signatures, coulomb counter.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "common/include/vec.hh"
#include "eps/include/Eps.hh"

namespace {

// One EPS with stand-in inputs (ADCS / thermal / environment outputs are imitated, not modelled).
struct Rig {
    Eps eps;
    EnvironmentOut env;
    AttitudeState att;
    ThermalState thermal;
    ComponentFaults faults;
    PowerDemand demand;
    PowerState out;
    MeasurementFrame meas;

    explicit Rig(double soc0 = 0.6, const satood::Vec3& sun = {0, 0, 1}) {
        eps.p.soc0 = soc0;
        set_sun(sun);
        for (double& t : thermal.temp) t = eps.p.cell_t_ref;
        thermal.temp[TH_BATT] = eps.p.r_t_ref;
        eps.init(env, att, thermal, demand, out);
    }
    void set_sun(const satood::Vec3& s) {
        att.sun_b[0] = s.x;
        att.sun_b[1] = s.y;
        att.sun_b[2] = s.z;
    }
    void loads(double adcs, double heater, double payload, double comms) {
        demand.power[LOAD_ADCS] = adcs;
        demand.power[LOAD_HEATER] = heater;
        demand.power[LOAD_PAYLOAD] = payload;
        demand.power[LOAD_COMMS] = comms;
    }
    void step(double dt = 1.0) { eps.step(dt, env, att, thermal, faults, demand, out); }
};

double sum(const double* a, int n) {
    double s = 0.0;
    for (int i = 0; i < n; ++i) s += a[i];
    return s;
}

// Sun-pointing orbit: 95 min, the last 35 min in umbra (cylindrical shadow, ~ beta 17 deg at 500 km).
constexpr double kOrbit = 5700.0;
constexpr double kEclipseStart = 3600.0;
bool in_eclipse(double t) { return std::fmod(t, kOrbit) >= kEclipseStart; }

}  // namespace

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

TEST(EpsBattery, OcvInterpolatesClampsAndIntegrates) {
    const Eps eps;
    EXPECT_DOUBLE_EQ(eps.cell_ocv(0.0), eps.p.ocv_table[0]);
    EXPECT_DOUBLE_EQ(eps.cell_ocv(1.0), eps.p.ocv_table[EPS_OCV_POINTS - 1]);
    EXPECT_DOUBLE_EQ(eps.cell_ocv(-0.5), eps.p.ocv_table[0]);
    EXPECT_NEAR(eps.cell_ocv(0.55), 0.5 * (eps.p.ocv_table[5] + eps.p.ocv_table[6]), 1e-12);
    // Integral against a fine midpoint sum, and its derivative is the OCV.
    double mid = 0.0;
    const int n = 200000;
    for (int k = 0; k < n; ++k) mid += eps.cell_ocv((k + 0.5) * 0.73 / n) * 0.73 / n;
    EXPECT_NEAR(eps.cell_ocv_integral(0.73), mid, 1e-9);
    const double derivative = (eps.cell_ocv_integral(0.4301) - eps.cell_ocv_integral(0.4299)) / 2e-4;
    EXPECT_NEAR(derivative, eps.cell_ocv(0.43), 1e-9);
}

TEST(EpsBattery, ColdRaisesResistances) {
    const Eps eps;
    EXPECT_DOUBLE_EQ(eps.cell_r0(eps.p.r_t_ref), eps.p.cell_r0_ref);
    EXPECT_DOUBLE_EQ(eps.cell_rct(eps.p.r_t_ref), eps.p.cell_rct_ref);
    EXPECT_GT(eps.cell_r0(273.15), eps.cell_r0(298.15));
    // Charge transfer is far more temperature sensitive than the ohmic part.
    EXPECT_GT(eps.cell_rct(253.15) / eps.cell_rct(298.15), eps.cell_r0(253.15) / eps.cell_r0(298.15));
}

TEST(Eps, PanelPowerZeroInEclipseAndHandComputedWhenNormal) {
    Rig rig(0.5, {1, 0, 0});  // Sun on +X, cells at the reference temperature
    rig.step();
    const EpsParams& p = rig.eps.p;
    const double expected = p.cell_eta0 * p.panel_area[PANEL_PX] * rig.env.solar_flux;  // 0.295*0.0181*1361
    EXPECT_NEAR(rig.out.panel_power[PANEL_PX], expected, 1e-12);
    EXPECT_NEAR(expected, 7.267, 1e-3);
    EXPECT_EQ(rig.out.panel_power[PANEL_PY], 0.0);
    EXPECT_EQ(rig.out.panel_power[PANEL_MY], 0.0);
    EXPECT_EQ(rig.out.panel_power[PANEL_DEP], 0.0);
    EXPECT_NEAR(rig.eps.panel_current[PANEL_PX], p.mppt_eta * expected / rig.out.bus_voltage, 1e-12);

    // 60 degrees off-normal: cosine law; a hotter cell loses 0.23 %/K.
    rig.set_sun({0.5, std::sqrt(0.75), 0});
    rig.thermal.temp[TH_PX] = p.cell_t_ref + 40.0;
    rig.step();
    EXPECT_NEAR(rig.out.panel_power[PANEL_PX], expected * 0.5 * (1.0 + p.cell_eta_temp_coeff * 40.0), 1e-12);

    rig.env.eclipse = 1.0;
    rig.step();
    for (int i = 0; i < PANEL_COUNT; ++i) EXPECT_EQ(rig.out.panel_power[i], 0.0) << i;
    for (int i = 0; i < PANEL_COUNT; ++i) EXPECT_EQ(rig.eps.panel_current[i], 0.0) << i;
}

TEST(Eps, Sim07OrbitEnergyBalanceWithinOnePercent) {
    Rig rig(0.6);
    rig.loads(1.5, 0.0, 3.0, 0.0);
    const double e0 = rig.eps.stored_energy();
    double in = 0.0, load = 0.0, loss = 0.0, throughput = 0.0;
    for (int k = 1; k <= static_cast<int>(kOrbit); ++k) {
        rig.env.eclipse = in_eclipse(k) ? 1.0 : 0.0;
        rig.step();
        in += rig.eps.p.mppt_eta * rig.eps.p_extracted;
        load += rig.eps.p_load;
        loss += rig.eps.p_batt_loss;
        throughput += std::abs(rig.eps.p_batt_terminal);
    }
    const double d_e = rig.eps.stored_energy() - e0;
    const double err = in - load - d_e - loss;  // J (dt = 1 s)
    EXPECT_LT(std::abs(err) / throughput, 0.01) << "error " << err << " J of " << throughput << " J";
    EXPECT_LT(std::abs(err) / throughput, 1e-3);  // in practice ZOH error is far below the 1 % requirement
    EXPECT_EQ(rig.eps.load_shed, SHED_NONE);
}

TEST(Eps, EveryStepPanelPowerEqualsHeatPlusStoredEnergy) {
    Rig rig(0.93);
    rig.loads(2.0, 1.0, 3.0, 4.0);
    for (int k = 1; k <= 4000; ++k) {
        const double a = 0.002 * k;  // tumbling sun direction, eclipses, curtailment near full charge
        rig.set_sun({std::cos(a) * std::sin(0.7 * a), std::sin(a) * std::sin(0.7 * a), std::cos(0.7 * a)});
        rig.env.eclipse = in_eclipse(k) ? 1.0 : 0.0;
        rig.step();
        const double panels = sum(rig.out.panel_power, PANEL_COUNT);
        const double heat = sum(rig.out.heat_to_node, TH_NODE_COUNT);
        ASSERT_NEAR(panels, heat + rig.eps.p_batt_stored, 1e-9) << "t = " << k;
        ASSERT_LE(panels, rig.eps.p_available + 1e-12);
    }
}

TEST(Eps, SocStaysInUnitIntervalAndChargeCurrentTapersWhenFull) {
    Rig rig(0.95);  // full sun on the deployable string, light load
    double first = 0.0, max_current = 0.0;
    for (int k = 1; k <= 4000; ++k) {
        rig.step();
        if (k == 1) first = rig.eps.batt_current;
        max_current = std::max(max_current, rig.eps.batt_current);
        ASSERT_LE(rig.eps.soc, 1.0);
        ASSERT_LE(rig.out.bus_voltage, rig.eps.p.cells_series * rig.eps.p.cell_v_charge_max + 1e-9);
    }
    EXPECT_LE(max_current, rig.eps.p.charge_current_max + 1e-12);
    EXPECT_GT(first, 0.5);
    EXPECT_LT(rig.eps.batt_current, 0.2 * first);           // CV phase: current tapers
    EXPECT_LT(rig.eps.p_extracted, rig.eps.p_available);    // surplus is left on the panels (curtailment)

    // Heavy load in eclipse from low charge: SoC never goes below 0, loads are shed.
    Rig low(0.22);
    low.env.eclipse = 1.0;
    low.loads(2.0, 4.0, 5.0, 4.0);
    for (int k = 1; k <= 20000; ++k) {
        low.step();
        ASSERT_GE(low.eps.soc, 0.0);
    }
    EXPECT_NE(low.eps.load_shed, SHED_NONE);
    EXPECT_EQ(low.eps.load_power[LOAD_PAYLOAD], 0.0);
}

TEST(Eps, ColdBatteryDropsMoreVoltageUnderSameLoad) {
    Rig warm(0.6), cold(0.6);
    cold.thermal.temp[TH_BATT] = 263.15;
    for (Rig* r : {&warm, &cold}) {
        r->env.eclipse = 1.0;
        r->loads(2.0, 0.0, 5.0, 4.0);
        for (int k = 0; k < 120; ++k) r->step();
    }
    const double ocv = warm.eps.p.cells_series * warm.eps.cell_ocv(warm.eps.soc);
    EXPECT_GT(ocv - warm.out.bus_voltage, 0.0);
    EXPECT_GT((ocv - cold.out.bus_voltage) / (ocv - warm.out.bus_voltage), 2.0);
}

TEST(Eps, DefaultFaultsAreBitIdenticalToNoHooks) {
    Rig rig(0.6, {0.3, 0.4, std::sqrt(0.75)});
    rig.thermal.temp[TH_PY] = 320.0;
    rig.loads(1.5, 0.5, 3.0, 0.0);
    rig.step();
    // Hook-free formulas, bit for bit (multiplying by an exact 1.0 changes nothing).
    const EpsParams& p = rig.eps.p;
    const double cos_py = 0.4;
    const double eta_py = p.cell_eta0 * (1.0 + p.cell_eta_temp_coeff * (320.0 - p.cell_t_ref));
    const double scale = rig.eps.p_extracted / rig.eps.p_available;
    const double hook_free = eta_py * p.panel_area[PANEL_PY] * rig.env.solar_flux * cos_py * 1.0 * scale;
    EXPECT_EQ(rig.out.panel_power[PANEL_PY], hook_free);
    EXPECT_EQ(rig.eps.pack_r0, 1.0 * rig.eps.cell_r0(p.r_t_ref));
    EXPECT_EQ(rig.eps.pack_capacity, 2.0 * p.cell_capacity);

    // A faults object that was perturbed and reset is indistinguishable from a default one.
    Rig a(0.6), b(0.6);
    b.faults.panel_eta_mult[PANEL_DEP] = 0.3;
    b.faults.batt_rint_mult = 2.0;
    b.faults.reset();
    for (Rig* r : {&a, &b}) r->loads(1.5, 0.5, 3.0, 0.0);
    for (int k = 1; k <= 3000; ++k) {
        a.env.eclipse = b.env.eclipse = in_eclipse(k) ? 1.0 : 0.0;
        a.step();
        b.step();
        a.eps.measure(a.meas);
        b.eps.measure(b.meas);
        ASSERT_EQ(a.out.bus_voltage, b.out.bus_voltage);
        ASSERT_EQ(a.eps.soc, b.eps.soc);
        for (int c = 0; c < CH_COUNT; ++c) ASSERT_EQ(a.meas.value[c], b.meas.value[c]);
    }
}

TEST(Eps, HookSignaturesPanelHalfAndCapacityFade) {
    Rig ok(0.5, {1, 0, 0}), bad(0.5, {1, 0, 0});
    bad.faults.panel_eta_mult[PANEL_PX] = 0.5;
    ok.step();
    bad.step();
    EXPECT_NEAR(bad.out.panel_power[PANEL_PX] / ok.out.panel_power[PANEL_PX], 0.5, 1e-12);
    // Current is referred to the bus voltage, which drops ~30 mV with the smaller charge current: half
    // within 1 %.
    EXPECT_NEAR(bad.eps.panel_current[PANEL_PX] / ok.eps.panel_current[PANEL_PX], 0.5, 5e-3);
    // C1 signature for the thermal model: less electrical power leaves the panel face.
    EXPECT_LT(bad.out.panel_power[PANEL_PX], ok.out.panel_power[PANEL_PX]);

    // battery_fade: 70 % capacity -> larger SoC swing over an orbit (same energy, smaller tank).
    auto swing = [](double capacity_mult) {
        Rig r(0.6);
        r.faults.batt_capacity_mult = capacity_mult;
        r.loads(1.5, 0.0, 3.0, 0.0);
        double lo = 1.0, hi = 0.0;
        for (int k = 1; k <= static_cast<int>(kOrbit); ++k) {
            r.env.eclipse = in_eclipse(k) ? 1.0 : 0.0;
            r.step();
            lo = std::min(lo, r.eps.soc);
            hi = std::max(hi, r.eps.soc);
        }
        return hi - lo;
    };
    EXPECT_NEAR(swing(0.7) / swing(1.0), 1.0 / 0.7, 0.05);
}

TEST(Eps, CoulombCounterIntegratesMeasuredCurrent) {
    Rig rig(0.6);
    const double c = rig.eps.p.counter_capacity;
    // Publishes first, then integrates the measured current over the next interval.
    rig.meas.value[CH_EPS_BATT_CURRENT] = 1.0;
    rig.eps.count(1.0, rig.meas);
    EXPECT_EQ(rig.meas.value[CH_EPS_BATT_SOC_EST], 0.6);
    for (int k = 0; k < 99; ++k) rig.eps.count(1.0, rig.meas);
    EXPECT_NEAR(rig.meas.value[CH_EPS_BATT_SOC_EST], 0.6 + 99.0 / c, 1e-12);

    // A biased current sensor (what a P50 drift fault does) makes the estimate walk away from the truth;
    // the counter also assumes the nominal capacity, so battery fade separates estimate and truth.
    Rig a(0.6), b(0.6);
    b.faults.batt_capacity_mult = 0.7;
    for (Rig* r : {&a, &b}) r->loads(1.5, 0.0, 3.0, 0.0);
    for (int k = 1; k <= static_cast<int>(kOrbit); ++k) {
        for (Rig* r : {&a, &b}) {
            r->env.eclipse = in_eclipse(k) ? 1.0 : 0.0;
            r->step();
            r->eps.measure(r->meas);
            r->eps.count(1.0, r->meas);
        }
    }
    EXPECT_LT(std::abs(a.eps.soc_est - a.eps.soc), 0.02);   // healthy: sensor offset + noise only
    EXPECT_GT(std::abs(b.eps.soc_est - b.eps.soc), 0.03);   // fade: estimate and truth diverge
}

TEST(Eps, SensorsAreDeterministicAndOnlyWriteEpsChannels) {
    Rig a(0.6, {0.6, 0.0, 0.8}), b(0.6, {0.6, 0.0, 0.8});
    for (int c = 0; c < CH_COUNT; ++c) a.meas.value[c] = b.meas.value[c] = -999.0;
    a.step();
    b.step();
    a.eps.measure(a.meas);
    b.eps.measure(b.meas);
    for (int c = 0; c < CH_COUNT; ++c) {
        EXPECT_EQ(a.meas.value[c], b.meas.value[c]) << c;
        const bool eps_sensor =
            c >= CH_EPS_SA_PX_CURRENT && c <= CH_EPS_COMMS_CURRENT && c != CH_EPS_BATT_SOC_EST;
        if (!eps_sensor) {
            EXPECT_EQ(a.meas.value[c], -999.0) << c;
        }
    }
    EXPECT_NEAR(a.meas.value[CH_EPS_BUS_VOLTAGE], a.out.bus_voltage, 5 * a.eps.p.voltage_noise);
}
