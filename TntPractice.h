#pragma once

#include "EcsWorld.h"

namespace isekai::tnt {

// The two practice swordsmen and their captain cover 2.45 m in 1.40 s.
// Nia's 0.30 s stagger can keep a straight charge inside the 2.20 m circle.
inline constexpr float kRadiusMeters = 2.20f;
inline constexpr float kWaitSeconds = 1.40f;
// Leave the original 0.08–0.12 s contact protection intact. A late hit never
// extends a mark or guarantees a victim; the resolved positions still decide.
inline constexpr float kEarlySeconds = .16f;

constexpr bool Same(EcsEntity a, EcsEntity b) {
	return a.id && a.generation && a.id == b.id && a.generation == b.generation;
}

constexpr bool Inside(const EcsTntPracticeState& s, const DirectX::XMFLOAT3& feet) {
	const float x = feet.x - s.center.x, y = feet.y - s.center.y, z = feet.z - s.center.z;
	return s.radius > 0.f && y >= -.65f && y <= .65f && x*x + z*z <= s.radius*s.radius;
}

constexpr void Arm(EcsTntPracticeState& s, EcsEntity target, const DirectX::XMFLOAT3& center,
	uint64_t serial, uint32_t action, uint64_t frame) {
	s.serial = serial;
	s.actionSerial = action;
	s.castFrame = frame;
	s.target = target;
	s.center = center;
	s.radius = kRadiusMeters;
	s.duration = s.remaining = kWaitSeconds;
	s.armed = true;
	s.empowered = s.triggeredByPlayer = false;
	s.burstFrame = 0;
	s.burstAge = -1.f;
	s.hits = 0;
	s.damageDealt = 0.f;
}

enum class Response { None, Empower, Hasten };

constexpr Response Reaction(const EcsTntPracticeState& s, EcsEntity actor, float hpBefore, float hpAfter) {
	if (!s.armed || !(hpBefore > hpAfter) || hpAfter < 0.f) return Response::None;
	if (Same(s.nia, actor) && !s.empowered) return Response::Empower;
	if (Same(s.player, actor) && s.remaining > kEarlySeconds) return Response::Hasten;
	return Response::None;
}

constexpr void Respond(EcsTntPracticeState& s, Response response) {
	if (response == Response::Empower) s.empowered = true;
	if (response == Response::Hasten) {
		s.triggeredByPlayer = true;
		s.remaining = kEarlySeconds;
	}
}

// One fixed combat step, after all actor movement. Consume the mark BEFORE
// emitting any damage; a miss is a resolved spell just as much as a hit.
constexpr bool Advance(EcsTntPracticeState& s, float dt, uint64_t frame) {
	if (!(dt > 0.f) || !s.serial || s.castFrame == frame) return false;
	if (!s.armed) {
		if (s.burstAge >= 0.f) s.burstAge += dt;
		return false;
	}
	if (s.remaining > dt + 1.e-6f) {
		s.remaining -= dt;
		return false;
	}
	s.armed = false;
	s.remaining = 0.f;
	s.burstAge = 0.f;
	s.burstFrame = frame;
	return true;
}

} // namespace isekai::tnt
