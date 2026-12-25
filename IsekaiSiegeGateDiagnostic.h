#pragma once

#include "EcsWorld.h"
#include "RenderScene.h"
#include "GameplayTestLevel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// Authored, no-save combat fixture. It measures local contact and clearance,
// not a route, Actor authorization, occupation, or campaign state.
namespace IsekaiSiegeGateDiagnostic {
inline constexpr std::array<const char*, 6> kAssets{
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/gate_leaf_left.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/gate_leaf_right.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/gate_frame_river.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/ram_carriage.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/ram_plunger.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/approach_blocker.glb" };

class Fixture {
public:
	bool Start(EcsWorld& world, EcsEntity player, const DirectX::XMFLOAT3& center,
		const std::array<RenderAssetHandle, 6>& models, bool obstructed, bool guarded = false,
		EcsEntity commonFloor = {}) {
		const auto* shape = world.GetGrounding(player);
		if (active_ || !world.IsAlive(player) || !shape || !std::isfinite(shape->height) ||
			!std::isfinite(shape->radius) || !std::isfinite(shape->skinWidth) ||
			shape->radius <= 0 || shape->height < shape->radius * 2 || shape->skinWidth <= 0) return false;
		for (auto model : models) if (!model.IsValid()) return false;
		center_ = center;
		models_ = models;
		obstructed_ = obstructed;
		player_ = player;
		radius_ = shape->radius;
		height_ = shape->height;
		skin_ = shape->skinWidth;
		// Actor creation can grow the grounding pool; don't retain a pointer
		// into it while spawning the defender.
		sharedFloor_ = commonFloor.IsValid();
		if (sharedFloor_ && !world.IsAlive(commonFloor)) return false;
		if (guarded && !SpawnGuard(world)) return false;
		floor_ = sharedFloor_ ? commonFloor :
			Box(world, "Floor", At(0, -.12f, 0), { 6, .12f, 7 }, PhysicsColliderRole::Ground);
		gate_ = Box(world, "Gate", At(0, 1.47f, 0), { kHalfWidth, 1.47f, kLeafDepth });
		for (unsigned i = 0; i < leaves_.size(); ++i) {
			const float side = Side(i);
			leaves_[i] = Box(world, i ? "RightLeaf" : "LeftLeaf",
				At(side * kHalfWidth, 0, 0), { .90f, 1.47f, kLeafDepth });
			auto* leaf = world.GetCollider(leaves_[i]);
			leaf->enabled = false;
			leaf->center = { -side * .90f, 1.47f, 0 };
			cheeks_[i] = Box(world, i ? "EastJamb" : "WestJamb",
				At(side * 2.495f, 2.12f, 0), { .695f, 2.12f, .67f });
		}
		// Conservative strips follow the cut-stone arch, not the arithmetic
		// bounding box of the lintel that would invisibly fill the doorway.
		for (unsigned i = 0; i < lintel_.size(); ++i) {
			const float strip = 2 * kHalfWidth / static_cast<float>(lintel_.size());
			const float x = -kHalfWidth + (static_cast<float>(i) + .5f) * strip;
			const float radialEdge = (std::fabs(x) + strip * .5f) / kHalfWidth;
			const float y = 2.415f + .525f * std::sqrt((std::max)(0.0f, 1 - radialEdge * radialEdge));
			lintel_[i] = Box(world, "Arch", At(x, (4.24f + y) * .5f, 0),
				{ strip * .5f, (4.24f - y) * .5f, .57f });
		}
		if (obstructed_)
			blocker_ = Box(world, "TimberBrace", At(kRamX, .74f, kBlockerZ), { .225f, .74f, .23f });
		EcsDoorComponent door = {};
		door.debugLabel = "River Gate";
		door.openOffset = {}; // the normal door clock moves hinges, not its root
		door.speed = 2.4f;
		door.closedPosition = At(0, 1.47f, 0);
		door.initialized = true;
		world.AddDoor(gate_, door);
		EcsDamageableWorldComponent target = {};
		target.faction = EcsCombatFaction::Enemy;
		target.maxDurability = target.durability = kDurability;
		target.siegeRound = kRound;
		target.siegeBarrier = IsekaiSiege::BarrierKind::Gate;
		target.openDoorOnDestroyed = true;
		world.AddDamageableWorld(gate_, target);
		EcsHurtboxComponent hurt = {};
		hurt.halfExtents = { kHalfWidth, 1.47f, kLeafDepth };
		world.AddHurtbox(gate_, hurt);
		ram_ = world.CreateEntity("SiegeGateDiagnostic.Ram");
		EcsTransformComponent station = {};
		station.position = At(kRamX, 0, kRamZ);
		world.AddTransform(ram_, station);
		EcsSiegeEngineComponent profile = {};
		profile.round = kRound;
		profile.operatorEntity = player;
		profile.impactPower = 16;
		profile.operatorReachMeters = 3.0f;
		profile.maxContactDistanceMeters = 1.10f;
		profile.localContactOrigin = { 0, kTipY, kTipZ - kPullback };
		profile.target = gate_;
		profile.targetLocalContact = { kRamX, kTipY - 1.47f, .018f };
		profile.windupSeconds = .82f;
		profile.recoverySeconds = 1.05f;
		profile.tool = IsekaiSiege::SiegeTool::ResonanceEngine;
		const bool wrongToolAccepted = world.RegisterSiegeEngine(ram_, profile);
		profile.tool = IsekaiSiege::SiegeTool::Ram;
		if (wrongToolAccepted || !world.RegisterSiegeEngine(ram_, profile)) {
			for (auto entity : lintel_) world.DestroyEntity(entity);
			for (auto entity : { ram_, gate_, leaves_[0], leaves_[1], cheeks_[0], cheeks_[1], blocker_ })
				if (world.IsAlive(entity)) world.DestroyEntity(entity);
			if (!sharedFloor_ && world.IsAlive(floor_)) world.DestroyEntity(floor_);
			if (world.IsAlive(guard_)) world.DestroyEntityHierarchy(guard_);
			return false;
		}
		EcsInteractableComponent interactable = {};
		interactable.kind = EcsInteractableKind::OperateSiegeEngine;
		interactable.range = profile.operatorReachMeters;
		interactable.debugLabel = "Battering Ram";
		world.AddInteractable(ram_, interactable);
		active_ = true;
		return true;
	}

	bool Ready() const { return started_; }
	bool Failed() const { return failed_; }
	bool OpeningPublished() const { return published_; }
	EcsEntity Gate() const { return gate_; }
	EcsEntity Station() const { return ram_; }
	EcsEntity StationGuard() const { return guard_; }
	bool BraceContact() const { return braceContact_; }
	void CloseStation(EcsWorld& world) {
		if (auto* input = world.GetInteractable(ram_)) input->enabled = false;
		if (auto* ai = world.GetSimpleEnemyAi(guard_)) ai->enabled = false;
	}

	bool PreparePhysics(EcsWorld& world) {
		if (!active_ || failed_) return false;
		const auto* door = world.GetDoor(gate_);
		if (!door || door->progress == appliedProgress_) return false;
		PoseLeaves(world, door->progress);
		return true;
	}

	// Returns true only if the caller must republish a rollback.
	bool ObservePhysics(EcsWorld& world, const PhysicsWorld& physics) {
		if (!active_ || failed_ || !physics.IsQueryAvailable()) return false;
		if (!started_) {
			if (!Snapshot(physics, false)) { Fail("initial_gate_does_not_block_or_support"); return false; }
			started_ = true;
			std::printf("[SiegeGate] stage=closed_ready gate=%u:%u blocker=%u wrong_resonance_rejected=1 capsule_blocked=6/6\n",
				gate_.id, gate_.generation, blocker_.id);
			if (guard_.IsValid()) std::printf("[SiegeGate] stage=guard_ready actor=%u:%u operator=%u:%u\n",
				guard_.id, guard_.generation, player_.id, player_.generation);
			std::fflush(stdout);
		}
		if (appliedProgress_ >= 1.0f && !published_) {
			if (!Snapshot(physics, true)) {
				PoseLeaves(world, 0);
				Fail("open_clearance_or_leaf_collision_failed_rolled_back");
				return true;
			}
			published_ = true;
			std::printf("[SiegeGate] stage=open_published centre_both_directions=clear jambs=blocked leaves=solid floor=present capsule_clear=6/6\n");
			std::fflush(stdout);
		}
		return false;
	}

	void Tick(EcsWorld& world, PhysicsWorld& physics, float dt) {
		if (!started_ || failed_ || !physics.IsQueryAvailable()) return;
		const auto before = world.ObserveSiegeEngine(ram_);
		const auto result = world.AdvanceSiegeEngineUse(physics, ram_, dt);
		const auto after = world.ObserveSiegeEngine(ram_);
		if (!before || !after) return;
		if (before->phase == IsekaiSiege::EnginePhase::Charging && !wasCharging_) {
			if (guard_.IsValid() && !guardActivated_) {
				if (auto* ai = world.GetSimpleEnemyAi(guard_)) {
					// Counter the first exposed windup through the ordinary
					// NPC action system. It retains its own recovery and cooldown.
					const auto recent = world.GetRecentGameplayEvents(1);
					guardEventCursor_ = recent.empty() ? 0 : recent.back().sequence;
					ai->enabled = true;
					guardActivated_ = true;
				}
			}
			std::printf("[SiegeGate] stage=windup\n");
			std::fflush(stdout);
		}
		wasCharging_ = after->phase == IsekaiSiege::EnginePhase::Charging;
		const float restore = 1.80f * dt;
		plungerOffset_ = wasCharging_ ? -kPullback * after->charge
			: plungerOffset_ + std::clamp(-plungerOffset_, -restore, restore);
		if (result && result->hasContact) {
			// Put the visual nose at the actual first hit, also on a blocked shot.
			plungerOffset_ = result->contactPoint.z - At(kRamX, kTipY, kRamZ + kTipZ).z;
		}
		if (result && result->status == EcsSiegeImpactStatus::Interrupted) {
			const auto* health = world.GetDamageableWorld(gate_);
			const auto* door = world.GetDoor(gate_);
			uint64_t damageSequence = 0;
			uint32_t enemyAction = 0;
			float hpBefore = 0, hpAfter = 0;
			if (guardActivated_ && after->interruptedByHit) {
				for (const auto& event : world.GetGameplayEventsAfter(guardEventCursor_, 256)) {
					if (event.type != EcsGameplayEvent::Type::CombatDamage || !event.hasHealthDelta ||
						event.actor.id != guard_.id || event.actor.generation != guard_.generation ||
						event.target.id != player_.id || event.target.generation != player_.generation ||
						!event.actionSerial || event.healthAfter >= event.healthBefore) continue;
					damageSequence = event.sequence;
					enemyAction = event.actionSerial;
					hpBefore = event.healthBefore;
					hpAfter = event.healthAfter;
				}
			}
			if (!health || !door || door->open || !Snapshot(physics, false)) {
				Fail("interrupted_stroke_changed_closed_gate");
				return;
			}
			std::printf("[SiegeGate] stage=interrupted stroke=%u hit=%u guard=%u hit_event=%llu action=%u hp=%.2f->%.2f gate_remaining=%.2f open_progress=%.3f\n",
				result->strokeSerial, after->interruptedByHit ? 1u : 0u, guard_.id,
				static_cast<unsigned long long>(damageSequence), enemyAction, hpBefore, hpAfter,
				health->durability, door->progress);
			std::fflush(stdout);
		} else if (result) {
			braceContact_ = braceContact_ || (blocker_.IsValid() && result->status == EcsSiegeImpactStatus::Obstructed &&
				result->hasContact && result->blockerOwnerKey == blocker_.id);
			const auto* health = world.GetDamageableWorld(gate_);
			const auto* door = world.GetDoor(gate_);
			std::printf("[SiegeGate] stage=impact stroke=%u status=%u damage=%.2f remaining=%.2f gate=%u blocker=%llu contact=%u open_progress=%.3f\n",
				result->strokeSerial, static_cast<unsigned>(result->status), result->damage,
				health ? health->durability : -1.0f, gate_.id, static_cast<unsigned long long>(result->blockerOwnerKey),
				result->hasContact ? 1u : 0u, door ? door->progress : -1.0f);
			std::fflush(stdout);
		}
		if (before->phase == IsekaiSiege::EnginePhase::Recovering && after->phase == IsekaiSiege::EnginePhase::Ready) {
			const auto* door = world.GetDoor(gate_);
			if (door && !door->open && !Snapshot(physics, false)) { Fail("closed_gate_changed_without_destruction"); return; }
			std::printf("[SiegeGate] stage=engine_ready\n");
			std::fflush(stdout);
		}
	}

	void Submit(const EcsWorld& world, RenderScene& render) const {
		if (!active_) return;
		const auto put = [&](size_t i, const DirectX::XMFLOAT3& at, float yaw, const char* name) {
			GltfRenderInstanceDesc d = {};
			d.asset = models_[i];
			d.instanceKey = 0x5349454747415400ULL + i;
			d.overrideAnimationTime = true;
			DirectX::XMStoreFloat4x4(&d.worldTransform, DirectX::XMMatrixRotationY(yaw) *
				DirectX::XMMatrixTranslation(at.x, at.y, at.z));
			render.SubmitGltfPreview(d, name);
		};
		for (unsigned i = 0; i < leaves_.size(); ++i)
			if (const auto* pose = world.GetTransform(leaves_[i]))
				put(i, pose->position, pose->rotationEulerRadians.y, "SiegeGateDiagnostic.HingedLeaf");
		put(2, center_, 0, "SiegeGateDiagnostic.StoneFrame");
		put(3, At(kRamX, 0, kRamZ), 0, "SiegeGateDiagnostic.Carriage");
		put(4, At(kRamX, 0, kRamZ + plungerOffset_), 0, "SiegeGateDiagnostic.Plunger");
		if (obstructed_) put(5, At(kRamX, 0, kBlockerZ), 0, "SiegeGateDiagnostic.TimberBraceVisual");
		if (sharedFloor_) return;
		PrimitiveRenderDesc slab = {};
		slab.kind = PrimitiveMeshKind::Cube;
		slab.baseColor = { .28f, .26f, .22f, 1.0f };
		slab.size = { 12, .24f, 14 };
		DirectX::XMFLOAT4X4 ground;
		DirectX::XMStoreFloat4x4(&ground, DirectX::XMMatrixScaling(12,.24f,14) *
			DirectX::XMMatrixTranslation(center_.x,center_.y-.12f,center_.z));
		render.SubmitPrimitiveMesh(ground, slab, "SiegeGateDiagnostic.FloorVisual");
	}

private:
	static constexpr float kHalfWidth = 1.80f, kLeafDepth = .18f;
	static constexpr float kRamX = 1.12f, kRamZ = -2.18f, kBlockerZ = -.39f;
	static constexpr float kTipY = 1.05f, kTipZ = 1.48f, kPullback = .24f, kDurability = 26.0f;
	static constexpr uint64_t kRound = 1; // unique to the disposable process
	static constexpr float Side(unsigned i) { return i ? 1.0f : -1.0f; }
	DirectX::XMFLOAT3 At(float x, float y, float z) const { return { center_.x+x, center_.y+y, center_.z+z }; }

	bool SpawnGuard(EcsWorld& world) {
		GameplayVoxelActorDesc guard = {};
		guard.name = "SiegeGateDiagnostic.Defender";
		guard.label = "Gate Defender";
		guard.role = GameplayVoxelActorRole::Guard;
		guard.species = EcsVoxelSpecies::Human;
		guard.profession = EcsVoxelProfession::Guard;
		guard.position = sharedFloor_ ? At(kRamX - .80f, 0, -2.98f) : At(-1.12f, 0, -3.10f);
		guard.yaw = 2.25f;
		guard.enemy = guard.enemyAiEnabled = guard.battlefieldUnifiedVisual = true;
		guard.enemyAggroRadius = 4.0f;
		guard.enemyAttackRange = 1.60f;
		guard.enemyPreferredDistance = 1.42f;
		guard.enemyLeashRadius = 4.0f;
		guard.enemyAttackCooldown = 10.0f; // exposes a bounded recovery window in this one fixture
		guard_ = SpawnGameplayVoxelActor(world, guard).root;
		auto* ai = world.GetSimpleEnemyAi(guard_);
		if (!ai) {
			if (world.IsAlive(guard_)) world.DestroyEntityHierarchy(guard_);
			return false;
		}
		ai->enabled = false;
		ai->ranged = ai->allowSweepAttack = ai->allowPunchAttack = ai->allowJumpAttack = false;
		ai->aiProfile = 0;
		ai->moveSpeed = ai->backoffSpeed = ai->strafeSpeed = ai->repositionChance = 0.0f;
		return true;
	}
	static EcsEntity Box(EcsWorld& world, const char* name, const DirectX::XMFLOAT3& at,
		const DirectX::XMFLOAT3& half, PhysicsColliderRole role = PhysicsColliderRole::Wall) {
		const auto qualified = std::string("SiegeGateDiagnostic.") + name;
		const auto e = world.CreateEntity(qualified.c_str());
		EcsTransformComponent t = {};
		t.position = at;
		world.AddTransform(e, t);
		EcsColliderComponent c = {};
		c.shape = EcsColliderShape::Box;
		c.role = role;
		c.halfExtents = half;
		world.AddCollider(e, c);
		return e;
	}
	void Fail(const char* reason) {
		failed_ = true;
		std::printf("[SiegeGate] stage=failed reason=%s\n", reason);
		std::fflush(stdout);
	}
	void PoseLeaves(EcsWorld& world, float progress) {
		appliedProgress_ = progress;
		const float swing = progress * progress * (3 - 2 * progress);
		if (auto* center = world.GetCollider(gate_)) center->enabled = progress <= 0;
		for (unsigned i = 0; i < leaves_.size(); ++i) {
			if (auto* t = world.GetTransform(leaves_[i])) {
				t->rotationEulerRadians.y = Side(i) * DirectX::XM_PIDIV2 * swing;
				world.MarkTransformDirty(leaves_[i]);
			}
			if (auto* c = world.GetCollider(leaves_[i])) c->enabled = progress > 0;
		}
	}
	bool Snapshot(const PhysicsWorld& physics, bool open) const {
		const auto ray = [&](float x, float y, float z, const DirectX::XMFLOAT3& direction, float range) {
			PhysicsRaycastRequest request = {};
			request.origin = At(x,y,z);
			request.direction = direction;
			request.maxDistance = range;
			request.filter.includeCharacters = false;
			request.filter.includeTriggers = false;
			return physics.Raycast(request);
		};
		for (float d : { -1.0f, 1.0f }) {
			const auto hit = ray(0, kTipY, -d * 1.6f, {0,0,d}, 3.2f);
			if (open ? hit.hit : !hit.hit || hit.ownerKey != gate_.id) return false;
		}
		PhysicsQueryFilter filter = {};
		filter.includeCharacters = false;
		filter.includeTriggers = false;
		for (float x : { -.95f, 0.0f, obstructed_ ? -.45f : .95f }) for (float d : { -1.0f, 1.0f }) {
			const auto hit = physics.SweepCapsule(At(x, height_*.5f + skin_*2, -d*1.55f),
				radius_,height_, {0,0,d*3.1f}, filter, skin_);
			if (hit.startPenetrating || (open ? hit.hit : !hit.hit || hit.ownerKey != gate_.id)) return false;
		}
		for (float z : { -1.35f, 0.0f, 1.35f }) {
			if (!open && z == 0) continue;
			const auto hit = ray(0,.65f,z,{0,-1,0},1.0f);
			if (!hit.hit || hit.ownerKey != floor_.id || std::fabs(hit.position.y - center_.y) > .015f) return false;
		}
		for (unsigned i = 0; i < leaves_.size(); ++i) {
			const float side = Side(i);
			if (ray(side*2.7f,kTipY,-1.55f,{0,0,1},3.1f).ownerKey != cheeks_[i].id) return false;
			if (open && ray(side*1.1f,kTipY,1.05f,{side,0,0},.85f).ownerKey != leaves_[i].id) return false;
		}
		return true;
	}
	DirectX::XMFLOAT3 center_ = {};
	EcsEntity floor_, gate_, ram_, blocker_, player_, guard_;
	std::array<EcsEntity, 2> leaves_{}, cheeks_{};
	std::array<EcsEntity, 9> lintel_{};
	std::array<RenderAssetHandle, 6> models_{};
	float radius_ = 0, height_ = 0, skin_ = 0, appliedProgress_ = 0, plungerOffset_ = 0;
	bool active_ = false, started_ = false, published_ = false, failed_ = false, obstructed_ = false, wasCharging_ = false;
	bool braceContact_ = false;
	bool sharedFloor_ = false;
	bool guardActivated_ = false;
	uint64_t guardEventCursor_ = 0;
};
} // namespace IsekaiSiegeGateDiagnostic
