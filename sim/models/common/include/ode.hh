/********************************* TRICK HEADER *******************************
PURPOSE: (Fixed-step classical RK4 over a fixed-size state array - ADR-001)
ICG: (No)
*******************************************************************************/
#ifndef SATOOD_ODE_HH
#define SATOOD_ODE_HH

#include <array>
#include <cstddef>

namespace satood {

// f(t, x, dxdt) fills dxdt. Deterministic: no allocation, no adaptive step.
template <std::size_t N, typename F>
void rk4_step(F&& f, double t, double dt, std::array<double, N>& x) {
    std::array<double, N> k1{}, k2{}, k3{}, k4{}, tmp{};
    f(t, x, k1);
    for (std::size_t i = 0; i < N; ++i) tmp[i] = x[i] + 0.5 * dt * k1[i];
    f(t + 0.5 * dt, tmp, k2);
    for (std::size_t i = 0; i < N; ++i) tmp[i] = x[i] + 0.5 * dt * k2[i];
    f(t + 0.5 * dt, tmp, k3);
    for (std::size_t i = 0; i < N; ++i) tmp[i] = x[i] + dt * k3[i];
    f(t + dt, tmp, k4);
    for (std::size_t i = 0; i < N; ++i) x[i] += dt / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
}

}  // namespace satood

#endif
