#pragma once

#include "EcsWorld.h"
#include <algorithm>
#include <cmath>

// Pure character-state transitions. Detectors supply authorized contact;
// player and AI motors own actual displacement. No render or scene dependency.
namespace CharacterContactExecution {
struct LocalImpactBeat { float source = 0.f, target = 0.f; bool heavy = false; };

// One confirmed loss of HP, one local beat. FX, repeated death notifications
// and transparent contacts cannot restart it. Ranged impact is felt at arrival,
// not retroactively by the archer. The melee clip and sweep share the same clock.
inline LocalImpactBeat PlaceLocalImpactBeat(const EcsGameplayEvent& e, bool twoHandSword,
	const EcsCombatFeedbackSettings& feedback, EcsCombatActionStateComponent* source,
	EcsCombatActionStateComponent* target) {
	LocalImpactBeat beat{};
	if (e.type != EcsGameplayEvent::Type::CombatDamage || !e.hasContact || !e.hasHealthDelta ||
	    !(e.healthBefore > e.healthAfter) || !std::isfinite(e.healthBefore) || !std::isfinite(e.healthAfter)) return beat;
	const bool melee = e.impactDelivery == EcsImpactDelivery::Melee;
	using Id = EcsCombatActionId;
	beat.heavy = melee && (twoHandSword || e.combatAction == Id::Heavy || e.combatAction == Id::Light4 ||
		e.combatAction == Id::EnemyJumpAttack || e.combatAction == Id::EnemyGroundSlam ||
		e.combatAction == Id::EnemyWhirlwind || e.healthBefore - e.healthAfter >= 30.f);
	if (!feedback.enabled || !feedback.hitStopEnabled) return beat;
	const float selected = e.healthAfter <= 0.f ? feedback.deathHitStopSeconds :
		beat.heavy ? feedback.heavyHitStopSeconds : feedback.lightHitStopSeconds;
	if (!(selected > 0.f)) return beat;
	const float punch = std::clamp((std::max)(selected, e.authoredHitStop), 0.f, .125f);
	if (melee && e.actionSerial && source && source->actionSerial == e.actionSerial && source->current == e.combatAction) {
		beat.source = punch;
		source->hitStopRemaining = (std::max)(source->hitStopRemaining, beat.source);
	}
	if (target && target->current == Id::HitReact && e.healthAfter > 0.f) {
		beat.target = melee ? .82f * punch : (std::min)(.040f, .62f * punch);
		target->hitStopRemaining = (std::max)(target->hitStopRemaining, beat.target);
	}
	return beat;
}

// The first pose of an authored recoil is commonly the neutral stance. Enter a
// readable compression pose on impact, hold it, then finish on the real recovery.
inline float HitReactionClipProgress(float actionTime, float duration) {
	return .16f + .84f * std::clamp(actionTime / (std::max)(.001f, duration), 0.f, 1.f);
}

inline void SyncCombatInputBufferFlags(EcsCombatActionStateComponent& actionState) {
	actionState.lightBuffered = actionState.lightBufferRemaining > 0.0f;
	actionState.heavyBuffered = actionState.heavyBufferRemaining > 0.0f;
	actionState.dodgeBuffered = actionState.dodgeBufferRemaining > 0.0f;
}

inline void ClearCombatInputBuffers(EcsCombatActionStateComponent& actionState, bool clearDodge, bool clearHeavy, bool clearLight) {
	if (clearDodge) {
		actionState.dodgeBufferRemaining = 0.0f;
		actionState.dodgeBufferMoveAxis = { 0.0f, 0.0f };
		actionState.dodgeBufferHasDirection = false;
		actionState.dodgeBufferHadMoveInput = false;
		actionState.dodgeBufferForceForwardClip = false;
	}
	if (clearHeavy) {
		actionState.heavyBufferRemaining = 0.0f;
	}
	if (clearLight) {
		actionState.lightBufferRemaining = 0.0f;
	}
	SyncCombatInputBufferFlags(actionState);
}

// Input and tactical selection are policies; the committed instance is not.
// A serial identifies one authored action, regardless of which brain began it.
template<class Timing>
inline void BeginCharacterAction(EcsCombatActionStateComponent& state, EcsCombatActionId id,
	const Timing& timing) {
	if (++state.actionSerial == 0) ++state.actionSerial;
	state.current = id;
	state.hitPresentationSide = isekai::character::ImpactSide::Unknown;
	state.queued = EcsCombatActionId::None;
	state.activeCombatArt = EcsPlayerCombatArtId::None;
	state.time = state.previousTime = 0.0f;
	state.duration = timing.duration;
	state.startup = timing.startup;
	state.active = timing.active;
	state.recovery = timing.recovery;
	state.cancelWindowStart = timing.cancelStart;
	state.cancelWindowEnd = timing.cancelEnd;
	state.hitStopRemaining = state.activeHitboxRemaining = 0.0f;
	state.heavyWorldStopTime = -1.0f;
	state.committedMoveDistance = state.committedMoveRemaining = timing.committedMoveDistance;
	state.activeHitboxSpawned = state.projectileReleased = false;
}

inline float BeginCharacterClockStep(EcsCombatActionStateComponent& state, float dt) {
	state.previousTime = state.time;
	const float step = (std::max)(0.0f, dt - state.hitStopRemaining);
	state.hitStopRemaining = (std::max)(0.0f, state.hitStopRemaining - dt);
	return step;
}

// Contact geometry, faction checks and presentation stay with their producers.
// No transform writes here: machines consume the one measured push via a motor.
inline void CommitCharacterImpact(EcsCombatStatsComponent& stats, EcsCombatActionStateComponent* state,
	float damage, float stun, float invulnerability, const DirectX::XMFLOAT3& pushDirection,
	float pushMeters, isekai::character::ImpactSide side = isekai::character::ImpactSide::Unknown) {
	const float healthBefore = stats.health;
	stats.lastDamage = damage;
	stats.health = (std::max)(0.0f, stats.health - damage);
	stats.hitStunRemaining = (std::max)(stats.hitStunRemaining, stun);
	stats.invulnerableRemaining = (std::max)(0.0f, invulnerability);
	stats.hitFlashRemaining = (std::max)(stats.hitFlashRemaining, 0.16f);
	if (!state) return;
	const bool dead = stats.health <= 0.0f;
	// Latch the crossing of zero, not a later contact with a body. Keep the
	// direction alongside the terminal action; no velocity or damage depends on it.
	if (!dead || healthBefore > 0.0f || state->current != EcsCombatActionId::Dead) {
		state->hitPresentationSide = stats.health < healthBefore
			? side : isekai::character::ImpactSide::Unknown;
	}
	state->current = dead ? EcsCombatActionId::Dead : EcsCombatActionId::HitReact;
	state->queued = EcsCombatActionId::None;
	state->activeCombatArt = state->queuedCombatArt = EcsPlayerCombatArtId::None;
	state->combatArtBufferRemaining = 0.0f;
	state->comboIndex = 0;
	state->time = state->previousTime = 0.0f;
	state->duration = dead ? 9999.0f : stats.hitStunRemaining;
	state->startup = state->active = state->cancelWindowStart = state->cancelWindowEnd = 0.0f;
	state->recovery = state->moveLockRemaining = state->duration;
	state->activeHitboxRemaining = state->hitStopRemaining = 0.0f;
	state->committedMoveDirection = pushDirection;
	state->committedMoveDistance = state->committedMoveRemaining = dead ? 0.0f : pushMeters;
	state->activeHitboxSpawned = state->projectileReleased = false;
	ClearCombatInputBuffers(*state, true, true, true);
}

inline isekai::character::ImpactSide CommittedDefeatSide(const EcsCombatActionStateComponent* state) noexcept {
	return state && state->current == EcsCombatActionId::Dead
		? state->hitPresentationSide : isekai::character::ImpactSide::Unknown;
}

// Use the current fixed-step interval, not render frames or an AI decision tick.
// Spend blocked travel as well, so a wall cannot store a later burst of motion.
inline float ReactionTravelThisStep(const EcsCombatActionStateComponent& state) {
	const float window = (std::min)(0.12f, state.duration);
	if (window <= 0.0f) return 0.0f;
	const float span = (std::min)(state.time, window) - (std::min)(state.previousTime, window);
	return (std::min)(state.committedMoveRemaining, state.committedMoveDistance * (std::max)(0.0f, span) / window);
}

inline bool AdvanceContactRecovery(EcsCombatActionStateComponent& state, float dt) {
	if (state.current != EcsCombatActionId::HitReact) return false;
	if (state.time < state.duration) {
		state.time = (std::min)(state.duration, state.time + dt);
		state.moveLockRemaining = state.duration - state.time;
		return true; // keep this last interval for the motor
	}
	state.current = EcsCombatActionId::None;
	state.hitPresentationSide = isekai::character::ImpactSide::Unknown;
	state.time = state.previousTime = state.duration = state.recovery = state.moveLockRemaining = 0.0f;
	state.committedMoveDistance = state.committedMoveRemaining = 0.0f;
	return false;
}
} // namespace CharacterContactExecution
