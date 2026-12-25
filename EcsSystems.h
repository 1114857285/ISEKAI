/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include "EcsWorld.h"

#include <cstddef>
#include <string>
#include <vector>

class Camera;

struct EcsStressTestConfig {
	bool enabled = false;
	RenderAssetHandle girlAsset = {};
	RenderAssetHandle mordredAsset = {};
	float girlUnitScale = 1.0f;
	float mordredUnitScale = 1.0f;
	bool enableGirl = true;
	bool enableMordred = true;
	bool enableStaticPbr = true;
	int girlWeight = 1;
	int mordredWeight = 1;
	int staticWeight = 6;
	int targetCount = 0;
	int maxSpawnPerFrame = 8;
	int animationBucketCount = 8;
	int animationSpeedBucketCount = 1;
	int gridColumns = 16;
	float gridSpacing = 3.5f;
	float gltfScale = 1.0f;
	float staticScale = 1.0f;
	float amplitude = 0.75f;
	float speed = 0.8f;
	float yawSpeed = 0.25f;
	float lifetimeMin = 12.0f;
	float lifetimeMax = 24.0f;
	uint32_t seed = 1;
};

struct EcsRootMotionSampleRequest {
	RenderAssetHandle asset = {};
	int clipIndex = -1;
	std::string clipNameHint;
	float previousTime = 0.0f;
	float currentTime = 0.0f;
	bool loop = true;
};

using EcsRootMotionSamplerFn = bool (*)(
	const EcsRootMotionSampleRequest& request,
	DirectX::XMFLOAT3& outLocalDelta,
	float* outDurationSeconds,
	void* userData);

struct EcsRootMotionSampleContext {
	EcsRootMotionSamplerFn sampler = nullptr;
	void* userData = nullptr;
};

struct EcsFrameContext {
	float deltaTime = 0.0f;
	RenderScene* renderScene = nullptr;
	Camera* camera = nullptr;
	const EcsInputSnapshot* input = nullptr;
	const EcsStressTestConfig* stressTest = nullptr;
	PhysicsWorld* physicsWorld = nullptr;
	DirectX::XMFLOAT4 cameraPosition = { 0.0f, 0.0f, 0.0f, 1.0f };
	const EcsCombatFeedbackSettings* combatFeedbackSettings = nullptr;
	EcsRootMotionSampleContext rootMotion = {};
	EcsRenderSubmitFilter renderSubmitFilter = {};
	float physicsRenderInterpolationAlpha = 1.0f;
	bool enableLog = false;
	bool physicsRenderInterpolationEnabled = false;
	EcsEntity projectilePhaseNativePlayer{}; // observation only; ordinary Scene owns this identity
};

enum class EcsSystemPhase {
	PreUpdate,
	Input,
	FixedGameplay,
	Gameplay,
	Animation,
	Transform,
	RenderSubmit,
	PostUpdate,
	Count
};

const char* EcsSystemPhaseName(EcsSystemPhase phase);

struct EcsSystemProfileEntry {
	EcsSystemPhase phase = EcsSystemPhase::PreUpdate;
	const char* name = nullptr;
	double lastMilliseconds = 0.0;
};

class EcsCommandBuffer {
public:
	void DestroyEntity(EcsEntity entity);
	void SpawnPrefab(const EcsPrefabDesc& prefab);
	void Flush(EcsWorld& world);
	void Clear();
	size_t GetPendingCommandCount() const;

private:
	struct Command {
		enum class Type {
			DestroyEntity,
			SpawnPrefab
		};

		Type type = Type::DestroyEntity;
		EcsEntity entity = {};
		EcsPrefabDesc prefab = {};
	};

	std::vector<Command> mCommands;
};

using EcsSystemFn = void (*)(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer& commandBuffer);

class EcsSystemScheduler {
public:
	void Clear();
	void RegisterSystem(EcsSystemPhase phase, const char* name, EcsSystemFn fn);
	void Run(EcsWorld& world, const EcsFrameContext& context);
	void RunRange(EcsWorld& world, const EcsFrameContext& context, EcsSystemPhase firstPhase, EcsSystemPhase lastPhase, bool resetProfile = true);
	size_t GetSystemCount() const { return mSystems.size(); }

	void BeginIsolatedTestWorld() { Clear(); mIsolatedTestWorld = true; }
	bool IsIsolatedTestWorld() const { return mIsolatedTestWorld; }
	std::vector<std::string> GetRegisteredSystemNames() const;
	const std::vector<EcsSystemProfileEntry>& GetLastProfile() const { return mLastProfile; }

private:
	struct SystemEntry {
		EcsSystemPhase phase = EcsSystemPhase::PreUpdate;
		const char* name = nullptr;
		EcsSystemFn fn = nullptr;
	};

	std::vector<SystemEntry> mSystems;
	bool mIsolatedTestWorld = false;
	std::vector<EcsSystemProfileEntry> mLastProfile;
};

void RegisterDefaultEcsSystems(EcsSystemScheduler& scheduler);
void RegisterSandboxEcsSystems(EcsSystemScheduler& scheduler);
void RegisterAiNativeTestWorldSystems(EcsSystemScheduler& scheduler);
