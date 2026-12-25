// A candidate is never applied directly to a shared actor here. Each worker
// reads the already integrated walking end, and emits one immutable result.
// The live contact pass accepts only a reciprocal isolated pair whose start,
// end, generation and capsule still match at the point of ordered consumption.
#include "legion_resident_body_math.hlsli"
cbuffer Batch : register(b0) { uint count; uint epoch; uint bodyCount; uint actorCount; };
struct HardInput {
    float3 start; float radius;
    float height; uint id, generation, walk;
};
struct Commit {
    MotionResult motion;
    float2 velocity; uint epoch; float travel;
};
struct Pair {
    uint epoch, self, partner, status;
    float2 selfEnd, partnerEnd;
};
StructuredBuffer<HardInput> actors : register(t2);
RWStructuredBuffer<Commit> commits : register(u0);
RWStructuredBuffer<Pair> pairs : register(u1);

bool LoadBody(uint index, out LegionHardBody b) {
    b = (LegionHardBody)0;
    HardInput h = actors[index];
    if (h.walk >= count) return false;
    Commit c = commits[h.walk];
    if (c.epoch != epoch || c.motion.entity != h.id || c.motion.generation != h.generation ||
        (c.motion.flags & (MotionFirstHit | MotionPenetration))) return false;
    b.start = h.start;
    b.end = c.motion.root;
    b.id = h.id;
    b.radius = h.radius;
    b.height = h.height;
    return LegionBodyValid(b);
}
#define LANES 64
groupshared uint hitCount[LANES];
groupshared uint partner[LANES];
[numthreads(LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint i = group.x;
    LegionHardBody a;
    bool valid = LoadBody(i, a);
    float minX = min(a.start.x, a.end.x) - a.radius;
    float maxX = max(a.start.x, a.end.x) + a.radius;
    uint hits = valid ? 0u : 2u;
    uint other = 0u;
    [loop] for (uint j = lane; j < actorCount; j += LANES) {
        if (j == i || hits > 1u) continue;
        LegionHardBody b;
        if (!LoadBody(j, b)) continue;
        float bMin = min(b.start.x, b.end.x) - b.radius;
        if (bMin > maxX || max(b.start.x, b.end.x) + b.radius < minX || !LegionBodySweptZMayTouch(a, b)) continue;
        bool first = minX < bMin || (minX == bMin && a.id < b.id);
        LegionHardContact c;
        if (first) c = LegionBodyDetect(a, b);
        else c = LegionBodyDetect(b, a);
        if (!isfinite(c.correction) || !isfinite(c.nx) || !isfinite(c.nz)) hits = 2u;
        else if (c.correction > 0.0001f) { ++hits; other = j; }
    }
    hitCount[lane] = hits;
    partner[lane] = other;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint n = LANES / 2; n; n >>= 1) {
        if (lane < n) {
            hitCount[lane] += hitCount[lane+n];
            partner[lane] |= partner[lane+n];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0) return;
    Pair p = (Pair)0;
    p.epoch = epoch;
    p.self = a.id;
    if (hitCount[0] == 0) p.status = 1; // all participating peers clear
    if (hitCount[0] == 1) {
        LegionHardBody b;
        if (LoadBody(partner[0], b)) {
            float bMin = min(b.start.x, b.end.x) - b.radius;
            p.partner = b.id;
            p.status = 2; // reciprocal membership only
            if (minX < bMin || (minX == bMin && a.id < b.id)) {
                LegionHardPair resolved = LegionBodyResolveOrdinaryPair(a, b, bodyCount, true, false);
                if (resolved.supported && resolved.contact.correction > 0.0001f) {
                    p.status = 3;
                    p.selfEnd = resolved.aEnd.xz;
                    p.partnerEnd = resolved.bEnd.xz;
                }
            }
        }
    }
    pairs[i] = p;
}
