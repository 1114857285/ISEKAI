#pragma once

#include "EcsWorld.h"

// A game-owned wall transaction, independent of SDK topology and navigation.
// The scene keeps the mesh assets and support; these handles are only proxies.
namespace IsekaiSiege {

struct WallBreach {
	uint64_t round = 0;
	EcsEntity wall;
	std::array<EcsEntity, 2> shoulders = {};
	bool breached = false;

	bool Commit(EcsWorld& world, const EcsSiegeImpactResult& impact) {
		if (breached || !round || impact.status != EcsSiegeImpactStatus::Destroyed ||
			impact.target.id != wall.id || impact.target.generation != wall.generation || impact.round != round)
			return false;
		const auto* damageable = world.GetDamageableWorld(wall);
		auto* solid = world.GetCollider(wall);
		const auto replacement = [&](EcsEntity entity) -> EcsColliderComponent* {
			if (entity.id == wall.id || !world.GetTransform(entity)) return nullptr;
			auto* collider = world.GetCollider(entity);
			return collider && !collider->enabled && !collider->isTrigger &&
				collider->role == PhysicsColliderRole::Wall && collider->shape == EcsColliderShape::Box ? collider : nullptr;
		};
		auto* left = replacement(shoulders[0]);
		auto* right = replacement(shoulders[1]);
		if (!damageable || damageable->siegeRound != round || !damageable->destroyed ||
			damageable->siegeBarrier != BarrierKind::Wall || !solid || !solid->enabled ||
			solid->isTrigger || solid->role != PhysicsColliderRole::Wall || !left || !right || left == right) return false;
		// Commit together before the caller republishes physics and renders.
		left->enabled = right->enabled = true;
		solid->enabled = false;
		breached = true;
		return true;
	}

	// A failed native publication may never leave a cosmetic opening behind.
	// The destroyed structure stays destroyed and blocked for investigation.
	void RestoreSolid(EcsWorld& world) {
		if (auto* solid = world.GetCollider(wall)) solid->enabled = true;
		for (auto shoulder : shoulders)
			if (auto* replacement = world.GetCollider(shoulder)) replacement->enabled = false;
		breached = false;
	}
};

} // namespace IsekaiSiege
