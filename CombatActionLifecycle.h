#pragma once

// Target selection must not own the action clock. Once released, projectiles
// are independent; a lost target only suppresses this actor's remaining effects.
enum class EnemyActionContinuation {
	Idle,
	Advance,
	Cancel,
	RecoveryOnly
};

constexpr EnemyActionContinuation ResolveEnemyActionContinuation(
	bool actorEnabled, bool actionActive, bool attackAction,
	bool releaseConsumed, bool targetValid, bool recoveryOnly = false) {
	if (!actionActive) return EnemyActionContinuation::Idle;
	if (!actorEnabled) return EnemyActionContinuation::Cancel;
	if (!attackAction) return EnemyActionContinuation::Advance;
	if (recoveryOnly) return EnemyActionContinuation::RecoveryOnly;
	if (targetValid) return EnemyActionContinuation::Advance;
	return releaseConsumed ? EnemyActionContinuation::RecoveryOnly
		: EnemyActionContinuation::Cancel;
}
