#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

enum class CombatSupportCastKind : uint8_t {
	None,
	Heal,
	Revive
};

struct CombatSupportCastState {
	CombatSupportCastKind kind = CombatSupportCastKind::None;
	float elapsedSeconds = 0.0f;
	float durationSeconds = 0.0f;
	float releaseSeconds = 0.0f;
	float contactDurationSeconds = 0.0f;
	uint32_t serial = 0;
	bool released = false;
};

struct CombatSupportCastStep {
	bool released = false;
	bool finished = false;
	bool cancelled = false;
};

inline bool IsCombatSupportCastActive(const CombatSupportCastState& state) {
	return state.kind != CombatSupportCastKind::None;
}

inline void CancelCombatSupportCast(CombatSupportCastState& state) {
	// Retain timing and serial for diagnostics; only Begin advances the identity.
	state.kind = CombatSupportCastKind::None;
}

inline bool BeginCombatSupportCast(
	CombatSupportCastState& state,
	CombatSupportCastKind kind,
	float durationSeconds,
	float releaseSeconds,
	float contactDurationSeconds = 0.10f) {
	if (IsCombatSupportCastActive(state) ||
		(kind != CombatSupportCastKind::Heal && kind != CombatSupportCastKind::Revive) ||
		!std::isfinite(durationSeconds) || !std::isfinite(releaseSeconds) ||
		!std::isfinite(contactDurationSeconds) || releaseSeconds <= 0.0f ||
		contactDurationSeconds <= 0.0f ||
		releaseSeconds < contactDurationSeconds * 0.5f ||
		releaseSeconds + contactDurationSeconds >= durationSeconds) return false;
	const uint32_t nextSerial = state.serial + 1u;
	state = {};
	state.kind = kind;
	state.durationSeconds = durationSeconds;
	state.releaseSeconds = releaseSeconds;
	state.contactDurationSeconds = contactDurationSeconds;
	state.serial = nextSerial != 0u ? nextSerial : 1u;
	return true;
}

inline CombatSupportCastStep AdvanceCombatSupportCast(
	CombatSupportCastState& state,
	float deltaSeconds,
	bool canContinue) {
	CombatSupportCastStep result = {};
	if (!IsCombatSupportCastActive(state)) return result;
	const bool validState = (state.kind == CombatSupportCastKind::Heal || state.kind == CombatSupportCastKind::Revive) &&
		std::isfinite(state.elapsedSeconds) &&
		std::isfinite(state.durationSeconds) && std::isfinite(state.releaseSeconds) &&
		std::isfinite(state.contactDurationSeconds) && state.elapsedSeconds >= 0.0f &&
		state.releaseSeconds > 0.0f && state.contactDurationSeconds > 0.0f &&
		state.releaseSeconds >= state.contactDurationSeconds * 0.5f &&
		state.releaseSeconds + state.contactDurationSeconds < state.durationSeconds &&
		state.elapsedSeconds <= state.durationSeconds && state.serial != 0u;
	if (!canContinue || !validState) {
		CancelCombatSupportCast(state);
		result.cancelled = true;
		return result;
	}
	if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) return result;
	const float previous = state.elapsedSeconds;
	state.elapsedSeconds = (std::min)(state.durationSeconds, previous + deltaSeconds);
	if (!state.released && previous < state.releaseSeconds &&
		state.elapsedSeconds >= state.releaseSeconds) {
		state.released = true;
		result.released = true;
	}
	if (state.elapsedSeconds >= state.durationSeconds) {
		state.kind = CombatSupportCastKind::None;
		result.finished = true;
	}
	return result;
}
