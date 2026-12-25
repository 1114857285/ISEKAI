#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_VITALS
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_VITALS

#include "legion_resident_projectile_select_abi.hlsli"

// Values owned by the common NPC vitals lane only. combatAlive is the native
// stats.alive (0/1), not the lifetime of the entity slot or a pose/deployment
// surrogate. Health reaching zero and publishing death are two native steps.
// This is a value helper, not a buffer ABI or an independently dispatchable
// write; the ordered transaction guarantees identity, same-step dependencies,
// exclusivity, actual authored impact selection and rollback before publishing.
struct LegionProjectileVitals {
    float health, lastDamage, hitStunRemaining, invulnerableRemaining;
    float hitFlashRemaining, deathTimer, shieldMaximum, shieldRemaining;
    float shieldContactPulse;
    uint combatAlive;
};

struct LegionProjectilePlateImpact {
    float bodyDamage, absorbed;
    uint broke;
};

static const uint LegionProjectileVitalNoActor = 0u;
static const uint LegionProjectileVitalRequery = 1u;
static const uint LegionProjectileVitalIFrame = 2u;
static const uint LegionProjectileVitalGuard = 3u;
static const uint LegionProjectileVitalBody = 4u;

static const uint LegionProjectileVitalRememberTarget = 1u << 0;
static const uint LegionProjectileVitalExpire = 1u << 1;
static const uint LegionProjectileVitalQueueIFrameIgnored = 1u << 2;
static const uint LegionProjectileVitalQueueHit = 1u << 3;
static const uint LegionProjectileVitalQueueDamage = 1u << 4;
static const uint LegionProjectileVitalQueueShieldContact = 1u << 5;
static const uint LegionProjectileVitalQueueShieldIgnored = 1u << 6;
static const uint LegionProjectileVitalQueueShieldBreak = 1u << 7;
static const uint LegionProjectileVitalAfterSplashCheckDeath = 1u << 8;

struct LegionProjectileVitalDecision {
    uint status, flags;
    float healthBefore, healthAfter;
    float appliedDamage, shieldBefore, shieldAfter;
    LegionProjectilePlateImpact plate;
};

// C++ std::max/min return the left argument on ties (including signed zero)
// or unordered comparisons; do not use the GPU's NaN-eliding min/max op.
float LegionProjectileVitalMax(float a, float b) { return a < b ? b : a; }
float LegionProjectileVitalMin(float a, float b) { return b < a ? b : a; }
bool LegionProjectileVitalFinite(float a) { return (asuint(a) & 0x7f800000u) != 0x7f800000u; }

// CharacterContactExecution.h::CommitCharacterImpact, scalar vitals writes
// only. damage is native appliedDamage (after armor, without another clamp).
// Positive HP difference is not the CombatDamage event gate; appliedDamage is.
void LegionCommitCharacterImpactVitals(inout LegionProjectileVitals actor, float damage, float stun, float invulnerability) {
    actor.lastDamage = damage;
    const precise float remainder = actor.health - damage;
    actor.health = LegionProjectileVitalMax(0.f, remainder);
    actor.hitStunRemaining = LegionProjectileVitalMax(actor.hitStunRemaining, stun);
    actor.invulnerableRemaining = LegionProjectileVitalMax(0.f, invulnerability);
    actor.hitFlashRemaining = LegionProjectileVitalMax(actor.hitFlashRemaining, .16f);
}

// CharacterShieldDefense.h::InterceptAtPlate + Intercept(true,true,...).
// The initial cap is what consumes overkill against an already-authorized
// plate. Even a breaking hit has no DIRECT spill to the wearer's HP. An
// authored splash is a separate native operation (may include this wearer).
LegionProjectilePlateImpact LegionInterceptProjectilePlate(inout LegionProjectileVitals actor, float unshieldedDamage) {
    LegionProjectilePlateImpact impact;
    impact.bodyDamage = unshieldedDamage;
    impact.absorbed = 0.f;
    impact.broke = 0u;
    if (!LegionProjectileVitalFinite(unshieldedDamage)) return impact;
    const float capped = LegionProjectileVitalMin(unshieldedDamage, actor.shieldRemaining);
    impact.bodyDamage = capped;
    if (!LegionProjectileVitalFinite(capped) || capped <= 0.f ||
        !LegionProjectileVitalFinite(actor.shieldRemaining) || actor.shieldRemaining <= 0.f) return impact;
    impact.absorbed = LegionProjectileVitalMin(actor.shieldRemaining, capped);
    const precise float durability = actor.shieldRemaining - impact.absorbed;
    const precise float bodyDamage = capped - impact.absorbed;
    actor.shieldRemaining = durability;
    actor.shieldContactPulse = .18f;
    impact.bodyDamage = bodyDamage;
    impact.broke = actor.shieldMaximum > 0.f && durability <= 0.f ? 1u : 0u;
    return impact;
}

uint LegionProjectileVitalPreflight(LegionProjectileVitals actor, uint contactKind) {
    if (contactKind != ProjectileContactBody && contactKind != ProjectileContactGuard) {
        return contactKind == ProjectileContactNone || contactKind == ProjectileContactSolid || contactKind == ProjectileContactTerrain ?
            LegionProjectileVitalNoActor : LegionProjectileVitalRequery;
    }
    if (actor.combatAlive != 1u) return LegionProjectileVitalRequery;
    // Guard was only eligible when iframe <= 0; a now invulnerable defender
    // invalidates the guard geometry selection rather than converting it to an
    // ignored *body* hit or dropping another now-valid candidate.
    if (actor.invulnerableRemaining > 0.f)
        return contactKind == ProjectileContactGuard ? LegionProjectileVitalRequery : LegionProjectileVitalIFrame;
    return contactKind == ProjectileContactGuard ? LegionProjectileVitalGuard : LegionProjectileVitalBody;
}

// Apply one accepted actor lane to local state owned by the caller. Never call
// Guard with a stale plate/raised state. Caller supplies the native unshielded
// damage and hit-stun scalars (after any authorized showcase scaling), and the
// target's current armor multiplier. This cannot allocate events or expire
// entities; flags only describe native obligations for the later consumers.
LegionProjectileVitalDecision LegionApplyProjectileActorVitals(inout LegionProjectileVitals actor, uint contactKind,
    float unshieldedDamage, float armorDamageMultiplier, float appliedHitStun, float targetInvulnerableSeconds) {
    LegionProjectileVitalDecision outcome = (LegionProjectileVitalDecision)0;
    outcome.status = LegionProjectileVitalPreflight(actor, contactKind);
    outcome.healthBefore = actor.health;
    outcome.healthAfter = actor.health;
    outcome.shieldBefore = actor.shieldRemaining;
    outcome.shieldAfter = actor.shieldRemaining;
    if (outcome.status == LegionProjectileVitalIFrame) {
        // Native already puts the arrow at the contact point. It emits an
        // ignored event, but does NOT append hitEntities, damage or expire.
        outcome.appliedDamage = unshieldedDamage;
        outcome.flags = LegionProjectileVitalQueueIFrameIgnored;
    } else if (outcome.status == LegionProjectileVitalGuard) {
        outcome.plate = LegionInterceptProjectilePlate(actor, unshieldedDamage);
        outcome.shieldAfter = actor.shieldRemaining;
        outcome.flags = LegionProjectileVitalRememberTarget | LegionProjectileVitalExpire;
        if (outcome.plate.absorbed > 0.f) {
            outcome.flags |= LegionProjectileVitalQueueShieldContact;
            if (outcome.plate.bodyDamage <= 0.f) outcome.flags |= LegionProjectileVitalQueueShieldIgnored;
        }
        if (outcome.plate.broke != 0u) outcome.flags |= LegionProjectileVitalQueueShieldBreak;
    } else if (outcome.status == LegionProjectileVitalBody) {
        const precise float appliedDamage = unshieldedDamage * armorDamageMultiplier;
        outcome.appliedDamage = appliedDamage;
        LegionCommitCharacterImpactVitals(actor, appliedDamage, appliedHitStun, targetInvulnerableSeconds);
        outcome.healthAfter = actor.health; // ordered event before splash, not the final HP of the transaction
        outcome.flags = LegionProjectileVitalRememberTarget | LegionProjectileVitalExpire |
            LegionProjectileVitalQueueHit | LegionProjectileVitalAfterSplashCheckDeath;
        if (appliedDamage > .01f) outcome.flags |= LegionProjectileVitalQueueDamage;
    }
    return outcome;
}

// Finalize the direct target exactly at the post-splash native boundary. This
// changes just combat liveness and death timer. The result authorizes the
// external one-time death record and simultaneous eligibility invalidation.
bool LegionFinishProjectileDirectDeath(inout LegionProjectileVitals actor) {
    if (!(actor.health <= 0.f) || actor.combatAlive != 1u) return false;
    actor.combatAlive = 0u;
    actor.deathTimer = 0.f;
    return true;
}

// Still owned by the live ordered transaction / native event sinks:
// - Apply hit reaction/action timing, interruption, input/attack buffers, motor
//   push and defeat side at the same ordinal. Later raised-shield eligibility
//   reads the action state; a queue that only runs after the step is insufficient.
// - Traverse authored splash, battlefield launch, companion progress, and any
//   dependent guards/other actors before death decisions or later projectiles.
// - As part of death, invalidate active hurtbox, AI, controller, motor and attack
//   ownership before another candidate can see them. Then emit presentation,
//   ragdoll, lock-on cleanup and CombatDeath in the recorded source order.
// - Preserve projectile position/trail, hitEntities, followup, embedded arrows,
//   event stamps, and pending removal behavior. Do not claim gameplay authority
//   with unsupported sinks or a mutation that only keeps a stale winner alive.

#endif
