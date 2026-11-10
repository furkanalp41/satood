/********************************* TRICK HEADER *******************************
PURPOSE: (FSW mode manager implementation)
*******************************************************************************/
#include "fsw/include/ModeManager.hh"

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kCelsius = 273.15;  // K

// Span timer: < 0 while the condition is false; 0 on the first sample it holds; then += dt.
// "Lasted >= T" therefore means: seen on consecutive samples spanning T seconds.
double advance(double timer, bool condition, double dt) {
    if (!condition) return -1.0;
    return timer < 0.0 ? 0.0 : timer + dt;
}

OnboardLimit make_limit(int channel, double lo, double hi, double persistence) {
    OnboardLimit l;
    l.channel = channel;
    l.lo = lo;
    l.hi = hi;
    l.persistence = persistence;
    return l;
}
}  // namespace

ModeManager::ModeManager()
    // Thresholds of the mode diagram: docs/ARCHITECTURE.md 4.3. Rationale: docs/notes/FSW_MODES.md.
    : soc_imaging_min(0.50),
      soc_safe_enter(0.30),
      soc_safe_exit(0.60),
      soc_persistence(5.0),
      safe_recovery_dwell(300.0),
      imaging_slew_lead(90.0),
      imaging_pointing_tol(5.0 * kPi / 180.0),
      heater_on_temp(5.0 + kCelsius),
      heater_off_temp(10.0 + kCelsius),
      safe_heater_on_temp(2.0 + kCelsius),
      safe_heater_off_temp(6.0 + kCelsius),
      limit_count(7),
      mode(MODE_NOMINAL_SUN),
      safe_reason(SAFE_REASON_NONE),
      safe_limit_index(-1),
      safe_entries(0),
      time_in_mode(0.0),
      soc_low_timer(-1.0),
      recovery_timer(-1.0) {
    // Coarse onboard limits (channel units). Wide on purpose: they must never trip in a nominal run and
    // they miss everything subtle - which is why limit checking is a weak baseline detector.
    limits[0] = make_limit(CH_EPS_BUS_VOLTAGE, 6.6, 8.8, 10.0);   // 2S pack: 3.3 V/cell ... above CV
    limits[1] = make_limit(CH_TH_T_BATT, -5.0, 45.0, 60.0);       // Li-ion survival range (degC)
    limits[2] = make_limit(CH_TH_T_OBC, -20.0, 60.0, 60.0);       // avionics (degC)
    limits[3] = make_limit(CH_ADCS_ATT_ERR, 0.0, 20.0 * kPi / 180.0, 300.0);  // pointing lost for 5 min
    limits[4] = make_limit(CH_ADCS_GYRO_X, -0.2, 0.2, 10.0);      // tumbling (rad/s)
    limits[5] = make_limit(CH_ADCS_GYRO_Y, -0.2, 0.2, 10.0);
    limits[6] = make_limit(CH_ADCS_GYRO_Z, -0.2, 0.2, 10.0);
}

void ModeManager::init(ModeCommand& cmd) {
    mode = MODE_NOMINAL_SUN;
    safe_reason = SAFE_REASON_NONE;
    safe_limit_index = -1;
    safe_entries = 0;
    time_in_mode = 0.0;
    soc_low_timer = -1.0;
    recovery_timer = -1.0;
    for (OnboardLimit& l : limits) {
        l.timer = -1.0;
        l.tripped = 0;
    }
    const MeasurementFrame none;
    command(none, true, cmd);
}

bool ModeManager::any_limit_violated() const {
    for (int i = 0; i < limit_count && i < FSW_MAX_LIMITS; ++i)
        if (limits[i].timer >= 0.0) return true;
    return false;
}

void ModeManager::enter(int new_mode) {
    mode = new_mode;
    time_in_mode = 0.0;
    recovery_timer = -1.0;
}

void ModeManager::step(double dt, const PayloadRequest& request, MeasurementFrame& meas, ModeCommand& cmd) {
    const double soc = meas.value[CH_EPS_BATT_SOC_EST];

    // Onboard limit monitor (measured channels, i.e. after sensor faults).
    int first_tripped = -1;
    for (int i = 0; i < limit_count && i < FSW_MAX_LIMITS; ++i) {
        OnboardLimit& l = limits[i];
        if (l.channel < 0 || l.channel >= CH_COUNT) continue;
        const double v = meas.value[l.channel];
        l.timer = advance(l.timer, v < l.lo || v > l.hi, dt);
        l.tripped = l.timer >= l.persistence;
        if (l.tripped && first_tripped < 0) first_tripped = i;
    }
    soc_low_timer = advance(soc_low_timer, soc < soc_safe_enter, dt);
    const bool soc_low = soc_low_timer >= soc_persistence;

    // An imaging window is active, or close enough that the nadir slew must start now.
    const bool imaging_due = request.imaging_window ||
                             (request.time_to_imaging >= 0.0 && request.time_to_imaging <= imaging_slew_lead);

    const int previous = mode;
    time_in_mode += dt;
    if (mode != MODE_SAFE && (soc_low || first_tripped >= 0)) {
        enter(MODE_SAFE);
        safe_reason = (soc_low ? SAFE_REASON_SOC : 0) | (first_tripped >= 0 ? SAFE_REASON_LIMIT : 0);
        safe_limit_index = first_tripped;
        ++safe_entries;
    } else if (mode == MODE_SAFE) {
        // Leave only after SoC and every limit have been normal for the whole dwell (hysteresis: the exit
        // SoC is well above the entry SoC).
        recovery_timer = advance(recovery_timer, soc > soc_safe_exit && !any_limit_violated(), dt);
        if (recovery_timer >= safe_recovery_dwell) enter(MODE_NOMINAL_SUN);
    } else if (mode == MODE_NOMINAL_SUN) {
        if (imaging_due && soc > soc_imaging_min) enter(MODE_IMAGING);
    } else if (mode == MODE_IMAGING) {
        if (!imaging_due) enter(MODE_NOMINAL_SUN);
    }

    command(meas, mode != previous, cmd);
    meas.value[CH_FSW_MODE] = mode;
}

void ModeManager::command(const MeasurementFrame& meas, bool just_entered, ModeCommand& cmd) const {
    cmd.mode = mode;
    cmd.pointing = mode == MODE_IMAGING ? POINT_NADIR : POINT_SUN;
    if (mode == MODE_IMAGING) {
        // Image only once the nadir pointing is acquired. On the entry step adcs.att_err still refers to
        // the previous target (the control law runs after the mode manager), so imaging waits one step.
        cmd.payload_enable = !just_entered && meas.value[CH_ADCS_ATT_ERR] < imaging_pointing_tol;
    } else {
        cmd.payload_enable = mode == MODE_NOMINAL_SUN;
    }
    const bool safe = mode == MODE_SAFE;
    cmd.heater_on_temp = safe ? safe_heater_on_temp : heater_on_temp;
    cmd.heater_off_temp = safe ? safe_heater_off_temp : heater_off_temp;
}
