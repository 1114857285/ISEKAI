#ifndef ISEKAI_LEGION_RESIDENT_CROWD_MATH_HLSLI
#define ISEKAI_LEGION_RESIDENT_CROWD_MATH_HLSLI

// Authority belongs to the producer of a dependency-safe live footprint.
// This shader only implements the pure EcsWorld.cpp sampleCrowdEntity fold
// and its immediate consumers. A previous-frame or all-actors-old snapshot
// is not an equivalent input when an earlier actor has already committed.
struct CrowdQuery {
    float3 center; uint entity;
    float3 moveDirection; uint generation;
    float3 pressureDirection; uint faction;
    float3 safeFront; uint flags;
    float targetDistance; float moveSpeedScale; float forwardPressureScale; float contactMoveScale;
    uint candidateOffset; uint candidateCount; uint pad0; uint pad1;
};

struct CrowdCandidate {
    float3 livePosition; uint entity;
    uint generation; uint faction; uint eligibility; uint sourceOrdinal;
};

struct CrowdResult {
    float3 moveDirection; uint entity;
    float3 pressureDirection; uint generation;
    float2 push; float2 pressureDelta;
    float contactMoveScale; float moveSpeedScale; float forwardPressureScale; uint hostile;
    uint eligible; uint applied; uint invalid; uint nearOverlap;
    uint hashLo; uint hashHi; uint status; uint pad;
};

static const uint CrowdEliteSword = 1u;
static const uint CrowdSlotAlive = 1u << 0;
static const uint CrowdHasTransform = 1u << 1;
static const uint CrowdSimulationActive = 1u << 2;
static const uint CrowdHasCombatStats = 1u << 3;
static const uint CrowdCombatAlive = 1u << 4;
static const uint CrowdHurtboxDisabled = 1u << 5;
static const uint CrowdLaunching = 1u << 6;
static const uint CrowdRagdoll = 1u << 7;
static const uint CrowdRequired = CrowdSlotAlive | CrowdHasTransform | CrowdSimulationActive | CrowdHasCombatStats | CrowdCombatAlive;
static const uint CrowdExcluded = CrowdHurtboxDisabled | CrowdLaunching | CrowdRagdoll;

static const uint CrowdComplete = 1u;
static const uint CrowdBadCandidateRange = 2u;
static const uint CrowdBadSourceOrder = 3u;
static const uint CrowdAllyContribution = 1u;
static const uint CrowdOverlapEnemyContribution = 2u;
static const uint CrowdTangentEnemyContribution = 3u;
static const float CrowdAllyRadiusSq = 1.35f * 1.35f;
static const float CrowdContactRadiusSq = 1.65f * 1.65f;
static const float CrowdAwarenessRadius = 6.50f;
static const float CrowdNearOverlapSq = 1.0e-5f;

bool CrowdFinite(float f) { return (asuint(f) & 0x7f800000u) != 0x7f800000u; }

bool CrowdFinite3(float3 v) { return CrowdFinite(v.x) && CrowdFinite(v.y) && CrowdFinite(v.z); }

float CrowdLengthSq(float3 v) {
    precise float square = v.x * v.x + v.y * v.y + v.z * v.z;
    return square;
}

float3 CrowdNormalizeOr(float3 v, float3 fallback) {
    const float square = CrowdLengthSq(v);
    if (!CrowdFinite(square) || square <= 1.0e-6f) return fallback;
    precise float inverseLength = 1.0f / sqrt(square);
    precise float3 unit = v * inverseLength;
    return unit;
}

float CrowdClamp01(float value) { return CrowdFinite(value) ? max(0.0f, min(1.0f, value)) : 0.0f; }

float2 CrowdOverlapDirection(uint self, uint other, float2 heading) {
    if (self == other) return float2(0.0f, 0.0f);
    const float sign = self < other ? 1.0f : -1.0f;
    const bool xAxis = ((self ^ other) & 1u) != 0u;
    const float2 direction = xAxis ? float2(sign, 0.0f) : float2(0.0f, sign);
    const bool finiteHeading = CrowdFinite(heading.x) && CrowdFinite(heading.y);
    const float absX = finiteHeading ? abs(heading.x) : 0.0f;
    const float absZ = finiteHeading ? abs(heading.y) : 1.0f;
    return (xAxis && absX > absZ) || (!xAxis && absZ > absX)
        ? float2(-direction.y, direction.x) : direction;
}

// Exactly the native CollisionReceiptMix operation (word XOR, then 64-bit
// multiplication by 0x100000001b3), split into two SM5.0 uint words.
uint2 CrowdMix(uint2 digest, uint2 word) {
    digest ^= word;
    const uint a = (digest.x & 0xffffu) * 0x1b3u;
    const uint b = (digest.x >> 16u) * 0x1b3u;
    const uint low = a + (b << 16u);
    const uint carry = (b >> 16u) + (low < a ? 1u : 0u);
    return uint2(low, carry + digest.y * 0x1b3u + (digest.x << 8u));
}

struct CrowdPair {
    float2 push;
    float2 pressureDelta;
    float contactScale;
    uint eligible;
    uint invalid;
    uint nearOverlap;
    uint hostile;
    uint mode;
    // Keep the exact sequence of *actual* additions. Adding zero to an
    // accumulator the CPU did not touch can still change its signed-zero bits.
    bool writesPressure;
};

float CrowdRadiusSq(CrowdQuery query) {
    return (query.flags & CrowdEliteSword) != 0u && query.targetDistance <= CrowdAwarenessRadius
        ? CrowdAwarenessRadius * CrowdAwarenessRadius : CrowdContactRadiusSq;
}

CrowdPair EvaluateCrowdPair(CrowdQuery query, CrowdCandidate other, float radiusSq) {
    CrowdPair pair = (CrowdPair)0;
    if (other.entity == 0u || other.entity == query.entity ||
        (other.eligibility & (CrowdSlotAlive | CrowdHasTransform)) != (CrowdSlotAlive | CrowdHasTransform)) return pair;

    precise float3 fromOther = float3(query.center.x - other.livePosition.x, 0.0f, query.center.z - other.livePosition.z);
    const float distanceSq = CrowdLengthSq(fromOther);
    const bool distanceFinite = CrowdFinite3(query.center) && CrowdFinite3(other.livePosition) && CrowdFinite(distanceSq);
    if (distanceFinite && distanceSq > radiusSq) return pair;
    if ((other.eligibility & CrowdRequired) != CrowdRequired || (other.eligibility & CrowdExcluded) != 0u || other.faction == 0u) return pair;
    if (!distanceFinite) { pair.invalid = 1u; return pair; }

    pair.eligible = 1u;
    const bool nearOverlap = distanceSq <= CrowdNearOverlapSq;
    pair.nearOverlap = nearOverlap ? 1u : 0u;
    const float2 overlap = nearOverlap ? CrowdOverlapDirection(query.entity, other.entity, query.moveDirection.xz) : float2(0.0f, 0.0f);
    const float2 pressure = nearOverlap ? CrowdOverlapDirection(query.entity, other.entity, query.pressureDirection.xz) : float2(0.0f, 0.0f);
    precise float2 pressureOffset = pressure - overlap;

    if (other.faction == query.faction) {
        if (distanceSq <= CrowdAllyRadiusSq) {
            precise float weight = 1.0f - CrowdClamp01(distanceSq / CrowdAllyRadiusSq);
            precise float scale = weight * 0.35f;
            const float2 away = nearOverlap ? overlap : CrowdNormalizeOr(fromOther, query.safeFront).xz;
            precise float2 push = away * scale;
            precise float2 pressureDelta = pressureOffset * scale;
            pair.push = push;
            pair.pressureDelta = pressureDelta;
            pair.writesPressure = nearOverlap;
            pair.mode = CrowdAllyContribution;
        }
        return pair;
    }

    pair.hostile = 1u; // In the awareness radius, even without close contact.
    if (distanceSq > CrowdContactRadiusSq) return pair;
    if (!nearOverlap) {
        precise float3 toOther = fromOther * -1.0f;
        precise float enemyFront = toOther.x * query.safeFront.x + toOther.z * query.safeFront.z;
        if (!(enemyFront > -0.35f)) return pair;
    }

    precise float weight = 1.0f - CrowdClamp01(distanceSq / CrowdContactRadiusSq);
    precise float scale = weight * 0.42f;
    precise float contactScale = 0.42f + (1.0f - weight) * 0.42f;
    const float side = ((query.entity ^ other.entity) & 1u) != 0u ? 1.0f : -1.0f;
    precise float2 tangent = float2(-query.safeFront.z * side, query.safeFront.x * side);
    precise float2 push = (nearOverlap ? overlap : tangent) * scale;
    precise float2 pressureDelta = pressureOffset * scale;
    pair.contactScale = contactScale;
    pair.push = push;
    pair.pressureDelta = pressureDelta;
    pair.writesPressure = nearOverlap;
    pair.mode = nearOverlap ? CrowdOverlapEnemyContribution : CrowdTangentEnemyContribution;
    return pair;
}

CrowdResult InitialCrowdResult(CrowdQuery query) {
    CrowdResult result = (CrowdResult)0;
    result.moveDirection = query.moveDirection;
    result.pressureDirection = query.pressureDirection;
    result.entity = query.entity;
    result.generation = query.generation;
    result.contactMoveScale = query.contactMoveScale;
    result.moveSpeedScale = query.moveSpeedScale;
    result.forwardPressureScale = query.forwardPressureScale;
    result.hashLo = 0x84222325u;
    result.hashHi = 0xcbf29ce4u;
    return result;
}

void AccumulateCrowdPair(CrowdPair pair, CrowdCandidate other, inout CrowdResult result) {
    result.eligible += pair.eligible;
    result.invalid += pair.invalid;
    result.nearOverlap += pair.nearOverlap;
    result.hostile = min(result.hostile + pair.hostile, 8u);
    if (pair.mode == 0u) return;
    precise float2 push = result.push + pair.push;
    result.push = push;
    if (pair.writesPressure) {
        precise float2 pressureDelta = result.pressureDelta + pair.pressureDelta;
        result.pressureDelta = pressureDelta;
    }
    if (pair.mode != CrowdAllyContribution && pair.contactScale < result.contactMoveScale) {
        result.contactMoveScale = pair.contactScale;
    }
    ++result.applied;
    uint2 digest = CrowdMix(uint2(result.hashLo, result.hashHi), uint2(other.entity, other.generation));
    digest = CrowdMix(digest, uint2(pair.mode, 0u));
    digest = CrowdMix(digest, uint2(asuint(result.push.x), 0u));
    digest = CrowdMix(digest, uint2(asuint(result.push.y), 0u));
    digest = CrowdMix(digest, uint2(asuint(result.pressureDelta.x), 0u));
    digest = CrowdMix(digest, uint2(asuint(result.pressureDelta.y), 0u));
    digest = CrowdMix(digest, uint2(asuint(result.contactMoveScale), 0u));
    result.hashLo = digest.x;
    result.hashHi = digest.y;
}

void FinishCrowdResult(inout CrowdResult result) {
    const float3 push = float3(result.push.x, 0.0f, result.push.y);
    if (CrowdLengthSq(push) > 1.0e-4f) {
        precise float3 blended = result.moveDirection * 0.82f + push * 0.55f;
        result.moveDirection = CrowdNormalizeOr(blended, result.moveDirection);
    }
    precise float3 pressurePush = push + float3(result.pressureDelta.x, 0.0f, result.pressureDelta.y);
    if (CrowdLengthSq(pressurePush) > 1.0e-4f) {
        precise float3 blended = result.pressureDirection * 0.78f + pressurePush * 0.50f;
        result.pressureDirection = CrowdNormalizeOr(blended, result.pressureDirection);
    }
    precise float speed = result.moveSpeedScale * result.contactMoveScale;
    precise float pressure = result.forwardPressureScale * max(0.38f, result.contactMoveScale);
    result.moveSpeedScale = speed;
    result.forwardPressureScale = pressure;
    result.status = CrowdComplete;
}

#endif
