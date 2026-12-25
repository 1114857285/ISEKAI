#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_WORLD_ABI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_WORLD_ABI

#include "legion_resident_projectile_body_abi.hlsli"

static const uint ProjectileWorldFallbackBackend = 1u;
static const uint ProjectileWorldTerrainAbsent = 0u;
static const uint ProjectileWorldTerrainFlatZero = 1u;
static const uint ProjectileWorldTrigger = 1u;
static const uint ProjectileWorldStatic = 0u;
static const uint ProjectileWorldBox = 0u;
static const uint ProjectileWorldHeightField = 3u;
static const uint ProjectileWorldGround = 0u;
static const uint ProjectileWorldStaticLayer = 0u;
static const uint ProjectileWorldRoleMask = 0x33u; // Ground, Wall, Kinematic, DynamicPlaceholder
static const uint ProjectileWorldAllLayers = 0xffffffffu;
static const uint ProjectileWorldCoverLayers = 0x03u; // WorldStatic | WorldDynamic

struct ProjectileWorldCatalog { // t2, 48 B, one immutable step/visit snapshot
    uint revision, bodyCount, terrainMode, backend;
    uint stepLo, stepHi, phaseToken, complete;
    uint visitLo, visitHi, epoch, reserved;
};

struct ProjectileWorldBody { // t3, 64 B, exact published dense native order
    float3 center; uint role;
    float3 nativeHalf; uint layer; // exact mSweepBodyBounds[i].halfExtents
    uint ownerLo, ownerHi, bodyType, shape;
    uint ordinal, flags, revision, reserved;
};

struct ProjectileWorldTerrain { // t4, 48 B, exactly one descriptor when terrain is submitted
    float3 origin; uint sampleCount;
    float spacing; uint ownerLo, ownerHi, layer;
    float flatSample; uint revision, flags, reserved;
    // Exporter uses this only after checking every resident height sample is
    // +0, with native supportsFallbackCharacters and orientedStaticGround off.
    // Nonflat, oriented or different backend terrain leaves catalog unavailable.
};

struct ProjectileWorldActorScope { // t9, 32 B, exact native deployed-root result
    uint entity, generation, actorRevision, deployed;
    uint stepLo, stepHi, phaseToken, reserved;
};

static const uint ProjectileWorldBadCatalog = 0u;
static const uint ProjectileWorldMiss = 1u;
static const uint ProjectileWorldHit = 2u;
static const uint ProjectileWorldNoShaft = 3u; // native travel <= 1e-5 m skips shaft ray
static const uint ProjectileWorldBadFlight = 4u;
static const uint ProjectileWorldUnsupportedBody = 5u;
static const uint ProjectileWorldUnsupportedTerrain = 6u;
static const uint ProjectileWorldInvalidRay = 7u;

struct ProjectileWorldResult { // u0 shaft, 128 B
    ProjectileSelectCandidate candidate; // only status Hit, source ordinal 0
    float3 position; uint status;
    float3 normal; uint bodyOrdinal;
    float travelMeters; uint role, shape, reserved;
};

#endif
