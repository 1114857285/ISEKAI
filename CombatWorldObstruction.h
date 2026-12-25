#pragma once

#include "PhysicsWorld.h"
#include <cmath>

// Current world evidence, not a visibility cache or a weapon/target collision test.
namespace CombatWorldObstruction {
enum class Status { Clear, Blocked, Unavailable, Invalid };
struct Result {
	Status status = Status::Invalid;
	PhysicsRaycastHit blocker = {};
	bool AllowsDamage() const { return status == Status::Clear; }
};

inline Result Query(const PhysicsWorld* world, uint64_t sourceOwnerKey,
	uint64_t exactTargetOwnerKey, const DirectX::XMFLOAT3& origin,
	const DirectX::XMFLOAT3& endpoint) {
	Result result = {};
	if (!world || !world->IsQueryAvailable()) {
		result.status = Status::Unavailable;
		return result;
	}
	const auto finite = [](const DirectX::XMFLOAT3& p) {
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
	};
	if (!finite(origin) || !finite(endpoint)) return result;
	const DirectX::XMFLOAT3 delta = {
		endpoint.x - origin.x, endpoint.y - origin.y, endpoint.z - origin.z };
	const float lengthSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
	if (!std::isfinite(lengthSq) || lengthSq <= 1.0e-10f) return result;
	const float length = std::sqrt(lengthSq);
	PhysicsRaycastRequest query = {};
	query.origin = origin;
	query.direction = { delta.x / length, delta.y / length, delta.z / length };
	query.maxDistance = length;
	query.filter.ignoreOwnerKey = sourceOwnerKey;
	// Exclude just this target's proxy BEFORE testing geometry. A nearest-target
	// shortcut would hide a wall overlapping that proxy; reraying would skip it.
	query.filter.secondaryIgnoreOwnerKey = exactTargetOwnerKey;
	query.filter.includeTriggers = false;
	query.filter.includeCharacters = false;
	query.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
		PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
	query.filter.roleMask = (1u << static_cast<uint32_t>(PhysicsColliderRole::Ground)) |
		(1u << static_cast<uint32_t>(PhysicsColliderRole::Wall)) |
		(1u << static_cast<uint32_t>(PhysicsColliderRole::Kinematic)) |
		(1u << static_cast<uint32_t>(PhysicsColliderRole::DynamicPlaceholder));
	result.blocker = world->Raycast(query);
	// Zero-distance inside-solid hits block too; no distance epsilon allows leakage.
	result.status = result.blocker.hit ? Status::Blocked : Status::Clear;
	return result;
}
}
