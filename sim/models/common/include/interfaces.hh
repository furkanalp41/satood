/********************************* TRICK HEADER *******************************
PURPOSE: (Inter-subsystem data contracts. Producers, consumers, phases and units are
          documented in docs/INTERFACES.md - change both together.)
*******************************************************************************/
// Rules (docs/INTERFACES.md):
//  - Only the producer of a struct writes it; consumers receive it by const reference
//    through the S_define job arguments.
//  - Timing: propagate jobs run at t = dt, 2dt, ... and integrate [t - dt, t]; instantaneous
//    jobs (sensors, faults, FSW, telemetry) run from t = 0. A command computed at t is held
//    constant over [t, t + dt] (zero-order hold). DR at time t therefore sees the state at t.
//  - Every default constructor leaves the struct in its neutral/nominal state; in particular a
//    default ComponentFaults changes nothing (FI-07).
#ifndef SATOOD_INTERFACES_HH
#define SATOOD_INTERFACES_HH

#include "telemetry/include/channels_gen.hh"

// Index enums. Orders match the channel order in configs/channels.yaml (checked in tests).
enum ThermalNode {
    TH_PX = 0, TH_MX, TH_PY, TH_MY, TH_PZ, TH_MZ,  // external faces (+X ... -Z)
    TH_BATT, TH_OBC, TH_PAYLOAD, TH_RW,           // internal nodes
    TH_NODE_COUNT,
    TH_FACE_COUNT = 6
};
enum PanelId { PANEL_PX = 0, PANEL_PY, PANEL_MY, PANEL_DEP, PANEL_COUNT };
enum WheelId { RW_1 = 0, RW_2, RW_3, RW_COUNT };
enum LoadId { LOAD_OBC = 0, LOAD_ADCS, LOAD_HEATER, LOAD_PAYLOAD, LOAD_COMMS, LOAD_COUNT };
enum FswMode { MODE_NOMINAL_SUN = 0, MODE_IMAGING = 1, MODE_SAFE = 2 };    // = fsw.mode channel
enum PointingTarget { POINT_SUN = 0, POINT_NADIR = 1 };

// P10 Environment (orbit + environment models). Rate 1 Hz.
class EnvironmentOut {
public:
    double r_eci[3];        /* (m) spacecraft position */
    double v_eci[3];        /* (m/s) spacecraft velocity */
    double sun_eci[3];      /* (--) unit vector spacecraft -> Sun */
    double sun_dist;        /* (m) spacecraft -> Sun distance */
    double solar_flux;      /* (W/m2) solar flux at spacecraft, before eclipse */
    double eclipse;         /* (--) 0 sunlit ... 1 full umbra */
    double b_eci[3];        /* (T) geomagnetic field */
    double albedo_coeff;    /* (--) Earth albedo coefficient; thermal applies the sunlit/zenith-angle factor */
    double earth_ir_flux;   /* (W/m2) Earth infrared flux (day/night independent) */
    double beta;            /* (rad) solar beta angle */

    EnvironmentOut()
        : r_eci{0, 0, 0}, v_eci{0, 0, 0}, sun_eci{1, 0, 0}, sun_dist(1.495978707e11),
          solar_flux(1361.0), eclipse(0.0), b_eci{0, 0, 0}, albedo_coeff(0.30),
          earth_ir_flux(237.0), beta(0.0) {}
};

// P30 ADCS dynamics (truth). Rate 10 Hz. Body-frame geometry used by EPS and thermal.
class AttitudeState {
public:
    double q_b_i[4];        /* (--) attitude quaternion, scalar first, inertial -> body */
    double w_b[3];          /* (rad/s) true body rate */
    double sun_b[3];        /* (--) unit vector to Sun in body frame */
    double nadir_b[3];      /* (--) unit vector to Earth centre in body frame */
    double b_b[3];          /* (T) geomagnetic field in body frame */

    AttitudeState()
        : q_b_i{1, 0, 0, 0}, w_b{0, 0, 0}, sun_b{1, 0, 0}, nadir_b{0, 0, -1}, b_b{0, 0, 0} {}
};

// Electrical power requested by each load for the next interval (written by its owner).
class PowerDemand {
public:
    double power[LOAD_COUNT];  /* (W) by LoadId */

    PowerDemand() : power{0, 0, 0, 0, 0} {}
    double total() const {
        double s = 0.0;
        for (double p : power) s += p;
        return s;
    }
};

// P30 EPS output consumed by thermal (dissipation) and FSW (true state for logging only).
class PowerState {
public:
    double bus_voltage;               /* (V) */
    double soc_true;                  /* (--) true state of charge (truth, not telemetry) */
    double heat_to_node[TH_NODE_COUNT]; /* (W) electrical dissipation deposited per thermal node */
    double panel_power[PANEL_COUNT];  /* (W) electrical power extracted from each panel; thermal subtracts
                                         it from that face's absorbed solar power (energy counted once),
                                         except PANEL_DEP: the hinged string is thermally isolated, neither
                                         its absorption is added to +Z nor its power subtracted from it */
    int load_enabled[LOAD_COUNT];     /* (--) 1 = the load switch was closed over the last interval; 0 = shed
                                         by the undervoltage protection (the load got no power) */

    PowerState()
        : bus_voltage(7.4), soc_true(1.0), heat_to_node{0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, panel_power{0, 0, 0, 0},
          load_enabled{1, 1, 1, 1, 1} {}
};

// Thermal face node that carries each solar panel. Body panels: the face whose absorbed solar power the panel's
// electrical power is subtracted from. PANEL_DEP (hinged on +Z, thermally isolated, docs/INTERFACES.md 4.3):
// TH_PZ is only the temperature EPS uses for its efficiency; thermal does not subtract its power.
inline int panel_thermal_node(int panel) {
    switch (panel) {
        case PANEL_PX: return TH_PX;
        case PANEL_PY: return TH_PY;
        case PANEL_MY: return TH_MY;
        default: return TH_PZ;  // PANEL_DEP: temperature only (not subtracted, thermally isolated)
    }
}

// P30 thermal output (truth). EPS reads it one step late inside P30 (see docs/INTERFACES.md).
class ThermalState {
public:
    double temp[TH_NODE_COUNT];  /* (K) node temperatures */
    int heater_on;               /* (--) battery heater thermostat output */

    ThermalState() : temp{293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15, 293.15},
                     heater_on(0) {}
};

// P20 component-level fault hooks (FaultInjector writes; models multiply/add). Neutral by default.
class ComponentFaults {
public:
    double panel_eta_mult[PANEL_COUNT];   /* (--) solar_degradation: 1 = healthy */
    double batt_capacity_mult;            /* (--) battery_fade: 1 = healthy */
    double batt_rint_mult;                /* (--) battery_fade: 1 = healthy */
    double rw_friction_mult[RW_COUNT];    /* (--) rw_friction: 1 = healthy */
    int heater_stuck_on;                  /* (--) heater_stuck_on: 0 = healthy */
    double payload_extra_current;         /* (A) payload_latchup: 0 = healthy */
    double face_alpha_darkening[TH_FACE_COUNT]; /* (--) coating_degradation: fraction d of the remaining
                                                   absorptance lost, alpha' = alpha + d (1 - alpha); 0 = healthy */

    ComponentFaults() { reset(); }
    void reset() {
        for (double& m : panel_eta_mult) m = 1.0;
        batt_capacity_mult = 1.0;
        batt_rint_mult = 1.0;
        for (double& m : rw_friction_mult) m = 1.0;
        heater_stuck_on = 0;
        payload_extra_current = 0.0;
        for (double& d : face_alpha_darkening) d = 0.0;
    }
    bool is_neutral() const {
        for (double m : panel_eta_mult) if (m != 1.0) return false;
        for (double m : rw_friction_mult) if (m != 1.0) return false;
        for (double d : face_alpha_darkening) if (d != 0.0) return false;
        return batt_capacity_mult == 1.0 && batt_rint_mult == 1.0 && heater_stuck_on == 0 &&
               payload_extra_current == 0.0;
    }
};

// P70 payload -> FSW request (FSW decides; see mode diagram in ARCHITECTURE 4.3).
class PayloadRequest {
public:
    int imaging_window;     /* (--) 1 inside a scheduled imaging window */
    int downlink_window;    /* (--) 1 inside a ground-station pass */
    double time_to_imaging; /* (s) time until the next imaging window starts; 0 inside a window;
                               < 0 = no further window. FSW starts the nadir slew ahead of the window. */

    PayloadRequest() : imaging_window(0), downlink_window(0), time_to_imaging(-1.0) {}
};

// P60 FSW command output, held over the next interval.
class ModeCommand {
public:
    int mode;                 /* (--) FswMode */
    int pointing;             /* (--) PointingTarget */
    int payload_enable;       /* (--) 1 = payload may image */
    double heater_on_temp;    /* (K) battery heater switches on below */
    double heater_off_temp;   /* (K) battery heater switches off above */

    ModeCommand()
        : mode(MODE_NOMINAL_SUN), pointing(POINT_SUN), payload_enable(1),
          heater_on_temp(278.15), heater_off_temp(283.15) {}
};

// P60 FSW actuator commands for ADCS, held over the next interval (zero-order hold).
class ActuatorCommand {
public:
    double rw_torque_cmd[RW_COUNT];  /* (N*m) reaction wheel motor torque commands */
    double mtq_dipole_cmd[3];        /* (A*m2) magnetorquer dipole commands, body x/y/z */

    ActuatorCommand() : rw_torque_cmd{0, 0, 0}, mtq_dipole_cmd{0, 0, 0} {}
};

// Sensor layer frame, indexed by ChannelId. Sensors write their own channels (P40), the
// FaultInjector modifies them (P50), FSW reads them (P60), telemetry packs them (P80).
class MeasurementFrame {
public:
    double value[CH_COUNT];  /* (--) units per configs/channels.yaml */

    MeasurementFrame() { clear(); }
    void clear() {
        for (double& v : value) v = 0.0;
    }
};

#endif
