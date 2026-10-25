// Thermal model tests (T16): analytic radiator, energy conservation, panel electrical power, thermostat and
// heater_stuck_on, coating hook (FI-07 + C6), two-orbit nominal profile, stability, sensors.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "common/include/constants.hh"
#include "thermal/include/Thermal.hh"

namespace {

constexpr double kOrbitPeriod = 5677.0;  // s, 500 km circular
constexpr double kRadius = 6878137.0;    // m

// Thermal model with stand-in inputs (EPS heat, ADCS geometry and environment are imitated, not modelled).
struct Rig {
    Thermal th;
    EnvironmentOut env;
    AttitudeState att;
    PowerState power;
    ModeCommand cmd;
    ComponentFaults faults;
    PowerDemand demand;
    ThermalState out;
    MeasurementFrame meas;
    double base_heat[TH_NODE_COUNT] = {};

    Rig() {
        env.r_eci[0] = kRadius;
        th.init(cmd, faults, demand, out);
    }
    // EPS stand-in: constant load heat + the heater power the thermal model demanded for this interval.
    void step(double dt = 1.0) {
        for (int i = 0; i < TH_NODE_COUNT; ++i) power.heat_to_node[i] = base_heat[i];
        power.heat_to_node[TH_BATT] += demand.power[LOAD_HEATER];
        th.step(dt, env, att, power, cmd, faults, demand, out);
    }
    // Sun-pointing orbit: body +Z on the Sun, orbit normal tilted by beta from +X; cylindrical eclipse.
    void orbit_geometry(double t, double beta) {
        const double ph = 2.0 * satood::kPi * t / kOrbitPeriod;
        const double nadir[3] = {-std::sin(beta) * std::cos(ph), std::sin(ph), std::cos(beta) * std::cos(ph)};
        att.sun_b[0] = 0.0;
        att.sun_b[1] = 0.0;
        att.sun_b[2] = 1.0;
        for (int i = 0; i < 3; ++i) att.nadir_b[i] = nadir[i];
        const double rho = satood::kREarth / kRadius;
        env.eclipse = nadir[2] > std::sqrt(1.0 - rho * rho) ? 1.0 : 0.0;
    }
    void nominal_heat() {
        base_heat[TH_OBC] = 2.0;      // OBC 1 W + MPPT loss + comms average
        base_heat[TH_RW] = 1.07;      // ADCS idle (T12)
        base_heat[TH_PAYLOAD] = 0.5;  // payload standby
        base_heat[TH_BATT] = 0.1;     // battery ohmic + RC losses
    }
};

// Isolated network: no conduction, no internal radiation (each node only talks to space).
void isolate(Thermal& th) {
    for (auto& row : th.g_eff)
        for (double& g : row) g = 0.0;
}

}  // namespace

TEST(ThermalParams, ConductanceSymmetricNonNegativeZeroDiagonal) {
    const ThermalParams p;
    for (int i = 0; i < TH_NODE_COUNT; ++i) {
        EXPECT_EQ(p.conductance[i][i], 0.0);
        for (int j = 0; j < TH_NODE_COUNT; ++j) {
            EXPECT_EQ(p.conductance[i][j], p.conductance[j][i]) << i << "," << j;
            EXPECT_GE(p.conductance[i][j], 0.0);
        }
    }
    for (int f = 0; f < TH_FACE_COUNT; f += 2) EXPECT_EQ(p.conductance[f][f + 1], 0.0);  // opposite faces
    EXPECT_EQ(p.subtract_panel[PANEL_DEP], 0);  // hinged string: thermally isolated (THERMAL_MODEL.md)
}

TEST(Thermal, StepIsStableMinTimeConstantFarAboveOneSecond) {
    Rig rig;
    EXPECT_GT(rig.th.min_time_constant(), 20.0);
}

TEST(Thermal, EarthViewFactorLimits) {
    const double rho2 = std::pow(satood::kREarth / kRadius, 2);
    EXPECT_NEAR(Thermal::earth_view_factor(1.0, kRadius), rho2, 1e-12);  // facing nadir: exact
    EXPECT_EQ(Thermal::earth_view_factor(-1.0, kRadius), 0.0);           // facing zenith
    EXPECT_NEAR(Thermal::earth_view_factor(0.0, kRadius), 0.5 * rho2, 1e-12);
}

TEST(Thermal, SingleNodeRadiatorMatchesAnalyticSteadyState) {
    Rig rig;
    isolate(rig.th);
    rig.env.albedo_coeff = 0.0;
    rig.env.earth_ir_flux = 0.0;
    rig.att.sun_b[0] = 1.0;  // Sun normal on +X
    rig.att.sun_b[2] = 0.0;
    for (int k = 0; k < 40000; ++k) rig.step();
    const ThermalParams& p = rig.th.p;
    // alpha S A = eps sigma A T^4  ->  T = (alpha S / (eps sigma))^(1/4)
    const double t_ss = std::pow(p.face_alpha[TH_PX] * rig.env.solar_flux /
                                 (p.face_eps[TH_PX] * satood::kStefanBoltzmann), 0.25);
    EXPECT_NEAR(rig.th.temp[TH_PX], t_ss, 0.5);
    EXPECT_NEAR(rig.th.q_solar[TH_PX], rig.th.q_space[TH_PX], 1e-3);
}

TEST(Thermal, ClosedNetworkConservesHeat) {
    Rig rig;
    for (double& e : rig.th.p.face_eps) e = 0.0;  // no radiation to space
    for (double& a : rig.th.p.face_alpha) a = 0.0;
    rig.env.earth_ir_flux = 0.0;
    for (int i = 0; i < TH_NODE_COUNT; ++i) rig.th.temp[i] = 250.0 + 10.0 * i;  // non-uniform start
    rig.cmd.heater_on_temp = 0.0;                                             // heater never on
    rig.th.heater_on = 0;
    rig.demand.power[LOAD_HEATER] = 0.0;
    const double q0 = rig.th.stored_heat();
    for (int k = 0; k < 20000; ++k) rig.step();
    EXPECT_NEAR(rig.th.stored_heat(), q0, 1e-9 * q0);
    // ... and relaxes to one temperature
    for (int i = 1; i < TH_NODE_COUNT; ++i) EXPECT_NEAR(rig.th.temp[i], rig.th.temp[0], 1e-3);
}

TEST(Thermal, PanelElectricalPowerCoolsItsFace) {
    Rig drawn, degraded, deployable;
    for (Rig* r : {&drawn, &degraded, &deployable}) {
        r->att.sun_b[0] = 1.0;
        r->att.sun_b[2] = 0.0;
    }
    drawn.power.panel_power[PANEL_PX] = 7.0;
    degraded.power.panel_power[PANEL_PX] = 3.5;  // C1: half the electricity -> stays on the face as heat
    deployable.power.panel_power[PANEL_DEP] = 14.0;
    Rig none;
    none.att.sun_b[0] = 1.0;
    none.att.sun_b[2] = 0.0;
    for (int k = 0; k < 3000; ++k)
        for (Rig* r : {&drawn, &degraded, &deployable, &none}) r->step();
    EXPECT_LT(drawn.th.temp[TH_PX], degraded.th.temp[TH_PX] - 1.0);
    EXPECT_LT(degraded.th.temp[TH_PX], none.th.temp[TH_PX] - 1.0);
    EXPECT_EQ(drawn.th.q_panel[TH_PX], 7.0);
    // The hinged deployable string is outside the network: its power is not taken from +Z.
    EXPECT_EQ(deployable.th.q_panel[TH_PZ], 0.0);
    EXPECT_EQ(deployable.th.temp[TH_PZ], none.th.temp[TH_PZ]);
}

TEST(Thermal, ThermostatHysteresisAndHeaterStuckOn) {
    Rig rig;
    isolate(rig.th);  // battery talks only to the heater -> clean ramps
    for (int i = 0; i < TH_NODE_COUNT; ++i) rig.th.temp[i] = 276.0;
    rig.th.p.capacity[TH_BATT] = 50.0;
    rig.base_heat[TH_BATT] = -1.0;  // stand-in heat leak so the battery cools when the heater is off
    int switches_on = 0, switches_off = 0, prev = rig.th.heater_on;
    double t_min = 1e9, t_max = 0.0;
    for (int k = 0; k < 4000; ++k) {
        rig.step();
        if (rig.th.heater_on != prev) {
            (rig.th.heater_on ? switches_on : switches_off)++;
            // switching happens only beyond the thresholds
            if (rig.th.heater_on) {
                EXPECT_LT(rig.th.temp[TH_BATT], rig.cmd.heater_on_temp);
            } else {
                EXPECT_GT(rig.th.temp[TH_BATT], rig.cmd.heater_off_temp);
            }
        }
        prev = rig.th.heater_on;
        EXPECT_EQ(rig.demand.power[LOAD_HEATER], rig.th.heater_on ? rig.th.p.heater_power : 0.0);
        if (k > 1000) {
            t_min = std::min(t_min, rig.th.temp[TH_BATT]);
            t_max = std::max(t_max, rig.th.temp[TH_BATT]);
        }
    }
    EXPECT_GE(switches_on, 2);
    EXPECT_GE(switches_off, 2);
    EXPECT_NEAR(t_min, rig.cmd.heater_on_temp, 0.2);  // cycles between the thresholds, no chatter
    EXPECT_NEAR(t_max, rig.cmd.heater_off_temp, 0.2);

    // C4 heater_stuck_on: heater never switches off, demand constant, battery keeps warming.
    rig.faults.heater_stuck_on = 1;
    for (int k = 0; k < 2000; ++k) {
        rig.step();
        ASSERT_EQ(rig.th.heater_on, 1);
        ASSERT_EQ(rig.demand.power[LOAD_HEATER], rig.th.p.heater_power);
    }
    EXPECT_GT(rig.th.temp[TH_BATT], rig.cmd.heater_off_temp + 10.0);
}

TEST(Thermal, CoatingHookNeutralByDefaultAndWarmsFace) {
    Rig a, b;
    b.faults.face_alpha_mult[TH_PX] = 0.7;
    b.faults.reset();  // perturbed then reset == default
    for (int k = 0; k < 6000; ++k) {
        for (Rig* r : {&a, &b}) {
            r->orbit_geometry(k, 0.3);
            r->nominal_heat();
            r->step();
            r->th.measure(r->meas);
        }
        for (int i = 0; i < TH_NODE_COUNT; ++i) ASSERT_EQ(a.th.temp[i], b.th.temp[i]);
        for (int c = 0; c < CH_COUNT; ++c) ASSERT_EQ(a.meas.value[c], b.meas.value[c]);
    }

    // C6 coating degradation on a sunlit face: alpha x 1.3 -> the face runs warmer.
    Rig ok, hot;
    hot.faults.face_alpha_mult[TH_PX] = 1.3;
    for (Rig* r : {&ok, &hot}) {
        r->att.sun_b[0] = 1.0;
        r->att.sun_b[2] = 0.0;
        r->nominal_heat();
        for (int k = 0; k < 6000; ++k) r->step();
    }
    EXPECT_NEAR(hot.th.q_solar[TH_PX] / ok.th.q_solar[TH_PX], 1.3, 1e-12);
    EXPECT_GT(hot.th.temp[TH_PX], ok.th.temp[TH_PX] + 5.0);
}

TEST(Thermal, TwoOrbitNominalProfileStaysInChannelRanges) {
    // channels.yaml th.* ranges (degC): faces [-40, 80], battery [0, 40], OBC [0, 50], payload [-10, 45],
    // RW [0, 50]. Beta 0 and 30 deg (E5 training range); one orbit of warm-up from 20 degC first.
    const double lo[TH_NODE_COUNT] = {-40, -40, -40, -40, -40, -40, 0, 0, -10, 0};
    const double hi[TH_NODE_COUNT] = {80, 80, 80, 80, 80, 80, 40, 50, 45, 50};
    for (double beta_deg : {0.0, 17.4, 30.0}) {
        Rig rig;
        rig.nominal_heat();
        int heater_steps = 0;
        for (int k = 1; k <= static_cast<int>(5 * kOrbitPeriod); ++k) {
            rig.orbit_geometry(k, beta_deg * satood::kPi / 180.0);
            rig.step();
            if (k < 3 * kOrbitPeriod) continue;  // settle, then check two orbits
            heater_steps += rig.th.heater_on;
            for (int i = 0; i < TH_NODE_COUNT; ++i) {
                const double c = rig.th.temp[i] - 273.15;
                ASSERT_GE(c, lo[i]) << "beta " << beta_deg << " node " << i << " t " << k;
                ASSERT_LE(c, hi[i]) << "beta " << beta_deg << " node " << i << " t " << k;
            }
        }
        EXPECT_GT(heater_steps, 0) << beta_deg;  // cold-biased design: the heater does work
    }
}

TEST(Thermal, SensorsAreDeterministicAndOnlyWriteThermalChannels) {
    Rig a, b;
    for (int c = 0; c < CH_COUNT; ++c) a.meas.value[c] = b.meas.value[c] = -999.0;
    a.step();
    b.step();
    a.th.measure(a.meas);
    b.th.measure(b.meas);
    for (int c = 0; c < CH_COUNT; ++c) {
        EXPECT_EQ(a.meas.value[c], b.meas.value[c]) << c;
        if (c < CH_TH_T_PX || c > CH_TH_HEATER_ON) {
            EXPECT_EQ(a.meas.value[c], -999.0) << c;
        }
    }
    EXPECT_NEAR(a.meas.value[CH_TH_T_BATT], a.th.temp[TH_BATT] - 273.15, 5 * a.th.p.internal_temp_noise);
    EXPECT_EQ(a.meas.value[CH_TH_HEATER_ON], a.th.heater_on);
}
