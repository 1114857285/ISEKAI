/*
Interview Review Notes
EN: Batched large-battlefield GPU broad-phase data contract. CPU keeps
authoritative gameplay state while GPU queries return through one delayed ring.
Focus: battlefield compute data contract and batched synchronization boundary.
*/

#pragma once

#include <DirectXMath.h>
#include <cstdint>
#include <cstddef>

struct BattlefieldSoldierGpuState {
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	uint32_t soldierId = 0;

	DirectX::XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };
	uint32_t armyId = 0;

	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	uint32_t squadId = 0;

	uint32_t unitType = 0;
	uint32_t lod = 0;
	uint32_t alive = 0;
	uint32_t currentTargetId = 0;

	float hp = 0.0f;
	float collisionRadius = 0.0f;
	DirectX::XMFLOAT2 padding = { 0.0f, 0.0f };
};

struct BattlefieldComputeOutput {
	uint32_t soldierId = 0;
	uint32_t alive = 0;
	DirectX::XMFLOAT3 debugVector = { 0.0f, 0.0f, 1.0f };
	float hp = 0.0f;
	uint32_t nearestHostileId = 0;
	uint32_t nearestHostileAlive = 0;
	float nearestHostileDistanceSq = 0.0f;
	uint32_t candidateCount = 0;
};

struct BattlefieldComputeDebugState {
	bool battleComputeEnabled = false;
	bool initialized = false;
	bool shaderCompileFailed = false;
	bool psoCreateFailed = false;
	bool descriptorInvalid = false;
	bool readbackNotReady = false;
	bool dispatchRecorded = false;
	bool spatialGridBroadphase = false;
	bool runtimeValidationUnavailable = true;
	uint32_t uploadedSoldierCount = 0;
	uint32_t battleComputeOutputCount = 0;
	uint32_t dispatchGroupCount = 0;
	uint32_t readbackPendingSlots = 0;
	uint32_t uploadRingBusySlots = 0;
	uint32_t gridBucketCount = 0;
	uint32_t gridBucketCapacity = 0;
	uint32_t completedReadbackFrame = 0;
	uint32_t gpuReadbackLatencyFrames = 0;
	uint32_t firstOutputSoldierId = 0;
	uint32_t firstOutputAlive = 0;
	uint32_t firstOutputNearestHostileId = 0;
	uint32_t firstOutputCandidateCount = 0;
	float firstOutputHp = 0.0f;
	float firstOutputNearestHostileDistanceSq = 0.0f;
	uint64_t submittedFence = 0;
	uint64_t completedFence = 0;
	uint32_t readbackSlotIndex = 0;
	uint32_t targetCacheEntryCount = 0;
	uint32_t targetCacheCandidateCount = 0;
	uint32_t targetCacheFrame = 0;
	uint32_t targetCacheQueryHits = 0;
	uint32_t targetCacheQueryMisses = 0;
	const char* status = "not_started";
};

static_assert(sizeof(BattlefieldSoldierGpuState) == 80, "BattlefieldSoldierGpuState must match battle_test_cs.hlsl.");
static_assert(offsetof(BattlefieldSoldierGpuState, soldierId) == 12, "BattlefieldSoldierGpuState soldierId offset mismatch.");
static_assert(offsetof(BattlefieldSoldierGpuState, armyId) == 28, "BattlefieldSoldierGpuState armyId offset mismatch.");
static_assert(offsetof(BattlefieldSoldierGpuState, squadId) == 44, "BattlefieldSoldierGpuState squadId offset mismatch.");
static_assert(offsetof(BattlefieldSoldierGpuState, hp) == 64, "BattlefieldSoldierGpuState hp offset mismatch.");
static_assert(sizeof(BattlefieldComputeOutput) == 40, "BattlefieldComputeOutput must match battle_test_cs.hlsl.");
