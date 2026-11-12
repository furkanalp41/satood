// FSW mode manager tests (T18, SIM-10): transition table, hysteresis, persistence, SAFE recovery dwell,
// coarse onboard limits, imaging slew lead and pointing gate, channel ownership.
#include <gtest/gtest.h>

#include <cmath>
#include <set>

#include "fsw/include/ModeManager.hh"

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;

// Mode manager with a hand-written "healthy" measurement frame (the sensors are imitated, not modelled).
struct Rig {
    ModeManager mm;
    PayloadRequest request;
    MeasurementFrame meas;
    ModeCommand cmd;
    double t = 0.0;

    Rig() {
        healthy();
        mm.init(cmd);
    }
    void healthy() {
        meas.clear();
        meas.value[CH_EPS_BATT_SOC_EST] = 0.80;
        meas.value[CH_EPS_BUS_VOLTAGE] = 7.8;
        meas.value[CH_TH_T_BATT] = 8.0;
        meas.value[CH_TH_T_OBC] = 5.0;
        meas.value[CH_ADCS_ATT_ERR] = 0.5 * kDeg;
    }
    void step(int n = 1) {
        for (int i = 0; i < n; ++i) {
            mm.step(1.0, request, meas, cmd);
            t += 1.0;
        }
    }
    // Steps until the mode changes; returns the number of steps taken (the change happens on the last one).
    int steps_until_mode_changes(int limit = 100000) {
        const int before = mm.mode;
        for (int n = 1; n <= limit; ++n) {
            step();
            if (mm.mode != before) return n;
        }
        return -1;
    }
};

}  // namespace

TEST(ModeManager, InitCommandsNominalSunPointingWithNominalHeaterThresholds) {
    Rig rig;
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    EXPECT_EQ(rig.cmd.mode, MODE_NOMINAL_SUN);
    EXPECT_EQ(rig.cmd.pointing, POINT_SUN);
    EXPECT_EQ(rig.cmd.payload_enable, 1);
    EXPECT_DOUBLE_EQ(rig.cmd.heater_on_temp, 278.15);
    EXPECT_DOUBLE_EQ(rig.cmd.heater_off_temp, 283.15);
    // The thresholds of the mode diagram (ARCHITECTURE 4.3).
    EXPECT_DOUBLE_EQ(rig.mm.soc_imaging_min, 0.50);
    EXPECT_DOUBLE_EQ(rig.mm.soc_safe_enter, 0.30);
    EXPECT_DOUBLE_EQ(rig.mm.soc_safe_exit, 0.60);
    EXPECT_DOUBLE_EQ(rig.mm.safe_recovery_dwell, 300.0);
}

TEST(ModeManager, HealthyTelemetryNeverLeavesNominal) {
    Rig rig;
    rig.step(11400);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    EXPECT_EQ(rig.mm.safe_entries, 0);
    EXPECT_EQ(rig.meas.value[CH_FSW_MODE], MODE_NOMINAL_SUN);
    EXPECT_FALSE(rig.mm.any_limit_violated());
}

TEST(ModeManager, ImagingNeedsAWindowAndEnoughCharge) {
    Rig rig;
    rig.request.imaging_window = 1;
    rig.request.time_to_imaging = 0.0;
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.50;  // not strictly above the threshold
    rig.step(20);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);

    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.51;
    rig.step();
    EXPECT_EQ(rig.mm.mode, MODE_IMAGING);
    EXPECT_EQ(rig.cmd.mode, MODE_IMAGING);
    EXPECT_EQ(rig.cmd.pointing, POINT_NADIR);
    EXPECT_EQ(rig.meas.value[CH_FSW_MODE], MODE_IMAGING);

    // Hysteresis: once imaging, a SoC between the SAFE and the imaging thresholds does not abort it.
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.35;
    rig.step(50);
    EXPECT_EQ(rig.mm.mode, MODE_IMAGING);

    rig.request.imaging_window = 0;
    rig.request.time_to_imaging = -1.0;  // no further window
    rig.step();
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    EXPECT_EQ(rig.cmd.pointing, POINT_SUN);
}

TEST(ModeManager, NadirSlewStartsAheadOfTheWindow) {
    Rig rig;
    rig.request.time_to_imaging = rig.mm.imaging_slew_lead + 1.0;
    rig.step();
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    rig.request.time_to_imaging = rig.mm.imaging_slew_lead;  // exactly the lead: slew now
    rig.step();
    EXPECT_EQ(rig.mm.mode, MODE_IMAGING);
    EXPECT_EQ(rig.cmd.pointing, POINT_NADIR);
    // A window far in the future, or none (-1), never triggers.
    Rig far;
    far.request.time_to_imaging = 5000.0;
    far.step(10);
    EXPECT_EQ(far.mm.mode, MODE_NOMINAL_SUN);
    far.request.time_to_imaging = -1.0;
    far.step(10);
    EXPECT_EQ(far.mm.mode, MODE_NOMINAL_SUN);
}

TEST(ModeManager, PayloadImagesOnlyOnceNadirPointingIsAcquired) {
    Rig rig;
    rig.request.time_to_imaging = 30.0;
    rig.step();  // entry step: adcs.att_err (0.5 deg) still refers to the Sun target
    ASSERT_EQ(rig.mm.mode, MODE_IMAGING);
    EXPECT_EQ(rig.cmd.payload_enable, 0);

    rig.meas.value[CH_ADCS_ATT_ERR] = 70.0 * kDeg;  // slewing
    rig.step();
    EXPECT_EQ(rig.cmd.payload_enable, 0);
    rig.meas.value[CH_ADCS_ATT_ERR] = rig.mm.imaging_pointing_tol;  // not strictly below
    rig.step();
    EXPECT_EQ(rig.cmd.payload_enable, 0);
    rig.meas.value[CH_ADCS_ATT_ERR] = 0.8 * rig.mm.imaging_pointing_tol;
    rig.step();
    EXPECT_EQ(rig.cmd.payload_enable, 1);
}

TEST(ModeManager, LowChargeEntersSafeOnlyAfterItsPersistence) {
    Rig rig;
    ASSERT_DOUBLE_EQ(rig.mm.soc_persistence, 5.0);
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.30;  // not strictly below
    rig.step(30);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);

    // A dip shorter than the persistence (5 samples span 4 s) is ignored and resets the timer.
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.29;
    rig.step(5);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.31;
    rig.step();
    EXPECT_LT(rig.mm.soc_low_timer, 0.0);

    // Sustained: the 6th consecutive sample spans 5 s.
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.29;
    EXPECT_EQ(rig.steps_until_mode_changes(), 6);
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
    EXPECT_EQ(rig.mm.safe_reason, SAFE_REASON_SOC);
    EXPECT_EQ(rig.mm.safe_limit_index, -1);
    EXPECT_EQ(rig.mm.safe_entries, 1);
}

TEST(ModeManager, SafeTurnsPayloadOffLowersHeaterThresholdsAndPointsAtTheSun) {
    Rig rig;
    rig.request.imaging_window = 1;
    rig.request.time_to_imaging = 0.0;
    rig.step(3);
    ASSERT_EQ(rig.mm.mode, MODE_IMAGING);

    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.20;  // SAFE also from IMAGING
    rig.step(6);
    ASSERT_EQ(rig.mm.mode, MODE_SAFE);
    EXPECT_EQ(rig.cmd.mode, MODE_SAFE);
    EXPECT_EQ(rig.cmd.pointing, POINT_SUN);
    EXPECT_EQ(rig.cmd.payload_enable, 0);
    EXPECT_EQ(rig.meas.value[CH_FSW_MODE], MODE_SAFE);
    EXPECT_LT(rig.cmd.heater_on_temp, 278.15);
    EXPECT_LT(rig.cmd.heater_off_temp, 283.15);
    EXPECT_GT(rig.cmd.heater_on_temp, 273.15);  // still above freezing: Li-ion must not charge below 0 degC
    EXPECT_LT(rig.cmd.heater_on_temp, rig.cmd.heater_off_temp);

    // The imaging window is still open, but SAFE ignores it.
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.55;
    rig.step(1000);
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
}

TEST(ModeManager, SafeIsLeftOnlyAfterTheRecoveryDwellAboveTheExitCharge) {
    Rig rig;
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.10;
    rig.step(6);
    ASSERT_EQ(rig.mm.mode, MODE_SAFE);

    // Hysteresis band: between the entry (0.30) and the exit (0.60) SoC the manager stays in SAFE forever.
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.60;
    rig.step(2000);
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
    EXPECT_LT(rig.mm.recovery_timer, 0.0);

    // Above the exit SoC: 300 s dwell (301 consecutive samples span 300 s).
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.61;
    rig.step(200);
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.59;  // one bad sample restarts the dwell
    rig.step();
    rig.meas.value[CH_EPS_BATT_SOC_EST] = 0.61;
    EXPECT_EQ(rig.steps_until_mode_changes(), 301);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    EXPECT_DOUBLE_EQ(rig.cmd.heater_on_temp, 278.15);  // nominal thresholds restored
    EXPECT_EQ(rig.cmd.payload_enable, 1);
    EXPECT_EQ(rig.mm.safe_entries, 1);
}

TEST(ModeManager, EveryOnboardLimitTripsAfterItsPersistenceOnBothSides) {
    ModeManager defaults;
    ASSERT_EQ(defaults.limit_count, 7);
    for (int i = 0; i < defaults.limit_count; ++i) {
        const OnboardLimit lim = defaults.limits[i];
        const double span = lim.hi - lim.lo;
        for (double bad : {lim.lo - 0.01 * span, lim.hi + 0.01 * span}) {
            if (lim.channel == CH_ADCS_ATT_ERR && bad < 0.0) continue;  // an angle is never negative
            Rig rig;
            // On the limit itself is still fine.
            rig.meas.value[lim.channel] = bad < lim.lo ? lim.lo : lim.hi;
            rig.step(static_cast<int>(lim.persistence) + 50);
            EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN) << "limit " << i;
            EXPECT_FALSE(rig.mm.any_limit_violated()) << "limit " << i;

            rig.meas.value[lim.channel] = bad;
            const int steps = rig.steps_until_mode_changes();
            EXPECT_EQ(steps, static_cast<int>(lim.persistence) + 1) << "limit " << i << " value " << bad;
            EXPECT_EQ(rig.mm.mode, MODE_SAFE) << "limit " << i;
            EXPECT_EQ(rig.mm.safe_reason, SAFE_REASON_LIMIT) << "limit " << i;
            EXPECT_EQ(rig.mm.safe_limit_index, i);
        }
    }
}

TEST(ModeManager, NominalRangesOfTheMonitoredChannelsLieInsideTheLimits) {
    // The limits are coarse on purpose: the nominal envelope of each monitored channel must sit inside them
    // with room to spare, so that only gross failures trip SAFE.
    ModeManager mm;
    struct Envelope { int channel; double lo, hi; };
    const Envelope nominal[] = {
        {CH_EPS_BUS_VOLTAGE, 7.0, 8.4},              // SoC 0.3 ... CV limit (EPS_MODEL)
        {CH_TH_T_BATT, 2.0, 15.0},                   // thermostat band, both heater settings (THERMAL_MODEL)
        {CH_TH_T_OBC, -8.0, 20.0},                   // steady-state profile, beta 0 ... 70 deg
        {CH_ADCS_ATT_ERR, 0.0, 5.0 * kDeg},          // sunlit p99 0.6 deg, eclipse < 1 deg (ADCS_FSW)
        {CH_ADCS_GYRO_X, -0.06, 0.06},               // peak slew rate ~0.048 rad/s
    };
    for (const Envelope& e : nominal) {
        bool found = false;
        for (int i = 0; i < mm.limit_count; ++i) {
            if (mm.limits[i].channel != e.channel) continue;
            found = true;
            if (e.channel == CH_ADCS_ATT_ERR) EXPECT_LE(mm.limits[i].lo, e.lo);  // an angle: both are 0
            else EXPECT_LT(mm.limits[i].lo, e.lo) << e.channel;
            EXPECT_GT(mm.limits[i].hi, e.hi) << e.channel;
        }
        EXPECT_TRUE(found) << e.channel;
    }
}

TEST(ModeManager, SlewsDoNotTripThePointingLimit) {
    // A nadir slew shows a large attitude error for about a minute; the pointing limit needs 5 minutes.
    Rig rig;
    rig.meas.value[CH_ADCS_ATT_ERR] = 90.0 * kDeg;
    rig.step(120);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
    rig.meas.value[CH_ADCS_ATT_ERR] = 0.5 * kDeg;
    rig.step();
    EXPECT_FALSE(rig.mm.any_limit_violated());
}

TEST(ModeManager, AViolatedLimitBlocksRecoveryEvenBeforeItTripsAgain) {
    Rig rig;
    rig.meas.value[CH_TH_T_BATT] = 50.0;
    rig.step(61);
    ASSERT_EQ(rig.mm.mode, MODE_SAFE);
    rig.healthy();
    rig.step(250);
    ASSERT_EQ(rig.mm.mode, MODE_SAFE);
    rig.meas.value[CH_EPS_BUS_VOLTAGE] = 6.0;  // a different limit, for 3 s only (persistence 10 s)
    rig.step(3);
    rig.healthy();
    rig.step(250);  // 250 s after the glitch: the dwell restarted, still SAFE
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
    rig.step(60);
    EXPECT_EQ(rig.mm.mode, MODE_NOMINAL_SUN);
}

TEST(ModeManager, AStuckTemperatureSensorForcesSafeAlthoughTheSpacecraftIsHealthy) {
    // The manager only sees measurements (after the P50 sensor faults): a sensor fault on a monitored channel
    // propagates into the mode, and from there into payload, heater and pointing (FAULT_MODEL coupling).
    Rig rig;
    rig.meas.value[CH_TH_T_BATT] = 60.0;  // S3 stuck-at on th.t_batt
    EXPECT_EQ(rig.steps_until_mode_changes(), 61);
    EXPECT_EQ(rig.mm.mode, MODE_SAFE);
    EXPECT_EQ(rig.mm.limits[rig.mm.safe_limit_index].channel, CH_TH_T_BATT);
}

TEST(ModeManager, WritesOnlyTheFswModeChannelAndIsDeterministic) {
    Rig a, b;
    for (int c = 0; c < CH_COUNT; ++c) a.meas.value[c] = b.meas.value[c] = 0.25 + 0.001 * c;
    a.meas.value[CH_EPS_BATT_SOC_EST] = b.meas.value[CH_EPS_BATT_SOC_EST] = 0.8;
    const MeasurementFrame before = a.meas;
    a.step(40);
    b.step(40);
    for (int c = 0; c < CH_COUNT; ++c) {
        if (c != CH_FSW_MODE) {
            EXPECT_EQ(a.meas.value[c], before.value[c]) << c;
        }
        EXPECT_EQ(a.meas.value[c], b.meas.value[c]) << c;
    }
    EXPECT_EQ(a.mm.mode, b.mm.mode);
    EXPECT_EQ(a.cmd.heater_on_temp, b.cmd.heater_on_temp);
}
