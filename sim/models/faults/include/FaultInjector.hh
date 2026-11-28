/********************************* TRICK HEADER *******************************
PURPOSE: (Deterministic fault injector of the dataset: component-level hooks at P20, sensor-level faults at
          P50, after the sensors and before the flight software, plus the root-cause labels and the event
          list of the run. FI-01 ... FI-07, docs/ARCHITECTURE.md 5, docs/notes/FAULT_INJECTOR.md)
LIBRARY DEPENDENCIES: ((faults/src/FaultInjector.cpp))
*******************************************************************************/
#ifndef SATOOD_FAULT_INJECTOR_HH
#define SATOOD_FAULT_INJECTOR_HH

#include <string>

#include "common/include/interfaces.hh"
#include "common/include/rng.hh"
#include "faults/include/FaultSpec.hh"
#include "telemetry/include/TelemetryBus.hh"

class FaultInjector {
public:
    // --- inputs (set before init) ---
    FaultSpec specs[FAULT_MAX_SPECS];    /* (--) the faults of this run */
    int n_specs;                   /* (--) number of entries used in specs */
    unsigned long long seed;       /* (--) root random seed (params.json:seed); stream Stream::Faults */
    double battery_rint_per_fade;  /* (--) battery_fade: internal resistance rises by this times the capacity
                                      fade (design choice, docs/notes/FAULT_INJECTOR.md) */
    std::string events_path;       /* (--) write_events() target; empty = no file */

    // --- outputs ---
    int n_rejected;                /* (--) specs rejected by init(): they are never applied or labelled */

    FaultInjector();

    // Append a spec (host convenience; the Trick input file writes specs / n_specs directly). Returns its
    // index, or -1 when the table is full.
    int add(const FaultSpec& spec);

    // ("initialization"), before every model: validate the specs, seed one random substream per spec, reset
    // the per-spec state. Returns n_rejected.
    int init();

    // P20 (1.0, "scheduled") from t = 0; also once at initialization so that the models' t = 0 state sees a
    // fault that is active from the start. Rewrites every hook: neutral, then the active component faults.
    void apply_component(double t, ComponentFaults& faults) const;

    // P50 (0.1, "scheduled") from t = 0, after the sensors (P40) and before the flight software (P60): the
    // active sensor faults change the measured channels in place. ADCS sensor channels are written by their
    // sensor every 0.1 s frame, the other sensor channels once per second: a channel is modified only in a
    // frame in which its sensor has just written it.
    void apply_sensor(double t, MeasurementFrame& meas);

    // P80 (1.0, "scheduled") after TelemetryBus::pack: root-cause labels of the telemetry row at time t. With
    // several faults active the one with the earliest onset is reported (ties: lowest index).
    void label(double t, TelemetryBus& bus) const;

    // ("shutdown"): the event list of the run as JSON at events_path (one object per valid spec that became
    // active before t_run_end; t_end clipped to t_run_end). Returns false if the file cannot be written; true
    // without writing if events_path is empty.
    bool write_events(double t_run_end) const;
    std::string events_json(double t_run_end) const;

    // Sensor channels a sensor-layer fault may target: kind sensor and written at P40. (pl.detector_temp is
    // written by the payload at P70, after the fault phase.)
    static bool sensor_target(int channel);
    // True for the channels their sensor rewrites every 0.1 s frame (ADCS sensors); false for the 1 Hz ones.
    static bool fast_channel(int channel);
    // Fraction of the full severity reached at time t (component families): 1 for FP_STEP, the ramp for FP_RAMP.
    static double profile_fraction(const FaultSpec& spec, double t);

    bool valid(int i) const { return i >= 0 && i < n_specs && valid_[i]; }

private:
    bool check(int i) const;

    bool valid_[FAULT_MAX_SPECS];          /* ** accepted by init() */
    satood::Rng rng_[FAULT_MAX_SPECS];     /* ** one substream per spec, derived from seed and the spec id */
    bool latched_[FAULT_MAX_SPECS];        /* ** stuck: value captured */
    double held_[FAULT_MAX_SPECS];         /* ** stuck: the captured value */
    long long second_[FAULT_MAX_SPECS];    /* ** intermittent: the second the current decision belongs to */
    bool hit_[FAULT_MAX_SPECS];            /* ** intermittent: this second is corrupted */
    double sign_[FAULT_MAX_SPECS];         /* ** intermittent: sign of this second's spike */
};

#endif
