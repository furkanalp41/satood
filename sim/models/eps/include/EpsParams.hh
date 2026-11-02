/********************************* TRICK HEADER *******************************
PURPOSE: (EPS parameters: solar array, MPPT, 2S2P Li-ion battery equivalent circuit, OBC load,
          load shedding, load -> thermal node heat table, sensor noise and coulomb counter. Values,
          sources and assumptions: docs/notes/EPS_MODEL.md)
*******************************************************************************/
#ifndef SATOOD_EPS_PARAMS_HH
#define SATOOD_EPS_PARAMS_HH

#include "common/include/interfaces.hh"

enum { EPS_OCV_POINTS = 11 };  // OCV(SoC) table size, SoC = 0, 0.1, ..., 1

class EpsParams {
public:
    // --- solar array (PanelId order) ---
    double panel_area[PANEL_COUNT];         /* (m2) active cell area of each panel / string */
    double panel_normal_b[PANEL_COUNT][3];  /* (--) outward cell normal, body frame (unit) */
    double cell_eta0;                       /* (--) cell efficiency at cell_t_ref (AM0, BOL) */
    double cell_eta_temp_coeff;             /* (1/K) relative efficiency change per kelvin (< 0) */
    double cell_t_ref;                      /* (K) reference cell temperature of cell_eta0 */
    double mppt_eta;                        /* (--) MPPT converter efficiency */

    // --- battery: cells_series x cells_parallel Li-ion cells ---
    int cells_series;                       /* (--) */
    int cells_parallel;                     /* (--) */
    double cell_capacity;                   /* (A*s) nominal cell capacity (BOL) */
    double ocv_table[EPS_OCV_POINTS];       /* (V) cell open-circuit voltage at SoC = i / 10 */
    double r_t_ref;                         /* (K) reference temperature of the resistances below */
    double cell_r0_ref;                     /* (ohm) cell ohmic resistance at r_t_ref */
    double r0_activation;                   /* (K) Arrhenius Ea/R_gas of the ohmic resistance */
    double cell_rct_ref;                    /* (ohm) cell RC-pair (charge transfer) resistance at r_t_ref */
    double rct_activation;                  /* (K) Arrhenius Ea/R_gas of the charge-transfer resistance */
    double cell_c_rc;                       /* (A*s/V) cell RC-pair capacitance */
    double cell_v_charge_max;               /* (V) constant-voltage (CV) charge limit per cell */
    double charge_current_max;              /* (A) pack constant-current (CC) charge limit */
    double soc_min;                         /* (--) undervoltage protection sheds non-essential loads below */
    double shed_hysteresis;                 /* (--) loads reconnect above soc_min + shed_hysteresis */
    double dead_bus_reconnect;              /* (--) after a dead bus, OBC/ADCS reconnect at SoC >= this */
    double soc0;                            /* (--) initial true state of charge */

    // --- loads ---
    double obc_power;                       /* (W) constant OBC power; EPS writes PowerDemand[LOAD_OBC] */

    // --- dissipation -> thermal node (ThermalNode index; docs/INTERFACES.md 4.3) ---
    int load_heat_node[LOAD_COUNT];         /* (--) node receiving each load's electrical power */
    int mppt_heat_node;                     /* (--) node receiving MPPT conversion losses */
    int batt_heat_node;                     /* (--) node receiving battery ohmic + RC losses */

    // --- sensors and coulomb counter ---
    unsigned long long seed;                /* (--) root random seed (params.json:seed) */
    double sa_current_noise;                /* (A) 1-sigma body panel current noise */
    double dep_current_noise;               /* (A) 1-sigma deployable string current noise */
    double voltage_noise;                   /* (V) 1-sigma bus / battery voltage noise */
    double batt_current_noise;              /* (A) 1-sigma battery current noise */
    double batt_current_offset_sigma;       /* (A) 1-sigma constant battery current sensor offset */
    double load_total_current_noise;        /* (A) 1-sigma total load current noise (eps.load_current) */
    double load_current_noise[LOAD_COUNT];  /* (A) 1-sigma per-load current noise, by LoadId */
    double counter_capacity;                /* (A*s) pack capacity assumed by the coulomb counter (nominal) */

    EpsParams();
};

#endif
