#pragma once

#include "IsekaiSiegeTestSelection.h"

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleAdmission.h"
#include "IsekaiCastleBowCover.h"
#include "IsekaiCastleWallSupply.h"
#include "IsekaiHighridgeWatchPosts.h"
#include "IsekaiHighridgeCourtyard.h"
#include "IsekaiMistbankDistrict.h"

#include "CharacterShieldDefense.h"
#include "GameplayTestLevel.h"
#include "IsekaiCastleMapLayout.h"
#include "PhysicsWorld.h"
#include "PhysicsOwnerKeys.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace IsekaiCastleBattle {

class BattleRoster;

enum class DeploymentFailure : std::uint8_t {
	None, NotPrepared, QueryUnavailable, SlotUnavailable, SlotDisplaced,
	UnsupportedFeet, ObstructedCapsule, OverlappingRoster, WrongSupportOwner
};

struct DeploymentReceipt {
	bool passed = false;
	std::uint64_t step = 0;
	std::size_t supported = 0;
	std::size_t clear = 0;
	std::size_t failedSlot = kRosterSize;
	std::uint64_t contactOwner = 0;
	DeploymentFailure failure = DeploymentFailure::NotPrepared;

private:
	friend class BattleRoster;
	const BattleRoster* roster = nullptr;
	std::uint64_t measurement = 0;
};

// Only the scene-level battle owner supplies the real player, world, and
// battle clock. This adapter does not move the player, touch saves, or own the
// rest of the map. It leaves the shared combat/PhysicsWorld controllers intact.
class BattleRoster {
public:
	using ActorArray = std::array<EcsEntity, kRosterSize>;
	BattleRoster() = default;
	BattleRoster(const BattleRoster&) = delete;
	BattleRoster& operator=(const BattleRoster&) = delete;

	bool Prepare(EcsWorld& world, Side playerSide, EcsEntity player,RosterPreset preset=RosterPreset::Standard,
		std::vector<EcsEntity>* rejectedRoots=nullptr) {
		const auto* playerStats = world.GetCombatStats(player);
		if (owner_ || !IsSide(playerSide) || !world.GetPlayerTag(player) || !world.GetCharacterMotor(player) ||
			!world.IsCharacterDeployed(player) || !world.GetTransform(player) || !playerStats ||
			!playerStats->alive || !std::isfinite(playerStats->health) || playerStats->health <= 0.f ||
			playerStats->faction != EcsCombatFaction::Player) return false;
		owner_ = &world;
		epoch_ = world.GetWorldLifetimeEpoch();
		transientBaseline_ = world.GetCombatTransientSerial();
		playerSide_ = playerSide;
		preset_=preset;
		slots_ = BuildRoster(playerSide);
		const auto map=IsekaiSiegeTestMaps::Selected();
		const bool useLivery=map==IsekaiSiegeTestMaps::Map::Castle || map==IsekaiSiegeTestMaps::Map::City;
		const auto reject=[&] {
			if (rejectedRoots) for (std::size_t i=0;i<bodies_.size();++i)
				if (bodies_[i].IsValid() && !slots_[i].player) rejectedRoots->push_back(bodies_[i]);
			Close(world);
			return false;
		};
		for (std::size_t i = 0; i < slots_.size(); ++i) {
			if (!IsRosterSlotSelected(slots_[i],preset_)) continue;
			if (slots_[i].player) {
				bodies_[i] = player;
				playerIndex_ = i;
				continue;
			}
			bodies_[i] = SpawnGameplayVoxelActor(world, Describe(slots_[i], playerSide)).root;
			const EcsEntity body = bodies_[i];
			auto* stats = world.GetCombatStats(body);
			const auto* ai = world.GetSimpleEnemyAi(body);
			auto* hurtbox = world.GetHurtbox(body);
			auto* controller = world.GetPhysicsCharacter(body);
			auto* visual = world.GetBattlefieldVoxelVisual(body);
			const bool bow = slots_[i].role == Role::Archer;
			const bool shield = Armored(slots_[i]);
			if (!world.IsCharacterDeployed(body) || !world.GetTransform(body) || !world.GetGrounding(body) ||
				!controller || !controller->enabled || !world.GetCombatActionState(body) || !hurtbox || !hurtbox->enabled ||
				!stats || !stats->alive || !std::isfinite(stats->health) || stats->health <= 0.f ||
				stats->faction != FactionFor(slots_[i].side, playerSide) ||
				!ai || ai->enabled || ai->ranged != bow || (bow && ai->projectileKind != EcsProjectileKind::Arrow) ||
				!visual || !visual->enabled || (bow && (visual->equipmentMask & kBowBit) == 0u) ||
				(shield && (visual->equipmentMask & CharacterShieldDefense::kEquipmentBit) == 0u)) {
				return reject();
			}
			visual->siegeLivery=IsekaiSiegeLivery::ForSlot(slots_[i].side,slots_[i].role==Role::EngineCrew,slots_[i].player,useLivery);
			// No drawing/targeting window during partial staging. These are
			// still full rigid/contact bodies for the native deployment gate.
			hurtbox->enabled = false;
			controller->colliderSupportOnly = true;
			if (bow && slots_[i].side==Side::Defenders && slots_[i].formation==Formation::WallWalk)
				stats->arrows=CombatArrowQuiver(IsekaiCastleMap::kWallArrowCapacity);
		}
		prepared_ = playerIndex_ < kRosterSize;
		return prepared_ ? true : reject();
	}

	DirectX::XMFLOAT3 ExpectedPlayerFeet() const { return playerIndex_ < kRosterSize ? Feet(slots_[playerIndex_]) : DirectX::XMFLOAT3{}; }
	float ExpectedPlayerYaw() const { return Yaw(playerSide_); }
	const ActorArray& Actors() const { return bodies_; }
	const Roster& Slots() const { return slots_; }
	RosterPreset Preset() const { return preset_; }
	std::size_t ExpectedDeploymentTotal() const { return RosterAttackerCount(preset_)+kDefenderCount; }
	std::uint64_t TransientBaseline() const { return transientBaseline_; }
	bool IsPrepared() const { return prepared_; }
	bool IsReleased() const { return released_; }

	RosterFrame Observe(const EcsWorld& world, std::uint64_t step) const {
		RosterFrame frame{};
		frame.step = step;
		if (!prepared_ || !Owns(world)) return frame;
		for (std::size_t i = 0; i < bodies_.size(); ++i) {
			const EcsEntity actor = bodies_[i];
			auto& observation = frame.members[i];
			if (!world.IsAlive(actor)) continue; // Do not look up the slot's replacement generation.
			observation.member = { actor.id, actor.generation };
			if (!world.IsCharacterDeployed(actor)) {
				observation.presence = Presence::Undeployed;
				continue;
			}
			const auto* stats = world.GetCombatStats(actor);
			const auto* pose = world.GetTransform(actor);
			if (!stats || !pose || !Finite(pose->position) || !std::isfinite(stats->health) ||
				stats->faction != FactionFor(slots_[i].side, playerSide_)) continue;
			if (stats->alive && stats->health > 0.f) observation.presence = LivingRosterPresence(pose->position.y,slots_[i].player);
			else if (!stats->alive && stats->health <= 0.f) observation.presence = Presence::Dead;
		}
		return frame;
	}

	// Call after publishing the actual battle scene's colliders. Check every
	// live body, not a sample or its authored spawn coordinate. The expected
	// height is a constraint; the first native hit owns the support proof.
	template <typename OwnsDeck>
	DeploymentReceipt MeasureDeployment(const EcsWorld& world, const PhysicsWorld& physics, std::uint64_t step,
		OwnsDeck ownsDeck) {
		DeploymentReceipt report{};
		report.step = step;
		report.roster = this;
		report.measurement = ++measurement_;
		latestPassed_ = false;
		if (!prepared_ || released_ || !Owns(world)) return report;
		if (!physics.IsQueryAvailable() || step == 0) {
			report.failure = DeploymentFailure::QueryUnavailable;
			return report;
		}
		const auto current = Observe(world, step);
		std::array<DirectX::XMFLOAT3, kRosterSize> measured{};
		std::array<float, kRosterSize> radii{}, heights{};
		std::array<float, kRosterSize> supports{};
		for (std::size_t i = 0; i < bodies_.size(); ++i) {
			if (!IsRosterSlotSelected(slots_[i],preset_)) continue;
			report.failedSlot = i;
			report.contactOwner = 0;
			const EcsEntity body = bodies_[i];
			const auto* observedPose = world.GetTransform(body);
			if (current.members[i].presence != Presence::Alive || !observedPose ||
				!world.TryGetCharacterBodyCapsule(body, radii[i], heights[i])) {
				report.failure = DeploymentFailure::SlotUnavailable;
				return report;
			}
			const auto position = observedPose->position;
			measured[i] = position;
			const auto want = Feet(slots_[i]);
			if (HorizontalDistanceSquared(position, want) > .14f*.14f || std::fabs(position.y - want.y) > .16f) {
				report.failure = DeploymentFailure::SlotDisplaced;
				return report;
			}
			PhysicsRaycastRequest down{};
			down.origin = { position.x, position.y + .20f, position.z };
			down.direction = { 0.f, -1.f, 0.f };
			down.maxDistance = .36f;
			down.filter.ignoreOwnerKey = body.id;
			down.filter.includeTriggers = false;
			down.filter.includeCharacters = false;
			const auto foot = physics.Raycast(down);
			report.contactOwner = foot.ownerKey;
			if (!foot.hit || !foot.ownerKey || foot.role != PhysicsColliderRole::Ground || !Finite(foot.position) ||
				!Finite(foot.normal) || foot.normal.y < .65f || std::fabs(foot.position.y - position.y) > .075f ||
				std::fabs(foot.position.y - want.y) > .075f) {
				report.failure = DeploymentFailure::UnsupportedFeet;
				return report;
			}
			const bool onTerrain = foot.ownerKey == IsekaiCastleMap::kTerrainOwner;
			if (!MatchesDeploymentSurface(slots_[i], onTerrain, !onTerrain && ownsDeck(foot.ownerKey))) {
				report.failure = DeploymentFailure::WrongSupportOwner;
				return report;
			}
			supports[i] = foot.position.y;
			++report.supported;
			PhysicsQueryFilter solid{};
			solid.ignoreOwnerKey = body.id;
			// The fixed-step player capsule publishes the entity+generation key,
			// unlike a plain static proxy. Never let the probe hit its own actor.
			solid.secondaryIgnoreOwnerKey = PhysicsOwnerKeys::CharacterController(body.id,body.generation);
			solid.includeTriggers = false;
			solid.includeCharacters = true;
			const auto clear = physics.SweepCapsule(
				{ position.x, foot.position.y + heights[i]*.5f + .055f, position.z }, radii[i], heights[i],
				{ 0.f, .055f, 0.f }, solid, .035f);
			if (clear.hit || clear.startPenetrating) {
				report.contactOwner = clear.ownerKey;
				report.failure = DeploymentFailure::ObstructedCapsule;
				return report;
			}
			// Some Native backends do not publish passive Character bodies
			// into queries. Do not waive the mutual spawn-footprint check.
			for (std::size_t j = 0; j < i; ++j) {
				if (!IsRosterSlotSelected(slots_[j],preset_)) continue;
				const bool heightOverlap = supports[i] < supports[j] + heights[j] && supports[j] < supports[i] + heights[i];
				const float clearance = radii[i] + radii[j] + .07f;
				if (heightOverlap && HorizontalDistanceSquared(position, measured[j]) < clearance*clearance) {
					report.contactOwner = bodies_[j].id;
					report.failure = DeploymentFailure::OverlappingRoster;
					return report;
				}
			}
			++report.clear;
		}
		report.failedSlot = kRosterSize;
		report.contactOwner = 0;
		report.failure = DeploymentFailure::None;
		report.passed = report.supported == ExpectedDeploymentTotal() && report.clear == ExpectedDeploymentTotal();
		latestPassed_ = report.passed;
		measuredStep_ = step;
		measuredPose_ = measured;
		measuredGround_ = supports;
		return report;
	}

	// The scene calls this in the same native publication pass as Measure.
	bool Release(EcsWorld& world, const DeploymentReceipt& receipt, bool terrainGatePassed) {
		if (!terrainGatePassed || !receipt.passed || receipt.roster != this || receipt.measurement != measurement_ ||
			receipt.step != measuredStep_ || !latestPassed_ || !prepared_ || released_ || !Owns(world)) return false;
		const auto current = Observe(world, receipt.step);
		for (std::size_t i = 0; i < bodies_.size(); ++i) {
			if (!IsRosterSlotSelected(slots_[i],preset_)) continue;
			const EcsEntity actor = bodies_[i];
			const auto* pose = world.GetTransform(actor);
			if (current.members[i].presence != Presence::Alive || !pose ||
				HorizontalDistanceSquared(pose->position, measuredPose_[i]) > .001f*.001f ||
				std::fabs(pose->position.y - measuredPose_[i].y) > .001f) return false;
			if (slots_[i].player) continue;
			const auto* ai = world.GetSimpleEnemyAi(actor);
			const auto* hurtbox = world.GetHurtbox(actor);
			if (!ai || ai->enabled || !hurtbox || hurtbox->enabled || !world.GetGrounding(actor)) return false;
		}
		for (std::size_t i = 0; i < bodies_.size(); ++i) {
			if (!IsRosterSlotSelected(slots_[i],preset_) || slots_[i].player) continue;
			const EcsEntity actor = bodies_[i];
			// Populate the existing support state from our real ray, not from
			// an authored Y. The player Motor keeps its own support state.
			auto* support = world.GetGrounding(actor);
			support->groundY = measuredGround_[i];
			support->verticalVelocity = 0.f;
			support->grounded = support->wasGrounded = true;
			world.GetHurtbox(actor)->enabled = true;
			auto* ai = world.GetSimpleEnemyAi(actor);
			ai->enabled = true;
			ai->localStationSupportOnly = true;
			// Up to three of the authored .30 m stair risers. Larger floor
			// transitions still use the fortress route, not XZ-only combat chase.
			ai->meleeTargetVerticalReachMeters = kMeleeFootDeltaMeters;
			const auto& slot=slots_[i];
			if (slot.side==Side::Defenders) {
				const bool highridgeMobile=IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::Castle &&
					!IsekaiCastleMap::CourtReserveDuty(slot);
				if (IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::City) {
					ai->meleeDefenseTargetLimit=IsekaiCastleMap::CourtMeleeLimit();
					ai->meleeDefenseTargetLimit.floorTarget=IsekaiMistbankDistrict::ContainsDefenseTarget;
				} else if (highridgeMobile)
					ai->meleeDefenseTargetLimit=IsekaiHighridgeCourtyard::DefenseLimit(IsekaiCastleMap::CourtMeleeLimit());
				else if (!ai->ranged)
					ai->meleeDefenseTargetLimit=IsekaiCastleMap::CourtMeleeLimit();
			}
		}
		latestPassed_ = false;
		released_ = true;
		return true;
	}

	void Freeze(EcsWorld& world) const {
		if (!Owns(world)) return;
		for (std::size_t i = 0; i < bodies_.size(); ++i) {
			if (slots_[i].player) continue;
			if (auto* ai = world.GetSimpleEnemyAi(bodies_[i])) {
				ai->enabled = false;
				ai->localStationActive = false;
				ai->explicitWorldTarget = {};
				ai->desiredLocomotionVelocity = ai->locomotionVelocity = {};
			}
		}
	}

	void Close(EcsWorld& world) {
		if (owner_ && owner_ != &world) return;
		if (Owns(world)) {
			Freeze(world);
			std::vector<EcsEntity> owners;
			owners.reserve(kRosterSize);
			// The campaign player survives, but attacks emitted by that
			// same player after this visit's baseline belong to the battle.
			for (auto actor:bodies_) if (actor.IsValid()) owners.push_back(actor);
			if (!owners.empty()) world.CancelCombatTransientsOwnedBy(owners, transientBaseline_);
			for (std::size_t i=0;i<bodies_.size();++i)
				if (!slots_[i].player && world.IsAlive(bodies_[i])) world.DestroyEntityHierarchy(bodies_[i]);
		}
		owner_ = nullptr;
		epoch_ = transientBaseline_ = measuredStep_ = 0;
		playerIndex_ = kRosterSize;
		bodies_ = {};
		slots_ = {};
		preset_=RosterPreset::Standard;
		prepared_ = released_ = latestPassed_ = false;
	}

private:
	static constexpr std::uint32_t kSwordBit = 0x1u, kBowBit = 0x4u;
	static bool Armored(const Slot& slot) {
		return slot.role == Role::WallGuard || slot.role == Role::Reserve ||
			(slot.role == Role::Assault && slot.formationIndex < 12);
	}
	static EcsCombatFaction FactionFor(Side side, Side playerSide) {
		return side == playerSide ? EcsCombatFaction::Player : EcsCombatFaction::Enemy;
	}
	static float Yaw(Side side) { return side == Side::Attackers ? 0.f : DirectX::XM_PI; }
	static DirectX::XMFLOAT3 Feet(const Slot& slot) {
		const auto p = IsekaiCastleMap::ToWorld(IsekaiHighridgeWatchPosts::DeploymentFeet(IsekaiSiegeTestMaps::Selected(),slot));
		return { p.x, p.y, p.z };
	}
	static bool Finite(const DirectX::XMFLOAT3& p) {
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
	}
	static float HorizontalDistanceSquared(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		const float x = a.x-b.x, z = a.z-b.z;
		return x*x + z*z;
	}
	bool Owns(const EcsWorld& world) const { return owner_ == &world && epoch_ == world.GetWorldLifetimeEpoch(); }

	static GameplayVoxelActorDesc Describe(const Slot& slot, Side playerSide) {
		GameplayVoxelActorDesc desc{};
		const bool bow = slot.role == Role::Archer;
		const bool shield = Armored(slot);
		const bool wallBow = bow && slot.formation == Formation::WallWalk;
		desc.name = (slot.side == Side::Attackers ? "Cloudbreak.Attacker." : "Cloudbreak.Defender.") +
			std::to_string(static_cast<unsigned>(slot.sideIndex) + 1);
		desc.label = bow ? "Castle archer" : slot.role == Role::EngineCrew ? "Castle crew" : "Castle infantry";
		desc.role = bow ? GameplayVoxelActorRole::Adventurer : GameplayVoxelActorRole::Guard;
		desc.species = EcsVoxelSpecies::Human;
		desc.profession = bow ? EcsVoxelProfession::Ranger : EcsVoxelProfession::Guard;
		desc.position = Feet(slot);
		desc.yaw = Yaw(slot.side);
		if (const auto post=IsekaiHighridgeWatchPosts::Assigned(IsekaiSiegeTestMaps::Selected(),slot)) desc.yaw=post->FacingYaw();
		// The legacy enemy bit discards Grounding/PhysicsCharacter. Both sides
		// need the real shared humanoid controller despite different factions.
		desc.combatant = true;
		desc.combatFaction = FactionFor(slot.side, playerSide);
		desc.battlefieldUnifiedVisual = true;
		desc.enemyAiEnabled = false;
		// Neither planar Legion bonuses nor body-contact bypass solve roof
		// movement. The castle route owner may later assign coherent routes.
		desc.formationCrowdBody = false;
		desc.equipmentMaskOverride = bow ? kBowBit : kSwordBit | (shield ? CharacterShieldDefense::kEquipmentBit : 0u);
		desc.enemyMaxHealth = bow ? 52.f : shield ? 78.f : 64.f;
		desc.enemyAggroRadius = 63.f;
		desc.enemyLeashRadius = 90.f;
		desc.enemyMoveSpeed = wallBow ? 1.25f : (bow ? 1.75f : 2.05f);
		desc.enemyTargetRefreshInterval = .26f + (slot.sideIndex%4)*.025f;
		desc.enemyGroundProbeInterval = .15f;
		desc.enemyInitialCooldown = .25f + (slot.sideIndex%11)*.079f;
		desc.enemyAttackRange = bow ? (wallBow ? 39.f : IsekaiCastleMap::kAssaultBowRange) : 1.55f;
		desc.enemyPreferredDistance = bow ? 9.f : 1.15f;
		desc.enemyAttackCooldown = bow ? 2.65f : 1.85f;
		desc.enemyAllowSweepAttack = desc.enemyAllowPunchAttack = desc.enemyAllowJumpAttack = 0;
		desc.enemyRanged = bow ? 1 : 0;
		if (bow) {
			desc.enemyProjectileKind = EcsProjectileKind::Arrow;
			desc.enemyProjectileSpeed = 24.f;
			desc.enemyProjectileDamage = 10.f;
			desc.enemyProjectileLifetime = 2.3f;
			desc.enemyProjectileLaunchHeight = 1.38f;
			desc.enemyProjectileLaunchForward = .42f;
		}
		return desc;
	}

	EcsWorld* owner_ = nullptr;
	std::uint64_t epoch_ = 0, transientBaseline_ = 0;
	std::uint64_t measuredStep_ = 0, measurement_ = 0;
	Side playerSide_ = Side::Attackers;
	RosterPreset preset_=RosterPreset::Standard;
	std::size_t playerIndex_ = kRosterSize;
	Roster slots_{};
	ActorArray bodies_{};
	std::array<DirectX::XMFLOAT3, kRosterSize> measuredPose_{};
	std::array<float, kRosterSize> measuredGround_{};
	bool prepared_ = false, released_ = false, latestPassed_ = false;
};

} // namespace IsekaiCastleBattle
