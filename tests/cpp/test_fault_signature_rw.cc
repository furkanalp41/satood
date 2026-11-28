// C3 rw_friction: the coupling signature of a reaction-wheel friction fault (T21a, FI-02).
//
// Method (docs/notes/VV.md): same-seed counterfactual runs of the coupled Spacecraft. The run with the fault is
// compared with the run without it; every random draw is identical, so each difference comes from the fault.
// The severity is the friction multiplier, sampled from x5 ... x50 (configs/faults.yaml; the reason for that range
// is in docs/notes/FAULT_SIGNATURES.md).
//
// What the fault does, and what each test pins down:
//   friction torque xk on one wheel
//     -> its motor has to supply the extra torque: motor current up by (k - 1) |friction| / kt   (CurrentRises...)
//     -> the controller sees it as a constant disturbance: pointing error up, on that wheel's axis (Pointing...)
//     -> the ADCS draws the extra current from the bus, and the same power heats the wheel node   (Power...)
//   and what it does NOT do: the wheel speed does not drop (the momentum the wheels carry is set by the external
//   torques, not by the bearing), and at the top of the range the spacecraft stays out of SAFE.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <vector>

#include "common/include/attitude.hh"
#include "faults/include/FaultInjector.hh"
#include "system/include/Spacecraft.hh"

namespace {

constexpr double kOnset = 1200.0;  // s: the earliest onset the campaign uses (faults.yaml timing)
constexpr double kOrbit = 5677.0;  // s

struct Row {
    double t;
    double current[RW_COUNT], speed[RW_COUNT], friction[RW_COUNT];  // A (measured), rad/s (true), N*m (true)
    double true_err, fsw_err;  // deg: true attitude vs. target; the flight software's own estimate of it
    double p_adcs, heat_rw, t_rw, bus_voltage;
    int mode, target;
};

std::vector<Row> run(const std::vector<FaultSpec>& specs, double t_end, unsigned long long seed = 1,
                     double ltan_hours = 10.5) {
    Spacecraft sc;
    sc.set_seed(seed);
    sc.environment.ltan_hours = ltan_hours;
    for (const FaultSpec& s : specs) sc.injector.add(s);
    sc.init();
    EXPECT_EQ(sc.injector.n_rejected, 0);
    std::vector<Row> rows;
    auto push = [&] {
        Row r{};
        r.t = sc.time();
        for (int k = 0; k < RW_COUNT; ++k) {
            r.current[k] = sc.telemetry.value[CH_ADCS_RW1_CURRENT + k];
            r.speed[k] = sc.adcs_dyn.wheel_speed[k];
            r.friction[k] = sc.adcs_dyn.wheel_friction_torque[k];
        }
        r.true_err = satood::quat_error_angle(satood::Quat::from(sc.adcs_dyn.q_b_i),
                                              satood::Quat::from(sc.adcs_fsw.q_ref)) * 180.0 / M_PI;
        r.fsw_err = sc.telemetry.value[CH_ADCS_ATT_ERR] * 180.0 / M_PI;
        r.p_adcs = sc.eps.load_power[LOAD_ADCS];
        r.heat_rw = sc.power.heat_to_node[TH_RW];
        r.t_rw = sc.thermal.temp[TH_RW] - 273.15;
        r.bus_voltage = sc.power.bus_voltage;
        r.mode = sc.mode_manager.mode;
        r.target = sc.telemetry.fault_target;
        rows.push_back(r);
    };
    push();
    while (sc.time() < t_end - 1e-9) {
        sc.advance();
        if (sc.slow_frame()) push();
    }
    return rows;
}

FaultSpec friction(int wheel, double multiplier, double t_end = -1.0) {
    FaultSpec s;
    s.family = FF_RW_FRICTION;
    s.target = CT_RW1 + wheel;
    s.t_onset = kOnset;
    s.t_end = t_end;
    s.severity = multiplier;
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

// Mean of (faulty - reference) of f over the fault interval.
template <class F>
double shift(const std::vector<Row>& faulty, const std::vector<Row>& ref, F f) {
    const double t1 = faulty.back().t + 1.0;
    return mean(faulty, kOnset, t1, f) - mean(ref, kOnset, t1, f);
}

std::vector<unsigned long long> seeds() {
    const char* e = std::getenv("SATOOD_TEST_SEEDS");
    const int n = e ? std::atoi(e) : 1;
    std::vector<unsigned long long> out;
    for (int k = 1; k <= (n > 0 ? n : 1); ++k) out.push_back(static_cast<unsigned long long>(k));
    return out;
}

}  // namespace

TEST(RwFrictionSignature, MotorCurrentRisesByTheExtraFrictionTorqueOnThatWheelOnly) {
    // The motor has to supply the friction torque: with the friction multiplied by k the mean motor torque
    // grows by (k - 1) times the mean friction torque of the healthy wheel, and the current by that over kt.
    Spacecraft probe;
    const double kt = probe.adcs_dyn.wheel_kt;
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, 2.0 * kOrbit, seed);
        for (int wheel = 0; wheel < RW_COUNT; ++wheel) {
            const double k = 20.0;
            const std::vector<Row> rows = run({friction(wheel, k)}, 2.0 * kOrbit, seed);
            const double nominal_friction =
                mean(ref, kOnset, 1e9, [wheel](const Row& r) { return std::fabs(r.friction[wheel]); });
            const double predicted = (k - 1.0) * nominal_friction / kt;
            const double observed = shift(rows, ref, [wheel](const Row& r) { return r.current[wheel]; });
            EXPECT_GT(observed, 3.0e-3) << "seed " << seed << " wheel " << wheel;  // A: above a milliamp scale
            EXPECT_NEAR(observed / predicted, 1.0, 0.25) << "seed " << seed << " wheel " << wheel << " observed "
                                                         << observed << " predicted " << predicted;
            // The other two wheels keep their current within a fraction of the faulty wheel's change.
            for (int other = 0; other < RW_COUNT; ++other) {
                if (other == wheel) continue;
                const double d = shift(rows, ref, [other](const Row& r) { return r.current[other]; });
                EXPECT_LT(std::fabs(d), 0.25 * observed) << "seed " << seed << " wheel " << wheel << " other " << other;
            }
            EXPECT_EQ(rows[static_cast<size_t>(kOnset)].target, CT_RW1 + wheel);
        }
    }
}

TEST(RwFrictionSignature, WheelSpeedShowsNoUsableTrace) {
    // FAULT_MODEL used to list "wheel speed down" as part of the signature. There is no such trace to detect. The
    // wheels idle near zero momentum (mean |speed| about 3 rad/s) and reach some 400 rad/s only during slews; the
    // momentum they carry is set by the slew and the external torques, not by the bearing. At the top of the range
    // the mean |speed| moves by about one tachometer sigma (0.5 rad/s) and the slew peaks by a few percent.
    const std::vector<Row> ref = run({}, 2.0 * kOrbit);
    for (int wheel = 0; wheel < RW_COUNT; ++wheel) {
        const std::vector<Row> rows = run({friction(wheel, 50.0)}, 2.0 * kOrbit);
        double peak_ref = 0.0, peak = 0.0;
        for (size_t k = 0; k < rows.size(); ++k) {
            peak_ref = std::max(peak_ref, std::fabs(ref[k].speed[wheel]));
            peak = std::max(peak, std::fabs(rows[k].speed[wheel]));
        }
        const double d = shift(rows, ref, [wheel](const Row& r) { return std::fabs(r.speed[wheel]); });
        EXPECT_LT(std::fabs(d), 1.0) << "wheel " << wheel << " d|speed| " << d;   // rad/s: two tachometer sigmas
        EXPECT_GT(peak_ref, 100.0) << "wheel " << wheel;                           // the slews do spin the wheels up
        EXPECT_NEAR(peak, peak_ref, 0.10 * peak_ref) << "wheel " << wheel;         // the fault barely moves the peaks
    }
}

TEST(RwFrictionSignature, PointingErrorGrowsWithSeverityAndTheFlightSoftwareSeesIt) {
    // To the PD controller the extra friction is a constant disturbance torque: it is balanced by a standing
    // attitude offset. The offset grows with the multiplier, and the flight software's own error estimate
    // (adcs.att_err, a telemetry channel) shows it: this is the trace a detector can use.
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> ref = run({}, 2.0 * kOrbit, seed);
        for (int wheel = 0; wheel < RW_COUNT; ++wheel) {
            double previous = 0.0;
            for (double k : {5.0, 20.0, 50.0}) {
                const std::vector<Row> rows = run({friction(wheel, k)}, 2.0 * kOrbit, seed);
                const double d_true = shift(rows, ref, [](const Row& r) { return r.true_err; });
                const double d_fsw = shift(rows, ref, [](const Row& r) { return r.fsw_err; });
                EXPECT_GT(d_fsw, previous) << "seed " << seed << " wheel " << wheel << " x" << k;  // monotonic
                EXPECT_NEAR(d_fsw, d_true, 0.5 + 0.2 * std::fabs(d_true)) << "seed " << seed << " wheel " << wheel << " x" << k;
                previous = d_fsw;
            }
            EXPECT_GT(previous, 1.5) << "seed " << seed << " wheel " << wheel;  // deg at x50: clearly visible
        }
    }
}

TEST(RwFrictionSignature, TheExtraPowerIsDrawnFromTheBusAndHeatsTheWheelNode) {
    // ADCS -> EPS and ADCS -> thermal (ARCHITECTURE 4.4): the extra motor current is drawn at the bus voltage, and
    // the same power is deposited at the wheel node, which runs warmer.
    const std::vector<Row> ref = run({}, 2.0 * kOrbit);
    for (int wheel = 0; wheel < RW_COUNT; ++wheel) {
        const std::vector<Row> rows = run({friction(wheel, 50.0)}, 2.0 * kOrbit);
        const double d_current = shift(rows, ref, [wheel](const Row& r) { return r.current[wheel]; });
        const double d_power = shift(rows, ref, [](const Row& r) { return r.p_adcs; });
        const double d_heat = shift(rows, ref, [](const Row& r) { return r.heat_rw; });
        const double d_temp = shift(rows, ref, [](const Row& r) { return r.t_rw; });
        const double volts = mean(rows, kOnset, 1e9, [](const Row& r) { return r.bus_voltage; });
        EXPECT_GT(d_power, 0.05) << "wheel " << wheel;                                   // W
        EXPECT_NEAR(d_power / d_current, volts, 0.15 * volts) << "wheel " << wheel;      // P = I V_bus
        EXPECT_NEAR(d_heat, d_power, 0.02 * d_power) << "wheel " << wheel;               // all of it becomes heat there
        EXPECT_GT(d_temp, 0.1) << "wheel " << wheel;                                     // K
    }
}

TEST(RwFrictionSignature, TheWholeSeverityRangeStaysOutOfSafeMode) {
    // The upper end of the range (x50) is chosen so that the fault is clearly visible but the spacecraft keeps
    // operating: at x100 the pointing error on the Z wheel passes the 20 deg onboard limit and the mode manager
    // enters SAFE, which would make the top of the family a different kind of event.
    // Checked on the nominal plane and on LTAN 06:00, where the slews are largest (almost 180 deg).
    for (double ltan : {10.5, 6.0}) {
        for (int wheel = 0; wheel < RW_COUNT; ++wheel) {
            for (double k : {5.0, 50.0}) {
                for (const Row& r : run({friction(wheel, k)}, 2.0 * kOrbit, 1, ltan)) {
                    ASSERT_NE(r.mode, MODE_SAFE) << "LTAN " << ltan << " wheel " << wheel << " x" << k << " t " << r.t;
                }
            }
        }
    }
    int safe = 0;
    for (const Row& r : run({friction(RW_3, 100.0)}, 2.0 * kOrbit)) safe += r.mode == MODE_SAFE;
    EXPECT_GT(safe, 1000);  // s: beyond the range the fault does reach the mode manager
}

TEST(RwFrictionSignature, RampProfileBuildsTheEffectUpGradually) {
    // profile = ramp: the multiplier goes from 1 to its full value over p[0] seconds. The current shift during the
    // first third of a 3000 s ramp is well below the shift after the ramp has ended.
    FaultSpec ramp = friction(RW_1, 50.0);
    ramp.profile = FP_RAMP;
    ramp.p[0] = 3000.0;
    const std::vector<Row> ref = run({}, 2.0 * kOrbit), rows = run({ramp}, 2.0 * kOrbit);
    auto current = [](const Row& r) { return r.current[RW_1]; };
    const double early = mean(rows, kOnset, kOnset + 1000.0, current) - mean(ref, kOnset, kOnset + 1000.0, current);
    const double late = mean(rows, kOnset + 3000.0, 1e9, current) - mean(ref, kOnset + 3000.0, 1e9, current);
    EXPECT_GT(early, 0.0);
    EXPECT_LT(early, 0.4 * late);
    // After the ramp it is the step fault.
    const std::vector<Row> step = run({friction(RW_1, 50.0)}, 2.0 * kOrbit);
    const double step_late = mean(step, kOnset + 3000.0, 1e9, current) - mean(ref, kOnset + 3000.0, 1e9, current);
    EXPECT_NEAR(late, step_late, 0.1 * step_late);
}

TEST(RwFrictionSignature, TheEffectEndsWithTheFault) {
    // A transient friction fault (1200 ... 4000 s): after it ends the wheel current returns to the healthy level.
    const std::vector<Row> ref = run({}, 2.0 * kOrbit), rows = run({friction(RW_2, 50.0, 4000.0)}, 2.0 * kOrbit);
    auto current = [](const Row& r) { return r.current[RW_2]; };
    const double during = mean(rows, kOnset, 4000.0, current) - mean(ref, kOnset, 4000.0, current);
    const double after = mean(rows, 5000.0, 1e9, current) - mean(ref, 5000.0, 1e9, current);
    EXPECT_GT(during, 5.0e-3);
    EXPECT_LT(std::fabs(after), 0.1 * during);
}
