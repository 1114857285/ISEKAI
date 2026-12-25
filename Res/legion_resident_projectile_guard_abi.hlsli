#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_GUARD_ABI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_GUARD_ABI

#include "legion_resident_projectile_select_abi.hlsli"

static const uint ProjectileGuardPlateReady = 1u;
static const uint ProjectileGuardStandard = 0u;
static const uint ProjectileGuardTimber = 1u;
static const uint ProjectileGuardUnavailable = 0u;
static const uint ProjectileGuardMiss = 1u;
static const uint ProjectileGuardHit = 2u;
static const uint ProjectileGuardCoverDenied = 0xffffffffu;

struct ProjectileGuardPlate { // StructuredBuffer stride 176; see LegionResidentProjectileGuardAbi.h
    ProjectileSelectKey key;
    float4 worldToSocket[4]; // actual DirectXMath row-major inverse matrix rows
    float3 capturedRoot; uint flags;
    float2 facingXZ, incomingXZ;
    float scale, facingLength, incomingLength; uint shape;
    uint actorEntity, actorGeneration, actorRevision, actorOrdinal;
    uint flightOrdinal, segmentRevision, sourceOrdinal, coverSourceOwner;
};

#endif
