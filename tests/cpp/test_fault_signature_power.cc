// C1, C2, C4, C5, C6: the coupling signatures of the EPS / thermal / payload component faults (T21b, FI-02).
//
// Method (docs/notes/VV.md, the same as test_fault_signature_rw.cc): same-seed counterfactual runs of the coupled
// Spacecraft; every random draw is identical, so each difference between the faulty and the reference run comes from
// the fault. Sizes are predicted from the model equations, not fitted to one run; the tests that check a size run on
// seeds 1 ... 20 with SATOOD_TEST_SEEDS=20. Measurements and the reasons for the severity ranges are in
// docs/notes/FAULT_SIGNATURES.md sections 2-6.
//
//   C1 solar_degradation   panel eta x (1 - s)  -> that panel's power x (1 - s); a body panel's face keeps the power it
//                                                  no longer converts and warms; the deployable array is thermally
//                                                  isolated: no face sees it
//   C2 battery_fade        capacity x (1 - s), resistance x (1 + k s)
//                                               -> charge-voltage step R0 I at the onset; the coulomb counter (nominal
//                                                  capacity) drifts from the true SoC by s / (1 - s) of the charge
//                                                  moved;
//                                                  more battery heat
//   C4 heater_stuck_on     heater on           -> full heater power for the whole fault, battery far above the
//                                                  thermostat band, less charge; back to the thermostat afterwards
//   C5 payload_latchup     +s A on the payload -> +s V_bus of load, payload node and detector warm, SoC falls; at the
//                                                  top of the range a slow SAFE cycle (orbits, not seconds)
//   C6 coating_degradation alpha' = alpha + s (1 - alpha)
//                                               -> the face warms in proportion to s (no saturation, unlike the old
//                                                  alpha (1 + s)); on +Z the deployable array loses eta_T dT
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <vector>

#include "faults/include/FaultInjector.hh"
#include "system/include/Spacecraft.hh"

namespace {

constexpr double kOnset = 1200.0;  // s: earliest onset the campaign uses (faults.yaml timing); sunlit, Sun pointing
constexpr double kRun = 11400.0;   // s: two orbits
constexpr double kOrbit = 5677.0;  // s
// Fixed by the orbit (LTAN 10:30) and the payload schedule (PAYLOAD_MODEL), the same for every seed.
constexpr double kEclipse1In = 1356.0, kEclipse1Out = 3467.0;
constexpr double kImaging2Start = 6170.0, kImaging2End = 6470.0;

struct Row {
    double t;
    double soc, soc_est, batt_voltage, batt_current, pack_r0;
    double panel_power[PANEL_COUNT], load_power[LOAD_COUNT], heat_batt;
    double temp[TH_NODE_COUNT];  // degC
    double q_panel[TH_FACE_COUNT], q_solar[TH_FACE_COUNT];
    double detector_temp, bus_voltage;
    int mode, pl_state;
};

std::vector<Row> run(const std::vector<FaultSpec>& specs, double t_end, unsigned long long seed = 1,
                     double rint_per_fade = 2.0) {
    Spacecraft sc;
    sc.set_seed(seed);
    sc.injector.battery_rint_per_fade = rint_per_fade;
    for (const FaultSpec& s : specs) sc.injector.add(s);
    sc.init();
    EXPECT_EQ(sc.injector.n_rejected, 0);
    std::vector<Row> rows;
    auto push = [&] {
        Row r{};
        r.t = sc.time();
        r.soc = sc.eps.soc;
        r.soc_est = sc.eps.soc_est;
        r.batt_voltage = sc.eps.batt_voltage;
        r.batt_current = sc.eps.batt_current;
        r.pack_r0 = sc.eps.pack_r0;
        for (int k = 0; k < PANEL_COUNT; ++k) r.panel_power[k] = sc.eps.panel_power[k];
        for (int k = 0; k < LOAD_COUNT; ++k) r.load_power[k] = sc.eps.load_power[k];
        r.heat_batt = sc.power.heat_to_node[TH_BATT];
        for (int i = 0; i < TH_NODE_COUNT; ++i) r.temp[i] = sc.thermal.temp[i] - 273.15;
        for (int f = 0; f < TH_FACE_COUNT; ++f) {
            r.q_panel[f] = sc.thermal.q_panel[f];
            r.q_solar[f] = sc.thermal.q_solar[f];
        }
        r.detector_temp = sc.payload.detector_temp - 273.15;
        r.bus_voltage = sc.power.bus_voltage;
        r.mode = sc.mode_manager.mode;
        r.pl_state = sc.payload.state;
        rows.push_back(r);
    };
    push();
    while (sc.time() < t_end - 1e-9) {
        sc.advance();
        if (sc.slow_frame()) push();
    }
    return rows;
}

FaultSpec fault(int family, int target, double severity, double t_end = -1.0) {
    FaultSpec s;
    s.family = family;
    s.target = target;
    s.t_onset = kOnset;
    s.t_end = t_end;
    s.severity = severity;
    return s;
}

FaultSpec ramped(FaultSpec s, double ramp_s) {
    s.profile = FP_RAMP;
    s.p[0] = ramp_s;
    return s;
}

// Mean of f over the rows with t0 <= t < t1.
template <class F>
double mean(const std::vector<Row>& rows, double t0, double t1, F f) {
    double sum = 0.0;
    int n = 0;
    for (const Row& r : rows) {
        if (r.t < t0 || r.t >= t1) continue;
        sum += f(r);
        ++n;
    }
    return n ? sum / n : NAN;
}

const Row& at(const std::vector<Row>& rows, double t) { return rows[static_cast<size_t>(t)]; }  // 1 Hz from t = 0

std::vector<unsigned long long> seeds() {
    const char* e = std::getenv("SATOOD_TEST_SEEDS");
    const int n = e ? std::atoi(e) : 1;
    std::vector<unsigned long long> out;
    for (int k = 1; k <= (n > 0 ? n : 1); ++k) out.push_back(static_cast<unsigned long long>(k));
    return out;
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------
// C1 solar_degradation

TEST(PowerFaultSignature, SolarDegradationScalesThatPanelsPowerByOneMinusSeverity) {
    // The deployable array (sunlit, Sun pointing, before the first eclipse) and the -Y body panel (the only body panel
    // that sees the Sun, during the nadir-pointed imaging windows). The other panels are untouched.
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, kImaging2End, seed);
        for (double s : {0.1, 0.6}) {
            const std::vector<Row> dep = run({fault(FF_SOLAR_DEGRADATION, CT_PANEL_DEP, s)}, kEclipse1In, seed);
            const std::vector<Row> my = run({fault(FF_SOLAR_DEGRADATION, CT_PANEL_MY, s)}, kImaging2End, seed);
            auto power = [](int k) { return [k](const Row& r) { return r.panel_power[k]; }; };
            EXPECT_NEAR(mean(dep, kOnset + 10, kEclipse1In, power(PANEL_DEP)) /
                            mean(ref, kOnset + 10, kEclipse1In, power(PANEL_DEP)),
                        1.0 - s, 2e-3) << "seed " << seed;
            EXPECT_NEAR(mean(my, kImaging2Start + 30, kImaging2End, power(PANEL_MY)) /
                            mean(ref, kImaging2Start + 30, kImaging2End, power(PANEL_MY)),
                        1.0 - s, 2e-3) << "seed " << seed;
            // The fault is on one panel: the deployable array is not affected by a -Y fault.
            EXPECT_NEAR(mean(my, kImaging2Start + 30, kImaging2End, power(PANEL_DEP)) /
                            mean(ref, kImaging2Start + 30, kImaging2End, power(PANEL_DEP)),
                        1.0, 1e-2) << "seed " << seed;
        }
    }
}

TEST(PowerFaultSignature, SolarDegradationWarmsABodyPanelsFaceButLeavesNoFaceTraceOnTheDeployable) {
    const std::vector<Row> ref = run({}, kImaging2End);
    // -Y body panel: the power the cells no longer convert stays in the face as heat (INTERFACES 4.3).
    const std::vector<Row> my = run({fault(FF_SOLAR_DEGRADATION, CT_PANEL_MY, 0.6)}, kImaging2End);
    auto t_my = [](const Row& r) { return r.temp[TH_MY]; };
    EXPECT_GT(mean(my, kImaging2Start, kImaging2End, t_my) - mean(ref, kImaging2Start, kImaging2End, t_my), 0.3);
    // Deployable array: thermally isolated, its power is subtracted from no face (+Z, where it is hinged, carries no
    // body panel: no electrical power ever leaves it), and the body panels' share is exactly their own power. Only
    // the bus losses (internal heat) change, which moves the faces by hundredths of a kelvin.
    const std::vector<Row> dep = run({fault(FF_SOLAR_DEGRADATION, CT_PANEL_DEP, 0.6)}, kImaging2End);
    for (const Row& r : dep) {
        if (r.t < 1.0) continue;  // thermal propagates from t = 1 s (INTERFACES timing)
        ASSERT_EQ(r.q_panel[TH_PZ], 0.0) << r.t;
        double body = 0.0, faces = 0.0;
        for (int k = 0; k < PANEL_COUNT; ++k) body += k == PANEL_DEP ? 0.0 : r.panel_power[k];
        for (int f = 0; f < TH_FACE_COUNT; ++f) faces += r.q_panel[f];
        ASSERT_NEAR(faces, body, 1e-12) << r.t;
    }
    auto t_pz = [](const Row& r) { return r.temp[TH_PZ]; };
    EXPECT_LT(std::fabs(mean(dep, kOnset, kImaging2End, t_pz) - mean(ref, kOnset, kImaging2End, t_pz)), 0.3);
    // ... but less generation: the battery ends the run lower.
    EXPECT_LT(dep.back().soc, ref.back().soc - 0.05);
}

// ------------------------------------------------------------------------------------------------------------
// C2 battery_fade

TEST(PowerFaultSignature, BatteryFadeStepsTheChargingVoltageByTheExtraOhmicDrop) {
    // At the onset the spacecraft is charging (I > 0). The ohmic part of the terminal voltage, R0 I, jumps with R0;
    // the RC pair follows with its time constant, the OCV does not change (the state of charge is a fraction).
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, kOnset + 2, seed);
        for (double s : {0.1, 0.4}) {
            const std::vector<Row> b = run({fault(FF_BATTERY_FADE, CT_BATTERY, s)}, kOnset + 2, seed);
            const Row &r = at(ref, kOnset), &f = at(b, kOnset);
            ASSERT_GT(r.batt_current, 0.5) << "seed " << seed;
            const double predicted = (f.pack_r0 - r.pack_r0) * r.batt_current;
            EXPECT_GT(f.batt_voltage - r.batt_voltage, 0.0);
            EXPECT_NEAR(f.batt_voltage - r.batt_voltage, predicted, 0.1 * predicted) << "seed " << seed << " s " << s;
            EXPECT_NEAR(f.pack_r0 / r.pack_r0, 1.0 + 2.0 * s, 1e-12);
        }
    }
}

TEST(PowerFaultSignature, BatteryFadeMakesTheChargeEstimateDriftByTheLostCapacity) {
    // The coulomb counter integrates the measured current over the NOMINAL capacity; the true SoC moves over the faded
    // one. From the onset (same fraction in both), est - true changes by -(change of est) * s / (1 - s).
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, kEclipse1Out, seed);
        for (double s : {0.1, 0.25, 0.4}) {
            const std::vector<Row> b = run({fault(FF_BATTERY_FADE, CT_BATTERY, s)}, kEclipse1Out, seed);
            const double t = kEclipse1Out - 1.0;
            const double moved = at(b, t).soc_est - at(b, kOnset).soc_est;  // < 0: net discharge through the eclipse
            const double gap = (at(b, t).soc_est - at(b, t).soc) - (at(ref, t).soc_est - at(ref, t).soc);
            ASSERT_LT(moved, -0.01);
            EXPECT_NEAR(gap, -moved * s / (1.0 - s), 0.1 * std::fabs(moved) * s / (1.0 - s))
                << "seed " << seed << " s " << s;
        }
    }
}

TEST(PowerFaultSignature, BatteryFadeHeatsTheBatteryAndTheResistanceFactorSetsTheVoltageSignature) {
    // k = battery_rint_per_fade is a design value (FAULT_SIGNATURES section 3: the literature gives roughly 1 ... 4).
    // It sets the size of the voltage signature: the onset step is linear in k. In eclipse the battery dissipates
    // I^2 R: the heat ratio is about 1 + k s (less, because R_ct and the RC current lag).
    const std::vector<Row> ref = run({}, kEclipse1Out);
    const double s = 0.25;
    double step[4] = {};
    for (int k : {1, 2, 3}) {
        const std::vector<Row> b = run({fault(FF_BATTERY_FADE, CT_BATTERY, s)}, kEclipse1Out, 1, k);
        step[k] = at(b, kOnset).batt_voltage - at(ref, kOnset).batt_voltage;
        auto heat = [](const Row& r) { return r.heat_batt; };
        const double ratio =
            mean(b, kEclipse1In + 30, kEclipse1Out, heat) / mean(ref, kEclipse1In + 30, kEclipse1Out, heat);
        EXPECT_GT(ratio, 1.0 + 0.8 * k * s) << "k " << k;
        EXPECT_LT(ratio, 1.0 + 1.0 * k * s) << "k " << k;
        auto t_batt = [](const Row& r) { return r.temp[TH_BATT]; };
        EXPECT_GT(mean(b, kEclipse1In, kEclipse1Out, t_batt), mean(ref, kEclipse1In, kEclipse1Out, t_batt))
            << "k " << k;
    }
    EXPECT_NEAR(step[2] / step[1], 2.0, 0.05);
    EXPECT_NEAR(step[3] / step[1], 3.0, 0.1);
}

// ------------------------------------------------------------------------------------------------------------
// C4 heater_stuck_on

TEST(PowerFaultSignature, StuckHeaterDrawsFullPowerHeatsTheBatteryAndReleasesAtTheEnd) {
    const double t_end = kOnset + 1800.0;  // the shortest duration the campaign uses (faults.yaml)
    const std::vector<Row> ref = run({}, kRun);
    const std::vector<Row> h = run({fault(FF_HEATER_STUCK_ON, CT_BATT_HEATER, 0.0, t_end)}, kRun);
    Spacecraft probe;
    const double heater = probe.thermal.p.heater_power;
    double t_max = -99.0, t_max_ref = -99.0;
    for (size_t k = 0; k < h.size(); ++k) {
        const Row& r = h[k];
        if (r.t > kOnset + 1.0 && r.t <= t_end) {  // one interval late
            ASSERT_EQ(r.load_power[LOAD_HEATER], heater) << r.t;
        }
        t_max = std::max(t_max, r.temp[TH_BATT]);
        t_max_ref = std::max(t_max_ref, ref[k].temp[TH_BATT]);
    }
    EXPECT_GT(t_max, (probe.cmd.heater_off_temp - 273.15) + 10.0);  // far above the 5 ... 10 degC thermostat band
    EXPECT_GT(t_max, t_max_ref + 2.0);
    EXPECT_LT(h.back().soc, ref.back().soc);
    // After the fault the thermostat is back in charge: the warm battery does not need the heater.
    EXPECT_EQ(at(h, t_end + 100.0).load_power[LOAD_HEATER], 0.0);
}

// ------------------------------------------------------------------------------------------------------------
// C5 payload_latchup

TEST(PowerFaultSignature, LatchupDrawsSeverityTimesBusVoltageAndHeatsThePayload) {
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, kRun, seed);
        for (double s : {0.3, 1.5}) {
            const std::vector<Row> l = run({fault(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, s)}, kRun, seed);
            // Extra load = s * V_bus at the voltage of the faulty run (P70 converts with the bus voltage EPS wrote).
            for (double t : {kOnset + 100.0, 2000.0, 5000.0}) {
                const double extra = at(l, t).load_power[LOAD_PAYLOAD] - at(ref, t).load_power[LOAD_PAYLOAD];
                EXPECT_NEAR(extra, s * at(l, t - 1.0).bus_voltage, 1e-9) << "seed " << seed << " t " << t;
            }
            EXPECT_GT(l.back().temp[TH_PAYLOAD], ref.back().temp[TH_PAYLOAD] + 10.0 * s) << "seed " << seed;
            EXPECT_GT(l.back().detector_temp, ref.back().detector_temp + 10.0 * s) << "seed " << seed;
            EXPECT_LT(l.back().soc, ref.back().soc - 0.03 * s) << "seed " << seed;
        }
    }
}

TEST(PowerFaultSignature, StrongLatchupCyclesSafeModeOnAnOrbitTimescale) {
    // PAYLOAD_MODEL's open question: does a latch-up that is still active make the spacecraft oscillate between SAFE
    // and NOMINAL? SAFE switches the payload off (no latch-up power), the battery recharges, SAFE is left above 60 %
    // SoC after 300 s, the payload powers up and the extra current returns. Measured: yes, but slowly - the cycle is
    // orbits long (hysteresis 0.30 / 0.60 SoC), and within a two-orbit dataset run there is no SAFE at all.
    const std::vector<Row> l = run({fault(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 1.5)}, 6.0 * kOrbit);
    std::vector<double> enter;
    for (size_t k = 1; k < l.size(); ++k) {
        if (l[k].mode == MODE_SAFE && l[k - 1].mode != MODE_SAFE) enter.push_back(l[k].t);
        if (l[k].mode == MODE_SAFE && l[k].t > (enter.empty() ? 0.0 : enter.back()) + 1.0) {
            ASSERT_EQ(l[k].pl_state, PL_OFF) << l[k].t;
            ASSERT_EQ(l[k].load_power[LOAD_PAYLOAD], 0.0) << l[k].t;  // SAFE clears the latch-up while it lasts
        }
    }
    ASSERT_GE(enter.size(), 2u);
    EXPECT_GT(enter.front(), kRun);                   // not within a two-orbit run
    EXPECT_GT(enter[1] - enter[0], kOrbit);           // a slow cycle, not chattering
}

// ------------------------------------------------------------------------------------------------------------
// C6 coating_degradation

TEST(PowerFaultSignature, CoatingDegradationWarmsTheFaceInProportionWithoutSaturating) {
    // +Z has the highest absorptance (0.88). Under the old alpha (1 + s) every s above 0.136 gave the same alpha = 1
    // and the same telemetry; with alpha + s (1 - alpha) the warming grows with s over the whole range.
    const std::vector<Row> ref = run({}, kRun);
    Spacecraft probe;
    const double alpha = probe.thermal.p.face_alpha[TH_PZ];
    auto t_pz = [](const Row& r) { return r.temp[TH_PZ]; };
    double warming[3] = {};
    const double sev[3] = {0.1, 0.2, 0.5};
    for (int i = 0; i < 3; ++i) {
        const std::vector<Row> c = run({fault(FF_COATING_DEGRADATION, CT_FACE_PZ, sev[i])}, kRun);
        // Direct solar on the face is exactly alpha' / alpha times the reference while the attitude is the same.
        const Row &r = at(ref, kOnset + 30.0), &f = at(c, kOnset + 30.0);
        EXPECT_NEAR(f.q_solar[TH_PZ] / r.q_solar[TH_PZ], (alpha + sev[i] * (1.0 - alpha)) / alpha, 1e-12);
        warming[i] = mean(c, kRun - kOrbit, kRun, t_pz) - mean(ref, kRun - kOrbit, kRun, t_pz);
    }
    EXPECT_GT(warming[0], 0.1);
    EXPECT_GT(warming[1], warming[0]);
    // -X never sees the Sun but sees Earth albedo and IR; its low-alpha VDA tape (0.12) triples its absorptance at
    // s = 0.3, the largest effect of the family (FAULT_SIGNATURES section 6: +3.4 K mean, +12.9 K peak).
    const std::vector<Row> mx = run({fault(FF_COATING_DEGRADATION, CT_FACE_MX, 0.3)}, kRun);
    auto t_mx = [](const Row& r) { return r.temp[TH_MX]; };
    EXPECT_GT(mean(mx, kRun - kOrbit, kRun, t_mx) - mean(ref, kRun - kOrbit, kRun, t_mx), 2.0);
    EXPECT_GT(warming[2], warming[1]);
    EXPECT_NEAR(warming[2] / warming[0], 5.0, 0.5);  // close to linear in s
}

TEST(PowerFaultSignature, CoatingRampBuildsUpAndCostsTheDeployableEtaT) {
    // faults.yaml samples C6 as a ramp. A quarter of the way the effect is small; after the ramp the deployable array
    // (cells at the +Z temperature) loses eta_T * dT of its power (eta_T < 0), measured before charge curtailment.
    const double ramp = 1800.0;
    const std::vector<Row> ref = run({}, 3800.0);
    const std::vector<Row> c = run({ramped(fault(FF_COATING_DEGRADATION, CT_FACE_PZ, 0.5), ramp)}, 3800.0);
    auto t_pz = [](const Row& r) { return r.temp[TH_PZ]; };
    const double early = at(c, kOnset + ramp / 4).temp[TH_PZ] - at(ref, kOnset + ramp / 4).temp[TH_PZ];
    const double late = mean(c, 3500.0, 3800.0, t_pz) - mean(ref, 3500.0, 3800.0, t_pz);
    EXPECT_GT(late, 0.3);
    EXPECT_LT(early, 0.25 * late);
    Spacecraft probe;
    const double eta_t = probe.eps.p.cell_eta_temp_coeff;
    auto dep = [](const Row& r) { return r.panel_power[PANEL_DEP]; };
    const double ratio = mean(c, 3500.0, 3800.0, dep) / mean(ref, 3500.0, 3800.0, dep);
    EXPECT_LT(ratio, 1.0);
    EXPECT_NEAR(ratio, 1.0 + eta_t * late, 2e-4);
}

// ------------------------------------------------------------------------------------------------------------
// The effect ends with the fault (C5; C4 above).

TEST(PowerFaultSignature, LatchupEffectEndsWithTheFault) {
    const double t_end = 2500.0;
    const std::vector<Row> ref = run({}, 3000.0);
    const std::vector<Row> l = run({fault(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 0.8, t_end)}, 3000.0);
    EXPECT_GT(at(l, t_end - 1.0).load_power[LOAD_PAYLOAD], at(ref, t_end - 1.0).load_power[LOAD_PAYLOAD] + 1.0);
    // EPS uses the demand one interval later: from t_end + 1 the payload load is the reference one again.
    for (double t = t_end + 1.0; t < 3000.0; t += 1.0)
        ASSERT_EQ(at(l, t).load_power[LOAD_PAYLOAD], at(ref, t).load_power[LOAD_PAYLOAD]) << t;
}
