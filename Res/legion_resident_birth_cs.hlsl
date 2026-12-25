#include "legion_resident_actor_state.hlsli"

struct LifecycleSeed {
    float3 root; uint entity;
    uint generation, residentIndex, life, reason;
    uint2 boundaryStep; uint reserved0, reserved1;
};
cbuffer LifecycleDispatch : register(b0) {
    uint seedCount, residentEpoch;
    uint2 visit, sourceStep;
};
StructuredBuffer<LifecycleSeed> seeds : register(t0);
RWStructuredBuffer<ResidentActor> actors : register(u0);
RWStructuredBuffer<uint> auditWords : register(u1);

bool Before(uint2 a, uint2 b) {
    return a.y < b.y || (a.y == b.y && a.x < b.x);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= seedCount) return;
    const LifecycleSeed seed = seeds[id.x];
    if (!seed.entity || !seed.generation || seed.residentIndex >= 4096u || seed.reserved0 || seed.reserved1 ||
        (seed.reason < 1u || seed.reason > 3u) || (seed.reason == 1u && seed.life != 0u) ||
        (seed.reason != 1u && seed.life == 0u) || !residentEpoch || !any(visit) ||
        !Before(seed.boundaryStep, sourceStep) || !all(isfinite(seed.root))) return;
    const ResidentActor old = actors[seed.residentIndex];
    if (old.epoch == residentEpoch && all(uint2(old.visitLo, old.visitHi) == visit) && old.entity == seed.entity) {
        // Recorder retries are safe without rolling back an already committed
        // root or marking a superseded life as alive in its old slot.
        if (old.generation == seed.generation && old.life >= seed.life) return;
        if (!Before(old.simStep, seed.boundaryStep) && any(old.simStep != seed.boundaryStep)) return;
    }
    ResidentActor born = (ResidentActor)0;
    born.root = seed.root;
    born.lastNativePostMotor = seed.root;
    born.entity = seed.entity;
    born.generation = seed.generation;
    born.life = seed.life;
    born.simStep = seed.boundaryStep;
    born.visitLo = visit.x;
    born.visitHi = visit.y;
    born.epoch = residentEpoch;
    born.pad = ResidentLifecycleBoundary;
    actors[seed.residentIndex] = born;
    InterlockedAdd(auditWords[seed.reason == 1u ? 34 : seed.reason == 2u ? 35 : 40], 1u);
}
