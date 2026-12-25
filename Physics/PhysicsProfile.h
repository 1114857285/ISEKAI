#pragma once
// AI_NAV_PHYSICS_PROFILE
// Two physics profiles, chosen once per map at load time by battlefield
// scale, map scale and gameplay. Same code, same material table and the
// same ledger; only resolution, layer-transition timing and budgets
// differ. Nothing switches inside a map.
//
// AI_NAV_PHYSICS_EXTEND: a new profile is a new constexpr instance below
// plus one map entry that names it. Solvers read fields, never the name.

#include "PhysicsErosion.h"

namespace Phys {

enum class OffscreenMode : unsigned char {
    Simulate,     // Run the real solver everywhere.
    PredictStep,  // AI predicts the next state(s) out of view.
    PredictFinal, // AI jumps straight to the settled result out of view.
};

struct Profile {
    const char* name;
    // Resolution
    float voxelSize;            // m, structure lattice
    float granularParticle;     // m, MPM particle spacing
    float waterCell;            // m, shallow-water grid
    // Layer transitions (block -> granular)
    float settleSeconds;        // a block at rest this long may join the granular pile
    unsigned buriedNeighbours;  // contacts needed to count as buried
    float minBlockSize;         // m, blocks smaller than this go granular at once
    // Deformation
    float minFlexibleMember;    // m, Flexible members shorter than this stay rigid
    // Water
    unsigned maxFlipZones;      // local 3D FLIP regions alive at once
    // GPU budgets per frame, ms (checked by the bench, not enforced yet)
    float budgetBlocks, budgetGranular, budgetWater, budgetAi;
    OffscreenMode offscreen;
    Erosion::SoilKind soil;     // ground erosion thresholds (PhysicsErosion.h)
};

// Giant battles, Crown City, mountain-scale destruction.
inline constexpr Profile kSpectacle{
    "spectacle", 1.0f, 0.5f, 1.0f,
    0.5f, 6, 0.6f,
    2.0f,
    2,
    2.0f, 1.5f, 1.0f, 0.5f,
    OffscreenMode::PredictFinal,
    Erosion::SoilKind::Loam,
};

// Human-scale combat, interiors, streets.
inline constexpr Profile kFine{
    "fine", 0.25f, 0.12f, 0.5f,
    1.0f, 10, 0.15f,
    0.5f,
    1,
    2.0f, 1.0f, 1.0f, 0.5f,
    OffscreenMode::PredictStep,
    Erosion::SoilKind::Clay,
};

} // namespace Phys
