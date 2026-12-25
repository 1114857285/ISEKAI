/*
Static world visual layer.
Separates non-interactive scenery from ECS gameplay/interact state.
Focus: gameplay-facing rendering performance.
*/

#pragma once

#include "GameplayTestLevel.h"
#include "RenderScene.h"
#include "StaticWorldGpuBatchLayout.h"
#include "ViewFrustumCulling.h"

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum StaticWorldInstanceFlags : uint32_t {
	StaticWorldInstance_VisualOnly = 1u << 0,
	StaticWorldInstance_HasCollisionProxy = 1u << 1,
	StaticWorldInstance_EditorSelectable = 1u << 2,
	StaticWorldInstance_HiddenInGame = 1u << 3
};

struct StaticWorldAabb {
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
};

struct StaticWorldInstance {
	uint32_t instanceId = 0;
	PrimitiveMeshKind meshKind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	uint32_t materialFlags = 0;
	float textureTiling = 1.0f;
	StaticWorldAabb bounds = {};
	uint32_t chunkId = 0;
	uint32_t flags = StaticWorldInstance_VisualOnly;
	uint32_t collisionProxyId = UINT32_MAX;
	std::string sourceSceneTag;
	std::string debugCategory;
	std::string debugName;
};

struct StaticWorldBatch {
	PrimitiveMeshKind meshKind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	uint32_t chunkId = 0;
	uint32_t firstInstance = 0;
	uint32_t instanceCount = 0;
};

struct StaticWorldChunk {
	uint32_t chunkId = 0;
	StaticWorldAabb bounds = {};
	uint32_t firstBatch = 0;
	uint32_t batchCount = 0;
	bool visible = true;
};

struct StaticWorldLayerStats {
	bool enabled = false;
	bool built = false;
	size_t instances = 0;
	size_t chunks = 0;
	size_t batches = 0;
	size_t drawCalls = 0;
	size_t submissionsToRenderScene = 0;
	size_t frustumCulled = 0;
	size_t uploadBytesEstimate = 0;
	double buildMs = 0.0;
	double submitMs = 0.0;
	size_t legacyStaticEntitiesSkipped = 0;
	size_t terrainSurfaceSkipped = 0;
	size_t terrainSurfaceMerged = 0;
};

class StaticWorldLayer {
public:
	void Clear();
	void BuildFromGameplayStaticVisuals(const std::vector<GameplayStaticVisualDesc>& visuals, const char* sourceSceneTag);
	void Submit(RenderScene& renderScene);
	void Submit(RenderScene& renderScene, const StaticWorldAabb* viewBounds, const ViewFrustumCullData* frustum = nullptr,
		const std::vector<uint8_t>* gpuEligible = nullptr, std::vector<uint8_t>* submittedEligible = nullptr);
	void CollectVisibleSubset(const StaticWorldAabb*, const ViewFrustumCullData*,
		const std::vector<uint32_t>& ordinals, std::vector<RenderSubmission>&) const;
	// Keep unsupported items on the old path. Only each admitted input can
	// be omitted after the candidate draw has been recorded successfully.
	bool PrepareGpuInput(const class PrimitiveRenderer& renderer,
		std::vector<StaticWorldGpuBatch::Item>& items, std::vector<StaticWorldGpuBatch::Bin>& bins,
		std::vector<PrimitiveMeshKind>& meshKinds, std::vector<uint8_t>& eligible) const;

	const StaticWorldLayerStats& GetStats() const { return mStats; }
	bool IsBuilt() const { return mStats.built; }
	bool IsEnabled() const { return mStats.enabled; }
	uint64_t Revision() const { return mRevision; }

private:
	static constexpr uint32_t kDefaultChunkId = 0;

	std::vector<StaticWorldInstance> mInstances;
	std::vector<StaticWorldBatch> mBatches;
	std::vector<StaticWorldChunk> mChunks;
	std::vector<RenderSubmission> mCachedSubmissions;
	std::vector<RenderSubmission> mFilteredSubmissions;
	StaticWorldLayerStats mStats = {};
	uint64_t mRevision = 0;
};

bool StaticWorldLayerEnabled();
bool StaticWorldSkipAllStaticWorld();
