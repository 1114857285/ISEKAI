#pragma once
// AI_NAV_PHYSICS_UNITS
// Unit conventions for the self-built physics core.
//
// The core works in SI: metre, kilogram, second, newton, pascal, joule.
// The legacy Fracture world (FractureDynamics, FractureAssembly) uses
// tonnes, kilonewtons and tonne*m/s. Convert at the boundary only, with
// the helpers below, so a reviewer can grep every crossing point.

namespace Phys {

constexpr double kGravity = 9.80665;         // m/s^2, standard gravity
constexpr double kWaterDensity = 1000.0;     // kg/m^3
constexpr double kPi = 3.14159265358979323846;

constexpr double MPa = 1.0e6;                // Pa
constexpr double GPa = 1.0e9;                // Pa
constexpr double kPa = 1.0e3;                // Pa

// Legacy Fracture world boundary.
constexpr double TonnesToKg(double t) { return t * 1000.0; }
constexpr double KgToTonnes(double kg) { return kg * 0.001; }
constexpr double KiloNewtonsToNewtons(double kn) { return kn * 1000.0; }
constexpr double NewtonsToKiloNewtons(double n) { return n * 0.001; }

constexpr double DegToRad(double d) { return d * kPi / 180.0; }
constexpr double RadToDeg(double r) { return r * 180.0 / kPi; }

} // namespace Phys
