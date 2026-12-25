#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_BODY_ABI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_BODY_ABI

#include "legion_resident_projectile_select_abi.hlsli"

static const uint ProjectileBodyPairEligible = 1u;
static const uint ProjectileBodyOriginalMode = 1u;
static const uint ProjectileBodyWorldComplete = 2u;
static const uint ProjectileBodyFlightMayGuard = 4u;
static const uint ProjectileBodyNativeSoldierBounds = 1u;
static const uint ProjectileBodyAccessClear = 1u;
static const uint ProjectileBodyAccessBlocked = 2u;

struct ProjectileBodyJob { // t0 80 B, one unique actor slot per resident flight chronology
    ProjectileSelectKey key;
    uint flightOrdinal, segmentRevision, sourceOrdinal, candidateRow;
    uint actorOrdinal, motionIndex, residentIndex, actorRevision;
    uint actorEntity, actorGeneration, flags, reserved;
};

struct ProjectileBodySegment { // t1 80 B, GPU flight producer after native flightStep
    ProjectileSelectKey key;
    float3 start; uint segmentRevision;
    float3 end; uint flags;
    float radius; uint candidateBase, candidateCount, sourceOwner;
};

struct ProjectileBodyShape { // t4 64 B, current simple soldier native hurtbox geometry
    float3 nativeWorldOffset; uint entity;
    float3 localHalf; uint generation;
    float3 scale; uint revision;
    uint flags, reserved0, reserved1, reserved2;
    // Offset is precisely native TransformLocalOffsetToWorld(localCenter),
    // tagged with the matching actor revision. Do not recompute approximate
    // trig/quaternion here. Native half extents are abs(localHalf*scale), not
    // expanded by orientation. Mesh/capsule weapon collision is unsupported.
};

struct ProjectileBodyAccess { // t6 96 B, device-produced native cover ray receipt
    ProjectileSelectKey key;
    float3 origin; uint sourceOwner;
    float3 endpoint; uint status;
    uint flightOrdinal, segmentRevision, actorOrdinal, actorRevision;
    uint actorEntity, actorGeneration, sourceOrdinal, reserved;
    // This is a separate ray from the actual shaft world-impact ray. It must
    // follow CombatWorldObstruction::Query's source/target owner exclusions,
    // layer/role filters, initial-overlap rule, and query-availability gate.
};

// Invalid high bit is deliberately rejected by the unmodified selection kernel
// as BadSample. Low bits retain why this actor record cannot be authoritative.
static const uint ProjectileBodyUnavailable = 0x80000000u;
static const uint ProjectileBodyBadRecord = 1u;
static const uint ProjectileBodyBadFlight = 2u;
static const uint ProjectileBodyStaleActor = 3u;
static const uint ProjectileBodyUnsupportedWorld = 4u;
static const uint ProjectileBodyUnsupportedGuard = 5u;
static const uint ProjectileBodyUnsupportedPose = 6u;
static const uint ProjectileBodyUnknownAccess = 7u;
static const uint ProjectileBodyHit = 8u;

#endif
