/*
Builds static-world batches only.
Collision proxy merging is intentionally out of scope for D15.2A.
Focus: gameplay-facing static rendering performance.
AI_NAV: AI_NAV_STATIC_WORLD_LAYER AI_NAV_STATIC_BATCHING AI_NAV_PERFORMANCE
*/

#include "StaticWorldLayer.h"
#include "PrimitiveRenderer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <map>
#include <unordered_map>

using namespace DirectX;

namespace {
	using Clock = std::chrono::high_resolution_clock;

	double MsSince(Clock::time_point begin, Clock::time_point end) {
		return std::chrono::duration<double, std::milli>(end - begin).count();
	}

	uint32_t ComputeChunkId(const XMFLOAT3& position) {
		const int chunkX = static_cast<int>(std::floor(position.x / 12.0f));
		const int chunkZ = static_cast<int>(std::floor(position.z / 12.0f));
		return static_cast<uint32_t>((chunkX & 0xFFFF) << 16 | (chunkZ & 0xFFFF));
	}

	StaticWorldAabb MakeBounds(
		const XMFLOAT3& position,
		const XMFLOAT3& scale,
		const XMFLOAT3& rotationEulerRadians) {
		const XMFLOAT3 localHalf = {
			std::fabs(scale.x) * 0.5f,
			std::fabs(scale.y) * 0.5f,
			std::fabs(scale.z) * 0.5f
		};
		const XMMATRIX rotation = XMMatrixRotationRollPitchYaw(
			rotationEulerRadians.x,
			rotationEulerRadians.y,
			rotationEulerRadians.z);
		XMFLOAT3 half = {};
		for (int x = -1; x <= 1; x += 2) {
			for (int y = -1; y <= 1; y += 2) {
				for (int z = -1; z <= 1; z += 2) {
					XMFLOAT3 rotated = {};
					XMStoreFloat3(&rotated, XMVector3TransformNormal(
						XMVectorSet(localHalf.x * static_cast<float>(x), localHalf.y * static_cast<float>(y), localHalf.z * static_cast<float>(z), 0.0f),
						rotation));
					half.x = (std::max)(half.x, std::fabs(rotated.x));
					half.y = (std::max)(half.y, std::fabs(rotated.y));
					half.z = (std::max)(half.z, std::fabs(rotated.z));
				}
			}
		}
		return {
			{ position.x - half.x, position.y - half.y, position.z - half.z },
			{ position.x + half.x, position.y + half.y, position.z + half.z }
		};
	}

	bool StaticWorldAabbIntersects(const StaticWorldAabb& a, const StaticWorldAabb& b) {
		return a.min.x <= b.max.x && a.max.x >= b.min.x &&
			a.min.y <= b.max.y && a.max.y >= b.min.y &&
			a.min.z <= b.max.z && a.max.z >= b.min.z;
	}

	int QuantizeStaticWorldFloat(float value) {
		return static_cast<int>(std::lround(value * 1000.0f));
	}

	struct TerrainSurfaceMaterialKey {
		int kind = 0;
		int scaleX = 0;
		int scaleY = 0;
		int scaleZ = 0;
		int centerY = 0;
		int colorR = 0;
		int colorG = 0;
		int colorB = 0;
		int colorA = 0;
		uint32_t materialFlags = 0;
		int textureTiling = 1000;

		bool operator<(const TerrainSurfaceMaterialKey& other) const {
			if (kind != other.kind) return kind < other.kind;
			if (scaleX != other.scaleX) return scaleX < other.scaleX;
			if (scaleY != other.scaleY) return scaleY < other.scaleY;
			if (scaleZ != other.scaleZ) return scaleZ < other.scaleZ;
			if (centerY != other.centerY) return centerY < other.centerY;
			if (colorR != other.colorR) return colorR < other.colorR;
			if (colorG != other.colorG) return colorG < other.colorG;
			if (colorB != other.colorB) return colorB < other.colorB;
			if (colorA != other.colorA) return colorA < other.colorA;
			if (materialFlags != other.materialFlags) return materialFlags < other.materialFlags;
			return textureTiling < other.textureTiling;
		}
	};

	struct TerrainSurfaceCell {
		const GameplayStaticVisualDesc* visual = nullptr;
		int x = 0;
		int z = 0;
	};

	TerrainSurfaceMaterialKey MakeTerrainSurfaceMaterialKey(const GameplayStaticVisualDesc& visual) {
		TerrainSurfaceMaterialKey key = {};
		key.kind = static_cast<int>(visual.kind);
		key.scaleX = QuantizeStaticWorldFloat(visual.scale.x);
		key.scaleY = QuantizeStaticWorldFloat(visual.scale.y);
		key.scaleZ = QuantizeStaticWorldFloat(visual.scale.z);
		key.centerY = QuantizeStaticWorldFloat(visual.position.y);
		key.colorR = QuantizeStaticWorldFloat(visual.color.x);
		key.colorG = QuantizeStaticWorldFloat(visual.color.y);
		key.colorB = QuantizeStaticWorldFloat(visual.color.z);
		key.colorA = QuantizeStaticWorldFloat(visual.color.w);
		key.materialFlags = visual.materialFlags;
		key.textureTiling = QuantizeStaticWorldFloat(visual.textureTiling);
		return key;
	}

	uint64_t TerrainCellKey(int x, int z) {
		return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) |
			static_cast<uint64_t>(static_cast<uint32_t>(z));
	}

	void AppendStaticWorldInstance(
		std::vector<StaticWorldInstance>& instances,
		PrimitiveMeshKind meshKind,
		const XMFLOAT3& position,
		const XMFLOAT3& scale,
		const XMFLOAT3& rotationEulerRadians,
		const XMFLOAT4& color,
		const std::string& debugName,
		const char* debugCategory,
		const char* sourceSceneTag,
		uint32_t materialFlags = 0,
		float textureTiling = 1.0f) {
		StaticWorldInstance instance = {};
		instance.instanceId = static_cast<uint32_t>(instances.size() + 1);
		instance.meshKind = meshKind;
		instance.position = position;
		instance.scale = scale;
		instance.rotationEulerRadians = rotationEulerRadians;
		instance.color = color;
		instance.materialFlags = materialFlags;
		instance.textureTiling = textureTiling;
		instance.flags = StaticWorldInstance_VisualOnly;
		instance.chunkId = ComputeChunkId(position);
		instance.bounds = MakeBounds(position, scale, rotationEulerRadians);
		instance.sourceSceneTag = sourceSceneTag ? sourceSceneTag : "";
		instance.debugCategory = debugCategory ? debugCategory : "StaticVisual";
		instance.debugName = debugName;
		instances.push_back(instance);
	}

	void AppendMergedTerrainSurfaceGroup(
		std::vector<TerrainSurfaceCell>& cells,
		std::vector<StaticWorldInstance>& instances,
		size_t& mergedCount,
		const char* sourceSceneTag) {
		if (cells.empty()) {
			return;
		}
		std::sort(cells.begin(), cells.end(), [](const TerrainSurfaceCell& a, const TerrainSurfaceCell& b) {
			if (a.z != b.z) {
				return a.z < b.z;
			}
			return a.x < b.x;
		});

		std::unordered_map<uint64_t, size_t> indexByCell;
		indexByCell.reserve(cells.size() * 2);
		for (size_t i = 0; i < cells.size(); ++i) {
			indexByCell[TerrainCellKey(cells[i].x, cells[i].z)] = i;
		}

		std::vector<uint8_t> consumed(cells.size(), 0);
		for (size_t i = 0; i < cells.size(); ++i) {
			if (consumed[i] || !cells[i].visual) {
				continue;
			}
			const GameplayStaticVisualDesc& first = *cells[i].visual;
			int width = 1;
			while (true) {
				const auto found = indexByCell.find(TerrainCellKey(cells[i].x + width, cells[i].z));
				if (found == indexByCell.end() || consumed[found->second]) {
					break;
				}
				++width;
			}

			int depth = 1;
			while (true) {
				bool fullRow = true;
				for (int xOffset = 0; xOffset < width; ++xOffset) {
					const auto found = indexByCell.find(TerrainCellKey(cells[i].x + xOffset, cells[i].z + depth));
					if (found == indexByCell.end() || consumed[found->second]) {
						fullRow = false;
						break;
					}
				}
				if (!fullRow) {
					break;
				}
				++depth;
			}

			for (int zOffset = 0; zOffset < depth; ++zOffset) {
				for (int xOffset = 0; xOffset < width; ++xOffset) {
					const auto found = indexByCell.find(TerrainCellKey(cells[i].x + xOffset, cells[i].z + zOffset));
					if (found != indexByCell.end()) {
						consumed[found->second] = 1;
					}
				}
			}

			const XMFLOAT3 center = {
				first.scale.x * (static_cast<float>(cells[i].x) + (static_cast<float>(width) - 1.0f) * 0.5f),
				first.position.y,
				first.scale.z * (static_cast<float>(cells[i].z) + (static_cast<float>(depth) - 1.0f) * 0.5f)
			};
			const XMFLOAT3 scale = {
				first.scale.x * static_cast<float>(width),
				first.scale.y,
				first.scale.z * static_cast<float>(depth)
			};
			std::string name = first.name.empty() ? "Isekai.TerrainSurface.MergedRect" : first.name;
			if (width > 1 || depth > 1) {
				name += ".MergedRect";
			}
			AppendStaticWorldInstance(
				instances,
				first.kind,
				center,
				scale,
				{ 0.0f, 0.0f, 0.0f },
				first.color,
				name,
				"TerrainSurface",
				sourceSceneTag,
				first.materialFlags,
				first.textureTiling);
			++mergedCount;
		}
	}

	void AppendMergedTerrainSurfaces(
		const std::vector<const GameplayStaticVisualDesc*>& terrainSurfaces,
		std::vector<StaticWorldInstance>& instances,
		size_t& mergedCount,
		const char* sourceSceneTag) {
		if (terrainSurfaces.empty()) {
			return;
		}
		std::map<TerrainSurfaceMaterialKey, std::vector<TerrainSurfaceCell>> cellsByMaterial;
		for (const GameplayStaticVisualDesc* visual : terrainSurfaces) {
			if (!visual || visual->kind != PrimitiveMeshKind::Cube) {
				continue;
			}
			const float tileSize = (std::max)(visual->scale.x, 0.001f);
			TerrainSurfaceCell cell = {};
			cell.visual = visual;
			cell.x = static_cast<int>(std::lround(visual->position.x / tileSize));
			cell.z = static_cast<int>(std::lround(visual->position.z / tileSize));
			cellsByMaterial[MakeTerrainSurfaceMaterialKey(*visual)].push_back(cell);
		}
		for (auto& entry : cellsByMaterial) {
			AppendMergedTerrainSurfaceGroup(entry.second, instances, mergedCount, sourceSceneTag);
		}
	}
}

bool StaticWorldLayerEnabled() {
	return true;
}

bool StaticWorldSkipAllStaticWorld() {
	return false;
}

void StaticWorldLayer::Clear() {
	static uint64_t nextRevision = 0;
	mRevision = ++nextRevision;
	mInstances.clear();
	mBatches.clear();
	mChunks.clear();
	mCachedSubmissions.clear();
	mFilteredSubmissions.clear();
	mStats = {};
	mStats.enabled = StaticWorldLayerEnabled();
}

void StaticWorldLayer::BuildFromGameplayStaticVisuals(const std::vector<GameplayStaticVisualDesc>& visuals, const char* sourceSceneTag) {
	Clear();
	if (!mStats.enabled || visuals.empty() || StaticWorldSkipAllStaticWorld()) {
		mStats.legacyStaticEntitiesSkipped = visuals.size();
		mStats.built = true;
		return;
	}

	const auto begin = Clock::now();
	mInstances.reserve(visuals.size());
	mBatches.reserve(visuals.size());
	mChunks.reserve(4);

	std::vector<const GameplayStaticVisualDesc*> terrainSurfaces;
	terrainSurfaces.reserve(visuals.size());
	for (const GameplayStaticVisualDesc& visual : visuals) {
		if (visual.terrainSurface) {
			terrainSurfaces.push_back(&visual);
			continue;
		}
		AppendStaticWorldInstance(
			mInstances,
			visual.kind,
			visual.position,
			visual.scale,
			visual.rotationEulerRadians,
			visual.color,
			visual.name,
			"StaticVisual",
			sourceSceneTag,
			visual.materialFlags,
			visual.textureTiling);
	}
	mStats.terrainSurfaceSkipped = terrainSurfaces.size();
	AppendMergedTerrainSurfaces(terrainSurfaces, mInstances, mStats.terrainSurfaceMerged, sourceSceneTag);

	for (const StaticWorldInstance& instance : mInstances) {
		StaticWorldBatch* batch = nullptr;
		const uint32_t instanceIndex = static_cast<uint32_t>(&instance - mInstances.data());
		for (StaticWorldBatch& candidate : mBatches) {
			if (candidate.meshKind == instance.meshKind &&
				candidate.chunkId == instance.chunkId &&
				candidate.color.x == instance.color.x &&
				candidate.color.y == instance.color.y &&
				candidate.color.z == instance.color.z &&
				candidate.color.w == instance.color.w) {
				batch = &candidate;
				break;
			}
		}
		if (!batch) {
			StaticWorldBatch newBatch = {};
			newBatch.meshKind = instance.meshKind;
			newBatch.color = instance.color;
			newBatch.chunkId = instance.chunkId;
			newBatch.firstInstance = instanceIndex;
			mBatches.push_back(newBatch);
			batch = &mBatches.back();
		}
		++batch->instanceCount;
	}

	for (const StaticWorldBatch& batch : mBatches) {
		StaticWorldChunk* chunk = nullptr;
		for (StaticWorldChunk& candidate : mChunks) {
			if (candidate.chunkId == batch.chunkId) {
				chunk = &candidate;
				break;
			}
		}
		if (!chunk) {
			StaticWorldChunk newChunk = {};
			newChunk.chunkId = batch.chunkId;
			newChunk.firstBatch = static_cast<uint32_t>(&batch - mBatches.data());
			mChunks.push_back(newChunk);
			chunk = &mChunks.back();
		}
		++chunk->batchCount;
		chunk->visible = true;
	}
	for (StaticWorldChunk& chunk : mChunks) {
		bool initializedBounds = false;
		for (const StaticWorldInstance& instance : mInstances) {
			if (instance.chunkId != chunk.chunkId) {
				continue;
			}
			if (!initializedBounds) {
				chunk.bounds = instance.bounds;
				initializedBounds = true;
			}
			else {
				chunk.bounds.min.x = (std::min)(chunk.bounds.min.x, instance.bounds.min.x);
				chunk.bounds.min.y = (std::min)(chunk.bounds.min.y, instance.bounds.min.y);
				chunk.bounds.min.z = (std::min)(chunk.bounds.min.z, instance.bounds.min.z);
				chunk.bounds.max.x = (std::max)(chunk.bounds.max.x, instance.bounds.max.x);
				chunk.bounds.max.y = (std::max)(chunk.bounds.max.y, instance.bounds.max.y);
				chunk.bounds.max.z = (std::max)(chunk.bounds.max.z, instance.bounds.max.z);
			}
		}
	}

	mStats.instances = mInstances.size();
	mStats.chunks = mChunks.size();
	mStats.batches = mBatches.size();
	mStats.uploadBytesEstimate = mStats.instances * sizeof(XMFLOAT4X4);

	mCachedSubmissions.reserve(mInstances.size());
	for (const StaticWorldInstance& instance : mInstances) {
		RenderSubmission submission = {};
		submission.kind = RenderObjectKind::PrimitiveMesh;
		submission.visible = (instance.flags & StaticWorldInstance_HiddenInGame) == 0;
		submission.debugName = instance.debugName.empty() ? "StaticWorldLayer.Instance" : instance.debugName.c_str();
		submission.primitive.kind = instance.meshKind;
		submission.primitive.baseColor = instance.color;
		submission.primitive.roughness = 0.82f;
		submission.primitive.metallic = 0.0f;
		submission.primitive.materialFlags = instance.materialFlags;
		submission.primitive.textureTiling = instance.textureTiling;
		submission.primitive.visible = submission.visible;
		DirectX::XMStoreFloat4x4(&submission.worldTransform,
			DirectX::XMMatrixScaling(instance.scale.x, instance.scale.y, instance.scale.z) *
			DirectX::XMMatrixRotationRollPitchYaw(
				instance.rotationEulerRadians.x,
				instance.rotationEulerRadians.y,
				instance.rotationEulerRadians.z) *
			DirectX::XMMatrixTranslation(instance.position.x, instance.position.y, instance.position.z));
		mCachedSubmissions.push_back(submission);
	}

	mStats.buildMs = MsSince(begin, Clock::now());
	mStats.built = true;

	std::printf("[StaticWorldLayer] built source=%s instances=%zu terrainSurfaces=%zu mergedTerrain=%zu chunks=%zu batches=%zu bytes~%zu buildMs=%.3f\n",
		sourceSceneTag ? sourceSceneTag : "<unknown>",
		mStats.instances,
		mStats.terrainSurfaceSkipped,
		mStats.terrainSurfaceMerged,
		mStats.chunks,
		mStats.batches,
		mStats.uploadBytesEstimate,
		mStats.buildMs);
}

void StaticWorldLayer::Submit(RenderScene& renderScene) {
	Submit(renderScene, nullptr, nullptr);
}

void StaticWorldLayer::CollectVisibleSubset(const StaticWorldAabb* bounds, const ViewFrustumCullData* frustum,
	const std::vector<uint32_t>& ordinals, std::vector<RenderSubmission>& out) const {
	out.clear();
	if (!mStats.enabled || !mStats.built) return;
	for (const auto i : ordinals) {
		if (i >= mInstances.size() || i >= mCachedSubmissions.size() || !mCachedSubmissions[i].visible) continue;
		const auto& item = mInstances[i].bounds;
		if (bounds && !StaticWorldAabbIntersects(item, *bounds)) continue;
		if (frustum && frustum->valid && !ViewFrustumIntersectsAabb(*frustum, item.min, item.max)) continue;
		out.push_back(mCachedSubmissions[i]);
	}
}

bool StaticWorldLayer::PrepareGpuInput(const PrimitiveRenderer& renderer,
	std::vector<StaticWorldGpuBatch::Item>& items, std::vector<StaticWorldGpuBatch::Bin>& bins,
	std::vector<PrimitiveMeshKind>& meshKinds, std::vector<uint8_t>& eligible) const {
	using namespace StaticWorldGpuBatch;
	items.clear(); bins.clear(); meshKinds.clear(); eligible.clear();
	if (!mStats.enabled || !mStats.built || mInstances.empty() || mInstances.size() > MaxItems ||
		mInstances.size() != mCachedSubmissions.size()) return false;
	// Default material only for now. Color, flags and UV tiling are vertex
	// instance data, not bin keys. Texture overrides deliberately stay legacy.
	struct Group { std::vector<Item> items; uint32_t indexCount = 0; };
	std::map<PrimitiveMeshKind, Group> groups;
	std::vector<uint8_t> cookedEligible(mInstances.size());
	for (std::size_t i = 0; i < mInstances.size(); ++i) {
		const auto& bounds = mInstances[i].bounds;
		if (!(bounds.min.x <= bounds.max.x && bounds.min.y <= bounds.max.y && bounds.min.z <= bounds.max.z)) continue;
		Item item{ bounds.min, 0, bounds.max };
		const auto indexCount = renderer.PackImmutableDefaultMaterial(mCachedSubmissions[i], item.primitive);
		if (!indexCount) continue;
		auto& group = groups[mInstances[i].meshKind];
		if (group.indexCount && group.indexCount != indexCount) return false;
		group.indexCount = indexCount;
		group.items.push_back(item);
		cookedEligible[i] = 1;
	}
	std::vector<Item> cookedItems;
	std::vector<Bin> cookedBins;
	std::vector<PrimitiveMeshKind> kinds;
	cookedItems.reserve(mInstances.size());
	for (auto& [kind, group] : groups) {
		const auto batchId = static_cast<uint32_t>(cookedBins.size());
		Bin bin{ static_cast<uint32_t>(cookedItems.size()), static_cast<uint32_t>(group.items.size()), group.indexCount };
		bin.hasLocalBounds = renderer.GetPrimitiveLocalBounds(kind, bin.localCenter, bin.localExtent) ? 1u : 0u;
		for (auto& item : group.items) {
			item.batch = batchId;
			cookedItems.push_back(item);
		}
		cookedBins.push_back(bin);
		kinds.push_back(kind);
	}
	if (!Validate(cookedItems.data(), cookedItems.size(), cookedBins.data(), cookedBins.size())) return false;
	items.swap(cookedItems); bins.swap(cookedBins); meshKinds.swap(kinds); eligible.swap(cookedEligible);
	return true;
}

void StaticWorldLayer::Submit(RenderScene& renderScene, const StaticWorldAabb* viewBounds, const ViewFrustumCullData* frustum,
	const std::vector<uint8_t>* gpuEligible, std::vector<uint8_t>* submittedEligible) {
	const auto begin = Clock::now();
	mStats.submissionsToRenderScene = 0;
	mStats.drawCalls = 0;
	mStats.frustumCulled = 0;
	if (submittedEligible) submittedEligible->clear();
	const bool recordEligibility = gpuEligible && submittedEligible && gpuEligible->size() == mInstances.size();
	if (!mStats.enabled || !mStats.built || mInstances.empty()) {
		mStats.submitMs = MsSince(begin, Clock::now());
		return;
	}

	if (!viewBounds && (!frustum || !frustum->valid)) {
		renderScene.AppendPrimitiveMeshSubmissions(mCachedSubmissions);
		if (recordEligibility) *submittedEligible = *gpuEligible;
		mStats.submissionsToRenderScene = mCachedSubmissions.size();
		mStats.drawCalls = mBatches.size();
		mStats.submitMs = MsSince(begin, Clock::now());
		return;
	}

	mFilteredSubmissions.clear();
	mFilteredSubmissions.reserve(mCachedSubmissions.size());
	for (size_t i = 0; i < mInstances.size() && i < mCachedSubmissions.size(); ++i) {
		if (viewBounds && !StaticWorldAabbIntersects(mInstances[i].bounds, *viewBounds)) {
			continue;
		}
		if (frustum && frustum->valid &&
			!ViewFrustumIntersectsAabb(*frustum, mInstances[i].bounds.min, mInstances[i].bounds.max)) {
			++mStats.frustumCulled;
			continue;
		}
		mFilteredSubmissions.push_back(mCachedSubmissions[i]);
		if (recordEligibility) submittedEligible->push_back((*gpuEligible)[i]);
	}

	renderScene.AppendPrimitiveMeshSubmissions(mFilteredSubmissions);
	mStats.submissionsToRenderScene = mFilteredSubmissions.size();
	mStats.drawCalls = mBatches.size();
	mStats.submitMs = MsSince(begin, Clock::now());
}
