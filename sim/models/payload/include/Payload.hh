/********************************* TRICK HEADER *******************************
PURPOSE: (Payload + communications (ADR-009): imaging schedule and state, payload and transmitter
          power demand, latch-up hook, detector temperature (first-order lag on the payload thermal
          node), data buffer filled by imaging and drained by downlink during ground passes.
          P70 1 Hz from t = 0. docs/notes/PAYLOAD_MODEL.md)
LIBRARY DEPENDENCIES: ((payload/src/Payload.cpp))
*******************************************************************************/
#ifndef SATOOD_PAYLOAD_HH
#define SATOOD_PAYLOAD_HH

#include "common/include/interfaces.hh"
#include "common/include/rng.hh"

enum { PAYLOAD_MAX_WINDOWS = 64 };  // 15-orbit pre-roll of a dense schedule: 2 windows per orbit (T22)
enum PayloadState { PL_OFF = 0, PL_STANDBY = 1, PL_IMAGING = 2 };  // = pl.state channel

class Payload {
public:
    // --- schedule (params.json): [start, end) in simulation time ---
    int imaging_count;                              /* (--) number of imaging windows */
    double imaging_start[PAYLOAD_MAX_WINDOWS];      /* (s) */
    double imaging_end[PAYLOAD_MAX_WINDOWS];        /* (s) */
    int pass_count;                                 /* (--) number of ground-station passes */
    double pass_start[PAYLOAD_MAX_WINDOWS];         /* (s) */
    double pass_end[PAYLOAD_MAX_WINDOWS];           /* (s) */

    // --- power ---
    double imaging_power;                           /* (W) camera while imaging */
    double standby_power;                           /* (W) camera electronics powered, not imaging */
    double tx_power;                                /* (W) transmitter while on */

    // --- data (in megabits; Trick has no data unit, hence --) ---
    double imaging_rate;                            /* (--) Mbit/s produced while imaging */
    double downlink_rate;                           /* (--) Mbit/s sent while the transmitter is on */
    double buffer_capacity;                         /* (--) Mbit; data beyond it is dropped */

    // --- detector ---
    double detector_tau;                            /* (s) first-order lag to the payload node */
    double detector_imaging_rise;                   /* (K) steady-state self-heating while imaging */
    double detector_noise;                          /* (K) 1-sigma sensor noise */
    unsigned long long seed;                        /* (--) root random seed (params.json:seed) */

    // --- state ---
    int state;                                      /* (--) PayloadState over [t, t + dt] */
    int tx_on;                                      /* (--) transmitter on over [t, t + dt] */
    double detector_temp;                           /* (K) detector temperature */
    double buffer;                                  /* (--) Mbit stored */
    double data_generated;                          /* (--) Mbit produced since t = 0 */
    double data_downlinked;                         /* (--) Mbit sent since t = 0 */
    double data_dropped;                            /* (--) Mbit lost to a full buffer since t = 0 */
    double latchup_power;                           /* (W) extra power drawn by a latch-up */

    satood::Rng rng;                                /* ** deterministic stream (Stream::Payload) */

    Payload();

    // ("initialization"): detector at the payload node temperature, empty buffer.
    // Initial state (standby, empty buffer) and its t = 0 power demand, which EPS uses for its t = 0 operating
    // point (S_define: payload init P5 before EPS init P6).
    void init(const ThermalState& thermal, PowerDemand& demand);

    // (dt, "scheduled") at P70 from t = 0, after FSW: decide state and transmitter for [t, t + dt] from the
    // schedule at t and the FSW command; write demand (LOAD_PAYLOAD, LOAD_COMMS), the request to FSW and the
    // pl.* / com.tx_on channels for time t; then integrate buffer and detector over [t, t + dt].
    void step(double dt, double t, const ModeCommand& cmd, const PowerState& power,
              const ThermalState& thermal, const ComponentFaults& faults, PowerDemand& demand,
              PayloadRequest& request, MeasurementFrame& meas);

    static bool in_window(double t, int count, const double* start, const double* end);
    // Time (s) until the next window start at or after t; < 0 if there is none.
    static double time_to_next_window(double t, int count, const double* start);
};

#endif
