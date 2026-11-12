// satood_run - Trick-free reference run of the coupled spacecraft (Spacecraft scheduler).
//
//   satood_run [--seed N] [--duration S] [--out telemetry.csv] [--summary]
//
// Runs the default configuration (= sim/RUN_nominal/input.py: the models' defaults) and writes the 1 Hz
// telemetry frame, one row per second from t = 0, in the column order of configs/channels.yaml with 16
// significant digits (the precision of Trick's DRAscii). scripts/sim_smoke_check.py compares it with the
// Trick log to prove that S_define and the Spacecraft scheduler run the same job table.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "system/include/Spacecraft.hh"
#include "telemetry/include/channels_meta_gen.hh"

int main(int argc, char** argv) {
    unsigned long long seed = 1;
    double duration = 11400.0;
    std::string out;
    bool summary = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--seed" && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--duration" && i + 1 < argc) duration = std::strtod(argv[++i], nullptr);
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--summary") summary = true;
        else {
            std::fprintf(stderr, "usage: satood_run [--seed N] [--duration S] [--out telemetry.csv] [--summary]\n");
            return 2;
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
        std::fprintf(f, "\n");
    }
    auto write_row = [&](const Spacecraft& sc) {
        if (!f) return;
        std::fprintf(f, "%.16g", sc.time());
        for (int c = 0; c < CH_COUNT; ++c) std::fprintf(f, ",%.16g", sc.telemetry.value[c]);
        std::fprintf(f, "\n");
    };

    Spacecraft sc;
    sc.set_seed(seed);
    const auto start = std::chrono::steady_clock::now();
    sc.init();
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
