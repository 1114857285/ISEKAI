#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_CANDIDATE_DIAGNOSTIC_ABI_HLSLI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_CANDIDATE_DIAGNOSTIC_ABI_HLSLI

static const uint CandidateDiagnosticMissing = 1u, CandidateDiagnosticCrossing = 2u;

struct ProjectileCandidateActorWitness { // 32 B
    uint ordinal, entity, generation, geometryReason;
    uint geometryFlags, scopeFlags, seedFlags, rejectStatus;
};

// Optional rejected-flight witness only. Consumers must match the full
// available phase/flight stamp to a rejected header before reading raw data.
struct ProjectileCandidateDiagnostic { // 192 B
    uint2 step, visit;
    uint epoch, revision, phaseToken, flightOrdinal;
    uint projectile, projectileGeneration, segmentRevision, witnessMask;
    ProjectileCandidateActorWitness missing, crossing;
    int4 nativeCells, deviceCells, queryCells;
    uint3 nativeRootBits; uint nativeMotionIndex;
    uint3 deviceRootBits; uint residentIndex;
};

#endif
