// Coupling matrix of ARCHITECTURE 4.4 (SIM-11, T1A): one or more tests per row, on the coupled spacecraft.
// Method: same-seed counterfactual runs. A reference run and an intervention run differ in exactly one thing on
// the source side of a coupling (a component fault hook or a parameter); everything else, including every random
// draw, is identical, so a difference on the target side can only come through that coupling. Each test checks
// the direction and, where the model equations allow, the size of the effect. docs/notes/VV.md lists the rows,
// the tests and the mutations that break them.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <vector>

#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

namespace {

constexpr double kOrbit = 5677.0;  // s, 500 km circular
// Terminator orbit without eclipse. The epoch is 2027-01-01 (solar declination -23 deg), so the two terminator
// orbits are not symmetric: LTAN 18:00 gives beta = +74 deg (no umbra at 500 km, beta* ~ 68 deg), LTAN 06:00
// only -60 deg (24 % eclipse).
constexpr double kLtanNoEclipse = 18.0;

// One row per second of the truth values the coupling tests look at.
struct Row {
    double t;
    double eclipse, solar_flux, beta;
    double sun_b[3], nadir_b[3];
    double panel_power[PANEL_COUNT], p_available, p_extracted, p_load, soc, pack_r0, batt_current;
    double load_power[LOAD_COUNT], heat[TH_NODE_COUNT];
    double temp[TH_NODE_COUNT];  // degC
    double q_solar_total;
    double detector_temp;        // degC
    int mode, pointing, pl_state, heater_on;
    double att_err;              // rad, FSW estimate vs target
};

using Setup = std::function<void(Spacecraft&)>;

// Runs a spacecraft configured by `setup` (parameters and hooks, before init) to t_end; one Row per second.
std::vector<Row> run(const Setup& setup, double t_end) {
    Spacecraft sc;
    if (setup) setup(sc);
    sc.init();
    std::vector<Row> rows;
    auto push = [&] {
        Row r{};
        r.t = sc.time();
        r.eclipse = sc.env.eclipse;
        r.solar_flux = sc.env.solar_flux;
        r.beta = sc.env.beta;
        for (int i = 0; i < 3; ++i) {
            r.sun_b[i] = sc.att.sun_b[i];
            r.nadir_b[i] = sc.att.nadir_b[i];
        }
        for (int k = 0; k < PANEL_COUNT; ++k) r.panel_power[k] = sc.eps.panel_power[k];
        r.p_available = sc.eps.p_available;
        r.p_extracted = sc.eps.p_extracted;
        r.p_load = sc.eps.p_load;
        r.soc = sc.eps.soc;
        r.pack_r0 = sc.eps.pack_r0;
        r.batt_current = sc.eps.batt_current;
        for (int k = 0; k < LOAD_COUNT; ++k) r.load_power[k] = sc.eps.load_power[k];
        for (int i = 0; i < TH_NODE_COUNT; ++i) {
            r.heat[i] = sc.power.heat_to_node[i];
            r.temp[i] = sc.thermal.temp[i] - 273.15;
        }
        for (int f = 0; f < TH_FACE_COUNT; ++f) r.q_solar_total += sc.thermal.q_solar[f];
        r.detector_temp = sc.payload.detector_temp - 273.15;
        r.mode = sc.mode_manager.mode;
        r.pointing = sc.cmd.pointing;
        r.pl_state = sc.payload.state;
        r.heater_on = sc.thermal.heater_on;
        r.att_err = sc.adcs_fsw.att_err;
        rows.push_back(r);
    };
    push();
    while (sc.time() < t_end - 1e-9) {
        sc.advance();
        if (sc.slow_frame()) push();
    }
    return rows;
}

// Mean of a quantity over the rows with t in [t0, t1] (and, if given, satisfying `keep`).
double mean(const std::vector<Row>& rows, double t0, double t1, const std::function<double(const Row&)>& f,
            const std::function<bool(const Row&)>& keep = nullptr) {
    double sum = 0.0;
    int n = 0;
    for (const Row& r : rows) {
        if (r.t < t0 || r.t > t1 || (keep && !keep(r))) continue;
        sum += f(r);
        ++n;
    }
    return n ? sum / n : NAN;
}

double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// First and last second of the first eclipse of a run.
void first_eclipse(const std::vector<Row>& rows, double& t_in, double& t_out) {
    t_in = t_out = -1.0;
    for (size_t k = 1; k < rows.size(); ++k) {
        if (t_in < 0 && rows[k].eclipse == 1.0 && rows[k - 1].eclipse == 0.0) t_in = rows[k].t;
        if (t_in > 0 && rows[k].eclipse == 0.0 && rows[k - 1].eclipse == 1.0) {
            t_out = rows[k].t;
            return;
        }
    }
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------
// Orbit -> EPS: eclipse and Sun angle -> panel power.

TEST(Coupling, OrbitToEps_EclipseCutsEveryPanelAndSunlightRestoresIt) {
    const std::vector<Row> rows = run(nullptr, kOrbit);
    double t_in, t_out;
    first_eclipse(rows, t_in, t_out);
    ASSERT_GT(t_in, 0.0);
    ASSERT_GT(t_out, t_in + 1500.0);  // ~35 min umbra at beta ~ -17 deg
    // The orbit propagates at P10 and EPS reads it at P30 of the same second: no lag at either edge.
    for (const Row& r : rows) {
        if (r.eclipse == 1.0) {
            for (int k = 0; k < PANEL_COUNT; ++k) ASSERT_EQ(r.panel_power[k], 0.0) << r.t << " panel " << k;
        }
    }
    const double before = mean(rows, t_in - 60.0, t_in - 1.0, [](const Row& r) { return r.p_extracted; });
    const double after = mean(rows, t_out + 30.0, t_out + 90.0, [](const Row& r) { return r.p_extracted; });
    EXPECT_GT(before, 10.0);
    EXPECT_GT(after, 10.0);
}

TEST(Coupling, OrbitToEps_DawnDuskOrbitHasNoEclipseAndMoreEnergy) {
    // A terminator orbit (|beta| above ~68 deg): no umbra at 500 km, so the panels generate the whole orbit.
    // Same spacecraft, same Sun pointing: only the orbit (beta) changes.
    const std::vector<Row> ref = run(nullptr, kOrbit);
    const std::vector<Row> dawn = run([](Spacecraft& sc) { sc.environment.ltan_hours = kLtanNoEclipse; }, kOrbit);
    EXPECT_LT(std::fabs(ref[100].beta), 30.0 * M_PI / 180.0);
    EXPECT_GT(std::fabs(dawn[100].beta), 60.0 * M_PI / 180.0);
    const double ecl_ref = mean(ref, 0.0, kOrbit, [](const Row& r) { return r.eclipse; });
    const double ecl_dawn = mean(dawn, 0.0, kOrbit, [](const Row& r) { return r.eclipse; });
    EXPECT_GT(ecl_ref, 0.3);
    EXPECT_EQ(ecl_dawn, 0.0);
    // Available generation over the orbit (before charge curtailment, which a full battery would add): sunlit
    // fraction 1 vs ~0.63.
    EXPECT_GT(mean(dawn, 0.0, kOrbit, [](const Row& r) { return r.p_available; }),
              1.3 * mean(ref, 0.0, kOrbit, [](const Row& r) { return r.p_available; }));
}

// ------------------------------------------------------------------------------------------------------------
// Orbit -> thermal: solar / albedo / IR fluxes.

TEST(Coupling, OrbitToThermal_EclipseRemovesSolarHeatAndCoolsTheSunFace) {
    const std::vector<Row> rows = run(nullptr, 1.5 * kOrbit);
    double t_in, t_out;
    first_eclipse(rows, t_in, t_out);
    for (const Row& r : rows) {
        if (r.eclipse == 1.0) {
            ASSERT_EQ(r.q_solar_total, 0.0) << r.t;
        }
        if (r.eclipse == 0.0 && r.t > 120.0) {
            ASSERT_GT(r.q_solar_total, 1.0) << r.t;
        }
    }
    // +Z faces the Sun in Sun pointing: it cools through the eclipse and warms back up afterwards.
    const double at_entry = rows[static_cast<size_t>(t_in)].temp[TH_PZ];
    const double at_exit = rows[static_cast<size_t>(t_out)].temp[TH_PZ];
    const double later = rows[static_cast<size_t>(t_out + 900.0)].temp[TH_PZ];
    EXPECT_LT(at_exit, at_entry - 10.0);
    EXPECT_GT(later, at_exit + 10.0);
}

TEST(Coupling, OrbitToThermal_WithoutEclipseTheBodyRunsWarmer) {
    // Same as THERMAL_MODEL's beta = 70 deg case, but on the coupled spacecraft: no eclipse -> warmer body,
    // battery above the thermostat band, heater idle.
    const double t_end = 3.0 * kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> dawn = run([](Spacecraft& sc) { sc.environment.ltan_hours = kLtanNoEclipse; }, t_end);
    for (int node : {TH_PZ, TH_BATT, TH_OBC, TH_PAYLOAD, TH_RW}) {
        const double a = mean(ref, 2.0 * kOrbit, t_end, [node](const Row& r) { return r.temp[node]; });
        const double b = mean(dawn, 2.0 * kOrbit, t_end, [node](const Row& r) { return r.temp[node]; });
        EXPECT_GT(b, a + 2.0) << "node " << node;
    }
    EXPECT_GT(mean(ref, 2.0 * kOrbit, t_end, [](const Row& r) { return double(r.heater_on); }), 0.0);
    EXPECT_EQ(mean(dawn, 2.0 * kOrbit, t_end, [](const Row& r) { return double(r.heater_on); }), 0.0);
}

// ------------------------------------------------------------------------------------------------------------
// ADCS -> EPS: attitude -> panel incidence; wheel and torquer currents -> load.

TEST(Coupling, AdcsToEps_DeployablePowerFollowsTheIncidenceAngleTheAdcsSets) {
    // Over the first imaging window the ADCS turns the spacecraft to nadir and the deployable array tilts away
    // from the Sun. Panel power / (cos(incidence) * flux) must stay constant up to the small eta(T) drift: the
    // attitude EPS uses is the one ADCS produced for the same interval.
    Spacecraft probe;
    const double* n = probe.eps.p.panel_normal_b[PANEL_DEP];
    const std::vector<Row> rows = run(nullptr, 1000.0);
    double lo = 1e9, hi = -1e9, cos_min = 1.0;
    for (const Row& r : rows) {
        if (r.t < 200.0 || r.eclipse != 0.0) continue;
        const double c = dot(n, r.sun_b);
        if (c < 0.2) continue;  // grazing incidence: relative noise of the ratio grows
        const double k = r.panel_power[PANEL_DEP] / (c * r.solar_flux);
        lo = std::min(lo, k);
        hi = std::max(hi, k);
        cos_min = std::min(cos_min, c);
    }
    EXPECT_LT(cos_min, 0.7);           // the imaging slew really tilted the array
    EXPECT_LT((hi - lo) / hi, 0.03);   // proportional to cos(incidence): only eta(T) changes
}

TEST(Coupling, AdcsToEps_WheelFrictionRaisesTheAdcsLoad) {
    // C3 rw_friction x5 on all wheels: more motor current to hold the attitude -> higher ADCS power demand,
    // which EPS delivers and which shows up in the total load.
    const double t_end = 2000.0;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> rough = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) {
                for (int w = 0; w < RW_COUNT; ++w) f.rw_friction_mult[w] = 5.0;
            };
        },
        t_end);
    auto adcs = [](const Row& r) { return r.load_power[LOAD_ADCS]; };
    auto total = [](const Row& r) { return r.p_load; };
    const double d_adcs = mean(rough, 900.0, t_end, adcs) - mean(ref, 900.0, t_end, adcs);
    const double d_total = mean(rough, 900.0, t_end, total) - mean(ref, 900.0, t_end, total);
    EXPECT_GT(d_adcs, 0.01);                   // W
    EXPECT_NEAR(d_total, d_adcs, 0.1 * d_adcs);  // the extra load is the ADCS one
}

// ------------------------------------------------------------------------------------------------------------
// ADCS -> thermal: wheel dissipation -> RW node.

TEST(Coupling, AdcsToThermal_ExtraWheelPowerWarmsTheWheelNode) {
    const double t_end = 2.0 * kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> rough = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) {
                for (int w = 0; w < RW_COUNT; ++w) f.rw_friction_mult[w] = 5.0;
            };
        },
        t_end);
    const double d_heat = mean(rough, kOrbit, t_end, [](const Row& r) { return r.heat[TH_RW]; }) -
                          mean(ref, kOrbit, t_end, [](const Row& r) { return r.heat[TH_RW]; });
    const double d_temp = mean(rough, kOrbit, t_end, [](const Row& r) { return r.temp[TH_RW]; }) -
                          mean(ref, kOrbit, t_end, [](const Row& r) { return r.temp[TH_RW]; });
    EXPECT_GT(d_heat, 0.01);  // W into the RW node ...
    EXPECT_GT(d_temp, 0.0);   // ... and the node is warmer
    // The other internal nodes warm much less than the RW node (heat enters at the wheels).
    const double d_payload = mean(rough, kOrbit, t_end, [](const Row& r) { return r.temp[TH_PAYLOAD]; }) -
                             mean(ref, kOrbit, t_end, [](const Row& r) { return r.temp[TH_PAYLOAD]; });
    EXPECT_GT(d_temp, d_payload);
}

// ------------------------------------------------------------------------------------------------------------
// EPS -> thermal: electrical losses and heater power.

TEST(Coupling, EpsToThermal_ObcPowerArrivesAsHeatAtTheObcNode) {
    // +1 W OBC load: EPS deposits exactly that watt at the OBC node (plus the slightly larger MPPT/battery
    // losses), and the node runs warmer.
    const double t_end = 2.0 * kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> hot = run([](Spacecraft& sc) { sc.eps.p.obc_power += 1.0; }, t_end);
    const double d_heat = mean(hot, kOrbit, t_end, [](const Row& r) { return r.heat[TH_OBC]; }) -
                          mean(ref, kOrbit, t_end, [](const Row& r) { return r.heat[TH_OBC]; });
    const double d_temp = mean(hot, kOrbit, t_end, [](const Row& r) { return r.temp[TH_OBC]; }) -
                          mean(ref, kOrbit, t_end, [](const Row& r) { return r.temp[TH_OBC]; });
    EXPECT_NEAR(d_heat, 1.0, 0.1);  // W
    EXPECT_GT(d_temp, 0.5);         // K
}

TEST(Coupling, EpsToThermal_StuckHeaterHeatsTheBattery) {
    // C4 heater_stuck_on from t = 0: EPS powers the heater continuously and deposits its power at the battery.
    const double t_end = kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    Spacecraft probe;
    const double heater = probe.thermal.p.heater_power;
    const std::vector<Row> stuck = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) { f.heater_stuck_on = 1; };
        },
        t_end);
    for (const Row& r : stuck) {
        if (r.t < 2.0) continue;  // the demand reaches EPS one interval after the thermostat decision
        ASSERT_NEAR(r.load_power[LOAD_HEATER], heater, 1e-9) << r.t;
        ASSERT_GE(r.heat[TH_BATT], heater) << r.t;
    }
    EXPECT_GT(stuck.back().temp[TH_BATT], ref.back().temp[TH_BATT] + 5.0);
}

// ------------------------------------------------------------------------------------------------------------
// Thermal -> EPS: panel eta(T), battery resistance R(T).

TEST(Coupling, ThermalToEps_HotterSunFaceLowersDeployableEfficiency) {
    // C6 coating degradation (fully darkened: alpha 0.88 -> 1) on +Z warms the +Z face; the deployable array takes
    // its cell temperature from TH_PZ (THERMAL_MODEL, no node of its own), so its efficiency drops by eta_T * dT
    // (eta_T < 0).
    const double t_end = 1500.0;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> hot = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) { f.face_alpha_darkening[TH_PZ] = 1.0; };
        },
        t_end);
    Spacecraft probe;
    const double eta_t = probe.eps.p.cell_eta_temp_coeff;
    ASSERT_LT(eta_t, 0.0);
    // Sun pointing before the first imaging window, after the face has warmed: same attitude in both runs.
    double n = 0.0, rel_sum = 0.0, pred_sum = 0.0;
    for (size_t k = 1; k < ref.size(); ++k) {
        if (ref[k].t < 300.0 || ref[k].t > 400.0) continue;
        const double dT = hot[k - 1].temp[TH_PZ] - ref[k - 1].temp[TH_PZ];  // EPS reads the interval-start temp
        const double eta_ref = 1.0 + eta_t * (ref[k - 1].temp[TH_PZ] + 273.15 - probe.eps.p.cell_t_ref);
        const double eta_hot = 1.0 + eta_t * (hot[k - 1].temp[TH_PZ] + 273.15 - probe.eps.p.cell_t_ref);
        ASSERT_GT(dT, 1.0) << ref[k].t;
        rel_sum += hot[k].panel_power[PANEL_DEP] / ref[k].panel_power[PANEL_DEP];
        pred_sum += eta_hot / eta_ref;
        n += 1.0;
    }
    ASSERT_GT(n, 50.0);
    EXPECT_LT(rel_sum / n, 1.0);
    EXPECT_NEAR(rel_sum / n, pred_sum / n, 2e-3);
}

TEST(Coupling, ThermalToEps_WarmerBatteryHasLowerResistance) {
    // C4 stuck heater warms the battery; EPS evaluates R0(T) at the battery node temperature (Arrhenius), so the
    // pack resistance drops.
    const double t_end = kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> warm = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) { f.heater_stuck_on = 1; };
        },
        t_end);
    EXPECT_GT(warm.back().temp[TH_BATT], ref.back().temp[TH_BATT] + 5.0);
    EXPECT_LT(warm.back().pack_r0, ref.back().pack_r0);
}

// ------------------------------------------------------------------------------------------------------------
// Payload -> ADCS: imaging -> nadir pointing.

TEST(Coupling, PayloadToAdcs_ImagingWindowsCommandNadirPointing) {
    Spacecraft probe;
    const double start = probe.payload.imaging_start[0], end = probe.payload.imaging_end[0];
    const double* boresight = probe.adcs_fsw.boresight_b;
    const std::vector<Row> ref = run(nullptr, 1000.0);
    const std::vector<Row> none = run([](Spacecraft& sc) { sc.payload.imaging_count = 0; }, 1000.0);
    for (size_t k = 0; k < ref.size(); ++k) {
        const Row& r = ref[k];
        ASSERT_EQ(none[k].pointing, POINT_SUN) << r.t;  // no windows: never leaves Sun pointing
        if (r.t > start + 1.0 && r.t < end) {
            ASSERT_EQ(r.pointing, POINT_NADIR) << r.t;
            // The camera boresight is on the nadir vector within a degree while imaging.
            ASSERT_GT(dot(boresight, r.nadir_b), std::cos(1.0 * M_PI / 180.0)) << r.t;
        }
    }
}

// ------------------------------------------------------------------------------------------------------------
// Payload -> EPS / thermal: power demand and heat.

TEST(Coupling, PayloadToEpsAndThermal_LatchUpDrawsPowerAndHeatsThePayload) {
    // C5 latch-up of 0.3 A from t = 0: the payload draws I * V_bus more, EPS delivers it and deposits it at the
    // payload node; the payload node and the detector run warmer.
    const double t_end = kOrbit;
    const std::vector<Row> ref = run(nullptr, t_end);
    const std::vector<Row> latched = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) { f.payload_extra_current = 0.3; };
        },
        t_end);
    auto pl = [](const Row& r) { return r.load_power[LOAD_PAYLOAD]; };
    const double d_power = mean(latched, 100.0, 400.0, pl) - mean(ref, 100.0, 400.0, pl);
    EXPECT_NEAR(d_power, 0.3 * 7.9, 0.3 * 0.6);  // W: 0.3 A at a 7.3 ... 8.4 V bus
    EXPECT_GT(latched.back().temp[TH_PAYLOAD], ref.back().temp[TH_PAYLOAD] + 1.0);
    EXPECT_GT(latched.back().detector_temp, ref.back().detector_temp + 1.0);
}

TEST(Coupling, PayloadToEps_ImagingRaisesThePayloadLoad) {
    Spacecraft probe;
    const double start = probe.payload.imaging_start[0], end = probe.payload.imaging_end[0];
    const std::vector<Row> rows = run(nullptr, 1000.0);
    auto pl = [](const Row& r) { return r.load_power[LOAD_PAYLOAD]; };
    // EPS uses the payload's demand one interval later (written at P70, consumed at the next P30).
    EXPECT_NEAR(mean(rows, start + 2.0, end, pl), probe.payload.imaging_power, 1e-9);
    EXPECT_NEAR(mean(rows, 100.0, start - 10.0, pl), probe.payload.standby_power, 1e-9);
}

// ------------------------------------------------------------------------------------------------------------
// EPS -> FSW: state of charge -> mode change (load shedding).

TEST(Coupling, EpsToFsw_SafeIsEnteredExactlyBelowTheChargeThreshold) {
    // The mode manager acts on the coulomb-counter estimate EPS publishes. Starting just above the SAFE entry
    // threshold the spacecraft stays nominal; just below it enters SAFE after the 5 s persistence.
    Spacecraft probe;
    const double soc_safe = probe.mode_manager.soc_safe_enter;
    const std::vector<Row> above = run([&](Spacecraft& sc) { sc.eps.p.soc0 = soc_safe + 0.02; }, 300.0);
    const std::vector<Row> below = run([&](Spacecraft& sc) { sc.eps.p.soc0 = soc_safe - 0.01; }, 300.0);
    for (const Row& r : above) ASSERT_NE(r.mode, MODE_SAFE) << r.t;
    double t_safe = -1.0;
    for (const Row& r : below)
        if (t_safe < 0 && r.mode == MODE_SAFE) t_safe = r.t;
    EXPECT_GT(t_safe, 0.0);
    EXPECT_LE(t_safe, 10.0);
    // In SAFE the payload is switched off: the FSW decision reaches the payload load EPS delivers.
    EXPECT_EQ(below.back().pl_state, PL_OFF);
    EXPECT_EQ(below.back().load_power[LOAD_PAYLOAD], 0.0);
}

// ------------------------------------------------------------------------------------------------------------
// The ARCHITECTURE 4.4 example: 50 % panel degradation -> the battery charges at the expected lower rate.

TEST(Coupling, HalfPanelDegradationLowersTheChargeRateByTheExpectedRatio) {
    // C1 on every panel from t = 0. Over a Sun-pointing stretch (no curtailment yet), the charge rate is
    // proportional to (eta_mppt * P_gen - P_load - losses). Predict the faulty rate from the reference run's
    // generation and load and compare with what the faulty run does.
    const double t0 = 100.0, t1 = 450.0;  // sunlit, Sun pointing, before the first imaging slew
    const std::vector<Row> ref = run(nullptr, t1);
    const std::vector<Row> half = run(
        [](Spacecraft& sc) {
            sc.component_fault_hook = [](double, ComponentFaults& f) {
                for (int k = 0; k < PANEL_COUNT; ++k) f.panel_eta_mult[k] = 0.5;
            };
        },
        t1);
    Spacecraft probe;
    const double eta = probe.eps.p.mppt_eta;
    const double gen = mean(ref, t0, t1, [](const Row& r) { return r.p_extracted; });
    const double load = mean(ref, t0, t1, [](const Row& r) { return r.p_load; });
    const double slope_ref = (ref.back().soc - ref[static_cast<size_t>(t0)].soc) / (t1 - t0);
    const double slope_half = (half.back().soc - half[static_cast<size_t>(t0)].soc) / (t1 - t0);
    ASSERT_GT(slope_ref, 0.0);
    // Generation halves exactly (same attitude, same temperatures to first order).
    EXPECT_NEAR(mean(half, t0, t1, [](const Row& r) { return r.p_extracted; }), 0.5 * gen, 0.01 * gen);
    const double predicted = (eta * 0.5 * gen - load) / (eta * gen - load);
    EXPECT_NEAR(slope_half / slope_ref, predicted, 0.05);  // battery losses and OCV slope: a few percent
}

// ------------------------------------------------------------------------------------------------------------
// P30 order (INTERFACES 3): ADCS -> EPS -> thermal within the same second.

TEST(Coupling, ThermalSeesThePanelPowerEpsDrewInTheSameSecond) {
    // Thermal subtracts the electrical power drawn from each body panel from its face. If the S_define order
    // EPS -> thermal were swapped, thermal would subtract the previous second's power. A swap changes the
    // temperatures by hundredths of a kelvin (#71 review), too little for any physical check; this checks the
    // signal itself.
    Spacecraft sc;
    sc.init();
    int checked = 0;
    while (sc.time() < 1500.0) {
        sc.advance();
        if (!sc.slow_frame()) continue;
        for (int k = 0; k < PANEL_COUNT; ++k) {
            if (k == PANEL_DEP) continue;  // thermally isolated: not subtracted from any face
            const int f = panel_thermal_node(k);
            ASSERT_EQ(sc.thermal.q_panel[f], sc.power.panel_power[k]) << sc.time() << " panel " << k;
            if (sc.power.panel_power[k] > 0.05) ++checked;
        }
    }
    EXPECT_GT(checked, 300);  // the check had power to see (a stale value would differ)
}
