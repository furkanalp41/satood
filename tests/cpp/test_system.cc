// Coupled-system tests on the Trick-free scheduler (T19): nominal mission timeline, the couplings that only
// exist once every subsystem is connected (payload -> ADCS -> EPS, EPS -> FSW -> payload, sensor fault -> FSW),
// FI-07 neutrality of the fault hooks, determinism (SIM-13), speed (SIM-14) and channel ranges.
// The full coupling matrix of ARCHITECTURE 4.4 (SIM-11) is T1A; these are the integration smoke tests.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <vector>

#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kRun = 11400.0;  // two orbits (configs/faults.yaml timing.run)

// One row per second of what the tests look at.
struct Sample {
    double t;
    int mode, pl_state, tx_on, shed;
    double soc, dep_power, batt_current, t_batt, att_err;
    double channel[CH_COUNT];
};

std::vector<Sample> record(Spacecraft& sc, double t_end) {
    std::vector<Sample> rows;
    auto push = [&] {
        Sample s;
        s.t = sc.time();
        s.mode = sc.mode_manager.mode;
        s.pl_state = sc.payload.state;
        s.tx_on = sc.payload.tx_on;
        s.shed = sc.eps.load_shed;
        s.soc = sc.eps.soc;
        s.dep_power = sc.eps.panel_power[PANEL_DEP];
        s.batt_current = sc.eps.batt_current;
        s.t_batt = sc.thermal.temp[TH_BATT] - 273.15;
        s.att_err = sc.telemetry.value[CH_ADCS_ATT_ERR];
        for (int c = 0; c < CH_COUNT; ++c) s.channel[c] = sc.telemetry.value[c];
        rows.push_back(s);
    };
    if (sc.frame == 0) push();
    while (sc.time() < t_end - 1e-9) {
        sc.advance();
        if (sc.slow_frame()) push();
    }
    return rows;
}

double first_time(const std::vector<Sample>& rows, bool (*pred)(const Sample&)) {
    for (const Sample& s : rows)
        if (pred(s)) return s.t;
    return -1.0;
}

double mean_between(const std::vector<Sample>& rows, double t0, double t1, double Sample::*field) {
    double sum = 0.0;
    int n = 0;
    for (const Sample& s : rows) {
        if (s.t >= t0 && s.t <= t1) {
            sum += s.*field;
            ++n;
        }
    }
    return n ? sum / n : NAN;
}

}  // namespace

TEST(System, TimeZeroTelemetryIsTheInitialState) {
    Spacecraft sc;
    sc.init();
    EXPECT_EQ(sc.frame, 0);
    EXPECT_EQ(sc.time(), 0.0);
    // The t = 0 jobs ran: sensors, coulomb counter, mode manager, ADCS control, payload, telemetry.
    EXPECT_EQ(sc.telemetry.value[CH_FSW_MODE], MODE_NOMINAL_SUN);
    EXPECT_DOUBLE_EQ(sc.telemetry.value[CH_EPS_BATT_SOC_EST], sc.eps.p.soc0);
    EXPECT_EQ(sc.telemetry.value[CH_PL_STATE], PL_STANDBY);
    // ... and EPS already powers it: the t = 0 operating point uses the payload's initial (standby) demand, so
    // the t = 0 row is consistent (payload init P5 before EPS init P6; T1A).
    EXPECT_DOUBLE_EQ(sc.eps.load_power[LOAD_PAYLOAD], sc.payload.standby_power);
    EXPECT_GT(sc.telemetry.value[CH_EPS_PAYLOAD_CURRENT], 0.5 * sc.payload.standby_power / 8.4);
    EXPECT_GT(sc.telemetry.value[CH_EPS_BUS_VOLTAGE], 7.0);
    EXPECT_NEAR(sc.telemetry.value[CH_TH_T_BATT], sc.thermal_state.temp[TH_BATT] - 273.15, 1.0);
    // ... but nothing was propagated: the orbit is still at its initial state.
    Environment fresh;
    EnvironmentOut out;
    fresh.init(out);
    for (int i = 0; i < 3; ++i) EXPECT_EQ(sc.env.r_eci[i], out.r_eci[i]);
    // One second later the orbit has moved by about 7.6 km.
    sc.run_until(1.0);
    double moved = 0.0;
    for (int i = 0; i < 3; ++i) moved += std::pow(sc.env.r_eci[i] - out.r_eci[i], 2);
    EXPECT_NEAR(std::sqrt(moved), 7.6e3, 0.2e3);
}

TEST(System, NominalRunFollowsTheMissionTimelineAndStaysHealthy) {
    Spacecraft sc;
    sc.init();
    const std::vector<Sample> rows = record(sc, kRun);
    ASSERT_EQ(rows.size(), static_cast<size_t>(kRun) + 1);

    // Mode timeline: IMAGING from 90 s (+1 s request latency) before each window until the window closes.
    const double lead = sc.mode_manager.imaging_slew_lead;
    int changes = 0;
    for (size_t k = 1; k < rows.size(); ++k) changes += rows[k].mode != rows[k - 1].mode;
    EXPECT_EQ(changes, 4);
    for (int w = 0; w < sc.payload.imaging_count; ++w) {
        const double start = sc.payload.imaging_start[w], end = sc.payload.imaging_end[w];
        for (const Sample& s : rows) {
            if (s.t > start - lead && s.t <= end) {
                EXPECT_EQ(s.mode, MODE_IMAGING) << s.t;
            }
            if (s.t > end + 1.0 && s.t < end + 600.0) {
                EXPECT_EQ(s.mode, MODE_NOMINAL_SUN) << s.t;
            }
            // The payload images through the whole window: the slew finished before it opened.
            if (s.t >= start && s.t < end) {
                EXPECT_EQ(s.pl_state, PL_IMAGING) << s.t;
            }
            if (s.t >= start + 1.0 && s.t < end) {
                EXPECT_LT(s.att_err, 1.0 * kDeg) << s.t;
            }
        }
    }
    EXPECT_EQ(sc.mode_manager.safe_entries, 0);

    // Data: everything imaged is downlinked in the two passes.
    EXPECT_DOUBLE_EQ(sc.payload.data_generated, 2 * 300.0 * sc.payload.imaging_rate);
    EXPECT_DOUBLE_EQ(sc.payload.data_downlinked, sc.payload.data_generated);
    EXPECT_EQ(sc.payload.data_dropped, 0.0);
    EXPECT_EQ(sc.payload.buffer, 0.0);
    // Power and thermal stay in their healthy envelope; no load is ever shed.
    for (const Sample& s : rows) {
        ASSERT_EQ(s.shed, SHED_NONE) << s.t;
        ASSERT_GT(s.soc, 0.75) << s.t;
        ASSERT_GT(s.t_batt, 3.0) << s.t;
        ASSERT_LT(s.t_batt, 25.0) << s.t;
    }
    // The transmitter is on exactly during the passes.
    for (const Sample& s : rows) {
        const bool pass = Payload::in_window(s.t, sc.payload.pass_count, sc.payload.pass_start, sc.payload.pass_end);
        ASSERT_EQ(s.tx_on, pass ? 1 : 0) << s.t;
    }
}

TEST(System, WithoutTheSlewLeadImagingStartsLate) {
    // Coupling payload -> FSW -> ADCS: the nadir slew takes about a minute. With the lead the payload images
    // from the first second of the window; without it the window is partly lost.
    auto first_image = [](double lead) {
        Spacecraft sc;
        sc.mode_manager.imaging_slew_lead = lead;
        sc.init();
        const std::vector<Sample> rows = record(sc, 900.0);
        return first_time(rows, [](const Sample& s) { return s.pl_state == PL_IMAGING; });
    };
    Spacecraft defaults;
    const double window = defaults.payload.imaging_start[0];
    EXPECT_EQ(first_image(defaults.mode_manager.imaging_slew_lead), window);
    EXPECT_GT(first_image(0.0), window + 20.0);
}

TEST(System, ImagingTurnsThePanelsAwayAndTheBatteryChargesLess) {
    // Coupling payload -> ADCS -> EPS (ARCHITECTURE 4.4): nadir pointing takes the deployable array off the
    // Sun; generation and battery current drop for the length of the window and come back afterwards.
    Spacecraft sc;
    sc.init();
    const std::vector<Sample> rows = record(sc, 1400.0);
    const double before = mean_between(rows, 300.0, 400.0, &Sample::dep_power);
    const double during = mean_between(rows, 520.0, 790.0, &Sample::dep_power);
    const double after = mean_between(rows, 1000.0, 1300.0, &Sample::dep_power);
    EXPECT_GT(before, 10.0);                 // W: sun pointing, array near normal incidence
    EXPECT_LT(during, 0.6 * before);
    EXPECT_NEAR(after, before, 0.05 * before);
    const double i_before = mean_between(rows, 300.0, 400.0, &Sample::batt_current);
    const double i_during = mean_between(rows, 520.0, 790.0, &Sample::batt_current);
    EXPECT_LT(i_during, i_before - 0.5);     // A: less generation and 5 W more load
}

TEST(System, LowBatteryEntersSafeShedsThePayloadAndRecovers) {
    // Coupling EPS -> FSW -> payload / thermal: a low state of charge puts the spacecraft in SAFE (payload and
    // transmitter off, heater thresholds lowered, Sun pointing); it leaves once recharged above 60 %.
    Spacecraft sc;
    sc.eps.p.soc0 = 0.27;
    sc.init();
    const std::vector<Sample> rows = record(sc, 3 * 5700.0);
    const double t_safe = first_time(rows, [](const Sample& s) { return s.mode == MODE_SAFE; });
    EXPECT_EQ(t_safe, 5.0);  // persistence 5 s from t = 0
    EXPECT_EQ(sc.mode_manager.safe_reason, SAFE_REASON_SOC);
    EXPECT_EQ(sc.mode_manager.safe_entries, 1);

    double t_exit = -1.0;
    for (size_t k = 1; k < rows.size(); ++k)
        if (rows[k - 1].mode == MODE_SAFE && rows[k].mode != MODE_SAFE) t_exit = rows[k].t;
    ASSERT_GT(t_exit, t_safe + sc.mode_manager.safe_recovery_dwell);
    for (const Sample& s : rows) {
        if (s.t >= t_safe + 1.0 && s.t < t_exit) {
            ASSERT_EQ(s.pl_state, PL_OFF) << s.t;
            ASSERT_EQ(s.tx_on, 0) << s.t;
            ASSERT_EQ(s.channel[CH_FSW_MODE], MODE_SAFE) << s.t;
        }
        if (s.t == t_exit) {
            EXPECT_GT(s.channel[CH_EPS_BATT_SOC_EST], sc.mode_manager.soc_safe_exit);
        }
    }
    // The first imaging window (500 s) fell into SAFE: nothing was imaged there.
    EXPECT_LT(sc.payload.data_generated, 2 * 300.0 * sc.payload.imaging_rate);
    EXPECT_EQ(rows.back().mode == MODE_SAFE, false);
}

TEST(System, AStuckBatteryThermistorPutsAHealthySpacecraftInSafe) {
    // Sensor fault -> FSW -> payload (the propagation path the benchmark is after): th.t_batt freezes at 60 degC
    // from t = 2000 s. The battery is fine, but the mode manager only sees the measurement.
    auto run = [](bool fault) {
        Spacecraft sc;
        if (fault) {
            sc.sensor_fault_hook = [](double t, bool slow_frame, MeasurementFrame& m) {
                if (slow_frame && t >= 2000.0) m.value[CH_TH_T_BATT] = 60.0;  // thermal sensors write at 1 Hz
            };
        }
        sc.init();
        std::vector<Sample> rows = record(sc, 4000.0);
        return rows;
    };
    const std::vector<Sample> healthy = run(false), faulty = run(true);
    for (size_t k = 0; k < healthy.size(); ++k) {
        const Sample& h = healthy[k];
        const Sample& f = faulty[k];
        if (h.t < 2000.0) {
            // Identical runs before the fault (same seed): every channel bit for bit.
            for (int c = 0; c < CH_COUNT; ++c) ASSERT_EQ(h.channel[c], f.channel[c]) << h.t << " ch " << c;
        }
        ASSERT_NE(h.mode, MODE_SAFE) << h.t;
        if (f.t >= 2000.0 + 60.0 && f.t < 2000.0 + 61.0) {  // limit persistence 60 s
            EXPECT_EQ(f.mode, MODE_SAFE);
        }
        if (f.t > 2062.0) {
            ASSERT_EQ(f.mode, MODE_SAFE) << f.t;        // the frozen reading never recovers
            ASSERT_EQ(f.pl_state, PL_OFF) << f.t;       // the fault reached the payload ...
        }
        if (f.t >= 3000.0 && f.t < 3600.0) {
            ASSERT_EQ(f.tx_on, 0) << f.t;               // ... and the downlink pass is lost
            ASSERT_EQ(h.tx_on, 1) << h.t;
        }
        // The true battery temperature stays healthy the whole time.
        ASSERT_GT(f.t_batt, 0.0) << f.t;
        ASSERT_LT(f.t_batt, 30.0) << f.t;
    }
}

TEST(System, EmptyFaultHooksLeaveTheRunBitIdentical) {
    // FI-07 at system level: hooks that touch nothing must not change a single bit of telemetry.
    Spacecraft plain, hooked;
    hooked.component_fault_hook = [](double, ComponentFaults&) {};
    hooked.sensor_fault_hook = [](double, bool, MeasurementFrame&) {};
    plain.init();
    hooked.init();
    const std::vector<Sample> a = record(plain, 1500.0), b = record(hooked, 1500.0);
    ASSERT_EQ(a.size(), b.size());
    for (size_t k = 0; k < a.size(); ++k)
        for (int c = 0; c < CH_COUNT; ++c) ASSERT_EQ(a[k].channel[c], b[k].channel[c]) << a[k].t << " ch " << c;
}

TEST(System, SameSeedIsBitIdenticalAndDifferentSeedsDiffer) {
    // SIM-13 on the host scheduler (the Trick run is compared with it by sim_smoke_check.py).
    auto run = [](unsigned long long seed) {
        Spacecraft sc;
        sc.set_seed(seed);
        sc.init();
        return record(sc, 2000.0);
    };
    const std::vector<Sample> a = run(7), b = run(7), c = run(8);
    int differing = 0;
    for (size_t k = 0; k < a.size(); ++k) {
        for (int ch = 0; ch < CH_COUNT; ++ch) {
            ASSERT_EQ(a[k].channel[ch], b[k].channel[ch]) << a[k].t << " ch " << ch;
            differing += a[k].channel[ch] != c[k].channel[ch];
        }
    }
    EXPECT_GT(differing, 1000);
}

TEST(System, TwoOrbitRunIsFarFasterThanRealTime) {
    // SIM-14: >= 200x real time on one core. The margin is two orders of magnitude, so the check is safe on a
    // loaded CI runner.
    Spacecraft sc;
    sc.init();
    const auto start = std::chrono::steady_clock::now();
    sc.run_until(kRun);
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    EXPECT_GT(kRun / wall, 200.0) << "wall " << wall << " s";
}

TEST(System, EveryChannelIsAliveAndInsideItsNominalRangeAfterWarmUp) {
    // configs/channels.yaml documents the nominal envelope of each channel; the integrated simulator must
    // agree with it (5 sigma_ref of sensor noise allowed), and no channel may be stuck at a constant.
    Spacecraft sc;
    sc.init();
    const std::vector<Sample> rows = record(sc, kRun);
    for (int c = 0; c < CH_COUNT; ++c) {
        const satood::ChannelMeta& m = satood::kChannelMeta[c];
        double lo = INFINITY, hi = -INFINITY;
        for (const Sample& s : rows) {
            if (s.t < 600.0) continue;  // warm-up (initial acquisition) is excluded from every evaluation
            lo = std::min(lo, s.channel[c]);
            hi = std::max(hi, s.channel[c]);
        }
        const double slack = 5.0 * m.sigma_ref + 1e-9;
        EXPECT_GE(lo, m.range_lo - slack) << m.name;
        EXPECT_LE(hi, m.range_hi + slack) << m.name;
        EXPECT_GT(hi, lo) << m.name << " never changes";
    }
}

TEST(System, NominalRunIsHealthyOnEveryOrbitPlane) {
    // The operational-shift experiment (E5) moves the orbit plane: LTAN 12:00 ... 06:00 and 18:00, |beta| from 3 to
    // 74 deg. The slew between Sun pointing and nadir pointing grows with it: about 100 deg at LTAN 10:30, almost
    // 180 deg at 06:00. Far from the target the PD law settles at the rate where its two terms cancel,
    // w = wn |e| / zeta, up to 0.125 rad/s: above the detumble threshold (0.1 rad/s) and above what the wheels
    // can absorb (h_max / J = 0.077 rad/s). Without a limit the nominal run saturated a wheel on every slew, and at
    // LTAN 07:30 and 06:00 the flight software fell into detumble, lost pointing for minutes and entered SAFE -
    // with no fault at all. AdcsFsw::ctrl_slew_rate_max caps the slew rate; every plane must now be healthy.
    for (double ltan : {12.0, 10.5, 9.0, 7.5, 6.0, 18.0}) {
        Spacecraft sc;
        sc.environment.ltan_hours = ltan;
        sc.init();
        double rate_max = 0.0, speed_max = 0.0, imaging_err_max = 0.0;
        int imaging = 0, detumble = 0;
        while (sc.time() < kRun - 1e-9) {
            sc.advance();
            const double* w = sc.adcs_dyn.w_b;
            rate_max = std::max(rate_max, std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]));
            for (double speed : sc.adcs_dyn.wheel_speed) speed_max = std::max(speed_max, std::fabs(speed));
            detumble += sc.adcs_fsw.ctrl_mode != ADCS_CTRL_POINTING;
            if (!sc.slow_frame()) continue;
            ASSERT_NE(sc.mode_manager.mode, MODE_SAFE) << "LTAN " << ltan << " t = " << sc.time();
            if (sc.payload.state == PL_IMAGING) {
                ++imaging;
                imaging_err_max = std::max(imaging_err_max, sc.telemetry.value[CH_ADCS_ATT_ERR]);
            }
        }
        EXPECT_LT(rate_max, 1.1 * sc.adcs_fsw.ctrl_slew_rate_max) << "LTAN " << ltan;       // the limit holds
        EXPECT_LT(rate_max, 0.75 * sc.adcs_fsw.detumble_on_rate) << "LTAN " << ltan;        // margin to detumble
        EXPECT_LT(speed_max, 0.75 * sc.adcs_dyn.wheel_speed_max) << "LTAN " << ltan;        // margin to saturation
        EXPECT_EQ(detumble, 0) << "LTAN " << ltan;
        EXPECT_EQ(imaging, 600) << "LTAN " << ltan;  // both 300 s windows in full: every slew ends inside the 90 s lead
        EXPECT_LT(imaging_err_max, 2.0 * M_PI / 180.0) << "LTAN " << ltan;
    }
}
