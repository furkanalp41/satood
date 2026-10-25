/********************************* TRICK HEADER *******************************
PURPOSE: (Orbit + analytic environment: Sun, cylindrical eclipse, IGRF dipole field, Earth
          albedo/IR constants. Fills EnvironmentOut - docs/INTERFACES.md, P10, 1 Hz.)
LIBRARY DEPENDENCIES: ((environment/src/Environment.cpp))
*******************************************************************************/
#ifndef SATOOD_ENVIRONMENT_HH
#define SATOOD_ENVIRONMENT_HH

#include "common/include/interfaces.hh"
#include "environment/include/Orbit.hh"

class Environment {
public:
    Orbit orbit;            /* -- orbit propagator (parameters: altitude, inclination, raan, ...) */

    // --- parameters (input.py / params.json) ---
    double epoch_jd;        /* (day) Julian date (UT1) of simulation time 0 */
    double ltan_hours;      /* (hr) local time of ascending node; sets orbit.raan at init. <0: use orbit.raan */
    double albedo_coeff;    /* (--) Earth albedo coefficient (thermal applies sunlit/zenith factor) */
    double earth_ir_flux;   /* (W/m2) Earth infrared flux, day/night independent */
    double igrf_g10;        /* (nT) IGRF dipole Gauss coefficient g(1,0) */
    double igrf_g11;        /* (nT) IGRF dipole Gauss coefficient g(1,1) */
    double igrf_h11;        /* (nT) IGRF dipole Gauss coefficient h(1,1) */

    // --- state ---
    double jd;              /* (day) current Julian date */
    double gmst;            /* (rad) Greenwich mean sidereal time */

    Environment();
    void init(EnvironmentOut& out);          // ("initialization"): t = 0 outputs
    void step(double dt, EnvironmentOut& out);  // (dt, dt, "scheduled"): integrate [t - dt, t]

    // RAAN (rad) that gives the requested local time of ascending node at julian date jd.
    static double raan_for_ltan(double ltan_hours, double jd);
    // Julian date for a calendar epoch, convenience for input files.
    static double calendar_to_jd(int year, int month, int day, int hour, int minute, double second);

private:
    void update_outputs(EnvironmentOut& out);
};

#endif
