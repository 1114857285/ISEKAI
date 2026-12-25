#pragma once
// AI_NAV_PHYSICS_MATERIALS
// One material table shared by every physics layer (structure, blocks,
// granular, terrain, dust, water). A layer never stores its own copy of a
// strength or density; it stores a MaterialId and reads this table.
//
// Values are typical published magnitudes for game use, NOT engineering
// design values. Each row is marked reviewed=false until the project owner
// (mining engineering background) signs it off. See
// Docs/IsekaiSandbox/CrownCity/PHYSICS_DIRECTION_CN.md section 5.
//
// AI_NAV_PHYSICS_EXTEND: add a material by appending one row to kMaterials
// and one enumerator to MaterialId. Nothing else needs to change.

#include "PhysicsUnits.h"
#include <cstdint>
#include <cstring>

namespace Phys {

// How a material answers a load. Flags, because they combine: timber bends and
// has a grain. This picks the law, not a number.
namespace Law {
enum : std::uint32_t {
    Brittle     = 1,    // No visible deformation, sudden fracture (stone, brick, glass).
    Flexible    = 2,    // Bends, yields, keeps permanent deformation, then tears (timber, metal): PhysicsBend.h.
    Granular    = 4,    // Flows and piles by internal friction (dry soil, rubble): PhysicsGpuMix.h.
    Fluid       = 8,    // Water.
    Directional = 16,   // Weaker across its grain or bedding. The direction belongs to the piece, not to this table.
};
} // namespace Law

enum class MaterialId : std::uint16_t {
    Granite, Limestone, Sandstone, Marble,
    BrickMasonry, LimeMortar, Glass,
    Oak, Bronze, StructuralSteel,
    DrySoil, Rubble,
    Water,
    Count
};

struct Material {
    const char* name;            // Stable key for data files and logs.
    MaterialId id;
    std::uint32_t law;           // Law flags.
    double density;              // kg/m^3, solid (grain) density.
    double youngModulus;         // Pa
    double compressiveStrength;  // Pa, intact UCS (sigma_ci for rock).
    double tensileStrength;      // Pa
    double yieldStrength;        // Pa, Flexible only; 0 otherwise.
    double frictionAngleDeg;     // Internal friction of the broken / granular state.
    double cohesion;             // Pa, granular state.
    double porosity;             // Void fraction once broken and piled (0..1).
    double hoekBrownMi;          // Hoek-Brown intact constant mi; 0 when not rock.
    double gsi;                  // Default Geological Strength Index; 0 when not rock.
    float across;                // Strength square to the grain or bedding, as a share of that along it; 1 = the same.
    float friction;              // Sliding, dry, against itself.
    float restitution;           // Speed after a bounce over the speed before, at some m/s.
    bool reviewed;               // Signed off by the project owner.
};

// Sources for magnitudes (accessed 2026-12-18):
//  - Rock mi / GSI: Hoek, Carranza-Torres, Corkum, "Hoek-Brown failure
//    criterion - 2002 edition" and its mi tables.
//  - Other rows: common engineering handbook magnitudes. Pending review.
inline constexpr Material kMaterials[] = {
    //  name            id                           law                                 rho     E          UCS         tensile    yield      phi   c          n     mi   GSI across fric. rest. reviewed
    {"granite",         MaterialId::Granite,         Law::Brittle | Law::Directional,    2650.0, 50 * GPa,  150 * MPa,  10 * MPa,  0,         40.0, 0,         0.38, 32.0, 70, .75f, 0.60f, 0.35f, false},
    {"limestone",       MaterialId::Limestone,       Law::Brittle | Law::Directional,    2600.0, 40 * GPa,  90 * MPa,   6 * MPa,   0,         38.0, 0,         0.38, 9.0,  65, .70f, 0.60f, 0.30f, false},
    {"sandstone",       MaterialId::Sandstone,       Law::Brittle | Law::Directional,    2300.0, 15 * GPa,  60 * MPa,   4 * MPa,   0,         36.0, 0,         0.36, 17.0, 60, .60f, 0.62f, 0.25f, false},
    {"marble",          MaterialId::Marble,          Law::Brittle | Law::Directional,    2700.0, 50 * GPa,  110 * MPa,  8 * MPa,   0,         38.0, 0,         0.38, 9.0,  70, .80f, 0.55f, 0.35f, false},
    {"brick_masonry",   MaterialId::BrickMasonry,    Law::Brittle | Law::Directional,    1900.0, 5 * GPa,   10 * MPa,   0.5 * MPa, 0,         37.0, 0,         0.40, 0,    0,  .55f, 0.62f, 0.20f, false},
    {"lime_mortar",     MaterialId::LimeMortar,      Law::Brittle,                       1700.0, 1 * GPa,   2 * MPa,    0.2 * MPa, 0,         34.0, 0,         0.40, 0,    0,   1.f, 0.60f, 0.10f, false},
    {"glass",           MaterialId::Glass,           Law::Brittle,                       2500.0, 70 * GPa,  1000 * MPa, 40 * MPa,  0,         30.0, 0,         0.45, 0,    0,   1.f, 0.40f, 0.45f, false},
    {"oak",             MaterialId::Oak,             Law::Flexible | Law::Directional,   750.0,  12 * GPa,  50 * MPa,   90 * MPa,  40 * MPa,  30.0, 0,         0.55, 0,    0,  .06f, 0.40f, 0.30f, false},
    {"bronze",          MaterialId::Bronze,          Law::Flexible,                      8800.0, 110 * GPa, 350 * MPa,  350 * MPa, 140 * MPa, 30.0, 0,         0.50, 0,    0,   1.f, 0.35f, 0.40f, false},
    {"structural_steel",MaterialId::StructuralSteel, Law::Flexible,                      7850.0, 200 * GPa, 430 * MPa,  430 * MPa, 275 * MPa, 30.0, 0,         0.50, 0,    0,   1.f, 0.42f, 0.45f, false},
    {"dry_soil",        MaterialId::DrySoil,         Law::Granular,                      2650.0, 50 * 1e6,  0,          0,         0,         33.0, 5 * kPa,   0.40, 0,    0,   1.f, 0.60f, 0.05f, false},
    {"rubble",          MaterialId::Rubble,          Law::Granular,                      2650.0, 200 * 1e6, 0,          0,         0,         40.0, 0,         0.38, 0,    0,   1.f, 0.70f, 0.10f, false},
    {"water",           MaterialId::Water,           Law::Fluid,                         1000.0, 2.2 * GPa, 0,          0,         0,         0.0,  0,         0.0,  0,    0,   1.f, 0.00f, 0.00f, false},
};
static_assert(sizeof(kMaterials) / sizeof(kMaterials[0]) == static_cast<std::size_t>(MaterialId::Count),
              "kMaterials must have exactly one row per MaterialId");

constexpr const Material& Get(MaterialId id) { return kMaterials[static_cast<std::size_t>(id)]; }

// Rows must be in enum order so Get() is a plain index.
constexpr bool TableInEnumOrder() {
    for (std::size_t i = 0; i < static_cast<std::size_t>(MaterialId::Count); ++i)
        if (static_cast<std::size_t>(kMaterials[i].id) != i) return false;
    return true;
}
static_assert(TableInEnumOrder(), "kMaterials rows must follow MaterialId order");

// Linear search by stable name for data files. Not for per-frame use.
inline const Material* FindByName(const char* name) {
    for (const auto& m : kMaterials)
        if (std::strcmp(m.name, name) == 0) return &m;
    return nullptr;
}

} // namespace Phys
