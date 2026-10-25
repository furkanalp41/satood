/********************************* TRICK HEADER *******************************
PURPOSE: (Thermal parameters: 10-node lumped network (6 faces + battery, OBC, payload, RW), face
          geometry and coatings, heat capacities, conductances, internal radiation, battery heater,
          sensor noise. Values, sources and assumptions: docs/notes/THERMAL_MODEL.md)
*******************************************************************************/
#ifndef SATOOD_THERMAL_PARAMS_HH
#define SATOOD_THERMAL_PARAMS_HH

#include "common/include/interfaces.hh"

enum { TH_INTERNAL_COUNT = TH_NODE_COUNT - TH_FACE_COUNT };

class ThermalParams {
public:
    // --- external faces (ThermalNode order +X, -X, +Y, -Y, +Z, -Z) ---
    double face_area[TH_FACE_COUNT];           /* (m2) outer area of each face */
    double face_alpha[TH_FACE_COUNT];          /* (--) solar absorptance (area-weighted cells + substrate) */
    double face_eps[TH_FACE_COUNT];            /* (--) infrared emittance */
    int subtract_panel[PANEL_COUNT];           /* (--) 1 = panel's electrical power leaves its face node */

    // --- network ---
    double capacity[TH_NODE_COUNT];            /* (J/K) node heat capacity m * c_p */
    double conductance[TH_NODE_COUNT][TH_NODE_COUNT]; /* (W/K) conductive links, symmetric, zero diagonal */
    double internal_rad_area[TH_INTERNAL_COUNT]; /* (m2) eps * area of each internal node facing the walls */
    double internal_rad_t_ref;                 /* (K) linearisation temperature of internal radiation */
    double temp0[TH_NODE_COUNT];               /* (K) initial node temperatures */

    // --- battery heater ---
    double heater_power;                       /* (W) electrical power while the heater is on */

    // --- sensors ---
    unsigned long long seed;                   /* (--) root random seed (params.json:seed) */
    double face_temp_noise;                    /* (K) 1-sigma face temperature sensor noise */
    double internal_temp_noise;                /* (K) 1-sigma internal temperature sensor noise */

    ThermalParams();
};

#endif
