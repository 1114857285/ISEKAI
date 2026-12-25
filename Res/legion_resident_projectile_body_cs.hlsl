#include "legion_resident_actor_state.hlsli"
#include "legion_resident_projectile_body_abi.hlsli"
#include "legion_resident_projectile_body_math.hlsli"

// Bounded original-legion body producer. GPU work items are a complete,
// original-chronology mapping with one unique candidateRow per lane. Shader
// writes actor rows only. A separate producer owns actual terrain/solid rows,
// cover receipts and publication; no missing world or shield implies clear.
// Bind motion/actors after final same-step hard-body apply and the barriers.
// Do not alias those SRVs with outputs or publish an uninitialized row. The
// scheduler must mark the query unpublished until all required writes arrive.
cbuffer ProjectileBodyDispatch : register(b0) { // 48 B
    uint jobBase, jobCount, stepLo, stepHi;
    uint phaseToken, worldRevision, visitLo, visitHi;
    uint residentEpoch, reservedDispatch0, reservedDispatch1, reservedDispatch2;
};

StructuredBuffer<ProjectileBodyJob> bodyJobs : register(t0);
StructuredBuffer<ProjectileBodySegment> segments : register(t1);
StructuredBuffer<MotionResult> finalMotion : register(t2);
StructuredBuffer<ResidentActor> residentActors : register(t3);
StructuredBuffer<ProjectileBodyShape> bodyShapes : register(t4);
StructuredBuffer<ProjectileSelectActor> combatActors : register(t5);
StructuredBuffer<ProjectileBodyAccess> bodyAccess : register(t6);
RWStructuredBuffer<ProjectileSelectCandidate> actorCandidates : register(u0);

static const uint ProjectileBodyMotionAuditMatch = 1u << 31;

uint SolveProjectileBody(ProjectileBodyJob job, out float t) {
    t = 0.f;
    if (phaseToken == 0u || residentEpoch == 0u || reservedDispatch0 != 0u || reservedDispatch1 != 0u || reservedDispatch2 != 0u ||
        job.key.stepLo != stepLo || job.key.stepHi != stepHi || job.key.phaseToken != phaseToken || job.key.worldRevision != worldRevision ||
        job.actorEntity == 0u || (job.flags & ~ProjectileBodyPairEligible) != 0u || job.reserved != 0u)
        return ProjectileBodyBadRecord;

    uint segmentN, actorN, stride;
    segments.GetDimensions(segmentN, stride);
    combatActors.GetDimensions(actorN, stride);
    if (job.flightOrdinal >= segmentN || job.actorOrdinal >= actorN) return ProjectileBodyBadRecord;
    const ProjectileBodySegment segment = segments[job.flightOrdinal];
    if (!ProjectileSelectSameKey(job.key, segment.key) || job.segmentRevision != segment.segmentRevision ||
        job.sourceOrdinal >= segment.candidateCount || job.candidateRow < segment.candidateBase ||
        job.candidateRow - segment.candidateBase != job.sourceOrdinal || segment.sourceOwner == 0u ||
        (segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) != 0u ||
        !all(isfinite(segment.start)) || !all(isfinite(segment.end)) || !isfinite(segment.radius))
        return ProjectileBodyBadFlight;
    if ((segment.flags & (ProjectileBodyOriginalMode | ProjectileBodyWorldComplete)) !=
        (ProjectileBodyOriginalMode | ProjectileBodyWorldComplete)) return ProjectileBodyUnsupportedWorld;

    const ProjectileSelectActor liveCombat = combatActors[job.actorOrdinal];
    if (liveCombat.entity != job.actorEntity || liveCombat.generation != job.actorGeneration ||
        liveCombat.revision != job.actorRevision || liveCombat.stepLo != stepLo || liveCombat.stepHi != stepHi ||
        liveCombat.phaseToken != phaseToken || !(liveCombat.flags & ProjectileActorKnown) ||
        (liveCombat.flags & ~(ProjectileActorKnown | ProjectileActorEligible | ProjectileActorGuardEligible)) != 0u ||
        !isfinite(liveCombat.invulnerableRemaining)) return ProjectileBodyStaleActor;
    // Pair producer must apply native faction, owner, hitEntities, terrainBurst
    // and world-target exclusions against this exact live flight revision.
    if (!(job.flags & ProjectileBodyPairEligible) || !(liveCombat.flags & ProjectileActorEligible) ||
        job.actorEntity == segment.sourceOwner) return 0u;
    uint motionN, residentN, shapeN;
    finalMotion.GetDimensions(motionN, stride);
    residentActors.GetDimensions(residentN, stride);
    bodyShapes.GetDimensions(shapeN, stride);
    if (job.motionIndex >= motionN || job.residentIndex >= residentN || job.actorOrdinal >= shapeN)
        return ProjectileBodyUnsupportedPose;
    const MotionResult motion = finalMotion[job.motionIndex];
    const ResidentActor actor = residentActors[job.residentIndex];
    const ProjectileBodyShape shape = bodyShapes[job.actorOrdinal];
    if (motion.entity != job.actorEntity || motion.generation != job.actorGeneration ||
        actor.entity != job.actorEntity || actor.generation != job.actorGeneration || any(actor.simStep != uint2(stepLo, stepHi)) ||
        actor.visitLo != visitLo || actor.visitHi != visitHi || actor.epoch != residentEpoch ||
        shape.entity != job.actorEntity || shape.generation != job.actorGeneration || shape.revision != job.actorRevision)
        return ProjectileBodyStaleActor;
    // Current resident motor is an observer, not authoritative motion. A
    // tolerance pass is NOT sufficient near a slab edge: require the accepted
    // native post-contact pose bit-for-bit in this initial integration lane.
    if (shape.flags != ProjectileBodyNativeSoldierBounds || shape.reserved0 != 0u || shape.reserved1 != 0u || shape.reserved2 != 0u ||
        !(motion.flags & ProjectileBodyMotionAuditMatch) ||
        !all(isfinite(motion.root)) || any(asuint(motion.root) != asuint(actor.root)) ||
        any(asuint(motion.root) != asuint(actor.lastNativePostMotor)) ||
        !all(isfinite(shape.nativeWorldOffset)) || !all(isfinite(shape.localHalf)) || !all(isfinite(shape.scale)))
        return ProjectileBodyUnsupportedPose;

    const precise float3 center = motion.root + shape.nativeWorldOffset;
    const precise float3 half = abs(shape.localHalf * shape.scale);
    const precise float3 paddedHalf = half + max(0.01f, segment.radius);
    if (!all(isfinite(center)) || !all(isfinite(half)) || !all(isfinite(paddedHalf)) ||
        !all(isfinite(center - paddedHalf)) || !all(isfinite(center + paddedHalf)) ||
        !all(isfinite(segment.end - segment.start)))
        return ProjectileBodyUnsupportedPose;
    if (!LegionProjectileBodySample(segment.start, segment.end, center, half, segment.radius, t)) return 0u;

    uint accessN;
    bodyAccess.GetDimensions(accessN, stride);
    if (job.candidateRow >= accessN) return ProjectileBodyUnknownAccess;
    const ProjectileBodyAccess access = bodyAccess[job.candidateRow];
    if (!ProjectileSelectSameKey(access.key, job.key) || access.flightOrdinal != job.flightOrdinal ||
        access.segmentRevision != job.segmentRevision || access.sourceOrdinal != job.sourceOrdinal ||
        access.actorOrdinal != job.actorOrdinal || access.actorRevision != job.actorRevision ||
        access.actorEntity != job.actorEntity || access.actorGeneration != job.actorGeneration ||
        access.sourceOwner != segment.sourceOwner || access.reserved != 0u ||
        any(asuint(access.origin) != asuint(segment.start)) || any(asuint(access.endpoint) != asuint(center)) ||
        (access.status != ProjectileBodyAccessClear && access.status != ProjectileBodyAccessBlocked))
        return ProjectileBodyUnknownAccess;
    return access.status == ProjectileBodyAccessClear ? ProjectileBodyHit : 0u;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint jobsN, candidatesN, stride;
    bodyJobs.GetDimensions(jobsN, stride);
    actorCandidates.GetDimensions(candidatesN, stride);
    if (id.x >= jobCount || jobBase >= jobsN || id.x >= jobsN - jobBase) return;
    const ProjectileBodyJob job = bodyJobs[jobBase + id.x];
    if (job.candidateRow >= candidatesN) return; // publisher must reject incomplete ranges
    ProjectileSelectCandidate row = (ProjectileSelectCandidate)0;
    row.key = job.key;
    row.sourceOrdinal = job.sourceOrdinal;
    row.flightOrdinal = job.flightOrdinal;
    row.segmentRevision = job.segmentRevision;
    row.kind = ProjectileCandidateActor;
    row.actorOrdinal = job.actorOrdinal;
    row.subjectLo = job.actorEntity;
    row.subjectHi = job.actorGeneration;
    row.actorRevision = job.actorRevision;
    float t;
    const uint status = SolveProjectileBody(job, t);
    row.flags = status == ProjectileBodyHit ? ProjectileCandidateBodyWithAccess : status == 0u ? 0u : (ProjectileBodyUnavailable | status);
    row.bodyT = status == ProjectileBodyHit ? t : 0.f;
    actorCandidates[job.candidateRow] = row;
}
