/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include "FallbackSpatialQueryWork.h"

#include "PhysicsWorld.h"

#include <cstdint>
#include <vector>

namespace LegionResidentMotion { struct MotionBody; }
namespace LegionResidentProjectileWorldAbi { struct Body; struct Terrain; struct Catalog; }

class KinematicFallbackPhysicsBackend final : public IPhysicsBackend {
public:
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
	size_t CharacterControllerCount() const { return mCharacters.size(); }
	PhysicsRaycastHit Raycast(const PhysicsRaycastRequest& request) const override;
	size_t Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const override;
	PhysicsSweepHit Sweep(const PhysicsSweepRequest& request) const override;
	bool ExportLegionResidentMotionBodies(std::vector<LegionResidentMotion::MotionBody>& out) const;
	bool ExportLegionSiegeSnapshot(std::vector<LegionResidentMotion::MotionBody>& packed,
		uint32_t* firstChanged=nullptr,uint32_t* changedRows=nullptr) const;
	// Internal, concrete-backend snapshot only; no native hits or IPhysicsBackend change.
	bool ExportLegionResidentProjectileWorld(std::vector<LegionResidentProjectileWorldAbi::Body>& bodies,
		LegionResidentProjectileWorldAbi::Terrain& terrain, LegionResidentProjectileWorldAbi::Catalog& catalog) const;
	uint32_t LegionProjectileSnapshotRevision() const { return mProjectileWorldPublished ? mProjectileWorldRevision : 0u; }
	DirectX::XMFLOAT3 ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const override;
	void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const override;
	PhysicsWorldStats GetStats() const override;

private:
	struct CharacterRecord {
		PhysicsCharacterHandle handle = {};
		uint64_t ownerKey = 0;
		PhysicsCharacterLifetime lifetime = {};
		uint32_t generation = 1;
	};
	struct SweepBodyBounds {
		DirectX::XMFLOAT3 halfExtents = {};
		FallbackSpatialQueryWork::SweepBodyBroadBounds broad{};
	};

	PhysicsCharacterHandle ResolveCharacterHandle(PhysicsCharacterHandle current, const PhysicsCharacterDesc& desc);

	bool mInitialized = false;
	bool mProjectileWorldPublished = false;
	uint32_t mProjectileWorldRevision = 0;
	uint32_t mNextCharacterId = 1;
	uint64_t mSimulationSteps = 0;
	uint64_t mCharacterMoves = 0;
	uint64_t mCharacterContacts = 0;
	mutable uint64_t mRaycastQueries = 0;
	mutable uint64_t mOverlapQueries = 0;
	mutable uint64_t mSweepQueries = 0;
	mutable uint64_t mSweepHits = 0;
	uint64_t mPenetrationResolves = 0;
	mutable uint64_t mSceneQueryHits = 0;
	uint64_t mImpulseRequests = 0;
	uint64_t mImpulseApplied = 0;
	uint64_t mImpulseMisses = 0;
	uint64_t mLastImpulseOwnerKey = 0;
	DirectX::XMFLOAT3 mLastImpulse = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 mLastAngularImpulse = { 0.0f, 0.0f, 0.0f };
	const char* mLastImpulseStatus = "None";
	uint64_t mForceRequests = 0;
	uint64_t mForceApplied = 0;
	uint64_t mForceMisses = 0;
	uint64_t mLastForceOwnerKey = 0;
	DirectX::XMFLOAT3 mLastForce = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 mLastTorque = { 0.0f, 0.0f, 0.0f };
	const char* mLastForceStatus = "None";
	uint32_t mLastFrameContacts = 0;
	mutable uint32_t mLastFrameQueryHits = 0;
	mutable PhysicsSweepDebugState mLastSweep = {};
	mutable PhysicsSweepDebugState mLastBlockingSweep = {};
	mutable float mLastSweepSkinWidth = 0.0f;
	float mLastCharacterY = 0.0f;
	float mLastCharacterVelocityY = 0.0f;
	float mLastCharacterGroundY = 0.0f;
	float mLastCharacterStepHeight = 0.0f;
	bool mLastCharacterGrounded = false;
	bool mLastCharacterSteppedUp = false;
	bool mLastCollisionValid = false;
	PhysicsColliderRole mLastCollisionRole = PhysicsColliderRole::Wall;
	std::vector<CharacterRecord> mCharacters;
	std::vector<PhysicsBodyDesc> mBodies;
	// Same accepted-body order/lifetime as mBodies; no references into reallocating storage.
	std::vector<SweepBodyBounds> mSweepBodyBounds;
	FallbackSpatialQueryWork::OrderedBodyBlocks mBodyQueryBlocks{
		(1u<<static_cast<unsigned>(PhysicsColliderRole::Wall)) |
		(1u<<static_cast<unsigned>(PhysicsColliderRole::Kinematic)) |
		(1u<<static_cast<unsigned>(PhysicsColliderRole::DynamicPlaceholder))};
	PhysicsTerrainDesc mTerrain = {};
	bool mTerrainSubmitted = false;
};
