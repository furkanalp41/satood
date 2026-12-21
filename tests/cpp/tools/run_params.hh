// params.json -> Spacecraft (T22): the Trick-free side of the single parameter path of a campaign run.
//
// The same file is applied to the Trick simulation by sim/Modified_data/campaign_params.py. KEEP THE TWO IN
// STEP: a key read here must be read there, with the same unit conversion written in the same order (the two
// runs are compared bit for bit by `make run-campaign`). Keys and units: docs/notes/CAMPAIGN.md.
//
//   seed, duration_s, epoch_jd, ltan_hours
//   orbit    {altitude_m, inclination_deg, arg_lat0_deg}
//   payload  {imaging: [[start, end], ...], passes: [[start, end], ...]}          (s, run time)
//   initial  {temp_k[10], soc, wheel_speed[3], q[4], w[3], q_est[4], gyro_bias_est[3]}   (written by the
//            pre-roll: the state that needs longer than the 600 s warm-up to settle)
//   faults   [{fault_id, family, target, t_onset, t_end, severity, profile, p}]
//   preroll  {duration_s, period_s, imaging, passes}                               (read by --preroll only)
//
// Other top-level keys (run_id, campaign, beta_deg, schedule, sim_commit, ...) are provenance: not read.
// Inside the sections above an unknown key is an error, so a misspelt parameter cannot be silently ignored.
#ifndef SATOOD_RUN_PARAMS_HH
#define SATOOD_RUN_PARAMS_HH

#include <cmath>
#include <initializer_list>
#include <string>

#include "common/include/constants.hh"
#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"
#include "json_min.hh"

namespace satood {

struct RunParams {
    unsigned long long seed = 1;
    double duration = 11400.0;        // (s) length of the run to simulate (the pre-roll's own in pre-roll mode)
    double preroll_period = 0.0;      // (s) orbit period assumed by the planner; pre-roll mode only
    double arg_lat0 = 0.0;            // (rad) orbit phase of the campaign run at t = 0
};

enum class ParamsMode {
    Run,     // the campaign run itself
    Preroll  // the fault-free run that ends where the campaign run starts (schedule from `preroll`, default
             // initial state, no faults, epoch moved back by the pre-roll duration)
};

namespace params_detail {

using json::Value;

inline bool fail(std::string& error, const std::string& what) {
    error = "params: " + what;
    return false;
}

inline bool known_keys(const Value& obj, const std::string& where, std::initializer_list<const char*> allowed,
                       std::string& error) {
    if (!obj.is(Value::Object)) return fail(error, where + " must be an object");
    for (const auto& m : obj.members) {
        bool ok = false;
        for (const char* k : allowed) ok = ok || m.first == k;
        if (!ok) return fail(error, "unknown key " + where + "." + m.first);
    }
    return true;
}

inline bool number(const Value& v, const std::string& where, double& out, std::string& error) {
    if (!v.is(Value::Number)) return fail(error, where + " must be a number");
    out = v.number;
    return true;
}

inline bool numbers(const Value& v, const std::string& where, size_t n, double* out, std::string& error) {
    if (!v.is(Value::Array) || v.items.size() != n)
        return fail(error, where + " must be a list of " + std::to_string(n) + " numbers");
    for (size_t k = 0; k < n; ++k)
        if (!number(v.items[k], where, out[k], error)) return false;
    return true;
}

// Non-negative integer, read from the source text (exact above 2^53).
inline bool unsigned_integer(const Value& v, const std::string& where, unsigned long long& out,
                             std::string& error) {
    if (!v.is(Value::Number) || v.text.empty() || v.text.find_first_not_of("0123456789") != std::string::npos)
        return fail(error, where + " must be a non-negative integer");
    errno = 0;
    out = std::strtoull(v.text.c_str(), nullptr, 10);
    if (errno != 0) return fail(error, where + " is out of range");
    return true;
}

// [[start, end], ...] -> the payload's window tables.
inline bool windows(const Value& v, const std::string& where, int& count, double* start, double* end,
                    std::string& error) {
    if (!v.is(Value::Array)) return fail(error, where + " must be a list of [start, end]");
    if (v.items.size() > static_cast<size_t>(PAYLOAD_MAX_WINDOWS))
        return fail(error, where + ": at most " + std::to_string(PAYLOAD_MAX_WINDOWS) + " windows");
    for (size_t k = 0; k < v.items.size(); ++k) {
        double w[2];
        if (!numbers(v.items[k], where + "[" + std::to_string(k) + "]", 2, w, error)) return false;
        if (!(w[1] > w[0])) return fail(error, where + "[" + std::to_string(k) + "]: end must be after start");
        start[k] = w[0];
        end[k] = w[1];
    }
    count = static_cast<int>(v.items.size());
    return true;
}

inline bool schedule(const Value& section, const std::string& where, bool strict, Payload& payload,
                     std::string& error) {
    if (strict && !known_keys(section, where, {"imaging", "passes"}, error)) return false;
    payload.imaging_count = payload.pass_count = 0;  // a campaign run has exactly the windows of its file
    if (const Value* v = section.find("imaging"))
        if (!windows(*v, where + ".imaging", payload.imaging_count, payload.imaging_start, payload.imaging_end,
                     error))
            return false;
    if (const Value* v = section.find("passes"))
        if (!windows(*v, where + ".passes", payload.pass_count, payload.pass_start, payload.pass_end, error))
            return false;
    return true;
}

}  // namespace params_detail

// Family name (configs/faults.yaml) -> FaultFamily, or -1.
inline int fault_family_by_name(const std::string& name) {
    for (int k = 1; k < FF_COUNT; ++k)
        if (name == kFaultFamilyMeta[k].name) return k;
    return -1;
}

// Target name -> ChannelId (sensor families) or ComponentId (component families), or -1.
inline int fault_target_by_name(int family, const std::string& name) {
    if (family <= FF_NONE || family >= FF_COUNT) return -1;
    if (kFaultFamilyMeta[family].layer == LAYER_SENSOR) {
        for (int c = 0; c < CH_COUNT; ++c)
            if (name == kChannelMeta[c].name) return c;
    } else {
        for (int c = kComponentFirst; c < CT_END; ++c)
            if (name == kComponentName[c - kComponentFirst]) return c;
    }
    return -1;
}

// One entry of params.faults -> FaultSpec. Whether the spec is physically valid is FaultInjector::init()'s job.
inline bool fault_from_json(const json::Value& f, const std::string& where, FaultSpec& spec, std::string& error) {
    using namespace params_detail;
    if (!known_keys(f, where, {"fault_id", "family", "target", "t_onset", "t_end", "severity", "profile", "p"},
                    error))
        return false;
    for (const char* key : {"fault_id", "family", "target", "t_onset"})
        if (!f.find(key)) return fail(error, where + ": missing key " + key);
    unsigned long long id = 0;
    if (!unsigned_integer(*f.find("fault_id"), where + ".fault_id", id, error)) return false;
    if (id > 32767) return fail(error, where + ".fault_id must be at most 32767 (label column is int16)");
    spec = FaultSpec();
    spec.id = static_cast<int>(id);
    const Value& family = *f.find("family");
    const Value& target = *f.find("target");
    if (!family.is(Value::String) || !target.is(Value::String))
        return fail(error, where + ": family and target must be names");
    spec.family = fault_family_by_name(family.text);
    if (spec.family < 0) return fail(error, where + ": unknown family " + family.text);
    spec.target = fault_target_by_name(spec.family, target.text);
    if (spec.target < 0) return fail(error, where + ": unknown target " + target.text + " for " + family.text);
    if (!number(*f.find("t_onset"), where + ".t_onset", spec.t_onset, error)) return false;
    if (const Value* v = f.find("t_end"))
        if (!number(*v, where + ".t_end", spec.t_end, error)) return false;
    if (const Value* v = f.find("severity"))
        if (!number(*v, where + ".severity", spec.severity, error)) return false;
    if (const Value* v = f.find("profile")) {
        if (v->is(Value::String) && v->text == "step") spec.profile = FP_STEP;
        else if (v->is(Value::String) && v->text == "ramp") spec.profile = FP_RAMP;
        else return fail(error, where + ".profile must be \"step\" or \"ramp\"");
    }
    if (const Value* v = f.find("p")) {
        if (!v->is(Value::Array) || v->items.size() > 4) return fail(error, where + ".p: at most 4 numbers");
        for (size_t k = 0; k < v->items.size(); ++k)
            if (!number(v->items[k], where + ".p", spec.p[k], error)) return false;
    }
    return true;
}

// Applies params.json to a freshly constructed Spacecraft (before init()). Returns false and sets `error` if
// the file does not have the documented form; the spacecraft is then partly configured and must not be run.
inline bool apply_run_params(const json::Value& p, ParamsMode mode, Spacecraft& sc, RunParams& run,
                             std::string& error) {
    using namespace params_detail;
    if (!p.is(Value::Object)) return fail(error, "the document must be an object");
    const bool preroll = mode == ParamsMode::Preroll;

    if (const Value* v = p.find("seed"))
        if (!unsigned_integer(*v, "seed", run.seed, error)) return false;
    sc.set_seed(run.seed);

    if (const Value* v = p.find("duration_s"))
        if (!number(*v, "duration_s", run.duration, error)) return false;

    if (const Value* v = p.find("epoch_jd"))
        if (!number(*v, "epoch_jd", sc.environment.epoch_jd, error)) return false;
    if (const Value* v = p.find("ltan_hours"))
        if (!number(*v, "ltan_hours", sc.environment.ltan_hours, error)) return false;

    if (const Value* orbit = p.find("orbit")) {
        if (!known_keys(*orbit, "orbit", {"altitude_m", "inclination_deg", "arg_lat0_deg"}, error)) return false;
        double deg = 0.0;
        if (const Value* v = orbit->find("altitude_m"))
            if (!number(*v, "orbit.altitude_m", sc.environment.orbit.altitude, error)) return false;
        // Degrees -> radians as deg * pi / 180, left to right: the Trick input file writes the same expression.
        if (const Value* v = orbit->find("inclination_deg")) {
            if (!number(*v, "orbit.inclination_deg", deg, error)) return false;
            sc.environment.orbit.inclination = deg * kPi / 180.0;
        }
        if (const Value* v = orbit->find("arg_lat0_deg")) {
            if (!number(*v, "orbit.arg_lat0_deg", deg, error)) return false;
            sc.environment.orbit.arg_lat0 = deg * kPi / 180.0;
        }
    }
    run.arg_lat0 = sc.environment.orbit.arg_lat0;

    if (preroll) {
        const Value* pre = p.find("preroll");
        if (!pre) return fail(error, "preroll section is missing");
        if (!known_keys(*pre, "preroll", {"duration_s", "period_s", "imaging", "passes", "orbits"}, error))
            return false;
        if (!pre->find("duration_s") || !pre->find("period_s"))
            return fail(error, "preroll needs duration_s and period_s");
        if (!number(*pre->find("duration_s"), "preroll.duration_s", run.duration, error)) return false;
        if (!number(*pre->find("period_s"), "preroll.period_s", run.preroll_period, error)) return false;
        if (!schedule(*pre, "preroll", false, sc.payload, error)) return false;
        // The pre-roll ends at the epoch of the campaign run.
        sc.environment.epoch_jd -= run.duration / 86400.0;
    } else {
        if (const Value* payload = p.find("payload"))
            if (!schedule(*payload, "payload", true, sc.payload, error)) return false;

        if (const Value* init = p.find("initial")) {
            if (!known_keys(*init, "initial",
                            {"temp_k", "soc", "wheel_speed", "q", "w", "q_est", "gyro_bias_est"}, error))
                return false;
            if (const Value* v = init->find("temp_k"))
                if (!numbers(*v, "initial.temp_k", TH_NODE_COUNT, sc.thermal.p.temp0, error)) return false;
            if (const Value* v = init->find("soc"))
                if (!number(*v, "initial.soc", sc.eps.p.soc0, error)) return false;
            if (const Value* v = init->find("wheel_speed"))
                if (!numbers(*v, "initial.wheel_speed", RW_COUNT, sc.adcs_dyn.wheel_speed0, error)) return false;
            if (const Value* v = init->find("q"))
                if (!numbers(*v, "initial.q", 4, sc.adcs_dyn.q0, error)) return false;
            if (const Value* v = init->find("w"))
                if (!numbers(*v, "initial.w", 3, sc.adcs_dyn.w0, error)) return false;
            // Flight-software estimator: without it a run that starts in eclipse has no attitude solution until
            // sunrise (TRIAD needs the Sun), reports att_err = pi and trips the onboard pointing limit into SAFE.
            if (init->find("q_est") || init->find("gyro_bias_est")) {
                if (!init->find("q_est") || !init->find("gyro_bias_est"))
                    return fail(error, "initial.q_est and initial.gyro_bias_est come together");
                if (!numbers(*init->find("q_est"), "initial.q_est", 4, sc.adcs_fsw.q_est, error)) return false;
                if (!numbers(*init->find("gyro_bias_est"), "initial.gyro_bias_est", 3, sc.adcs_fsw.bias_est,
                             error))
                    return false;
                sc.adcs_fsw.initialized = 1;
            }
        }

        if (const Value* faults = p.find("faults")) {
            if (!faults->is(Value::Array)) return fail(error, "faults must be a list");
            for (size_t k = 0; k < faults->items.size(); ++k) {
                FaultSpec spec;
                if (!fault_from_json(faults->items[k], "faults[" + std::to_string(k) + "]", spec, error))
                    return false;
                if (sc.injector.add(spec) < 0)
                    return fail(error, "at most " + std::to_string(FAULT_MAX_SPECS) + " faults per run");
            }
        }
    }
    if (!(run.duration > 0.0) || run.duration != std::floor(run.duration))
        return fail(error, "duration_s must be a positive whole number of seconds");
    return true;
}

}  // namespace satood

#endif
