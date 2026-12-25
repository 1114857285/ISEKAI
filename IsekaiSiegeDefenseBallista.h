#pragma once

#include "IsekaiSiegePractice.h"

// One authored emplacement in the existing mixed-roster court. Tracks game
// ownership and presentation; the shared engine cycle owns release and ammo.
namespace IsekaiSiegePractice {

class DefenseBallista {
public:
	static constexpr std::array<const char*, 2> Assets{
		"Res/IsekaiSandbox/AssetCandidates/SiegeDefenseBallista20261124/defense_ballista_base.glb",
		"Res/IsekaiSandbox/AssetCandidates/SiegeDefenseBallista20261124/defense_ballista_head.glb"
	};
	static constexpr float PivotHeight = 1.15f, SeatZ = 1.23f;
	EcsEntity Entity() const { return engine_; }

	bool Start(EcsWorld& world, const DirectX::XMFLOAT3& court, EcsEntity crew, bool manual,
		const std::array<RenderAssetHandle, 2>& assets) {
		if (engine_.IsValid() || !world.IsAlive(crew) || !assets[0].IsValid() || !assets[1].IsValid()) return false;
		assets_ = assets;
		center_ = { court.x - 2.85f, court.y, court.z + 5.35f };
		crew_ = crew;
		manual_ = manual;
		engine_ = world.CreateEntity("SiegePractice.DefenseBallista");
		EcsTransformComponent pose{};
		pose.position = center_;
		pose.rotationEulerRadians.y = DirectX::XM_PI;
		world.AddTransform(engine_, pose);
		EcsColliderComponent base{};
		base.shape = EcsColliderShape::Box;
		base.role = PhysicsColliderRole::Wall;
		base.center = { 0, .27f, 0 };
		base.halfExtents = { .56f, .27f, .56f };
		world.AddCollider(engine_, base);
		EcsSiegeEngineComponent spec{};
		spec.round = 1;
		spec.tool = IsekaiSiege::SiegeTool::DefenseBallista;
		spec.operatorEntity = crew;
		spec.impactPower = 25;
		spec.operatorReachMeters = 2.6f;
		spec.maxContactDistanceMeters = IsekaiSiege::kDefenseBallistaMaxReach;
		spec.operatorStationOffset = { 0, 0, SeatZ };
		spec.operatorStationRadius = .64f;
		spec.localContactOrigin = { 0, PivotHeight, 0 };
		spec.windupSeconds = .92f;
		spec.recoverySeconds = 2.05f;
		if (!world.RegisterSiegeEngine(engine_, spec)) {
			world.DestroyEntity(engine_);
			engine_ = {};
			return false;
		}
		if (manual_) {
			EcsInteractableComponent station{};
			station.kind = EcsInteractableKind::OperateSiegeEngine;
			station.enabled = false; // opening E starts the drill, not a bolt
			station.range = spec.operatorReachMeters;
			station.debugLabel = "Defense Ballista";
			station.promptVerb = "Operate";
			world.AddInteractable(engine_, station);
		}
		return true;
	}

	void TickPlayer(EcsWorld& world, PhysicsWorld& physics, float dt, bool live) {
		if (!manual_ || !world.IsAlive(engine_)) return;
		if (auto* station = world.GetInteractable(engine_)) station->enabled = live;
		if (live) world.AdvanceSiegeEngineUse(physics, engine_, dt);
		else world.CancelSiegeEngineUse(engine_);
	}

	void TickCrew(EcsWorld& world, PhysicsWorld& physics, float dt, EcsEntity threat, bool live) {
		if (manual_ || !world.IsAlive(engine_)) return;
		auto* ai = world.GetSimpleEnemyAi(crew_);
		const auto* vital = world.GetCombatStats(crew_);
		const auto* enemy = world.GetTransform(threat);
		const auto view = world.ObserveSiegeEngine(engine_);
		const auto origin = Pivot();
		bool cover = live && ai && vital && vital->alive && world.IsCharacterDeployed(crew_) &&
			enemy && view && view->ammoRemaining && physics.IsQueryAvailable() && vital->hitStunRemaining <= 0.f;
		if (cover) {
			const DirectX::XMFLOAT3 delta{ enemy->position.x - origin.x, enemy->position.y + 1.06f - origin.y,
				enemy->position.z - origin.z };
			const float d2 = delta.x*delta.x + delta.y*delta.y + delta.z*delta.z;
			const float d = std::sqrt(d2);
			cover = d > .01f && IsekaiSiege::BallistaCanAim(d2, -delta.z / d, delta.y / d);
			if (cover) {
				PhysicsRaycastRequest ray{};
				ray.origin = origin;
				ray.direction = { delta.x / d, delta.y / d, delta.z / d };
				ray.maxDistance = d;
				ray.filter.ignoreOwnerKey = engine_.id;
				ray.filter.includeTriggers = ray.filter.includeCharacters = false;
				ray.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
					PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
				cover = !physics.Raycast(ray).hit;
			}
		}
		if (cover) {
			// Let the native ground motor reach the same physical seat the
			// player would use. Assigned soldiers never deal script damage.
			ai->enabled = ai->localStationActive = true;
			ai->moveSpeed = 1.35f;
			ai->SetLocalStationTarget({ center_.x, center_.y, center_.z + SeatZ });
			if (world.AimSiegeBallista(physics, engine_, crew_, origin, {0,0,-1}, threat)) {
				if (auto* pose = world.GetTransform(crew_)) {
					if (const auto aimed = world.ObserveSiegeEngine(engine_))
						pose->rotationEulerRadians.y = aimed->aimYaw;
					pose->useRotationQuaternion = false;
					world.MarkTransformDirty(crew_);
				}
				world.BeginSiegeEngineUse(engine_, crew_);
			}
		} else if (view && view->phase == IsekaiSiege::EnginePhase::Charging) {
			// The normal combat controller already ran this tick. Do not
			// continue a winding order once the gunner must defend itself.
			world.CancelSiegeEngineUse(engine_);
		}
		world.AdvanceSiegeEngineUse(physics, engine_, dt);
	}

	void Close(EcsWorld& world) {
		if (auto* station = world.GetInteractable(engine_)) station->enabled = false;
		world.CancelSiegeEngineUse(engine_);
	}

	void Submit(const EcsWorld& world, RenderScene& render) const {
		using namespace DirectX;
		if (!world.IsAlive(engine_)) return;
		const auto view = world.ObserveSiegeEngine(engine_);
		if (!view) return;
		const auto submit = [&](RenderAssetHandle asset, FXMMATRIX matrix, uint64_t key, const char* name) {
			GltfRenderInstanceDesc desc{};
			desc.asset = asset;
			desc.instanceKey = key;
			desc.overrideAnimationTime = true;
			XMStoreFloat4x4(&desc.worldTransform, matrix);
			render.SubmitGltfPreview(desc, name);
		};
		submit(assets_[0], XMMatrixTranslation(center_.x,center_.y,center_.z),
			0x5349454745424100ull, "SiegePractice.DefenseBallista.Base");
		const auto p = Pivot();
		const auto head = XMMatrixRotationX(view->aimPitch) * XMMatrixRotationY(view->aimYaw) *
			XMMatrixTranslation(p.x,p.y,p.z);
		submit(assets_[1], head, 0x5349454745424101ull, "SiegePractice.DefenseBallista.Head");
		const auto primitive = [&](PrimitiveMeshKind kind, const XMFLOAT3& size, FXMMATRIX pose,
			const XMFLOAT4& tint, const char* name) {
			PrimitiveRenderDesc box{};
			box.kind = kind;
			box.size = size;
			box.baseColor = tint;
			XMFLOAT4X4 matrix{};
			XMStoreFloat4x4(&matrix, XMMatrixScaling(size.x,size.y,size.z) * pose);
			render.SubmitPrimitiveMesh(matrix, box, name);
		};
		if (view->phase == IsekaiSiege::EnginePhase::Charging)
			primitive(PrimitiveMeshKind::Cube, { .06f,.055f,.82f },
				XMMatrixTranslation(0,.085f,.22f-view->charge*.26f) * head,
				{ .79f,.62f,.32f,1 }, "SiegePractice.DefenseBallista.LoadingBolt");
		if (manual_) {
			const auto* station = world.GetInteractable(engine_);
			if (station && station->enabled)
				primitive(PrimitiveMeshKind::Cylinder, { 1.28f,.018f,1.28f },
					XMMatrixTranslation(center_.x,center_.y+.013f,center_.z+SeatZ),
					{ .27f,.37f,.35f,1 }, "SiegePractice.DefenseBallista.Station");
		}
	}
private:
	DirectX::XMFLOAT3 Pivot() const { return { center_.x, center_.y + PivotHeight, center_.z }; }
	EcsEntity engine_{}, crew_{};
	DirectX::XMFLOAT3 center_{};
	std::array<RenderAssetHandle, 2> assets_{};
	bool manual_ = false;
};

}
