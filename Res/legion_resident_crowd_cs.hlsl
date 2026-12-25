#include "legion_resident_crowd_math.hlsli"

// Counts are verified against buffer sizes by the binding host. Keeping
// lengths explicit also allows structured root descriptors without bounds.
cbuffer CrowdDispatch : register(b0) { uint queryCount; uint candidateCount; };
StructuredBuffer<CrowdQuery> queries : register(t0);
StructuredBuffer<CrowdCandidate> candidates : register(t1);
RWStructuredBuffer<CrowdResult> results : register(u0);

// One sequential fold per querying actor. Independent actors can share a
// dispatch once upstream read/write dependencies have actually been proven.
// There is no floating-point reduction tree or scheduling-order atomic sum.
[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    if (dispatchId.x >= queryCount) return;
    const CrowdQuery query = queries[dispatchId.x];
    CrowdResult result = InitialCrowdResult(query);
    if (query.candidateOffset > candidateCount || query.candidateCount > candidateCount - query.candidateOffset) {
        result.status = CrowdBadCandidateRange;
        results[dispatchId.x] = result;
        return;
    }
    if (CrowdFinite3(query.center)) {
        const float radiusSq = CrowdRadiusSq(query);
        uint previousOrdinal = 0u;
        for (uint i = 0u; i < query.candidateCount; ++i) {
            const CrowdCandidate other = candidates[query.candidateOffset + i];
            if (i > 0u && other.sourceOrdinal <= previousOrdinal) {
                result = InitialCrowdResult(query);
                result.status = CrowdBadSourceOrder;
                results[dispatchId.x] = result;
                return;
            }
            previousOrdinal = other.sourceOrdinal;
            AccumulateCrowdPair(EvaluateCrowdPair(query, other, radiusSq), other, result);
        }
    }
    FinishCrowdResult(result);
    results[dispatchId.x] = result;
}
