/********************************* TRICK HEADER *******************************
PURPOSE: (FSW mode manager (SIM-10): NOMINAL_SUN / IMAGING / SAFE state machine with hysteresis,
          deliberately coarse onboard limit checks with persistence, imaging slew lead and SAFE
          recovery dwell. Reads only MEASURED channels (after the P50 sensor faults) and the payload
          request; writes ModeCommand and the fsw.mode channel. P61, 1 Hz, from t = 0.
          docs/notes/FSW_MODES.md)
LIBRARY DEPENDENCIES: ((fsw/src/ModeManager.cpp))
*******************************************************************************/
#ifndef SATOOD_MODE_MANAGER_HH
#define SATOOD_MODE_MANAGER_HH

#include "common/include/interfaces.hh"

enum { FSW_MAX_LIMITS = 8 };
// Why SAFE was entered (bit mask; diagnostic state, not a telemetry channel).
enum SafeReason { SAFE_REASON_NONE = 0, SAFE_REASON_SOC = 1, SAFE_REASON_LIMIT = 2 };

// One onboard out-of-limit check on a measured channel (deliberately coarse, like real OOL monitors).
class OnboardLimit {
public:
    int channel;         /* (--) ChannelId; -1 = unused */
    double lo;           /* (--) lower limit, channel units (configs/channels.yaml) */
    double hi;           /* (--) upper limit, channel units */
    double persistence;  /* (s) the violation must have lasted this long before it trips */
    double timer;        /* (s) how long the channel has been out of limits; < 0 = within limits */
    int tripped;         /* (--) 1 while the violation has lasted >= persistence */

    OnboardLimit() : channel(-1), lo(0.0), hi(0.0), persistence(0.0), timer(-1.0), tripped(0) {}
};

class ModeManager {
public:
    // --- parameters (input.py / params.json); defaults and rationale: docs/notes/FSW_MODES.md ---
    double soc_imaging_min;        /* (--) IMAGING is entered only above this SoC estimate */
    double soc_safe_enter;         /* (--) SAFE is entered below this SoC estimate */
    double soc_safe_exit;          /* (--) SAFE is left only above this SoC estimate */
    double soc_persistence;        /* (s) SoC must stay below soc_safe_enter this long */
    double safe_recovery_dwell;    /* (s) SoC and limits must be normal this long before leaving SAFE */
    double imaging_slew_lead;      /* (s) the nadir slew starts this long before an imaging window */
    double imaging_pointing_tol;   /* (rad) payload may image only below this estimated pointing error */
    double heater_on_temp;         /* (K) battery heater switches on below (NOMINAL_SUN, IMAGING) */
    double heater_off_temp;        /* (K) battery heater switches off above (NOMINAL_SUN, IMAGING) */
    double safe_heater_on_temp;    /* (K) battery heater switches on below (SAFE: lowered) */
    double safe_heater_off_temp;   /* (K) battery heater switches off above (SAFE: lowered) */
    int limit_count;               /* (--) number of onboard limits in use */
    OnboardLimit limits[FSW_MAX_LIMITS]; /* (--) onboard limit table */

    // --- state ---
    int mode;                      /* (--) FswMode commanded over [t, t + dt] (= fsw.mode channel) */
    int safe_reason;               /* (--) SafeReason mask of the last SAFE entry */
    int safe_limit_index;          /* (--) first tripped limit at the last SAFE entry; -1 = none */
    int safe_entries;              /* (--) number of SAFE entries since t = 0 */
    double time_in_mode;           /* (s) time since the last mode change */
    double soc_low_timer;          /* (s) how long the SoC estimate has been below soc_safe_enter; < 0 = not */
    double recovery_timer;         /* (s) how long SoC and limits have been normal in SAFE; < 0 = not */

    ModeManager();

    // ("initialization"): NOMINAL_SUN, timers cleared; writes the t = 0 command (before thermal.init reads
    // the heater thresholds).
    void init(ModeCommand& cmd);

    // (dt, "scheduled") at P61 from t = 0, after the coulomb counter (P60) and before the ADCS control law
    // (P62): evaluate the measurements of time t and command the mode for [t, t + dt].
    void step(double dt, const PayloadRequest& request, MeasurementFrame& meas, ModeCommand& cmd);

    // True while any limit is out of range right now (before persistence).
    bool any_limit_violated() const;

private:
    void enter(int new_mode);
    void command(const MeasurementFrame& meas, bool just_entered, ModeCommand& cmd) const;
};

#endif
