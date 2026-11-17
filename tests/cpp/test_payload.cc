// Payload + communications tests (T17): state machine, transmitter, data-buffer balance, overflow,
// buffer lower bound, latch-up signature, FI-07 neutrality, detector lag, channel ownership and determinism.
#include <gtest/gtest.h>

#include <cmath>

#include "payload/include/Payload.hh"

namespace {

// Payload with stand-in FSW command, EPS bus voltage and thermal node (imitated, not modelled).
struct Rig {
    Payload pl;
    ModeCommand cmd;
    PowerState power;
    ThermalState thermal;
    ComponentFaults faults;
    PowerDemand demand;
    PayloadRequest request;
    MeasurementFrame meas;
    double t = 0.0;

    Rig() { pl.init(thermal, demand); }
    void step(double dt = 1.0) {
        pl.step(dt, t, cmd, power, thermal, faults, demand, request, meas);
        t += dt;
    }
    void run_until(double t_end) {
        while (t < t_end) step();
    }
};

}  // namespace

TEST(Payload, InitWritesTheStandbyDemandForTheEpsInitialOperatingPoint) {
    // EPS computes its t = 0 operating point from PowerDemand at initialization, before the first P70 step.
    Payload pl;
    ThermalState thermal;
    PowerDemand demand;
    demand.power[LOAD_PAYLOAD] = -1.0;
    demand.power[LOAD_COMMS] = -1.0;
    pl.init(thermal, demand);
    EXPECT_EQ(pl.state, PL_STANDBY);
    EXPECT_EQ(demand.power[LOAD_PAYLOAD], pl.standby_power);
    EXPECT_EQ(demand.power[LOAD_COMMS], 0.0);  // transmitter off at t = 0
}

TEST(Payload, WindowsAreHalfOpen) {
    const double start[2] = {10.0, 50.0}, end[2] = {20.0, 60.0};
    EXPECT_FALSE(Payload::in_window(9.999, 2, start, end));
    EXPECT_TRUE(Payload::in_window(10.0, 2, start, end));
    EXPECT_FALSE(Payload::in_window(20.0, 2, start, end));
    EXPECT_TRUE(Payload::in_window(55.0, 2, start, end));
    EXPECT_FALSE(Payload::in_window(55.0, 1, start, end));  // count limits the list
}

TEST(Payload, RequestCarriesTheTimeToTheNextImagingWindow) {
    // T18: FSW starts the nadir slew ahead of the window, so the request says how far away it is.
    const double start[3] = {500.0, 6170.0, 9000.0};
    EXPECT_DOUBLE_EQ(Payload::time_to_next_window(0.0, 3, start), 500.0);
    EXPECT_DOUBLE_EQ(Payload::time_to_next_window(500.0, 3, start), 0.0);
    EXPECT_DOUBLE_EQ(Payload::time_to_next_window(500.5, 3, start), 5669.5);
    EXPECT_DOUBLE_EQ(Payload::time_to_next_window(7000.0, 2, start), -1.0);  // count limits the list
    EXPECT_DOUBLE_EQ(Payload::time_to_next_window(9000.1, 3, start), -1.0);

    Rig rig;
    rig.t = rig.pl.imaging_start[0] - 90.0;
    rig.step();
    EXPECT_EQ(rig.request.imaging_window, 0);
    EXPECT_DOUBLE_EQ(rig.request.time_to_imaging, 90.0);
    rig.t = rig.pl.imaging_start[0] + 10.0;  // inside the window
    rig.step();
    EXPECT_EQ(rig.request.imaging_window, 1);
    EXPECT_DOUBLE_EQ(rig.request.time_to_imaging, 0.0);
    rig.t = rig.pl.imaging_end[0];  // window closed: the next one
    rig.step();
    EXPECT_DOUBLE_EQ(rig.request.time_to_imaging, rig.pl.imaging_start[1] - rig.pl.imaging_end[0]);
    rig.t = rig.pl.imaging_end[rig.pl.imaging_count - 1];
    rig.step();
    EXPECT_DOUBLE_EQ(rig.request.time_to_imaging, -1.0);
}

TEST(Payload, ShedPayloadIsOffAndProducesNoData) {
    // T18: when the EPS undervoltage protection opens the payload / transmitter switch, the model must not
    // keep imaging or transmitting (pl.state, com.tx_on and the buffer would otherwise disagree with the
    // delivered power).
    Rig rig;
    rig.cmd.mode = MODE_IMAGING;
    rig.t = rig.pl.imaging_start[0];
    rig.step();
    ASSERT_EQ(rig.pl.state, PL_IMAGING);
    const double produced = rig.pl.data_generated;
    ASSERT_GT(produced, 0.0);

    rig.power.load_enabled[LOAD_PAYLOAD] = 0;
    rig.step(5);
    EXPECT_EQ(rig.pl.state, PL_OFF);
    EXPECT_EQ(rig.meas.value[CH_PL_STATE], PL_OFF);
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], 0.0);
    EXPECT_EQ(rig.pl.data_generated, produced);  // nothing more was produced
    rig.power.load_enabled[LOAD_PAYLOAD] = 1;
    rig.step();
    EXPECT_EQ(rig.pl.state, PL_IMAGING);

    // Transmitter: shed during a pass -> off, the buffer keeps its content.
    rig.cmd.mode = MODE_NOMINAL_SUN;
    rig.t = rig.pl.pass_start[0];
    rig.step();
    ASSERT_EQ(rig.pl.tx_on, 1);
    const double sent = rig.pl.data_downlinked, stored = rig.pl.buffer;
    rig.power.load_enabled[LOAD_COMMS] = 0;
    rig.step(5);
    EXPECT_EQ(rig.pl.tx_on, 0);
    EXPECT_EQ(rig.meas.value[CH_COM_TX_ON], 0);
    EXPECT_EQ(rig.demand.power[LOAD_COMMS], 0.0);
    EXPECT_EQ(rig.pl.data_downlinked, sent);
    EXPECT_EQ(rig.pl.buffer, stored);
}

TEST(Payload, StateFollowsWindowAndFswPermission) {
    Rig rig;
    rig.t = rig.pl.imaging_start[0] + 10.0;  // inside the first imaging window

    rig.step();  // FSW still in NOMINAL_SUN: request only, no imaging
    EXPECT_EQ(rig.request.imaging_window, 1);
    EXPECT_EQ(rig.pl.state, PL_STANDBY);
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], rig.pl.standby_power);

    rig.cmd.mode = MODE_IMAGING;
    rig.step();
    EXPECT_EQ(rig.pl.state, PL_IMAGING);
    EXPECT_EQ(rig.meas.value[CH_PL_STATE], PL_IMAGING);
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], rig.pl.imaging_power);

    rig.cmd.payload_enable = 0;  // FSW forbids imaging
    rig.step();
    EXPECT_EQ(rig.pl.state, PL_STANDBY);

    rig.cmd.mode = MODE_SAFE;
    rig.step();
    EXPECT_EQ(rig.pl.state, PL_OFF);
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], 0.0);

    rig.cmd.mode = MODE_IMAGING;
    rig.cmd.payload_enable = 1;
    rig.t = rig.pl.imaging_end[0];  // window closed
    rig.step();
    EXPECT_EQ(rig.request.imaging_window, 0);
    EXPECT_EQ(rig.pl.state, PL_STANDBY);
}

TEST(Payload, TransmitterOnlyInPassAndNeverInSafe) {
    Rig rig;
    rig.t = rig.pl.pass_start[0] - 1.0;
    rig.step();
    EXPECT_EQ(rig.pl.tx_on, 0);
    EXPECT_EQ(rig.demand.power[LOAD_COMMS], 0.0);
    rig.step();  // pass starts
    EXPECT_EQ(rig.request.downlink_window, 1);
    EXPECT_EQ(rig.pl.tx_on, 1);
    EXPECT_EQ(rig.meas.value[CH_COM_TX_ON], 1.0);
    EXPECT_EQ(rig.demand.power[LOAD_COMMS], rig.pl.tx_power);
    rig.cmd.mode = MODE_SAFE;
    rig.step();
    EXPECT_EQ(rig.request.downlink_window, 1);  // still reported to FSW
    EXPECT_EQ(rig.pl.tx_on, 0);
    EXPECT_EQ(rig.demand.power[LOAD_COMMS], 0.0);
}

TEST(Payload, BufferBalanceProducedEqualsSentPlusStoredPlusDropped) {
    Rig rig;
    rig.cmd.mode = MODE_IMAGING;  // FSW stand-in: always allows imaging
    double max_fill = 0.0;
    while (rig.t < 11400.0) {
        rig.step();
        max_fill = std::max(max_fill, rig.meas.value[CH_PL_BUFFER_FILL]);
        const Payload& p = rig.pl;
        ASSERT_NEAR(p.data_generated, p.data_downlinked + p.buffer + p.data_dropped, 1e-9);
    }
    const Payload& p = rig.pl;
    EXPECT_DOUBLE_EQ(p.data_generated, 2 * 300.0 * p.imaging_rate);  // two 300 s windows
    EXPECT_DOUBLE_EQ(p.data_downlinked, p.data_generated);           // each pass empties the buffer
    EXPECT_EQ(p.buffer, 0.0);
    EXPECT_EQ(p.data_dropped, 0.0);
    EXPECT_NEAR(max_fill, 300.0 * p.imaging_rate / p.buffer_capacity, 1e-12);
}

TEST(Payload, FullBufferDropsDataAndFillStaysAtMostOne) {
    Rig rig;
    rig.pl.buffer_capacity = 1000.0;
    rig.cmd.mode = MODE_IMAGING;
    rig.run_until(rig.pl.imaging_end[0] + 5.0);
    EXPECT_DOUBLE_EQ(rig.pl.buffer, 1000.0);
    EXPECT_DOUBLE_EQ(rig.pl.data_dropped, 300.0 * rig.pl.imaging_rate - 1000.0);
    EXPECT_LE(rig.meas.value[CH_PL_BUFFER_FILL], 1.0);
    EXPECT_NEAR(rig.pl.data_generated, rig.pl.data_downlinked + rig.pl.buffer + rig.pl.data_dropped, 1e-9);
}

TEST(Payload, PassLargerThanStoredDataNeverDrivesBufferNegative) {
    // Lower bound of the buffer: with imaging_rate = 5 a window stores 1500 Mbit, while a 600 s pass can
    // send 6000 Mbit, so the transmitter runs out of data mid-pass and must send only what is stored.
    Rig rig;
    rig.pl.imaging_rate = 5.0;
    rig.cmd.mode = MODE_IMAGING;
    while (rig.t < 11400.0) {
        rig.step();
        const Payload& p = rig.pl;
        ASSERT_GE(p.buffer, 0.0) << "t = " << rig.t;
        ASSERT_GE(rig.meas.value[CH_PL_BUFFER_FILL], 0.0) << "t = " << rig.t;
        ASSERT_LE(rig.meas.value[CH_PL_BUFFER_FILL], 1.0) << "t = " << rig.t;
        ASSERT_NEAR(p.data_generated, p.data_downlinked + p.buffer + p.data_dropped, 1e-9);
    }
    const Payload& p = rig.pl;
    EXPECT_DOUBLE_EQ(p.data_generated, 2 * 300.0 * 5.0);
    EXPECT_DOUBLE_EQ(p.data_downlinked, p.data_generated);  // sent = produced, not pass capacity
    EXPECT_EQ(p.buffer, 0.0);
    EXPECT_EQ(p.data_dropped, 0.0);
}

TEST(Payload, BufferFillChannelIsTheStateAtTimeT) {
    // Channels are written for time t, before the buffer is integrated over [t, t + dt]: imaging from
    // t = 0, the first sample must still read an empty buffer.
    Rig rig;
    rig.pl.imaging_start[0] = 0.0;
    rig.cmd.mode = MODE_IMAGING;
    rig.step();
    EXPECT_EQ(rig.pl.state, PL_IMAGING);
    EXPECT_EQ(rig.meas.value[CH_PL_BUFFER_FILL], 0.0);  // t = 0
    EXPECT_DOUBLE_EQ(rig.pl.buffer, rig.pl.imaging_rate);  // [0, 1] s already integrated
    rig.step();
    EXPECT_DOUBLE_EQ(rig.meas.value[CH_PL_BUFFER_FILL], rig.pl.imaging_rate / rig.pl.buffer_capacity);  // t = 1
}

TEST(Payload, DetectorNoiseIsDrawnOnEverySample) {
    // One normal draw per call from Stream::Payload, whatever the state (standby, imaging, standby), so the
    // stream position never depends on the schedule.
    Rig rig;
    rig.cmd.mode = MODE_IMAGING;
    satood::Rng ref(rig.pl.seed, satood::Stream::Payload);
    bool saw_standby = false, saw_imaging = false;
    while (rig.t < 1000.0) {
        const double temp = rig.pl.detector_temp;  // value at t, before the lag is integrated
        rig.step();
        saw_standby |= rig.pl.state == PL_STANDBY;
        saw_imaging |= rig.pl.state == PL_IMAGING;
        // 1e-12 absorbs rounding (contraction); a skipped or extra draw shifts the sample by ~0.1 K.
        ASSERT_NEAR(rig.meas.value[CH_PL_DETECTOR_TEMP], temp - 273.15 + rig.pl.detector_noise * ref.normal(),
                    1e-12)
            << "t = " << rig.t;
    }
    EXPECT_TRUE(saw_standby);
    EXPECT_TRUE(saw_imaging);
}

TEST(Payload, LatchupAddsCurrentTimesBusVoltageAndSafeClearsIt) {
    Rig rig;
    rig.power.bus_voltage = 7.8;
    rig.faults.payload_extra_current = 1.0;
    rig.step();
    EXPECT_DOUBLE_EQ(rig.pl.latchup_power, 7.8);
    EXPECT_DOUBLE_EQ(rig.demand.power[LOAD_PAYLOAD], rig.pl.standby_power + 7.8);
    rig.cmd.mode = MODE_SAFE;  // power cycle
    rig.step();
    EXPECT_EQ(rig.demand.power[LOAD_PAYLOAD], 0.0);
    EXPECT_EQ(rig.pl.latchup_power, 0.0);
}

TEST(Payload, DefaultFaultsAreBitIdenticalToNoHooks) {
    Rig a, b;
    b.faults.payload_extra_current = 0.8;
    b.faults.reset();
    for (Rig* r : {&a, &b}) r->cmd.mode = MODE_IMAGING;
    while (a.t < 11400.0) {
        a.thermal.temp[TH_PAYLOAD] = b.thermal.temp[TH_PAYLOAD] = 280.0 + 5.0 * std::sin(a.t / 900.0);
        a.step();
        b.step();
        ASSERT_EQ(a.demand.power[LOAD_PAYLOAD], b.demand.power[LOAD_PAYLOAD]);
        ASSERT_EQ(a.demand.power[LOAD_COMMS], b.demand.power[LOAD_COMMS]);
        for (int c = 0; c < CH_COUNT; ++c) ASSERT_EQ(a.meas.value[c], b.meas.value[c]);
    }
    // ... and with no latch-up the demand is exactly the state's nominal power
    EXPECT_EQ(a.pl.latchup_power, 0.0);
}

TEST(Payload, DetectorLagsThePayloadNodeAndWarmsWhileImaging) {
    Rig rig;
    const double t0 = rig.thermal.temp[TH_PAYLOAD];
    rig.thermal.temp[TH_PAYLOAD] = t0 + 10.0;  // payload node steps up by 10 K
    const int n = static_cast<int>(rig.pl.detector_tau);
    for (int k = 0; k < n; ++k) rig.step();
    EXPECT_NEAR(rig.pl.detector_temp - t0, 10.0 * (1.0 - std::exp(-1.0)), 1e-9);  // 63 % after one tau

    // Imaging: detector settles detector_imaging_rise above the payload node, so the channel is not a copy.
    rig.cmd.mode = MODE_IMAGING;
    rig.t = rig.pl.imaging_start[0];
    const double start = rig.pl.detector_temp;
    const double target = rig.thermal.temp[TH_PAYLOAD] + rig.pl.detector_imaging_rise;
    for (int k = 0; k < 290; ++k) rig.step();
    const double expected = target + (start - target) * std::exp(-290.0 / rig.pl.detector_tau);
    EXPECT_NEAR(rig.pl.detector_temp, expected, 1e-9);
    EXPECT_GT(rig.pl.detector_temp, rig.thermal.temp[TH_PAYLOAD] + 2.0);
}

TEST(Payload, ChannelsDeterministicAndOnlyOwnChannels) {
    Rig a, b;
    for (int c = 0; c < CH_COUNT; ++c) a.meas.value[c] = b.meas.value[c] = -999.0;
    for (int k = 0; k < 10; ++k) {
        a.step();
        b.step();
    }
    for (int c = 0; c < CH_COUNT; ++c) {
        EXPECT_EQ(a.meas.value[c], b.meas.value[c]) << c;
        const bool own =
            c == CH_PL_STATE || c == CH_PL_DETECTOR_TEMP || c == CH_PL_BUFFER_FILL || c == CH_COM_TX_ON;
        if (!own) {
            EXPECT_EQ(a.meas.value[c], -999.0) << c;
        }
    }
    EXPECT_NEAR(a.meas.value[CH_PL_DETECTOR_TEMP], a.pl.detector_temp - 273.15, 5 * a.pl.detector_noise);
}
