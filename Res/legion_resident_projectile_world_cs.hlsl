#include "legion_resident_actor_state.hlsli"
#include "legion_resident_projectile_world_abi.hlsli"
#include "legion_resident_projectile_world_math.hlsli"

// Separate entry points/box loops: ShaftMain produces a nearest world prefix
// in original order; AccessMain solves the ray to the exact hurtbox center.
// Bind only barrier-published immutable inputs for this fixed-step phase.
// Compact zero or one world candidate BEFORE actor slots and only then mark
// the selection query published. A stale/unsupported result is not clearance.
#ifdef LEGION_PROJECTILE_INTENT_WORLD
cbuffer ProjectileIntentDispatch : register(b0) {
#else
cbuffer ProjectileWorldDispatch : register(b0) {
#endif
    uint rowBase, rowCount, stepLo, stepHi;
    uint phaseToken, worldRevision, visitLo, visitHi;
    uint epoch, catalogIndex, reservedDispatch0, reservedDispatch1;
};

#ifdef LEGION_PROJECTILE_INTENT_WORLD
StructuredBuffer<ProjectileWorldCatalog> worldCatalogs : register(t6);
StructuredBuffer<ProjectileWorldBody> worldBodies : register(t7);
StructuredBuffer<ProjectileWorldTerrain> worldTerrain : register(t8);
#else
StructuredBuffer<ProjectileBodySegment> worldSegments : register(t0);
StructuredBuffer<ProjectileBodyJob> accessJobs : register(t1);
StructuredBuffer<ProjectileWorldCatalog> worldCatalogs : register(t2);
StructuredBuffer<ProjectileWorldBody> worldBodies : register(t3);
StructuredBuffer<ProjectileWorldTerrain> worldTerrain : register(t4);
StructuredBuffer<MotionResult> accessMotion : register(t5);
StructuredBuffer<ResidentActor> accessResidents : register(t6);
StructuredBuffer<ProjectileBodyShape> accessShapes : register(t7);
StructuredBuffer<ProjectileSelectActor> accessCombatActors : register(t8);
StructuredBuffer<ProjectileWorldActorScope> accessActorScopes : register(t9);
RWStructuredBuffer<ProjectileWorldResult> shaftResults : register(u0);
RWStructuredBuffer<ProjectileBodyAccess> accessResults : register(u1);
#endif

static const uint ProjectileWorldNoOrdinal = 0xffffffffu;
static const uint ProjectileWorldMaxDenseBodies = 4096u;
static const float ProjectileWorldFloatMax = 3.402823466e+38f;

bool ProjectileWorldCurrent(ProjectileSelectKey key) {
    return key.entity != 0u && phaseToken != 0u && worldRevision != 0u && epoch != 0u &&
        key.stepLo == stepLo && key.stepHi == stepHi && key.phaseToken == phaseToken && key.worldRevision == worldRevision &&
        reservedDispatch0 == 0u && reservedDispatch1 == 0u;
}

bool ProjectileWorldLoadCatalog(out ProjectileWorldCatalog catalog) {
    catalog = (ProjectileWorldCatalog)0;
    uint catalogsN, bodiesN, stride;
    worldCatalogs.GetDimensions(catalogsN, stride);
    worldBodies.GetDimensions(bodiesN, stride);
    if (catalogIndex >= catalogsN) return false;
    catalog = worldCatalogs[catalogIndex];
    return catalog.revision == worldRevision && catalog.stepLo == stepLo && catalog.stepHi == stepHi &&
        catalog.phaseToken == phaseToken && catalog.visitLo == visitLo && catalog.visitHi == visitHi && catalog.epoch == epoch &&
        catalog.complete == 1u && catalog.backend == ProjectileWorldFallbackBackend && catalog.reserved == 0u &&
        catalog.bodyCount <= bodiesN && catalog.bodyCount <= ProjectileWorldMaxDenseBodies;
}

bool ProjectileWorldIgnored(uint2 owner, uint source, uint target) {
    return owner.y == 0u && ((source != 0u && owner.x == source) || (target != 0u && owner.x == target));
}

struct ProjectileWorldContact {
    float3 position, normal;
    float meters;
    uint kind, role, shape, ordinal;
    uint2 owner;
};

uint TraceProjectileWorld(ProjectileWorldCatalog catalog, float3 origin, float3 requestedDirection,
    float range, uint layers, uint source, uint excludeTarget, out ProjectileWorldContact hit) {
    hit = (ProjectileWorldContact)0;
    hit.meters = ProjectileWorldFloatMax;
    hit.ordinal = ProjectileWorldNoOrdinal;
    const float3 direction = LegionWorldRayDirection(requestedDirection);
    if (!all(isfinite(direction)) || !all(isfinite(LegionWorldRayPoint(origin, direction, range)))) return ProjectileWorldInvalidRay;

    // Relative native order. The export compacts only roles that neither ray
    // could ever read; OrderedBodyBlocks never reorders the surviving hits.
    [loop]
    for (uint ordinal = 0u; ordinal < catalog.bodyCount; ++ordinal) {
        const ProjectileWorldBody body = worldBodies[ordinal];
        if (body.ordinal != ordinal || body.revision != worldRevision || body.role > 5u || body.layer > 7u ||
            (body.flags & ~ProjectileWorldTrigger) != 0u || body.reserved != 0u) return ProjectileWorldBadCatalog;
        if (!(ProjectileWorldRoleMask & (1u << body.role)) || !(layers & (1u << body.layer)) ||
            (body.flags & ProjectileWorldTrigger) || ProjectileWorldIgnored(uint2(body.ownerLo, body.ownerHi), source, excludeTarget)) continue;
        if (body.bodyType > 2u || body.shape > 2u ||
            !all(isfinite(body.center)) || !all(isfinite(body.nativeHalf)) || any(body.nativeHalf <= 0.f) ||
            !all(isfinite(body.center - body.nativeHalf)) || !all(isfinite(body.center + body.nativeHalf)))
            return ProjectileWorldUnsupportedBody;
        float meters;
        float3 normal;
        if (LegionWorldRayBox(origin, direction, range, body.center, body.nativeHalf, meters, normal) && meters < hit.meters) {
            hit.kind = ProjectileCandidateSolid;
            hit.meters = meters;
            hit.position = LegionWorldRayPoint(origin, direction, meters);
            hit.normal = normal;
            hit.role = body.role;
            hit.shape = body.shape;
            hit.ordinal = ordinal;
            hit.owner = uint2(body.ownerLo, body.ownerHi);
        }
    }

    if (catalog.terrainMode != ProjectileWorldTerrainAbsent) {
        uint terrainsN, stride;
        worldTerrain.GetDimensions(terrainsN, stride);
        if (catalog.terrainMode != ProjectileWorldTerrainFlatZero || catalogIndex >= terrainsN) return ProjectileWorldUnsupportedTerrain;
        const ProjectileWorldTerrain terrain = worldTerrain[catalogIndex];
        if (terrain.revision != worldRevision || terrain.flags != 0u || terrain.reserved != 0u ||
            terrain.layer != ProjectileWorldStaticLayer || !all(isfinite(terrain.origin)) ||
            asuint(terrain.origin.y) != 0u || asuint(terrain.flatSample) != 0u ||
            terrain.sampleCount < 3u || terrain.sampleCount > 4096u || !isfinite(terrain.spacing) || !(terrain.spacing > .0001f) ||
            !isfinite(terrain.spacing * 2.f) || !(range / max(terrain.spacing, .25f) < 4294967040.f) ||
            !(range <= ProjectileWorldFloatMax / 256.f)) return ProjectileWorldUnsupportedTerrain;
        if ((layers & (1u << terrain.layer)) && !ProjectileWorldIgnored(uint2(terrain.ownerLo, terrain.ownerHi), source, excludeTarget)) {
            float meters;
            float3 position, normal;
            if (LegionWorldRayZeroTerrain(origin, direction, range, terrain.origin.xz, terrain.spacing, terrain.sampleCount,
                meters, position, normal) && meters < hit.meters) {
                hit.kind = ProjectileCandidateTerrain;
                hit.meters = meters;
                hit.position = position;
                hit.normal = normal;
                hit.role = ProjectileWorldGround;
                hit.shape = ProjectileWorldHeightField;
                hit.ordinal = ProjectileWorldNoOrdinal;
                hit.owner = uint2(terrain.ownerLo, terrain.ownerHi);
            }
        }
    }

    return hit.kind == 0u ? ProjectileWorldMiss : ProjectileWorldHit;
}

// Both body and shield authorize contact against the same immutable world.
// The 10 micrometer degenerate ray is a known native rejection, not missing
// geometry. Unknown catalog/shape/terrain must never be treated as clear.
uint TraceProjectileWorldCover(ProjectileWorldCatalog catalog, float3 origin, float3 endpoint,
    uint source, uint target) {
    const precise float3 delta = endpoint - origin;
    const precise float sq = LegionWorldLengthSq(delta);
    if (!isfinite(sq) || sq <= 1.e-10f) return ProjectileBodyAccessBlocked;
    const precise float range = sqrt(sq);
    const precise float3 requestedDirection = delta / range;
    ProjectileWorldContact hit;
    const uint status = TraceProjectileWorld(catalog, origin, requestedDirection, range,
        ProjectileWorldCoverLayers, source, target, hit);
    if (status == ProjectileWorldMiss) return ProjectileBodyAccessClear;
    if (status == ProjectileWorldHit) return ProjectileBodyAccessBlocked;
    return 0u;
}

#ifndef LEGION_PROJECTILE_INTENT_WORLD
uint SolveProjectileShaft(ProjectileBodySegment segment, inout ProjectileWorldResult result) {
    if (!ProjectileWorldCurrent(segment.key) || !(segment.flags & ProjectileBodyOriginalMode) || segment.sourceOwner == 0u ||
        (segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) != 0u ||
        !all(isfinite(segment.start)) || !all(isfinite(segment.end))) return ProjectileWorldBadFlight;
    ProjectileWorldCatalog catalog;
    if (!ProjectileWorldLoadCatalog(catalog)) return ProjectileWorldBadCatalog;

    const precise float3 delta = segment.end - segment.start;
    const precise float sq = LegionWorldLengthSq(delta);
    if (!isfinite(sq)) return ProjectileWorldInvalidRay;
    const precise float range = sq > 0.f ? sqrt(sq) : 0.f;
    result.travelMeters = range;
    if (!(range > 1.e-5f)) return ProjectileWorldNoShaft;
    const precise float inverseRange = 1.f / range;
    const precise float3 requestedDirection = delta * inverseRange; // shaft uses multiply, unlike cover direct div
    ProjectileWorldContact hit;
    const uint status = TraceProjectileWorld(catalog, segment.start, requestedDirection, range, ProjectileWorldAllLayers, segment.sourceOwner, 0u, hit);
    if (status == ProjectileWorldHit) {
        result.candidate.kind = hit.kind;
        result.candidate.subjectLo = hit.owner.x;
        result.candidate.subjectHi = hit.owner.y;
        result.candidate.worldMeters = hit.meters;
        result.position = hit.position;
        result.normal = hit.normal;
        result.bodyOrdinal = hit.ordinal;
        result.role = hit.role;
        result.shape = hit.shape;
    }
    return status;
}

uint SolveProjectileAccess(ProjectileBodyJob job, inout ProjectileBodyAccess result) {
    if (!ProjectileWorldCurrent(job.key) || job.flags != ProjectileBodyPairEligible || job.reserved != 0u || job.actorEntity == 0u) return 0u;

    uint segN, combatN, shapesN, motionN, residentN, scopesN, stride;
    worldSegments.GetDimensions(segN, stride);
    accessCombatActors.GetDimensions(combatN, stride);
    accessShapes.GetDimensions(shapesN, stride);
    accessMotion.GetDimensions(motionN, stride);
    accessResidents.GetDimensions(residentN, stride);
    accessActorScopes.GetDimensions(scopesN, stride);
    if (job.flightOrdinal >= segN || job.actorOrdinal >= combatN || job.actorOrdinal >= shapesN ||
        job.actorOrdinal >= scopesN || job.motionIndex >= motionN || job.residentIndex >= residentN) return 0u;
    const ProjectileBodySegment segment = worldSegments[job.flightOrdinal];
    const ProjectileSelectActor combat = accessCombatActors[job.actorOrdinal];
    const ProjectileBodyShape shape = accessShapes[job.actorOrdinal];
    const MotionResult motion = accessMotion[job.motionIndex];
    const ResidentActor actor = accessResidents[job.residentIndex];
    const ProjectileWorldActorScope scope = accessActorScopes[job.actorOrdinal];
    if (!ProjectileSelectSameKey(segment.key, job.key) || segment.segmentRevision != job.segmentRevision ||
        !(segment.flags & ProjectileBodyOriginalMode) || segment.sourceOwner == 0u || job.actorEntity == segment.sourceOwner ||
        (segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) != 0u ||
        job.sourceOrdinal >= segment.candidateCount || job.candidateRow < segment.candidateBase || job.candidateRow - segment.candidateBase != job.sourceOrdinal ||
        combat.entity != job.actorEntity || combat.generation != job.actorGeneration || combat.revision != job.actorRevision ||
        combat.stepLo != stepLo || combat.stepHi != stepHi || combat.phaseToken != phaseToken ||
        (combat.flags & (ProjectileActorKnown | ProjectileActorEligible)) != (ProjectileActorKnown | ProjectileActorEligible) ||
        (combat.flags & ~(ProjectileActorKnown | ProjectileActorEligible | ProjectileActorGuardEligible)) != 0u ||
        scope.entity != job.actorEntity || scope.generation != job.actorGeneration || scope.actorRevision != job.actorRevision ||
        scope.stepLo != stepLo || scope.stepHi != stepHi || scope.phaseToken != phaseToken || scope.deployed != 1u || scope.reserved != 0u ||
        motion.entity != job.actorEntity || motion.generation != job.actorGeneration || !(motion.flags & 0x80000000u) ||
        actor.entity != job.actorEntity || actor.generation != job.actorGeneration || any(actor.simStep != uint2(stepLo, stepHi)) ||
        actor.visitLo != visitLo || actor.visitHi != visitHi || actor.epoch != epoch ||
        shape.entity != job.actorEntity || shape.generation != job.actorGeneration || shape.revision != job.actorRevision ||
        shape.flags != ProjectileBodyNativeSoldierBounds || shape.reserved0 != 0u || shape.reserved1 != 0u || shape.reserved2 != 0u ||
        any(asuint(motion.root) != asuint(actor.root)) || any(asuint(motion.root) != asuint(actor.lastNativePostMotor))) return 0u;

    const precise float3 endpoint = motion.root + shape.nativeWorldOffset;
    if (!all(isfinite(segment.start)) || !all(isfinite(endpoint))) return 0u;
    result.origin = segment.start;
    result.endpoint = endpoint;
    result.sourceOwner = segment.sourceOwner;

    ProjectileWorldCatalog catalog;
    if (!ProjectileWorldLoadCatalog(catalog)) return 0u;
    const precise float sq = LegionWorldLengthSq(endpoint - segment.start);
    if (!isfinite(sq) || sq <= 1.e-10f) return 0u; // native Invalid never grants access
    return TraceProjectileWorldCover(catalog, segment.start, endpoint, segment.sourceOwner, job.actorEntity);
}

[numthreads(64, 1, 1)]
void ShaftMain(uint3 id : SV_DispatchThreadID) {
    uint segN, outN, stride;
    worldSegments.GetDimensions(segN, stride);
    shaftResults.GetDimensions(outN, stride);
    if (id.x >= rowCount || rowBase >= segN || id.x >= segN - rowBase || rowBase >= outN || id.x >= outN - rowBase) return;
    const uint row = rowBase + id.x;
    const ProjectileBodySegment segment = worldSegments[row];
    ProjectileWorldResult result = (ProjectileWorldResult)0;
    result.candidate.key = segment.key;
    result.candidate.flightOrdinal = row;
    result.candidate.segmentRevision = segment.segmentRevision;
    result.bodyOrdinal = ProjectileWorldNoOrdinal;
    const uint status = SolveProjectileShaft(segment, result);
    result.status = status;
    shaftResults[row] = result;
}

[numthreads(64, 1, 1)]
void AccessMain(uint3 id : SV_DispatchThreadID) {
    uint jobN, outN, stride;
    accessJobs.GetDimensions(jobN, stride);
    accessResults.GetDimensions(outN, stride);
    if (id.x >= rowCount || rowBase >= jobN || id.x >= jobN - rowBase) return;
    const ProjectileBodyJob job = accessJobs[rowBase + id.x];
    if (job.candidateRow >= outN) return;
    ProjectileBodyAccess result = (ProjectileBodyAccess)0; // unavailable, not Clear
    result.key = job.key;
    result.flightOrdinal = job.flightOrdinal;
    result.segmentRevision = job.segmentRevision;
    result.actorOrdinal = job.actorOrdinal;
    result.actorRevision = job.actorRevision;
    result.actorEntity = job.actorEntity;
    result.actorGeneration = job.actorGeneration;
    result.sourceOrdinal = job.sourceOrdinal;
    const uint status = SolveProjectileAccess(job, result);
    result.status = status;
    accessResults[job.candidateRow] = result;
}
#endif
