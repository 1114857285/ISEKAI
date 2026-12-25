#pragma once

#include "IsekaiSiegeBreach.h"

#include <cmath>
#include <cstdio>

// Disposable fixture for the existing visible combat-inspection host. It is
// not content construction, a map, or movement/crowd authorization.
namespace IsekaiSiegeBreachDiagnostic {
inline constexpr std::array<const char*, 3> kAssets{
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/curtain_wall_intact.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/curtain_wall_breached.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/resonance_engine.glb" };
inline constexpr float kStationLateralMeters = 1.35f;
inline constexpr const char* kCatapultFrame = "Res/IsekaiSandbox/AssetCandidates/SiegeArcCatapult20261124/arc_catapult_frame.glb";
inline constexpr const char* kCatapultArm = "Res/IsekaiSandbox/AssetCandidates/SiegeArcCatapult20261124/arc_catapult_arm.glb";
inline constexpr float kCatapultSeatOffsetZ = -1.65f, kCatapultSeatRadius = .72f;

class Fixture {
public:
	bool Start(EcsWorld& world, EcsEntity player, const DirectX::XMFLOAT3& center,
		const std::array<RenderAssetHandle, 3>& models, EcsEntity commonFloor = {},
		bool catapult = false, RenderAssetHandle arm = {}, EcsEntity alternateGate = {}) {
		if (active_ || !world.IsAlive(player) || !models[0].IsValid() || !models[1].IsValid() || !models[2].IsValid() ||
			(catapult && !arm.IsValid())) return false;
		const auto* motorShape = world.GetGrounding(player);
		if (!motorShape || !std::isfinite(motorShape->radius) || !std::isfinite(motorShape->height) ||
			!std::isfinite(motorShape->skinWidth) || motorShape->radius <= 0 || motorShape->height < 2 * motorShape->radius ||
			motorShape->skinWidth <= 0) return false;
		radius_ = motorShape->radius;
		height_ = motorShape->height;
		skin_ = motorShape->skinWidth;
		center_ = center;
		models_ = models;
		catapult_ = catapult;
		arm_ = arm;
		wall_.round = 1; // this process's single, never-restarted inspection round
		const auto makeBox = [&](const char* name, const DirectX::XMFLOAT3& local,
			const DirectX::XMFLOAT3& half, PhysicsColliderRole role, bool enabled) {
			const auto entity = world.CreateEntity(name);
			EcsTransformComponent t = {};
			t.position = At(local.x, local.y, local.z);
			world.AddTransform(entity, t);
			EcsColliderComponent c = {};
			c.shape = EcsColliderShape::Box;
			c.halfExtents = half;
			c.role = role;
			c.enabled = enabled;
			world.AddCollider(entity, c);
			return entity;
		};
		sharedFloor_ = commonFloor.IsValid();
		if (sharedFloor_ && !world.IsAlive(commonFloor)) return false;
		floor_ = sharedFloor_ ? commonFloor : makeBox("SiegeBreachDiagnostic.Floor",
			{ 0, -.12f, 0 }, { 6, .12f, 7 }, PhysicsColliderRole::Ground, true);
		wall_.wall = makeBox("SiegeBreachDiagnostic.Intact", { 0, 2.41f, 0 }, { 3.2f, 2.41f, .76f }, PhysicsColliderRole::Wall, true);
		wall_.shoulders[0] = makeBox("SiegeBreachDiagnostic.Left", { -2.495f, 2.41f, 0 }, { .705f, 2.41f, .76f }, PhysicsColliderRole::Wall, false);
		wall_.shoulders[1] = makeBox("SiegeBreachDiagnostic.Right", { 2.495f, 2.41f, 0 }, { .705f, 2.41f, .76f }, PhysicsColliderRole::Wall, false);
		EcsDamageableWorldComponent durability = {};
		// The side breach is safer but takes an extra cycle in the combined drill.
		durability.maxDurability = durability.durability = sharedFloor_ ? 42.0f : 30.0f;
		durability.siegeRound = wall_.round;
		durability.siegeBarrier = IsekaiSiege::BarrierKind::Wall;
		durability.siegeWardCharge = 8;
		durability.openDoorOnDestroyed = false;
		world.AddDamageableWorld(wall_.wall, durability);
		EcsHurtboxComponent hurtbox = {};
		hurtbox.halfExtents = { 3.2f, 2.41f, .76f };
		world.AddHurtbox(wall_.wall, hurtbox);
		engine_ = world.CreateEntity(catapult_ ? "SiegePractice.ArcCatapult" : "SiegeBreachDiagnostic.ResonanceEngine");
		EcsTransformComponent engineTransform = {};
		engineTransform.position = At(kStationLateralMeters, 0, StationZ());
		world.AddTransform(engine_, engineTransform);
		EcsSiegeEngineComponent profile = {};
		profile.round = wall_.round;
		profile.operatorEntity = player;
		profile.impactPower = 20;
		profile.operatorReachMeters = 3.0f;
		profile.maxContactDistanceMeters = 3.0f;
		profile.localContactOrigin = { 0, 1.18f, .39f };
		profile.target = wall_.wall;
		profile.targetLocalContact = { kStationLateralMeters, -1.23f, .1f };
		if (catapult_) {
			profile.maxContactDistanceMeters = 13.0f;
			profile.localContactOrigin = { 0, 2.36f, .55f };
			profile.windupSeconds = 1.28f;
			profile.recoverySeconds = 1.60f;
			profile.operatorStationOffset = { 0, 0, kCatapultSeatOffsetZ };
			profile.operatorStationRadius = kCatapultSeatRadius;
		}
		profile.tool = IsekaiSiege::SiegeTool::Ram;
		const bool wrongToolAccepted = world.RegisterSiegeEngine(engine_, profile);
		profile.tool = catapult_ ? IsekaiSiege::SiegeTool::ArcCatapult : IsekaiSiege::SiegeTool::ResonanceEngine;
		if (catapult_ && alternateGate.IsValid()) {
			profile.alternateTarget = alternateGate;
		}
		if (wrongToolAccepted || !world.RegisterSiegeEngine(engine_, profile)) {
			for (auto entity : { engine_, wall_.wall, wall_.shoulders[0], wall_.shoulders[1] }) world.DestroyEntity(entity);
			if (!sharedFloor_) world.DestroyEntity(floor_);
			return false;
		}
		EcsInteractableComponent prompt = {};
		prompt.kind = EcsInteractableKind::OperateSiegeEngine;
		prompt.range = profile.operatorReachMeters;
		prompt.debugLabel = catapult_ ? "Arc Catapult" : "Resonance Engine";
		prompt.promptVerb = "Operate";
		world.AddInteractable(engine_, prompt);
		active_ = true;
		return true;
	}

	// The ordinary ECS interaction starts the engine's own action cycle. This
	// fixture only advances it and observes the existing structural outcome.
	bool Tick(EcsWorld& world, PhysicsWorld& physics, float dt) {
		if (!active_ || failed_ || !physics.IsQueryAvailable()) return false;
		if (!ready_) {
			const auto a = Snapshot(physics, false);
			if (!a) { Failed("intact_wall_or_support_missing"); return false; }
			ready_ = true;
			std::printf("[SiegeBreach] stage=intact_ready wall=%u:%u floor=%u capsule=%.3f/%.3f/%.3f wrong_ram_rejected=1\n",
				wall_.wall.id, wall_.wall.generation, floor_.id, radius_, height_, skin_);
			std::fflush(stdout);
		}
		const auto before = world.ObserveSiegeEngine(engine_);
		if (catapult_)
			if (const auto* pose = world.GetTransform(engine_)) yaw_ = pose->rotationEulerRadians.y;
		if (before && before->phase == IsekaiSiege::EnginePhase::Charging && !wasCharging_) {
			std::printf("[SiegeBreach] stage=charge source=engine_interaction\n");
			std::fflush(stdout);
		}
		const auto result = world.AdvanceSiegeEngineUse(physics, engine_, dt);
		const auto view = world.ObserveSiegeEngine(engine_);
		if (catapult_ && view) {
			inFlight_ = view->projectileInFlight;
			projectile_ = view->projectilePosition;
			const auto* station = world.GetInteractable(engine_);
			showAim_ = !inFlight_ && station && station->enabled && view->operatorReady && view->targetLive && view->aimValid;
			aimOrigin_ = view->aimOrigin;
			aimEnd_ = view->aimEnd;
			const float desired = inFlight_ ? 1.70f : view->phase == IsekaiSiege::EnginePhase::Charging
				? -.40f * view->charge : 0.0f;
			const float step = (std::max)(0.0f, dt) * (inFlight_ ? 21.0f : 5.0f);
			armPitch_ += std::clamp(desired - armPitch_, -step, step);
		}
		if (before && view && before->phase == IsekaiSiege::EnginePhase::Recovering &&
			view->phase == IsekaiSiege::EnginePhase::Ready) {
			std::printf("[SiegeBreach] stage=engine_ready\n");
			std::fflush(stdout);
		}
		charge_ = view ? view->charge : 0;
		wasCharging_ = view && view->phase == IsekaiSiege::EnginePhase::Charging;
		if (!result) return false;
		const auto& impact = *result;
		if (impact.status == EcsSiegeImpactStatus::Interrupted) {
			std::printf("[SiegeBreach] stage=interrupted stroke=%u\n", impact.strokeSerial);
			std::fflush(stdout);
			return false;
		}
		const auto* durability = world.GetDamageableWorld(impact.target.IsValid() ? impact.target : wall_.wall);
		std::printf("[SiegeBreach] stage=impact stroke=%u status=%u damage=%.2f ward=%u remaining=%.2f source=engine_interaction\n",
			impact.strokeSerial, static_cast<unsigned>(impact.status), impact.damage, impact.wardSpent,
			durability ? durability->durability : -1.0f);
		std::fflush(stdout);
		if (impact.status != EcsSiegeImpactStatus::Destroyed || impact.target.id != wall_.wall.id ||
			impact.target.generation != wall_.wall.generation) return false;
		if (!wall_.Commit(world, impact)) { Failed("wall_swap_not_committed"); return false; }
		return true; // caller must republish this transaction before movement/draw
	}

	bool ObservePublishedBreach(EcsWorld& world, const PhysicsWorld& physics) {
		if (!Snapshot(physics, true)) {
			wall_.RestoreSolid(world);
			Failed("breached_world_body_or_support_mismatch_rolled_back");
			return false;
		}
		published_ = true;
		std::printf("[SiegeBreach] stage=breach_published centre_both_directions=clear shoulders=blocked floor_preserved=1 capsule_clear=6/6\n");
		std::fflush(stdout);
		return true;
	}

	bool Ready() const { return ready_; }
	bool Failed() const { return failed_; }
	bool OpeningPublished() const { return published_; }
	EcsEntity Wall() const { return wall_.wall; }
	EcsEntity Station() const { return engine_; }
	void CloseStation(EcsWorld& world) {
		if (auto* input = world.GetInteractable(engine_)) input->enabled = false;
		if (catapult_) world.CancelSiegeEngineUse(engine_);
		inFlight_ = showAim_ = stationAccessible_ = false;
	}

	void Submit(RenderScene& render) const {
		if (!active_) return;
		PrimitiveRenderDesc slab = {};
		slab.kind = PrimitiveMeshKind::Cube;
		slab.baseColor = { .26f, .23f, .18f, 1.0f };
		slab.size = { 12, .24f, 14 };
		DirectX::XMFLOAT4X4 ground;
		DirectX::XMStoreFloat4x4(&ground, DirectX::XMMatrixScaling(slab.size.x, slab.size.y, slab.size.z) *
			DirectX::XMMatrixTranslation(center_.x, center_.y - .12f, center_.z));
		if (!sharedFloor_) render.SubmitPrimitiveMesh(ground, slab, "SiegeBreachDiagnostic.FloorVisual");
		const auto put = [&](RenderAssetHandle asset, const DirectX::XMFLOAT3& at, uint64_t key, const char* name) {
			GltfRenderInstanceDesc d = {};
			d.asset = asset;
			d.instanceKey = key;
			d.overrideAnimationTime = true;
			DirectX::XMStoreFloat4x4(&d.worldTransform, DirectX::XMMatrixTranslation(at.x, at.y, at.z));
			render.SubmitGltfPreview(d, name);
		};
		put(models_[wall_.breached ? 1 : 0], center_, 0x534945474557414cULL,
			wall_.breached ? "SiegeBreachDiagnostic.BreachedVisual" : "SiegeBreachDiagnostic.IntactVisual");
		if (catapult_) {
			using namespace DirectX;
			const auto at = At(kStationLateralMeters, 0, StationZ());
			const auto place = XMMatrixRotationY(yaw_) * XMMatrixTranslation(at.x, at.y, at.z);
			const auto submit = [&](RenderAssetHandle asset, FXMMATRIX matrix, uint64_t key, const char* name) {
				GltfRenderInstanceDesc model{};
				model.asset = asset;
				model.instanceKey = key;
				model.overrideAnimationTime = true;
				XMStoreFloat4x4(&model.worldTransform, matrix);
				render.SubmitGltfPreview(model, name);
			};
			submit(models_[2], place, 0x5349454745454e47ULL, "SiegePractice.ArcCatapult.Frame");
			const auto armPose = XMMatrixRotationX(armPitch_) * XMMatrixTranslation(0, 1.25f, .20f) * place;
			submit(arm_, armPose, 0x534945474541524dULL, "SiegePractice.ArcCatapult.Arm");
			if (stationAccessible_) {
				PrimitiveRenderDesc seat{};
				seat.kind = PrimitiveMeshKind::Cylinder;
				seat.size = { kCatapultSeatRadius * 2, .016f, kCatapultSeatRadius * 2 };
				seat.baseColor = { .18f, .38f, .39f, 1.0f };
				XMFLOAT4X4 matrix;
				XMStoreFloat4x4(&matrix, XMMatrixScaling(seat.size.x, seat.size.y, seat.size.z) *
					XMMatrixTranslation(at.x, at.y + .016f, at.z + kCatapultSeatOffsetZ));
				render.SubmitPrimitiveMesh(matrix, seat, "SiegePractice.ArcCatapult.OperatorMark");
			}
			if (showAim_) {
				PrimitiveRenderDesc guide{};
				guide.kind = PrimitiveMeshKind::Sphere;
				guide.size = { .075f, .075f, .075f };
				guide.baseColor = { .37f, .78f, .91f, 1.0f };
				guide.lightingModel = PrimitiveLightingModel::Unlit;
				guide.shaderVariant = PrimitiveShaderVariant::Unlit;
				for (unsigned i = 2; i < 12; ++i) {
					const auto point = IsekaiSiege::SampleCatapultArc(aimOrigin_, aimEnd_, i / 12.0f);
					XMFLOAT4X4 matrix;
					XMStoreFloat4x4(&matrix, XMMatrixScaling(.075f,.075f,.075f) * XMMatrixTranslation(point.x, point.y, point.z));
					render.SubmitPrimitiveMesh(matrix, guide, "SiegePractice.ArcCatapult.AimDot");
				}
			}
			const float diameter = inFlight_ ? .31f : .17f + charge_ * .14f;
			if (inFlight_ || charge_ > .01f) {
				XMFLOAT4X4 matrix;
				const auto where = inFlight_ ? XMVectorSet(projectile_.x, projectile_.y, projectile_.z, 1.0f)
					: XMVector3TransformCoord(XMVectorSet(0, .20f, -1.15f, 1.0f), armPose);
				XMStoreFloat4x4(&matrix, XMMatrixScaling(diameter, diameter, diameter) * XMMatrixTranslationFromVector(where));
				PrimitiveRenderDesc stone{};
				stone.kind = PrimitiveMeshKind::Sphere;
				stone.size = { diameter, diameter, diameter };
				stone.baseColor = { .22f, .71f, 1.0f, 1.0f };
				render.SubmitPrimitiveMesh(matrix, stone, "SiegePractice.ArcCatapult.Stone");
			}
			return;
		}
		put(models_[2], At(kStationLateralMeters, 0, StationZ()), 0x5349454745454e47ULL, "SiegeBreachDiagnostic.EngineVisual");
		if (charge_ > .01f) {
			PrimitiveRenderDesc charge = {};
			charge.kind = PrimitiveMeshKind::Sphere;
			const float diameter = .09f + charge_ * .25f;
			charge.size = { diameter, diameter, diameter };
			charge.baseColor = { .27f, .82f, 1.0f, 1.0f };
			charge.lightingModel = PrimitiveLightingModel::Unlit;
			charge.shaderVariant = PrimitiveShaderVariant::Unlit;
			const auto crystal = At(kStationLateralMeters, 1.52f + charge_ * .75f, -2.45f);
			DirectX::XMFLOAT4X4 matrix;
			DirectX::XMStoreFloat4x4(&matrix, DirectX::XMMatrixScaling(diameter, diameter, diameter) *
				DirectX::XMMatrixTranslation(crystal.x, crystal.y, crystal.z));
			render.SubmitPrimitiveMesh(matrix, charge, "SiegeBreachDiagnostic.LiveResonance");
		}
	}

private:
	float StationZ() const { return catapult_ ? -5.18f : -2.45f; }
	RenderAssetHandle arm_{};
	DirectX::XMFLOAT3 projectile_{};
	IsekaiSiege::ArcPoint aimOrigin_{}, aimEnd_{};
	float yaw_ = 0.0f, armPitch_ = 0.0f;
	bool catapult_ = false, inFlight_ = false, showAim_ = false, stationAccessible_ = true;
	DirectX::XMFLOAT3 At(float x, float y, float z) const { return { center_.x + x, center_.y + y, center_.z + z }; }
	void Failed(const char* reason) {
		failed_ = true;
		std::printf("[SiegeBreach] stage=failed reason=%s\n", reason);
		std::fflush(stdout);
	}
	bool Snapshot(const PhysicsWorld& physics, bool breached) const {
		const auto cast = [&](float x, float y, float z, float dz, float dy, float range) {
			PhysicsRaycastRequest request = {};
			request.origin = At(x, y, z);
			request.direction = { 0, dy, dz };
			request.maxDistance = range;
			request.filter.includeTriggers = false;
			request.filter.includeCharacters = false;
			return physics.Raycast(request);
		};
		const auto a = cast(0, 1.05f, -1.5f, 1, 0, 3);
		const auto b = cast(0, 1.05f, 1.5f, -1, 0, 3);
		if (breached ? a.hit || b.hit : !a.hit || !b.hit || a.ownerKey != wall_.wall.id || b.ownerKey != wall_.wall.id) {
			std::printf("[SiegeBreach] centre mismatch phase=%s want_intact=%u owners=%llu,%llu\n",
				breached ? "breach" : "intact", wall_.wall.id,
				static_cast<unsigned long long>(a.ownerKey), static_cast<unsigned long long>(b.ownerKey));
			return false;
		}
		if (breached) {
			for (unsigned i = 0; i < wall_.shoulders.size(); ++i) {
				const auto shoulder = cast(i ? 2.5f : -2.5f, 1.05f, -1.5f, 1, 0, 3);
				if (!shoulder.hit || shoulder.ownerKey != wall_.shoulders[i].id) return false;
			}
		}
		PhysicsQueryFilter capsuleFilter = {};
		capsuleFilter.includeTriggers = false;
		capsuleFilter.includeCharacters = false;
		for (float x : { -.9f, 0.0f, .9f }) for (float direction : { -1.0f, 1.0f }) {
			const auto sweep = physics.SweepCapsule(At(x, height_ * .5f + skin_ * 2, -direction * 1.5f),
				radius_, height_, { 0, 0, direction * 3.0f }, capsuleFilter, skin_);
			if (sweep.startPenetrating || (breached ? sweep.hit : !sweep.hit || sweep.ownerKey != wall_.wall.id)) {
				std::printf("[SiegeBreach] capsule mismatch phase=%s x=%.2f dz=%.0f owner=%llu penetrating=%u\n",
					breached ? "breach" : "intact", x, direction,
					static_cast<unsigned long long>(sweep.ownerKey), sweep.startPenetrating ? 1u : 0u);
				return false;
			}
		}
		// These floor-only rays start below the wall slice and do not hide an
		// unexpected top-level body via a filtered expected-owner query.
		for (float z : { -1.4f, 1.4f }) {
			const auto contact = cast(0, .75f, z, 0, -1, 1);
			if (!contact.hit || contact.ownerKey != floor_.id || std::fabs(contact.position.y - center_.y) > .015f) {
				std::printf("[SiegeBreach] support mismatch z=%.2f expected=%u actual=%llu y=%.3f name=%s\n", z,
					floor_.id, static_cast<unsigned long long>(contact.ownerKey), contact.position.y, contact.debugName ? contact.debugName : "none");
				return false;
			}
		}
		if (breached) {
			const auto contact = cast(0, .75f, 0, 0, -1, 1);
			if (!contact.hit || contact.ownerKey != floor_.id || std::fabs(contact.position.y - center_.y) > .015f) return false;
		}
		return true;
	}
	IsekaiSiege::WallBreach wall_;
	EcsEntity floor_, engine_;
	std::array<RenderAssetHandle, 3> models_{};
	DirectX::XMFLOAT3 center_{};
	float radius_ = 0, height_ = 0, skin_ = 0;
	float charge_ = 0;
	bool wasCharging_ = false;
	bool active_ = false, ready_ = false, failed_ = false, published_ = false;
	bool sharedFloor_ = false;
};
} // namespace IsekaiSiegeBreachDiagnostic
