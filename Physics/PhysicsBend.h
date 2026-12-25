#pragma once
// AI_NAV_PHYSICS_BEND. A slender member held at its foot: it springs back, it
// stays bent, or it parts (architecture spec 2026-12-19, section 6). One law
// for a tree, a post or a bar; which of the three it does is its material's
// row, not a kind of member.
//
//   elastic   the moment at the foot is k (lean - set), k = 3 E I / L
//   plastic   beyond  yields I / r  the member keeps the rest of the way (set),
//             and hardens towards  breaks I / r
//   parted    when the outer fibre has been strained by more than `strain`
//             through a hinge a third of the member long
//
// A material with strain 0 is brittle: it goes from the first straight to the
// last. Nothing here knows of wind or blasts: they come in as a push.
#include <algorithm>
#include <cmath>

namespace Phys {

// Numbers of the material along the member.
struct Fibre {
    float elastic;      // GPa
    float yields;       // MPa: in bending wood crushes on the inner side first
    float breaks;       // MPa: and then tears on the outer
    float strain;       // plastic strain before it parts
};

// Strength at an angle to the grain (Hankinson 1921): `across` is the share
// that is left square to it, `along` the cosine between load and grain.
inline float AcrossGrain(float across, float along) {
    const float c = along * along, s = 1 - c;
    return across >= 1 ? 1.f : across / (s + across * c);
}

struct Member {
    float length;       // m, from the foot to where it is pushed
    float radius;       // m, at the foot
    float slim;         // how much more a tapered one gives than a round bar of that radius
    float carried;      // t at the top
    float own;          // t of the member itself
    float Section() const { return .25f * 3.14159265f * radius * radius * radius; }        // I / r, m^3
    float Inertia() const { return length * length * (carried + own / 3); }                 // t m^2
    float Stiffness(const Fibre& f) const { return 3.e6f * f.elastic * Section() * radius / (length * slim); }  // kN m / rad
    float Yields(const Fibre& f) const { return 1.e3f * f.yields * Section(); }             // kN m
    float Breaks(const Fibre& f) const { return 1.e3f * f.breaks * Section(); }
    float Turns(const Fibre& f) const { return f.strain * length * slim / (3 * radius); }   // rad before it parts
};

struct Bend {
    float lean[2]{};    // rad, towards x and z
    float rate[2]{};    // rad/s
    float set[2]{};     // the part of it that stays
    float spent = 0;    // rad of plastic turning so far
    bool parted = false;

    bool Still(float calm = 2.e-3f) const {
        return std::hypot(rate[0], rate[1]) < calm && std::hypot(lean[0] - set[0], lean[1] - set[1]) < calm;
    }
    // A knock, in kN s at the top.
    void Knock(const Member& m, float x, float z) {
        rate[0] += x * m.length / m.Inertia();
        rate[1] += z * m.length / m.Inertia();
    }
    // A steady push in kN at the top; true in the step in which it parts.
    // `damping` is the share of the critical one: leaves in the air give .1.
    bool Step(const Member& m, const Fibre& f, float x, float z, float dt, float damping = .1f) {
        if (parted || !(dt > 0)) return false;
        const float J = m.Inertia(), k = m.Stiffness(f), yields = m.Yields(f), breaks = std::max(yields, m.Breaks(f)), turns = m.Turns(f);
        const float weight = 9.80665f * m.length * (m.carried + .5f * m.own);              // leaning, it pulls itself on
        const float c = 2 * damping * std::sqrt(k * J), push[2] = {x, z};
        // Implicit: a stiff post must not explode at 90 steps a second.
        const float over = 1 / (J + dt * c + dt * dt * std::max(0.f, k - weight));
        for (int a = 0; a < 2; ++a) {
            const float now = rate[a];
            const float force = push[a] * m.length + weight * std::sin(lean[a]) - k * (lean[a] - set[a]) - c * now - dt * (k - weight) * now;
            rate[a] += dt * force * over;
            lean[a] = std::clamp(lean[a] + dt * rate[a], -1.5f, 1.5f);
        }
        const float e[2] = {lean[0] - set[0], lean[1] - set[1]}, size = std::hypot(e[0], e[1]), moment = k * size;
        const float bears = yields + (breaks - yields) * (turns > 0 ? std::min(1.f, spent / turns) : 1.f);
        if (moment > bears) {
            const float gives = size - bears / k;
            spent += gives;
            if (spent > turns) { parted = true; return true; }
            for (int a = 0; a < 2; ++a) set[a] += gives * e[a] / size;
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// What the air does to a crown.
inline constexpr float kAirDensity = 1.2e-3f;       // t/m^3
inline constexpr float kCrownDrag = .45f;           // leaves fold back in the wind
inline constexpr float kGreenWood = .5f;            // of the strength of a clear, dry test piece: sap, knots
inline constexpr float kGreenStiff = .6f;           // and of its stiffness
// A stem thins out towards its top. One that is a cone down to 1/s of its foot gives s
// times as much under a load at the thin end as a round bar does; the hinge in which it
// parts is at the foot and knows nothing of that. Pulled over with a winch, trees part at
// 10 to 25 degrees (Fraser and Gardiner, 368 spruces).
inline constexpr float kStemTaper = 4.5f;
// The share of its length that yields before it parts. The moment falls to nothing at the
// top, and yielding starts at half of what breaks it (kGreenWood of 40 and 80 MPa), so only
// the lowest part ever gives: with these two a stem parts at some 26 degrees.
inline constexpr float kStemHinge = .2f;
inline float WindForce(float speed, float area) { return .5f * kAirDensity * kCrownDrag * area * speed * speed; }  // kN

// The wind behind a blast in open air, as an impulse on a square metre of drag
// area (kN s/m^2). Overpressure after Brode (1955), dynamic pressure after
// Rankine and Hugoniot, over 4 ms for each cube root of a kilogramme of TNT.
inline float BlastWind(float megajoules, float distance) {
    const float size = std::cbrt(std::max(0.f, megajoules) / 4.6f);
    if (!(size > 0)) return 0;
    const float z = std::max(.6f, distance / size);
    const float over = std::max(0.f, .975f / z + 1.455f / (z * z) + 5.85f / (z * z * z) - .019f) * 100;   // kPa
    return 2.5f * over * over / (7 * 101.3f + over) * .4f * .004f * size;
}
} // namespace Phys
