#pragma once

#include "GroundMotionSolver.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

// Short-lived steering around a local convex obstacle, not path finding. Every
// query is supplied by the caller and uses its current real capsule and world.
// The caller must exclude committed attacks, abilities and inactive actors, and
// still submit the returned intent through the collision-constrained motor.
namespace GroundObstacleSteering {

using GroundMotion::Contact;
using GroundMotion::Vec;

enum class Phase : uint8_t { Clear, Detour, Blocked };

inline constexpr float ProbeIntervalSeconds = 0.18f;
inline constexpr float MaximumDetourSeconds = 6.0f;
inline constexpr float MaximumDetourPathMeters = 6.0f;
inline constexpr float MinimumSideClearanceMeters = 0.15f;
inline constexpr float OutwardBias = 0.12f;

struct State {
	Phase phase = Phase::Clear;
	int side = 0;
	Vec normal = {};
	Vec tangent = {};
	Vec originalDirection = {};
	uint64_t ownerKey = 0;
	uint64_t targetToken = 0;
	float skinMeters = 0.0f;
	float probeRemaining = 0.0f;
	float seconds = 0.0f;
	float pathMeters = 0.0f;
};

namespace Detail {
inline bool Finite(Vec value) {
	return std::isfinite(value.x) && std::isfinite(value.z);
}

inline Vec Unit(Vec value) {
	if (!Finite(value)) return {};
	const double length = std::sqrt(
		static_cast<double>(value.x) * value.x + static_cast<double>(value.z) * value.z);
	if (length <= 1.0e-6) return {};
	return { static_cast<float>(value.x / length), static_cast<float>(value.z / length) };
}

inline float Dot(Vec a, Vec b) { return a.x * b.x + a.z * b.z; }
inline Vec Scale(Vec value, float scale) { return { value.x * scale, value.z * scale }; }
inline bool HasDirection(Vec value) { return Dot(value, value) > 0.5f; }

inline bool ValidContact(const Contact& contact) {
	if (!std::isfinite(contact.distance) || contact.distance < 0.0f ||
		!Finite(contact.normal) || !std::isfinite(contact.normalY) ||
		!std::isfinite(contact.penetrationDepth) || contact.penetrationDepth < 0.0f ||
		contact.startPenetrating) return false;
	// Match the ground solver: a sloped/vertical normal is not a horizontal
	// wall normal merely because its XZ projection can be normalized.
	return !contact.hit || (std::fabs(contact.normalY) <= 1.0e-4f &&
		HasDirection(Unit(contact.normal)));
}

inline float SafeDistance(const Contact& contact, float distance, float skin) {
	if (!ValidContact(contact)) return 0.0f;
	if (!contact.hit) return distance;
	return (std::max)(0.0f, (std::min)(distance, contact.distance - skin));
}

inline Vec BiasedTangent(Vec tangent, Vec normal) {
	return Unit({ tangent.x + normal.x * OutwardBias, tangent.z + normal.z * OutwardBias });
}

inline bool Exhausted(const State& state) {
	return state.seconds >= MaximumDetourSeconds || state.pathMeters >= MaximumDetourPathMeters;
}
} // namespace Detail

inline void Clear(State& state) { state = {}; }

// Begin is idempotent while active: repeated motor contacts must not restart
// the six-second/six-metre budget or flip the chosen side. A changed target or
// a materially reversed movement request is handled by Update before Begin.
// Query signature: Contact query(Vec offsetFromCurrentCapsule, Vec delta).
template<class Query>
bool Begin(State& state, const Contact& contact, Vec originalDirection,
	uint64_t actorKey, uint64_t targetToken, float probeMeters, float skin, Query query) {
	if (state.phase != Phase::Clear) return state.phase == Phase::Detour;
	Clear(state);
	state.phase = Phase::Blocked;
	state.targetToken = targetToken;
	state.ownerKey = contact.ownerKey;
	state.originalDirection = Detail::Unit(originalDirection);
	state.probeRemaining = ProbeIntervalSeconds;
	if (!contact.hit || !Detail::ValidContact(contact) ||
		!Detail::HasDirection(state.originalDirection) ||
		!std::isfinite(probeMeters) || probeMeters <= MinimumSideClearanceMeters ||
		!std::isfinite(skin) || skin < 0.0f) return false;
	state.skinMeters = skin;
	state.normal = Detail::Unit(contact.normal);
	const Vec positiveTangent = { -state.normal.z, state.normal.x };
	const Vec negativeTangent = Detail::Scale(positiveTangent, -1.0f);
	const Vec positiveDirection = Detail::BiasedTangent(positiveTangent, state.normal);
	const Vec negativeDirection = Detail::BiasedTangent(negativeTangent, state.normal);
	const Contact positive = query(Vec{}, Detail::Scale(positiveDirection, probeMeters));
	const Contact negative = query(Vec{}, Detail::Scale(negativeDirection, probeMeters));
	const float positiveSafe = Detail::SafeDistance(positive, probeMeters, skin);
	const float negativeSafe = Detail::SafeDistance(negative, probeMeters, skin);
	const bool positiveUsable = positiveSafe > MinimumSideClearanceMeters;
	const bool negativeUsable = negativeSafe > MinimumSideClearanceMeters;
	if (!positiveUsable && !negativeUsable) return false;
	// A centimetre tie band avoids unstable side selection from contact noise.
	const bool choosePositive = positiveUsable && (!negativeUsable ||
		(positiveSafe > negativeSafe + 0.01f) ||
		(std::fabs(positiveSafe - negativeSafe) <= 0.01f && (actorKey & 1u) == 0u));
	state.side = choosePositive ? 1 : -1;
	state.tangent = choosePositive ? positiveTangent : negativeTangent;
	state.phase = Phase::Detour;
	return true;
}

template<class Query>
Vec Update(State& state, Vec requestDir, float dt, float lookaheadMeters,
	uint64_t targetToken, Query query) {
	if (!Detail::Finite(requestDir) || !std::isfinite(dt) || dt < 0.0f) {
		if (state.phase != Phase::Clear) state.phase = Phase::Blocked;
		return {};
	}
	const Vec requested = Detail::Unit(requestDir);
	if (state.phase == Phase::Clear) return requested;
	if (state.targetToken != targetToken ||
		(Detail::HasDirection(requested) && Detail::HasDirection(state.originalDirection) &&
			Detail::Dot(requested, state.originalDirection) < -0.25f)) {
		Clear(state);
		return requested;
	}
	// A hold request must never become movement merely because a detour exists.
	if (!Detail::HasDirection(requested)) {
		Clear(state);
		return {};
	}
	if (!std::isfinite(state.seconds) || state.seconds < 0.0f ||
		!std::isfinite(state.pathMeters) || state.pathMeters < 0.0f ||
		!std::isfinite(state.probeRemaining) || state.probeRemaining < 0.0f ||
		!std::isfinite(state.skinMeters) || state.skinMeters < 0.0f ||
		!std::isfinite(lookaheadMeters) || lookaheadMeters <= 0.0f) {
		state.phase = Phase::Blocked;
		return {};
	}
	state.seconds = (std::min)(MaximumDetourSeconds, state.seconds + dt);
	state.probeRemaining = (std::max)(0.0f, state.probeRemaining - dt);
	if (Detail::Exhausted(state)) state.phase = Phase::Blocked;
	if (state.probeRemaining <= 0.0f) {
		state.probeRemaining = ProbeIntervalSeconds;
		const Contact direct = query(Vec{}, Detail::Scale(requested, lookaheadMeters));
		if (Detail::ValidContact(direct) && !direct.hit) {
			Clear(state);
			return requested;
		}
		if (!Detail::ValidContact(direct)) state.phase = Phase::Blocked;
	}
	if (state.phase == Phase::Blocked) return {};
	if (!Detail::HasDirection(Detail::Unit(state.normal)) ||
		!Detail::HasDirection(Detail::Unit(state.tangent))) {
		state.phase = Phase::Blocked;
		return {};
	}
	return Detail::BiasedTangent(state.tangent, state.normal);
}

// Supply only actual motor path length, never intended speed * dt or a target
// delta. No position is stored, so the state cannot retain component pointers.
inline void AdvanceProgress(State& state, float pathMeters) {
	if (state.phase == Phase::Clear) return;
	if (!std::isfinite(pathMeters) || pathMeters < 0.0f ||
		!std::isfinite(state.pathMeters) || state.pathMeters < 0.0f) {
		state.phase = Phase::Blocked;
		return;
	}
	state.pathMeters = (std::min)(MaximumDetourPathMeters, state.pathMeters + pathMeters);
	if (Detail::Exhausted(state)) state.phase = Phase::Blocked;
}

} // namespace GroundObstacleSteering
