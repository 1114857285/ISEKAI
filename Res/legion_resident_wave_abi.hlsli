#ifndef ISEKAI_LEGION_RESIDENT_WAVE_ABI_HLSLI
#define ISEKAI_LEGION_RESIDENT_WAVE_ABI_HLSLI

// An ordinal is valid only in the current resident layout. The binding host
// owns layout lifetime, descriptor capacities, and source-wave dependency
// proof. A separate dispatch and UAV barrier precede every dependent read.
struct LiveActor {
    float3 root; uint entity;
    uint generation; uint eligibility; uint faction; uint validity;
};

struct LiveCandidateRef {
    uint ordinal; uint entity; uint generation; uint reserved;
};

struct LivePoseCommit {
    float3 root; uint ordinal;
    uint entity; uint generation; uint waveToken; uint flags;
};

struct LivePoseReceipt {
    uint ordinal; uint entity; uint generation; uint status;
};

cbuffer LiveWaveDispatch : register(b0) {
    uint rowOffset;
    uint rowCount;
    uint rowCapacity;
    uint candidateCount;
    uint actorCount;
    uint resultCapacity;
    uint waveToken;
    uint waveReserved;
};

RWStructuredBuffer<LiveActor> liveActors : register(u0);

static const uint LiveActorKnown = 1u;
static const uint LivePoseApproved = 1u;
static const uint LiveWaveComplete = 1u;
static const uint LiveWaveBadEntry = 4u;
static const uint LiveWaveBadOrdinal = 5u;
static const uint LiveWaveUnknownActor = 6u;
static const uint LiveWaveIdentityMismatch = 7u;

bool LiveWaveRow(uint lane, out uint row) {
    row = 0u;
    const uint available = min(rowCapacity, resultCapacity);
    // In a root descriptor, these capacities must first be checked against
    // the actual resource by the host; its size is not discoverable in HLSL.
    if (rowOffset > available || rowCount > available - rowOffset || lane >= rowCount) return false;
    row = rowOffset + lane;
    return true;
}

bool LiveActorHasKnownMetadata(LiveActor actor) {
    // Invalid coordinate values may be *known* inputs of a crowd witness.
    // In particular, neighbors with non-finite XYZ take the native invalid
    // branch rather than being assumed absent. Unknown is exclusively the
    // metadata/identity state, never an implicit old snapshot or no-op.
    return actor.validity == LiveActorKnown && actor.entity != 0u && actor.generation != 0u &&
        (actor.eligibility & ~0xffu) == 0u && actor.faction <= 2u;
}

bool LiveWaveFinitePose(float3 root) {
    return all((asuint(root) & 0x7f800000u) != 0x7f800000u);
}

#endif
