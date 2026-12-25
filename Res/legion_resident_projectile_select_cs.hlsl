#include "legion_resident_projectile_select_abi.hlsli"

// Original KinematicFallback legion, not scoped siege geometry or a Conductor
// screen. Producer guarantees exhaustive original filtered solid order, then
// optional heightfield, then all unique actor rows in restored cell/source
// order. Actor misses may be retained to detect stale precomputed geometry;
// the revision contract must cover every dependency affecting that set.
// A change caused by an earlier projectile (death, shield break, iframe, pose
// or access) must change the affected revision and rebuild/rehit later rows.
// A matching frame tick alone is not a proof of same-step causality.
//
// Bind one finalized producer phase as SRVs. Transition/barrier before this
// read and before a motion/damage/event consumer uses u0; no submission, wait,
// readback or CPU-driven branch belongs in this shader. Independent rows may
// share a phase only with proven noninterference. A failed row requests same-
// step native requery, never a synthetic miss or an already-committed impact.

cbuffer ProjectileSelectDispatch : register(b0) { // 32 B
    uint queryBase, queryCount, stepLo, stepHi;
    uint phaseToken, worldRevision, dispatchReserved0, dispatchReserved1;
};

StructuredBuffer<ProjectileSelectQuery> projectileQueries : register(t0);
StructuredBuffer<ProjectileSelectFlight> projectileFlights : register(t1);
StructuredBuffer<ProjectileSelectCandidate> projectileCandidates : register(t2);
StructuredBuffer<ProjectileSelectActor> projectileActors : register(t3);
RWStructuredBuffer<ProjectileSelectResult> projectileResults : register(u0);

static const uint NoProjectileSelectRow = 0xffffffffu;
static const float ProjectileSelectNoContact = 1.0001f;
static const float ProjectileSelectNoWorldDistance = 3.402823466e+38f;

ProjectileSelectResult InitialProjectileSelect(ProjectileSelectQuery query, uint row) {
    ProjectileSelectResult result;
    result.key = query.key;
    result.status = ProjectileSelectBadQuery;
    result.kind = ProjectileContactNone;
    result.lane = ProjectileLaneRequery;
    result.flags = 0u;
    result.queryOrdinal = row;
    result.candidateRow = NoProjectileSelectRow;
    result.subjectLo = result.subjectHi = 0u;
    result.hitT = ProjectileSelectNoContact;
    result.worldMeters = ProjectileSelectNoWorldDistance;
    result.actorOrdinal = NoProjectileSelectRow;
    result.segmentRevision = query.segmentRevision;
    return result;
}

bool ProjectileSelectValidT(float t) {
    return isfinite(t) && t >= 0.f && t <= 1.f;
}

uint FoldProjectileSelect(ProjectileSelectQuery query, inout ProjectileSelectResult result) {
    if (dispatchReserved0 != 0u || dispatchReserved1 != 0u || phaseToken == 0u ||
        query.key.phaseToken != phaseToken || query.key.worldRevision != worldRevision ||
        query.key.stepLo != stepLo || query.key.stepHi != stepHi || query.published != 1u ||
        query.reserved0 != 0u || query.reserved1 != 0u || !isfinite(query.travelMeters) || query.travelMeters < 0.f)
        return ProjectileSelectBadQuery;

    uint flightCount, candidateCapacity, actorCount, stride;
    projectileFlights.GetDimensions(flightCount, stride);
    projectileCandidates.GetDimensions(candidateCapacity, stride);
    projectileActors.GetDimensions(actorCount, stride);
    if (query.flightOrdinal >= flightCount || query.candidateOffset > candidateCapacity ||
        query.candidateCount > candidateCapacity - query.candidateOffset)
        return ProjectileSelectBadRange;
    const ProjectileSelectFlight flight = projectileFlights[query.flightOrdinal];
    if (!ProjectileSelectSameKey(flight.key, query.key) || flight.segmentRevision != query.segmentRevision ||
        flight.knownAndTraceable != 1u || flight.reserved0 != 0u || flight.reserved1 != 0u)
        return ProjectileSelectStaleFlight;

    uint previousKind = 0u;
    uint nextLane = ProjectileLaneContinue;
    uint nextFlags = 0u;
    [loop]
    for (uint i = 0u; i < query.candidateCount; ++i) {
        const uint index = query.candidateOffset + i;
        const ProjectileSelectCandidate sample = projectileCandidates[index];
        if (!ProjectileSelectSameKey(sample.key, query.key) || sample.flightOrdinal != query.flightOrdinal ||
            sample.segmentRevision != query.segmentRevision)
            return ProjectileSelectStaleFlight;
        if (sample.sourceOrdinal != i || sample.kind < previousKind ||
            (sample.kind == ProjectileCandidateTerrain && previousKind == ProjectileCandidateTerrain))
            return ProjectileSelectBadSourceOrder;
        previousKind = sample.kind;

        if (sample.kind == ProjectileCandidateSolid || sample.kind == ProjectileCandidateTerrain) {
            if (!(query.travelMeters > 1.e-5f) || !isfinite(sample.worldMeters) || sample.worldMeters < 0.f ||
                sample.actorOrdinal != 0u || sample.actorRevision != 0u || sample.flags != 0u)
                return ProjectileSelectBadSample;
            // Compare raw distances before normalizing: two unequal raw
            // values can round to the same normalized hit t.
            if (sample.worldMeters < result.worldMeters) {
                const precise float normalized = sample.worldMeters / query.travelMeters;
                result.kind = sample.kind == ProjectileCandidateSolid ? ProjectileContactSolid : ProjectileContactTerrain;
                result.hitT = saturate(normalized);
                result.worldMeters = sample.worldMeters;
                result.subjectLo = sample.subjectLo;
                result.subjectHi = sample.subjectHi;
                result.candidateRow = index;
                nextLane = ProjectileLaneWorld;
                nextFlags = ProjectileExpireAfterCommit;
            }
            continue;
        }

        if (sample.kind != ProjectileCandidateActor) return ProjectileSelectBadSample;
        if (sample.actorOrdinal >= actorCount) return ProjectileSelectBadRange;
        const ProjectileSelectActor actor = projectileActors[sample.actorOrdinal];
        if (sample.subjectLo == 0u || actor.entity != sample.subjectLo || actor.generation != sample.subjectHi ||
            actor.revision != sample.actorRevision || actor.stepLo != stepLo || actor.stepHi != stepHi ||
            actor.phaseToken != phaseToken || !(actor.flags & ProjectileActorKnown) ||
            (actor.flags & ~(ProjectileActorKnown | ProjectileActorEligible | ProjectileActorGuardEligible)) != 0u ||
            !isfinite(actor.invulnerableRemaining))
            return ProjectileSelectStaleActor;
        const bool bodySample = (sample.flags & ProjectileCandidateBodyWithAccess) != 0u;
        const bool guardSample = (sample.flags & ProjectileCandidateGuardWithAccess) != 0u;
        if ((sample.flags & ~(ProjectileCandidateBodyWithAccess | ProjectileCandidateGuardWithAccess)) != 0u ||
            (bodySample && !ProjectileSelectValidT(sample.bodyT)) ||
            (guardSample && (!ProjectileSelectValidT(sample.guardT) || !(query.travelMeters > 1.e-5f))))
            return ProjectileSelectBadSample;
        if ((sample.flags != 0u && !(actor.flags & ProjectileActorEligible)) ||
            (guardSample && (!(actor.flags & ProjectileActorGuardEligible) || actor.invulnerableRemaining > 0.f)))
            return ProjectileSelectStaleActor;
        const bool body = bodySample && sample.bodyT < result.hitT;
        const float cutoff = body ? sample.bodyT : result.hitT;
        const precise float guardWithEpsilon = sample.guardT + 1.0e-5f;
        const bool guard = guardSample && guardWithEpsilon < cutoff;
        if (!body && !guard) continue;
        result.kind = guard ? ProjectileContactGuard : ProjectileContactBody;
        result.hitT = guard ? sample.guardT : sample.bodyT;
        result.worldMeters = ProjectileSelectNoWorldDistance;
        result.subjectLo = sample.subjectLo;
        result.subjectHi = sample.subjectHi;
        result.actorOrdinal = sample.actorOrdinal;
        result.candidateRow = index;
        nextLane = guard ? ProjectileLaneGuard : (actor.invulnerableRemaining > 0.f ? ProjectileLaneIFrame : ProjectileLaneBody);
        nextFlags = nextLane == ProjectileLaneIFrame ? 0u : (ProjectileRememberTargetId | ProjectileExpireAfterCommit);
    }
    result.lane = nextLane;
    result.flags = nextFlags;
    return ProjectileSelectOk;
}

[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint queryCapacity, resultCapacity, stride;
    projectileQueries.GetDimensions(queryCapacity, stride);
    projectileResults.GetDimensions(resultCapacity, stride);
    if (dispatchId.x >= queryCount || queryBase >= queryCapacity || queryBase >= resultCapacity ||
        dispatchId.x >= queryCapacity - queryBase || dispatchId.x >= resultCapacity - queryBase) return;
    const uint row = queryBase + dispatchId.x;
    const ProjectileSelectQuery query = projectileQueries[row];
    ProjectileSelectResult result = InitialProjectileSelect(query, row);
    const uint status = FoldProjectileSelect(query, result);
    if (status != ProjectileSelectOk) result = InitialProjectileSelect(query, row);
    result.status = status;
    projectileResults[row] = result;
}
