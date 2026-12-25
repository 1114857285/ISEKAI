#pragma once

#include "IsekaiSiegeBreachDiagnostic.h"

namespace IsekaiSiegePractice {
// Defense-side presentation and placement only. The shared engine owns the
// operator, charge, aim and ammunition; the projectile system owns impact.
class DefenseCatapult {
public:
	static constexpr std::array<const char*, 2> Assets{
		IsekaiSiegeBreachDiagnostic::kCatapultFrame, IsekaiSiegeBreachDiagnostic::kCatapultArm };
	static constexpr float SeatZ = kDefenseArcSeatOffset, SeatRadius = kDefenseArcSeatRadius;
	EcsEntity Entity() const { return engine_; }

	bool Start(EcsWorld& world, const DirectX::XMFLOAT3& court, EcsEntity ground, EcsEntity crew,
		const std::array<RenderAssetHandle, 2>& assets) {
		if (engine_.IsValid() || !world.IsAlive(ground) || !world.IsAlive(crew) ||
			!assets[0].IsValid() || !assets[1].IsValid()) return false;
		assets_ = assets;
		center_ = { court.x + kDefenseArcCourtPosition.x, court.y, court.z + kDefenseArcCourtPosition.z };
		engine_ = world.CreateEntity("SiegePractice.DefenseCatapult");
		EcsTransformComponent pose{};
		pose.position = center_;
		pose.rotationEulerRadians.y = DirectX::XM_PI;
		world.AddTransform(engine_, pose);
		EcsColliderComponent base{};
		base.shape = EcsColliderShape::Box;
		base.role = PhysicsColliderRole::Wall;
		base.center = { 0, .42f, 0 };
		base.halfExtents = { .88f, .42f, 1.13f };
		world.AddCollider(engine_, base);
		EcsSiegeEngineComponent spec{};
		spec.round = 1;
		spec.tool = IsekaiSiege::SiegeTool::DefenseArcCatapult;
		spec.operatorEntity = crew;
		spec.impactPower = 28;
		spec.operatorReachMeters = 2.55f;
		spec.maxContactDistanceMeters = IsekaiSiege::kDefenseArcMaxReach;
		spec.operatorStationOffset = { 0, 0, SeatZ };
		spec.operatorStationRadius = SeatRadius;
		spec.localContactOrigin = { 0, 2.36f, .55f };
		spec.aimGround = ground;
		spec.windupSeconds = .62f;
		spec.recoverySeconds = 2.20f;
		if (!world.RegisterSiegeEngine(engine_, spec)) {
			world.DestroyEntity(engine_);
			engine_ = {};
			return false;
		}
		EcsInteractableComponent station{};
		station.kind = EcsInteractableKind::OperateSiegeEngine;
		station.enabled = false;
		station.range = spec.operatorReachMeters;
		station.debugLabel = "Cinder Catapult";
		station.promptVerb = "Operate";
		world.AddInteractable(engine_, station);
		return true;
	}

	void Tick(EcsWorld& world, PhysicsWorld& physics, float dt, bool live) {
		if (auto* station = world.GetInteractable(engine_)) station->enabled = live;
		if (!live) { world.CancelSiegeEngineUse(engine_); return; }
		const auto before = world.ObserveSiegeEngine(engine_);
		world.AdvanceSiegeEngineUse(physics, engine_, dt);
		const auto after = world.ObserveSiegeEngine(engine_);
		if (!before || !after) return;
		if (after->ammoRemaining < before->ammoRemaining) throwCueSeconds_ = .17f;
		const bool throwing = throwCueSeconds_ > 0.f;
		const float desired = throwing ? 1.70f : -.40f * after->charge;
		const float step = (std::max)(0.f, dt) * (throwing ? 24.f : 6.f);
		armPitch_ += (std::clamp)(desired - armPitch_, -step, step);
		throwCueSeconds_ = (std::max)(0.f, throwCueSeconds_ - dt);
	}
	void Close(EcsWorld& world) {
		if (auto* station = world.GetInteractable(engine_)) station->enabled = false;
		world.CancelSiegeEngineUse(engine_);
	}

	void Submit(const EcsWorld& world, RenderScene& render, bool briefing) const {
		using namespace DirectX;
		const auto view = world.ObserveSiegeEngine(engine_);
		if (!view) return;
		const auto place = XMMatrixRotationY(view->aimYaw) * XMMatrixTranslation(center_.x, center_.y, center_.z);
		const auto armPose = XMMatrixRotationX(armPitch_) *
			XMMatrixTranslation(0, 1.25f, .20f) * place;
		const auto submit = [&](unsigned part, FXMMATRIX pose, const char* name) {
			GltfRenderInstanceDesc desc{};
			desc.asset = assets_[part];
			desc.instanceKey = 0x5349454745434400ull + part;
			desc.overrideAnimationTime = true;
			XMStoreFloat4x4(&desc.worldTransform, pose);
			render.SubmitGltfPreview(desc, name);
		};
		submit(0, place, "SiegePractice.DefenseCatapult.Frame");
		submit(1, armPose, "SiegePractice.DefenseCatapult.Arm");
		const auto marker = [&](PrimitiveMeshKind kind, XMFLOAT3 size, FXMMATRIX pose, XMFLOAT4 color, const char* name) {
			PrimitiveRenderDesc mesh{};
			mesh.kind = kind;
			mesh.size = size;
			mesh.baseColor = color;
			mesh.lightingModel = PrimitiveLightingModel::Unlit;
			mesh.shaderVariant = PrimitiveShaderVariant::Unlit;
			XMFLOAT4X4 matrix{};
			XMStoreFloat4x4(&matrix, XMMatrixScaling(size.x,size.y,size.z) * pose);
			render.SubmitPrimitiveMesh(matrix, mesh, name);
		};
		const auto* station = world.GetInteractable(engine_);
		const XMFLOAT4 brass{ .83f, .48f, .19f, 1.f };
		if (briefing || (station && station->enabled))
			marker(PrimitiveMeshKind::Cylinder, { SeatRadius*2,.018f,SeatRadius*2 },
				XMMatrixTranslation(center_.x,center_.y+.016f,center_.z+SeatZ), brass, "SiegePractice.DefenseCatapult.Seat");
		if (view->phase == IsekaiSiege::EnginePhase::Charging)
			marker(PrimitiveMeshKind::Sphere, { .26f,.26f,.26f }, XMMatrixTranslation(0,.20f,-1.15f) * armPose,
				{ 1.f,.64f,.27f,1.f }, "SiegePractice.DefenseCatapult.LoadedCinder");
		if (view->operatorReady && view->aimValid && (briefing || (station && station->enabled))) {
			const auto aim = view->aimEnd;
			for (unsigned i = 1; i < 9; ++i) {
				const auto point = IsekaiSiege::SampleCatapultArc(view->aimOrigin, aim, i / 9.f, IsekaiSiege::kDefenseArcCrown);
				marker(PrimitiveMeshKind::Sphere, { .064f,.064f,.064f }, XMMatrixTranslation(point.x,point.y,point.z), brass,
					"SiegePractice.DefenseCatapult.Arc");
			}
			marker(PrimitiveMeshKind::Cylinder, { .21f,.021f,.21f }, XMMatrixTranslation(aim.x,aim.y+.022f,aim.z), brass,
				"SiegePractice.DefenseCatapult.AimPoint");
			for (unsigned i = 0; i < 12; ++i) {
				const float angle = DirectX::XM_2PI * i / 12.f;
				const float radius = IsekaiSiege::kDefenseArcSplash;
				marker(PrimitiveMeshKind::Cube, { .16f,.016f,.045f }, XMMatrixRotationY(angle) *
					XMMatrixTranslation(aim.x+radius*std::sin(angle),aim.y+.021f,aim.z+radius*std::cos(angle)), brass,
					"SiegePractice.DefenseCatapult.RadiusTick");
			}
		}
	}
private:
	EcsEntity engine_{};
	DirectX::XMFLOAT3 center_{};
	std::array<RenderAssetHandle, 2> assets_{};
	float armPitch_ = 0.f, throwCueSeconds_ = 0.f;
};
}
