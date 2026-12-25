#pragma once
// AI_NAV_PHYSICS_GRANULAR. Everything that is a heap of grains: sand, soil,
// snow. They differ in numbers, not in rules, so there is one table (Nature),
// one state (State) and one way for the world to act on them (React).
//
// Strength is friction plus bonds. Everything that happens to such a material
// changes its strength through four quantities only: how full its pores are,
// how long they have been (soft), how much of that is ice, and how warm it is.
//   - A little water binds dry grains; the strength then hardly depends on the
//     amount until the pores are about half full, and is gone when they are
//     full (Scheel et al. 2008, Nature Materials; Su et al. 2023 use the same
//     piecewise-linear curve for sand and water in a height field).
//   - Snow keeps its strength up to 3 % of liquid by volume and loses it
//     above 7 % (wet-snow surveys quoted in Techel 2010).
//   - Frozen ground owes its strength to the ice between the grains, so dry
//     sand does not freeze hard and wet sand does.
// "Snow and fire", "sand and water", "mud and frost" are therefore not rules
// of their own. Do not add such pairs here: add a row, or a new quantity.
//
// Elements follow the split that Nintendo described for Breath of the Wild
// (GDC 2017): elements change materials, elements change each other, and
// materials never change each other directly. A material that burns or thaws
// gives off an element (React returns water and steam), which then acts.
#include "PhysicsErosion.h"

namespace Phys::Granular {

using Kind = Erosion::SoilKind;

struct Nature {
    float damp, soaked;     // kPa of bonds with some water, and once slaked (dry: Erosion::Soil)
    float binds, drowns;    // share of the pores: bonds complete / begin to go
    float slake;            // s until soaked grains have lost them
    float runs;             // share of the friction that goes too
    float flat, pace;       // slope at which soaked, moving grains stop; how readily they move (1: like dry sand)
    float conductivity;     // m/s of water through it, at the pace of the game
    float porosity;
    float frozen;           // kPa with all pores full of ice
    float density;          // kg/m^3 dry
    float capacity;         // kJ/(kg K) of the grains
    bool melts;             // the grains themselves are ice
};
inline constexpr Nature Of(Kind kind) {
    return kind == Kind::DrySand ? Nature{1.2f, 0.f, .03f, .15f, 1.8f, .36f, .20f, .30f, 1.4f, .36f, 4000.f, 1600.f, .80f, false} :
           kind == Kind::Clay    ? Nature{20.f, 1.6f, .03f, .15f, 3.0f, .36f, .16f, .10f, 1.5f, .42f, 2500.f, 1550.f, .90f, false} :
           kind == Kind::Snow    ? Nature{.9f, .05f, .03f, .08f, 2.5f, .40f, .22f, .25f, 2.4f, .78f, 900.f, 200.f, 2.1f, true} :
                                   Nature{1.9f, .14f, .03f, .15f, 2.0f, .40f, .18f, .18f, 1.7f, .40f, 3000.f, 1500.f, .85f, false};
}

struct State {
    float wet = 0;    // share of the pores that holds water, 0 .. 1
    float soft = 0;   // 0 firm .. 1 slaked .. (Seepage::kWashed)
    float ice = 0;    // share of the pores that holds ice, 0 .. 1
};
// Bonds between the grains, kPa.
inline float Cohesion(Kind kind, const State& s) {
    const auto n = Of(kind);
    const float dry = Erosion::Get(kind).cohesionKPa;
    const float firm = dry + (n.damp - dry) * std::min(1.f, std::max(0.f, s.wet) / n.binds);
    return firm + (n.soaked - firm) * std::clamp(s.soft, 0.f, 1.f) + n.frozen * std::clamp(s.ice, 0.f, 1.f);
}
// How fast soaked grains let go of each other, per second.
inline float Slaking(Kind kind, const State& s) {
    const auto n = Of(kind);
    return (1.f - std::clamp(s.ice, 0.f, 1.f)) * std::clamp((s.wet - n.drowns) / .6f, 0.f, 1.f) / n.slake;
}
// Slope at which moving grains come to rest. Seepage out of a sand slope
// makes any slope above some 0.26 unstable, however little of it there is
// (Lobkovsky et al. 2004, eq. 13): soaked sand runs out flat like a slurry.
inline float Repose(Kind kind, const State& s) {
    const float mud = std::clamp((s.wet * std::min(1.f, s.soft) * (1.f - std::clamp(s.ice, 0.f, 1.f)) - .2f) / .5f, 0.f, 1.f);
    const float dry = Erosion::Tan(Erosion::Get(kind).restDeg);
    return dry + (Of(kind).flat - dry) * mud;
}
inline float Conductivity(Kind kind, float ice) {
    const float open = 1.f - std::clamp(ice, 0.f, 1.f);
    return Of(kind).conductivity * open * open;
}

// --- Elements ---------------------------------------------------------------
enum class Element : unsigned char { Fire, Cold, Water };
// Power per area that reaches the material: kW/m^2, or m/s of water at 10 C.
struct Touch { Element what; float power; };
// A layer under one square metre. Metres: height of the grains; pore water and
// ice as the depth of the same amount of water.
struct Layer { float solid, water = 0, ice = 0, celsius = 10; };
struct Yield {
    float melted = 0;   // m of height that is gone (snow)
    float water = 0;    // m of water that no longer fits in the pores
    float steam = 0;    // m of water boiled off
};
inline constexpr float kFusion = 334.f, kBoiling = 2257.f;   // kJ/kg of water
// A fire melts a bank of snow in seconds, not in an hour. The one place where
// heat is not to scale.
inline constexpr float kPace = 40.f;

inline float HeatCapacity(Kind kind, const Layer& l) {   // kJ/(m^2 K)
    const auto n = Of(kind);
    return std::max(1.f, l.solid * n.density * n.capacity + 4190.f * l.water + 2100.f * l.ice);
}
// kJ/m^2, negative: cooling. Ice holds the layer at zero until it is gone.
inline void Warm(Kind kind, Layer& l, float energy, Yield& out) {
    const auto n = Of(kind);
    const auto towards = [&](float celsius) {   // true when it got there
        const float need = (celsius - l.celsius) * HeatCapacity(kind, l);
        if (need * energy <= 0) return need == 0;
        if (std::fabs(need) >= std::fabs(energy)) {
            l.celsius += energy / HeatCapacity(kind, l);
            energy = 0;
            return false;
        }
        l.celsius = celsius;
        energy -= need;
        return true;
    };
    const auto spend = [&](float amount, float each) {   // of `amount`, at `each` kJ
        const float done = std::min(amount, std::fabs(energy) / each);
        energy -= std::copysign(done * each, energy);
        return done;
    };
    if (energy > 0) {
        if (l.celsius < 0 && !towards(0)) return;
        if (l.celsius <= 0) {
            const float thawed = spend(l.ice, 1000.f * kFusion);
            l.ice -= thawed; l.water += thawed;
            if (n.melts) {
                const float gone = spend(l.solid, n.density * kFusion);
                l.solid -= gone; l.water += gone * n.density * .001f; out.melted += gone;
            }
        }
        if (energy <= 0 || (l.celsius < 100 && !towards(100))) return;
        if (l.celsius <= 100) { const float dried = spend(l.water, 1000.f * kBoiling); l.water -= dried; out.steam += dried; }
        if (energy > 0) l.celsius = std::min(1200.f, l.celsius + energy / HeatCapacity(kind, l));
    } else if (energy < 0) {
        if (l.celsius > 0 && !towards(0)) return;
        if (l.celsius >= 0) { const float set = spend(l.water, 1000.f * kFusion); l.water -= set; l.ice += set; }
        if (energy < 0) l.celsius = std::max(-80.f, l.celsius + energy / HeatCapacity(kind, l));
    }
}
// Elements change materials. The only way in from outside the soil itself.
inline Yield React(Kind kind, Layer& l, const Touch& t, float dt) {
    Yield out;
    if (!(t.power > 0) || !(dt > 0)) return out;
    if (t.what == Element::Water) {
        const float added = t.power * dt;
        l.water += added;
        Warm(kind, l, added * 4190.f * (10.f - l.celsius), out);
    } else {
        Warm(kind, l, (t.what == Element::Fire ? 1.f : -1.f) * t.power * dt * kPace, out);
    }
    const float room = std::max(0.f, l.solid * Of(kind).porosity - l.ice);
    if (l.water > room) { out.water = l.water - room; l.water = room; }
    return out;
}
// Elements change each other: a fire (kJ) and the water (kg) thrown on it.
// Returns the steam (kg). What is left of each goes on.
inline float Quench(float& fire, float& water) {
    const float steam = std::clamp(fire / (kBoiling + 4.19f * 90.f), 0.f, std::max(0.f, water));
    fire = std::max(0.f, fire - steam * (kBoiling + 4.19f * 90.f));
    water -= steam;
    return steam;
}

} // namespace Phys::Granular
