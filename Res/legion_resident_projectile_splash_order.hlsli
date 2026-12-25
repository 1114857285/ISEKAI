#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_SPLASH_ORDER
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_SPLASH_ORDER

// The immutable candidate/order half of EcsWorld::applyProjectileSplash.
// Call after selecting the current flight's real impact center. Evaluate once
// per unique original hurtbox topology row, against the ordered scratch's
// current state (after prior flights and this flight's direct impact).
// No CPU contact/cover answer, damage, shader dispatch or event sink here.
static const uint LegionSplashInvalid = 0u;
static const uint LegionSplashReady = 1u;
static const uint LegionSplashSkip = 2u;
static const uint LegionSplashEqualDistance = 3u;
static const uint LegionSplashOverflow = 4u;
static const uint LegionSplashWorldMutation = 5u;
static const uint LegionSplashScoped = 6u;

static const uint LegionSplashCharactersOnly = 1u;
static const uint LegionSplashScopedRequest = 2u;
static const uint LegionSplashRowKnown = 1u;
static const uint LegionSplashEntityAlive = 2u;
static const uint LegionSplashHurtboxEnabled = 4u;
static const uint LegionSplashHasTransform = 8u;
static const uint LegionSplashCombatStats = 16u;
static const uint LegionSplashCombatAlive = 32u;
static const uint LegionSplashDeployed = 64u;
static const uint LegionSplashDamageableWorld = 128u;
static const uint LegionSplashWorldGateKnown = 256u;
static const uint LegionSplashWorldCanDamage = 512u;
static const uint LegionSplashActorMask = 1023u;
static const uint LegionSplashNeutralFaction = 0u;
static const uint LegionSplashSourceUnauthorized = 0xffffffffu;

struct LegionSplashRequest {
    float3 center; float radius;
    float3 coverOrigin; float damageScale;
    uint sourceEntity, coverSourceOwner, primaryTarget, sourceFaction;
    uint maxTargets, flags;
};

struct LegionSplashPlan {
    int4 cells; // min X, min Z, max X, max Z
    float radiusSq, damageScale;
    uint maxTargets, count;
};

struct LegionSplashActor {
    float3 root; uint entity;
    float3 centerOffset; uint generation;
    int4 cells;
    uint faction, flags, actorOrdinal;
    float invulnerableRemaining;
};

struct LegionSplashRow {
    float3 coverEndpoint; float distanceSq;
    uint entity, generation, actorOrdinal, reserved;
};

struct LegionSplashCover {
    float3 origin; uint sourceOwner;
    float3 endpoint; uint targetOwner;
};

bool LegionSplashFinite(float value) { return (asuint(value) & 0x7f800000u) != 0x7f800000u; }
bool LegionSplashFinite3(float3 value) { return all((asuint(value) & 0x7f800000u) != 0x7f800000u); }
bool LegionSplashFinite4(float4 value) { return all((asuint(value) & 0x7f800000u) != 0x7f800000u); }

uint LegionSplashBegin(LegionSplashRequest request, out LegionSplashPlan plan) {
    plan = (LegionSplashPlan)0;
    // This early out is the original no-splash rule; radius does not select cap.
    if (request.radius <= 0.f || request.maxTargets == 0u) return LegionSplashSkip;
    if (request.flags & LegionSplashScopedRequest) return LegionSplashScoped;
    if ((request.flags & ~(LegionSplashCharactersOnly | LegionSplashScopedRequest)) || request.sourceEntity == 0u ||
        request.sourceFaction > 2u || !LegionSplashFinite3(request.center) || !LegionSplashFinite3(request.coverOrigin) ||
        !LegionSplashFinite(request.radius) || !LegionSplashFinite(request.damageScale)) return LegionSplashInvalid;

    // Native cell conversion is floor(x/4), with individual rounded world
    // bounds. Refuse float-to-int overflow rather than silently dropping rows.
    const precise float2 lo = request.center.xz - request.radius;
    const precise float2 hi = request.center.xz + request.radius;
    const precise float4 cellFloats = floor(float4(lo, hi) * .25f);
    const precise float radiusSq = request.radius * request.radius;
    if (!LegionSplashFinite4(cellFloats) || any(cellFloats < -2147483648.f) || any(cellFloats >= 2147483648.f) ||
        !LegionSplashFinite(radiusSq)) return LegionSplashInvalid;
    plan.cells = int4(cellFloats);
    plan.radiusSq = radiusSq;
    plan.damageScale = request.damageScale;
    plan.maxTargets = request.maxTargets;
    return LegionSplashReady;
}

uint LegionSplashConsider(LegionSplashRequest request, LegionSplashPlan plan, LegionSplashActor actor,
    out LegionSplashRow row) {
    row = (LegionSplashRow)0;
    if (!(actor.flags & LegionSplashRowKnown) || (actor.flags & ~LegionSplashActorMask) ||
        any(actor.cells.xy > actor.cells.zw) || actor.entity == 0u || actor.generation == 0u) return LegionSplashInvalid;
    if (actor.entity == request.sourceEntity || actor.entity == request.primaryTarget ||
        any(actor.cells.xy > plan.cells.zw) || any(actor.cells.zw < plan.cells.xy)) return LegionSplashSkip;

    const uint required = LegionSplashEntityAlive | LegionSplashHurtboxEnabled | LegionSplashHasTransform;
    if ((actor.flags & required) != required) return LegionSplashSkip;
    const bool world = (actor.flags & LegionSplashDamageableWorld) != 0u;
    const bool stats = (actor.flags & LegionSplashCombatStats) != 0u;
    if (stats && actor.faction > 2u) return LegionSplashInvalid;
    if ((request.flags & LegionSplashCharactersOnly) &&
        (world || !stats || actor.faction == LegionSplashNeutralFaction || !(actor.flags & LegionSplashDeployed)))
        return LegionSplashSkip;
    if (!world && (!stats || !(actor.flags & LegionSplashCombatAlive) || actor.faction == request.sourceFaction))
        return LegionSplashSkip;
    if (world && (actor.flags & LegionSplashWorldGateKnown) && !(actor.flags & LegionSplashWorldCanDamage))
        return LegionSplashSkip;

    const precise float3 delta = actor.root - request.center;
    const precise float distanceSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
    if (!LegionSplashFinite(distanceSq)) return LegionSplashInvalid;
    if (!(distanceSq <= plan.radiusSq)) return LegionSplashSkip;
    if (world) return LegionSplashWorldMutation; // capable/unknown game durability, not a miss

    const precise float3 endpoint = actor.root + actor.centerOffset;
    if (!LegionSplashFinite3(endpoint)) return LegionSplashInvalid;
    row.coverEndpoint = endpoint;
    row.distanceSq = distanceSq;
    row.entity = actor.entity;
    row.generation = actor.generation;
    row.actorOrdinal = actor.actorOrdinal;
    return LegionSplashReady;
}

// One lane alone owns this disjoint caller scratch slice. Capacity refers to
// ALL geometrically admitted rows, not authored maxTargets: rejected coverage,
// i-frames or damage may force the native loop to visit arbitrarily deep rows.
// Native sorts by distanceSq only. Exact equal distance makes the phase
// unsupported instead of inventing an entity, atomic or stable-order tie rule.
uint LegionSplashInsert(RWStructuredBuffer<LegionSplashRow> scratch, uint base, uint capacity,
    LegionSplashRow row, inout LegionSplashPlan plan) {
    uint size, stride;
    scratch.GetDimensions(size, stride);
    if (base > size || capacity > size - base || plan.count > capacity || row.reserved != 0u ||
        !LegionSplashFinite(row.distanceSq) || row.distanceSq < 0.f || !row.entity || !row.generation) return LegionSplashInvalid;
    uint insertion = plan.count;
    if (plan.count != 0u) {
        for (uint i = 0; i < plan.count; ++i) {
            const LegionSplashRow previous = scratch[base + i];
            if (previous.distanceSq == row.distanceSq) return LegionSplashEqualDistance;
            if (previous.entity == row.entity) return LegionSplashInvalid; // one true topology occurrence
            if (previous.distanceSq > row.distanceSq && insertion == plan.count) insertion = i;
        }
    }
    if (plan.count == capacity) return LegionSplashOverflow;
    if (plan.count > insertion) {
        for (uint j = plan.count; j > insertion; --j) scratch[base + j] = scratch[base + j - 1u];
    }
    scratch[base + insertion] = row;
    ++plan.count;
    return LegionSplashReady;
}

// Call only while successful native damage commits are below plan.maxTargets.
// Like HasCombatWorldAccess, reject missing deployment before issuing the ray.
// Ready is a QUERY request, not clearance. TraceProjectileWorldCover owns the
// source/target exclusions, cover layers and actual no-hit/hit/unknown result.
uint LegionSplashPrepareCover(LegionSplashRequest request, LegionSplashRow row,
    LegionSplashActor live, out LegionSplashCover cover) {
    cover = (LegionSplashCover)0;
    if (!(live.flags & LegionSplashRowKnown) || (live.flags & ~LegionSplashActorMask) || row.reserved != 0u ||
        row.entity != live.entity || row.generation != live.generation || row.actorOrdinal != live.actorOrdinal ||
        !LegionSplashFinite(live.invulnerableRemaining)) return LegionSplashInvalid;
    if (live.flags & LegionSplashDamageableWorld) return LegionSplashWorldMutation;
    const uint required = LegionSplashEntityAlive | LegionSplashHurtboxEnabled | LegionSplashHasTransform |
        LegionSplashCombatStats | LegionSplashCombatAlive | LegionSplashDeployed;
    if ((live.flags & required) != required || live.invulnerableRemaining > 0.f ||
        request.coverSourceOwner == LegionSplashSourceUnauthorized) return LegionSplashSkip;
    const precise float3 currentEndpoint = live.root + live.centerOffset;
    if (!LegionSplashFinite3(request.coverOrigin) || !LegionSplashFinite3(currentEndpoint) ||
        any(asuint(currentEndpoint) != asuint(row.coverEndpoint))) return LegionSplashInvalid;
    cover.origin = request.coverOrigin;
    cover.sourceOwner = request.coverSourceOwner;
    cover.endpoint = row.coverEndpoint;
    cover.targetOwner = row.entity;
    return LegionSplashReady;
}

#endif
