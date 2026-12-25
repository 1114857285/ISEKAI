#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_ORDERED_COMMIT
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_ORDERED_COMMIT

#include "legion_resident_projectile_vitals.hlsli"
#include "legion_resident_projectile_world_abi.hlsli"
#include "legion_resident_projectile_guard_math.hlsli"

// An ordered trial on caller-owned scratch, never an independent writer to
// live ECS. Run all admitted flight ordinals sequentially on one owning lane,
// or prove a wave has no RAW/WAR/WAW across different lanes. Insert applicable
// UAV/queue ordering between dispatches. Nothing observes the trial until it is
// fully supported; after failure, discard/rollback the entire affected scratch
// chain (do not continue from its valid prefix or double-apply it on CPU).

static const uint LegionOrderedActorKnown = 1u;
static const uint LegionOrderedActorHurtbox = 2u;
// Current native non-vital/action projection of shield raise. A body impact
// changes native action to HitReact/Dead where present; clear the projection
// before the next flight even if incoming stun is zero. The full native action
// and effects remain an obligation of the owning transaction.
static const uint LegionOrderedActorGuardActionReady = 4u;

struct LegionProjectileOrderedActor {
    LegionProjectileVitals vitals;
    uint entity, generation, geometryRevision, flags;
    float armorMultiplier;
    uint reserved;
};

static const uint LegionOrderedPairEligible = 1u; // owner/faction/hitEntities/world/deployment restrictions
static const uint LegionOrderedUnknown = 0u;
static const uint LegionOrderedMissOrBlocked = 1u;
static const uint LegionOrderedHitOrClear = 2u;

// Actor rows are the native complete unique cell-Z/cell-X/dense-source order.
// Geometry and the two independent access samples come from GPU geometry and
// LOS, NOT native verdicts; unknown access may be ignored only when native
// short-circuits before it. geometryRevision identifies the static geometry
// for this phase and does not change merely because the vitals have changed.
struct LegionProjectileOrderedSample {
    ProjectileSelectKey key;
    uint actorOrdinal, actorEntity, actorGeneration, geometryRevision;
    uint sourceOrdinal, flags, bodyGeometry, bodyAccess;
    float bodyT, guardT;
    uint guardGeometry, guardAccess;
};

static const uint LegionOrderedCompleteOrder = 1u;
static const uint LegionOrderedDirectOnly = 2u; // no authored splash, launch, companion or other unmodeled actor write
static const uint LegionOrderedPhaseKnown = 4u; // independent prerequisites/same-step geometry and actor state proven
static const uint LegionOrderedCanHitPlate = 8u; // native physical-arrow, positive finite damage, plate sampler conditions
static const uint LegionOrderedWorldTerminalSafe = 16u; // selected world impact has no unmodeled dependent mutation

struct LegionProjectileOrderedFlight {
    ProjectileSelectKey key;
    uint flightOrdinal, segmentRevision, candidateOffset, candidateCount;
    uint flags, sourceOwner, reserved0, reserved1;
    float unshieldedDamage, appliedHitStun, targetInvulnerableSeconds, reservedAmount;
};

// Scratch binding scopes this cursor to one original native phase. Consecutive
// dense ordinals index all admitted advancing flights, not just eventual hits.
// Earlier native skips/lifetime debits must be handled before this reduced
// sequence is certified complete; it cannot omit a flight with side effects.
struct LegionProjectileOrderedCursor {
    uint stepLo, stepHi, phaseToken, worldRevision;
    uint nextFlightOrdinal;
};

static const uint LegionOrderedOk = 0u;
static const uint LegionOrderedUnstaged = 1u;
static const uint LegionOrderedOutOfOrder = 2u;
static const uint LegionOrderedWorldUnknown = 3u;
static const uint LegionOrderedBadRange = 4u;
static const uint LegionOrderedStaleCandidate = 5u;
static const uint LegionOrderedUnknownSample = 6u;
static const uint LegionOrderedUnsafeWorld = 7u;
static const uint LegionOrderedUnsupportedDomain = 8u;
static const uint LegionOrderedNoRow = 0xffffffffu;
static const float LegionOrderedNoContact = 1.0001f;
static const float LegionOrderedNoMeters = 3.402823466e+38f;

struct LegionProjectileOrderedResult {
    ProjectileSelectResult selection;
    LegionProjectileVitalDecision vitals;
    uint status, actorChanged, died, rejectedSourceOrdinal;
};

ProjectileSelectResult LegionOrderedInitialSelection(LegionProjectileOrderedFlight flight) {
    ProjectileSelectResult selection = (ProjectileSelectResult)0;
    selection.key = flight.key;
    selection.status = ProjectileSelectBadQuery;
    selection.lane = ProjectileLaneRequery;
    selection.queryOrdinal = flight.flightOrdinal;
    selection.candidateRow = LegionOrderedNoRow;
    selection.hitT = LegionOrderedNoContact;
    selection.worldMeters = LegionOrderedNoMeters;
    selection.actorOrdinal = LegionOrderedNoRow;
    selection.segmentRevision = flight.segmentRevision;
    return selection;
}

uint LegionOrderedSeedWorld(LegionProjectileOrderedFlight flight, ProjectileWorldResult shaft, inout ProjectileSelectResult current) {
    if (!ProjectileSelectSameKey(flight.key, shaft.candidate.key) || shaft.candidate.flightOrdinal != flight.flightOrdinal ||
        shaft.candidate.segmentRevision != flight.segmentRevision || !LegionProjectileVitalFinite(shaft.travelMeters) ||
        shaft.travelMeters < 0.f || shaft.reserved != 0u) return LegionOrderedWorldUnknown;
    if (shaft.status == ProjectileWorldMiss || shaft.status == ProjectileWorldNoShaft) {
        if (shaft.candidate.kind != 0u || ((shaft.travelMeters > 1.e-5f) != (shaft.status == ProjectileWorldMiss)))
            return LegionOrderedWorldUnknown;
        current.lane = ProjectileLaneContinue;
        return LegionOrderedOk;
    }
    if (shaft.status != ProjectileWorldHit || !(shaft.travelMeters > 1.e-5f) ||
        (shaft.candidate.kind != ProjectileCandidateSolid && shaft.candidate.kind != ProjectileCandidateTerrain) ||
        shaft.candidate.sourceOrdinal != 0u || shaft.candidate.actorOrdinal != 0u || shaft.candidate.actorRevision != 0u ||
        shaft.candidate.flags != 0u || !LegionProjectileVitalFinite(shaft.candidate.worldMeters) || shaft.candidate.worldMeters < 0.f)
        return LegionOrderedWorldUnknown;
    const precise float t = shaft.candidate.worldMeters / shaft.travelMeters;
    current.kind = shaft.candidate.kind == ProjectileCandidateSolid ? ProjectileContactSolid : ProjectileContactTerrain;
    current.lane = ProjectileLaneWorld;
    current.flags = ProjectileExpireAfterCommit;
    current.hitT = saturate(t);
    current.worldMeters = shaft.candidate.worldMeters;
    current.subjectLo = shaft.candidate.subjectLo;
    current.subjectHi = shaft.candidate.subjectHi;
    return LegionOrderedOk;
}

bool LegionOrderedLiveMatches(LegionProjectileOrderedSample sample, LegionProjectileOrderedActor actor) {
    return sample.actorEntity != 0u && actor.entity == sample.actorEntity && actor.generation == sample.actorGeneration &&
        actor.geometryRevision == sample.geometryRevision && (actor.flags & LegionOrderedActorKnown) &&
        (actor.flags & ~(LegionOrderedActorKnown | LegionOrderedActorHurtbox | LegionOrderedActorGuardActionReady)) == 0u &&
        actor.reserved == 0u && actor.vitals.combatAlive <= 1u;
}

bool LegionOrderedValidT(float t) { return LegionProjectileVitalFinite(t) && t >= 0.f && t <= 1.f; }

uint LegionOrderedConsiderActor(LegionProjectileOrderedSample sample, LegionProjectileOrderedActor actor,
    uint candidateRow, bool flightMayGuard, inout ProjectileSelectResult current) {
    if (!LegionOrderedLiveMatches(sample, actor) || (sample.flags & ~LegionOrderedPairEligible) != 0u)
        return LegionOrderedStaleCandidate;
    if (!(sample.flags & LegionOrderedPairEligible) || !(actor.flags & LegionOrderedActorHurtbox) ||
        actor.vitals.combatAlive == 0u) return LegionOrderedOk; // corpse: try alternate, not a miss for the whole shot

    if (sample.bodyGeometry != LegionOrderedMissOrBlocked && sample.bodyGeometry != LegionOrderedHitOrClear)
        return LegionOrderedUnknownSample;
    bool body = false;
    if (sample.bodyGeometry == LegionOrderedHitOrClear) {
        if (!LegionOrderedValidT(sample.bodyT)) return LegionOrderedUnknownSample;
        if (sample.bodyT < current.hitT) {
            if (sample.bodyAccess != LegionOrderedMissOrBlocked && sample.bodyAccess != LegionOrderedHitOrClear)
                return LegionOrderedUnknownSample;
            body = sample.bodyAccess == LegionOrderedHitOrClear;
        }
    }

    bool guard = false;
    const bool guardEligible = flightMayGuard && (actor.flags & LegionOrderedActorGuardActionReady) &&
        actor.vitals.shieldMaximum > 0.f && actor.vitals.shieldRemaining > 0.f && actor.vitals.invulnerableRemaining <= 0.f &&
        actor.vitals.hitStunRemaining <= 0.f;
    if (guardEligible) {
        if (sample.guardGeometry != LegionOrderedMissOrBlocked && sample.guardGeometry != LegionOrderedHitOrClear)
            return LegionOrderedUnknownSample;
        if (sample.guardGeometry == LegionOrderedHitOrClear) {
            if (!LegionOrderedValidT(sample.guardT)) return LegionOrderedUnknownSample;
            if (LegionProjectileGuardFirst(sample.guardT, body ? sample.bodyT : current.hitT)) {
                if (sample.guardAccess != LegionOrderedMissOrBlocked && sample.guardAccess != LegionOrderedHitOrClear)
                    return LegionOrderedUnknownSample;
                guard = sample.guardAccess == LegionOrderedHitOrClear;
            }
        }
    }

    if (!body && !guard) return LegionOrderedOk;
    current.kind = guard ? ProjectileContactGuard : ProjectileContactBody;
    current.hitT = guard ? sample.guardT : sample.bodyT;
    current.worldMeters = LegionOrderedNoMeters;
    current.subjectLo = sample.actorEntity;
    current.subjectHi = sample.actorGeneration;
    current.actorOrdinal = sample.actorOrdinal;
    current.candidateRow = candidateRow;
    current.lane = guard ? ProjectileLaneGuard : (actor.vitals.invulnerableRemaining > 0.f ? ProjectileLaneIFrame : ProjectileLaneBody);
    current.flags = current.lane == ProjectileLaneIFrame ? 0u : (ProjectileRememberTargetId | ProjectileExpireAfterCommit);
    return LegionOrderedOk;
}

// Only the selected actor is mutated; NoActor/IFrame do not touch scratch.
// DirectOnly proves there is no native splash before this death boundary.
uint LegionOrderedCommitSelectedActor(LegionProjectileOrderedFlight flight, ProjectileSelectResult winner,
    inout LegionProjectileOrderedActor actor, out LegionProjectileVitalDecision vitals, out uint changed, out uint died) {
    vitals = (LegionProjectileVitalDecision)0;
    changed = 0u;
    died = 0u;
    if (actor.entity != winner.subjectLo || actor.generation != winner.subjectHi) return LegionOrderedStaleCandidate;
    const uint expected = winner.lane == ProjectileLaneGuard ? LegionProjectileVitalGuard :
        (winner.lane == ProjectileLaneIFrame ? LegionProjectileVitalIFrame : LegionProjectileVitalBody);
    if (LegionProjectileVitalPreflight(actor.vitals, winner.kind) != expected) return LegionOrderedStaleCandidate;
    vitals = LegionApplyProjectileActorVitals(actor.vitals, winner.kind, flight.unshieldedDamage,
        actor.armorMultiplier, flight.appliedHitStun, flight.targetInvulnerableSeconds);
    if (vitals.status == LegionProjectileVitalBody) {
        actor.flags &= ~LegionOrderedActorGuardActionReady;
        changed = 1u;
        if (LegionFinishProjectileDirectDeath(actor.vitals)) {
            actor.flags &= ~LegionOrderedActorHurtbox;
            died = 1u;
        }
    } else if (vitals.status == LegionProjectileVitalGuard && vitals.plate.absorbed > 0.f) {
        changed = 1u;
        if (vitals.plate.broke != 0u) actor.flags &= ~LegionOrderedActorGuardActionReady;
    }
    return LegionOrderedOk;
}

// Invoke sequentially on one caller-owned scratch sequence. No fallback
// candidate is invented; failure leaves this flight/cursor and all scratch
// actor writes by this flight unchanged. CPU outcomes are not bound inputs.
uint LegionRunProjectileOrderedFlight(LegionProjectileOrderedFlight flight, ProjectileWorldResult shaft,
    StructuredBuffer<LegionProjectileOrderedSample> geometry, RWStructuredBuffer<LegionProjectileOrderedActor> callerScratch,
    inout LegionProjectileOrderedCursor cursor, out LegionProjectileOrderedResult result) {
    result = (LegionProjectileOrderedResult)0;
    result.selection = LegionOrderedInitialSelection(flight);
    result.rejectedSourceOrdinal = LegionOrderedNoRow;
    result.status = LegionOrderedUnstaged;
    if (cursor.phaseToken == 0u || cursor.worldRevision == 0u || flight.key.entity == 0u ||
        flight.key.stepLo != cursor.stepLo || flight.key.stepHi != cursor.stepHi || flight.key.phaseToken != cursor.phaseToken ||
        flight.key.worldRevision != cursor.worldRevision || flight.sourceOwner == 0u || flight.reserved0 != 0u || flight.reserved1 != 0u ||
        asuint(flight.reservedAmount) != 0u || (flight.flags & (LegionOrderedCompleteOrder | LegionOrderedPhaseKnown)) !=
        (LegionOrderedCompleteOrder | LegionOrderedPhaseKnown)) return result.status;
    result.status = LegionOrderedUnsupportedDomain;
    if (!(flight.flags & LegionOrderedDirectOnly) ||
        (flight.flags & ~(LegionOrderedCompleteOrder | LegionOrderedDirectOnly | LegionOrderedPhaseKnown |
            LegionOrderedCanHitPlate | LegionOrderedWorldTerminalSafe)) != 0u || !LegionProjectileVitalFinite(flight.unshieldedDamage) ||
        !LegionProjectileVitalFinite(flight.appliedHitStun) || !LegionProjectileVitalFinite(flight.targetInvulnerableSeconds)) return result.status;
    result.status = LegionOrderedOutOfOrder;
    if (flight.flightOrdinal != cursor.nextFlightOrdinal || flight.flightOrdinal == LegionOrderedNoRow) return result.status;

    ProjectileSelectResult winner = result.selection;
    result.status = LegionOrderedSeedWorld(flight, shaft, winner);
    if (result.status != LegionOrderedOk) return result.status;
    uint geometryN, actorN, stride;
    geometry.GetDimensions(geometryN, stride);
    callerScratch.GetDimensions(actorN, stride);
    result.status = LegionOrderedBadRange;
    if (flight.candidateOffset > geometryN || flight.candidateCount > geometryN - flight.candidateOffset) return result.status;
    const bool mayGuard = (flight.flags & LegionOrderedCanHitPlate) && shaft.travelMeters > 1.e-5f;
    [loop]
    for (uint i = 0u; i < flight.candidateCount; ++i) {
        const uint row = flight.candidateOffset + i;
        const LegionProjectileOrderedSample sample = geometry[row];
        result.rejectedSourceOrdinal = i;
        result.status = LegionOrderedStaleCandidate;
        if (!ProjectileSelectSameKey(flight.key, sample.key) || sample.sourceOrdinal != i) return result.status;
        result.status = LegionOrderedBadRange;
        if (sample.actorOrdinal >= actorN) return result.status;
        const LegionProjectileOrderedActor actor = callerScratch[sample.actorOrdinal];
        result.status = LegionOrderedConsiderActor(sample, actor, row, mayGuard, winner);
        if (result.status != LegionOrderedOk) return result.status;
    }
    result.rejectedSourceOrdinal = LegionOrderedNoRow;
    if (winner.lane == ProjectileLaneWorld && !(flight.flags & LegionOrderedWorldTerminalSafe)) {
        result.status = LegionOrderedUnsafeWorld;
        return result.status;
    }
    if (winner.actorOrdinal != LegionOrderedNoRow) {
        LegionProjectileOrderedActor actor = callerScratch[winner.actorOrdinal];
        const LegionProjectileOrderedSample chosen = geometry[winner.candidateRow];
        if (!LegionOrderedLiveMatches(chosen, actor) || (winner.lane == ProjectileLaneBody && !LegionProjectileVitalFinite(actor.armorMultiplier))) {
            result.status = LegionOrderedStaleCandidate;
            result.rejectedSourceOrdinal = chosen.sourceOrdinal;
            return result.status;
        }
        result.status = LegionOrderedCommitSelectedActor(flight, winner, actor, result.vitals, result.actorChanged, result.died);
        if (result.status != LegionOrderedOk) return result.status;
        if (result.actorChanged != 0u) callerScratch[winner.actorOrdinal] = actor;
    }
    winner.status = ProjectileSelectOk;
    result.selection = winner;
    result.status = LegionOrderedOk;
    ++cursor.nextFlightOrdinal;
    return result.status;
}

#endif
