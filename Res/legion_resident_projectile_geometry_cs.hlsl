#include "legion_resident_actor_state.hlsli"
#define LEGION_PROJECTILE_GEOMETRY_BUILD
#include "legion_resident_projectile_geometry.hlsli"

// Same 48-byte constants as the current world catalog and ordered sample
// passes. rowBase/rowCount describe the addressed slice of actor ordinals.
cbuffer ProjectileWorldDispatch : register(b0) {
    uint rowBase, rowCount, stepLo, stepHi;
    uint phaseToken, worldRevision, visitLo, visitHi;
    uint epoch, catalogIndex, reservedDispatch0, reservedDispatch1;
};

StructuredBuffer<LegionProjectileGeometrySeed> projectileGeometrySeeds : register(t0);
StructuredBuffer<MotionResult> projectileGeometryMotion : register(t1);
StructuredBuffer<ResidentActor> projectileGeometryResidents : register(t2);
RWStructuredBuffer<LegionProjectileGeometryRow> projectileGeometryRows : register(u0);
RWStructuredBuffer<uint> projectileGeometryAudit : register(u1);

static const uint LegionGeometryMotionAuditMatch = 1u << 31;

uint LegionProjectileGeometryPose(LegionProjectileGeometrySeed seed, uint2 step, uint2 visit, uint requestedEpoch,
    out float3 deviceRoot, out uint life, out uint poseFlags) {
    deviceRoot = 0.0f;
    life = 0u;
    poseFlags = 0u;
    uint reason = LegionGeometryNoHostBinding;
    uint motionN, residentN, motionStride, residentStride;
    projectileGeometryMotion.GetDimensions(motionN, motionStride);
    projectileGeometryResidents.GetDimensions(residentN, residentStride);
    if (seed.motionIndex != 0xffffffffu && seed.residentIndex != 0xffffffffu) {
        if (motionStride != 32u || seed.motionIndex >= motionN) reason = LegionGeometryMotionIndexRange;
        else if (residentStride != 80u || seed.residentIndex >= residentN) reason = LegionGeometryResidentIndexRange;
        else {
            const MotionResult motion = projectileGeometryMotion[seed.motionIndex];
            const ResidentActor resident = projectileGeometryResidents[seed.residentIndex];
            if (!seed.entity || !seed.generation || motion.entity != seed.entity || motion.generation != seed.generation)
                reason = LegionGeometryMotionIdentity;
            else if (resident.entity != seed.entity || resident.generation != seed.generation || resident.life == 0xffffffffu)
                reason = LegionGeometryResidentIdentity;
            else if (any(resident.simStep != step)) reason = LegionGeometryStepMismatch;
            else if (any(uint2(resident.visitLo, resident.visitHi) != visit)) reason = LegionGeometryVisitMismatch;
            else if (resident.epoch != requestedEpoch) reason = LegionGeometryEpochMismatch;
            else if (motion.flags & ResidentBodyPassiveUnavailable) reason = LegionGeometryParityMissing;
            else if (!LegionGeometryFinite(motion.root)) reason = LegionGeometryNonFiniteRoot;
            else if (any(asuint(motion.root) != asuint(resident.root))) reason = LegionGeometryResidentRootBits;
            else {
                deviceRoot = motion.root;
                life = resident.life;
                poseFlags = LegionGeometryBoundPose;
                if (!(motion.flags & LegionGeometryMotionAuditMatch)) reason = LegionGeometryParityMissing;
                else if (!LegionGeometryFinite(seed.root) || any(asuint(motion.root) != asuint(seed.root)) ||
                    any(asuint(motion.root) != asuint(resident.lastNativePostMotor))) reason = LegionGeometryNativeRootBits;
                else {
                    poseFlags |= LegionGeometryExactRoot;
                    reason = LegionGeometryPoseBound;
                }
            }
        }
    }
    return reason;
}

void BuildProjectileGeometry(LegionProjectileGeometrySeed seed, inout LegionProjectileGeometryRow row) {
    row.reason = LegionProjectileGeometryPose(seed, row.step, row.visit, row.epoch, row.root, row.life, row.flags);
    // Bounds and exact witness are independent: a displaced device root can
    // produce valid geometry without establishing native parity, and an exact
    // bound pose may still be suitable for a separately certified guard/LOS.
    if (row.flags & LegionGeometryBoundPose) {
        const uint shapeReason = LegionProjectileGeometryBounds(seed, row.root, row.center, row.half, row.cells);
        if (shapeReason == LegionGeometryPoseBound) {
            row.flags |= LegionGeometryReady;
            if (all(row.cells == seed.cells)) row.flags |= LegionGeometryCellParity;
        }
        if (row.reason == LegionGeometryPoseBound) row.reason = shapeReason;
    }
}

[numthreads(64, 1, 1)]
void ProjectileGeometryMain(uint3 id : SV_DispatchThreadID) {
    if (id.x >= rowCount) return;
    const uint ordinal = rowBase + id.x;
    uint outN, outStride, seedsN, seedsStride;
    projectileGeometryRows.GetDimensions(outN, outStride);
    if (ordinal < rowBase || ordinal >= outN || outStride != 112u) return;
    projectileGeometrySeeds.GetDimensions(seedsN, seedsStride);

    LegionProjectileGeometryRow row = (LegionProjectileGeometryRow)0;
    row.actorOrdinal = ordinal;
    row.residentIndex = 0xffffffffu;
    row.reason = LegionGeometryInvalidDispatch;
    row.step = uint2(stepLo, stepHi);
    row.visit = uint2(visitLo, visitHi);
    row.epoch = epoch;
    row.revision = worldRevision;
    row.phaseToken = phaseToken;
    if (ordinal < seedsN && seedsStride == 96u && phaseToken && worldRevision && epoch &&
        (visitLo || visitHi) && !reservedDispatch0 && !reservedDispatch1) {
        const LegionProjectileGeometrySeed seed = projectileGeometrySeeds[ordinal];
        row.entity = seed.entity;
        row.generation = seed.generation;
        row.residentIndex = seed.residentIndex;
        BuildProjectileGeometry(seed, row);
    }
    projectileGeometryRows[ordinal] = row;
    uint auditN, auditStride;
    projectileGeometryAudit.GetDimensions(auditN, auditStride);
    if (auditN > 71u && auditStride == 4u) {
        InterlockedAdd(projectileGeometryAudit[66], 1u);
        if (row.flags & LegionGeometryReady) {
            InterlockedAdd(projectileGeometryAudit[67], 1u);
            if (row.flags & LegionGeometryExactRoot) InterlockedAdd(projectileGeometryAudit[68], 1u);
            if (!(row.flags & LegionGeometryCellParity)) {
                InterlockedAdd(projectileGeometryAudit[69], 1u);
                if (row.flags & LegionGeometryExactRoot) InterlockedAdd(projectileGeometryAudit[70], 1u);
            }
        }
        if (!(row.flags & LegionGeometryBoundPose)) InterlockedAdd(projectileGeometryAudit[71], 1u);
    }
}
