#include "legion_resident_actor_state.hlsli"

// One write per body, before the ordered solver freezes its pass bounds.
// Keep both the unchanged exact replay and the live continuation on the same
// body ABI. The replay never reads these replacement inputs.
struct BodySolveRow {
    float3 start; uint entity;
    float3 end; uint generation;
    float radius; float height; uint motionIndex; uint flags;
    float3 reference; uint reserved;
};

cbuffer BodyStartBatch : register(b0) { uint rowCount; uint motionCount; };
StructuredBuffer<BodySolveRow> capturedBody : register(t0);
StructuredBuffer<MotionResult> motorStart : register(t1);
StructuredBuffer<MotionRequest> capturedMotor : register(t2);
RWStructuredBuffer<BodySolveRow> boundBody : register(u0);
RWStructuredBuffer<uint> auditWords : register(u1);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= rowCount) return;
    BodySolveRow body = capturedBody[id.x];
    if (body.motionIndex < motionCount) {
        const MotionResult start = motorStart[body.motionIndex];
        const MotionRequest anchor = capturedMotor[body.motionIndex];
        if (start.flags == 1u && start.entity == body.entity && start.generation == body.generation &&
            anchor.entity == body.entity && anchor.generation == body.generation &&
            anchor.residentIndex == body.reserved && all(anchor.root == body.start) && all(isfinite(start.root))) {
            const bool differs = any(start.root != body.start);
            body.start = start.root;
            InterlockedAdd(auditWords[30], 1u);
            if (differs) InterlockedAdd(auditWords[31], 1u);
        }
    }
    // The legacy CPU capture is still present for unsupported boundaries in
    // the audit. This shader does not grant authority to the incomplete batch.
    boundBody[id.x] = body;
}
