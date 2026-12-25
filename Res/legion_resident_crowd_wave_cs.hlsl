#include "legion_resident_crowd_math.hlsli"
#include "legion_resident_wave_abi.hlsli"

// CrowdQuery.pad0 = querying actor's resident ordinal.
// CrowdQuery.pad1 = waveToken selected by its current-step continuation.
StructuredBuffer<CrowdQuery> waveQueries : register(t0);
StructuredBuffer<LiveCandidateRef> waveCandidates : register(t1);
RWStructuredBuffer<CrowdResult> waveResults : register(u1);

void SolveLiveCrowd(CrowdQuery original, out CrowdResult result) {
    CrowdResult baseline = InitialCrowdResult(original);
    baseline.pad = waveToken;
    result = baseline;
    if (waveReserved != 0u || waveToken == 0u || original.pad1 != waveToken ||
        original.entity == 0u || original.generation == 0u || original.faction > 2u ||
        (original.flags & ~CrowdEliteSword) != 0u) { result.status = LiveWaveBadEntry; return; }
    if (original.pad0 >= actorCount) { result.status = LiveWaveBadOrdinal; return; }
    if (original.candidateOffset > candidateCount ||
        original.candidateCount > candidateCount - original.candidateOffset) {
        result.status = CrowdBadCandidateRange;
        return;
    }

    const LiveActor self = liveActors[original.pad0];
    if (!LiveActorHasKnownMetadata(self) || !LiveWaveFinitePose(self.root)) { result.status = LiveWaveUnknownActor; return; }
    if (self.entity != original.entity || self.generation != original.generation || self.faction != original.faction) {
        result.status = LiveWaveIdentityMismatch;
        return;
    }
    CrowdQuery query = original;
    query.center = self.root;
    const float radiusSq = CrowdRadiusSq(query);
    uint previousOrdinal = 0u;
    uint failure = 0u;
    [loop]
    for (uint i = 0u; i < query.candidateCount; ++i) {
        const LiveCandidateRef identity = waveCandidates[query.candidateOffset + i];
        if (identity.ordinal >= actorCount) { failure = LiveWaveBadOrdinal; break; }
        if (i > 0u && identity.ordinal <= previousOrdinal) { failure = CrowdBadSourceOrder; break; }
        if (identity.reserved != 0u || identity.entity == 0u || identity.generation == 0u) {
            failure = LiveWaveBadEntry;
            break;
        }
        previousOrdinal = identity.ordinal;
        const LiveActor actor = liveActors[identity.ordinal];
        if (!LiveActorHasKnownMetadata(actor)) { failure = LiveWaveUnknownActor; break; }
        if (actor.entity != identity.entity || actor.generation != identity.generation) {
            failure = LiveWaveIdentityMismatch;
            break;
        }
        CrowdCandidate other;
        other.livePosition = actor.root;
        other.entity = actor.entity;
        other.generation = actor.generation;
        other.faction = actor.faction;
        other.eligibility = actor.eligibility;
        other.sourceOrdinal = identity.ordinal;
        AccumulateCrowdPair(EvaluateCrowdPair(query, other, radiusSq), other, result);
    }
    if (failure == 0u) FinishCrowdResult(result);
    else {
        // Never leave a prefix contribution looking authoritative.
        result = baseline;
        result.status = failure;
    }
}

// Each independent actor owns one sequential floating-point fold. There is
// no fixed neighbor limit, unordered reduction, or per-neighbor upload of
// mutable state. The producer must supply the entire conservative ordinal set.
[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint row;
    if (!LiveWaveRow(dispatchId.x, row)) return;
    CrowdResult result;
    SolveLiveCrowd(waveQueries[row], result);
    waveResults[row] = result;
}
