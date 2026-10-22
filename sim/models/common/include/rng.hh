/********************************* TRICK HEADER *******************************
PURPOSE: (Deterministic per-subsystem random streams derived from one root seed)
ICG: (No)
*******************************************************************************/
// One root seed (params.json:seed) -> independent stream per subsystem, so adding noise in one
// subsystem never shifts another subsystem's sequence (ARCHITECTURE 4.5).
// std::normal_distribution is implementation-defined; we use our own Box-Muller so the
// output is bit-identical across standard libraries.
#ifndef SATOOD_RNG_HH
#define SATOOD_RNG_HH

#include <cmath>
#include <cstdint>
#include <random>

namespace satood {

enum class Stream : std::uint64_t {
    Environment = 1, Adcs = 2, Eps = 3, Thermal = 4, Payload = 5, Fsw = 6, Faults = 7, Sensors = 8
};

inline std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

class Rng {
public:
    Rng() = default;
    Rng(std::uint64_t root_seed, Stream s) { seed(root_seed, s); }

    void seed(std::uint64_t root_seed, Stream s) {
        eng_.seed(splitmix64(root_seed ^ splitmix64(static_cast<std::uint64_t>(s))));
        have_spare_ = false;
    }
    // Uniform in [0, 1) with 53 random bits.
    double uniform() { return static_cast<double>(eng_() >> 11) * 0x1.0p-53; }
    double uniform(double lo, double hi) { return lo + (hi - lo) * uniform(); }
    double normal() {
        if (have_spare_) { have_spare_ = false; return spare_; }
        double u1 = uniform();
        while (u1 <= 0.0) u1 = uniform();
        const double u2 = uniform();
        const double r = std::sqrt(-2.0 * std::log(u1));
        spare_ = r * std::sin(2.0 * 3.14159265358979323846 * u2);
        have_spare_ = true;
        return r * std::cos(2.0 * 3.14159265358979323846 * u2);
    }
    double normal(double mean, double sd) { return mean + sd * normal(); }

private:
    std::mt19937_64 eng_{0};
    bool have_spare_ = false;
    double spare_ = 0.0;
};

}  // namespace satood

#endif
