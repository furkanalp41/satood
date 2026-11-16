/********************************* TRICK HEADER *******************************
PURPOSE: (Payload + communications model implementation)
*******************************************************************************/
#include "payload/include/Payload.hh"

#include <algorithm>
#include <cmath>

namespace {
constexpr double kCelsius = 273.15;  // K
}

Payload::Payload()
    // Values and sources: docs/notes/PAYLOAD_MODEL.md. Default schedule covers the 2-orbit nominal run
    // (11 400 s): one imaging window per orbit, one ground pass per orbit. The imaging windows lie in
    // sunlight: the nominal run's eclipses are [1360, 3470) and [7030, 9140) s (adcs.sun_valid = 0), so
    // optical imaging there would be unphysical and would hide the imaging -> nadir -> panel-angle -> power
    // coupling.
    : imaging_count(2),
      imaging_start{500.0, 6170.0},
      imaging_end{800.0, 6470.0},
      pass_count(2),
      pass_start{3000.0, 8700.0},
      pass_end{3600.0, 9300.0},
      imaging_power(5.0),
      standby_power(0.5),
      tx_power(4.0),
      imaging_rate(20.0),
      downlink_rate(10.0),
      buffer_capacity(32000.0),
      detector_tau(120.0),
      detector_imaging_rise(3.0),
      detector_noise(0.1),
      seed(1),
      state(PL_STANDBY),
      tx_on(0),
      detector_temp(293.15),
      buffer(0.0),
      data_generated(0.0),
      data_downlinked(0.0),
      data_dropped(0.0),
      latchup_power(0.0) {}

bool Payload::in_window(double t, int count, const double* start, const double* end) {
    for (int i = 0; i < std::min(count, static_cast<int>(PAYLOAD_MAX_WINDOWS)); ++i)
        if (t >= start[i] && t < end[i]) return true;
    return false;
}

double Payload::time_to_next_window(double t, int count, const double* start) {
    double best = -1.0;
    for (int i = 0; i < std::min(count, static_cast<int>(PAYLOAD_MAX_WINDOWS)); ++i) {
        const double wait = start[i] - t;
        if (wait >= 0.0 && (best < 0.0 || wait < best)) best = wait;
    }
    return best;
}

void Payload::init(const ThermalState& thermal, PowerDemand& demand) {
    rng.seed(seed, satood::Stream::Payload);
    detector_temp = thermal.temp[TH_PAYLOAD];
    buffer = data_generated = data_downlinked = data_dropped = 0.0;
    state = PL_STANDBY;
    tx_on = 0;
    latchup_power = 0.0;
    demand.power[LOAD_PAYLOAD] = standby_power;
    demand.power[LOAD_COMMS] = 0.0;
}

void Payload::step(double dt, double t, const ModeCommand& cmd, const PowerState& power,
                   const ThermalState& thermal, const ComponentFaults& faults, PowerDemand& demand,
                   PayloadRequest& request, MeasurementFrame& meas) {
    const bool imaging_window = in_window(t, imaging_count, imaging_start, imaging_end);
    const bool pass = in_window(t, pass_count, pass_start, pass_end);
    const bool safe = cmd.mode == MODE_SAFE;

    // Requests to FSW (information; FSW decides the mode and the pointing). time_to_imaging lets FSW start
    // the nadir slew ahead of the window (T18).
    request.imaging_window = imaging_window;
    request.downlink_window = pass;
    request.time_to_imaging = imaging_window ? 0.0 : time_to_next_window(t, imaging_count, imaging_start);

    // Payload state: off in SAFE (power-cycled, which clears a latch-up only while SAFE lasts: an active C5
    // returns on exit) and off while the EPS undervoltage protection has opened its switch (no power: no
    // images, no data); imaging only when FSW is in IMAGING and allows it, standby otherwise.
    if (safe || !power.load_enabled[LOAD_PAYLOAD]) state = PL_OFF;
    else if (imaging_window && cmd.mode == MODE_IMAGING && cmd.payload_enable) state = PL_IMAGING;
    else state = PL_STANDBY;
    // Transmitter (ADR-009): on during a ground pass unless SAFE or shed by the EPS.
    tx_on = pass && !safe && power.load_enabled[LOAD_COMMS];

    // C5 latch-up: extra current on the powered payload, converted with the bus voltage EPS wrote at t.
    latchup_power = state != PL_OFF ? faults.payload_extra_current * power.bus_voltage : 0.0;
    const double base = state == PL_IMAGING ? imaging_power : state == PL_STANDBY ? standby_power : 0.0;
    demand.power[LOAD_PAYLOAD] = base + latchup_power;
    demand.power[LOAD_COMMS] = tx_on ? tx_power : 0.0;

    // Channels at time t; the noise sample is drawn on every call (determinism).
    const double noise = detector_noise * rng.normal();
    meas.value[CH_PL_STATE] = state;
    meas.value[CH_PL_DETECTOR_TEMP] = detector_temp - kCelsius + noise;
    meas.value[CH_PL_BUFFER_FILL] = buffer / buffer_capacity;
    meas.value[CH_COM_TX_ON] = tx_on;

    // Data buffer over [t, t + dt]: produced = sent + stored + dropped.
    const double produced = state == PL_IMAGING ? imaging_rate * dt : 0.0;
    data_generated += produced;
    buffer += produced;
    const double dropped = std::max(0.0, buffer - buffer_capacity);
    buffer -= dropped;
    data_dropped += dropped;
    const double sent = tx_on ? std::min(buffer, downlink_rate * dt) : 0.0;
    buffer -= sent;
    data_downlinked += sent;

    // Detector: first-order lag to the payload node (+ self-heating while imaging), exact for constant input.
    const double target = thermal.temp[TH_PAYLOAD] + (state == PL_IMAGING ? detector_imaging_rise : 0.0);
    detector_temp = target + (detector_temp - target) * std::exp(-dt / detector_tau);
}
