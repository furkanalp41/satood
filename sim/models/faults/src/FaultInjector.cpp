/********************************* TRICK HEADER *******************************
PURPOSE: (FaultInjector implementation)
*******************************************************************************/
#include "faults/include/FaultInjector.hh"

#include <cmath>
#include <cstdio>

#include "telemetry/include/channels_meta_gen.hh"

namespace {

constexpr double kDriftTime = 600.0;  // s: drift severity is in sigma_ref per 600 s (configs/faults.yaml)

// Every sensor fault is written as an added difference and skipped when the difference is zero. With
// severity 0 the measurement keeps its exact bits, including the sign of a zero (FI-07): y + 0.0 would turn
// -0.0 into +0.0, and (1 + s) * (y - ref) + ref is not y in floating point even for s = 0.
inline void add_delta(double& y, double delta) {
    if (delta != 0.0) y += delta;
}

// 1 Hz jobs run in the frames whose time is a whole second (frames are 0.1 s apart).
inline bool whole_second(double t) { return std::fabs(t - std::round(t)) < 1e-6; }

const char* target_name(const FaultSpec& s) {
    if (s.family > FF_NONE && s.family < FF_COUNT && satood::kFaultFamilyMeta[s.family].layer == satood::LAYER_SENSOR)
        return s.target >= 0 && s.target < CH_COUNT ? satood::kChannelMeta[s.target].name : "";
    return s.target >= satood::kComponentFirst && s.target < CT_END
               ? satood::kComponentName[s.target - satood::kComponentFirst] : "";
}

}  // namespace

FaultInjector::FaultInjector() : n_specs(0), seed(1), battery_rint_per_fade(2.0), n_rejected(0) {
    for (int i = 0; i < FAULT_MAX_SPECS; ++i) {
        valid_[i] = false;
        latched_[i] = hit_[i] = false;
        held_[i] = 0.0;
        second_[i] = -1;
        sign_[i] = 1.0;
    }
}

int FaultInjector::add(const FaultSpec& spec) {
    if (n_specs < 0 || n_specs >= FAULT_MAX_SPECS) return -1;
    specs[n_specs] = spec;
    return n_specs++;
}

bool FaultInjector::sensor_target(int channel) {
    return channel >= 0 && channel < CH_COUNT && satood::kChannelMeta[channel].kind == satood::KIND_SENSOR &&
           channel != CH_PL_DETECTOR_TEMP;
}

bool FaultInjector::fast_channel(int channel) {
    return channel >= CH_ADCS_GYRO_X && channel <= CH_ADCS_RW3_CURRENT;
}

double FaultInjector::profile_fraction(const FaultSpec& spec, double t) {
    if (spec.profile != FP_RAMP) return 1.0;
    const double f = (t - spec.t_onset) / spec.p[0];
    return f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
}

bool FaultInjector::check(int i) const {
    const FaultSpec& s = specs[i];
    if (s.family <= FF_NONE || s.family >= FF_COUNT) return false;
    if (!std::isfinite(s.severity) || !std::isfinite(s.t_onset) || !std::isfinite(s.t_end)) return false;
    if (s.t_onset < 0.0 || (s.t_end >= 0.0 && s.t_end <= s.t_onset)) return false;
    for (int k = 0; k < i; ++k)
        if (specs[k].id == s.id) return false;  // the id selects the substream and names the fault in the labels
    const satood::FaultFamilyMeta& fam = satood::kFaultFamilyMeta[s.family];
    if (fam.layer == satood::LAYER_SENSOR) {
        if (!sensor_target(s.target)) return false;
        if (s.family == FF_INTERMITTENT && !(s.p[0] >= 0.0 && s.p[0] <= 1.0)) return false;
        return true;
    }
    if (s.target < fam.target_first || s.target >= fam.target_first + fam.target_count) return false;
    if (s.profile != FP_STEP && s.profile != FP_RAMP) return false;
    if (s.profile == FP_RAMP && !(s.p[0] > 0.0)) return false;
    switch (s.family) {  // physical sanity; the campaign ranges (faults.yaml) are narrower
        case FF_SOLAR_DEGRADATION: return s.severity >= 0.0 && s.severity <= 1.0;
        case FF_BATTERY_FADE: return s.severity >= 0.0 && s.severity < 1.0;
        case FF_RW_FRICTION:
        case FF_PAYLOAD_LATCHUP: return s.severity >= 0.0;
        case FF_COATING_DEGRADATION: return s.severity >= 0.0 && s.severity <= 1.0;
        default: return true;
    }
}

int FaultInjector::init() {
    if (n_specs < 0) n_specs = 0;
    if (n_specs > FAULT_MAX_SPECS) n_specs = FAULT_MAX_SPECS;
    n_rejected = 0;
    for (int i = 0; i < FAULT_MAX_SPECS; ++i) {
        valid_[i] = i < n_specs && check(i);
        if (i < n_specs && !valid_[i]) ++n_rejected;
        latched_[i] = hit_[i] = false;
        held_[i] = 0.0;
        second_[i] = -1;
        sign_[i] = 1.0;
        // One substream per fault id: adding or removing another fault never changes this one's draws.
        const std::uint64_t id = static_cast<std::uint64_t>(static_cast<long long>(specs[i].id));
        rng_[i].seed(satood::splitmix64(seed + 0x9E3779B97F4A7C15ull * (id + 1)), satood::Stream::Faults);
    }
    return n_rejected;
}

void FaultInjector::apply_component(double t, ComponentFaults& c) const {
    c.reset();
    for (int i = 0; i < n_specs; ++i) {
        const FaultSpec& s = specs[i];
        if (!valid_[i] || !s.active(t) || satood::kFaultFamilyMeta[s.family].layer != satood::LAYER_COMPONENT) continue;
        const double level = s.severity * profile_fraction(s, t);
        switch (s.family) {
            case FF_SOLAR_DEGRADATION: c.panel_eta_mult[s.target - CT_PANEL_PX] *= 1.0 - level; break;
            case FF_BATTERY_FADE:
                c.batt_capacity_mult *= 1.0 - level;
                c.batt_rint_mult *= 1.0 + battery_rint_per_fade * level;
                break;
            case FF_RW_FRICTION:  // severity is the multiplier itself; a ramp goes from 1 to severity
                c.rw_friction_mult[s.target - CT_RW1] *= 1.0 + (s.severity - 1.0) * profile_fraction(s, t);
                break;
            case FF_HEATER_STUCK_ON: c.heater_stuck_on = 1; break;
            case FF_PAYLOAD_LATCHUP: c.payload_extra_current += level; break;
            case FF_COATING_DEGRADATION: {  // darkening fractions combine: 1 - (1 - d1)(1 - d2) = d1 + d2 (1 - d1)
                double& d = c.face_alpha_darkening[s.target - CT_FACE_PX];
                d += level * (1.0 - d);  // this form is exact for a single fault (d = level)
                break;
            }
            default: break;
        }
    }
}

void FaultInjector::apply_sensor(double t, MeasurementFrame& meas) {
    const bool slow_frame = whole_second(t);
    for (int i = 0; i < n_specs; ++i) {
        const FaultSpec& s = specs[i];
        if (!valid_[i] || satood::kFaultFamilyMeta[s.family].layer != satood::LAYER_SENSOR) continue;
        if (!s.active(t)) {
            latched_[i] = false;
            continue;
        }
        if (s.family == FF_INTERMITTENT) {
            // One decision per second, taken in the first frame of the second and held for all its frames, so
            // that the flight software and the 1 Hz telemetry see the same corrupted second. Both numbers are
            // drawn every second: the sequence of hits does not depend on the amplitude.
            const long long second = static_cast<long long>(std::floor(t + 1e-6));
            if (second != second_[i]) {
                second_[i] = second;
                hit_[i] = rng_[i].uniform() < s.p[0];
                sign_[i] = rng_[i].uniform() < 0.5 ? -1.0 : 1.0;
            }
        }
        if (!fast_channel(s.target) && !slow_frame) continue;  // its sensor has not written in this frame
        const satood::ChannelMeta& ch = satood::kChannelMeta[s.target];
        double& y = meas.value[s.target];
        switch (s.family) {
            case FF_BIAS: add_delta(y, s.severity * ch.sigma_ref); break;
            case FF_DRIFT: add_delta(y, s.severity * ch.sigma_ref * (t - s.t_onset) / kDriftTime); break;
            case FF_STUCK:
                if (!latched_[i]) {
                    held_[i] = y;
                    latched_[i] = true;
                }
                y = held_[i];
                break;
            case FF_NOISE: add_delta(y, s.severity * ch.sigma_ref * rng_[i].normal()); break;
            case FF_SCALE: add_delta(y, s.severity * (y - ch.scale_ref)); break;
            case FF_INTERMITTENT:
                if (hit_[i]) add_delta(y, sign_[i] * s.severity * ch.sigma_ref);
                break;
            default: break;
        }
    }
}

void FaultInjector::label(double t, TelemetryBus& bus) const {
    int first = -1;
    for (int i = 0; i < n_specs; ++i) {
        if (!valid_[i] || !specs[i].active(t)) continue;
        if (first < 0 || specs[i].t_onset < specs[first].t_onset) first = i;
    }
    if (first < 0) {
        bus.fault_active = 0;
        bus.fault_id = -1;
        bus.fault_family = FF_NONE;
        bus.fault_target = -1;
        bus.fault_severity = 0.0;
        return;
    }
    bus.fault_active = 1;
    bus.fault_id = specs[first].id;
    bus.fault_family = specs[first].family;
    bus.fault_target = specs[first].target;
    bus.fault_severity = specs[first].severity;
}

std::string FaultInjector::events_json(double t_run_end) const {
    std::string out = "[";
    bool any = false;
    for (int i = 0; i < n_specs; ++i) {
        if (!valid_[i]) continue;
        const FaultSpec& s = specs[i];
        if (s.t_onset >= t_run_end) continue;  // would start after the run: never active, never labelled
        const double t_end = s.t_end < 0.0 || s.t_end > t_run_end ? t_run_end : s.t_end;
        char buf[640];
        std::snprintf(buf, sizeof buf,
                      "%s\n  {\"fault_id\": %d, \"family\": \"%s\", \"family_code\": %d, \"target\": \"%s\", "
                      "\"target_id\": %d, \"t_onset\": %.17g, \"t_end\": %.17g, \"severity\": %.17g, "
                      "\"profile\": \"%s\", \"p\": [%.17g, %.17g, %.17g, %.17g]}",
                      any ? "," : "", s.id, satood::kFaultFamilyMeta[s.family].name, s.family, target_name(s),
                      s.target, s.t_onset, t_end, s.severity, s.profile == FP_RAMP ? "ramp" : "step", s.p[0],
                      s.p[1], s.p[2], s.p[3]);
        out += buf;
        any = true;
    }
    out += any ? "\n]\n" : "]\n";
    return out;
}

bool FaultInjector::write_events(double t_run_end) const {
    if (events_path.empty()) return true;
    std::FILE* f = std::fopen(events_path.c_str(), "w");
    if (!f) return false;
    const std::string text = events_json(t_run_end);
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}
