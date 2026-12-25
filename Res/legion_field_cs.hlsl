// One workgroup owns one query and only one output. Stable dense-order
// tie break. No top-K or distance cap for tactical scores.
#include "legion_resident_crowd_math.hlsli"
cbuffer Batch : register(b0) { uint count; uint epoch; };
#include "legion_field_types.hlsli"
StructuredBuffer<Actor> roster : register(t0);
StructuredBuffer<float4> blockBounds : register(t1);
RWStructuredBuffer<Decision> decisions : register(u0);

// BattlefieldTargetSelection::Score, including medic height and wounded priority.
// Compute this from the observation snapshot, not a later render transform.
float Score(Actor q, Actor b, float d2) {
    bool back = (q.flags & Backline) != 0;
    bool breaker = (q.flags & Breaker) != 0;
    float2 delta = b.position.xz - q.slot;
    float forward = dot(delta, q.front);
    float s = d2;
    if (q.preferred == b.id && q.preferredGen == b.generation) s -= back ? 900.0 : 260.0;
    s -= (1.0 - b.health) * (back ? 260.0 : 140.0);
    if (b.flags & HasTactic) {
        if (b.squad == q.targetSquad) s -= 420.0;
        if (b.flags & Ranged) s += back ? -60.0 : 120.0;
        if (breaker && (b.flags & Backline) && forward > 6.0) {
            s -= 760.0;
            s -= min(dot(q.position.xz - q.slot, q.front), 36.0) * 10.0;
        }
        if ((q.flags & Shield) && (b.flags & Backline) && forward > q.depth * 0.65) s += 520.0;
    }
    float3 dm = b.position - q.medic;
    if (q.priority > 0 && dot(dm, dm) <= 14.5 * 14.5) s -= q.priority;
    if (back) {
        float r = max(2.2 * q.radius, 10.0);
        if (dot(delta, delta) <= r*r || forward < -2.0) s -= (q.flags & Threatened) ? 1850.0 : 1200.0;
        else s += max(0.0, forward) * 7.0;
    } else {
        s += abs(delta.x) * 5.0;
        if (forward < -4.0) s += 950.0;
        if (breaker && forward > 10.0) s -= min(forward, 60.0) * 6.0;
    }
    return s;
}

#define LANES 64
groupshared float best[LANES];
groupshared uint index[LANES];
groupshared float3 steering[LANES];
groupshared uint3 nearby[LANES];

[numthreads(LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const Actor a = roster[group.x];
    const bool steer = (a.flags & Steer) != 0;
    const bool scan = (a.flags & Scan) != 0;
    Decision result = (Decision)0;
    result.epoch = epoch;
    result.id = a.id;
    result.generation = a.generation;
    if (!steer && !scan) {
        if (lane == 0) decisions[group.x] = result;
        return;
    }

    CrowdQuery query = (CrowdQuery)0;
    query.entity = a.id;
    query.center = a.position;
    query.faction = a.faction;
    query.safeFront = float3(a.front.x, 0, a.front.y);
    const float radiusSq = (a.flags & EliteSword) ? CrowdAwarenessRadius * CrowdAwarenessRadius : CrowdContactRadiusSq;
    uint ordinal = count;
    float score = asfloat(0x7f7fffffu);
    float3 total = float3(0, 0, 1);
    uint3 hits = uint3(0,0,0);
    [loop] for (uint i = lane; i < count; i += LANES) {
        // A whole wave can ignore a spatially disjoint 32-actor block.
        // The unrestricted tactical selector must still inspect distant units.
        if (!scan) {
            float4 bounds = blockBounds[i / 32u];
            float2 separation = a.position.xz - clamp(a.position.xz, bounds.xy, bounds.zw);
            [branch] if (dot(separation, separation) > radiusSq + 0.0001f) continue;
        }
        // Most actors are keeping their current target. Reject their far
        // neighbours on the first 12 bytes, before fetching the full record.
        float2 offset = a.position.xz - roster[i].position.xz;
        float d2 = dot(offset, offset);
        [branch] if (!scan && d2 > radiusSq) continue;
        Actor b = roster[i];
        if (!(b.flags & Eligible) || b.id == a.id) continue;
        if (scan && b.faction != a.faction) {
            float s = Score(a, b, d2);
            if (s < score) { score = s; ordinal = i; }
        }
        if (steer && (b.flags & OnGround) && d2 <= radiusSq) {
            // A coincident pair needs move and pressure directions calculated
            // later during this AI action. Defer the whole query, never mix.
            if (d2 <= CrowdNearOverlapSq) { hits.z = 1; continue; }
            CrowdCandidate other = (CrowdCandidate)0;
            other.entity = b.id;
            other.faction = b.faction;
            other.livePosition = b.position;
            other.eligibility = CrowdRequired;
            CrowdPair pair = EvaluateCrowdPair(query, other, radiusSq);
            total.xy += pair.push;
            if (pair.mode == CrowdTangentEnemyContribution) total.z = min(total.z, pair.contactScale);
            hits.x += d2 <= CrowdContactRadiusSq ? pair.hostile : 0;
            hits.y += pair.hostile;
            hits.z |= pair.invalid | pair.nearOverlap;
        }
    }
    best[lane] = score;
    index[lane] = ordinal;
    steering[lane] = total;
    nearby[lane] = hits;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint n = LANES / 2; n > 0; n >>= 1) {
        if (lane < n) {
            uint r = lane + n;
            if (best[r] < best[lane] || (best[r] == best[lane] && index[r] < index[lane])) {
                best[lane] = best[r];
                index[lane] = index[r];
            }
            steering[lane] = float3(steering[lane].xy + steering[r].xy, min(steering[lane].z, steering[r].z));
            nearby[lane] += nearby[r];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0) {
        if (index[0] < count && CrowdFinite(best[0])) {
            Actor b = roster[index[0]];
            result.flags |= Scan;
            result.target = b.id;
            result.targetGen = b.generation;
            result.score = best[0];
        }
        if (steer && !nearby[0].z && CrowdFinite3(steering[0])) {
            result.flags |= Steer;
            result.push = steering[0].xy;
            result.contactScale = steering[0].z;
            result.contacts = min(8u, nearby[0].x);
            result.awareness = min(8u, nearby[0].y);
        }
        decisions[group.x] = result;
    }
}
