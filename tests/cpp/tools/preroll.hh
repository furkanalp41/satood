// Pre-roll of a campaign run (T22, ADR-011): a fault-free run of the same spacecraft on the same orbit that ENDS
// where the campaign run starts. Its final state becomes the `initial` section of params.json, so that the
// campaign run starts in the periodic thermal / power regime instead of the 20 degC, SoC 0.8 defaults
// (docs/notes/CAMPAIGN.md; the transient it replaces is measured in docs/notes/INTEGRATION.md).
#ifndef SATOOD_PREROLL_HH
#define SATOOD_PREROLL_HH

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "common/include/constants.hh"
#include "common/include/vec.hh"
#include "run_params.hh"

namespace satood {

inline double wrap_pi(double a) {
    a = std::fmod(a + kPi, 2.0 * kPi);
    if (a < 0.0) a += 2.0 * kPi;
    return a - kPi;
}

// Argument of latitude (rad): angle from the ascending node to the spacecraft, in the direction of motion.
inline double argument_of_latitude(const double r_eci[3], const double v_eci[3]) {
    const Vec3 r = Vec3::from(r_eci);
    const Vec3 h = r.cross(Vec3::from(v_eci)).unit();
    const Vec3 node{-h.y, h.x, 0.0};  // z x h: towards the ascending node (not normalised)
    return std::atan2(r.dot(h.cross(node)), r.dot(node));
}

// Right ascension of the ascending node (rad) of an orbit state.
inline double node_right_ascension(const double r_eci[3], const double v_eci[3]) {
    const Vec3 h = Vec3::from(r_eci).cross(Vec3::from(v_eci));
    return std::atan2(h.x, -h.y);
}

// Initial argument of latitude of the pre-roll such that, `duration` seconds later, the spacecraft is at
// argument of latitude `target`. Found by propagating the orbit alone (same propagator and step as the full
// run). With J2 the mean rate depends on where the orbit starts (the circular start is an osculating state), so
// the final phase is not simply start + n * duration: over 15 orbits it swings by several degrees with the
// start. Solved by the secant method on the miss angle. `env` is the environment configured for the pre-roll
// (epoch already moved back).
inline double preroll_arg_lat0(const Environment& env, double target, double duration, double* miss_out = nullptr) {
    auto miss_of = [&](double start) {
        Environment e = env;
        EnvironmentOut out;
        e.orbit.arg_lat0 = start;
        e.init(out);
        for (long k = 0; k < std::lround(duration); ++k) e.orbit.step(1.0);
        return wrap_pi(target - argument_of_latitude(e.orbit.r_eci, e.orbit.v_eci));
    };
    const double a = kREarth + env.orbit.altitude;
    double x0 = target - std::sqrt(kMuEarth / (a * a * a)) * duration;  // two-body first guess
    double f0 = miss_of(x0);
    double x1 = x0 + f0, f1 = miss_of(x1);
    for (int it = 0; it < 30 && std::fabs(f1) > 1e-12 && f1 != f0; ++it) {
        const double x2 = x1 - f1 * (x1 - x0) / (f1 - f0);
        x0 = x1;
        f0 = f1;
        x1 = x2;
        f1 = miss_of(x1);
    }
    if (miss_out) *miss_out = f1;
    x1 = std::fmod(x1, 2.0 * kPi);
    return x1 < 0.0 ? x1 + 2.0 * kPi : x1;
}

// Runs the pre-roll described by params.json and writes {"initial": ..., "diagnostics": ...} to out_path.
// Returns 0, or 1 (cannot write) / 2 (bad parameters) with a message on stderr.
inline int run_preroll(const json::Value& params, const std::string& out_path) {
    Spacecraft sc;
    RunParams run;
    std::string error;
    if (!apply_run_params(params, ParamsMode::Preroll, sc, run, error)) {
        std::fprintf(stderr, "satood_run: %s\n", error.c_str());
        return 2;
    }
    if (!(run.preroll_period > 0.0) || 2.0 * run.preroll_period > run.duration) {
        std::fprintf(stderr, "satood_run: the pre-roll must last at least two orbits (preroll.period_s)\n");
        return 2;
    }
    sc.environment.orbit.arg_lat0 = preroll_arg_lat0(sc.environment, run.arg_lat0, run.duration);
    sc.init();

    // How periodic has the regime become? Mean temperature of every node over the last orbit against the orbit
    // before it (0 = periodic). Means, not samples: the thermostat and the jittered payload windows do not
    // repeat exactly from orbit to orbit, so two samples one period apart differ by kelvins in a settled run.
    const double t_last = run.duration - run.preroll_period, t_before = run.duration - 2.0 * run.preroll_period;
    double mean_last[TH_NODE_COUNT] = {}, mean_before[TH_NODE_COUNT] = {};
    long n_last = 0, n_before = 0;
    double soc_min = sc.eps.soc;
    long heater_seconds = 0, seconds = 0;
    while (sc.time() < run.duration - 1e-9) {
        sc.advance();
        if (!sc.slow_frame()) continue;
        if (sc.time() > t_last) {
            for (int i = 0; i < TH_NODE_COUNT; ++i) mean_last[i] += sc.thermal.temp[i];
            ++n_last;
        } else if (sc.time() > t_before) {
            for (int i = 0; i < TH_NODE_COUNT; ++i) mean_before[i] += sc.thermal.temp[i];
            ++n_before;
        }
        soc_min = std::min(soc_min, sc.eps.soc);
        heater_seconds += sc.thermal.heater_on;
        ++seconds;
    }
    double residual = 0.0;
    for (int i = 0; i < TH_NODE_COUNT && n_last > 0 && n_before > 0; ++i)
        residual = std::max(residual, std::fabs(mean_last[i] / static_cast<double>(n_last) -
                                                mean_before[i] / static_cast<double>(n_before)));

    // Where the pre-roll ended, against where the campaign run starts (its own init: RAAN from the LTAN at the
    // campaign epoch, argument of latitude from the file).
    const Orbit& orbit = sc.environment.orbit;
    const double epoch_run = sc.environment.epoch_jd + run.duration / 86400.0;
    const double arg_lat_error = wrap_pi(argument_of_latitude(orbit.r_eci, orbit.v_eci) - run.arg_lat0);
    const double raan_run = sc.environment.ltan_hours >= 0.0
                                ? Environment::raan_for_ltan(sc.environment.ltan_hours, epoch_run)
                                : orbit.raan;
    const double raan_error = wrap_pi(node_right_ascension(orbit.r_eci, orbit.v_eci) - raan_run);

    if (!sc.adcs_fsw.initialized) {
        std::fprintf(stderr, "satood_run: the attitude estimator never initialised during the pre-roll\n");
        return 2;
    }
    FILE* f = std::fopen(out_path.c_str(), "w");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
        return 1;
    }
    auto list = [f](const char* name, const double* v, int n, const char* tail) {
        std::fprintf(f, "\"%s\": [", name);
        for (int i = 0; i < n; ++i) std::fprintf(f, "%s%.17g", i ? ", " : "", v[i]);
        std::fprintf(f, "]%s", tail);
    };
    std::fprintf(f, "{\"initial\": {");
    list("temp_k", sc.thermal.temp, TH_NODE_COUNT, ", ");
    std::fprintf(f, "\"soc\": %.17g, ", sc.eps.soc);
    list("wheel_speed", sc.adcs_dyn.wheel_speed, RW_COUNT, ", ");
    list("q", sc.adcs_dyn.q_b_i, 4, ", ");
    list("w", sc.adcs_dyn.w_b, 3, ", ");
    list("q_est", sc.adcs_fsw.q_est, 4, ", ");
    list("gyro_bias_est", sc.adcs_fsw.bias_est, 3, "},\n");
    std::fprintf(f,
                 " \"diagnostics\": {\"duration_s\": %.17g, \"residual_k\": %.6g, \"arg_lat_error_deg\": %.6g, "
                 "\"raan_error_deg\": %.6g, \"soc_min\": %.6g, \"soc_est_final\": %.6g, \"safe_entries\": %d, "
                 "\"mode_final\": %d, \"heater_on_fraction\": %.6g, \"data_dropped\": %.6g}}\n",
                 sc.time(), residual, arg_lat_error * 180.0 / kPi, raan_error * 180.0 / kPi, soc_min,
                 sc.eps.soc_est, sc.mode_manager.safe_entries, sc.mode_manager.mode,
                 seconds ? static_cast<double>(heater_seconds) / static_cast<double>(seconds) : 0.0,
                 sc.payload.data_dropped);
    return std::fclose(f) == 0 ? 0 : 1;
}

}  // namespace satood

#endif
