#pragma once
// AI_NAV_PHYSICS_FORMULAS
// Fast closed-form formulas that approximate real mechanics at spectacle
// scale. Every function is inline, allocation free and branch light so the
// same expression can be mirrored in HLSL (keep the names identical when
// porting: Res/physics_formulas.hlsli).
//
// Each block names its source. Accessed 2026-12-18. Coefficients marked
// "verify" still need a check against the original paper.
//
// AI_NAV_PHYSICS_EXTEND: add a formula as a free function in its own
// namespace block, with a source line and a test in
// Tests/PhysicsCoreTests.cpp. Do not add state here.

#include "PhysicsUnits.h"
#include <algorithm>
#include <cmath>

namespace Phys {

// ---------------------------------------------------------------------------
// Rock mass strength: Hoek, Carranza-Torres, Corkum (2002),
// "Hoek-Brown failure criterion - 2002 edition", NARMS-TAC.
// Rock mass is weaker than an intact sample: joints (GSI) and blast or
// impact disturbance (D) reduce it. This is the size effect that lets a
// mountain fail at loads a lab sample would survive.
namespace HoekBrown {
struct Params { double mb, s, a; };

inline Params FromGsi(double mi, double gsi, double disturbance) {
    const double D = std::clamp(disturbance, 0.0, 1.0);
    Params p;
    p.mb = mi * std::exp((gsi - 100.0) / (28.0 - 14.0 * D));
    p.s = std::exp((gsi - 100.0) / (9.0 - 3.0 * D));
    p.a = 0.5 + (std::exp(-gsi / 15.0) - std::exp(-20.0 / 3.0)) / 6.0;
    return p;
}
// Major principal stress at failure for a given confinement sigma3 (Pa).
inline double Sigma1AtFailure(double sigmaCi, const Params& p, double sigma3) {
    const double inner = std::max(0.0, p.mb * sigma3 / sigmaCi + p.s);
    return sigma3 + sigmaCi * std::pow(inner, p.a);
}
// Unconfined compressive strength of the rock mass (sigma3 = 0).
inline double MassUcs(double sigmaCi, const Params& p) { return sigmaCi * std::pow(p.s, p.a); }
// Tensile strength of the rock mass (negative = tension, as in the paper).
inline double MassTensile(double sigmaCi, const Params& p) { return -p.s * sigmaCi / p.mb; }
// "Global" rock mass strength used for overall stability (paper eq. 11).
inline double GlobalStrength(double sigmaCi, const Params& p) {
    const double a = p.a, mb = p.mb, s = p.s;
    return sigmaCi * (mb + 4.0 * s - a * (mb - 8.0 * s)) * std::pow(mb / 4.0 + s, a - 1.0)
           / (2.0 * (1.0 + a) * (2.0 + a));
}
} // namespace HoekBrown

// ---------------------------------------------------------------------------
// Fragment size distribution from impact energy.
// Kuz-Ram (Cunningham 1983, review "The Kuz-Ram fragmentation model - 20
// years on", 2005). Kuznetsov's median size with ANFO reference:
//   x50[cm] = A * K^-0.8 * Q^(1/6) * (115/RWS)^(19/20)
// K = powder factor (kg/m^3), Q = charge mass (kg), A = rock factor.
// We drive it with spell / impact energy converted to an ANFO equivalent
// (about 3.7 MJ/kg). Sizes follow Rosin-Rammler; sampling is one pow().
namespace Fragmentation {
constexpr double kAnfoJoulesPerKg = 3.7e6;

// Median fragment size in metres. energyDensity in J/m^3, energy in J.
inline double MedianSize(double rockFactor, double energyDensity, double energy) {
    const double K = std::max(1e-6, energyDensity / kAnfoJoulesPerKg);
    const double Q = std::max(1e-6, energy / kAnfoJoulesPerKg);
    // Energy is converted to ANFO equivalent, so RWS = 100.
    const double rwsTerm = std::pow(115.0 / 100.0, 19.0 / 20.0);
    const double x50cm = rockFactor * std::pow(K, -0.8) * std::pow(Q, 1.0 / 6.0) * rwsTerm;
    return x50cm * 0.01;
}
// Rosin-Rammler passing fraction P(x) with x50 and uniformity n.
inline double PassingFraction(double x, double x50, double n) {
    if (x <= 0) return 0.0;
    return 1.0 - std::exp(-0.6931471805599453 * std::pow(x / x50, n));
}
// Inverse CDF: u in [0,1) -> size. Use a hash as u for deterministic splits.
inline double SampleSize(double u, double x50, double n) {
    u = std::clamp(u, 0.0, 0.999999);
    return x50 * std::pow(-std::log(1.0 - u) / 0.6931471805599453, 1.0 / n);
}
} // namespace Fragmentation

// ---------------------------------------------------------------------------
// Collapse runout: Heim / Scheidegger (1973), Rock Mechanics 5, 231-236.
// Apparent friction H/L falls as volume grows; big collapses run far.
//   log10(H/L) = -0.15666 * log10(V[m^3]) + 0.62419   (coefficients: verify)
// Heim: dry broken rock alone would give H/L about 0.6.
namespace Runout {
inline double ApparentFriction(double volume) {
    const double v = std::max(1.0, volume);
    const double f = std::pow(10.0, -0.15666 * std::log10(v) + 0.62419);
    return std::min(f, 0.6); // never steeper than dry broken rock
}
// Horizontal travel of the front for a fall height H (m).
inline double TravelDistance(double dropHeight, double volume) {
    return dropHeight / ApparentFriction(volume);
}
} // namespace Runout

// ---------------------------------------------------------------------------
// Granular piles. Cohesionless repose angle is close to the internal
// friction angle; porosity turns solid volume into piled (bulk) volume.
namespace Granular {
inline double ReposeAngleDeg(double frictionAngleDeg) { return frictionAngleDeg; }
// Solid volume is conserved. Voids between pieces make the pile bigger.
inline double BulkVolume(double solidVolume, double porosity) {
    return solidVolume / (1.0 - std::clamp(porosity, 0.0, 0.95));
}
inline double SolidVolume(double bulkVolume, double porosity) {
    return bulkVolume * (1.0 - std::clamp(porosity, 0.0, 0.95));
}
} // namespace Granular

// ---------------------------------------------------------------------------
// Dam break on a dry flat bed: Ritter (1892) analytic shallow-water solution.
// Reference for the water solver; front speed is 2*sqrt(g*h0).
namespace DamBreak {
struct State { double depth, velocity; };
inline State Ritter(double h0, double x, double t) {
    if (t <= 0) return {x < 0 ? h0 : 0.0, 0.0};
    const double c0 = std::sqrt(kGravity * h0);
    if (x <= -c0 * t) return {h0, 0.0};
    if (x >= 2.0 * c0 * t) return {0.0, 0.0};
    const double r = c0 - x / (2.0 * t);
    return {4.0 / (9.0 * kGravity) * r * r, 2.0 / 3.0 * (x / t + c0)};
}
inline double FrontSpeed(double h0) { return 2.0 * std::sqrt(kGravity * h0); }
} // namespace DamBreak

// ---------------------------------------------------------------------------
// Flood loads on walls: FEMA P-2345 (2024) with ASCE 7-22 Supplement 2.
// Hydrodynamic drag F = 0.5 * rho * Cd * A * v^2; impulsive surge about
// 1.5x drag. Hydrostatic resultant per metre of wall 0.5 * rho * g * h^2.
namespace FloodLoad {
inline double Drag(double cd, double area, double velocity, double rho = kWaterDensity) {
    return 0.5 * rho * cd * area * velocity * velocity;
}
inline double SurgeImpulseForce(double cd, double area, double velocity) { return 1.5 * Drag(cd, area, velocity); }
inline double HydrostaticPerWidth(double depth, double rho = kWaterDensity) {
    return 0.5 * rho * kGravity * depth * depth;
}
inline double Buoyancy(double displacedVolume, double rho = kWaterDensity) { return rho * kGravity * displacedVolume; }
} // namespace FloodLoad

// ---------------------------------------------------------------------------
// Beams (Euler-Bernoulli), for bending of timber and metal members and for
// the brittle / flexible split. Simply supported, central point load P.
namespace Beam {
inline double RectSecondMoment(double width, double height) { return width * height * height * height / 12.0; }
inline double MidspanDeflection(double load, double span, double youngModulus, double secondMoment) {
    return load * span * span * span / (48.0 * youngModulus * secondMoment);
}
inline double MaxBendingStress(double load, double span, double height, double secondMoment) {
    const double moment = load * span / 4.0;
    return moment * (0.5 * height) / secondMoment;
}
// Load at which the extreme fibre reaches a given strength.
inline double LoadAtStress(double strength, double span, double height, double secondMoment) {
    return strength * secondMoment * 4.0 / (span * 0.5 * height);
}
} // namespace Beam

// ---------------------------------------------------------------------------
// Giant scale. Isometric scaling keeps density, so mass grows with the cube
// of height. Peak contact force from an impulse delivered over dt.
namespace Scale {
inline double IsometricMass(double baseMass, double baseHeight, double height) {
    const double k = height / baseHeight;
    return baseMass * k * k * k;
}
inline double ImpactForce(double mass, double deltaVelocity, double contactSeconds) {
    return mass * deltaVelocity / std::max(1e-4, contactSeconds);
}
} // namespace Scale

} // namespace Phys
