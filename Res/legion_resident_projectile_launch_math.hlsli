#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_LAUNCH_MATH
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_LAUNCH_MATH

#include "legion_resident_projectile_vitals.hlsli"

struct LegionProjectileLaunchEvent {
    float3 impactCenter; uint projectileKind;
    float3 projectileVelocity; uint actionSerial;
    float3 postDamageTargetRoot; float damageGateValue;
    uint entity, generation, reserved0, reserved1;
};

struct LegionProjectileLaunchActor {
    float3 launchVelocity; uint entity;
    float launchGroundY, launchAirTime, launchTimeRemaining, launchLandingRecovery;
    float launchSpinSpeed, mobilityTimeRemaining, hitStunRemaining; uint mobilityState;
    float committedMoveDistance, committedMoveRemaining, moveLockRemaining; uint generation;
    float3 ragdollLinearVelocity; float ragdollLastImpactStrength;
    uint ragdollPoseProfile, tacticRole, actorFlags, reserved;
};

struct LegionProjectileLaunchDecision { uint status, flags, launchHash, reserved; };
struct LegionProjectileLaunchContribution { float3 kick; float duration; };

static const uint LegionLaunchEliteMeteor = 4u, LegionLaunchEliteBurstArrow = 5u, LegionLaunchLastKnownKind = 6u;
static const uint LegionLaunchEliteSwordRole = 7u, LegionLaunchEliteSupportRole = 10u;
static const uint LegionLaunchMobilityNone = 0u, LegionLaunchMobilityLunge = 2u;
static const uint LegionLaunchRagdollHeavy = 5u, LegionLaunchRagdollCollapse = 6u;
static const uint LegionLaunchTactic = 1u, LegionLaunchTacticEnabled = 2u, LegionLaunchTransform = 4u, LegionLaunchStats = 8u;
static const uint LegionLaunchAction = 16u, LegionLaunchRagdoll = 32u, LegionLaunchRagdollActive = 64u;
static const uint LegionLaunchRagdollRuntime = 128u, LegionLaunchAllFlags = 255u;
static const uint LegionLaunchNoOp = 0u, LegionLaunchApplied = 1u, LegionLaunchRejected = 2u;
static const uint LegionLaunchStarting = 1u, LegionLaunchActionChanged = 2u, LegionLaunchRagdollChanged = 4u, LegionLaunchElite = 8u;

uint LegionFNVLaunchWord(uint state, uint word) { return (state ^ word) * 16777619u; }

// A word-level ordered receipt, independent of any FP velocity tolerance.
// Call only for an actual Applied decision, before incrementing applied count.
void LegionFoldLaunchReceipt(ProjectileSelectKey key, LegionProjectileLaunchEvent impact, bool splash, uint appliedBefore,
    inout uint orderHash, inout uint damageHash) {
    uint identity = appliedBefore ? orderHash : 2166136261u;
    identity = LegionFNVLaunchWord(identity, key.creationLo);
    identity = LegionFNVLaunchWord(identity, key.creationHi);
    identity = LegionFNVLaunchWord(identity, key.entity);
    identity = LegionFNVLaunchWord(identity, key.generation);
    identity = LegionFNVLaunchWord(identity, impact.entity);
    identity = LegionFNVLaunchWord(identity, impact.generation);
    identity = LegionFNVLaunchWord(identity, impact.projectileKind);
    identity = LegionFNVLaunchWord(identity, impact.actionSerial);
    orderHash = LegionFNVLaunchWord(identity, splash ? 2u : 1u);
    damageHash = LegionFNVLaunchWord(appliedBefore ? damageHash : 2166136261u, asuint(impact.damageGateValue));
}

bool LegionLaunchFloatBitsRepresentable(uint bits) {
    // Exclude denormals rather than adjudicating branches on data that DXBC
    // may flush to zero while the CPU retains it. Ordinary game state is FP32.
    const uint magnitude = bits & 0x7fffffffu;
    return magnitude == 0u || (magnitude >= 0x00800000u && magnitude < 0x7f800000u);
}

bool LegionLaunchFloatRepresentable(float value) { return LegionLaunchFloatBitsRepresentable(asuint(value)); }

float2 LegionLaunchNormalizeXZ(float2 value, float2 fallback) {
    // Native NormalizeHorizontal3Or -> Normalize3Or on (x, 0, z). Preserve
    // its finiteness test, inclusive cutoff, then sqrt -> reciprocal -> scale.
    const precise float lengthSq = value.x * value.x + value.y * value.y;
    if (!LegionProjectileVitalFinite(lengthSq) || lengthSq <= 1.0e-6f) return fallback;
    const precise float invLength = 1.0f / sqrt(lengthSq);
    const precise float2 normalized = value * invLength;
    return normalized;
}

void LegionLaunchAfterDamageAction(inout LegionProjectileLaunchActor actor, float health, float hitStunRemaining) {
    actor.hitStunRemaining = hitStunRemaining;
    // CharacterContactExecution::CommitCharacterImpact runs before BOTH
    // launch callers. The old movement lock is discarded; launch will clear
    // the freshly committed push and extend this new duration if necessary.
    if (actor.actorFlags & LegionLaunchAction) actor.moveLockRemaining = health <= 0.f ? 9999.f : hitStunRemaining;
}

bool LegionLaunchProjectDirectDeath(LegionProjectileLaunchEvent impact, float appliedKnockback,
    inout LegionProjectileLaunchActor actor) {
    // Native DIRECT lethal projectile branch runs after splash and overrides
    // the represented ragdoll values (not tactic launch/body lock). The full
    // ragdoll lifecycle, pose, joints and fall basis stay outside this draft.
    if (!(actor.actorFlags & LegionLaunchRagdoll)) return true;
    if (!(actor.actorFlags & LegionLaunchRagdollRuntime)) {
        actor.actorFlags &= ~LegionLaunchRagdollActive;
        actor.ragdollLinearVelocity = 0.0f;
        actor.ragdollLastImpactStrength = 0.0f;
        return true; // ResetRagdollRuntime does not reset authored poseProfile.
    }
    const bool meteor = impact.projectileKind == LegionLaunchEliteMeteor;
    if (!meteor && impact.projectileKind != LegionLaunchEliteBurstArrow) return false;
    const precise float2 radialDelta = impact.postDamageTargetRoot.xz - impact.impactCenter.xz;
    const precise float2 incoming = LegionLaunchNormalizeXZ(impact.projectileVelocity.xz, float2(0.0f, 1.0f));
    const precise float2 radial = LegionLaunchNormalizeXZ(radialDelta, incoming);
    const precise float2 velocityXZ = radial * (meteor ? 14.5f : 9.5f);
    const precise float strength = appliedKnockback + impact.damageGateValue * 0.06f;
    if (!LegionProjectileVitalFinite(strength)) return false;
    actor.actorFlags |= LegionLaunchRagdollActive;
    actor.ragdollLinearVelocity = float3(velocityXZ.x, meteor ? 11.5f : 7.2f, velocityXZ.y);
    actor.ragdollPoseProfile = LegionLaunchRagdollHeavy;
    actor.ragdollLastImpactStrength = strength;
    return true;
}

// EcsWorld.cpp::launchBattlefieldExplosionTarget. This mutates a value owned
// by the ordered projectile transaction only. The caller still owns damage,
// projectile kind/target provenance, position selection, vfx, airborne physics,
// and ragdoll creation or subsequent simulation. No independent actor write.
LegionProjectileLaunchDecision LegionApplyProjectileLaunch(LegionProjectileLaunchEvent impact,
    inout LegionProjectileLaunchActor actor, out LegionProjectileLaunchContribution contribution) {
    contribution = (LegionProjectileLaunchContribution)0;
    LegionProjectileLaunchDecision result = (LegionProjectileLaunchDecision)0;
    result.status = LegionLaunchRejected;
    if (impact.projectileKind > LegionLaunchLastKnownKind || impact.reserved0 || impact.reserved1) return result;
    const bool meteor = impact.projectileKind == LegionLaunchEliteMeteor;
    if (!meteor && impact.projectileKind != LegionLaunchEliteBurstArrow) { result.status = LegionLaunchNoOp; return result; }
    if (!LegionLaunchFloatRepresentable(impact.damageGateValue)) return result;
    if (impact.damageGateValue <= 0.01f) { result.status = LegionLaunchNoOp; return result; }
    if (!impact.entity || !impact.generation || impact.entity != actor.entity || impact.generation != actor.generation ||
        (actor.actorFlags & ~LegionLaunchAllFlags) || actor.reserved ||
        ((actor.actorFlags & LegionLaunchTacticEnabled) && !(actor.actorFlags & LegionLaunchTactic)) ||
        ((actor.actorFlags & LegionLaunchRagdollActive) && !(actor.actorFlags & LegionLaunchRagdoll))) return result;
    const uint required = LegionLaunchTactic | LegionLaunchTacticEnabled | LegionLaunchTransform | LegionLaunchStats;
    if ((actor.actorFlags & required) != required) { result.status = LegionLaunchNoOp; return result; }
    if (actor.tacticRole > LegionLaunchEliteSupportRole || actor.mobilityState > LegionLaunchMobilityLunge ||
        !LegionLaunchFloatRepresentable(impact.postDamageTargetRoot.x) || !LegionLaunchFloatRepresentable(impact.postDamageTargetRoot.y) ||
        !LegionLaunchFloatRepresentable(impact.postDamageTargetRoot.z) || !LegionLaunchFloatRepresentable(impact.impactCenter.x) ||
        !LegionLaunchFloatRepresentable(impact.impactCenter.z) || !LegionLaunchFloatRepresentable(impact.projectileVelocity.x) ||
        !LegionLaunchFloatRepresentable(impact.projectileVelocity.z) || !LegionLaunchFloatRepresentable(actor.launchVelocity.y) ||
        !LegionLaunchFloatRepresentable(actor.launchTimeRemaining) || !LegionLaunchFloatRepresentable(actor.hitStunRemaining)) return result;
    const bool starting = actor.launchTimeRemaining <= 0.f;
    const bool hasAction = (actor.actorFlags & LegionLaunchAction) != 0u;
    const bool activeRagdoll = (actor.actorFlags & LegionLaunchRagdollActive) != 0u;
    if ((!starting && (!LegionLaunchFloatRepresentable(actor.launchGroundY) || !LegionLaunchFloatRepresentable(actor.launchAirTime))) ||
        (hasAction && !LegionLaunchFloatRepresentable(actor.moveLockRemaining)) ||
        (activeRagdoll && (actor.ragdollPoseProfile > LegionLaunchRagdollCollapse || !LegionLaunchFloatRepresentable(actor.ragdollLastImpactStrength)))) return result;

    const bool elite = actor.tacticRole >= LegionLaunchEliteSwordRole; // enum upper bound checked above
    const float resistance = elite ? 0.52f : 1.0f;
    const uint hash = impact.entity * 1664525u + impact.actionSerial * 1013904223u; // unsigned modulo 2^32
    const precise float variation = float((hash >> 8u) & 0xffu) / 255.0f;
    const precise float sideVariation = (float((hash >> 16u) & 0xffu) / 255.0f - 0.5f) * 0.48f;
    const precise float2 radialDelta = impact.postDamageTargetRoot.xz - impact.impactCenter.xz;
    const precise float2 incoming = LegionLaunchNormalizeXZ(impact.projectileVelocity.xz, float2(0.0f, 1.0f));
    const precise float2 radial = LegionLaunchNormalizeXZ(radialDelta, incoming);
    const precise float2 tangent = float2(-radial.y, radial.x);
    const precise float2 direction = LegionLaunchNormalizeXZ(radial + tangent * sideVariation, radial);
    const precise float horizontal = (meteor ? 13.5f + variation * 4.5f : 8.5f + variation * 3.2f) * resistance;
    const precise float vertical = (meteor ? 10.8f + variation * 3.0f : 6.8f + variation * 2.2f) * resistance;
    const precise float2 velocityXZ = direction * horizontal;
    const precise float duration = LegionProjectileVitalMin(2.35f, 2.0f * vertical / 18.0f + 0.40f);
    // The pulse is independent of the target's prior (shadow seed) velocity,
    // age, ground cache, duration and post-impact state.
    contribution.kick = float3(velocityXZ.x, vertical, velocityXZ.y);
    contribution.duration = duration;
    const float nextRemaining = LegionProjectileVitalMax(actor.launchTimeRemaining, duration);
    const precise float controlLock = nextRemaining + 0.20f;
    const precise float spin = ((hash & 1u) != 0u ? 1.0f : -1.0f) * (meteor ? 5.0f : 3.8f) * resistance;

    if (starting) {
        actor.launchGroundY = impact.postDamageTargetRoot.y;
        actor.launchAirTime = 0.0f;
    }
    actor.launchVelocity = float3(velocityXZ.x, LegionProjectileVitalMax(actor.launchVelocity.y, vertical), velocityXZ.y);
    actor.launchTimeRemaining = nextRemaining;
    actor.launchLandingRecovery = 0.0f;
    actor.launchSpinSpeed = spin;
    actor.mobilityState = LegionLaunchMobilityNone;
    actor.mobilityTimeRemaining = 0.0f;
    actor.hitStunRemaining = LegionProjectileVitalMax(actor.hitStunRemaining, controlLock);
    if (hasAction) {
        actor.committedMoveDistance = 0.0f;
        actor.committedMoveRemaining = 0.0f;
        actor.moveLockRemaining = LegionProjectileVitalMax(actor.moveLockRemaining, controlLock);
    }
    if (activeRagdoll) {
        actor.ragdollLinearVelocity = float3(velocityXZ.x, vertical, velocityXZ.y);
        actor.ragdollPoseProfile = LegionLaunchRagdollHeavy;
        const precise float strength = horizontal + vertical;
        actor.ragdollLastImpactStrength = LegionProjectileVitalMax(actor.ragdollLastImpactStrength, strength);
    }
    result.status = LegionLaunchApplied;
    result.flags = (starting ? LegionLaunchStarting : 0u) | (hasAction ? LegionLaunchActionChanged : 0u) |
        (activeRagdoll ? LegionLaunchRagdollChanged : 0u) | (elite ? LegionLaunchElite : 0u);
    result.launchHash = hash;
    return result;
}

LegionProjectileLaunchDecision LegionApplyProjectileLaunch(LegionProjectileLaunchEvent impact,
    inout LegionProjectileLaunchActor actor) {
    LegionProjectileLaunchContribution ignored;
    return LegionApplyProjectileLaunch(impact, actor, ignored);
}
#endif
