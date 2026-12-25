#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_GEOMETRY_HLSLI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_GEOMETRY_HLSLI

static const uint LegionGeometrySeedShape = 1u, LegionGeometrySeedShield = 2u;
static const uint LegionGeometryReady = 1u, LegionGeometryExactRoot = 2u, LegionGeometryCellParity = 4u,
    LegionGeometryBoundPose = 8u;
static const uint LegionGeometryPoseBound = 0u, LegionGeometryNoHostBinding = 1u,
    LegionGeometryMotionIndexRange = 2u, LegionGeometryResidentIndexRange = 3u,
    LegionGeometryMotionIdentity = 4u, LegionGeometryResidentIdentity = 5u,
    LegionGeometryStepMismatch = 6u, LegionGeometryVisitMismatch = 7u, LegionGeometryEpochMismatch = 8u,
    LegionGeometryParityMissing = 9u, LegionGeometryNonFiniteRoot = 10u,
    LegionGeometryResidentRootBits = 11u, LegionGeometryNativeRootBits = 12u,
    LegionGeometryShapeUnavailable = 13u, LegionGeometryShapeNumeric = 14u, LegionGeometryInvalidDispatch = 15u;

struct LegionProjectileGeometrySeed { // 96 B
    float3 root; uint entity;
    float3 offset; uint generation;
    float3 half; uint motionIndex;
    float3 scale; uint residentIndex;
    float2 shieldCenterXZ; float shieldRadius; uint flags;
    int4 cells;
};

struct LegionProjectileGeometryRow { // 112 B
    float3 root; uint entity;
    float3 center; uint generation;
    float3 half; uint flags;
    int4 cells;
    uint life, residentIndex, actorOrdinal, reason;
    uint2 step, visit;
    uint epoch, revision, phaseToken, reserved;
};

#ifdef LEGION_PROJECTILE_GEOMETRY_BUILD
#include "legion_resident_projectile_cell_order.hlsli"

bool LegionGeometryFinite(float x) { return (asuint(x) & 0x7f800000u) != 0x7f800000u; }
bool LegionGeometryFinite(float2 x) { return all((asuint(x) & 0x7f800000u) != 0x7f800000u); }
bool LegionGeometryFinite(float3 x) { return all((asuint(x) & 0x7f800000u) != 0x7f800000u); }

uint LegionProjectileGeometryBounds(LegionProjectileGeometrySeed seed, float3 root, out float3 resultCenter,
    out float3 resultHalf, out int4 resultCells) {
    resultCenter = 0.0f;
    resultHalf = 0.0f;
    resultCells = 0;
    uint reason = LegionGeometryShapeUnavailable;
    if ((seed.flags & LegionGeometrySeedShape) && !(seed.flags & ~(LegionGeometrySeedShape | LegionGeometrySeedShield))) {
        reason = LegionGeometryShapeNumeric;
        const precise float3 center = root + seed.offset;
        const precise float3 half = abs(seed.half * seed.scale);
        precise float2 minXZ = center.xz - half.xz, maxXZ = center.xz + half.xz;
        bool valid = LegionGeometryFinite(seed.offset) && LegionGeometryFinite(seed.half) && all(seed.half >= 0.0f) &&
            LegionGeometryFinite(seed.scale) && LegionGeometryFinite(center) && LegionGeometryFinite(half) &&
            LegionGeometryFinite(minXZ) && LegionGeometryFinite(maxXZ);
        if (valid && (seed.flags & LegionGeometrySeedShield)) {
            // Native already sampled the pose/orientation. Translate the sampled
            // center rigidly with the resident root; avoid even an add at equality.
            const precise float2 rootDelta = root.xz - seed.root.xz;
            const precise float2 shield = all(asuint(root.xz) == asuint(seed.root.xz)) ?
                seed.shieldCenterXZ : seed.shieldCenterXZ + rootDelta;
            const precise float2 shieldMin = shield - seed.shieldRadius;
            const precise float2 shieldMax = shield + seed.shieldRadius;
            valid = LegionGeometryFinite(seed.root) && LegionGeometryFinite(seed.shieldCenterXZ) &&
                LegionGeometryFinite(seed.shieldRadius) && seed.shieldRadius > 0.0f &&
                LegionGeometryFinite(shieldMin) && LegionGeometryFinite(shieldMax);
            minXZ = min(minXZ, shieldMin);
            maxXZ = max(maxXZ, shieldMax);
        }
        LegionProjectileCellRect rect;
        if (valid && LegionProjectileCellTryEnvelope(minXZ, maxXZ, rect)) {
            resultCenter = center;
            resultHalf = half;
            resultCells = int4(rect.minX, rect.minZ, rect.maxX, rect.maxZ);
            reason = LegionGeometryPoseBound;
        }
    }
    return reason;
}
#endif

#endif
