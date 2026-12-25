#include "legion_resident_wave_abi.hlsli"

StructuredBuffer<LivePoseCommit> approvedPoses : register(t0);
struct LivePoseExpected {
    uint ordinal; uint entity; uint generation; uint waveToken;
    float4 xzBounds; // minX, minZ, maxX, maxZ
    uint extent; uint pad0; uint pad1; uint pad2; // 1 closed, 2 isolated/unbounded
};
StructuredBuffer<LivePoseExpected> expectedPoses : register(t1);
RWStructuredBuffer<LivePoseReceipt> poseReceipts : register(u1);

uint CommitLivePose(LivePoseCommit pose, LivePoseExpected expected) {
    if (waveReserved != 0u || candidateCount != 0u || waveToken == 0u || pose.waveToken != waveToken ||
        pose.flags != LivePoseApproved || pose.entity == 0u || pose.generation == 0u || !LiveWaveFinitePose(pose.root)) {
        return LiveWaveBadEntry;
    }
    if (expected.waveToken != waveToken || expected.ordinal != pose.ordinal || expected.entity != pose.entity ||
        expected.generation != pose.generation) return LiveWaveIdentityMismatch;
    if (expected.pad0 || expected.pad1 || expected.pad2 ||
        (expected.extent != 2u && (expected.extent != 1u || !all(pose.root.xz >= expected.xzBounds.xy) ||
            !all(pose.root.xz <= expected.xzBounds.zw)))) return LiveWaveBadEntry;
    if (pose.ordinal >= actorCount) return LiveWaveBadOrdinal;
    LiveActor actor = liveActors[pose.ordinal];
    if (!LiveActorHasKnownMetadata(actor)) return LiveWaveUnknownActor;
    if (pose.entity != actor.entity || pose.generation != actor.generation) return LiveWaveIdentityMismatch;
    actor.root = pose.root;
    liveActors[pose.ordinal] = actor;
    return LiveWaveComplete;
}

// The host must prove distinct writable ordinals and nonconflicting inputs
// before dispatch; this per-row guard is not a concurrent alias detector.
// It must treat any rejected receipt as a failure of the attempted wave,
// never resume a different authority using this partially advanced table.
[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint row;
    if (!LiveWaveRow(dispatchId.x, row)) return;
    const LivePoseCommit pose = approvedPoses[row];
    LivePoseReceipt receipt;
    receipt.ordinal = pose.ordinal;
    receipt.entity = pose.entity;
    receipt.generation = pose.generation;
    receipt.status = CommitLivePose(pose, expectedPoses[row]);
    poseReceipts[row] = receipt;
}
