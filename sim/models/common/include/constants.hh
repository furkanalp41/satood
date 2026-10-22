/********************************* TRICK HEADER *******************************
PURPOSE: (Physical constants used across SatOOD models, SI units)
ICG: (No)
*******************************************************************************/
#ifndef SATOOD_CONSTANTS_HH
#define SATOOD_CONSTANTS_HH

namespace satood {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMuEarth = 3.986004418e14;       // m^3/s^2
constexpr double kREarth = 6378137.0;             // m (WGS-84 equatorial)
constexpr double kJ2 = 1.08262668e-3;             // -
constexpr double kOmegaEarth = 7.2921150e-5;      // rad/s
constexpr double kSolarFlux = 1361.0;             // W/m^2 at 1 AU
constexpr double kStefanBoltzmann = 5.670374419e-8;  // W/(m^2 K^4)

}  // namespace satood

#endif
