#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace isekai::adventurer {
// The approved skin has a single in-place forward dodge. Retarget its root
// heading to the actual committed travel, without changing the actor's facing,
// movement or animation clock. The mesh and attached gear share this rotation.
inline DirectX::XMMATRIX DodgePresentationRotation(DirectX::FXMMATRIX actorRotation,
	const DirectX::XMFLOAT3& travel, float time, float startup, float moveEnd, float turnBackEnd) {
	using namespace DirectX;
	const float travelLengthSq = travel.x * travel.x + travel.z * travel.z;
	const float actorX = XMVectorGetX(actorRotation.r[2]), actorZ = XMVectorGetZ(actorRotation.r[2]);
	if (!std::isfinite(travelLengthSq) || travelLengthSq <= 1.e-8f ||
		actorX * actorX + actorZ * actorZ <= 1.e-8f || !std::isfinite(time)) return actorRotation;
	const float side = actorZ * travel.x - actorX * travel.z;
	const float facing = actorX * travel.x + actorZ * travel.z;
	// Make an exactly reversed roll choose a stable turn side even at -0.
	const float yaw = facing < 0.f && std::abs(side) <= -facing * 1.e-5f ? XM_PI : std::atan2(side, facing);
	const auto ease = [](float value) {
		const float t = std::clamp(value, 0.f, 1.f);
		return t * t * (3.f - 2.f * t);
	};
	const float enter = startup > 0.f ? ease(time / startup) : 1.f;
	const float recover = turnBackEnd > moveEnd ? 1.f - ease((time - moveEnd) / (turnBackEnd - moveEnd)) : 1.f;
	return actorRotation * XMMatrixRotationY(yaw * enter * recover);
}
}
