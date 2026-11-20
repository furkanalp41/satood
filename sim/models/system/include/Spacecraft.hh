/********************************* TRICK HEADER *******************************
PURPOSE: (Trick-free scheduler of the complete coupled spacecraft: the same models, signals and job
          table as sim/S_define (phases P10 ... P80, rates 10 Hz / 1 Hz, timing per docs/INTERFACES.md).
          Used by the host system/coupling tests (SIM-11, SIM-13), by the reference run that the Trick
          log is compared against (scripts/sim_smoke_check.py) and by the WebAssembly demo.
          Not part of the Trick build: S_define does not include it. docs/notes/INTEGRATION.md)
ICG: (No)
*******************************************************************************/
// KEEP IN STEP WITH sim/S_define: a job added, moved or re-phased there must change here too. `make
// run-nominal` fails if the two disagree (telemetry of the Trick run vs. this scheduler).
#ifndef SATOOD_SPACECRAFT_HH
#define SATOOD_SPACECRAFT_HH

#include <functional>

#include "adcs/include/AdcsDynamics.hh"
#include "adcs/include/AdcsFsw.hh"
#include "adcs/include/AdcsSensors.hh"
#include "common/include/interfaces.hh"
#include "environment/include/Environment.hh"
#include "eps/include/Eps.hh"
#include "faults/include/FaultInjector.hh"
#include "fsw/include/ModeManager.hh"
#include "payload/include/Payload.hh"
#include "telemetry/include/TelemetryBus.hh"
#include "thermal/include/Thermal.hh"

class Spacecraft {
public:
    static constexpr int kFramesPerSecond = 10;  // software frame 0.1 s (ADCS rate); 1 Hz jobs every 10th

    // --- models (S_define: env.model, adcs.dyn / sensors / fsw, eps.model, thermal.model, fsw.mode,
    //     payload.model, tlm.bus, faults.inj). Set parameters before init(). ---
    FaultInjector injector;
    Environment environment;
    AdcsDynamics adcs_dyn;
    AdcsSensors adcs_sensors;
    AdcsFsw adcs_fsw;
    Eps eps;
    Thermal thermal;
    ModeManager mode_manager;
    Payload payload;
    TelemetryBus telemetry;

    // --- shared signals (S_define: sig.*); one producer each (docs/INTERFACES.md) ---
    EnvironmentOut env;
    AttitudeState att;
    PowerDemand demand;
    PowerState power;
    ThermalState thermal_state;
    ComponentFaults faults;
    PayloadRequest payload_req;
    ModeCommand cmd;
    ActuatorCommand act;
    MeasurementFrame meas;

    long frame;  // index of the current 0.1 s frame; time() = frame / 10

    // Test hooks, called right after the FaultInjector at its two phases (not part of the Trick build; the
    // coupling tests and the web demo use them):
    //  P20, 1 Hz from t = 0: component hooks. The injector has just rewritten the struct (neutral plus its own
    //  faults), so a hook must set its fields on every call.
    std::function<void(double t, ComponentFaults& faults)> component_fault_hook;
    //  P50, 10 Hz from t = 0: measured channels, after the sensors and before FSW. ADCS sensor channels are
    //  rewritten every frame; EPS and thermal sensor channels only on 1 Hz frames (`slow_frame` true). Modify
    //  a channel only on frames where its sensor has just written it, or an additive fault accumulates.
    std::function<void(double t, bool slow_frame, MeasurementFrame& meas)> sensor_fault_hook;

    Spacecraft();

    // One root seed for every stochastic model (each model derives its own stream, ARCHITECTURE 4.5).
    void set_seed(unsigned long long seed);

    // Initialization jobs, then the jobs scheduled at t = 0 (sensors, FSW, payload, telemetry).
    void init();
    // Advance to the next 0.1 s frame and run every job scheduled at that time, in phase order.
    void advance();
    // Advance until time() >= t_end.
    void run_until(double t_end);

    double time() const { return static_cast<double>(frame) / kFramesPerSecond; }
    bool slow_frame() const { return frame % kFramesPerSecond == 0; }  // the 1 Hz jobs ran in this frame

private:
    void scheduled_jobs(bool propagate);
};

#endif
