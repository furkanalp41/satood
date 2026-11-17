/********************************* TRICK HEADER *******************************
PURPOSE: (One injected fault: family, target, active interval, severity. Plain data, filled from the input file.
          docs/ARCHITECTURE.md 5.1, docs/notes/FAULT_INJECTOR.md)
*******************************************************************************/
#ifndef SATOOD_FAULT_SPEC_HH
#define SATOOD_FAULT_SPEC_HH

enum { FAULT_MAX_SPECS = 8 };  // size of FaultInjector::specs (FI-08: several faults per run)

// Time profile of a component-layer fault. Sensor-layer families have a fixed profile each (bias: step,
// drift: ramp, ...) and ignore this field.
enum FaultProfile {
    FP_STEP = 0,  // full severity from t_onset
    FP_RAMP = 1   // linear from 0 at t_onset to full severity at t_onset + p[0], then held
};

class FaultSpec {
public:
    int id;           /* (--) unique within the run; reported in the labels, selects the random substream */
    int family;       /* (--) FaultFamily (configs/faults.yaml) */
    int target;       /* (--) ChannelId for sensor families, ComponentId for component families */
    double t_onset;   /* (s) start of the active interval */
    double t_end;     /* (s) end of the active interval, exclusive: active while t_onset <= t < t_end.
                         Negative = until the end of the run. */
    double severity;  /* (--) signed. Unit per family: sigma_ref multiples (bias, noise, intermittent), sigma_ref
                         per 600 s (drift), fraction (scale, solar_degradation, battery_fade,
                         coating_degradation), multiplier (rw_friction), A (payload_latchup); unused for stuck
                         and heater_stuck_on. */
    int profile;      /* (--) FaultProfile, component families only */
    double p[4];      /* (--) family parameters. intermittent: p[0] = probability per second.
                         FP_RAMP: p[0] = ramp time (s). Others unused. */

    FaultSpec() : id(0), family(0), target(-1), t_onset(0.0), t_end(-1.0), severity(0.0), profile(FP_STEP),
                  p{0.0, 0.0, 0.0, 0.0} {}

    // Root cause active at time t (half-open interval, like the payload windows).
    bool active(double t) const { return t >= t_onset && (t_end < 0.0 || t < t_end); }
};

#endif
