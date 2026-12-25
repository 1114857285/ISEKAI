#include "legion_device_motion_common.hlsli"
#define LEGION_BODY_OPEN_REGION
#include "legion_resident_body_math.hlsli"

// One writer per body. Seed from the motor; run Solve eight times with
// batchBase=0..7 and a UAV barrier between dispatches. Each iteration reads
// only the previous positions. No cross-group locks or CPU round trip.
StructuredBuffer<uint> hardRows : register(t2);
RWStructuredBuffer<float4> bodies : register(u1);

// Six planes, each hardCount float4s. Keep hot swept bounds contiguous;
// start, height and metadata never change during constraint projection.
// 0,1: bounds ping/pong    2,3: end + height ping/pong
// 4: start + radius       5: id, actor row, certified reach, player id
float4 Bounds(float2 start, float2 finish, float radius) {
    const float2 pad = radius + 8.0f * 1.1920928955078125e-7f *
        (abs(start) + abs(finish) + radius + 1.0f);
    return float4(min(start, finish) - pad, max(start, finish) + pad);
}

// Same conservative open-region certificate as the ordered solver. Each
// LegionBodyTryMove checks the *current* displacement against this proof;
// near walls and outside the certificate, use the real static sweep.
float OpenReach(float2 start, float radius) {
    if (SiegeWorld(worldCount)) return 0.f; // free XZ space does not prove a floor
    const float reach = 4.0f * radius;
    [loop] for (uint k = 0u; k < worldCount; ++k) {
        const MotionBody obstacle = motionBodies[k];
        if (obstacle.role != 1u) continue;
        const float2 extent = obstacle.half.xz + radius;
        const float2 guard = 32.0f * 1.1920928955078125e-7f *
            (abs(start) + abs(obstacle.center.xz) + extent + reach + 1.0f);
        if (all(abs(start - obstacle.center.xz) <= extent + reach + guard)) return 0.0f;
    }
    return reach;
}

[numthreads(64,1,1)]
void Seed(uint i : SV_DispatchThreadID) {
    if (i >= hardCount) return;
    const uint row = hardRows[i];
    // Empty bounds [MAX,-MAX] must be written even when an actor dies.
    // Its stale position is never eligible as a neighbour.
    float4 box = float4(MotionFloatMax, MotionFloatMax, -MotionFloatMax, -MotionFloatMax);
    float4 from = 0.0f, to = 0.0f;
    uint4 meta = uint4(0u, row, 0u, units[unitCount].id);
    if (row < actorCount) {
        const LegionUnit actor = units[row];
        if (actor.hp > 0.0f && actor.airRemaining <= 0.0f &&
            (actor.stateFlags & (DeviceMotionFormationCrowd | DeviceMotionStartedAirborne | 0x10000u)) == 0u &&
            actor.radius > 0.0f && actor.height >= 2.0f * actor.radius) {
            box = Bounds(actor.startRoot.xz, actor.root.xz, actor.radius);
            from = float4(actor.startRoot, actor.radius);
            to = float4(actor.root, actor.height);
            meta.x = actor.id;
            meta.z = asuint(OpenReach(actor.startRoot.xz, actor.radius));
        }
    }
    bodies[i] = box;
    bodies[2u*hardCount+i] = to;
    bodies[4u*hardCount+i] = from;
    bodies[5u*hardCount+i] = asfloat(meta);
}

LegionHardBody LoadBody(uint i, uint src, uint4 meta) {
    const float4 from = bodies[4u*hardCount+i];
    const float4 to = bodies[2u*hardCount+src+i];
    LegionHardBody a;
    a.start = from.xyz; a.radius = from.w;
    a.end = to.xyz; a.height = to.w;
    a.id = meta.x; a.openReach = asfloat(meta.z);
    a.actorRow=meta.y;
    return a;
}

bool InsideCertificate(LegionHardBody a, float2 delta) {
    const float2 used = abs(a.end.xz - a.start.xz);
    return max(used.x, used.y) + 2.0f*(abs(delta.x) + abs(delta.y)) < a.openReach;
}

// Canonical ordering in both gathers ensures identical wall-aware A/B/A
// shares. Only the owner writes each endpoint, even for opposing sides.
float2 PairDelta(LegionHardBody a, LegionHardBody b) {
    const float ax = min(a.start.x, a.end.x) - a.radius;
    const float bx = min(b.start.x, b.end.x) - b.radius;
    const bool first = ax < bx || (ax == bx && a.id < b.id);
    LegionHardBody left = a, right = b;
    if (!first) { left = b; right = a; }
    const LegionHardPair pair = LegionBodyResolveOrdinaryPair(left, right, worldCount, true, false);
    float2 delta = (first ? pair.aEnd.xz : pair.bEnd.xz) - a.end.xz;
    // Coincident trajectories have no contact normal. Reusing the same X
    // fallback for every duplicate in a line creates a 1-D compression
    // chain. Choose a stable, opposite direction per unordered pair ONLY
    // if both endpoints are certified clear and neither is the player.
    [branch] if (all(a.start.xz == b.start.xz) && all(a.end.xz == b.end.xz) &&
        pair.spentA > 0.0f && pair.spentB > 0.0f) {
        uint h = (left.id*0x9e3779b9u) ^ (right.id*0x85ebca6bu);
        h = (h ^ (h >> 16u))*0x7feb352du;
        // Each component is an odd half-integer, so this cannot normalize zero.
        const float2 axis = normalize(float2(h & 65535u, h >> 16u) - 32767.5f);
        const float2 da = axis * pair.spentA, db = -axis * pair.spentB;
        if (InsideCertificate(left, da) && InsideCertificate(right, db)) delta = first ? da : db;
    }
    return delta;
}

// Treat the controller as a kinematic boundary, not a crowd sample. Run
// AFTER the aggregate correction: another soldier can shove a previously
// tangent body into the player even on the last projection. The controller
// row is immutable, including during publication of other rows.
void ProjectController(inout LegionHardBody a) {
    const LegionUnit player = units[unitCount];
    const float4 box = Bounds(a.start.xz, a.end.xz, a.radius);
    const float4 other = Bounds(player.startRoot.xz, player.root.xz, player.radius);
    [branch] if (all(box.xy <= other.zw) && all(other.xy <= box.zw) &&
        player.hp > 0.0f && player.airRemaining <= 0.0f &&
        (player.stateFlags & (DeviceMotionFormationCrowd | DeviceMotionStartedAirborne)) == 0u) {
        LegionHardBody p;
        p.start = player.startRoot; p.radius = player.radius;
        p.end = player.root; p.height = player.height;
        p.id = player.id; p.openReach = 0.0f;
        p.actorRow=unitCount;
        if (LegionBodyValid(p) && LegionBodyValid(a)) {
            const LegionHardContact hit = LegionBodyDetect(a, p);
            if (hit.correction > 0.0001f && all(isfinite(float3(hit.nx, hit.nz, hit.correction))))
                LegionBodyTryMove(a, float2(hit.nx, hit.nz), hit.correction, worldCount);
        }
    }
}

static const uint Width = 32u;
groupshared float3 partial[Width];

[numthreads(32,1,1)]
void Solve(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint i = group.x;
    const uint src = (batchBase & 1u)*hardCount;
    const uint4 meta = asuint(bodies[5u*hardCount+i]);
    LegionHardBody a = LoadBody(i, src, meta);
    const float4 box = bodies[src+i];
    const bool movable = a.id != 0u && meta.y < unitCount;
    float3 sum = 0.0f;
    [branch] if (movable) {
        // One register per lane for 32 tests. Drain before the next tile;
        // dense and >1024-body formations never lose a candidate to a cap.
        [loop] for (uint base = 0u; base < hardCount; base += Width*32u) {
            uint hits = 0u;
            const uint stop = min(hardCount, base + Width*32u);
            [loop] for (uint j = base + lane; j < stop; j += Width) {
                const float4 other = bodies[src+j];
                if (j != i && all(box.xy <= other.zw) && all(other.xy <= box.zw))
                    hits |= 1u << ((j - base) / Width);
            }
            [loop] while (hits) {
                const uint j = base + lane + Width*firstbitlow(hits);
                hits &= hits - 1u;
                const LegionHardBody b = LoadBody(j, src, asuint(bodies[5u*hardCount+j]));
                if (b.id == meta.w) continue; // projected at the end, never mixed
                const float2 delta = PairDelta(a, b);
                if (any(delta != 0.0f)) sum += float3(delta, 1.0f);
            }
        }
    }
    partial[lane] = sum;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint stride = Width/2u; stride > 0u; stride >>= 1u) {
        if (lane < stride) partial[lane] += partial[lane+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0u) return;
    const float3 total = partial[0];
    if (total.z == 1.0f) {
        // The sole endpoint was already swept by the original pair solver.
        a.end.xz += total.xy;
    } else if (total.z > 1.0f) {
        // Capped projected Jacobi. Averaging by the number of contacts
        // stalls a compressed row when opposing corrections nearly cancel.
        // Give early passes more reach; retire relaxation on the last two.
        // Bound the net correction independently of the number of bodies.
        const float relaxation = batchBase < 6u ? 1.5f : 1.0f;
        const float limit = 1.5f * a.radius;
        const float2 move = total.xy * min(relaxation, limit / max(MotionLength(total.xy), 1e-5f));
        const float distance = MotionLength(move);
        if (distance > 1e-5f) LegionBodyTryMove(a, move / distance, distance, worldCount);
    }
    if (movable) ProjectController(a);
    if (batchBase == 7u) {
        if (movable) units[meta.y].root.xz = a.end.xz;
    } else {
        const uint dst = hardCount - src;
        bodies[dst+i] = movable ? Bounds(a.start.xz, a.end.xz, a.radius) : box;
        bodies[2u*hardCount+dst+i] = float4(a.end, a.height);
    }
}
