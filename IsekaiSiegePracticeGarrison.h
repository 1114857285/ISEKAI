#pragma once

#include "GameplayTestLevel.h"
#include "IsekaiSiegePractice.h"
#include "PhysicsWorld.h"

#include <array>
#include <cstdio>

namespace IsekaiSiegePractice {

// One bounded roster on the same already authored floor. The actors use
// existing action/contact rules, never a route through either opening.
class Garrison {
public:
	const std::array<EcsEntity, 4>& Actors() const { return actors_; }

	bool Start(EcsWorld& world, const DirectX::XMFLOAT3& center, CourtRoster roster = CourtRoster::Sentries,
		TrialRoster style = TrialRoster::Melee, unsigned count = 2) {
		const bool raiders = roster != CourtRoster::Sentries;
		if (count != 2 && !(raiders && count == kRaiderSites.size())) return false;
		static constexpr std::array<const char*, 2> names{
			"SiegePractice.CourtSentry.Left", "SiegePractice.CourtSentry.Right" };
		static constexpr std::array<const char*, 4> raidNames{
			"SiegePractice.Raider.Left", "SiegePractice.Raider.Right",
			"SiegePractice.Raider.RearLeft", "SiegePractice.Raider.RearRight" };
		center_ = center;
		roster_ = roster;
		style_ = style;
		for (std::size_t i = 0; i < count; ++i) {
			const bool bow = UsesDrillArcher(style, roster, i);
			GameplayVoxelActorDesc guard{};
			guard.name = raiders ? raidNames[i] : names[i];
			guard.label = raiders ? "Court Raider" : "Court Sentry";
			guard.role = raiders ? GameplayVoxelActorRole::Bandit : GameplayVoxelActorRole::Guard;
			guard.species = EcsVoxelSpecies::Human;
			guard.profession = EcsVoxelProfession::Guard;
			const auto home = raiders ? kRaiderSites[i] : kSentrySites[i];
			guard.position = { center.x + home.x, center.y, center.z + home.z };
			guard.yaw = raiders ? 0.0f : i == 0 ? 2.90f : 3.38f;
			// The legacy enemy flag skips the local-scene grounding capsule.
			// Explicit combatant faction keeps the calibrated humanoid body.
			guard.combatant = true;
			guard.combatFaction = EcsCombatFaction::Enemy;
			guard.battlefieldUnifiedVisual = true;
			guard.enemyAiEnabled = true;
			guard.enemyMaxHealth = i % 2 == 0 ? 44.0f : 37.0f;
			guard.enemyAggroRadius = kCourtAcquireRadius;
			guard.enemyAttackRange = 1.62f;
			guard.enemyPreferredDistance = 1.20f;
			guard.enemyLeashRadius = kCourtAcquireRadius;
			guard.enemyMoveSpeed = raiders ? 1.60f : 1.35f;
			guard.enemyAttackCooldown = 2.45f;
			guard.enemyInitialCooldown = .45f + .40f * static_cast<float>(i);
			guard.enemyAllowSweepAttack = guard.enemyAllowPunchAttack = guard.enemyAllowJumpAttack = guard.enemyRanged = 0;
			constexpr uint32_t bowEquipment = 0x4u; // Ordinary Ranger bow in GameplayTestLevel.
			const bool shieldInfantry = style == TrialRoster::Mixed && i == (raiders ? 2u : 0u);
			if (shieldInfantry) {
				guard.label = raiders ? "Raider Shield Infantry" : "Court Shield Infantry";
				guard.equipmentMaskOverride = 0x1u | CharacterShieldDefense::kEquipmentBit;
			}
			if (bow) {
				guard.label = raiders ? "Raider Archer" : "Court Archer";
				guard.role = GameplayVoxelActorRole::Adventurer;
				guard.profession = EcsVoxelProfession::Ranger;
				guard.equipmentMaskOverride = bowEquipment;
				guard.enemyRanged = 1;
				guard.enemyAttackRange = kDrillBowMaxRange;
				guard.enemyPreferredDistance = 3.10f;
				guard.enemyProjectileKind = EcsProjectileKind::Arrow;
				guard.enemyProjectileSpeed = 16.0f;
				guard.enemyProjectileDamage = 10.0f;
				guard.enemyProjectileLaunchHeight = 1.35f;
				guard.enemyProjectileLaunchForward = .45f;
				guard.enemyAttackCooldown = 3.1f;
				guard.enemyInitialCooldown = 1.3f;
			}
			actors_[i] = SpawnGameplayVoxelActor(world, guard).root;
			auto* ai = world.GetSimpleEnemyAi(actors_[i]);
			auto* vitals = world.GetCombatStats(actors_[i]);
			const auto* visual = world.GetBattlefieldVoxelVisual(actors_[i]);
			if (!ai || !vitals || vitals->faction != EcsCombatFaction::Enemy || !world.GetGrounding(actors_[i]) ||
				!world.GetPhysicsCharacter(actors_[i]) || !world.GetHurtbox(actors_[i]) ||
				(bow && (!ai->ranged || !visual || visual->equipmentMask != bowEquipment ||
					ai->projectileKind != EcsProjectileKind::Arrow || !world.GetCombatActionState(actors_[i]))) ||
				(shieldInfantry && (!visual || !(visual->equipmentMask & CharacterShieldDefense::kEquipmentBit)))) {
				for (auto actor : actors_) if (world.IsAlive(actor)) world.DestroyEntityHierarchy(actor);
				actors_ = {};
				count_ = 0;
				return false;
			}
			ai->enabled = false;
			if (bow) vitals->arrows = CombatArrowQuiver(kMixedArcherArrows);
			ai->aiProfile = 0;
			ai->repositionChance = 0.0f;
			ai->backoffSpeed = ai->strafeSpeed = 0.0f;
		}
		count_ = count;
		return true;
	}

	void Update(EcsWorld& world, const DirectX::XMFLOAT3& player, bool engagementAllowed,
		bool active, Route opening = Route::None) {
		const bool sentries = roster_ == CourtRoster::Sentries;
		const CourtSite target{ player.x - center_.x, player.z - center_.z };
		for (std::size_t i = 0; i < count_; ++i) {
			const auto actor = actors_[i];
			auto* ai = world.GetSimpleEnemyAi(actor);
			if (!ai) continue;
			ai->localStationActive = false;
			const auto* pose = world.GetTransform(actor);
			const auto* action = world.GetCombatActionState(actor);
			const bool committed = action && action->current != EcsCombatActionId::None;
			if (!active || !pose || !Alive(world, actor)) {
				ai->enabled = false;
				continue;
			}
			const bool bowSlot = UsesDrillArcher(style_, roster_, i);
			CourtSite home = sentries ? kSentrySites[i] : kRaiderSites[i];
			if (sentries && i == 1 && opening != Route::None)
				home = bowSlot ? DrillBowPost(opening) : DrillInterceptPost(opening);
			const CourtSite here{ pose->position.x - center_.x, pose->position.z - center_.z };
			const float y = pose->position.y - center_.y;
			auto intent = ChooseCourtIntent(roster_, here, y, home, target, player.y - center_.y, engagementAllowed);
			ai->moveSpeed = sentries ? 1.35f : 1.60f;
			if (bowSlot && ai->ranged) {
				const auto* vitals = world.GetCombatStats(actor);
				const bool hasArrow = vitals && vitals->arrows.HasArrow();
				const float distanceSq = CourtDistanceSquared(here, target);
				const bool pressed = intent.order == CourtOrder::Combat &&
					distanceSq < kDrillBowMinRange * kDrillBowMinRange;
				if (DrillArcherCanDrawSword(CourtActorCanReturn(here.x, y, here.z),
					ai->ranged, action && !committed, hasArrow, pressed)) {
					if (auto* visual = world.GetBattlefieldVoxelVisual(actor); visual && visual->enabled) {
						visual->equipmentMask = 0x1u;
						visual->combatStance = EcsVoxelCombatStance::SwordSidearm;
						ai->ranged = false;
						ai->attackRange = 1.62f;
						ai->preferredDistance = 1.20f;
						ai->attackCooldown = 2.45f;
						std::printf("[SiegePractice] archer_sidearm=%u:%u reason=%s\n",
							actor.id, actor.generation, hasArrow ? "pressed" : "empty");
					}
				}
				if (sentries && ai->ranged && intent.order == CourtOrder::Combat) {
					const auto& velocity = ai->locomotionVelocity;
					const auto* grounding = world.GetGrounding(actor);
					const auto duty = ChooseDrillBowDuty(true, true, grounding && grounding->grounded && hasArrow,
						CourtDistanceSquared(here, home), velocity.x * velocity.x + velocity.z * velocity.z, distanceSq);
					if (duty == DrillBowDuty::Shoot) ai->moveSpeed = 0.0f; // Hold a valid shot, not an unreachable melee stance.
					else intent = { CourtOrder::Station, home };
				}
			}
			ai->SetLocalStationTarget({ center_.x + intent.station.x, center_.y, center_.z + intent.station.z });
			ai->localStationActive = intent.order == CourtOrder::Station;
			// Native attacks and hit reactions finish through a change of orders.
			ai->enabled = intent.order != CourtOrder::Inactive || committed;
		}
	}

	bool ResponderAlive(const EcsWorld& world) const {
		return roster_ == CourtRoster::Sentries && count_ > 1 && Alive(world, actors_[1]);
	}
	bool ArcherAlive(const EcsWorld& world) const {
		const unsigned slot = roster_ == CourtRoster::Sentries ? 1u : 3u;
		if (slot >= count_ || !UsesDrillArcher(style_, roster_, slot)) return false;
		const auto* ai = world.GetSimpleEnemyAi(actors_[slot]);
		return Alive(world, actors_[slot]) && ai && ai->ranged;
	}

	struct RosterStatus { bool valid; unsigned remaining; };
	RosterStatus ReadRoster(const EcsWorld& world) const {
		RosterStatus result{ count_ != 0, 0 };
		for (std::size_t i = 0; i < count_; ++i) {
			const auto actor = actors_[i];
			const auto* stats = world.GetCombatStats(actor);
			if (!world.IsAlive(actor) || !stats || stats->faction != EcsCombatFaction::Enemy ||
				!std::isfinite(stats->health) || stats->alive != (stats->health > 0.0f) ||
				(stats->alive && !world.IsCharacterDeployed(actor))) {
				return { false, 0 };
			}
			if (stats->alive) ++result.remaining;
		}
		return result;
	}

private:
	static bool Alive(const EcsWorld& world, EcsEntity sentry) {
		const auto* stats = world.GetCombatStats(sentry);
		return stats && stats->alive && stats->health > 0.0f &&
			stats->faction == EcsCombatFaction::Enemy && world.IsCharacterDeployed(sentry);
	}
	std::array<EcsEntity, 4> actors_{};
	unsigned count_ = 0;
	DirectX::XMFLOAT3 center_{};
	CourtRoster roster_ = CourtRoster::Sentries;
	TrialRoster style_ = TrialRoster::Melee;
};
}
