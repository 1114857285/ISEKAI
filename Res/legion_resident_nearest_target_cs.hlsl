#include "legion_resident_actor_state.hlsli"

// Contract mirrored in LegionResidentNearestTargetAbi.h. The ordinary
// nearest-hostile fallback is separate from tactical scoring and LOS.
struct TargetRosterRow {
    uint entity, generation, residentIndex, life;
    uint faction, flags, sourceOrdinal, reserved;
};

struct NearestTargetQuery {
    uint selfOrdinal, selfEntity, selfGeneration, selfLife;
    uint waveToken, flags;
    float maxFootDeltaMeters;
    uint reserved;
};

struct NearestTargetResult {
    uint selfEntity, selfGeneration, targetEntity, targetGeneration;
    uint status, targetOrdinal;
    float distanceSq;
    uint failure;
    uint2 step, visit;
    uint epoch, waveToken, selfLife, targetLife;
};

cbuffer NearestTargetBatch : register(b0) {
    uint queryCount, rosterCount, residentCount, resultCapacity;
    uint2 step, previousStep;
    uint2 visit;
    uint epoch, waveToken;
    uint batchFlags, reserved0, reserved1, reserved2;
};

StructuredBuffer<NearestTargetQuery> targetQueries : register(t0);
StructuredBuffer<TargetRosterRow> targetRoster : register(t1);
StructuredBuffer<ResidentActor> residentActors : register(t2);
RWStructuredBuffer<NearestTargetResult> nearestTargets : register(u0);

static const uint MaxRows = 4096u;
static const uint NoOrdinal = 0xffffffffu;
static const float NoDistance = 3.402823466e+38f;
static const uint Lanes = 64u;

static const uint CompleteDenseRoster = 1u;
static const uint AuthoritativeOrderedBoundary = 2u;
static const uint HasOrderedPrevious = 4u;
static const uint Known = 1u;
static const uint Eligible = 2u | 4u | 8u | 16u; // Alive slot, active sim, alive stats, transform.
static const uint HurtboxDisabled = 32u;
static const uint WorldTarget = 64u;
static const uint UsesPreviousRoot = 128u;
static const uint ExcludeWorldTargets = 1u;

static const uint Selected = 1u;
static const uint NoTarget = 2u;
static const uint BadBatch = 1u;
static const uint UnsupportedQuery = 2u;
static const uint IncompleteRoster = 4u;
static const uint UnavailablePose = 8u;
static const uint UnsupportedWorldTarget = 16u;

groupshared float bestDistances[Lanes];
groupshared uint bestOrdinals[Lanes];
groupshared uint failureMask[Lanes];

bool KnownRosterRow(TargetRosterRow row, uint ordinal) {
    return row.entity != 0u && row.generation != 0u && row.faction <= 2u && row.reserved == 0u &&
        row.sourceOrdinal == ordinal && (row.flags & Known) != 0u && (row.flags & ~0xffu) == 0u;
}

bool EligibleRosterRow(TargetRosterRow row) {
    return (row.flags & Eligible) == Eligible && (row.flags & HurtboxDisabled) == 0u;
}

bool ReadTargetRoot(TargetRosterRow row, out float3 root) {
    root = 0.0f;
    const bool usePrevious = (row.flags & UsesPreviousRoot) != 0u;
    bool valid = false;
    if (row.residentIndex < residentCount && (!usePrevious || (batchFlags & HasOrderedPrevious) != 0u)) {
        const uint2 expectedStep = usePrevious ? previousStep : step;
        const ResidentActor actor = residentActors[row.residentIndex];
        valid = actor.entity == row.entity && actor.generation == row.generation && actor.life == row.life &&
            actor.epoch == epoch && all(uint2(actor.visitLo, actor.visitHi) == visit) &&
            all(actor.simStep == expectedStep) && all(isfinite(actor.root));
        if (valid) root = actor.root;
    }
    return valid;
}

bool BeforeTarget(float aDistance, uint aOrdinal, float bDistance, uint bOrdinal) {
    return aDistance < bDistance || (aDistance == bDistance && aOrdinal < bOrdinal);
}

[numthreads(Lanes, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    // Host must validate physical root SRV/UAV capacity before dispatch.
    if (group.x >= min(queryCount, resultCapacity)) return;
    const uint id = group.x;
    const NearestTargetQuery query = targetQueries[id];
    uint failure = 0u;
    const uint required = CompleteDenseRoster | AuthoritativeOrderedBoundary;
    const uint allowed = required | HasOrderedPrevious;
    if (queryCount > MaxRows || queryCount > resultCapacity || rosterCount > MaxRows || residentCount > MaxRows ||
        residentCount == 0u || waveToken == 0u || epoch == 0u || !any(step != 0u) || !any(visit != 0u) ||
        (batchFlags & required) != required || (batchFlags & ~allowed) != 0u ||
        reserved0 != 0u || reserved1 != 0u || reserved2 != 0u) failure |= BadBatch;

    if ((batchFlags & HasOrderedPrevious) != 0u) {
        const uint2 advanced = uint2(previousStep.x + 1u, previousStep.y + (previousStep.x == 0xffffffffu ? 1u : 0u));
        if (!any(previousStep != 0u) || any(advanced != step)) failure |= BadBatch;
    }
    if (query.waveToken != waveToken || query.reserved != 0u || (query.flags & ~ExcludeWorldTargets) != 0u ||
        query.selfOrdinal >= rosterCount || !isfinite(query.maxFootDeltaMeters) || query.maxFootDeltaMeters < 0.0f) {
        failure |= UnsupportedQuery;
    }

    TargetRosterRow self = (TargetRosterRow)0;
    float3 selfRoot = 0.0f;
    if (failure == 0u) {
        self = targetRoster[query.selfOrdinal];
        if (!KnownRosterRow(self, query.selfOrdinal) || !EligibleRosterRow(self) || self.faction == 0u ||
            (self.flags & WorldTarget) != 0u || self.entity != query.selfEntity ||
            self.generation != query.selfGeneration || self.life != query.selfLife) failure |= UnsupportedQuery;
        else if (!ReadTargetRoot(self, selfRoot)) failure |= UnavailablePose;
    }

    float best = NoDistance;
    uint picked = NoOrdinal;
    if (failure == 0u) {
        for (uint ordinal = lane; ordinal < rosterCount; ordinal += Lanes) {
            const TargetRosterRow candidate = targetRoster[ordinal];
            if (!KnownRosterRow(candidate, ordinal)) {
                failure |= IncompleteRoster;
                continue;
            }
            if (candidate.entity == self.entity || candidate.faction == 0u || candidate.faction == self.faction ||
                !EligibleRosterRow(candidate)) continue;
            if ((candidate.flags & WorldTarget) != 0u) {
                // Native requireCompleteCharacterTargets excludes these.
                // Otherwise an eligible world objective can win the CPU
                // fallback; never pretend that it is out of this roster.
                if ((query.flags & ExcludeWorldTargets) == 0u) failure |= UnsupportedWorldTarget;
                continue;
            }
            float3 targetRoot;
            if (!ReadTargetRoot(candidate, targetRoot)) {
                failure |= UnavailablePose;
                continue;
            }
            if (query.maxFootDeltaMeters > 0.0f && abs(targetRoot.y - selfRoot.y) > query.maxFootDeltaMeters) continue;
            precise float dx = targetRoot.x - selfRoot.x;
            precise float dz = targetRoot.z - selfRoot.z;
            precise float distanceSq = dx * dx + dz * dz;
            // CPU starts at FLT_MAX and accepts only strictly less. This
            // also excludes overflows without changing the nearest set.
            if (distanceSq < NoDistance && BeforeTarget(distanceSq, ordinal, best, picked)) {
                best = distanceSq;
                picked = ordinal;
            }
        }
    }

    bestDistances[lane] = best;
    bestOrdinals[lane] = picked;
    failureMask[lane] = failure;
    GroupMemoryBarrierWithGroupSync();
    [unroll]
    for (uint width = Lanes >> 1u; width > 0u; width >>= 1u) {
        if (lane < width) {
            const uint other = lane + width;
            const float otherBest = bestDistances[other];
            const uint otherOrdinal = bestOrdinals[other];
            if (BeforeTarget(otherBest, otherOrdinal, bestDistances[lane], bestOrdinals[lane])) {
                bestDistances[lane] = otherBest;
                bestOrdinals[lane] = otherOrdinal;
            }
            failureMask[lane] |= failureMask[other];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (lane == 0u) {
        NearestTargetResult result = (NearestTargetResult)0;
        result.selfEntity = query.selfEntity;
        result.selfGeneration = query.selfGeneration;
        result.selfLife = query.selfLife;
        result.step = step;
        result.visit = visit;
        result.epoch = epoch;
        result.waveToken = waveToken;
        result.targetOrdinal = NoOrdinal;
        result.distanceSq = NoDistance;
        result.failure = failureMask[0];
        if (result.failure == 0u) {
            result.status = NoTarget;
            const uint winner = bestOrdinals[0];
            if (winner != NoOrdinal) {
                const TargetRosterRow candidate = targetRoster[winner];
                result.status = Selected;
                result.targetEntity = candidate.entity;
                result.targetGeneration = candidate.generation;
                result.targetLife = candidate.life;
                result.targetOrdinal = winner;
                result.distanceSq = bestDistances[0];
            }
        }
        nearestTargets[id] = result;
    }
}
