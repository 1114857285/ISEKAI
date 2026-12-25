#include "legion_resident_projectile_intent_abi.hlsli"
#include "legion_resident_projectile_guard_abi.hlsli"
#include "legion_resident_projectile_guard_math.hlsli"
#define LEGION_PROJECTILE_INTENT_WORLD
#include "legion_resident_projectile_world_cs.hlsl"

// Diagnostic join after the actual world, access and body GPU writers. Keep one
// sequential original-order fold per flight. ShaftResult already resolved the
// physical solid/terrain tie in raw meters; it is a seed, not an actor slot.
// The actor slice is intentionally independent of the optional world result.
// No sort, no GPU min across incompatible provenance, no output mutation to
// live health/projectiles. Shield contact checks real cover at its own probe,
// inside this ordered fold, and does not use body cover as a proxy.

StructuredBuffer<ProjectileBodySegment> intentSegments : register(t0);
StructuredBuffer<ProjectileWorldResult> intentShafts : register(t1);
StructuredBuffer<ProjectileIntentSlice> intentSlices : register(t2);
StructuredBuffer<ProjectileBodyJob> intentJobs : register(t3);
StructuredBuffer<ProjectileSelectCandidate> intentBodies : register(t4);
StructuredBuffer<ProjectileSelectActor> intentActors : register(t5);
// t6–t8 are the exact same world resources used by Shaft and Access.
StructuredBuffer<ProjectileGuardPlate> intentPlates : register(t9);
StructuredBuffer<MotionResult> intentMotion : register(t10);
RWStructuredBuffer<ProjectileIntentResult> intentResults : register(u0);

static const uint NoProjectileIntentRow = 0xffffffffu;
static const float ProjectileIntentNoContact = 1.0001f;
static const float ProjectileIntentNoWorld = 3.402823466e+38f;

ProjectileIntentResult InitialIntent(ProjectileBodySegment segment, uint ordinal) {
    ProjectileIntentResult result = (ProjectileIntentResult)0;
    result.selection.key = segment.key;
    result.selection.status = ProjectileSelectBadQuery;
    result.selection.lane = ProjectileLaneRequery;
    result.selection.queryOrdinal = ordinal;
    result.selection.candidateRow = NoProjectileIntentRow;
    result.selection.hitT = ProjectileIntentNoContact;
    result.selection.worldMeters = ProjectileIntentNoWorld;
    result.selection.actorOrdinal = NoProjectileIntentRow;
    result.selection.segmentRevision = segment.segmentRevision;
    result.rejectedSourceOrdinal = NoProjectileIntentRow;
    return result;
}

uint FoldProjectileIntent(ProjectileBodySegment segment, ProjectileIntentSlice slice,
    const ProjectileWorldResult shaft, inout ProjectileIntentResult result) {
    const uint ordinal = result.selection.queryOrdinal;
    if (!ProjectileWorldCurrent(segment.key) || catalogIndex != 0u ||
        segment.key.entity == 0u || segment.key.stepLo != stepLo || segment.key.stepHi != stepHi ||
        segment.key.phaseToken != phaseToken || segment.key.worldRevision != worldRevision || segment.sourceOwner == 0u ||
        !(segment.flags & ProjectileBodyOriginalMode) || !all(isfinite(segment.start)) || !all(isfinite(segment.end)) || !isfinite(segment.radius) ||
        (segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) != 0u)
        return ProjectileSelectBadQuery;
    if (!ProjectileSelectSameKey(segment.key, slice.key) || slice.flightOrdinal != ordinal || slice.segmentRevision != segment.segmentRevision ||
        slice.visitLo != visitLo || slice.visitHi != visitHi || slice.epoch != epoch) return ProjectileSelectStaleFlight;
    if (slice.published != 1u || slice.reserved0 != 0u || slice.reserved1 != 0u || slice.reserved2 != 0u ||
        segment.candidateBase != slice.candidateOffset || segment.candidateCount != slice.candidateCount)
        return ProjectileIntentUnpublished;

    if (!ProjectileSelectSameKey(segment.key, shaft.candidate.key) || shaft.candidate.flightOrdinal != ordinal ||
        shaft.candidate.segmentRevision != segment.segmentRevision) return ProjectileSelectStaleFlight;
    result.shaftStatus = shaft.status;
    if (shaft.reserved != 0u || !isfinite(shaft.travelMeters) || shaft.travelMeters < 0.f) return ProjectileIntentWorldUnavailable;

    uint nextLane = ProjectileLaneContinue;
    uint nextFlags = 0u;
    if (shaft.status == ProjectileWorldHit) {
        if (!(shaft.travelMeters > 1.e-5f) || !isfinite(shaft.candidate.worldMeters) || shaft.candidate.worldMeters < 0.f ||
            (shaft.candidate.kind != ProjectileCandidateSolid && shaft.candidate.kind != ProjectileCandidateTerrain) ||
            shaft.candidate.flags != 0u || shaft.candidate.sourceOrdinal != 0u || shaft.candidate.actorOrdinal != 0u ||
            shaft.candidate.actorRevision != 0u || !all(isfinite(shaft.position)) || !all(isfinite(shaft.normal)))
            return ProjectileIntentWorldUnavailable;
        const precise float travelT = shaft.candidate.worldMeters / shaft.travelMeters;
        result.selection.kind = shaft.candidate.kind == ProjectileCandidateSolid ? ProjectileContactSolid : ProjectileContactTerrain;
        result.selection.subjectLo = shaft.candidate.subjectLo;
        result.selection.subjectHi = shaft.candidate.subjectHi;
        result.selection.worldMeters = shaft.candidate.worldMeters;
        result.selection.hitT = saturate(travelT);
        nextLane = ProjectileLaneWorld;
        nextFlags = ProjectileExpireAfterCommit;
    } else if (shaft.status == ProjectileWorldMiss) {
        if (!(shaft.travelMeters > 1.e-5f) || shaft.candidate.kind != 0u) return ProjectileIntentWorldUnavailable;
    } else if (shaft.status == ProjectileWorldNoShaft) {
        if (shaft.travelMeters > 1.e-5f || shaft.candidate.kind != 0u) return ProjectileIntentWorldUnavailable;
    } else return ProjectileIntentWorldUnavailable;

    uint jobsN, bodyN, actorN, platesN, motionN, stride;
    intentJobs.GetDimensions(jobsN, stride);
    intentBodies.GetDimensions(bodyN, stride);
    intentActors.GetDimensions(actorN, stride);
    intentPlates.GetDimensions(platesN, stride);
    intentMotion.GetDimensions(motionN, stride);
    if (slice.jobOffset > jobsN || slice.candidateCount > jobsN - slice.jobOffset ||
        slice.candidateOffset > bodyN || slice.candidateCount > bodyN - slice.candidateOffset) return ProjectileSelectBadRange;

    [loop]
    for (uint i = 0u; i < slice.candidateCount; ++i) {
        const uint index = slice.candidateOffset + i;
        const ProjectileBodyJob job = intentJobs[slice.jobOffset + i];
        const ProjectileSelectCandidate body = intentBodies[index];
        result.rejectedSourceOrdinal = i;
        result.rejectedFlags = body.flags;
        if (!ProjectileSelectSameKey(segment.key, job.key) || !ProjectileSelectSameKey(segment.key, body.key) ||
            job.flightOrdinal != ordinal || body.flightOrdinal != ordinal ||
            job.segmentRevision != segment.segmentRevision || body.segmentRevision != segment.segmentRevision)
            return ProjectileSelectStaleFlight;
        if (job.sourceOrdinal != i || body.sourceOrdinal != i || job.candidateRow != index || job.actorOrdinal != body.actorOrdinal ||
            job.reserved != 0u || (job.flags & ~ProjectileBodyPairEligible) != 0u || body.kind != ProjectileCandidateActor)
            return ProjectileSelectBadSourceOrder;
        if (body.actorOrdinal >= actorN) return ProjectileSelectBadRange;
        const ProjectileSelectActor actor = intentActors[body.actorOrdinal];
        if (job.actorEntity == 0u || actor.entity != job.actorEntity || actor.entity != body.subjectLo ||
            actor.generation != job.actorGeneration || actor.generation != body.subjectHi || actor.revision != job.actorRevision ||
            actor.revision != body.actorRevision || actor.phaseToken != phaseToken || actor.stepLo != stepLo || actor.stepHi != stepHi ||
            !(actor.flags & ProjectileActorKnown) || (actor.flags & ~(ProjectileActorKnown | ProjectileActorEligible | ProjectileActorGuardEligible)) != 0u ||
            !isfinite(actor.invulnerableRemaining)) return ProjectileSelectStaleActor;

        const bool pair = (job.flags & ProjectileBodyPairEligible) && (actor.flags & ProjectileActorEligible) && actor.entity != segment.sourceOwner;
        const bool mayGuard = pair && (segment.flags & ProjectileBodyFlightMayGuard) && (actor.flags & ProjectileActorGuardEligible) &&
            actor.invulnerableRemaining <= 0.f && shaft.travelMeters > 1.e-5f;
        if (body.flags & ProjectileBodyUnavailable) return ProjectileIntentBodyUnavailable;
        if ((body.flags & ~ProjectileCandidateBodyWithAccess) != 0u ||
            (body.flags != 0u && (!pair || !isfinite(body.bodyT) || body.bodyT < 0.f || body.bodyT > 1.f)))
            return ProjectileSelectBadSample;
        // Native body strict <: world wins equality; earliest original actor
        // wins equal actor times. Payload order is never actor ID or GPU order.
        const bool bodyFirst = (body.flags & ProjectileCandidateBodyWithAccess) && body.bodyT < result.selection.hitT;
        float guardT = 1.f;
        bool shieldFirst = false;
        if (mayGuard) {
            ++result.guardTests;
            if (body.actorOrdinal >= platesN || job.motionIndex >= motionN) return ProjectileIntentGuardUnavailable;
            const ProjectileGuardPlate plate = intentPlates[body.actorOrdinal];
            const MotionResult motion = intentMotion[job.motionIndex]; // already validated by Body producer
            if (!ProjectileSelectSameKey(plate.key, job.key) || plate.flightOrdinal != ordinal ||
                plate.segmentRevision != job.segmentRevision || plate.sourceOrdinal != i ||
                plate.actorOrdinal != body.actorOrdinal || plate.actorEntity != actor.entity ||
                plate.actorGeneration != actor.generation || plate.actorRevision != actor.revision ||
                motion.entity != actor.entity || motion.generation != actor.generation) return ProjectileIntentGuardUnavailable;
            float3 probePoint;
            const uint sampled = LegionProjectileGuardSample(plate, motion.root, segment.start, segment.end,
                segment.radius, shaft.travelMeters, guardT, probePoint);
            if (sampled == ProjectileGuardUnavailable) return ProjectileIntentGuardUnavailable;
            if (sampled == ProjectileGuardHit && LegionProjectileGuardFirst(guardT, bodyFirst ? body.bodyT : result.selection.hitT)) {
                if (plate.coverSourceOwner != 0xffffffffu) {
                    ProjectileWorldCatalog catalog;
                    if (!ProjectileWorldLoadCatalog(catalog)) return ProjectileIntentWorldUnavailable;
                    ++result.guardProbes;
                    const uint access = TraceProjectileWorldCover(catalog, segment.start, probePoint,
                        plate.coverSourceOwner, actor.entity);
                    if (access == 0u) return ProjectileIntentGuardUnavailable;
                    shieldFirst = access == ProjectileBodyAccessClear;
                    if (!shieldFirst) ++result.guardBlocked;
                }
            }
        }
        if (!shieldFirst && !bodyFirst) continue;
        result.selection.kind = shieldFirst ? ProjectileContactGuard : ProjectileContactBody;
        result.selection.hitT = shieldFirst ? guardT : body.bodyT;
        result.selection.worldMeters = ProjectileIntentNoWorld;
        result.selection.subjectLo = body.subjectLo;
        result.selection.subjectHi = body.subjectHi;
        result.selection.actorOrdinal = body.actorOrdinal;
        result.selection.candidateRow = index;
        nextLane = shieldFirst ? ProjectileLaneGuard :
            actor.invulnerableRemaining > 0.f ? ProjectileLaneIFrame : ProjectileLaneBody;
        nextFlags = nextLane == ProjectileLaneIFrame ? 0u : (ProjectileRememberTargetId | ProjectileExpireAfterCommit);
    }

    result.selection.lane = nextLane;
    result.selection.flags = nextFlags;
    if (nextLane == ProjectileLaneWorld) {
        result.position = shaft.position;
        result.worldNormal = shaft.normal;
        result.worldRole = shaft.role;
        result.worldShape = shaft.shape;
    } else if (nextLane == ProjectileLaneBody || nextLane == ProjectileLaneIFrame || nextLane == ProjectileLaneGuard) {
        const precise float3 delta = segment.end - segment.start;
        const precise float3 moved = delta * result.selection.hitT;
        result.position = segment.start + moved;
    } else result.position = segment.end;
    if (!all(isfinite(result.position))) return ProjectileSelectBadQuery;
    result.positionValid = 1u;
    result.rejectedSourceOrdinal = NoProjectileIntentRow;
    result.rejectedFlags = 0u;
    return ProjectileSelectOk;
}

[numthreads(64, 1, 1)]
void IntentMain(uint3 id : SV_DispatchThreadID) {
    uint segmentsN, shaftN, sliceN, outN, stride;
    intentSegments.GetDimensions(segmentsN, stride);
    intentShafts.GetDimensions(shaftN, stride);
    intentSlices.GetDimensions(sliceN, stride);
    intentResults.GetDimensions(outN, stride);
    const uint capacity = min(min(segmentsN, shaftN), min(sliceN, outN));
    if (id.x >= rowCount || rowBase >= capacity || id.x >= capacity - rowBase) return;
    const uint row = rowBase + id.x;
    const ProjectileBodySegment segment = intentSegments[row];
    ProjectileIntentResult result = InitialIntent(segment, row);
    const uint status = FoldProjectileIntent(segment, intentSlices[row], intentShafts[row], result);
    if (status != ProjectileSelectOk) {
        // A stale row later in the stream invalidates the earlier best hit.
        const uint unavailableOrdinal = result.rejectedSourceOrdinal;
        const uint unavailableFlags = result.rejectedFlags;
        const uint shaftStatus = result.shaftStatus;
        const uint3 guardCounts = uint3(result.guardTests, result.guardProbes, result.guardBlocked);
        result = InitialIntent(segment, row);
        result.rejectedSourceOrdinal = unavailableOrdinal;
        result.rejectedFlags = unavailableFlags;
        result.shaftStatus = shaftStatus;
        result.guardTests = guardCounts.x;
        result.guardProbes = guardCounts.y;
        result.guardBlocked = guardCounts.z;
    }
    result.selection.status = status;
    intentResults[row] = result;
}
