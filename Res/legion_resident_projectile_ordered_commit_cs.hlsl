#include "legion_resident_projectile_ordered_commit.hlsli"
#include "legion_resident_projectile_splash_order.hlsli"
#include "legion_resident_projectile_launch_math.hlsli"
#include "legion_resident_flight_kick.hlsli"
#include "legion_resident_projectile_geometry.hlsli"
#include "legion_resident_projectile_candidate_diagnostic_abi.hlsli"
#define LEGION_PROJECTILE_INTENT_WORLD
#include "legion_resident_projectile_world_cs.hlsl"

// One owning lane walks the original dense projectile pool. u0/u1/u3/u4/u5 are
// PRIVATE, disposable storage. No state from them can become authoritative
// until an independently stamped u2 reports Prepared after the whole batch.
// The host must not alias any of these with inputs/live actor resources and
// must order/range-check descriptors, fences and any later consumer separately.

static const uint TxnSlotHasTransform = 1u, TxnSlotOwnerExists = 2u, TxnSlotOwnerDeployed = 4u,
    TxnSlotBelongsToVisit = 8u, TxnSlotActive = 16u, TxnSlotSimulationActive = 0x100u, TxnSlotOrdinaryFlight = 0x200u,
    TxnSlotHasSplash = 0x400u;
static const uint TxnInputsComplete = 1u, TxnAllowPlainSplash = 2u, TxnAllowEliteLaunch = 4u,
    BatchDeviceCandidates = 8u;
static const uint TxnSplashSourceReady = 1u, TxnSplashPlainNoLaunch = 2u, TxnSplashDeferredLaunchShadow = 4u;
static const uint TxnLaunchSourceReady = 1u, TxnLaunchWorldTerminalSafe = 2u, TxnLaunchScratchTouched = 1u;
static const uint TxnSkip = 0u, TxnExpire = 1u, TxnAdvance = 2u;
static const uint TxnRejected = 1u, TxnPrepared = 2u;
static const uint TxnRejectPlan = 1u, TxnRejectCapacity = 2u, TxnRejectActor = 3u, TxnRejectSlot = 4u,
    TxnRejectSegment = 5u, TxnRejectUnhandledSplash = 6u, TxnRejectLaunchRequired = 7u,
    TxnRejectLaunchWorld = 8u, TxnRejectLaunchState = 9u, TxnRejectLaunchLaterRagdoll = 10u,
    TxnRejectDeviceCandidates = 11u,
    TxnRejectOrderedBase = 0x100u, TxnRejectSplashBase = 0x200u;
static const uint TxnNoRow = 0xffffffffu;

struct TxnRawSlot {
    ProjectileSelectKey key;
    uint denseOrdinal, advanceOrdinal, flags, sourceOwner;
    float remainingSeconds, gravity;
    uint sourceGeneration, reserved;
    float3 start; float reservedStart;
    float3 velocity; float reservedVelocity;
};

struct TxnBatchPlan {
    uint stepLo, stepHi, phaseToken, worldRevision;
    uint visitLo, visitHi, epoch, tokenLo;
    uint tokenHi, slotCount, advanceCount, actorCount;
    uint flags, splashScratchCapacity, splashEffectCapacity;
    float dt;
};

// Result ABI shared with the device candidate producer and C++ descriptor.
struct ProjectileCandidatesResult { // 80 B
    ProjectileSelectKey key;
    uint segmentOrdinal, segmentRevision, status, count;
    uint observedCount, entryBase, owner, actorCount;
    uint2 visit;
    uint epoch, reserved;
};

struct TxnSplashSpec {
    ProjectileSelectKey key;
    float radius, damageScale, knockback;
    uint maxTargets;
    uint targetFlags, sourceFaction, coverSourceOwner, sourceCaps;
};

struct TxnSplashActorSeed {
    LegionSplashActor actor;
    uint motionIndex, residentIndex, geometryRevision, reserved;
};

struct TxnSplashEffect {
    ProjectileSelectKey key;
    uint actorOrdinal, entity, generation, died;
    float healthBefore, healthAfter, appliedDamage, appliedHitStun;
};

struct TxnSlotResult {
    LegionProjectileOrderedResult ordered;
    float3 position; float remainingSeconds;
    float3 velocity; uint disposition;
    uint expires, splashEffectBase, splashEffectCount, denseOrdinal;
};

struct TxnLaunchMetadata {
    ProjectileSelectKey key;
    uint projectileKind, actionSerial, flags, reserved;
};

struct TxnReceipt {
    uint stepLo, stepHi, phaseToken, worldRevision;
    uint visitLo, visitHi, epoch, tokenLo;
    uint tokenHi, status, reason, firstFailedDense;
    uint slotsResolved, advanceResolved, actorCount, splashEffectCount;
    uint launchAppliedCount, launchDirectCount, launchSplashCount, launchRagdollCount;
    uint launchOrderHash, launchDamageHash, rejectedActor, rejectDetail;
};

// Do not pass the optional raw witness through the nested solver's inout
// state. Fetch it once at the final publisher, on this exact failure only.
struct TxnOutputReceipt {
    TxnReceipt summary;
    ProjectileCandidateDiagnostic candidateDiagnostic;
};

struct TxnFlightKick {
    float3 kick; float duration;
    uint flags, pad0, pad1, pad2;
};

static const uint TxnResidentKickSlotCount = 4096u;

// Failure-only words in the existing receipt, not in scratch gameplay state.
// Keep the stages/bit positions in sync with OrderedCommitAbi::RejectionDetail.
static const uint TxnDetailOrderedSample = 1u, TxnDetailSplashRequest = 2u, TxnDetailSplashGatherActor = 3u,
    TxnDetailSplashGatherCandidate = 4u, TxnDetailSplashPayload = 5u, TxnDetailSplashRecheckActor = 6u,
    TxnDetailSplashCoverPrepare = 7u, TxnDetailSplashCoverTrace = 8u, TxnDetailSplashArmor = 9u,
    TxnDetailDeviceCandidates = 10u;
static const uint TxnSplashActorIdentity = 1u, TxnSplashActorPose = 2u, TxnSplashActorIndex = 3u,
    TxnSplashActorCellMembership = 4u;
static const uint TxnCandidateBuffer = 1u, TxnCandidateStatus = 2u, TxnCandidateIdentity = 3u,
    TxnCandidateRange = 4u;
static const uint TxnCandidatesComplete = 0x80000000u, TxnCandidatesPerFlight = 256u;

void TxnNoteRejection(inout TxnReceipt receipt, uint stage, uint ordinal, uint entity, uint lanes, uint inner) {
    receipt.rejectedActor = entity;
    const uint indexCode = ordinal < 0x1fffu ? ordinal + 1u : 0u;
    receipt.rejectDetail = (stage << 28u) | (min(inner, 0x7fu) << 21u) | ((lanes & 0xffu) << 13u) | indexCode;
}

uint TxnSplashFailure(inout TxnReceipt receipt, uint state, uint stage, uint ordinal, uint entity, uint inner) {
    if (state == LegionSplashInvalid) TxnNoteRejection(receipt, stage, ordinal, entity, 0u, inner);
    return TxnRejectSplashBase | state;
}

StructuredBuffer<LegionProjectileOrderedActor> transactionActorSeed : register(t0);
StructuredBuffer<LegionProjectileOrderedFlight> transactionFlights : register(t1);
StructuredBuffer<ProjectileWorldResult> transactionShafts : register(t2);
StructuredBuffer<LegionProjectileOrderedSample> transactionSamples : register(t3);
StructuredBuffer<TxnRawSlot> transactionRawSlots : register(t4);
StructuredBuffer<TxnBatchPlan> transactionPlan : register(t5);
// t6–t8: immutable actual world catalog/solids/terrain from shared include.
StructuredBuffer<TxnSplashSpec> transactionSplashSpecs : register(t9);
StructuredBuffer<TxnSplashActorSeed> transactionSplashActorSeed : register(t10);
StructuredBuffer<ProjectileBodySegment> transactionSegments : register(t11);
StructuredBuffer<LegionProjectileGeometryRow> transactionGeometry : register(t12);
StructuredBuffer<ResidentActor> transactionResidents : register(t13);
StructuredBuffer<LegionProjectileLaunchActor> transactionLaunchActorSeed : register(t14);
StructuredBuffer<TxnLaunchMetadata> transactionLaunchFlights : register(t15);
StructuredBuffer<ProjectileCandidatesResult> transactionCandidates : register(t16);
StructuredBuffer<ProjectileCandidateDiagnostic> transactionCandidateDiagnostics : register(t17);
RWStructuredBuffer<LegionProjectileOrderedActor> transactionActorScratch : register(u0);
RWStructuredBuffer<TxnSlotResult> transactionSlotScratch : register(u1);
RWStructuredBuffer<TxnOutputReceipt> transactionReceipt : register(u2);
RWStructuredBuffer<LegionSplashRow> transactionSplashScratch : register(u3);
RWStructuredBuffer<TxnSplashEffect> transactionSplashEffects : register(u4);
RWStructuredBuffer<LegionProjectileLaunchActor> transactionLaunchActorScratch : register(u5);
RWStructuredBuffer<TxnFlightKick> transactionKickScratch : register(u6);
RWStructuredBuffer<ResidentFlightKick> transactionKickMailbox : register(u7);

uint TxnClassifyLifetime(TxnRawSlot slot, float dt, out float remaining) {
    remaining = slot.remainingSeconds;
    if (!(slot.flags & TxnSlotSimulationActive)) return TxnSkip;
    const uint required = TxnSlotHasTransform | TxnSlotOwnerDeployed | TxnSlotBelongsToVisit | TxnSlotActive;
    if ((slot.flags & required) != required) return TxnExpire;
    const precise float debited = remaining - dt;
    remaining = debited;
    return remaining <= 0.f ? TxnExpire : TxnAdvance;
}

bool TxnAdvanceGeometry(TxnRawSlot slot, ProjectileBodySegment segment, float dt, out float3 velocity) {
    const precise float down = max(0.f, slot.gravity) * dt;
    const precise float newY = slot.velocity.y - down;
    velocity = float3(slot.velocity.x, newY, slot.velocity.z);
    const precise float3 travel = velocity * dt;
    const precise float3 proposed = slot.start + travel;
    // Validate the actual staged geometry belongs to this recomputed flight.
    // No CPU collision outcome is an input to these comparisons.
    return ProjectileSelectSameKey(slot.key, segment.key) && slot.sourceOwner == segment.sourceOwner &&
        all(isfinite(velocity)) && all(isfinite(proposed)) && all(asuint(slot.start) == asuint(segment.start)) &&
        all(asuint(proposed) == asuint(segment.end)) && (segment.flags & ProjectileBodyOriginalMode);
}

bool TxnResidentActorGeometry(TxnSplashActorSeed seed, out LegionProjectileGeometryRow geometry) {
    geometry = (LegionProjectileGeometryRow)0;
    const LegionSplashActor live = seed.actor;
    uint geometryN, stride;
    transactionGeometry.GetDimensions(geometryN, stride);
    if (stride != 112u || live.actorOrdinal >= geometryN || seed.motionIndex == TxnNoRow || seed.residentIndex == TxnNoRow)
        return false;
    geometry = transactionGeometry[live.actorOrdinal];
    return geometry.actorOrdinal == live.actorOrdinal && geometry.entity == live.entity && geometry.generation == live.generation &&
        geometry.residentIndex == seed.residentIndex && geometry.revision == seed.geometryRevision &&
        geometry.revision == worldRevision && geometry.phaseToken == phaseToken && geometry.epoch == epoch &&
        all(geometry.step == uint2(stepLo, stepHi)) && all(geometry.visit == uint2(visitLo, visitHi)) &&
        geometry.life != TxnNoRow && !geometry.reserved && (geometry.flags & LegionGeometryBoundPose) && all(isfinite(geometry.root));
}

bool TxnResidentTargetRoot(TxnSplashActorSeed seed, out float3 root) {
    root = 0.0f;
    LegionProjectileGeometryRow geometry;
    if (!TxnResidentActorGeometry(seed, geometry) || !(geometry.flags & LegionGeometryExactRoot) ||
        any(asuint(geometry.root) != asuint(seed.actor.root))) return false;
    root = geometry.root;
    return true;
}

bool TxnOverlapCells(int4 actorCells, int4 planCells) {
    return all(actorCells.xy <= planCells.zw) && all(actorCells.zw >= planCells.xy);
}

bool TxnReadSplashActor(uint ordinal, LegionSplashRequest request, LegionSplashPlan plan, out LegionSplashActor live, out uint inner) {
    const TxnSplashActorSeed seed = transactionSplashActorSeed[ordinal];
    live = seed.actor;
    const LegionProjectileOrderedActor current = transactionActorScratch[ordinal];
    inner = TxnSplashActorIdentity;
    if (seed.reserved != 0u || live.actorOrdinal != ordinal || live.entity != current.entity || live.generation != current.generation ||
        seed.geometryRevision != current.geometryRevision || !(current.flags & LegionOrderedActorKnown)) return false;
    inner = 0u;
    if (!(live.flags & LegionSplashDamageableWorld)) {
        if (current.vitals.combatAlive == 0u) live.flags &= ~LegionSplashCombatAlive;
        if (!(current.flags & LegionOrderedActorHurtbox)) live.flags &= ~LegionSplashHurtboxEnabled;
    }
    live.invulnerableRemaining = current.vitals.invulnerableRemaining;
    const uint needed = LegionSplashRowKnown | LegionSplashEntityAlive | LegionSplashHurtboxEnabled | LegionSplashHasTransform;
    if ((live.flags & needed) != needed || live.entity == request.sourceEntity || live.entity == request.primaryTarget) return true;
    if (!(live.flags & LegionSplashDamageableWorld) && (!(live.flags & LegionSplashCombatStats) ||
        !(live.flags & LegionSplashCombatAlive) || live.faction == request.sourceFaction)) return true;
    if ((request.flags & LegionSplashCharactersOnly) && ((live.flags & LegionSplashDamageableWorld) ||
        !(live.flags & LegionSplashCombatStats) || live.faction == LegionSplashNeutralFaction || !(live.flags & LegionSplashDeployed))) return true;
    if ((live.flags & (LegionSplashDamageableWorld | LegionSplashWorldGateKnown | LegionSplashWorldCanDamage)) ==
        (LegionSplashDamageableWorld | LegionSplashWorldGateKnown)) return true;
    if (live.flags & LegionSplashDamageableWorld) return true; // immutable world transform; helper refuses a reachable durability mutation

    // Route both gather and recheck through the same device geometry. These
    // transactions still compare to native order; detect a new or vanished
    // candidate before filtering. Never turn a changed candidate into Miss.
    const bool nativeOverlap = TxnOverlapCells(live.cells, plan.cells);
    LegionProjectileGeometryRow geometry;
    const bool deviceCells = TxnResidentActorGeometry(seed, geometry) && (geometry.flags & LegionGeometryReady);
    if (deviceCells) {
        if (TxnOverlapCells(geometry.cells, plan.cells) != nativeOverlap) {
            inner = TxnSplashActorCellMembership;
            return false;
        }
        live.cells = geometry.cells;
    }
    if (!nativeOverlap) return true; // legacy comparison scope only; not a complete device candidate list
    const uint parity = LegionGeometryExactRoot | LegionGeometryCellParity;
    if (!deviceCells || (geometry.flags & parity) != parity || any(asuint(live.root) != asuint(geometry.root))) {
        inner = TxnSplashActorPose;
        return false;
    }
    live.root = geometry.root;
    return true;
}

bool TxnEliteSourceReady(TxnBatchPlan batch, LegionProjectileOrderedFlight flight, TxnSplashSpec spec) {
    return ProjectileSelectSameKey(flight.key, spec.key) && (batch.flags & TxnAllowPlainSplash) &&
        spec.sourceCaps == (TxnSplashSourceReady | TxnSplashDeferredLaunchShadow) &&
        flight.sourceOwner && spec.coverSourceOwner == flight.sourceOwner && spec.sourceFaction <= 2u &&
        !(spec.targetFlags & ~LegionSplashCharactersOnly) && spec.maxTargets &&
        spec.radius > 0.f && LegionSplashFinite(spec.radius) &&
        LegionSplashFinite(spec.damageScale) && LegionSplashFinite(spec.knockback);
}

bool TxnEliteMetadata(ProjectileSelectKey current, TxnLaunchMetadata launch) {
    return (launch.flags & TxnLaunchSourceReady) && !(launch.flags & ~(TxnLaunchSourceReady | TxnLaunchWorldTerminalSafe)) &&
        !launch.reserved && ProjectileSelectSameKey(current, launch.key) &&
        (launch.projectileKind == LegionLaunchEliteMeteor || launch.projectileKind == LegionLaunchEliteBurstArrow);
}

bool TxnEmptyMetadata(TxnLaunchMetadata launch) {
    return !launch.key.entity && !launch.key.generation && !launch.key.creationLo && !launch.key.creationHi &&
        !launch.key.stepLo && !launch.key.stepHi && !launch.key.phaseToken && !launch.key.worldRevision &&
        !launch.projectileKind && !launch.actionSerial && !launch.flags && !launch.reserved;
}

bool TxnLaunchRoot(uint ordinal, LegionProjectileOrderedActor target, out float3 root) {
    root = 0.f;
    const TxnSplashActorSeed seed = transactionSplashActorSeed[ordinal];
    return !seed.reserved && seed.actor.actorOrdinal == ordinal && seed.actor.entity == target.entity &&
        seed.actor.generation == target.generation && seed.geometryRevision == target.geometryRevision &&
        (seed.actor.flags & LegionSplashHasTransform) && TxnResidentTargetRoot(seed, root);
}

LegionProjectileLaunchEvent TxnLaunchEvent(TxnLaunchMetadata meta, TxnSlotResult slot, float3 root,
    LegionProjectileOrderedActor target, float damage) {
    LegionProjectileLaunchEvent event = (LegionProjectileLaunchEvent)0;
    event.impactCenter = slot.position;
    event.projectileKind = meta.projectileKind;
    event.projectileVelocity = slot.velocity;
    event.actionSerial = meta.actionSerial;
    event.postDamageTargetRoot = root;
    event.damageGateValue = damage;
    event.entity = target.entity;
    event.generation = target.generation;
    return event;
}

bool TxnEliteWorldContact(TxnLaunchMetadata launch, ProjectileWorldResult shaft, ProjectileSelectResult selection) {
    // Real prephase proof: native scoped world callback absent and no possible
    // world durability target. A matched ordinary world shaft is still needed.
    return (launch.flags & TxnLaunchWorldTerminalSafe) && shaft.status == ProjectileWorldHit &&
        ProjectileSelectSameKey(launch.key, shaft.candidate.key) && selection.lane == ProjectileLaneWorld &&
        ((selection.kind == ProjectileContactSolid && shaft.candidate.kind == ProjectileCandidateSolid) ||
         (selection.kind == ProjectileContactTerrain && shaft.candidate.kind == ProjectileCandidateTerrain)) &&
        selection.subjectLo == shaft.candidate.subjectLo && selection.subjectHi == shaft.candidate.subjectHi &&
        shaft.candidate.worldMeters <= shaft.travelMeters &&
        LegionProjectileVitalFinite(shaft.position.x) && LegionProjectileVitalFinite(shaft.position.y) && LegionProjectileVitalFinite(shaft.position.z) &&
        LegionProjectileVitalFinite(shaft.normal.x) && LegionProjectileVitalFinite(shaft.normal.y) && LegionProjectileVitalFinite(shaft.normal.z);
}

void TxnAccumulateKick(uint ordinal, LegionProjectileLaunchContribution pulse, uint launchFlags) {
    TxnFlightKick kick = transactionKickScratch[ordinal];
    if (!(kick.flags & ResidentFlightKickValid)) {
        kick.flags = ResidentFlightKickValid | ((launchFlags & LegionLaunchStarting) ? ResidentFlightKickStarting : 0u);
        kick.kick = pulse.kick;
        kick.duration = pulse.duration;
    } else {
        // No movement between hits in this phase: last XZ, maximum Y and
        // lifetime; the first hit alone decides the new-flight boundary.
        kick.kick = float3(pulse.kick.x, LegionProjectileVitalMax(kick.kick.y, pulse.kick.y), pulse.kick.z);
        kick.duration = LegionProjectileVitalMax(kick.duration, pulse.duration);
    }
    transactionKickScratch[ordinal] = kick;
}

uint TxnApplyEliteLaunch(uint ordinal, ProjectileSelectKey key, LegionProjectileLaunchEvent event, bool splash, bool writeKicks,
    inout LegionProjectileOrderedActor target, inout TxnReceipt receipt) {
    LegionProjectileLaunchActor launch = transactionLaunchActorScratch[ordinal];
    if (launch.entity != target.entity || launch.generation != target.generation || (launch.reserved & ~TxnLaunchScratchTouched))
        return TxnRejectLaunchState;
    launch.reserved = 0u; // reserved scratch bit is transport-only, not native actor data
    LegionLaunchAfterDamageAction(launch, target.vitals.health, target.vitals.hitStunRemaining);
    LegionProjectileLaunchContribution pulse;
    const LegionProjectileLaunchDecision decision = LegionApplyProjectileLaunch(event, launch, pulse);
    if (decision.status == LegionLaunchRejected) return TxnRejectLaunchState;
    if (decision.status == LegionLaunchApplied) {
        launch.reserved = TxnLaunchScratchTouched;
        transactionLaunchActorScratch[ordinal] = launch;
        if (writeKicks) TxnAccumulateKick(ordinal, pulse, decision.flags);
        target.vitals.hitStunRemaining = launch.hitStunRemaining;
        LegionFoldLaunchReceipt(key, event, splash, receipt.launchAppliedCount, receipt.launchOrderHash, receipt.launchDamageHash);
        ++receipt.launchAppliedCount;
        if (splash) ++receipt.launchSplashCount;
        else ++receipt.launchDirectCount;
        if (decision.flags & LegionLaunchRagdollChanged) ++receipt.launchRagdollCount;
    }
    return 0u;
}

float3 TxnWorldSplashNormal(float3 input) {
    // Native world impact uses Normalize3Or's 1e-6 squared cutoff, NOT the
    // ray-direction helper's 1e-8 cutoff; only then does it move outward 1mm.
    const precise float sq = LegionWorldLengthSq(input);
    if (!LegionProjectileVitalFinite(sq) || sq <= 1.e-6f) return float3(0.f, 1.f, 0.f);
    const precise float inv = 1.f / sqrt(sq);
    const precise float3 normal = input * inv;
    return normal;
}

uint TxnApplySplash(TxnBatchPlan batch, LegionProjectileOrderedFlight flight, ProjectileWorldResult shaft,
    TxnSplashSpec spec, ProjectileWorldCatalog catalog, TxnLaunchMetadata launch, bool eliteLaunch, bool writeKicks,
    inout TxnSlotResult slot, inout TxnReceipt receipt) {
    const uint caps = TxnSplashSourceReady | (eliteLaunch ? TxnSplashDeferredLaunchShadow : TxnSplashPlainNoLaunch);
    if (!ProjectileSelectSameKey(flight.key, spec.key) || !(batch.flags & TxnAllowPlainSplash) ||
        !(spec.radius > 0.f) || spec.maxTargets == 0u || !LegionSplashFinite(spec.knockback) ||
        spec.sourceCaps != caps ||
        (spec.coverSourceOwner != flight.sourceOwner && spec.coverSourceOwner != 0u && spec.coverSourceOwner != LegionSplashSourceUnauthorized))
        return TxnRejectUnhandledSplash;

    const uint lane = slot.ordered.selection.lane;
    if (lane == ProjectileLaneContinue || lane == ProjectileLaneIFrame) return 0u; // native never invokes splash on these branches
    LegionSplashRequest request;
    request.center = slot.position;
    request.coverOrigin = slot.position;
    if (lane == ProjectileLaneWorld) {
        const float3 impactNormal = TxnWorldSplashNormal(shaft.normal);
        request.coverOrigin = LegionWorldRayPoint(slot.position, impactNormal, .001f);
    }
    request.radius = spec.radius;
    request.damageScale = spec.damageScale;
    request.sourceEntity = flight.sourceOwner;
    request.coverSourceOwner = spec.coverSourceOwner;
    request.primaryTarget = lane == ProjectileLaneBody ? slot.ordered.selection.subjectLo : 0u;
    // Ordinary static/world hit is admitted only with no damageable ECS target.
    request.sourceFaction = spec.sourceFaction;
    request.maxTargets = spec.maxTargets;
    request.flags = spec.targetFlags;
    LegionSplashPlan plan;
    uint state = LegionSplashBegin(request, plan);
    if (state != LegionSplashReady) return TxnSplashFailure(receipt, state, TxnDetailSplashRequest, TxnNoRow, 0u, 0u);

    [loop]
    for (uint i = 0u; i < batch.actorCount; ++i) {
        LegionSplashActor live;
        uint inner;
        if (!TxnReadSplashActor(i, request, plan, live, inner))
            return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashGatherActor,
                i, transactionActorScratch[i].entity, inner);
        LegionSplashRow row;
        state = LegionSplashConsider(request, plan, live, row);
        if (state == LegionSplashSkip) continue;
        if (state != LegionSplashReady) return TxnSplashFailure(receipt, state, TxnDetailSplashGatherCandidate, i, live.entity, 0u);
        if (plan.count >= batch.splashScratchCapacity) return TxnRejectSplashBase | LegionSplashOverflow;
        transactionSplashScratch[plan.count] = row;
        ++plan.count;
    }

    const precise float damage = flight.unshieldedDamage * spec.damageScale;
    const precise float stun = flight.appliedHitStun * .72f;
    const precise float knockback = spec.knockback * .62f;
    if (!LegionSplashFinite(damage) || !LegionSplashFinite(stun) || !LegionSplashFinite(knockback))
        return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashPayload, TxnNoRow, 0u, 0u);
    slot.splashEffectBase = receipt.splashEffectCount;
    // Native comparator is distance only. Materialize the same order lazily
    // rather than moving UAV rows during an FXC nested insertion sort. Reject
    // any ambiguous tie before the success cap is reached; unvisited rows
    // cannot affect this flight after the native cap returns.
    float previousDistance = -1.f;
    [loop]
    for (uint sorted = 0u; sorted < plan.count && slot.splashEffectCount < plan.maxTargets; ++sorted) {
        uint nextIndex = TxnNoRow;
        float nextDistance = 3.402823466e+38f;
        bool tied = false;
        [loop]
        for (uint scan = 0u; scan < plan.count; ++scan) {
            const float metersSq = transactionSplashScratch[scan].distanceSq;
            if (metersSq > previousDistance) {
                if (nextIndex == TxnNoRow || metersSq < nextDistance) {
                    nextIndex = scan;
                    nextDistance = metersSq;
                    tied = false;
                } else if (metersSq == nextDistance) tied = true;
            }
        }
        if (nextIndex == TxnNoRow) break;
        if (tied) return TxnRejectSplashBase | LegionSplashEqualDistance;
        previousDistance = nextDistance;
        const LegionSplashRow row = transactionSplashScratch[nextIndex];
        LegionSplashActor live;
        uint inner;
        if (row.actorOrdinal >= batch.actorCount)
            return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashRecheckActor, row.actorOrdinal, row.entity, TxnSplashActorIndex);
        if (!TxnReadSplashActor(row.actorOrdinal, request, plan, live, inner))
            return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashRecheckActor,
                row.actorOrdinal, transactionActorScratch[row.actorOrdinal].entity, inner);
        LegionSplashCover cover;
        state = LegionSplashPrepareCover(request, row, live, cover);
        if (state == LegionSplashSkip) continue;
        if (state != LegionSplashReady) return TxnSplashFailure(receipt, state, TxnDetailSplashCoverPrepare, row.actorOrdinal, live.entity, 0u);
        const uint access = TraceProjectileWorldCover(catalog, cover.origin, cover.endpoint, cover.sourceOwner, cover.targetOwner);
        if (access == ProjectileBodyAccessBlocked) continue;
        if (access != ProjectileBodyAccessClear)
            return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashCoverTrace, row.actorOrdinal, live.entity, access);
        // Native ApplyCombatDamage gate is after cover, caps successful applied
        // contacts, and emits both Hit and Damage even if armor zeroes damage.
        if (!(damage > 0.f) || request.sourceFaction == LegionSplashNeutralFaction) continue;
        if (receipt.splashEffectCount >= batch.splashEffectCapacity) return TxnRejectSplashBase | LegionSplashOverflow;
        LegionProjectileOrderedActor target = transactionActorScratch[row.actorOrdinal];
        if (!LegionSplashFinite(target.armorMultiplier))
            return TxnSplashFailure(receipt, LegionSplashInvalid, TxnDetailSplashArmor, row.actorOrdinal, target.entity, 0u);
        const precise float appliedDamage = LegionProjectileVitalMax(0.f, damage) * target.armorMultiplier;
        float appliedStun = LegionProjectileVitalMax(0.f, stun);
        TxnSplashEffect effect = (TxnSplashEffect)0;
        effect.key = flight.key;
        effect.actorOrdinal = row.actorOrdinal; effect.entity = row.entity; effect.generation = row.generation;
        effect.healthBefore = target.vitals.health; effect.appliedDamage = appliedDamage; effect.appliedHitStun = appliedStun;
        LegionCommitCharacterImpactVitals(target.vitals, appliedDamage, appliedStun, .08f);
        effect.healthAfter = target.vitals.health;
        target.flags &= ~LegionOrderedActorGuardActionReady;
        if (LegionFinishProjectileDirectDeath(target.vitals)) {
            target.flags &= ~LegionOrderedActorHurtbox;
            effect.died = 1u;
        }
        // ApplyCombatDamage resolves HP/death first but does NOT activate a
        // ragdoll here. Its caller passes the requested damage, not post-armor
        // damage or HP delta. A zero armor multiplier can still be launched.
        if (eliteLaunch) {
            const uint launchError = TxnApplyEliteLaunch(row.actorOrdinal, flight.key,
                TxnLaunchEvent(launch, slot, live.root, target, damage), true, writeKicks, target, receipt);
            if (launchError != 0u) return launchError;
        }
        transactionActorScratch[row.actorOrdinal] = target;
        transactionSplashEffects[receipt.splashEffectCount] = effect;
        ++receipt.splashEffectCount;
        ++slot.splashEffectCount;
    }
    return 0u;
}

// Same chooser as the direct helper, with an explicit actorCount bound and
// native death deferred until after the optional splash stage.
uint TxnSelectFlight(TxnBatchPlan batch, LegionProjectileOrderedFlight flight, ProjectileWorldResult shaft,
    inout TxnSlotResult slot, inout TxnReceipt receipt) {
    ProjectileSelectResult winner = LegionOrderedInitialSelection(flight);
    uint status = LegionOrderedSeedWorld(flight, shaft, winner);
    if (status != LegionOrderedOk) return status;
    uint samplesN, stride;
    transactionSamples.GetDimensions(samplesN, stride);
    if (flight.candidateOffset > samplesN || flight.candidateCount > samplesN - flight.candidateOffset) return LegionOrderedBadRange;
    const bool mayGuard = (flight.flags & LegionOrderedCanHitPlate) && shaft.travelMeters > 1.e-5f;
    [loop]
    for (uint i = 0u; i < flight.candidateCount; ++i) {
        const uint row = flight.candidateOffset + i;
        const LegionProjectileOrderedSample sample = transactionSamples[row];
        slot.ordered.rejectedSourceOrdinal = i;
        if (!ProjectileSelectSameKey(flight.key, sample.key) || sample.sourceOrdinal != i) return LegionOrderedStaleCandidate;
        if (sample.actorOrdinal >= batch.actorCount) return LegionOrderedBadRange;
        status = LegionOrderedConsiderActor(sample, transactionActorScratch[sample.actorOrdinal], row, mayGuard, winner);
        if (status != LegionOrderedOk) {
            if (status == LegionOrderedUnknownSample) {
                const uint lanes = min(sample.bodyGeometry, 3u) | (min(sample.bodyAccess, 3u) << 2u) |
                    (min(sample.guardGeometry, 3u) << 4u) | (min(sample.guardAccess, 3u) << 6u);
                uint cause = 0u;
                // On an unknown body sample only, bodyT holds the producer's
                // cause ordinal (same interpretation as the aggregate receipt).
                if (sample.bodyGeometry == LegionOrderedUnknown && sample.bodyT >= 1.f && sample.bodyT <= 15.f) {
                    const uint candidate = uint(sample.bodyT);
                    if (float(candidate) == sample.bodyT) cause = candidate;
                }
                if (sample.bodyGeometry == LegionOrderedHitOrClear && !LegionOrderedValidT(sample.bodyT)) cause |= 16u;
                if (sample.guardGeometry == LegionOrderedHitOrClear && !LegionOrderedValidT(sample.guardT)) cause |= 32u;
                TxnNoteRejection(receipt, TxnDetailOrderedSample, i, sample.actorEntity, lanes, cause);
            }
            return status;
        }
    }
    slot.ordered.rejectedSourceOrdinal = TxnNoRow;
    if (winner.lane == ProjectileLaneWorld && !(flight.flags & LegionOrderedWorldTerminalSafe)) return LegionOrderedUnsafeWorld;
    if (winner.actorOrdinal != TxnNoRow) {
        LegionProjectileOrderedActor actor = transactionActorScratch[winner.actorOrdinal];
        const LegionProjectileOrderedSample sample = transactionSamples[winner.candidateRow];
        if (!LegionOrderedLiveMatches(sample, actor) || (winner.lane == ProjectileLaneBody && !LegionProjectileVitalFinite(actor.armorMultiplier)))
            return LegionOrderedStaleCandidate;
        const uint expected = winner.lane == ProjectileLaneGuard ? LegionProjectileVitalGuard :
            winner.lane == ProjectileLaneIFrame ? LegionProjectileVitalIFrame : LegionProjectileVitalBody;
        if (LegionProjectileVitalPreflight(actor.vitals, winner.kind) != expected) return LegionOrderedStaleCandidate;
        slot.ordered.vitals = LegionApplyProjectileActorVitals(actor.vitals, winner.kind, flight.unshieldedDamage,
            actor.armorMultiplier, flight.appliedHitStun, flight.targetInvulnerableSeconds);
        if (expected == LegionProjectileVitalBody) {
            actor.flags &= ~LegionOrderedActorGuardActionReady;
            slot.ordered.actorChanged = 1u;
        } else if (expected == LegionProjectileVitalGuard && slot.ordered.vitals.plate.absorbed > 0.f) {
            if (slot.ordered.vitals.plate.broke != 0u) actor.flags &= ~LegionOrderedActorGuardActionReady;
            slot.ordered.actorChanged = 1u;
        }
        if (slot.ordered.actorChanged) transactionActorScratch[winner.actorOrdinal] = actor;
    }
    winner.status = ProjectileSelectOk;
    slot.ordered.selection = winner;
    return LegionOrderedOk;
}

void TxnFinishSlotPosition(ProjectileBodySegment segment, ProjectileWorldResult shaft, inout TxnSlotResult slot) {
    const uint lane = slot.ordered.selection.lane;
    slot.expires = (slot.ordered.selection.flags & ProjectileExpireAfterCommit) != 0u ? 1u : 0u;
    if (lane == ProjectileLaneWorld) slot.position = shaft.position;
    else if (lane == ProjectileLaneContinue) slot.position = segment.end;
    else {
        const precise float3 travel = segment.end - segment.start;
        const precise float3 displacement = travel * slot.ordered.selection.hitT;
        slot.position = segment.start + displacement;
    }
}

bool TxnPlanCurrent(TxnBatchPlan batch) {
    return rowBase == 0u && rowCount == batch.slotCount && rowCount <= 512u && batch.advanceCount <= batch.slotCount &&
        batch.actorCount <= 4096u && phaseToken != 0u && worldRevision != 0u && epoch != 0u &&
        batch.stepLo == stepLo && batch.stepHi == stepHi && batch.phaseToken == phaseToken && batch.worldRevision == worldRevision &&
        batch.visitLo == visitLo && batch.visitHi == visitHi && batch.epoch == epoch && (batch.tokenLo || batch.tokenHi) &&
        reservedDispatch0 == 0u && reservedDispatch1 == 0u && (batch.flags & TxnInputsComplete) &&
        !(batch.flags & ~(TxnInputsComplete | TxnAllowPlainSplash | TxnAllowEliteLaunch | BatchDeviceCandidates)) &&
        (!(batch.flags & TxnAllowEliteLaunch) || ((batch.flags & TxnAllowPlainSplash) && batch.advanceCount)) &&
        LegionProjectileVitalFinite(batch.dt) && batch.dt > 0.f;
}

bool TxnHasCapacity(TxnBatchPlan batch) {
    uint seedN, actorN, slotsN, slotResultsN, flightsN, shaftsN, segmentsN, stride;
    transactionActorSeed.GetDimensions(seedN, stride);
    transactionActorScratch.GetDimensions(actorN, stride);
    transactionRawSlots.GetDimensions(slotsN, stride);
    transactionSlotScratch.GetDimensions(slotResultsN, stride);
    transactionFlights.GetDimensions(flightsN, stride);
    transactionShafts.GetDimensions(shaftsN, stride);
    transactionSegments.GetDimensions(segmentsN, stride);
    if (batch.actorCount > seedN || batch.actorCount > actorN || batch.slotCount > slotsN || batch.slotCount > slotResultsN ||
        batch.advanceCount > flightsN || batch.advanceCount > shaftsN || batch.advanceCount > segmentsN)
        return false;
    if (batch.flags & TxnAllowPlainSplash) {
        uint splashSpecsN, topologyN, splashScratchN, effectsN;
        transactionSplashSpecs.GetDimensions(splashSpecsN, stride);
        transactionSplashActorSeed.GetDimensions(topologyN, stride);
        transactionSplashScratch.GetDimensions(splashScratchN, stride);
        transactionSplashEffects.GetDimensions(effectsN, stride);
        if (batch.advanceCount > splashSpecsN || batch.actorCount > topologyN || batch.splashScratchCapacity > splashScratchN ||
            batch.splashEffectCapacity > effectsN) return false;
    }
    if (batch.flags & TxnAllowEliteLaunch) {
        uint launchSeedN, launchScratchN, launchFlightsN;
        transactionLaunchActorSeed.GetDimensions(launchSeedN, stride);
        transactionLaunchActorScratch.GetDimensions(launchScratchN, stride);
        transactionLaunchFlights.GetDimensions(launchFlightsN, stride);
        if (batch.actorCount > launchSeedN || batch.actorCount > launchScratchN || batch.advanceCount > launchFlightsN) return false;
    }
    return true;
}

// Only the producer's exact current completion record can choose the rows.
// In particular, a missing or stale result cannot be treated as an empty hit list.
uint TxnBindDeviceCandidates(TxnBatchPlan batch, ProjectileBodySegment segment,
    inout LegionProjectileOrderedFlight flight, inout TxnReceipt receipt) {
    const uint ordinal = flight.flightOrdinal;
    uint resultsN, resultStride;
    transactionCandidates.GetDimensions(resultsN, resultStride);
    uint cause = 0u, statusBits = 0u, witnessActor = 0u;
    if (resultStride != 80u || ordinal >= resultsN) cause = TxnCandidateBuffer;
    else {
        const ProjectileCandidatesResult header = transactionCandidates[ordinal];
        if (header.status != TxnCandidatesComplete) {
            cause = TxnCandidateStatus;
            statusBits = header.status; // TxnNoteRejection retains the low producer failure bits.
            // Diagnostic attribution still has to belong to this segment.
            if (ProjectileSelectSameKey(header.key, segment.key) && header.segmentOrdinal == ordinal &&
                header.segmentRevision == segment.segmentRevision && header.owner == segment.sourceOwner &&
                all(header.visit == uint2(batch.visitLo, batch.visitHi)) && header.epoch == batch.epoch &&
                header.actorCount == batch.actorCount) witnessActor = header.reserved;
        } else if (!ProjectileSelectSameKey(header.key, segment.key) || header.segmentOrdinal != ordinal ||
            header.segmentRevision != segment.segmentRevision || header.owner != segment.sourceOwner ||
            any(header.visit != uint2(batch.visitLo, batch.visitHi)) || header.epoch != batch.epoch ||
            header.actorCount != batch.actorCount || header.reserved != 0u) {
            cause = TxnCandidateIdentity;
        } else {
            uint samplesN, sampleStride;
            transactionSamples.GetDimensions(samplesN, sampleStride);
            if (sampleStride != 80u || ordinal >= samplesN / TxnCandidatesPerFlight ||
                header.entryBase != ordinal * TxnCandidatesPerFlight || header.count > min(TxnCandidatesPerFlight, batch.actorCount) ||
                header.observedCount != header.count) cause = TxnCandidateRange;
            else {
                flight.candidateOffset = header.entryBase;
                flight.candidateCount = header.count;
            }
        }
    }
    if (cause == 0u) return 0u;
    // Spare cause bits carry the first witness and producer status bits 8,9
    // without expanding the generation-scoped, retired receipt.
    TxnNoteRejection(receipt, TxnDetailDeviceCandidates, ordinal, witnessActor ? witnessActor : segment.sourceOwner, statusBits,
        cause | (witnessActor ? 16u : 0u) | ((statusBits & 512u) != 0u ? 32u : 0u) | ((statusBits & 256u) != 0u ? 64u : 0u));
    return TxnRejectDeviceCandidates;
}

uint TxnResolve(TxnBatchPlan batch, bool writeKicks, inout TxnReceipt receipt) {
    if (!TxnPlanCurrent(batch)) return TxnRejectPlan;
    if (!TxnHasCapacity(batch)) return TxnRejectCapacity;
    const bool allowLaunch = (batch.flags & TxnAllowEliteLaunch) != 0u;
    [loop]
    for (uint a = 0u; a < batch.actorCount; ++a) {
        const LegionProjectileOrderedActor seed = transactionActorSeed[a];
        if (!seed.entity || !seed.generation || !(seed.flags & LegionOrderedActorKnown) ||
            (seed.flags & ~(LegionOrderedActorKnown | LegionOrderedActorHurtbox | LegionOrderedActorGuardActionReady)) ||
            seed.reserved != 0u || seed.vitals.combatAlive > 1u) return TxnRejectActor;
        transactionActorScratch[a] = seed;
        if (allowLaunch) {
            const LegionProjectileLaunchActor launchSeed = transactionLaunchActorSeed[a];
            if (launchSeed.entity != seed.entity || launchSeed.generation != seed.generation || launchSeed.reserved ||
                (launchSeed.actorFlags & ~LegionLaunchAllFlags) ||
                ((launchSeed.actorFlags & (LegionLaunchRagdollActive | LegionLaunchRagdollRuntime)) && !(launchSeed.actorFlags & LegionLaunchRagdoll)) ||
                ((launchSeed.actorFlags & LegionLaunchTacticEnabled) && !(launchSeed.actorFlags & LegionLaunchTactic))) return TxnRejectLaunchState;
            transactionLaunchActorScratch[a] = launchSeed;
            if (writeKicks) transactionKickScratch[a] = (TxnFlightKick)0;
        }
    }
    receipt.actorCount = batch.actorCount;

    LegionProjectileOrderedCursor cursor;
    cursor.stepLo = stepLo; cursor.stepHi = stepHi; cursor.phaseToken = phaseToken;
    cursor.worldRevision = worldRevision; cursor.nextFlightOrdinal = 0u;
    bool sawElite = false;
    [loop]
    for (uint dense = 0u; dense < batch.slotCount; ++dense) {
        receipt.firstFailedDense = dense;
        const TxnRawSlot raw = transactionRawSlots[dense];
        TxnSlotResult slot = (TxnSlotResult)0;
        slot.denseOrdinal = dense;
        slot.position = raw.start;
        slot.velocity = raw.velocity;
        slot.ordered.selection.key = raw.key;
        slot.ordered.selection.queryOrdinal = raw.advanceOrdinal;
        slot.ordered.selection.candidateRow = TxnNoRow;
        slot.ordered.selection.actorOrdinal = TxnNoRow;
        slot.ordered.rejectedSourceOrdinal = TxnNoRow;
        if (!ProjectileWorldCurrent(raw.key) || raw.key.generation == 0u || raw.denseOrdinal != dense || raw.reserved != 0u ||
            asuint(raw.reservedStart) != 0u || asuint(raw.reservedVelocity) != 0u ||
            (raw.flags & ~(TxnSlotHasTransform | TxnSlotOwnerExists | TxnSlotOwnerDeployed | TxnSlotBelongsToVisit |
                TxnSlotActive | TxnSlotSimulationActive | TxnSlotOrdinaryFlight | TxnSlotHasSplash))) return TxnRejectSlot;
        slot.disposition = TxnClassifyLifetime(raw, batch.dt, slot.remainingSeconds);
        if (slot.disposition != TxnAdvance) {
            if (raw.advanceOrdinal != TxnNoRow) return TxnRejectSlot;
            slot.expires = slot.disposition == TxnExpire ? 1u : 0u;
            // No transform/velocity authority for a skipped or expired row.
            transactionSlotScratch[dense] = slot;
            ++receipt.slotsResolved;
            continue;
        }
        if (raw.advanceOrdinal != cursor.nextFlightOrdinal || raw.advanceOrdinal >= batch.advanceCount || !raw.sourceOwner ||
            !raw.sourceGeneration || !(raw.flags & TxnSlotOwnerExists) || !(raw.flags & TxnSlotOrdinaryFlight) ||
            !LegionProjectileVitalFinite(slot.remainingSeconds) || !LegionProjectileVitalFinite(raw.gravity)) return TxnRejectSlot;
        LegionProjectileOrderedFlight flight = transactionFlights[raw.advanceOrdinal];
        const ProjectileBodySegment segment = transactionSegments[raw.advanceOrdinal];
        const ProjectileWorldResult shaft = transactionShafts[raw.advanceOrdinal];
        if (!TxnAdvanceGeometry(raw, segment, batch.dt, slot.velocity) || !ProjectileSelectSameKey(raw.key, flight.key) ||
            flight.flightOrdinal != raw.advanceOrdinal || flight.segmentRevision != segment.segmentRevision ||
            flight.sourceOwner != raw.sourceOwner || flight.reserved0 != 0u || flight.reserved1 != 0u || asuint(flight.reservedAmount) != 0u ||
            !LegionProjectileVitalFinite(flight.unshieldedDamage) || !LegionProjectileVitalFinite(flight.appliedHitStun) ||
            !LegionProjectileVitalFinite(flight.targetInvulnerableSeconds)) return TxnRejectSegment;

        if (batch.flags & BatchDeviceCandidates) {
            const uint candidateStatus = TxnBindDeviceCandidates(batch, segment, flight, receipt);
            if (candidateStatus != 0u) return candidateStatus;
        } else if (flight.candidateOffset != segment.candidateBase || flight.candidateCount != segment.candidateCount)
            return TxnRejectSegment;

        const bool hasSplash = (raw.flags & TxnSlotHasSplash) != 0u;
        if ((hasSplash && !(batch.flags & TxnAllowPlainSplash)) || hasSplash == ((flight.flags & LegionOrderedDirectOnly) != 0u) ||
            (flight.flags & (LegionOrderedCompleteOrder | LegionOrderedPhaseKnown)) != (LegionOrderedCompleteOrder | LegionOrderedPhaseKnown) ||
            (flight.flags & ~(LegionOrderedCompleteOrder | LegionOrderedDirectOnly | LegionOrderedPhaseKnown |
                LegionOrderedCanHitPlate | LegionOrderedWorldTerminalSafe))) return TxnRejectUnhandledSplash;
        const uint status = TxnSelectFlight(batch, flight, shaft, slot, receipt);
        if (status != LegionOrderedOk) return TxnRejectOrderedBase | status;
        TxnFinishSlotPosition(segment, shaft, slot);
        if (!all(isfinite(slot.position))) return TxnRejectSegment;
        const uint lane = slot.ordered.selection.lane;
        const bool impact = lane != ProjectileLaneContinue && lane != ProjectileLaneIFrame;
        TxnSplashSpec spec = (TxnSplashSpec)0;
        if (hasSplash) {
            spec = transactionSplashSpecs[raw.advanceOrdinal];
        }
        const bool elite = hasSplash && (spec.sourceCaps & TxnSplashDeferredLaunchShadow);
        TxnLaunchMetadata launch = (TxnLaunchMetadata)0;
        if (allowLaunch) {
            launch = transactionLaunchFlights[raw.advanceOrdinal];
            if (elite ? !TxnEliteMetadata(flight.key, launch) : !TxnEmptyMetadata(launch)) return TxnRejectLaunchState;
        }
        if (elite && !TxnEliteSourceReady(batch, flight, spec)) return TxnRejectUnhandledSplash;
        sawElite = sawElite || elite;
        if (elite && impact && !allowLaunch) return TxnRejectLaunchRequired;
        if (elite && lane == ProjectileLaneWorld && !TxnEliteWorldContact(launch, shaft, slot.ordered.selection))
            return TxnRejectLaunchWorld;
        float3 directRoot = 0.0f;
        if (elite && lane == ProjectileLaneBody) {
            const uint victim = slot.ordered.selection.actorOrdinal;
            LegionProjectileOrderedActor actor = transactionActorScratch[victim];
            if (!TxnLaunchRoot(victim, actor, directRoot)) return TxnRejectLaunchState;
            // Direct impact has already applied armor-adjusted HP/stun, but
            // hasn't triggered primary death or splash. Native launch is here.
            const uint launchError = TxnApplyEliteLaunch(victim, flight.key,
                TxnLaunchEvent(launch, slot, directRoot, actor, slot.ordered.vitals.appliedDamage), false, writeKicks, actor, receipt);
            if (launchError != 0u) return launchError;
            transactionActorScratch[victim] = actor;
        }
        if (hasSplash && (!elite || impact)) {
                ProjectileWorldCatalog catalog;
                if (!ProjectileWorldLoadCatalog(catalog)) return TxnRejectUnhandledSplash;
                const uint splashError = TxnApplySplash(batch, flight, shaft, spec, catalog, launch, elite, writeKicks, slot, receipt);
                if (splashError != 0u) return splashError;
        }
        if (lane == ProjectileLaneBody) {
            const uint victim = slot.ordered.selection.actorOrdinal;
            LegionProjectileOrderedActor actor = transactionActorScratch[victim];
            if (LegionFinishProjectileDirectDeath(actor.vitals)) {
                if (allowLaunch) {
                    LegionProjectileLaunchActor retired = transactionLaunchActorScratch[victim];
                    if (elite) {
                        // Native direct death runs AFTER splash and replaces
                        // projected ragdoll velocities with its distinct heavy
                        // values; do not count activation as another launch.
                        if (!LegionLaunchProjectDirectDeath(TxnLaunchEvent(launch, slot, directRoot, actor,
                            slot.ordered.vitals.appliedDamage), spec.knockback, retired)) return TxnRejectLaunchState;
                        transactionLaunchActorScratch[victim] = retired;
                    } else if ((retired.reserved & TxnLaunchScratchTouched) && (retired.actorFlags & LegionLaunchRagdoll)) {
                        // A later ordinary fatal projectile can overwrite the
                        // mirrored elite ragdoll. This branch needs its own
                        // raw impulse inputs; no stale prior launch draft.
                        return TxnRejectLaunchLaterRagdoll;
                    }
                }
                actor.flags &= ~LegionOrderedActorHurtbox;
                transactionActorScratch[victim] = actor;
                slot.ordered.died = 1u;
            }
        }
        ++cursor.nextFlightOrdinal;
        transactionSlotScratch[dense] = slot;
        ++receipt.slotsResolved;
        ++receipt.advanceResolved;
    }
    if (cursor.nextFlightOrdinal != batch.advanceCount) return TxnRejectSlot;
    if (allowLaunch && !sawElite) return TxnRejectLaunchState;
    receipt.firstFailedDense = TxnNoRow;
    return 0u;
}

// The whole serial transaction has already prepared. No prefix of a rejected
// batch can reach this mailbox. It is a sparse GPU-to-GPU witness, not a write
// to native game state; corpses, active ragdolls and unbound actors are absent.
void TxnPublishKicks(TxnBatchPlan batch) {
    uint residentCount, stride;
    transactionResidents.GetDimensions(residentCount, stride);
    [loop]
    for (uint i = 0u; i < batch.actorCount; ++i) {
        const TxnFlightKick raw = transactionKickScratch[i];
        if (!(raw.flags & ResidentFlightKickValid) || !all(isfinite(raw.kick)) || !isfinite(raw.duration) || !(raw.duration > 0.f)) continue;
        const LegionProjectileOrderedActor actor = transactionActorScratch[i];
        const LegionProjectileLaunchActor launch = transactionLaunchActorScratch[i];
        if (actor.vitals.combatAlive != 1u || (launch.actorFlags & LegionLaunchRagdollActive) ||
            launch.entity != actor.entity || launch.generation != actor.generation) continue;
        const TxnSplashActorSeed seed = transactionSplashActorSeed[i];
        if (seed.reserved || seed.actor.actorOrdinal != i || seed.actor.entity != actor.entity ||
            seed.actor.generation != actor.generation || seed.geometryRevision != actor.geometryRevision ||
            seed.residentIndex >= residentCount || seed.residentIndex >= TxnResidentKickSlotCount) continue;
        const ResidentActor resident = transactionResidents[seed.residentIndex];
        if (resident.entity != actor.entity || resident.generation != actor.generation || resident.epoch != epoch ||
            any(resident.simStep != uint2(stepLo, stepHi)) || resident.visitLo != visitLo || resident.visitHi != visitHi) continue;
        ResidentFlightKick output = (ResidentFlightKick)0;
        output.kick = raw.kick;
        output.duration = raw.duration;
        output.entity = resident.entity;
        output.generation = resident.generation;
        output.life = resident.life;
        output.epoch = epoch;
        output.simStep = uint2(stepLo, stepHi);
        output.visit = uint2(visitLo, visitHi);
        output.valid = raw.flags;
        transactionKickMailbox[seed.residentIndex] = output;
    }
}

void TxnLoadRejectDiagnostic(TxnReceipt receipt, out ProjectileCandidateDiagnostic diagnostic) {
    diagnostic = (ProjectileCandidateDiagnostic)0;
    const uint encoded = receipt.rejectDetail & 0x1fffu, cause = (receipt.rejectDetail >> 21u) & 15u;
    if (receipt.reason != TxnRejectDeviceCandidates || cause != TxnCandidateStatus || !encoded) return;
    const uint ordinal = encoded - 1u;
    uint witnessesN, witnessStride, segmentsN, segmentStride;
    transactionCandidateDiagnostics.GetDimensions(witnessesN, witnessStride);
    transactionSegments.GetDimensions(segmentsN, segmentStride);
    if (witnessStride != 192u || segmentStride != 80u || ordinal >= witnessesN || ordinal >= segmentsN) return;
    const ProjectileBodySegment segment = transactionSegments[ordinal];
    const ProjectileCandidateDiagnostic d = transactionCandidateDiagnostics[ordinal];
    if (!d.witnessMask || (d.witnessMask & ~(CandidateDiagnosticMissing | CandidateDiagnosticCrossing)) ||
        any(d.step != uint2(receipt.stepLo, receipt.stepHi)) || any(d.visit != uint2(receipt.visitLo, receipt.visitHi)) ||
        d.epoch != receipt.epoch || d.revision != receipt.worldRevision || d.phaseToken != receipt.phaseToken ||
        d.flightOrdinal != ordinal || d.projectile != segment.key.entity || d.projectileGeneration != segment.key.generation ||
        d.segmentRevision != segment.segmentRevision) return;
    diagnostic = d;
}

[numthreads(1, 1, 1)]
void OrderedCommitMain(uint3 id : SV_DispatchThreadID) {
    if (any(id != 0u)) return;
    uint plansN, receiptsN, stride;
    transactionPlan.GetDimensions(plansN, stride);
    transactionReceipt.GetDimensions(receiptsN, stride);
    if (!receiptsN || stride != 288u) return;
    TxnReceipt receipt = (TxnReceipt)0;
    receipt.stepLo = stepLo; receipt.stepHi = stepHi; receipt.phaseToken = phaseToken; receipt.worldRevision = worldRevision;
    receipt.visitLo = visitLo; receipt.visitHi = visitHi; receipt.epoch = epoch;
    receipt.firstFailedDense = TxnNoRow;
    if (plansN) {
        const TxnBatchPlan batch = transactionPlan[0];
        receipt.tokenLo = batch.tokenLo; receipt.tokenHi = batch.tokenHi;
        uint kickSlots, kickScratchSlots, kickStride;
        transactionKickMailbox.GetDimensions(kickSlots, kickStride);
        transactionKickScratch.GetDimensions(kickScratchSlots, kickStride);
        const bool writeKicks = (batch.flags & TxnAllowEliteLaunch) && kickSlots == TxnResidentKickSlotCount &&
            kickScratchSlots >= batch.actorCount;
        receipt.reason = TxnResolve(batch, writeKicks, receipt);
        if (receipt.reason == 0u && writeKicks && receipt.launchAppliedCount) {
            DeviceMemoryBarrier();
            TxnPublishKicks(batch);
        }
    } else receipt.reason = TxnRejectPlan;
    receipt.status = receipt.reason == 0u ? TxnPrepared : TxnRejected;
    if (receipt.status == TxnRejected) {
        // A rejected dense suffix invalidates EVERY earlier scratch launch.
        receipt.launchAppliedCount = 0u;
        receipt.launchDirectCount = 0u;
        receipt.launchSplashCount = 0u;
        receipt.launchRagdollCount = 0u;
        receipt.launchOrderHash = 0u;
        receipt.launchDamageHash = 0u;
    }
    // All draft state/outcomes must be visible before its unified receipt.
    // A following consumer still requires the normal command-list UAV barrier
    // or resource transition, with both same-token and counts validation.
    DeviceMemoryBarrier();
    TxnOutputReceipt output;
    output.summary = receipt;
    TxnLoadRejectDiagnostic(receipt, output.candidateDiagnostic);
    transactionReceipt[0] = output;
}
