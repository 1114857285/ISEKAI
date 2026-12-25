// AI_NAV_TNT_PRACTICE. Included by EcsWorld.cpp; this is an encounter spell,
// not a new projectile class or a second source of animation time.
#include "TntPractice.h"

namespace {
void TraceTntPractice(const EcsTntPracticeState& s, uint64_t frame, const char* stage,
	EcsEntity enemy = {}, float hpBefore = -1.f, float hpAfter = -1.f) {
	static const bool trace = CharacterContactTraceEnabled() || GetEnvironmentFlag(L"DX12_WEAPON_PLAYTEST_TRACE", false);
	if (!trace || !s.sessionId) return;
	std::printf("[TntPractice] stage=%s session=%llu frame=%llu serial=%llu action=%u player=%u:%u nia=%u:%u tnt=%u:%u "
		"seed=%u:%u enemy=%u:%u center=(%.3f,%.3f,%.3f) radius=%.2f remaining=%.4f empowered=%u early=%u "
		"hpBefore=%.2f hpAfter=%.2f hits=%u damage=%.2f\n",
		stage, static_cast<unsigned long long>(s.sessionId), static_cast<unsigned long long>(frame),
		static_cast<unsigned long long>(s.serial), s.actionSerial, s.player.id, s.player.generation, s.nia.id,
		s.nia.generation, s.tnt.id, s.tnt.generation, s.target.id, s.target.generation, enemy.id, enemy.generation,
		s.center.x, s.center.y, s.center.z, s.radius, s.remaining, s.empowered ? 1u : 0u, s.triggeredByPlayer ? 1u : 0u,
		hpBefore, hpAfter, s.hits, s.damageDealt);
	std::fflush(stdout);
}
}

bool EcsWorld::BindTntPractice(uint64_t sessionId, EcsEntity player, EcsEntity nia, EcsEntity tnt,
	const std::vector<EcsEntity>& enemies) {
	using isekai::tnt::Same;
	const auto& current = mTntPractice.state;
	if (sessionId && current.sessionId == sessionId && Same(current.player, player) &&
		Same(current.nia, nia) && Same(current.tnt, tnt) && TntPracticeLive() &&
		std::equal(enemies.begin(), enemies.end(), mTntPractice.enemies.begin(), mTntPractice.enemies.end(), Same))
		return true;
	if (current.sessionId) TraceTntPractice(current, mTraversalPhysicsStep, current.armed ? "cancel" : "unbind");
	mTntPractice = {};
	if (!sessionId) return true;
	if (mGameplayEventScope.Domain() != EcsGameplayEventDomain::CompanionPractice || enemies.empty() ||
		Same(player, nia) || Same(player, tnt) || Same(nia, tnt) || !GetPlayerTag(player)) return false;
	const auto ready = [&](EcsEntity actor, EcsCombatFaction side) {
		const auto* stats = GetCombatStats(actor);
		const auto* body = GetHurtbox(actor);
		return stats && stats->faction == side && stats->alive && stats->health > 0.f &&
			body && body->enabled && GetTransform(actor) && !GetDamageableWorld(actor) && IsCharacterDeployed(actor);
	};
	const auto* ranger = GetSimpleEnemyAi(nia);
	const auto* mage = GetSimpleEnemyAi(tnt);
	if (!ready(player, EcsCombatFaction::Player) || !ready(nia, EcsCombatFaction::Player) ||
		!ready(tnt, EcsCombatFaction::Player) || !ranger || !ranger->enabled || !ranger->ranged ||
		ranger->projectileKind != EcsProjectileKind::Arrow || !mage || !mage->enabled || !mage->ranged ||
		mage->projectileKind != EcsProjectileKind::MagicBolt) return false;
	for (size_t i = 0; i < enemies.size(); ++i) {
		if (!ready(enemies[i], EcsCombatFaction::Enemy) ||
			CombatScopedGroundBurst::Contains(enemies.data(), i, enemies[i])) return false;
	}
	auto& s = mTntPractice.state;
	s.sessionId = sessionId;
	s.player = player;
	s.nia = nia;
	s.tnt = tnt;
	mTntPractice.enemies = enemies;
	mTntPractice.baselineSerial = mCombatTransientSerial;
	TraceTntPractice(s, mTraversalPhysicsStep, "bind");
	return true;
}

bool EcsWorld::IsTntCaster(EcsEntity actor) const {
	return mTntPractice.state.sessionId && isekai::tnt::Same(mTntPractice.state.tnt, actor) &&
		mGameplayEventScope.Domain() == EcsGameplayEventDomain::CompanionPractice;
}

bool EcsWorld::TntPracticeLive() const {
	const auto& s = mTntPractice.state;
	if (!IsTntCaster(s.tnt)) return false;
	for (EcsEntity actor : {s.player, s.tnt}) {
		const auto* stats = GetCombatStats(actor);
		if (!stats || !stats->alive || !(stats->health > 0.f) || stats->faction != EcsCombatFaction::Player ||
			!IsCharacterDeployed(actor)) return false;
	}
	return true;
}

EcsTntPracticeState EcsWorld::ReadTntPractice() const {
	return TntPracticeLive() ? mTntPractice.state : EcsTntPracticeState{};
}

bool EcsWorld::ReleaseTntMark(PhysicsWorld* physicsWorld, EcsEntity target, uint32_t actionSerial, float damage) {
	auto& s = mTntPractice.state;
	const auto& enemies = mTntPractice.enemies;
	const auto* stats = GetCombatStats(target);
	const auto* transform = GetTransform(target);
	if (!TntPracticeLive() || s.armed || !actionSerial || actionSerial == s.actionSerial ||
		!physicsWorld || !physicsWorld->IsQueryAvailable() || !std::isfinite(damage) || damage <= 0.f ||
		!CombatScopedGroundBurst::Contains(enemies.data(), enemies.size(), target) ||
		!stats || !stats->alive || stats->faction != EcsCombatFaction::Enemy || !transform ||
		!IsFiniteFloat3(transform->position) || !IsEntitySimulationActive(target.id)) return false;

	// Use the same standing-floor evidence as Nia's flank and contact pushes.
	// Never follow the original target, or stamp an invented Y on a miss.
	const auto feet = transform->position;
	PhysicsRaycastRequest down{};
	down.origin = {feet.x, feet.y + .12f, feet.z};
	down.direction = {0.f, -1.f, 0.f};
	down.maxDistance = .26f;
	down.filter.ignoreOwnerKey = target.id;
	down.filter.includeCharacters = down.filter.includeTriggers = false;
	down.filter.roleMask = 1u << static_cast<uint32_t>(PhysicsColliderRole::Ground);
	const auto floor = physicsWorld->Raycast(down);
	if (!IsekaiCastleBattle::IsStandingContactFloor(feet.y, floor.hit, floor.ownerKey,
		floor.position.y, floor.normal.y)) {
		TraceTntPractice(s, mTraversalPhysicsStep, "no_floor", target);
		return false;
	}
	const DirectX::XMFLOAT3 center{feet.x, floor.position.y, feet.z};
	const auto aim = AddFloat3(center, {0.f, .08f, 0.f});
	if (!HasCombatWorldAccess(physicsWorld, s.tnt, target, EcsCombatActionId::EnemyShoot, "TntGroundAim",
		nullptr, &aim)) {
		TraceTntPractice(s, mTraversalPhysicsStep, "blocked_aim", target);
		return false;
	}
	isekai::tnt::Arm(s, target, center, ++mCombatTransientSerial, actionSerial, mTraversalPhysicsStep);
	mTntPractice.baseDamage = damage;
	TraceTntPractice(s, mTraversalPhysicsStep, "armed", target);
	return true;
}

bool EcsWorld::TntEnemyInMark(PhysicsWorld* physicsWorld, EcsEntity enemy) const {
	const auto& s = mTntPractice.state;
	const auto reject = [&](const char* stage) {
		if (!s.armed) TraceTntPractice(s, mTraversalPhysicsStep, stage, enemy);
		return false;
	};
	const auto* stats = GetCombatStats(enemy);
	const auto* transform = GetTransform(enemy);
	if (!stats || !stats->alive || stats->faction != EcsCombatFaction::Enemy || GetDamageableWorld(enemy) ||
		!transform || !IsEntitySimulationActive(enemy.id)) return reject("inactive");
	if (!isekai::tnt::Inside(s, transform->position)) return reject("outside");
	const auto origin = AddFloat3(s.center, {0.f, .08f, 0.f});
	bool blocked = false;
	if (!HasCombatWorldAccess(physicsWorld, s.tnt, enemy, EcsCombatActionId::EnemyShoot, "SplashContact",
		&origin, nullptr, &blocked)) return reject(blocked ? "blocked" : "unavailable");
	return true;
}

void EcsWorld::RecordTntContact(PhysicsWorld* physicsWorld, const EcsGameplayEvent& damage) {
	auto& s = mTntPractice.state;
	const auto& enemies = mTntPractice.enemies;
	if (damage.type != EcsGameplayEvent::Type::CombatDamage || !damage.hasHealthDelta ||
		damage.creationSerial <= mTntPractice.baselineSerial || mNiaFollowup.swordCinematicPending ||
		mNiaFollowup.swordCinematicActive) return;
	const auto response = isekai::tnt::Reaction(s, damage.actor, damage.healthBefore, damage.healthAfter);
	if (response == isekai::tnt::Response::None || !TntPracticeLive() ||
		!CombatScopedGroundBurst::Contains(enemies.data(), enemies.size(), damage.target) ||
		!TntEnemyInMark(physicsWorld, damage.target)) return;
	isekai::tnt::Respond(s, response);
	TraceTntPractice(s, mTraversalPhysicsStep, response == isekai::tnt::Response::Empower ? "empower" : "hasten",
		damage.target, damage.healthBefore, damage.healthAfter);
}

void EcsWorld::TickTntPractice(float dt, PhysicsWorld* physicsWorld) {
	if (!TntPracticeLive()) {
		TraceTntPractice(mTntPractice.state, mTraversalPhysicsStep, "invalidated");
		mTntPractice = {};
		return;
	}
	auto& s = mTntPractice.state;
	if (mNiaFollowup.swordCinematicPending || mNiaFollowup.swordCinematicActive ||
		!isekai::tnt::Advance(s, dt, mTraversalPhysicsStep)) return;

	const auto timing = GetCombatActionDefinition(EcsCombatActionId::EnemyShoot);
	const float damage = mTntPractice.baseDamage * (s.empowered ? 1.5f : 1.f);
	EcsCombatDamageSourceContext source{};
	source.faction = EcsCombatFaction::Player;
	source.actionSerial = s.actionSerial;
	source.creationSerial = s.serial;
	source.impactOrigin = s.center;
	source.hasImpactOrigin = true;
	source.delivery = EcsImpactDelivery::Effect;
	for (EcsEntity enemy : mTntPractice.enemies) {
		if (!TntEnemyInMark(physicsWorld, enemy)) continue;
		const auto* stats = GetCombatStats(enemy);
		const float before = stats->health;
		// Preserve normal protection, armor, hit reactions and death accounting.
		// Only actual health loss contributes, including partial overkill.
		if (ApplyCombatDamage(s.tnt, enemy, EcsCombatActionId::EnemyShoot, damage,
			timing.hitStun * .72f, timing.knockback * .62f, "TntHeartfire", &source) && stats->health < before) {
			++s.hits;
			s.damageDealt += before - stats->health;
		}
		TraceTntPractice(s, mTraversalPhysicsStep, stats->health < before ? "damage" : "protected",
			enemy, before, stats->health);
	}
	TraceTntPractice(s, mTraversalPhysicsStep, "burst");
}
