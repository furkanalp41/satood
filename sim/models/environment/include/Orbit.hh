/********************************* TRICK HEADER *******************************
PURPOSE: (Two-body + J2 orbit propagator, fixed-step RK4, ECI frame)
LIBRARY DEPENDENCIES: ((environment/src/Orbit.cpp))
*******************************************************************************/
#ifndef SATOOD_ORBIT_HH
#define SATOOD_ORBIT_HH

class Orbit {
public:
    // --- parameters (set from input.py / params.json) ---
    double altitude;        /* (m) circular orbit altitude above equatorial radius */
    double inclination;     /* (rad) */
    double raan;            /* (rad) right ascension of ascending node */
    double arg_lat0;        /* (rad) initial argument of latitude */
    int use_j2;             /* (--) 1 = include J2 perturbation */

    // --- state ---
    double r_eci[3];        /* (m) position */
    double v_eci[3];        /* (m/s) velocity */
    double time;            /* (s) time since epoch */

    Orbit();
    void init();
    void step(double dt);

    double specific_energy() const;  // (J/kg) two-body specific orbital energy
    double radius() const;           // (m)
};

#endif
