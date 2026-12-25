#include "legion_resident_actor_state.hlsli"

struct SolveRow {
    float3 start; uint entity;
    float3 end; uint generation;
    float radius; float height; uint motionIndex; uint flags;
    float3 reference; uint reserved;
};
struct SolveResult {
    float3 root; uint entity;
    uint generation; uint flags; uint pad0; uint pad1;
};
cbuffer BodyApply : register(b0) { uint rowCount; uint motionCount; uint diagnosticOptions; };
StructuredBuffer<SolveRow> rows : register(t0);
StructuredBuffer<SolveResult> solved : register(t1);
RWStructuredBuffer<MotionResult> motion : register(u0);
RWStructuredBuffer<ResidentActor> actors : register(u1);
RWStructuredBuffer<uint> auditWords : register(u2);
static const uint ExactDiagnostic = 1u, AuditRawRootBits = 2u;

// The host attaches the stable actor slot of the matching GPU motor in the
// final reserved word. It is not used by the contact compute phase.
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= rowCount) return;
    const SolveRow row = rows[id.x];
    const SolveResult body = solved[id.x];
    const bool valid = (body.flags & 1u) != 0u && body.entity == row.entity &&
        body.generation == row.generation && all(isfinite(body.root));
    const bool matched = valid && (body.flags & 0x80000000u) != 0u;
    if ((diagnosticOptions & ExactDiagnostic) != 0u) {
        // Exact source replay must not alter the visible or persistent state.
        InterlockedAdd(auditWords[26], 1u);
        if (valid && (body.flags & 2u) != 0u) InterlockedAdd(auditWords[27], 1u);
        if (valid && !matched) InterlockedAdd(auditWords[28], 1u);
        if (!valid) InterlockedAdd(auditWords[29], 1u);
        return;
    }
    InterlockedAdd(auditWords[20], 1u);
    if (!valid) InterlockedAdd(auditWords[23], 1u);
    if (valid && !matched) InterlockedAdd(auditWords[22], 1u);
    if (valid && (body.flags & 2u) != 0u) InterlockedAdd(auditWords[21], 1u);
    // Preserve the usual tolerance-based authority flags. Bit differences
    // are audit-only, counted solely in the explicitly armed live pass.
    [branch]
    if ((diagnosticOptions & AuditRawRootBits) && valid && all(isfinite(row.reference)) &&
        any(asuint(body.root) != asuint(row.reference))) InterlockedAdd(auditWords[72], 1u);
    if (row.motionIndex >= motionCount) {
        InterlockedAdd(auditWords[25], 1u);
        return;
    }
    MotionResult result = motion[row.motionIndex];
    if ((result.flags & ResidentBodyPassiveUnavailable) != 0u) {
        InterlockedAdd(auditWords[25], 1u);
        return;
    }
    if (result.entity != row.entity || result.generation != row.generation || row.reserved >= 4096u) return;
    ResidentActor actor = actors[row.reserved];
    if (actor.entity != row.entity || actor.generation != row.generation) return;
    if (!matched) result.flags &= 0x7fffffffu;
    if (valid) {
        // Never substitute the CPU's reference as output. Diagnosis can
        // carry an imperfect result forward, but it cannot be drawn.
        result.root = body.root;
        actor.root = body.root;
        actor.lastNativePostMotor = row.reference;
        actors[row.reserved] = actor;
        InterlockedAdd(auditWords[24], 1u);
    }
    motion[row.motionIndex] = result;
}
