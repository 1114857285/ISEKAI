#pragma once
// AI_NAV_PHYSICS_ELEMENTS. What heat, cold, current, air and water do to
// things. There is one table of materials (Nature) and one of spells
// (CrownElements.cpp), and neither names the other. A spell is a push, an
// amount of heat, water, soil, vapour or current at a place. A material is a
// row of measured properties. All that comes of it follows from balances:
//
//   heat     warms, melts and boils: c dT, then 334 kJ/kg, then 2257 kJ/kg
//   water    that has frozen keeps its place and its volume (Column)
//   current  spreads through what conducts, thinner with the distance, and
//            splits the water it runs through into 2 H2 + O2 (Faraday)
//   gas      burns above its ignition point; hot gas expands (Air)
//
// So "ice on fire" or "lightning in a lake" are not rules of their own. Do not
// add pairs of elements here: add a row, or a property.
//
// Values are textbook ones (sources in ELEMENTS_CN.md). Three things are not to
// scale, each for the pace of a game, and each has its name below: how fast a
// flame heats what it touches, how fast the weather does, and how much gas a
// stroke makes.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Phys::Elements {

enum class Stuff : std::uint8_t { Limestone, Brick, Timber, Leaf, Grass, Soil, Gold, Water, Ice, Count };

struct Nature {
    const char* name;
    float density;      // t/m^3
    float capacity;     // kJ/(kg K)
    float conducts;     // W/(m K)
    float siemens;      // S/m, wet as it is found outdoors
    float ignites;      // degrees C at which it gives off vapour that burns; 0: never
    float burns;        // MJ/kg
    float lasts;        // seconds a piece burns
    float elastic;      // GPa along the grain
    float tensile;      // MPa along the grain
    float compressive;  // MPa along the grain
    float across;       // strength across the grain, as a share of that along it
    float ductile;      // plastic strain before it parts: 0 shatters, above 0.05 bends
    float friction;
    float swells;       // 1e-6 of its length per K
};
inline constexpr Nature natures[] = {
    {"limestone", 2.40f, .91f, 1.7f, 1.e-3f, 0, 0, 0, 40.f, 5.f, 80.f, 1.f, 0.f, .60f, 8.f},
    {"brick",     1.80f, .84f, .7f,  1.e-3f, 0, 0, 0, 15.f, 2.f, 20.f, 1.f, 0.f, .60f, 6.f},
    {"timber",    .55f, 2.3f,  .15f, 1.e-3f, 300.f, 16.f, 40.f, 11.f, 80.f, 40.f, .05f, .015f, .40f, 5.f},
    {"leaf",      .60f, 3.0f,  .15f, 1.e-2f, 260.f, 18.f, 7.f, .1f, 1.f, 1.f, .5f, .02f, .40f, 0},
    {"grass",     .20f, 2.5f,  .10f, 1.e-2f, 250.f, 17.f, 5.f, .1f, 1.f, 1.f, .5f, .02f, .50f, 0},
    {"soil",      1.70f, 1.0f, 1.2f, 2.e-2f, 0, 0, 0, .05f, .02f, .2f, 1.f, .02f, .60f, 0},
    {"gold",      19.3f, .13f, 318.f, 4.5e7f, 0, 0, 0, 78.f, 120.f, 120.f, 1.f, .30f, .45f, 14.f},
    {"water",     1.00f, 4.19f, .60f, 5.e-2f, 0, 0, 0, 0, 0, 0, 1.f, 0, 0, 0},
    {"ice",       .917f, 2.10f, 2.2f, 1.e-6f, 0, 0, 0, 9.f, 1.f, 8.f, 1.f, 0.f, .05f, 51.f},
};
static_assert(sizeof(natures) / sizeof(natures[0]) == unsigned(Stuff::Count));
inline constexpr const Nature& Of(Stuff s) { return natures[unsigned(s)]; }

inline constexpr float kFusion = 334.f, kBoiling = 2257.f;      // kJ/kg of water
inline constexpr float kExpands = 1.f / .917f;                  // ice over the water it was
inline constexpr float kAir = 15.f;                             // degrees C of the weather
inline constexpr float kSteam = 1700.f;                         // m^3 of steam from one of water

// Oxyhydrogen, 2 H2 + O2: 10.8 MJ per m^3 of hydrogen, two thirds of it.
inline constexpr float kGasEnergy = 7.2f;                       // MJ/m^3 of the mixture
inline constexpr float kGasIgnites = 560.f;                     // degrees C
inline constexpr float kGasPerCharge = 1.74e-7f;                // m^3 of the mixture per coulomb
inline constexpr float kTnt = 4.6f;                             // MJ/kg

inline constexpr float kMortar = .14f;                          // MPa: the bond of old lime mortar in tension

inline constexpr float kSkin = .03f;                            // m of stone that follows what touches it
inline constexpr float kQuench = .025f;                         // MW/(m^2 K): water that boils on a hot wall
inline constexpr float kStill = 1.e-5f;                         // the same for the air around it

// Not to scale.
inline constexpr float kFlamePace = 40.f;                       // heat that passes from gas to what it touches
// MW/(m^2 K) from water to ice that swims in it, at the same hurried pace as kWeather.
inline constexpr float kBath = .18f;
inline constexpr float kWeather = .09f;                         // MW/(m^2 K): a metre of ice lasts some four minutes
inline constexpr float kStroke = 4.5e4f;                        // gas from a stroke

// AI_NAV_CROWN_ELEMENTS_MUD. Loose soil, a slope and water. The soil that slides
// and is thrown about is moist already: a tenth of its volume of water fills it.
inline constexpr float kThirst = .10f, kSoaks = .03f;           // m^3/m^3; m/s
inline constexpr float kPacked = .60f;                          // share of grains in it
inline constexpr float kSoilFriction = .67f;                    // 34 degrees
inline constexpr float kSoilBond = 1.5f;                        // kPa, of roots and clay
// Whether a layer of `thick` metres keeps still on a slope (rise over run), as
// long as its pores are `full`: the infinite slope of the textbooks. The water
// in them carries half of the weight and none of the friction. Rain wets soil
// from the top, so the layer that slides is the wet one, full, off the dry one
// below: soak / kThirst metres of it.
inline float SlopeSafety(float thick, float slope, float full) {
    const float t = std::max(slope, 1.e-4f), c2 = 1.f / (1.f + t * t);
    return kSoilBond / (19.f * std::max(thick, .05f) * t * c2) + (1.f - .5f * std::clamp(full, 0.f, 1.f)) * kSoilFriction / t;
}

// Mud that stands still turns to ground from its bed up, as the water between the
// grains finds its way out: the time goes with the square of the thickness (Major,
// J. Sedimentary Research 2000; for metres of it days, here seconds). Its surface
// stays where it is; how much of `left` metres has settled after `dt`.
inline constexpr float kSettles = .10f;                         // m^2/s
inline constexpr float kShrinks = 30.f;                         // s, for the ground that it is then
inline float Settles(float left, float dt) { return std::min(left, dt * kSettles / std::max(left, .08f)); }

// AI_NAV_CROWN_ELEMENTS_CRUST. And then its skin dries: by the open air at an even
// pace while the pores still bring up water, slower and slower after that. The thin
// rim has least to lose and is dry first, the thick middle last; of a deep layer
// only the upper part counts. Some millimetres a day, here in seconds.
inline constexpr float kDries = .0048f;                         // m of water a second
inline constexpr float kPores = 1.f - kPacked;
inline float Dries(float full, float thick, float dt) {
    const float all = kPores * std::clamp(thick, .03f, .45f);
    return std::max(0.f, full - dt * kDries / all * std::clamp(full / .35f, .2f, 1.f));
}

// ---------------------------------------------------------------------------
// One square metre of ground and what stands on it. Lengths in metres; the
// water itself belongs to the flood (GpuWater), which is told what to give up
// and what it gets back.
struct Column {
    float celsius = kAir;
    float ice = 0;        // thickness
    float under = 0;      // water below the ice, m; 0: frozen to the ground
    float grit = 0;       // soil strewn on the ice
    float hail = 0;       // how much of the ice lies there as loose stones, m
    float grass = 0;      // what is left to burn, 0 .. 1
    float char_ = 0;      // how black it is, 0 .. 1
    float blade = kAir;   // degrees C of the grass itself
    float burning = 0;    // seconds
    float wet = 0;        // seconds that it still counts as wet
    float soak = 0;       // m of water that loose soil has drunk since it came to lie here
    float rest = 0;       // seconds that mud has stood still on it
    float bank = 0;       // m of that mud which have settled and are not yet ground
    float swell = 0;      // m by which such ground still has to shrink as it drains
    float dry = 0;        // m of that which are due
    float mud = 0;        // m of ground here that came as mud
    float full = 0;       // of the pores of its skin, how much is water, 0 .. 1
    float floor = 0;      // height of the ground that it lies on
    // AI_NAV_CROWN_ELEMENTS_SLUSH.
    float slush = 0;      // crystals adrift in the running water of the flood here, m of water
    float brine = 0;      // of the ice, water that stands in its pores and is not frozen yet, m
    float runs = 0, slants = 0;   // m/s, how the water ran when it set, east and south
    float dirt = 0;       // share of soil in what froze
    float thick = 0;      // how near the water is to setting, 0 .. 1, for the picture
    float crack = 0;      // how broken what is left of it is, 0 .. 1
    float level = 0;      // of ice and water together, over the ground, m
    float rot = 0;        // how far the crystals of the ice have come apart, 0 .. 1 (Rots)
    bool parted = false;  // a plate has come out of it here: it ends along the edges of the plates
    bool Solid() const { return ice > .12f; }                   // carries a man (some 5 cm of real ice would)
    // Top of the ice over the ground.
    float Top() const { return ice > 0 ? under + ice + grit : 0.f; }
    bool Anchored() const { return ice > 0 && under <= 0; }
    // AI_NAV_CROWN_ELEMENTS_OWNER. Water that freezes on to the ground stays where
    // it stood: what is ice and what is still water add up to the same level, so
    // neither has to make room for the other. (The twelfth part by which ice is
    // larger goes into its pores.) Only a sheet that floats is as light as ice is,
    // and stands out of the water. Metres of water in a metre of it:
    float Dense() const { return under > 0 ? .917f : 1.f; }
    float Mass() const { return (ice - brine) * Dense() + brine; }      // t/m^2
    void Land() { if (under > 0) ice *= .917f; under = 0; }     // it comes to stand on the ground
};
// AI_NAV_CROWN_ELEMENTS_SLUSH. Still water freezes from its surface: a sheet that
// floats. Running water is mixed to its bed, and there the frost makes crystals
// all through it, which hang on to the bed and to the ice beside it and turn the
// flow into one through a sponge, until that closes (platelets, slush and crust
// of an aufeis in a cold flume: Schohl & Ettema, J. Glaciology 1986 and 1990). So
// which one wins, the current or the frost, is a matter of how much of each. How
// far it is frozen runs from 0 to 1 and the front goes out from what is ice (the
// phase field of Kim, Henson & Lin, SCA 2004); at no moment does a column snap.
inline constexpr float kSets = .30f;    // share of crystals that touch each other
// What is left of the speed of such water after `dt`, for a share of crystals.
inline float Drags(float share, float dt) {
    const float x = std::clamp(share / kSets, 0.f, 1.f);
    return std::exp(-dt * .20f * (std::exp(6.f * x) - 1.f));
}
// Whether water `depth` deep that runs at `speed` is mixed to its bed.
inline bool Mixed(float depth, float speed) { return depth < .5f || speed > .35f + .35f * depth; }
// Slush that is thick enough closes from the bed up, in about a third of a second,
// sooner the more crystals it has. `free`: the water with the crystals in it, m;
// `beside`: 0 .. 1, how much ice stands around it. Gives the water that it took (< 0).
inline float Set(Column& c, float free, float beside, float dt) {
    if (free < 1.e-4f || c.slush <= 0) return 0;
    const float share = std::min(1.f, c.slush / free), need = kSets * (1.f - .5f * std::clamp(beside, 0.f, 1.f));
    if (share < need) return 0;
    float goes = free * (1.f - std::exp(-dt / .35f * (share / need) * (share / need)));
    if (free - goes < .01f) goes = free;
    const float crystals = share * goes;
    c.slush = goes >= free ? 0.f : c.slush - crystals;
    // It is where the water was, with the rest of it in its pores.
    c.ice += goes;
    c.brine += goes - crystals;
    return -goes;
}

// AI_NAV_CROWN_ELEMENTS_FLOES. Ice in the thaw goes along the boundaries of its
// crystals first, all through it, and the water stays in the pores: when a third
// of it is gone so, what is left is a bundle of candles that anything can part
// (rotten ice; that is how lakes clear in a day, and not by melting where they lie).
inline constexpr float kRotten = .33f, kInside = .94f;

// What a column gave to the flood and to the air, metres of water.
struct Yield { float water = 0, steam = 0; };

// `energy`: MJ/m^2, negative to cool. `depth`: free water that the flood has here.
// The order is that of the temperatures; at 0 and at 100 degrees it waits
// until the ice or the water is used up. `mixed`: the water runs (Mixed).
// `inside_`: the share of the warmth that goes all through the ice (kInside for
// air and daylight, none for a flame, which melts the face that it touches).
inline Yield Warm(Column& c, float depth, float energy, bool mixed = false, float inside_ = 0) {
    Yield out;
    float free = std::max(0.f, depth);
    c.slush = std::min(c.slush, free);
    const auto capacity = [&] {   // MJ/(m^2 K): a hand's depth of the ground takes part
        return .0042f * (free + out.water) + .00193f * c.ice + .25f;
    };
    const auto towards = [&](float celsius) {
        const float need = (celsius - c.celsius) * capacity();
        if (std::fabs(need) >= std::fabs(energy)) { c.celsius += energy / capacity(); energy = 0; return false; }
        c.celsius = celsius; energy -= need;
        return true;
    };
    if (energy > 0) {
        if (c.ice > 0 || c.slush > 0) {
            if (c.celsius < 0 && !towards(0)) return out;
            const float drift = std::min(c.slush, energy / kFusion);
            c.slush -= drift; energy -= drift * kFusion;
            if (energy <= 0) return out;
        }
        if (const float solid = inside_ > 0 ? kRotten * c.ice - c.brine : 0; solid > 0) {
            const float inside = std::min(solid, inside_ * energy / kFusion);
            c.brine += inside; energy -= inside * kFusion;
            c.ice -= inside * (1 / c.Dense() - 1);            // water is smaller than the ice that it was
        }
        if (c.ice > 0) {
            // The pores run out with the layer that they are in.
            const float pores = std::clamp(c.brine / c.ice, 0.f, .9f), firm = (1 - pores) * c.Dense();
            const float melt = std::min(c.ice, energy / (firm * kFusion));
            c.ice -= melt; c.brine = std::max(0.f, c.brine - melt * pores);
            energy -= melt * firm * kFusion; out.water += melt * (firm + pores);
            if (c.ice < 1.e-4f) { out.water += c.ice * c.Dense(); c.ice = c.under = c.brine = c.dirt = c.crack = c.runs = c.slants = 0; }
            if (energy <= 0) return out;
        }
        if (free + out.water > 1.e-4f) {
            if (c.celsius < 100 && !towards(100)) return out;
            const float boil = std::min(free + out.water, energy / kBoiling);
            out.water -= boil; out.steam += boil; energy -= boil * kBoiling;
            if (energy <= 0) return out;
        }
        c.celsius = std::min(900.f, c.celsius + energy / capacity());
    } else if (energy < 0) {
        if (c.celsius > 0 && !towards(0)) return out;
        if (free > 1.e-4f && mixed && c.under <= 0) {
            const float grows = std::min(free - c.slush, -energy / kFusion);
            c.slush += grows; energy += grows * kFusion;
            if (energy >= -1.e-9f) return out;
        } else if (free > 1.e-4f) {
            // Crystals that the water has let go rise and join the sheet.
            if (c.slush > 0) {
                if (c.ice <= 0) c.under = std::max(0.f, free - c.slush);
                c.ice += c.slush / c.Dense(); out.water -= c.slush; free -= c.slush; c.slush = 0;
            }
            const float set = std::min(free, -energy / kFusion);
            // Water that runs over ice which is frozen to the ground adds to it
            // from above; ice that floats grows from below. Either way it is
            // where the water was.
            if (c.ice <= 0) c.under = free - set;
            c.ice += set / c.Dense(); out.water -= set; energy += set * kFusion;
            if (c.under > 0) {
                const float left = std::max(0.f, free - set);
                if (left < .03f || (left < 1.5f && c.ice > 3 * left)) c.Land();
                else c.under = left;
            }
            if (energy >= 0) return out;
        }
        if (c.brine > 0) {
            const float firm = std::min(c.brine, -energy / kFusion);
            c.brine -= firm; energy += firm * kFusion;
            if (energy >= -1.e-9f) return out;
        }
        c.celsius = std::max(-60.f, c.celsius + energy / capacity());
    }
    return out;
}

// AI_NAV_CROWN_ELEMENTS_FLOES. How near a sheet is to parting: by its pores, and
// not at once, for a crack has to run around a plate first. Frost mends it.
inline void Rots(Column& c, bool warms, float dt) {
    if (c.ice <= 0) { c.rot = 0; return; }
    const float to = warms && c.celsius > -1 ? std::min(1.f, c.brine / (kRotten * c.ice)) : 0.f;
    c.rot = to > c.rot ? std::min(to, c.rot + .40f * dt) : std::max(to, c.rot - .25f * dt);
    if (!warms && c.celsius < -1) c.parted = false;
}
// How rotten a plate must be to come away: `own` 0 .. 1 is chance, `open` how
// much of its rim is free, `speed` of the water that pulls at it.
inline float Holds(float own, float open, float speed) {
    return std::max(.12f, .34f + .42f * own - .20f * open - .25f * std::min(1.f, speed / 1.5f));
}

// Friction of what lies on top: ice is worst at the melting point, where a
// film of water lies on it, and soil that is strewn on it gives a foothold.
inline float Grip(const Column& c) {
    if (c.ice < .02f) return 1.f;
    const float bare = .08f + .10f * std::clamp(-c.celsius / 30.f, 0.f, 1.f);
    return bare + (.75f - bare) * std::clamp(c.grit / .12f, 0.f, 1.f);
}

// ---------------------------------------------------------------------------
// AI_NAV_PHYSICS_FIRESETTING. The face of a wall. What cools faster than heat
// comes from behind wants to be shorter than the stone that it is part of, and
// is pulled: E a dT / (1 - v), times 1 / (1.5 + 3.25 / Bi) for heat that must
// pass a film first (Manson). Beyond its tensile strength it cracks. Limestone
// that goes into water at 600 degrees keeps 57% of that strength (Applied
// Sciences 13, 2023); the scale of `cracked` is set by that one figure.
struct Skin {
    float celsius = kAir;
    float pulled = 0;     // MPa that the last seconds put on it
    float cracked = 0;    // share of its strength that is gone
};
inline constexpr float kLoose = .40f;   // then a block no longer holds in the wall
// `energy`: MJ/m^2, negative to cool, through a film of `film` MW/(m^2 K).
inline void Shock(Skin& s, const Nature& n, float energy, float film, float dt) {
    const float before = s.celsius;
    s.celsius = std::clamp(before + energy / (n.density * n.capacity * kSkin), -60.f, 1200.f);
    s.pulled *= std::exp(-dt / 20.f);
    if (s.celsius >= before) { s.pulled = std::max(0.f, s.pulled - (s.celsius - before)); return; }
    const float biot = film * .05f / (n.conducts * 1.e-6f);
    const float stress = n.elastic * 1.e3f * n.swells * 1.e-6f * (before - s.celsius) / .75f / (1.5f + 3.25f / std::max(1.e-3f, biot));
    s.pulled += stress;
    if (s.pulled > n.tensile) s.cracked = std::min(1.f, s.cracked + stress / (77.f * n.tensile));
}

// AI_NAV_CROWN_ELEMENTS_IGNITION. Nothing here is set alight: what gets as hot as
// the point at which it gives off vapour burns, whatever it was that heated it.
// First its water has to go: a live leaf holds its own weight of it and stays at the
// boiling point that long (McAllister & Finney 2017); so does wood, at 12%.
// How many times the heat of a dry one it takes until it is hot enough to burn. Water
// costs time; the ignition point is the material's own and does not move with it.
inline float Soaks(const Nature& n, float moist) {
    return 1 + moist * (kBoiling + 4.19f * (100 - kAir)) / (n.capacity * (n.ignites - kAir));
}
inline constexpr float kBoard = .008f;                          // m of wood that follows what touches it
inline constexpr float kChars = .0075f;                         // m/s that a flame eats into wood; in our world .7 mm a minute
inline constexpr float kBlaze = 1.3f;                            // MW from a square metre of burning wall, at the same pace

// AI_NAV_CROWN_ELEMENTS_EMBERS. Chips of glowing charcoal that a fire throws up:
// `d` metres square, a third of that thick. What one can do is the heat that it has.
inline float EmberMass(float d) { return .3f * 300.f * d * d * d; }                         // kg
inline float EmberSinks(float d) { return std::sqrt(2 * 300.f * .3f * d * 9.80665f / (1.2f * 1.2f)); }   // m/s in still air
inline float EmberLasts(float d) { return 3.f * std::pow(d / .005f, 1.5f); }               // s that it glows
// kJ that go into what it lies on: its warmth, and a seventh of what is left to burn in it.
inline float EmberGives(float d, float celsius, float left) {
    return EmberMass(d) * (1.f * std::max(0.f, celsius - kAir) + .15f * 30000.f * std::clamp(left, 0.f, 1.f));
}
// kJ until a square metre of something burns: `load` kg of it, of which `moist` is water.
inline float Kindling(const Nature& n, float load, float celsius, float moist) {
    return std::max(.05f * load * n.capacity * n.ignites,
                    load * (n.capacity * std::max(0.f, n.ignites - celsius) + (celsius < 100 ? moist * (kBoiling + 4.19f * (100.f - celsius)) : 0.f)));
}
inline float SpotRadius(float kj, float needs) { return std::sqrt(std::max(0.f, kj) / (3.14159265f * std::max(1.f, needs))); }
// A spot smaller than this loses more over its rim than it makes, and goes out:
// dry grass and litter; the flat face of a board, with nothing beside it that burns.
inline constexpr float kCatchesGrass = .055f, kCatchesBoard = .11f;

// Radius (m) within which a blast of `energy` MJ breaks masonry: TNT cube-root
// scaling, 1.6 m for one kilogramme.
inline float Breaks(float energy) { return energy > 0 ? 1.6f * std::cbrt(energy / kTnt) : 0.f; }

} // namespace Phys::Elements
