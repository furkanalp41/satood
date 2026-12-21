// satood_run - Trick-free reference run of the coupled spacecraft (Spacecraft scheduler).
//
//   satood_run [--seed N] [--duration S] [--out telemetry.csv] [--summary]
//              [--fault FAMILY,TARGET,T_ONSET,T_END,SEVERITY[,PROFILE[,P0[,P1[,P2[,P3]]]]]]...
//              [--labels] [--events events.json]
//   satood_run --params params.json [--out telemetry.csv] [--labels] [--events events.json] [--summary]
//   satood_run --params params.json --preroll initial.json
//
// Without --params it runs the default configuration (= sim/RUN_nominal/input.py: the models' defaults) and
// writes the 1 Hz telemetry frame, one row per second from t = 0, in the column order of
// configs/channels.yaml with 16 significant digits (the precision of Trick's DRAscii).
// scripts/sim_smoke_check.py compares it with the Trick log to prove that S_define and the Spacecraft
// scheduler run the same job table.
//
// --fault adds a FaultSpec (repeatable, at most 8; ids 0, 1, ... in the order given). FAMILY and TARGET are
// names from configs/faults.yaml and configs/channels.yaml or their numeric codes; T_END < 0 = until the end
// of the run; PROFILE is step or ramp. --labels appends the five label columns to the CSV; --events writes
// the event list. scripts/sim_fault_check.py compares such a run with the Trick run of sim/RUN_fault.
//
// --params runs a campaign run (T22): seed, duration, orbit, schedule, initial state and faults come from
// params.json (run_params.hh), the file that sim/RUN_campaign/input.py applies to the Trick simulation.
// --seed, --duration and --fault cannot be combined with it. --preroll runs the fault-free run that ends
// where that campaign run starts and writes its final state (preroll.hh) instead of telemetry.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "preroll.hh"
#include "run_params.hh"
#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

namespace {

const char kUsage[] =
    "usage: satood_run [--seed N] [--duration S] [--out telemetry.csv] [--summary]\n"
    "                  [--fault FAMILY,TARGET,T_ONSET,T_END,SEVERITY[,PROFILE[,P0[,P1[,P2[,P3]]]]]]...\n"
    "                  [--labels] [--events events.json]\n"
    "       satood_run --params params.json [--out telemetry.csv] [--labels] [--events events.json] [--summary]\n"
    "       satood_run --params params.json --preroll initial.json\n";

bool number(const std::string& text, double& value) {
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return !text.empty() && *end == '\0';
}

// FAMILY,TARGET,T_ONSET,T_END,SEVERITY[,PROFILE[,P0..P3]] -> FaultSpec. Names or numeric codes.
bool parse_fault(const std::string& arg, FaultSpec& spec) {
    std::vector<std::string> f;
    for (size_t a = 0;;) {
        const size_t b = arg.find(',', a);
        f.push_back(arg.substr(a, b == std::string::npos ? b : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    if (f.size() < 5 || f.size() > 10) return false;
    double v = 0.0;
    spec.family = satood::fault_family_by_name(f[0]);
    if (spec.family < 0 && number(f[0], v)) spec.family = static_cast<int>(v);
    if (spec.family <= FF_NONE || spec.family >= FF_COUNT) return false;
    spec.target = satood::fault_target_by_name(spec.family, f[1]);
    if (spec.target < 0 && number(f[1], v)) spec.target = static_cast<int>(v);
    if (!number(f[2], spec.t_onset) || !number(f[3], spec.t_end) || !number(f[4], spec.severity)) return false;
    if (f.size() > 5) {
        if (f[5] == "step") spec.profile = FP_STEP;
        else if (f[5] == "ramp") spec.profile = FP_RAMP;
        else if (number(f[5], v)) spec.profile = static_cast<int>(v);
        else return false;
    }
    for (size_t k = 6; k < f.size(); ++k)
        if (!number(f[k], spec.p[k - 6])) return false;
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    unsigned long long seed = 1;
    double duration = 11400.0;
    std::string out, events, params_path, preroll_path;
    bool summary = false, labels = false, defaults_overridden = false;
    std::vector<FaultSpec> faults;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--seed" && i + 1 < argc) {
            seed = std::strtoull(argv[++i], nullptr, 10);
            defaults_overridden = true;
        } else if (a == "--duration" && i + 1 < argc) {
            duration = std::strtod(argv[++i], nullptr);
            defaults_overridden = true;
        } else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--summary") summary = true;
        else if (a == "--labels") labels = true;
        else if (a == "--events" && i + 1 < argc) events = argv[++i];
        else if (a == "--params" && i + 1 < argc) params_path = argv[++i];
        else if (a == "--preroll" && i + 1 < argc) preroll_path = argv[++i];
        else if (a == "--fault" && i + 1 < argc) {
            FaultSpec spec;
            spec.id = static_cast<int>(faults.size());
            if (!parse_fault(argv[++i], spec)) {
                std::fprintf(stderr, "satood_run: cannot read --fault %s\n%s", argv[i], kUsage);
                return 2;
            }
            faults.push_back(spec);
        } else {
            std::fprintf(stderr, "%s", kUsage);
            return 2;
        }
    }

    Spacecraft sc;
    if (!params_path.empty()) {
        // One parameter path: everything about the run comes from the file.
        if (defaults_overridden || !faults.empty()) {
            std::fprintf(stderr, "satood_run: --params cannot be combined with --seed, --duration or --fault\n");
            return 2;
        }
        satood::json::Value params;
        std::string error;
        if (!satood::json::parse_file(params_path, params, error)) {
            std::fprintf(stderr, "satood_run: %s\n", error.c_str());
            return 2;
        }
        if (!preroll_path.empty()) {
            if (!out.empty() || !events.empty() || labels || summary) {
                std::fprintf(stderr, "satood_run: --preroll writes only the final state\n");
                return 2;
            }
            return satood::run_preroll(params, preroll_path);
        }
        satood::RunParams run;
        if (!satood::apply_run_params(params, satood::ParamsMode::Run, sc, run, error)) {
            std::fprintf(stderr, "satood_run: %s\n", error.c_str());
            return 2;
        }
        seed = run.seed;
        duration = run.duration;
    } else if (!preroll_path.empty()) {
        std::fprintf(stderr, "satood_run: --preroll needs --params\n");
        return 2;
    } else {
        sc.set_seed(seed);
        for (const FaultSpec& spec : faults) {
            if (sc.injector.add(spec) < 0) {
                std::fprintf(stderr, "satood_run: at most %d faults per run\n", FAULT_MAX_SPECS);
                return 2;
            }
        }
    }

    FILE* f = nullptr;
    if (!out.empty()) {
        f = std::fopen(out.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "cannot write %s\n", out.c_str());
            return 1;
        }
        std::fprintf(f, "time");
        for (int c = 0; c < CH_COUNT; ++c) std::fprintf(f, ",%s", satood::kChannelMeta[c].name);
        if (labels) std::fprintf(f, ",fault_active,fault_id,fault_family,fault_target,fault_severity");
        std::fprintf(f, "\n");
    }
    auto write_row = [&](const Spacecraft& sc) {
        if (!f) return;
        std::fprintf(f, "%.16g", sc.time());
        for (int c = 0; c < CH_COUNT; ++c) std::fprintf(f, ",%.16g", sc.telemetry.value[c]);
        if (labels) {
            const TelemetryBus& b = sc.telemetry;
            std::fprintf(f, ",%d,%d,%d,%d,%.16g", b.fault_active, b.fault_id, b.fault_family, b.fault_target,
                         b.fault_severity);
        }
        std::fprintf(f, "\n");
    };

    sc.injector.events_path = events;
    const auto start = std::chrono::steady_clock::now();
    sc.init();
    if (sc.injector.n_rejected > 0) {
        // A rejected spec would give a nominal run that the caller believes to be faulty.
        std::fprintf(stderr, "satood_run: %d invalid --fault specification(s)\n", sc.injector.n_rejected);
        if (f) std::fclose(f);
        return 2;
    }
    write_row(sc);
    double lo[CH_COUNT], hi[CH_COUNT];
    for (int c = 0; c < CH_COUNT; ++c) lo[c] = hi[c] = sc.telemetry.value[c];
    double soc_min = sc.eps.soc, soc_max = sc.eps.soc;
    int mode_changes = 0, last_mode = sc.mode_manager.mode;
    while (sc.time() < duration - 1e-9) {
        sc.advance();
        if (!sc.slow_frame()) continue;
        write_row(sc);
        for (int c = 0; c < CH_COUNT; ++c) {
            lo[c] = std::min(lo[c], sc.telemetry.value[c]);
            hi[c] = std::max(hi[c], sc.telemetry.value[c]);
        }
        soc_min = std::min(soc_min, sc.eps.soc);
        soc_max = std::max(soc_max, sc.eps.soc);
        if (sc.mode_manager.mode != last_mode) {
            ++mode_changes;
            if (summary) std::printf("t = %7.0f s  mode %d -> %d\n", sc.time(), last_mode, sc.mode_manager.mode);
            last_mode = sc.mode_manager.mode;
        }
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (f) std::fclose(f);
    if (!sc.injector.write_events(sc.time())) {
        std::fprintf(stderr, "cannot write %s\n", events.c_str());
        return 1;
    }

    if (summary) {
        std::printf("seed %llu, %.0f s simulated in %.3f s wall (%.0fx real time)\n", seed, sc.time(), wall,
                    sc.time() / wall);
        std::printf("true SoC %.3f .. %.3f, final %.3f; SAFE entries %d; mode changes %d\n", soc_min, soc_max,
                    sc.eps.soc, sc.mode_manager.safe_entries, mode_changes);
        std::printf("payload: generated %.0f, downlinked %.0f, dropped %.0f, buffer %.0f Mbit\n",
                    sc.payload.data_generated, sc.payload.data_downlinked, sc.payload.data_dropped,
                    sc.payload.buffer);
        for (int c = 0; c < CH_COUNT; ++c) {
            const satood::ChannelMeta& m = satood::kChannelMeta[c];
            const bool outside = lo[c] < m.range_lo || hi[c] > m.range_hi;
            std::printf("  %-20s %12.5g .. %-12.5g range [%g, %g]%s\n", m.name, lo[c], hi[c], m.range_lo,
                        m.range_hi, outside ? "   <-- outside" : "");
        }
    }
    return 0;
}
