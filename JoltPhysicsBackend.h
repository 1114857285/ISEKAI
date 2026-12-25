/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include "KinematicFallbackPhysicsBackend.h"

#include <memory>

class JoltPhysicsBackendStub final : public IPhysicsBackend {
public:
	explicit JoltPhysicsBackendStub(const char* status = "Jolt not linked; using KinematicFallback semantics");
	void Initialize() override;
	void Shutdown() override;
	void BeginFrame(float deltaTime) override;
	void SetAuthoringDeltaTime(float deltaTime) override;
	void StepFixed(float fixedDeltaTime) override;
	void ClearBodies() override;
	void FinalizeBodies() override;
	void AddBody(const PhysicsBodyDesc& desc) override;
	void SetTerrain(const PhysicsTerrainDesc& desc) override;
	void ClearTerrain() override;
	size_t ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const override;
	size_t DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) override;
	PhysicsImpulseResult ApplyImpulse(const PhysicsImpulseRequest& request) override;
	PhysicsForceResult ApplyForce(const PhysicsForceRequest& request) override;
	PhysicsCharacterMoveResult MoveCharacter(const PhysicsCharacterMoveRequest& request) override;
	void PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) override;
	PhysicsRaycastHit Raycast(const PhysicsRaycastRequest& request) const override;
	size_t Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const override;
	PhysicsSweepHit Sweep(const PhysicsSweepRequest& request) const override;
	DirectX::XMFLOAT3 ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const override;
	void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const override;
	PhysicsWorldStats GetStats() const override;

private:
	const char* mStatus = nullptr;
	KinematicFallbackPhysicsBackend mFallback;
};

bool IsRealJoltPhysicsBackendCompiled();
const char* GetRealJoltPhysicsBackendStatus();
std::unique_ptr<IPhysicsBackend> CreateRealJoltPhysicsBackend();
