// FaultInjector (T20): the six sensor families, the component hooks, labels and the event list (FI-01 ... FI-07).
//
// Three kinds of test:
//  - unit tests on a synthetic MeasurementFrame / ComponentFaults: each family against a hand-computed value, the
//    half-open active interval, the 10 Hz / 1 Hz rule, validation;
//  - same-seed counterfactual runs of the coupled Spacecraft (the method of docs/notes/VV.md): a run with one
//    fault against the run without it. Every random draw of the models is identical, so each difference comes
//    from the fault. They show the closed-loop propagation (FI-04) and that nothing changes before the onset;
//  - neutrality (FI-07): a fault of neutral severity leaves every bit of the telemetry unchanged.
// docs/notes/FAULT_INJECTOR.md lists the mutations that these tests catch.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "common/include/attitude.hh"
#include "faults/include/FaultInjector.hh"
#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

namespace {

constexpr double kTwoOrbits = 11400.0;

double sigma(int channel) { return satood::kChannelMeta[channel].sigma_ref; }

// Bit equality: unlike ==, it tells -0.0 from +0.0 (and would tell two NaNs apart by payload).
bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

FaultSpec spec(int family, int target, double t_onset, double t_end, double severity, int id = 0) {
    FaultSpec s;
    s.id = id;
    s.family = family;
    s.target = target;
    s.t_onset = t_onset;
    s.t_end = t_end;
    s.severity = severity;
    return s;
}

FaultInjector injector(const std::vector<FaultSpec>& specs, unsigned long long seed = 1) {
    FaultInjector inj;
    inj.seed = seed;
    for (const FaultSpec& s : specs) inj.add(s);
    inj.init();
    return inj;
}

// The value a sensor fault adds to `y` when the sensor writes `y` in the frame at time t.
double delta(FaultInjector& inj, int channel, double t, double y) {
    MeasurementFrame m;
    m.value[channel] = y;
    inj.apply_sensor(t, m);
    return m.value[channel] - y;
}

// One row per second of a coupled run: the telemetry frame, its labels and the truth the tests look at.
struct Row {
    double t;
    double ch[CH_COUNT];
    int active, id, family, target;
    double severity;
    double true_err;  // deg, true attitude vs. the flight software's target
    double soc, soc_est, t_batt;
    int mode, pl_state;
};

std::vector<Row> run(const std::vector<FaultSpec>& specs, double t_end, unsigned long long seed = 1) {
    Spacecraft sc;
    sc.set_seed(seed);
    for (const FaultSpec& s : specs) sc.injector.add(s);
    sc.init();
    EXPECT_EQ(sc.injector.n_rejected, 0);
    std::vector<Row> rows;
    auto push = [&] {
        Row r{};
        r.t = sc.time();
        for (int c = 0; c < CH_COUNT; ++c) r.ch[c] = sc.telemetry.value[c];
        r.active = sc.telemetry.fault_active;
        r.id = sc.telemetry.fault_id;
        r.family = sc.telemetry.fault_family;
        r.target = sc.telemetry.fault_target;
        r.severity = sc.telemetry.fault_severity;
        r.true_err = satood::quat_error_angle(satood::Quat::from(sc.adcs_dyn.q_b_i),
                                              satood::Quat::from(sc.adcs_fsw.q_ref)) * 180.0 / M_PI;
        r.soc = sc.eps.soc;
        r.soc_est = sc.eps.soc_est;
        r.t_batt = sc.thermal.temp[TH_BATT] - 273.15;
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

// Number of channels whose telemetry differs between two runs in the rows with t0 <= t < t1.
int channels_differing(const std::vector<Row>& a, const std::vector<Row>& b, double t0, double t1) {
    int n = 0;
    for (int c = 0; c < CH_COUNT; ++c) {
        bool differs = false;
        for (size_t k = 0; k < a.size() && k < b.size(); ++k)
            if (a[k].t >= t0 && a[k].t < t1 && !same_bits(a[k].ch[c], b[k].ch[c])) differs = true;
        n += differs;
    }
    return n;
}

// Seeds for the tests that check a size: the default one, or 1 ... 20 with SATOOD_TEST_SEEDS=20 (the robustness
// sweep recorded in docs/notes/FAULT_INJECTOR.md).
std::vector<unsigned long long> seeds() {
    const char* e = std::getenv("SATOOD_TEST_SEEDS");
    const int n = e ? std::atoi(e) : 1;
    std::vector<unsigned long long> out;
    for (int k = 1; k <= (n > 0 ? n : 1); ++k) out.push_back(static_cast<unsigned long long>(k));
    return out;
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------
// Sensor families on a synthetic frame (FI-01, FI-03, FI-06).

TEST(FaultInjector, BiasAddsSeverityTimesSigmaInsideTheHalfOpenInterval) {
    FaultInjector inj = injector({spec(FF_BIAS, CH_ADCS_GYRO_X, 10.0, 20.0, -3.0)});
    const double y = 0.0123, expected = -3.0 * sigma(CH_ADCS_GYRO_X);
    EXPECT_EQ(delta(inj, CH_ADCS_GYRO_X, 9.9, y), 0.0);              // last frame before the onset
    EXPECT_DOUBLE_EQ(delta(inj, CH_ADCS_GYRO_X, 10.0, y), expected);  // the onset frame is faulty
    EXPECT_DOUBLE_EQ(delta(inj, CH_ADCS_GYRO_X, 15.3, y), expected);
    EXPECT_DOUBLE_EQ(delta(inj, CH_ADCS_GYRO_X, 19.9, y), expected);
    EXPECT_EQ(delta(inj, CH_ADCS_GYRO_X, 20.0, y), 0.0);              // t_end itself is healthy again
    EXPECT_EQ(delta(inj, CH_ADCS_GYRO_Y, 15.0, y), 0.0);              // other channels untouched
}

TEST(FaultInjector, NegativeEndTimeMeansUntilTheEndOfTheRun) {
    FaultInjector inj = injector({spec(FF_BIAS, CH_EPS_BUS_VOLTAGE, 100.0, -1.0, 2.0)});
    EXPECT_EQ(delta(inj, CH_EPS_BUS_VOLTAGE, 99.0, 8.0), 0.0);
    EXPECT_NEAR(delta(inj, CH_EPS_BUS_VOLTAGE, 1.0e6, 8.0), 2.0 * sigma(CH_EPS_BUS_VOLTAGE), 1e-12);
}

TEST(FaultInjector, DriftGrowsLinearlyBySeveritySigmaPer600Seconds) {
    FaultInjector inj = injector({spec(FF_DRIFT, CH_EPS_BATT_CURRENT, 1000.0, -1.0, 2.0)});
    const double s = sigma(CH_EPS_BATT_CURRENT);
    EXPECT_EQ(delta(inj, CH_EPS_BATT_CURRENT, 1000.0, 0.5), 0.0);  // starts at zero: no step at the onset
    EXPECT_NEAR(delta(inj, CH_EPS_BATT_CURRENT, 1300.0, 0.5), 2.0 * s * 0.5, 1e-15);
    EXPECT_NEAR(delta(inj, CH_EPS_BATT_CURRENT, 1600.0, 0.5), 2.0 * s, 1e-15);
    EXPECT_NEAR(delta(inj, CH_EPS_BATT_CURRENT, 4000.0, 0.5), 2.0 * s * 5.0, 1e-15);  // unbounded
}

TEST(FaultInjector, StuckHoldsTheValueWrittenAtTheOnsetAndReleasesAtTheEnd) {
    FaultInjector inj = injector({spec(FF_STUCK, CH_ADCS_MAG_Z, 5.0, 6.0, 0.0)});
    MeasurementFrame m;
    m.value[CH_ADCS_MAG_Z] = 1.0e-5;
    inj.apply_sensor(4.9, m);
    EXPECT_EQ(m.value[CH_ADCS_MAG_Z], 1.0e-5);
    m.value[CH_ADCS_MAG_Z] = 2.0e-5;  // the sensor's reading in the onset frame
    inj.apply_sensor(5.0, m);
    EXPECT_EQ(m.value[CH_ADCS_MAG_Z], 2.0e-5);
    for (int k = 1; k <= 9; ++k) {
        m.value[CH_ADCS_MAG_Z] = 2.0e-5 + k * 1.0e-6;  // the sensor keeps writing new readings ...
        inj.apply_sensor(5.0 + 0.1 * k, m);
        ASSERT_EQ(m.value[CH_ADCS_MAG_Z], 2.0e-5) << k;  // ... the frozen output does not move
    }
    m.value[CH_ADCS_MAG_Z] = 4.0e-5;
    inj.apply_sensor(6.0, m);
    EXPECT_EQ(m.value[CH_ADCS_MAG_Z], 4.0e-5);
    // A second occurrence would capture again (the state is reset when the fault is inactive).
}

TEST(FaultInjector, NoiseAddsIndependentGaussianDrawsOfSeveritySigma) {
    FaultInjector inj = injector({spec(FF_NOISE, CH_ADCS_GYRO_Y, 0.0, -1.0, 4.0)});
    const int n = 20000;
    double sum = 0.0, sum2 = 0.0, lag = 0.0, prev = 0.0;
    for (int k = 0; k < n; ++k) {
        const double d = delta(inj, CH_ADCS_GYRO_Y, 0.1 * k, 0.0);
        sum += d;
        sum2 += d * d;
        lag += d * prev;
        prev = d;
    }
    const double sd = 4.0 * sigma(CH_ADCS_GYRO_Y);
    EXPECT_NEAR(sum / n, 0.0, 4.0 * sd / std::sqrt(n));
    EXPECT_NEAR(std::sqrt(sum2 / n), sd, 0.03 * sd);
    EXPECT_NEAR(lag / n / (sd * sd), 0.0, 0.03);  // white: no correlation between consecutive samples
}

TEST(FaultInjector, ScaleIsAGainErrorAboutTheCalibrationPoint) {
    // y' = y + s (y - y_ref). y_ref = 0 for a rate, a field or a current; 25 degC for a temperature, where the
    // zero of the unit is arbitrary (configs/faults.yaml: scale_reference_by_unit).
    FaultInjector inj = injector({spec(FF_SCALE, CH_ADCS_GYRO_Z, 0.0, -1.0, 0.2, 0),
                                  spec(FF_SCALE, CH_TH_T_BATT, 0.0, -1.0, -0.4, 1)});
    EXPECT_EQ(satood::kChannelMeta[CH_ADCS_GYRO_Z].scale_ref, 0.0);
    EXPECT_EQ(satood::kChannelMeta[CH_TH_T_BATT].scale_ref, 25.0);
    EXPECT_NEAR(delta(inj, CH_ADCS_GYRO_Z, 1.0, 0.01), 0.2 * 0.01, 1e-15);
    EXPECT_NEAR(delta(inj, CH_ADCS_GYRO_Z, 1.1, -0.03), 0.2 * -0.03, 1e-15);
    EXPECT_EQ(delta(inj, CH_ADCS_GYRO_Z, 1.2, 0.0), 0.0);              // no error at the calibration point
    EXPECT_EQ(delta(inj, CH_TH_T_BATT, 2.0, 25.0), 0.0);
    EXPECT_NEAR(delta(inj, CH_TH_T_BATT, 3.0, 5.0), -0.4 * (5.0 - 25.0), 1e-12);  // reads warmer: 13 degC
}

TEST(FaultInjector, IntermittentCorruptsWholeSecondsWithProbabilityP) {
    FaultSpec s = spec(FF_INTERMITTENT, CH_ADCS_RW1_SPEED, 0.0, -1.0, 10.0);
    s.p[0] = 0.05;
    FaultInjector inj = injector({s});
    const double amp = 10.0 * sigma(CH_ADCS_RW1_SPEED);
    const int seconds = 40000;
    int hits = 0, plus = 0;
    for (int sec = 0; sec < seconds; ++sec) {
        const double first = delta(inj, CH_ADCS_RW1_SPEED, sec, 100.0);
        ASSERT_TRUE(first == 0.0 || std::fabs(std::fabs(first) - amp) < 1e-9) << sec;  // a spike of +-s sigma or nothing
        for (int k = 1; k < 10; ++k)  // the decision of a second holds for all its 0.1 s frames
            ASSERT_EQ(delta(inj, CH_ADCS_RW1_SPEED, sec + 0.1 * k, 100.0), first) << sec << " frame " << k;
        hits += first != 0.0;
        plus += first > 0.0;
    }
    const double p = 0.05, sd = std::sqrt(p * (1.0 - p) / seconds);
    EXPECT_NEAR(static_cast<double>(hits) / seconds, p, 4.0 * sd);
    EXPECT_NEAR(static_cast<double>(plus) / hits, 0.5, 4.0 * 0.5 / std::sqrt(hits));  // both signs, evenly
}

TEST(FaultInjector, IntermittentProbabilityZeroNeverHitsAndOneAlwaysHits) {
    FaultSpec never = spec(FF_INTERMITTENT, CH_ADCS_MAG_X, 0.0, -1.0, 8.0, 0);
    FaultSpec always = spec(FF_INTERMITTENT, CH_ADCS_MAG_Y, 0.0, -1.0, 8.0, 1);
    always.p[0] = 1.0;
    FaultInjector inj = injector({never, always});
    for (int sec = 0; sec < 500; ++sec) {
        ASSERT_EQ(delta(inj, CH_ADCS_MAG_X, sec, 1e-5), 0.0) << sec;
        ASSERT_NEAR(std::fabs(delta(inj, CH_ADCS_MAG_Y, sec, 1e-5)), 8.0 * sigma(CH_ADCS_MAG_Y), 1e-18) << sec;
    }
}

TEST(FaultInjector, ZeroSeverityKeepsEveryBitOfTheMeasurement) {
    // FI-07 at the level of one sample. The faults are applied as an added difference that is skipped when it
    // is zero: y + 0.0 would turn -0.0 into +0.0, and a gain written as (1 + s) (y - ref) + ref does not return
    // y in floating point even for s = 0.
    FaultSpec burst = spec(FF_INTERMITTENT, CH_ADCS_RW1_SPEED, 0.0, -1.0, 0.0, 4);
    burst.p[0] = 1.0;
    FaultInjector inj = injector({spec(FF_BIAS, CH_ADCS_GYRO_X, 0.0, -1.0, 0.0, 0),
                                  spec(FF_DRIFT, CH_ADCS_GYRO_Y, 0.0, -1.0, 0.0, 1),
                                  spec(FF_NOISE, CH_ADCS_GYRO_Z, 0.0, -1.0, 0.0, 2),
                                  spec(FF_SCALE, CH_TH_T_BATT, 0.0, -1.0, 0.0, 3), burst});
    ASSERT_EQ(inj.n_rejected, 0);
    for (double y : {-0.0, 0.0, 0.1, -7.3e-5, 12.345678901234567, 1.0e-300}) {
        for (int c : {CH_ADCS_GYRO_X, CH_ADCS_GYRO_Y, CH_ADCS_GYRO_Z, CH_TH_T_BATT, CH_ADCS_RW1_SPEED}) {
            MeasurementFrame m;
            m.value[c] = y;
            inj.apply_sensor(300.0, m);
            EXPECT_TRUE(same_bits(m.value[c], y)) << satood::kChannelMeta[c].name << " y = " << y;
        }
    }
}

// ------------------------------------------------------------------------------------------------------------
// 10 Hz and 1 Hz sensors.

TEST(FaultInjector, AOneHertzChannelIsModifiedOnlyInTheFrameItsSensorWroteIt) {
    // Thermal and EPS sensors write once per second; the injector runs every 0.1 s. An additive fault applied in
    // every frame would accumulate tenfold on the value that the sensor left in the frame.
    FaultInjector inj = injector({spec(FF_BIAS, CH_TH_T_BATT, 0.0, -1.0, 5.0)});
    MeasurementFrame m;
    for (int sec = 0; sec < 3; ++sec) {
        m.value[CH_TH_T_BATT] = 10.0 + sec;  // the thermal sensor writes at the whole second ...
        for (int k = 0; k < 10; ++k) {
            inj.apply_sensor(sec + 0.1 * k, m);  // ... and the injector runs in all ten frames
            ASSERT_DOUBLE_EQ(m.value[CH_TH_T_BATT], 10.0 + sec + 5.0 * sigma(CH_TH_T_BATT)) << sec << " frame " << k;
        }
    }
}

TEST(FaultInjector, FastChannelsAreExactlyTheOnesTheirSensorRewritesEveryFrame) {
    // The rule above rests on fast_channel(). Check it against the models: in a running spacecraft, watch which
    // sensor channels change between two consecutive frames when the second one is not a whole second.
    Spacecraft sc;
    std::vector<int> changed(CH_COUNT, 0);
    double previous[CH_COUNT];
    bool have = false;
    sc.sensor_fault_hook = [&](double, bool slow_frame, MeasurementFrame& m) {
        if (have && !slow_frame)
            for (int c = 0; c < CH_COUNT; ++c) changed[c] += m.value[c] != previous[c];
        for (int c = 0; c < CH_COUNT; ++c) previous[c] = m.value[c];
        have = true;
    };
    sc.init();
    sc.run_until(120.0);  // sunlit: the Sun sensor is live
    int fast = 0, targets = 0;
    for (int c = 0; c < CH_COUNT; ++c) {
        if (!FaultInjector::sensor_target(c)) continue;
        ++targets;
        fast += FaultInjector::fast_channel(c);
        EXPECT_EQ(changed[c] > 0, FaultInjector::fast_channel(c)) << satood::kChannelMeta[c].name;
    }
    EXPECT_EQ(targets, 38);  // the 39 sensor channels minus pl.detector_temp (written at P70, after the faults)
    EXPECT_EQ(fast, 15);     // gyro, magnetometer, Sun sensor, wheel tachometers and motor currents
}

// ------------------------------------------------------------------------------------------------------------
// Validation.

TEST(FaultInjector, InvalidSpecsAreRejectedAndNeverApplied) {
    FaultSpec ok = spec(FF_BIAS, CH_ADCS_GYRO_X, 10.0, 20.0, 5.0, 0);
    FaultSpec bad_family = spec(FF_COUNT, CH_ADCS_GYRO_X, 10.0, 20.0, 5.0, 1);
    FaultSpec not_a_sensor = spec(FF_BIAS, CH_FSW_MODE, 10.0, 20.0, 5.0, 2);
    FaultSpec written_after_p50 = spec(FF_BIAS, CH_PL_DETECTOR_TEMP, 10.0, 20.0, 5.0, 3);
    FaultSpec empty_interval = spec(FF_BIAS, CH_ADCS_GYRO_Y, 20.0, 20.0, 5.0, 4);
    FaultSpec bad_probability = spec(FF_INTERMITTENT, CH_ADCS_GYRO_Z, 10.0, 20.0, 5.0, 5);
    bad_probability.p[0] = 1.5;
    FaultSpec wrong_component = spec(FF_RW_FRICTION, CT_PANEL_PX, 10.0, 20.0, 5.0, 6);
    FaultSpec duplicate_id = spec(FF_BIAS, CH_ADCS_MAG_X, 10.0, 20.0, 5.0, 0);
    FaultInjector inj = injector({ok, bad_family, not_a_sensor, written_after_p50, empty_interval, bad_probability,
                                  wrong_component, duplicate_id});
    EXPECT_EQ(inj.n_rejected, 7);
    EXPECT_TRUE(inj.valid(0));
    for (int i = 1; i < 8; ++i) EXPECT_FALSE(inj.valid(i)) << i;

    MeasurementFrame m;
    inj.apply_sensor(15.0, m);
    for (int c = 0; c < CH_COUNT; ++c) EXPECT_EQ(m.value[c] != 0.0, c == CH_ADCS_GYRO_X) << c;
    ComponentFaults f;
    inj.apply_component(15.0, f);
    EXPECT_TRUE(f.is_neutral());
    TelemetryBus bus;
    inj.label(15.0, bus);
    EXPECT_EQ(bus.fault_id, 0);
    EXPECT_EQ(bus.fault_target, CH_ADCS_GYRO_X);
}

TEST(FaultInjector, ComponentSpecsAreValidatedToo) {
    FaultSpec ramp_without_time = spec(FF_SOLAR_DEGRADATION, CT_PANEL_PX, 10.0, -1.0, 0.3, 0);
    ramp_without_time.profile = FP_RAMP;
    FaultSpec more_than_all = spec(FF_SOLAR_DEGRADATION, CT_PANEL_PY, 10.0, -1.0, 1.2, 1);
    FaultSpec total_fade = spec(FF_BATTERY_FADE, CT_BATTERY, 10.0, -1.0, 1.0, 2);   // capacity 0: no battery left
    FaultSpec negative_current = spec(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 10.0, -1.0, -0.5, 3);
    FaultSpec not_finite = spec(FF_COATING_DEGRADATION, CT_FACE_PZ, 10.0, -1.0, NAN, 4);
    FaultSpec sensor_on_component = spec(FF_BIAS, CT_RW1, 10.0, -1.0, 1.0, 5);
    FaultSpec fine = spec(FF_RW_FRICTION, CT_RW3, 10.0, -1.0, 4.0, 6);
    FaultInjector inj = injector({ramp_without_time, more_than_all, total_fade, negative_current, not_finite,
                                  sensor_on_component, fine});
    EXPECT_EQ(inj.n_rejected, 6);
    EXPECT_TRUE(inj.valid(6));
}

TEST(FaultInjector, TheTableHoldsEightSpecs) {
    FaultInjector inj;
    for (int k = 0; k < FAULT_MAX_SPECS; ++k) EXPECT_EQ(inj.add(spec(FF_BIAS, CH_ADCS_GYRO_X, 1.0, 2.0, 1.0, k)), k);
    EXPECT_EQ(inj.add(spec(FF_BIAS, CH_ADCS_GYRO_X, 1.0, 2.0, 1.0, 99)), -1);
    EXPECT_EQ(inj.n_specs, FAULT_MAX_SPECS);
    EXPECT_EQ(inj.init(), 0);
}

// ------------------------------------------------------------------------------------------------------------
// Component hooks (FI-02 mapping; the signatures are tested in T21a / T21b).

TEST(FaultInjector, ComponentFamiliesWriteTheirHooks) {
    FaultInjector inj = injector({
        spec(FF_SOLAR_DEGRADATION, CT_PANEL_DEP, 100.0, 200.0, 0.4, 0),
        spec(FF_BATTERY_FADE, CT_BATTERY, 100.0, 200.0, 0.2, 1),
        spec(FF_RW_FRICTION, CT_RW2, 100.0, 200.0, 5.0, 2),
        spec(FF_HEATER_STUCK_ON, CT_BATT_HEATER, 100.0, 200.0, 0.0, 3),
        spec(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 100.0, 200.0, 0.8, 4),
        spec(FF_COATING_DEGRADATION, CT_FACE_MX, 100.0, 200.0, 0.3, 5),
    });
    ASSERT_EQ(inj.n_rejected, 0);
    ComponentFaults f;
    inj.apply_component(99.0, f);
    EXPECT_TRUE(f.is_neutral());
    inj.apply_component(100.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_DEP], 0.6);
    EXPECT_DOUBLE_EQ(f.batt_capacity_mult, 0.8);
    EXPECT_DOUBLE_EQ(f.batt_rint_mult, 1.0 + inj.battery_rint_per_fade * 0.2);
    EXPECT_DOUBLE_EQ(f.rw_friction_mult[1], 5.0);
    EXPECT_EQ(f.heater_stuck_on, 1);
    EXPECT_DOUBLE_EQ(f.payload_extra_current, 0.8);
    EXPECT_DOUBLE_EQ(f.face_alpha_darkening[TH_MX], 0.3);
    // Everything else stays neutral.
    for (int k = 0; k < PANEL_COUNT; ++k) EXPECT_EQ(f.panel_eta_mult[k], k == PANEL_DEP ? 0.6 : 1.0) << k;
    for (int k = 0; k < RW_COUNT; ++k) EXPECT_EQ(f.rw_friction_mult[k], k == 1 ? 5.0 : 1.0) << k;
    for (int k = 0; k < TH_FACE_COUNT; ++k) EXPECT_EQ(f.face_alpha_darkening[k], k == TH_MX ? 0.3 : 0.0) << k;
    // The hooks are rewritten every second: when the faults end, nothing stale is left behind.
    inj.apply_component(200.0, f);
    EXPECT_TRUE(f.is_neutral());
}

TEST(FaultInjector, RampProfileReachesFullSeverityAfterTheRampTime) {
    FaultSpec panel = spec(FF_SOLAR_DEGRADATION, CT_PANEL_PX, 1000.0, -1.0, 0.5, 0);
    panel.profile = FP_RAMP;
    panel.p[0] = 400.0;
    FaultSpec wheel = spec(FF_RW_FRICTION, CT_RW1, 1000.0, -1.0, 9.0, 1);  // the multiplier ramps from 1 to 9
    wheel.profile = FP_RAMP;
    wheel.p[0] = 400.0;
    FaultInjector inj = injector({panel, wheel});
    ComponentFaults f;
    inj.apply_component(1000.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_PX], 1.0);
    EXPECT_DOUBLE_EQ(f.rw_friction_mult[0], 1.0);
    inj.apply_component(1100.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_PX], 1.0 - 0.5 * 0.25);
    EXPECT_DOUBLE_EQ(f.rw_friction_mult[0], 1.0 + 8.0 * 0.25);
    inj.apply_component(1400.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_PX], 0.5);
    EXPECT_DOUBLE_EQ(f.rw_friction_mult[0], 9.0);
    inj.apply_component(5000.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_PX], 0.5);  // held after the ramp
}

// The tests below close the gaps the #77 mutation review found (T21b): ramps of C2, C5 and C6, per-face and
// per-panel indexing, the battery resistance factor as a number, and the C6 combination rule.

TEST(FaultInjector, BatteryLatchupAndCoatingRampToFullSeverityToo) {
    auto ramp = [](FaultSpec s) {
        s.profile = FP_RAMP;
        s.p[0] = 400.0;
        return s;
    };
    FaultInjector inj = injector({ramp(spec(FF_BATTERY_FADE, CT_BATTERY, 1000.0, -1.0, 0.2, 0)),
                                  ramp(spec(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 1000.0, -1.0, 0.8, 1)),
                                  ramp(spec(FF_COATING_DEGRADATION, CT_FACE_PZ, 1000.0, -1.0, 0.4, 2))});
    ASSERT_EQ(inj.n_rejected, 0);
    ComponentFaults f;
    inj.apply_component(1100.0, f);  // a quarter of the ramp
    EXPECT_DOUBLE_EQ(f.batt_capacity_mult, 1.0 - 0.2 * 0.25);
    EXPECT_DOUBLE_EQ(f.batt_rint_mult, 1.0 + 2.0 * 0.2 * 0.25);
    EXPECT_DOUBLE_EQ(f.payload_extra_current, 0.8 * 0.25);
    EXPECT_DOUBLE_EQ(f.face_alpha_darkening[TH_PZ], 0.4 * 0.25);
    inj.apply_component(1400.0, f);  // ramp complete
    EXPECT_DOUBLE_EQ(f.batt_capacity_mult, 0.8);
    EXPECT_DOUBLE_EQ(f.payload_extra_current, 0.8);
    EXPECT_DOUBLE_EQ(f.face_alpha_darkening[TH_PZ], 0.4);
}

TEST(FaultInjector, BatteryResistanceGrowsByTwiceTheCapacityLoss) {
    // k = 2 is a design value (literature: roughly 1 ... 4 depending on ageing mode; FAULT_SIGNATURES section 3).
    // Checked as a number so that a changed default cannot pass unnoticed.
    FaultInjector inj = injector({spec(FF_BATTERY_FADE, CT_BATTERY, 0.0, -1.0, 0.3, 0)});
    EXPECT_EQ(inj.battery_rint_per_fade, 2.0);
    ComponentFaults f;
    inj.apply_component(1.0, f);
    EXPECT_DOUBLE_EQ(f.batt_capacity_mult, 0.7);
    EXPECT_DOUBLE_EQ(f.batt_rint_mult, 1.6);
}

TEST(FaultInjector, EachFaceAndEachPanelTargetHitsOnlyItself) {
    for (int face = 0; face < TH_FACE_COUNT; ++face) {
        FaultInjector inj = injector({spec(FF_COATING_DEGRADATION, CT_FACE_PX + face, 0.0, -1.0, 0.5, 0)});
        ComponentFaults f;
        inj.apply_component(1.0, f);
        for (int k = 0; k < TH_FACE_COUNT; ++k)
            EXPECT_EQ(f.face_alpha_darkening[k], k == face ? 0.5 : 0.0) << "target face " << face << ", face " << k;
    }
    for (int panel = 0; panel < PANEL_COUNT; ++panel) {
        FaultInjector inj = injector({spec(FF_SOLAR_DEGRADATION, CT_PANEL_PX + panel, 0.0, -1.0, 0.5, 0)});
        ComponentFaults f;
        inj.apply_component(1.0, f);
        for (int k = 0; k < PANEL_COUNT; ++k)
            EXPECT_EQ(f.panel_eta_mult[k], k == panel ? 0.5 : 1.0) << "target panel " << panel << ", panel " << k;
    }
}

TEST(FaultInjector, CoatingDarkeningCombinesAndStaysAFraction) {
    // Two faults on one face: 1 - (1 - 0.5)(1 - 0.2) = 0.6, never above 1. Severity above 1 is rejected.
    FaultInjector inj = injector({spec(FF_COATING_DEGRADATION, CT_FACE_PY, 0.0, -1.0, 0.5, 0),
                                  spec(FF_COATING_DEGRADATION, CT_FACE_PY, 0.0, -1.0, 0.2, 1)});
    ComponentFaults f;
    inj.apply_component(1.0, f);
    EXPECT_DOUBLE_EQ(f.face_alpha_darkening[TH_PY], 0.6);
    FaultInjector bad = injector({spec(FF_COATING_DEGRADATION, CT_FACE_PZ, 0.0, -1.0, 1.2, 0)});
    EXPECT_EQ(bad.n_rejected, 1);
}

TEST(FaultInjector, TwoFaultsOnTheSameComponentCombine) {
    FaultInjector inj = injector({spec(FF_SOLAR_DEGRADATION, CT_PANEL_PY, 0.0, -1.0, 0.5, 0),
                                  spec(FF_SOLAR_DEGRADATION, CT_PANEL_PY, 0.0, -1.0, 0.2, 1)});
    ComponentFaults f;
    inj.apply_component(1.0, f);
    EXPECT_DOUBLE_EQ(f.panel_eta_mult[PANEL_PY], 0.5 * 0.8);
}

// ------------------------------------------------------------------------------------------------------------
// Labels and the event list (FI-05).

TEST(FaultInjector, LabelReportsTheActiveFaultAndIsNeutralOtherwise) {
    FaultInjector inj = injector({spec(FF_NOISE, CH_ADCS_MAG_Y, 50.0, 60.0, 2.5, 7)});
    TelemetryBus bus;
    for (double t : {0.0, 49.0, 60.0, 61.0, 1000.0}) {
        bus.fault_active = 9;  // stale values must be overwritten
        inj.label(t, bus);
        EXPECT_EQ(bus.fault_active, 0) << t;
        EXPECT_EQ(bus.fault_id, -1) << t;
        EXPECT_EQ(bus.fault_family, FF_NONE) << t;
        EXPECT_EQ(bus.fault_target, -1) << t;
        EXPECT_EQ(bus.fault_severity, 0.0) << t;
    }
    for (double t : {50.0, 55.0, 59.0}) {
        inj.label(t, bus);
        EXPECT_EQ(bus.fault_active, 1) << t;
        EXPECT_EQ(bus.fault_id, 7) << t;
        EXPECT_EQ(bus.fault_family, FF_NOISE) << t;
        EXPECT_EQ(bus.fault_target, CH_ADCS_MAG_Y) << t;
        EXPECT_EQ(bus.fault_severity, 2.5) << t;
    }
}

TEST(FaultInjector, WithSeveralActiveFaultsTheLabelIsTheEarliestOnset) {
    // Listed out of order on purpose: the label follows the onset time, not the position in the table.
    FaultInjector inj = injector({spec(FF_BIAS, CH_ADCS_GYRO_X, 300.0, 500.0, 1.0, 10),
                                  spec(FF_RW_FRICTION, CT_RW1, 100.0, 400.0, 3.0, 11)});
    TelemetryBus bus;
    inj.label(200.0, bus);
    EXPECT_EQ(bus.fault_id, 11);
    EXPECT_EQ(bus.fault_target, CT_RW1);  // component targets start at 100: no clash with channel ids
    inj.label(350.0, bus);
    EXPECT_EQ(bus.fault_id, 11);          // both active: the one that started first
    inj.label(450.0, bus);
    EXPECT_EQ(bus.fault_id, 10);          // the first has ended
    inj.label(500.0, bus);
    EXPECT_EQ(bus.fault_active, 0);
}

TEST(FaultInjector, EventListNamesEveryValidFaultAndClipsTheEndToTheRun) {
    FaultSpec ramp = spec(FF_COATING_DEGRADATION, CT_FACE_PZ, 2000.0, -1.0, 0.25, 1);
    ramp.profile = FP_RAMP;
    ramp.p[0] = 900.0;
    FaultInjector inj = injector({spec(FF_STUCK, CH_TH_T_OBC, 1500.0, 1800.0, 0.0, 0), ramp,
                                  spec(FF_BIAS, CH_COM_TX_ON, 1.0, 2.0, 1.0, 2),     // rejected: not listed
                                  spec(FF_BIAS, CH_TH_T_PX, 9000.0, 20000.0, -2.0, 3)});  // ends after the run
    ASSERT_EQ(inj.n_rejected, 1);
    const std::string json = inj.events_json(11400.0);
    EXPECT_NE(json.find("\"fault_id\": 0, \"family\": \"stuck\", \"family_code\": 3, \"target\": \"th.t_obc\", "
                        "\"target_id\": 41, \"t_onset\": 1500, \"t_end\": 1800, \"severity\": 0"), std::string::npos) << json;
    EXPECT_NE(json.find("\"fault_id\": 1, \"family\": \"coating_degradation\", \"family_code\": 12, "
                        "\"target\": \"face_pz\", \"target_id\": 114, \"t_onset\": 2000, \"t_end\": 11400, "
                        "\"severity\": 0.25, \"profile\": \"ramp\", \"p\": [900, 0, 0, 0]"), std::string::npos) << json;
    EXPECT_NE(json.find("\"fault_id\": 3, \"family\": \"bias\", \"family_code\": 1, \"target\": \"th.t_px\", "
                        "\"target_id\": 34, \"t_onset\": 9000, \"t_end\": 11400, \"severity\": -2"), std::string::npos) << json;
    EXPECT_EQ(json.find("com.tx_on"), std::string::npos);
    EXPECT_EQ(injector({}).events_json(100.0), "[]\n");
    // A fault that would start after the end of the run was never active: it is not an event of this run.
    EXPECT_EQ(inj.events_json(1500.0), "[]\n");  // the earliest onset above is 1500 s
    EXPECT_NE(inj.events_json(1501.0).find("\"fault_id\": 0"), std::string::npos);
    EXPECT_EQ(inj.events_json(1501.0).find("\"fault_id\": 1"), std::string::npos);

    // write_events: the same text in the file; no path, no file.
    const std::string path = ::testing::TempDir() + "satood_events_test.json";
    inj.events_path = path;
    ASSERT_TRUE(inj.write_events(11400.0));
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    EXPECT_EQ(text.str(), json);
    std::remove(path.c_str());
    inj.events_path = "/nonexistent-directory/events.json";
    EXPECT_FALSE(inj.write_events(11400.0));
    inj.events_path.clear();
    EXPECT_TRUE(inj.write_events(11400.0));
}

// ------------------------------------------------------------------------------------------------------------
// Determinism (ARCHITECTURE 4.5).

TEST(FaultInjector, DrawsDependOnTheSeedAndTheFaultIdOnly) {
    auto draws = [](unsigned long long seed, std::vector<FaultSpec> specs, int index) {
        FaultInjector inj = injector(specs, seed);
        std::vector<double> out;
        for (int k = 0; k < 200; ++k) out.push_back(delta(inj, specs[index].target, 0.1 * k, 0.0));
        return out;
    };
    const FaultSpec noise = spec(FF_NOISE, CH_ADCS_GYRO_X, 0.0, -1.0, 3.0, 5);
    const FaultSpec other = spec(FF_NOISE, CH_ADCS_MAG_X, 0.0, -1.0, 3.0, 6);
    FaultSpec burst = spec(FF_INTERMITTENT, CH_ADCS_RW3_SPEED, 0.0, -1.0, 9.0, 7);
    burst.p[0] = 0.5;
    const std::vector<double> alone = draws(1, {noise}, 0);
    EXPECT_EQ(draws(1, {noise}, 0), alone);                       // same seed: same sequence
    EXPECT_EQ(draws(1, {other, burst, noise}, 2), alone);         // other faults in the table do not disturb it
    EXPECT_NE(draws(2, {noise}, 0), alone);                       // another seed: another sequence
    FaultSpec renamed = noise;
    renamed.id = 8;
    EXPECT_NE(draws(1, {renamed}, 0), alone);                     // another id: another substream
}

TEST(FaultInjectorSystem, SameSeedSameFaultsGiveTheSameRun) {
    FaultSpec burst = spec(FF_INTERMITTENT, CH_ADCS_GYRO_Z, 300.0, 900.0, 15.0, 1);
    burst.p[0] = 0.05;
    const std::vector<FaultSpec> specs = {spec(FF_NOISE, CH_ADCS_MAG_X, 200.0, 800.0, 5.0, 0), burst};
    const std::vector<Row> a = run(specs, 1000.0), b = run(specs, 1000.0), c = run(specs, 1000.0, 2);
    ASSERT_EQ(a.size(), b.size());
    bool differs = false;
    for (size_t k = 0; k < a.size(); ++k) {
        for (int ch = 0; ch < CH_COUNT; ++ch) {
            ASSERT_TRUE(same_bits(a[k].ch[ch], b[k].ch[ch])) << a[k].t << " ch " << ch;
            differs |= !same_bits(a[k].ch[ch], c[k].ch[ch]);
        }
    }
    EXPECT_TRUE(differs);
}

// ------------------------------------------------------------------------------------------------------------
// Neutrality (FI-07): the injector's presence alone changes nothing.

TEST(FaultInjectorSystem, NeutralSeverityLeavesTwoOrbitsBitIdentical) {
    // Severity 0 for every family that has one; for rw_friction the neutral severity is 1 (the severity is the
    // multiplier itself). stuck and heater_stuck_on have no severity: see the next test.
    FaultSpec burst = spec(FF_INTERMITTENT, CH_ADCS_RW2_SPEED, 1200.0, -1.0, 0.0);
    burst.p[0] = 0.05;
    FaultSpec ramp = spec(FF_COATING_DEGRADATION, CT_FACE_PZ, 1200.0, -1.0, 0.0);
    ramp.profile = FP_RAMP;
    ramp.p[0] = 600.0;
    const std::vector<FaultSpec> neutral = {
        spec(FF_BIAS, CH_ADCS_GYRO_X, 1200.0, -1.0, 0.0),
        spec(FF_DRIFT, CH_EPS_BATT_CURRENT, 1200.0, -1.0, 0.0),
        spec(FF_NOISE, CH_ADCS_MAG_Y, 1200.0, -1.0, 0.0),
        spec(FF_SCALE, CH_TH_T_BATT, 1200.0, -1.0, 0.0),
        burst,
        spec(FF_SOLAR_DEGRADATION, CT_PANEL_DEP, 1200.0, -1.0, 0.0),
        spec(FF_BATTERY_FADE, CT_BATTERY, 1200.0, -1.0, 0.0),
        spec(FF_RW_FRICTION, CT_RW1, 1200.0, -1.0, 1.0),
        spec(FF_PAYLOAD_LATCHUP, CT_PAYLOAD, 1200.0, -1.0, 0.0),
        ramp,
    };
    const std::vector<Row> ref = run({}, kTwoOrbits);
    for (const FaultSpec& s : neutral) {
        const std::vector<Row> rows = run({s}, kTwoOrbits);
        ASSERT_EQ(rows.size(), ref.size());
        int labelled = 0;
        for (size_t k = 0; k < rows.size(); ++k) {
            for (int c = 0; c < CH_COUNT; ++c)
                ASSERT_TRUE(same_bits(rows[k].ch[c], ref[k].ch[c]))
                    << satood::kFaultFamilyMeta[s.family].name << " t = " << rows[k].t << " " << satood::kChannelMeta[c].name;
            labelled += rows[k].active;
        }
        // The label still says that a root cause is declared: neutrality is about the telemetry.
        EXPECT_EQ(labelled, static_cast<int>(kTwoOrbits - 1200.0) + 1) << satood::kFaultFamilyMeta[s.family].name;
    }
}

TEST(FaultInjectorSystem, AFaultOutsideTheRunLeavesItBitIdentical) {
    // For the families without a severity (stuck, heater_stuck_on) and for any other: a fault that never becomes
    // active is as good as no fault, labels included.
    const std::vector<Row> ref = run({}, 3000.0);
    for (const FaultSpec& s : {spec(FF_STUCK, CH_TH_T_BATT, 5000.0, 6000.0, 0.0),
                               spec(FF_HEATER_STUCK_ON, CT_BATT_HEATER, 5000.0, 6000.0, 0.0),
                               spec(FF_NOISE, CH_ADCS_GYRO_X, 5000.0, -1.0, 6.0)}) {
        const std::vector<Row> rows = run({s}, 3000.0);
        for (size_t k = 0; k < rows.size(); ++k) {
            for (int c = 0; c < CH_COUNT; ++c) ASSERT_TRUE(same_bits(rows[k].ch[c], ref[k].ch[c])) << rows[k].t;
            ASSERT_EQ(rows[k].active, 0) << rows[k].t;
            ASSERT_EQ(rows[k].id, -1) << rows[k].t;
        }
    }
}

// ------------------------------------------------------------------------------------------------------------
// Timing of fault and label in the telemetry (FI-05; docs/INTERFACES.md: the row at t shows the state at t).

TEST(FaultInjectorSystem, EverySensorFamilyStartsInTheOnsetRowAndIsLabelledInTheSameRows) {
    const double t_on = 1500.0, t_off = 1800.0;
    FaultSpec burst = spec(FF_INTERMITTENT, CH_ADCS_RW1_SPEED, t_on, t_off, 12.0);
    burst.p[0] = 1.0;  // every second, so that the onset row is certainly hit
    const std::vector<FaultSpec> faults = {
        spec(FF_BIAS, CH_ADCS_MAG_X, t_on, t_off, 6.0),
        spec(FF_NOISE, CH_EPS_BUS_VOLTAGE, t_on, t_off, 5.0),
        spec(FF_SCALE, CH_EPS_SA_DEP_CURRENT, t_on, t_off, -0.3),
        burst,
        spec(FF_DRIFT, CH_TH_T_OBC, t_on, t_off, 3.0),   // zero at the onset: first visible one second later
        spec(FF_STUCK, CH_TH_T_PX, t_on, t_off, 0.0),    // holds the onset reading: first visible one second later
    };
    const std::vector<Row> ref = run({}, 2000.0);
    for (const FaultSpec& s : faults) {
        const std::vector<Row> rows = run({s}, 2000.0);
        const char* name = satood::kFaultFamilyMeta[s.family].name;
        const double first_visible = (s.family == FF_DRIFT || s.family == FF_STUCK) ? t_on + 1.0 : t_on;
        for (size_t k = 0; k < rows.size(); ++k) {
            const Row& r = rows[k];
            // Label: exactly the half-open interval, with the spec's fields.
            ASSERT_EQ(r.active, r.t >= t_on && r.t < t_off) << name << " t = " << r.t;
            if (r.active) {
                ASSERT_EQ(r.family, s.family) << name;
                ASSERT_EQ(r.target, s.target) << name;
                ASSERT_EQ(r.severity, s.severity) << name;
                ASSERT_EQ(r.id, 0) << name;
            }
            // Before the onset the faulty run IS the nominal run: all fifty channels, every bit.
            if (r.t < t_on) {
                for (int c = 0; c < CH_COUNT; ++c) ASSERT_TRUE(same_bits(r.ch[c], ref[k].ch[c])) << name << " " << r.t;
            }
            // The target channel is corrupted from the first row the family can show in, not a second later.
            if (r.t == first_visible) {
                ASSERT_FALSE(same_bits(r.ch[s.target], ref[k].ch[s.target])) << name;
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------------------
// Closed loop (FI-04): the fault is applied before the flight software, so it propagates.

TEST(FaultInjectorSystem, GyroBiasTurnsTheSpacecraftAndReachesMostChannels) {
    // A 10 sigma gyro bias (2e-3 rad/s) from t = 1000 s to 1600 s. Both effects go through the estimator:
    //  1. Onset in sunlight. The estimator integrates the biased rate and the controller follows the wrong
    //     attitude: the TRUE pointing error rises by about 2.5 deg within a minute. With the Sun sensor valid the
    //     estimator learns the bias, and four minutes after the onset the error is back within half a degree.
    //  2. End of the fault in eclipse (the eclipse starts at 1356 s). The learned bias is now wrong and cannot
    //     be unlearned without the Sun sensor: the error grows to about ten degrees in the next five minutes.
    // So a ten-minute sensor fault leaves a larger and longer trace when it ends than when it starts. Through
    // attitude the wheels, torquers, panel currents, temperatures and loads change too.
    for (unsigned long long seed : seeds()) {
        const FaultSpec s = spec(FF_BIAS, CH_ADCS_GYRO_X, 1000.0, 1600.0, 10.0);
        const std::vector<Row> ref = run({}, 1900.0, seed), rows = run({s}, 1900.0, seed);
        double onset_peak = 0.0, learned = 0.0, after_end = 0.0, wheel = 0.0;
        for (size_t k = 1000; k < rows.size(); ++k) {
            const double d = rows[k].true_err - ref[k].true_err;
            if (rows[k].t <= 1120.0) onset_peak = std::max(onset_peak, d);
            if (rows[k].t >= 1240.0 && rows[k].t < 1356.0) learned = std::max(learned, std::fabs(d));
            if (rows[k].t >= 1600.0) after_end = std::max(after_end, d);
            wheel = std::max(wheel, std::fabs(rows[k].ch[CH_ADCS_RW1_SPEED] - ref[k].ch[CH_ADCS_RW1_SPEED]));
        }
        EXPECT_GT(onset_peak, 1.5) << "seed " << seed;   // deg (measured 2.5 for seed 1)
        EXPECT_LT(onset_peak, 5.0) << "seed " << seed;
        EXPECT_LT(learned, 0.5) << "seed " << seed;      // the bias has been learned
        EXPECT_GT(after_end, 5.0) << "seed " << seed;    // deg (measured about 10)
        EXPECT_LT(after_end, 20.0) << "seed " << seed;
        EXPECT_GT(wheel, 5.0) << "seed " << seed;        // rad/s
        EXPECT_GE(channels_differing(rows, ref, 1000.0, 1900.0), 30) << "seed " << seed;  // of 50
        EXPECT_EQ(channels_differing(rows, ref, 0.0, 1000.0), 0) << "seed " << seed;
    }
}

TEST(FaultInjectorSystem, BatteryCurrentDriftCorruptsTheChargeEstimateButNotTheBattery) {
    // The coulomb counter integrates the MEASURED battery current (P60, after the fault phase). A drift of
    // s sigma per 600 s adds  s sigma T^2 / (2 * 600 * C)  to the state-of-charge estimate after T seconds.
    // The battery itself is untouched: as long as the mode manager does not react, the true state of charge
    // stays bit-identical to the nominal run. (The window ends in the first eclipse, where the battery is
    // discharging: near full charge the estimate would saturate at 1 and hide part of the error.)
    for (unsigned long long seed : seeds()) {
        const double t_on = 1200.0, t_end = 3400.0, severity = 4.0;
        const std::vector<Row> ref = run({}, t_end, seed);
        const std::vector<Row> rows = run({spec(FF_DRIFT, CH_EPS_BATT_CURRENT, t_on, -1.0, severity)}, t_end, seed);
        Spacecraft probe;
        const double span = t_end - t_on;
        const double predicted = severity * sigma(CH_EPS_BATT_CURRENT) * span * span / (2.0 * 600.0 * probe.eps.p.counter_capacity);
        const double observed = (rows.back().soc_est - rows.back().soc) - (ref.back().soc_est - ref.back().soc);
        EXPECT_GT(predicted, 0.008) << "seed " << seed;  // almost 1 % of charge after 37 minutes, growing as T^2
        EXPECT_LT(rows.back().soc_est, 0.99) << "seed " << seed;  // not saturated
        EXPECT_NEAR(observed, predicted, 0.01 * predicted) << "seed " << seed;
        for (size_t k = 0; k < rows.size(); ++k) {
            ASSERT_TRUE(same_bits(rows[k].soc, ref[k].soc)) << "seed " << seed << " t = " << rows[k].t;
            ASSERT_EQ(rows[k].mode, ref[k].mode) << "seed " << seed << " t = " << rows[k].t;
        }
    }
}

TEST(FaultInjectorSystem, ThermistorBiasPutsAHealthySpacecraftInSafeMode) {
    // +50 degC on the battery thermistor (500 sigma): the reading passes the onboard limit (45 degC), the mode
    // manager enters SAFE after its 60 s persistence and switches the payload off. The battery stays cool.
    for (unsigned long long seed : seeds()) {
        const std::vector<Row> rows = run({spec(FF_BIAS, CH_TH_T_BATT, 2000.0, -1.0, 500.0)}, 2400.0, seed);
        double t_safe = -1.0;
        for (const Row& r : rows) {
            if (t_safe < 0.0 && r.mode == MODE_SAFE) t_safe = r.t;
            ASSERT_LT(r.t_batt, 30.0) << "seed " << seed << " t = " << r.t;   // truth
            if (r.t < 2000.0) {
                ASSERT_NE(r.mode, MODE_SAFE) << "seed " << seed << " t = " << r.t;
            }
        }
        EXPECT_EQ(t_safe, 2060.0) << "seed " << seed;
        EXPECT_GT(rows.back().ch[CH_TH_T_BATT], 45.0) << "seed " << seed;      // measurement
        EXPECT_EQ(rows.back().pl_state, PL_OFF) << "seed " << seed;
    }
}

TEST(FaultInjectorSystem, AFaultOnATelemetryOnlySensorStaysInItsChannel) {
    // The contrast to the three tests above: the flight software does not read the +X panel current, so the
    // same kind of fault changes that one channel and nothing else. Propagation is a property of the loop.
    const std::vector<Row> ref = run({}, 3000.0);
    const std::vector<Row> rows = run({spec(FF_BIAS, CH_EPS_SA_PX_CURRENT, 1200.0, -1.0, 8.0)}, 3000.0);
    for (size_t k = 0; k < rows.size(); ++k) {
        for (int c = 0; c < CH_COUNT; ++c) {
            if (c == CH_EPS_SA_PX_CURRENT && rows[k].t >= 1200.0) {
                ASSERT_NEAR(rows[k].ch[c] - ref[k].ch[c], 8.0 * sigma(c), 1e-12) << rows[k].t;
            } else {
                ASSERT_TRUE(same_bits(rows[k].ch[c], ref[k].ch[c])) << rows[k].t << " " << satood::kChannelMeta[c].name;
            }
        }
    }
}

TEST(FaultInjectorSystem, ASecondFaultDoesNotChangeTheDrawsOfTheFirst) {
    // Noise on the magnetometer (id 0) alone, and together with an intermittent fault on a telemetry-only sensor
    // (id 1). The second fault draws from its own substream and does not act on the loop, so every channel
    // except its own target is bit-identical in the two runs.
    const FaultSpec noise = spec(FF_NOISE, CH_ADCS_MAG_Y, 1200.0, -1.0, 5.0, 0);
    FaultSpec burst = spec(FF_INTERMITTENT, CH_EPS_SA_PX_CURRENT, 1200.0, -1.0, 10.0, 1);
    burst.p[0] = 0.2;
    const std::vector<Row> one = run({noise}, 2500.0), two = run({noise, burst}, 2500.0);
    int hits = 0;
    for (size_t k = 0; k < one.size(); ++k) {
        for (int c = 0; c < CH_COUNT; ++c) {
            if (c == CH_EPS_SA_PX_CURRENT) hits += !same_bits(one[k].ch[c], two[k].ch[c]);
            else ASSERT_TRUE(same_bits(one[k].ch[c], two[k].ch[c])) << one[k].t << " " << satood::kChannelMeta[c].name;
        }
    }
    EXPECT_GT(hits, 150);  // ~260 expected: the second fault is really there
}

TEST(FaultInjectorSystem, AComponentFaultFromTheInjectorActsLikeTheHook) {
    // The component path end to end: a 50 % deployable-array degradation through a FaultSpec halves that
    // panel's current while the others keep theirs (signatures in detail: T21a / T21b).
    const std::vector<Row> ref = run({}, 420.0);
    const std::vector<Row> rows = run({spec(FF_SOLAR_DEGRADATION, CT_PANEL_DEP, 200.0, -1.0, 0.5)}, 420.0);
    double sum_ref = 0.0, sum = 0.0;
    for (size_t k = 300; k < 400; ++k) {  // Sun pointing, sunlit, before the first imaging slew
        sum_ref += ref[k].ch[CH_EPS_SA_DEP_CURRENT];
        sum += rows[k].ch[CH_EPS_SA_DEP_CURRENT];
    }
    EXPECT_GT(sum_ref / 100.0, 1.0);  // A
    EXPECT_NEAR(sum / sum_ref, 0.5, 0.02);
    EXPECT_EQ(rows[250].target, CT_PANEL_DEP);
    EXPECT_EQ(channels_differing(rows, ref, 0.0, 200.0), 0);
}
