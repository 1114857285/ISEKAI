/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "GltfPreviewRenderer.h"
#include "RigidSurfaceCutClip.h"
#include "IsekaiSiegeAssetLoadTrace.h"
#include "GltfAuthoredMorphSampling.h"
#include <array>
#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "DxrPixelShader.h"
#include "Material.h"
#include "Mesh.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"
#include "RuntimeEnvironment.h"
#include "ShadowRenderer.h"
#include "UploadManager.h"
#include "FrameResources.h"
#include "ForwardRenderTargets.h"
#include "TransparentDrawQueue.h"
#include "IsekaiVirtualGeometryAssetCatalog.h"
#include "IsekaiVirtualGeometryPlacement.h"
#include "GltfObjectConstantSnapshot.h"
#include "GltfOpaqueSubmissionPlan.h"
#include "GltfFixtureLightingUniforms.h"
#include "IsekaiVirtualGeometryRaster.h"
#include "IsekaiVirtualGeometryOpaqueWallProjection.h"
#include "IsekaiVirtualGeometryReceiverFootprint.h"
#include "IsekaiRigidLegacyDrawPacket.h"
#include "IsekaiMistbankStreetArt.h"
#include "IsekaiCastleGatehouseArt.h"
#include "ViewFrustumCulling.h"
#include "Utils.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <bcrypt.h>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib,"bcrypt.lib")

#ifndef DX12_GLTF_STRESS_TEST
#define DX12_GLTF_STRESS_TEST 1
#endif

#ifndef DX12_GLTF_ALLOW_ENV_PROBES
#define DX12_GLTF_ALLOW_ENV_PROBES 0
#endif

#ifndef DX12_GLTF_GPU_SKIN_PROBE
#define DX12_GLTF_GPU_SKIN_PROBE 0
#endif

#ifndef DX12_GLTF_TEXTURE_LOG
#define DX12_GLTF_TEXTURE_LOG 0
#endif

#ifndef DX12_GLTF_FRAME_LOG
#define DX12_GLTF_FRAME_LOG 0
#endif

#ifndef DX12_GLTF_BOUNDS_LOG
#define DX12_GLTF_BOUNDS_LOG 0
#endif

#ifndef DX12_GLTF_SKIN_DIAG
#define DX12_GLTF_SKIN_DIAG 1
#endif

static constexpr bool kGltfStressTest = DX12_GLTF_STRESS_TEST != 0;
static constexpr bool kGltfAllowEnvProbes = DX12_GLTF_ALLOW_ENV_PROBES != 0;
static constexpr bool kGltfGpuSkinProbe = DX12_GLTF_GPU_SKIN_PROBE != 0;
static constexpr bool kGltfTextureLog = DX12_GLTF_TEXTURE_LOG != 0;
static constexpr bool kGltfFrameLog = DX12_GLTF_FRAME_LOG != 0;
static constexpr bool kGltfBoundsLog = DX12_GLTF_BOUNDS_LOG != 0;
static constexpr bool kGltfSkinDiag = DX12_GLTF_SKIN_DIAG != 0;

enum class GltfPerfSegment {
	NodeAnimation,
	DrawOrder,
	Morph,
	Material,
	Matrix,
	SkinPose,
	BoneUpload,
	DrawSubmit,
	Count
};

struct GltfPerfAccumulator {
	double sums[static_cast<size_t>(GltfPerfSegment::Count)] = {};
	double totalMs = 0.0;
	double elapsedMs = 0.0;
	unsigned int samples = 0;
	LARGE_INTEGER frequency = {};

	GltfPerfAccumulator() {
		QueryPerformanceFrequency(&frequency);
	}

	void Add(GltfPerfSegment segment, const LARGE_INTEGER& begin, const LARGE_INTEGER& end) {
		const size_t index = static_cast<size_t>(segment);
		if (index >= static_cast<size_t>(GltfPerfSegment::Count) || begin.QuadPart == 0 || frequency.QuadPart == 0) {
			return;
		}
		sums[index] += static_cast<double>(end.QuadPart - begin.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
	}

	void EndSample(const LARGE_INTEGER& begin, const LARGE_INTEGER& end, double intervalSeconds) {
		if (begin.QuadPart != 0 && frequency.QuadPart != 0) {
			const double ms = static_cast<double>(end.QuadPart - begin.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
			totalMs += ms;
			elapsedMs += ms;
		}
		++samples;
		const double intervalMs = (std::max)(0.1, intervalSeconds) * 1000.0;
		if (elapsedMs < intervalMs || samples == 0) {
			return;
		}
		const double invSamples = 1.0 / static_cast<double>(samples);
		printf("[PerfRender] gltfAvgMs total=%.3f nodeAnim=%.3f sort=%.3f morph=%.3f material=%.3f matrix=%.3f skinPose=%.3f boneUpload=%.3f drawSubmit=%.3f samples=%u\n",
			totalMs * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::NodeAnimation)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::DrawOrder)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::Morph)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::Material)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::Matrix)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::SkinPose)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::BoneUpload)] * invSamples,
			sums[static_cast<size_t>(GltfPerfSegment::DrawSubmit)] * invSamples,
			samples);
		memset(sums, 0, sizeof(sums));
		totalMs = 0.0;
		elapsedMs = 0.0;
		samples = 0;
	}
};

static bool IsGltfPerfBreakdownEnabled() {
	return DebugSetting_PerfRenderBreakdown();
}

static bool IsGltfBatchAuditEnabled() {
	return DebugSetting_GltfBatchAudit() || IsGltfPerfBreakdownEnabled();
}

static LARGE_INTEGER BeginGltfPerfTimer() {
	LARGE_INTEGER value = {};
	if (IsGltfPerfBreakdownEnabled()) {
		QueryPerformanceCounter(&value);
	}
	return value;
}

static void EndGltfPerfTimer(GltfPerfAccumulator& stats, GltfPerfSegment segment, const LARGE_INTEGER& begin) {
	if (!IsGltfPerfBreakdownEnabled() || begin.QuadPart == 0) {
		return;
	}
	LARGE_INTEGER end = {};
	QueryPerformanceCounter(&end);
	stats.Add(segment, begin, end);
}

struct GltfBatchAuditKey {
	int submeshIndex = -1;
	int materialIndex = -1;
	int alphaMode = 0;
	int skinIndex = -1;
	int hasMorph = 0;
	int sampleTick = 0;
};

struct GltfBatchAuditGroup {
	GltfBatchAuditKey key = {};
	unsigned int count = 0;
};

struct GltfBatchAuditSummary {
	uint32_t assetId = 0;
	unsigned int instanceCount = 0;
	unsigned int itemDraws = 0;
	unsigned int groupCount = 0;
	unsigned int staticCandidates = 0;
	unsigned int skinnedCandidates = 0;
	unsigned int blockedAlpha = 0;
	unsigned int blockedMorph = 0;
	unsigned int blockedSkin = 0;
	unsigned int singleInstanceGroups = 0;
};

static constexpr int kGltfSkinnedInstancedMaxInstances = 511;
static constexpr int kGltfPaletteIndexedFrameRingCount = 3;
static constexpr int kGltfPaletteIndexedBoneCount = 256;
static constexpr int kGltfPaletteIndexedBoneRows = kGltfPaletteIndexedBoneCount * 4;

struct GltfPaletteIndexedInstanceData {
	DirectX::XMFLOAT4X4 modelMatrix;
	DirectX::XMFLOAT4X4 inverseTransposeMatrix;
	uint32_t paletteBaseRow = 0;
	uint32_t flags = 0;
	uint32_t padding0 = 0;
	uint32_t padding1 = 0;
};

struct GltfPaletteIndexedGpuBuffer {
	ID3D12Resource* resource = nullptr;
	GpuResourceHandle handle = {};
	UINT64 capacityBytes = 0;
	D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COPY_DEST;

	void Release(const char* reason) {
		if (resource) {
			ReleaseD3D12ObjectAfterGpuIdle(resource, reason ? reason : "GltfPaletteIndexedGpuBuffer");
			resource = nullptr;
		}
		handle = {};
		capacityBytes = 0;
		state = D3D12_RESOURCE_STATE_COPY_DEST;
	}
};

struct GltfPaletteIndexedFrameBuffers {
	GltfPaletteIndexedGpuBuffer instanceBuffer;
	GltfPaletteIndexedGpuBuffer paletteBuffer;

	void Release(const char* reason) {
		instanceBuffer.Release(reason ? reason : "GltfPaletteIndexedInstanceBuffer");
		paletteBuffer.Release(reason ? reason : "GltfPaletteIndexedPaletteBuffer");
	}
};

static bool GltfBatchAuditKeyEquals(const GltfBatchAuditKey& lhs, const GltfBatchAuditKey& rhs) {
	return lhs.submeshIndex == rhs.submeshIndex &&
		lhs.materialIndex == rhs.materialIndex &&
		lhs.alphaMode == rhs.alphaMode &&
		lhs.skinIndex == rhs.skinIndex &&
		lhs.hasMorph == rhs.hasMorph &&
		lhs.sampleTick == rhs.sampleTick;
}

// Object/tint data is a draw snapshot, not mutable shared Material state.
// Pages remain mapped but previously used ranges are never rewritten before
// their queue fence completes. See Microsoft D3D12 Fence-Based Resource Management.
struct GltfObjectConstantPages {
	struct Page {
		ID3D12Resource* resource = nullptr;
		unsigned char* mapped = nullptr;
		GltfObjectConstantSnapshot::PageState allocation;
	};
	std::vector<Page> pages;
	GltfInstanceTintUploadStats counters;

	D3D12_GPU_VIRTUAL_ADDRESS Reject(const char* reason) {
		++counters.rejectedRecords;
		if (counters.rejectedRecords <= 8) {
			printf("[GLTF] Object/tint snapshot refused: %s pages=%zu/%zu; draw skipped.\n",
				reason, pages.size(), GltfObjectConstantSnapshot::MaxPages);
		}
		return 0;
	}
	D3D12_GPU_VIRTUAL_ADDRESS Upload(const float* matrices, const DirectX::XMFLOAT3& tint) {
		using namespace GltfObjectConstantSnapshot;
		if (!matrices || !IsValidTint(tint.x, tint.y, tint.z)) return Reject("invalid_object_constants");
		const D3D12FrameConnectionStats frame = GetD3D12FrameConnectionStats();
		std::uint64_t nextFence = 0;
		if (frame.deviceRemoved || !NextRetireFence(frame.currentFenceValue, frame.completedFenceValue, nextFence))
			return Reject("invalid_queue_fence");
		Page* target = nullptr;
		std::size_t offset = 0;
		bool recycled = false;
		for (Page& page : pages) {
			if (Reserve(page.allocation, frame.completedFenceValue, nextFence, offset, recycled)) {
				target = &page;
				break;
			}
		}
		if (!target) {
			if (pages.size() >= MaxPages) return Reject("bounded_page_budget_exhausted");
			// Reserve the bounded page table before allocating/mapping a GPU page.
			// Page is trivial; insertion below cannot allocate and leak a mapped resource.
			if (pages.capacity() < MaxPages) {
				try { pages.reserve(MaxPages); }
				catch (...) { return Reject("page_table_allocation_failed"); }
			}
			Page page;
			page.resource = GenConstantBuffer(static_cast<int>(PageBytes), GpuResourceOwnerKind::FeatureOwned,
				"GltfObjectTintSnapshots", L"GLTF Object/Tint Fence Snapshots");
			if (!page.resource) return Reject("page_allocation_failed");
			const D3D12_RANGE noCpuReads = {0, 0};
			const HRESULT mapped = page.resource->Map(0, &noCpuReads, reinterpret_cast<void**>(&page.mapped));
			if (FAILED(mapped) || !page.mapped) {
				DeferredReleaseAndNull(page.resource, "GltfObjectTintSnapshots.MapFailed");
				return Reject("page_map_failed");
			}
			if (!Reserve(page.allocation, frame.completedFenceValue, nextFence, offset, recycled)) {
				page.resource->Unmap(0, nullptr);
				DeferredReleaseAndNull(page.resource, "GltfObjectTintSnapshots.ReservationFailed");
				return Reject("page_reservation_failed");
			}
			pages.push_back(page);
			target = &pages.back();
		}
		Constants snapshot;
		std::memcpy(snapshot.matrices, matrices, sizeof(snapshot.matrices));
		snapshot.tintLinear[0] = tint.x;
		snapshot.tintLinear[1] = tint.y;
		snapshot.tintLinear[2] = tint.z;
		std::memcpy(target->mapped + offset, &snapshot, sizeof(snapshot));
		++counters.uploadedRecords;
		if (recycled) ++counters.recycledPages;
		return target->resource->GetGPUVirtualAddress() + offset;
	}
	GltfInstanceTintUploadStats Stats() const {
		auto result = counters;
		result.pageCount = pages.size();
		result.allocatedBytes = pages.size() * GltfObjectConstantSnapshot::PageBytes;
		return result;
	}
	void Shutdown() {
		for (Page& page : pages) {
			if (page.resource && page.mapped) page.resource->Unmap(0, nullptr);
			page.mapped = nullptr;
			DeferredReleaseAndNull(page.resource, "GltfObjectTintSnapshots.Shutdown");
		}
		pages.clear();
	}
};

// A single DEFAULT buffer per changed placement, not per cut or per pass.
// Unmodified render items keep their immutable authoring buffers.
struct GltfCutGeometry {
	struct Range { UINT first = 0, count = 0; bool replaced = false; };
	std::vector<Range> items;
	RigidSurfaceCut::Snapshot source;
	DirectX::XMFLOAT4X4 world{};
	const SkinedMeshComponent* mesh = nullptr;
	ID3D12Resource* vertices = nullptr;
	D3D12_VERTEX_BUFFER_VIEW view{};
	UINT64 uploadRecording = 0;

	GltfCutGeometry() = default;
	GltfCutGeometry(const GltfCutGeometry&) = delete;
	GltfCutGeometry& operator=(const GltfCutGeometry&) = delete;
	~GltfCutGeometry() { DeferredReleaseAndNull(vertices, "GltfCutGeometry.Vertices"); }

	bool Draw(ID3D12GraphicsCommandList* cmd, size_t i) const {
		const auto range = items[i];
		if (!range.count) return false; // all triangles removed
		cmd->IASetVertexBuffers(0, 1, &view);
		cmd->DrawInstanced(range.count, 1, range.first, 0);
		return true;
	}
};

struct GltfRenderInstancePrivateState {
	std::unique_ptr<GltfCutGeometry> cuts;
	struct AnimationPaletteCacheEntry {
		bool attempted = false;
		bool paletteReady = false;
		int skeletonIndex = -1;
		int clipIndex = -1;
		float sampleTimeKey = -FLT_MAX;
		bool rootMotionRemoveFromPose = false;
		bool rootMotionLockY = true;
		CgltfRuntimeAnimationPaletteResult result;
	};
	std::vector<Mat4UniformBufferData*> matrixCbs;
	std::vector<Mat4UniformBufferData*> boneCbs;
	std::vector<Mat4UniformBufferData*> shadowMatrixCbs;
	std::vector<Mat4UniformBufferData*> shadowBoneCbs;
	struct ShadowConstantSnapshot {
		uint64_t serial = 0;
		D3D12_GPU_VIRTUAL_ADDRESS object = 0;
		D3D12_GPU_VIRTUAL_ADDRESS bones = 0;
	};
	std::vector<ShadowConstantSnapshot> shadowConstantSnapshots;
	std::vector<Mat4UniformBufferData*> sharedSkinBoneCbs;
	std::vector<AnimationPaletteCacheEntry> animationPaletteCache;
	std::vector<size_t> cachedDrawOrder;
	DirectX::XMFLOAT4 cachedDrawOrderCamera = {};
	size_t cachedDrawOrderItemCount = 0;
	bool cachedDrawOrderValid = false;

	void EnsurePerItemConstantBuffers(size_t itemCount) {
		if (matrixCbs.size() >= itemCount) {
			return;
		}
		const size_t oldSize = matrixCbs.size();
		matrixCbs.resize(itemCount, nullptr);
		boneCbs.resize(itemCount, nullptr);
		for (size_t i = oldSize; i < itemCount; ++i) {
			matrixCbs[i] = new Mat4UniformBufferData(4);
			matrixCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewInstanceMatrixCB",
				L"GLTF Preview Instance Matrix Constant Buffer");
			boneCbs[i] = new Mat4UniformBufferData(256);
			boneCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewInstanceBonePaletteCB",
				L"GLTF Preview Instance Bone Palette Constant Buffer");
		}
	}

	void EnsureSharedSkinBoneConstantBuffers(size_t skinCount) {
		if (sharedSkinBoneCbs.size() >= skinCount) {
			return;
		}
		const size_t oldSize = sharedSkinBoneCbs.size();
		sharedSkinBoneCbs.resize(skinCount, nullptr);
		for (size_t i = oldSize; i < skinCount; ++i) {
			sharedSkinBoneCbs[i] = new Mat4UniformBufferData(256);
			sharedSkinBoneCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewSharedSkinBonePaletteCB",
				L"GLTF Preview Shared Skin Bone Palette Constant Buffer");
		}
	}

	void EnsurePerItemShadowConstantBuffers(size_t itemCount) {
		if (shadowMatrixCbs.size() >= itemCount) {
			return;
		}
		const size_t oldSize = shadowMatrixCbs.size();
		shadowMatrixCbs.resize(itemCount, nullptr);
		shadowBoneCbs.resize(itemCount, nullptr);
		shadowConstantSnapshots.resize(itemCount);
		for (size_t i = oldSize; i < itemCount; ++i) {
			shadowMatrixCbs[i] = new Mat4UniformBufferData(1);
			shadowMatrixCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewShadowMatrixCB",
				L"GLTF Preview Shadow Matrix Constant Buffer");
		}
	}

	Mat4UniformBufferData* GetOrCreateShadowBoneBuffer(size_t itemIndex) {
		if (itemIndex >= shadowBoneCbs.size()) return nullptr;
		auto*& buffer = shadowBoneCbs[itemIndex];
		if (!buffer) {
			buffer = new Mat4UniformBufferData(256);
			buffer->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewShadowBonePaletteCB",
				L"GLTF Preview Shadow Bone Palette Constant Buffer");
		}
		return buffer;
	}

	void EnsureAnimationPoseCache(size_t skinCount) {
		if (animationPaletteCache.size() < skinCount) {
			animationPaletteCache.resize(skinCount);
		}
	}

	void Shutdown() {
		for (Mat4UniformBufferData*& cb : matrixCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		matrixCbs.clear();
		for (Mat4UniformBufferData*& cb : boneCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		boneCbs.clear();
		for (Mat4UniformBufferData*& cb : shadowMatrixCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		shadowMatrixCbs.clear();
		for (Mat4UniformBufferData*& cb : shadowBoneCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		shadowBoneCbs.clear();
		shadowConstantSnapshots.clear();
		for (Mat4UniformBufferData*& cb : sharedSkinBoneCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		sharedSkinBoneCbs.clear();
		animationPaletteCache.clear();
		cachedDrawOrder.clear();
		cachedDrawOrderItemCount = 0;
		cachedDrawOrderValid = false;
	}
};

struct GltfSharedNodeAnimationCacheEntry {
	bool valid = false;
	int clipIndex = -1;
	int sampleTick = 0;
	float sampleTime = 0.0f;
	CgltfRuntimeNodeAnimationResult result;
};

struct GltfSharedPaletteCacheEntry {
	bool attempted = false;
	bool paletteReady = false;
	int skinIndex = -1;
	int skeletonIndex = -1;
	int clipIndex = -1;
	int sampleTick = 0;
	float sampleTime = 0.0f;
	bool rootMotionRemoveFromPose = false;
	bool rootMotionLockY = true;
	CgltfRuntimeAnimationPaletteResult result;
};

static GltfRenderInstancePrivateState& EnsureGltfInstancePrivateState(GltfRenderInstanceRuntime& runtime, size_t itemCount) {
	if (!runtime.privateState) {
		runtime.privateState = new GltfRenderInstancePrivateState;
	}
	runtime.privateState->EnsurePerItemConstantBuffers(itemCount);
	return *runtime.privateState;
}

static void ReleaseGltfInstancePrivateState(GltfRenderInstanceRuntime& runtime) {
	if (runtime.privateState) {
		runtime.privateState->Shutdown();
		delete runtime.privateState;
		runtime.privateState = nullptr;
	}
	runtime.animationTime = 0.0f;
	runtime.overrideAnimationTime = false;
	runtime.visible = true;
}

namespace {
namespace Ivg=IsekaiVirtualGeometry;
struct IvgComparisonFile {
	HANDLE value=INVALID_HANDLE_VALUE;
	~IvgComparisonFile() { if (value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
	bool ReadDigest(const std::wstring& source,std::array<std::uint8_t,32>& digest) {
		value=CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
		LARGE_INTEGER size{};
		if (value==INVALID_HANDLE_VALUE||!GetFileSizeEx(value,&size)||size.QuadPart<=0||size.QuadPart>128*1024*1024) return false;
		std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size.QuadPart));
		DWORD got=0;
		return ReadFile(value,bytes.data(),static_cast<DWORD>(bytes.size()),&got,nullptr)&&got==bytes.size()&&
			BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),got,digest.data(),static_cast<ULONG>(digest.size()))==0;
	}
};

std::wstring IvgComparisonInput(const wchar_t* variable,const wchar_t* extension) {
	const auto configured=GetEnvironmentPath(variable);
	if (configured.empty()) return {};
	std::error_code ec;
	const auto root=std::filesystem::canonical(L".codex-work",ec);
	if (ec||_wcsicmp(root.root_name().c_str(),L"C:")==0) return {};
	const auto input=std::filesystem::canonical(configured,ec);
	if (ec||input.extension()!=extension||!std::filesystem::is_regular_file(input,ec)||ec) return {};
	const auto relative=input.lexically_relative(root);
	if (relative.empty()||relative.begin()==relative.end()||*relative.begin()==L"..") return {};
	return input.native();
}

static constexpr std::uint64_t kIvgIndirectCommandBudget=4ull<<20;
static constexpr unsigned kStagedIvgSlots=GltfPreviewRenderer::MaxStagedVirtualGeometryAssets;

const std::wstring& StagedIvgCatalogRoot() {
	static const std::wstring root=[]() -> std::wstring {
		if (GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true)||
			!GetEnvironmentPath(L"DX12_ISEKAI_IVG_COMPARE_ARCHIVE").empty()||
			!GetEnvironmentPath(L"DX12_ISEKAI_IVG_COMPARE_MODEL").empty()||
			!GetEnvironmentPath(L"DX12_ISEKAI_MISTBANK_IVG_ARCHIVE").empty()||
			!GetEnvironmentPath(L"DX12_ISEKAI_GATEHOUSE_IVG_ARCHIVE").empty()) return {};
		return GetEnvironmentPath(L"DX12_ISEKAI_IVG_ASSET_CATALOG");
	}();
	return root;
}

std::atomic_uint gStagedIvgLeases{};
struct StagedIvgLease {
	bool held{};
	StagedIvgLease()=default;
	StagedIvgLease(const StagedIvgLease&)=delete;
	StagedIvgLease& operator=(const StagedIvgLease&)=delete;
	~StagedIvgLease() { if (held) gStagedIvgLeases.fetch_sub(1,std::memory_order_relaxed); }
	bool TryAcquire() {
		auto n=gStagedIvgLeases.load(std::memory_order_relaxed);
		while (n<kStagedIvgSlots) {
			if (gStagedIvgLeases.compare_exchange_weak(n,n+1,std::memory_order_relaxed)) return held=true;
		}
		return false;
	}
};

struct GltfIvgPlacement {
	Ivg::GeometryGpuDrawFrame frame{};
	Ivg::StreamFrameView selectedPages{};
	Ivg::VisibilityGpuResult selectedVisibility{};
	GltfRenderInstanceDesc instance{};
	ForwardRenderTargetLayout layout{};
	GltfVirtualGeometryPrep pass{};
	DirectX::XMFLOAT4X4 cullView{},cullProjection{};
	std::array<DirectX::XMFLOAT4X4,kMaxShadowCascades> cullShadow{};
	std::uint32_t cullCascadeCount{};
	D3D12_GPU_VIRTUAL_ADDRESS colorObject{},shadowObject{};
	struct DrawUse { std::uint64_t serial{};unsigned cascades{};bool opaque{};std::uint32_t resident{},pinned{},priorGpuRequests{};std::uint64_t uploadsRecorded{};bool flatResidentLeaf{};unsigned opaqueWalls{},receiverMask{},legacyRecordingSkipped{},batchedLegacyShadows{},batchedLegacyColorRuns{}; };
	struct PlacementUse { DrawUse draw{}; std::uint64_t instanceKey{}; };
	std::array<PlacementUse,32> drawUses{};
	std::uint64_t lastReceiptLog{};
	bool statisticsViewsBound{};
	DirectX::XMFLOAT4X4 wallProjection{};
	DirectX::XMFLOAT3 wallEye{};
	int wallWidth{},wallHeight{};
	Ivg::OpaqueWallConstants wallPlanes{};
	const Ivg::OpaqueWallConstants* wallsThisFrame{};
	struct ReceiverKey {
		DirectX::XMFLOAT4X4 model,view,projection;
		std::array<DirectX::XMFLOAT4X4,3> sun;
		float normalOffset,texel;
	} receiverKey{};
	Ivg::ReceiverCullConstants receiverPlanes{};
	const Ivg::ReceiverCullConstants* receiversThisFrame{};
	Ivg::VisibilityCullUnion exactCommandClipThisFrame{};
	bool receiverCached{},exactCommandClipReady{},lastCommandReuseHit{};
	unsigned initialCommandReuseLogs{};
};

struct GltfIvgCandidate {
	StagedIvgLease stagedLease; // Released after this candidate's owned GPU objects are retired.
	std::wstring stagedSource;
	Ivg::GeometryStream stream;
	// A placement never owns archive pages, materials, a hierarchy, or a PSO.
	Ivg::StreamFrameView sharedPages{};
	unsigned placementLanes=1;
	std::array<GltfIvgPlacement,Ivg::MaxPlacementLanes> placements{};
	Ivg::GeometryGpuVisibility visibility;
	Ivg::GeometryGpuDraw draw;
	struct ShadowReplay {
		Ivg::GeometryGpuDraw draw;
		Ivg::GeometryGpuDrawFrame frame{};
		struct Use {
			std::uint64_t recording{};
			unsigned cascades{};
			std::array<D3D12_GPU_VIRTUAL_ADDRESS,3> liveLight{};
			std::array<SIZE_T,3> liveDsv{};
			Ivg::GeometryGpuDrawReceipt live{},audit{};
		};
		std::array<Use,32> uses{};
		bool initialized{},failed{};
	};
	std::unique_ptr<ShadowReplay> shadowReplay;
	IsekaiRigidLegacyDrawPacket legacyShadow;
	bool batchLegacyFallback{},legacyShadowAttempted{};
	IsekaiRigidLegacyDrawPacket legacyColor;
	struct LegacyColorRun {
		Material* material{};
		UINT first{},count{};
	};
	struct LegacyColorBinding {
		ID3D12PipelineState* pipeline{};
		ID3D12RootSignature* root{};
		ID3D12DescriptorHeap* heap{};
		D3D12_GPU_VIRTUAL_ADDRESS materialConstant{};
		D3D12_GPU_DESCRIPTOR_HANDLE textures{};
	};
	std::vector<LegacyColorRun> legacyColorRuns;
	std::vector<LegacyColorBinding> legacyColorBindings; // Overwritten before use in each recording.
	bool batchLegacyColor{},legacyColorAttempted{};
	bool diagnosticCommands{},meshCommands{},amplifiedCommands{},negativeCommandBudget{};
	Ivg::GeometryRaster raster;
	bool receiverAuditReported{};
	std::uint64_t asset{};
	std::uint32_t priorGpuRequests{};
	bool drawCreated{},rasterReady{},rejected{},reported{},earlyCull{},sparsePageWork{},separateViewWork{},inheritViews{},nodeQueue{},rootTraversal{},residentTraversalReported{},viewStatistics{},viewTiming{};
	bool flatResidentLeaf{},flatResidentReported{};
	Ivg::ColorVariant colorVariant{};
	bool colorOccluders{},opaqueWallsReported{};
	bool receiverFootprint{},receiverReported{};
};

static void ObserveMistbankShadowReplay(GltfIvgCandidate& c,const Ivg::GeometryGpuDrawReceipt& receipt,bool unrestricted) {
	if (!c.shadowReplay||!receipt.recording) return;
	auto& use=c.shadowReplay->uses[receipt.recording%c.shadowReplay->uses.size()];
	if (use.recording!=receipt.recording) return;
	(unrestricted?use.audit:use.live)=receipt;
	if (!use.live.recording||!use.audit.recording) return;
	const auto& primary=c.placements[0];
	const auto& live=primary.drawUses[receipt.recording%primary.drawUses.size()].draw;
	const auto& a=use.live;
	const auto& b=use.audit;
	if (a.fence&&a.fence==b.fence&&a.recording==b.recording&&live.serial==a.recording&&
		!a.legacy&&!b.legacy&&live.receiverMask&&live.cascades==0x7&&use.cascades==0x7&&a.commandViews==4&&b.commandViews==4) {
		const auto& x=a.commandWork;
		const auto& y=b.commandWork;
		std::printf("[MistbankIvgShadowReplay] recording=%llu fence=%llu liveLegacy=0 auditLegacy=0 liveCascades=0x7 auditCascades=0x7 liveTriangles=%u/%u/%u/%u auditTriangles=%u/%u/%u/%u\n",
			static_cast<unsigned long long>(a.recording),static_cast<unsigned long long>(a.fence),
			x[0].triangles,x[1].triangles,x[2].triangles,x[3].triangles,y[0].triangles,y[1].triangles,y[2].triangles,y[3].triangles);
		std::printf("[MistbankIvgShadowReplay] work recording=%llu fence=%llu receiver=0x%x liveBlocks=%u/%u/%u/%u auditBlocks=%u/%u/%u/%u\n",
			static_cast<unsigned long long>(a.recording),static_cast<unsigned long long>(a.fence),live.receiverMask,
			x[0].commands,x[1].commands,x[2].commands,x[3].commands,y[0].commands,y[1].commands,y[2].commands,y[3].commands);
	} else {
		std::printf("[MistbankIvgShadowReplay] status=incomplete recording=%llu liveFence=%llu auditFence=%llu liveLegacy=%d auditLegacy=%d liveCascades=0x%x auditCascades=0x%x liveViews=%u auditViews=%u\n",
			static_cast<unsigned long long>(a.recording),static_cast<unsigned long long>(a.fence),static_cast<unsigned long long>(b.fence),
			a.legacy?1:0,b.legacy?1:0,live.serial==a.recording?live.cascades:0u,use.cascades,a.commandViews,b.commandViews);
	}
	use={};
}

static Ivg::VisibilitySidePlanes MakeIvgSidePlanes(const DirectX::XMMATRIX& clip,const DirectX::XMMATRIX& magnitude) {
	using namespace DirectX;
	XMFLOAT4X4 m{},a{};
	XMStoreFloat4x4(&m,clip);
	XMStoreFloat4x4(&a,magnitude);
	Ivg::VisibilitySidePlanes sides{};
	for (unsigned i=0;i<4;++i) {
		sides.sides[0][i]=m.m[i][3]+m.m[i][0];sides.sides[1][i]=m.m[i][3]-m.m[i][0];
		sides.sides[2][i]=m.m[i][3]+m.m[i][1];sides.sides[3][i]=m.m[i][3]-m.m[i][1];
		sides.roundoffX[i]=a.m[i][3]+a.m[i][0];sides.roundoffY[i]=a.m[i][3]+a.m[i][1];
	}
	return sides;
}

static DirectX::XMMATRIX IvgMatrixAbs(DirectX::XMMATRIX m) {
	for (auto& row:m.r) row=DirectX::XMVectorAbs(row);
	return m;
}

static bool MakeIvgCullUnion(GltfIvgPlacement& candidate,const RenderFrameContext& ctx,
	const DirectX::XMFLOAT4X4& model,Ivg::VisibilityCullUnion& set) {
	using namespace DirectX;
	if (!ctx.shadowFrameConstantsCpu||!ctx.camera||!ctx.projection||!ctx.shadowsEnabled) return false;
	const auto& shadow=*ctx.shadowFrameConstantsCpu;
	const float count=shadow.cascadeParams.x;
	if (!(count>=1&&count<=kMaxShadowCascades&&std::floor(count)==count)) return false;
	static_assert(Ivg::VisibilityCullUnion::MaxViews==kMaxShadowCascades+1);
	candidate.cullCascadeCount=static_cast<std::uint32_t>(count);
	set.header[0]=candidate.cullCascadeCount+1;
	const auto m=XMLoadFloat4x4(&model),v=ctx.camera->mViewMatrix,p=*ctx.projection;
	const auto ma=IvgMatrixAbs(m);
	XMStoreFloat4x4(&candidate.cullView,v);
	XMStoreFloat4x4(&candidate.cullProjection,p);
	set.views[0]=MakeIvgSidePlanes(m*v*p,ma*IvgMatrixAbs(v)*IvgMatrixAbs(p));
	for (unsigned i=0;i<candidate.cullCascadeCount;++i) {
		candidate.cullShadow[i]=shadow.lightViewProjection[i];
		const auto s=XMLoadFloat4x4(&candidate.cullShadow[i]);
		set.views[i+1]=MakeIvgSidePlanes(m*s,ma*IvgMatrixAbs(s));
	}
	return true;
}

static bool MatchesIvgCullColor(const GltfIvgPlacement& c,const RenderFrameContext& ctx,bool earlyCull) {
	if (!earlyCull) return true;
	if (!ctx.camera||!ctx.projection) return false;
	DirectX::XMFLOAT4X4 v{},p{};
	DirectX::XMStoreFloat4x4(&v,ctx.camera->mViewMatrix);
	DirectX::XMStoreFloat4x4(&p,*ctx.projection);
	return std::memcmp(&v,&c.cullView,sizeof(v))==0&&std::memcmp(&p,&c.cullProjection,sizeof(p))==0;
}

static bool MatchesIvgSunView(const GltfIvgPlacement& c,const ShadowRenderContext& ctx) {
	return ctx.lightViewProjection&&ctx.cascadeIndex<c.cullCascadeCount&&
		std::memcmp(ctx.lightViewProjection,&c.cullShadow[ctx.cascadeIndex],sizeof(c.cullShadow[0]))==0;
}

// Only requested by non-scoring view statistics. Preserve float round-trip
// precision and submit no additional rendering work to measure the footprint.
static void TraceIvgReceiverInputs(const GltfIvgPlacement& c,const RenderFrameContext& ctx,
	const DirectX::XMFLOAT4X4& model) {
	const auto recording=static_cast<unsigned long long>(GetD3D12CommandRecordingSerial());
	const auto& shadow=*ctx.shadowFrameConstantsCpu;
	std::printf("[IVGReceiver] recording=%llu cascades=%u texel=%.9g filter=%.9g terrainNormalOffset=%.9g\n",
		recording,c.cullCascadeCount,shadow.shadowParams.z,shadow.shadowParams.w,shadow.cascadeParams.z);
	const auto emit=[recording](const char* name,unsigned index,const DirectX::XMFLOAT4X4& m) {
		std::printf("[IVGReceiver] recording=%llu matrix=%s index=%u values=%.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",
			recording,name,index,m._11,m._12,m._13,m._14,m._21,m._22,m._23,m._24,
			m._31,m._32,m._33,m._34,m._41,m._42,m._43,m._44);
	};
	emit("model",0,model);
	emit("view",0,c.cullView);
	emit("projection",0,c.cullProjection);
	for (unsigned i=0;i<c.cullCascadeCount;++i) emit("sun",i,c.cullShadow[i]);
}
}

struct GltfPreviewRendererState {
	// A render-only, single-clip scene take. World-space animation is
	// authoritative and must not borrow character-preview preferences.
	bool bakedSceneTake = false;
	bool authoredMorphCorrections = false;
	int authoredMorphTracePrimitive = -1;
	GltfAuthoredMorphWeights authoredMorphDefaults;
	bool rigidShadowBoundsChecked = false;
	GltfPreviewModelBounds rigidShadowBounds;
	std::vector<GltfPreviewModelBounds> rigidDrawItemBounds;
	struct FixtureDxrPipeline {
		const Material* material;
		ForwardRenderTargetLayout layout;
		ID3D12PipelineState* pipeline;
	};
	std::vector<FixtureDxrPipeline> fixtureDxrPipelines;
	SkinedMeshComponent* mesh = nullptr;
	Material* fallbackMaterial = nullptr;
	std::vector<Material*> materials;
	std::vector<ID3D12Resource*> sharedMaterialTextures;
	Material* instancedFallbackMaterial = nullptr;
	std::vector<Material*> instancedMaterials;
	Material* paletteInstancedFallbackMaterial = nullptr;
	std::vector<Material*> paletteInstancedMaterials;
	GltfRenderInstanceRuntime defaultRuntime;
	GltfObjectConstantPages objectConstantPages;
	std::vector<GltfSharedNodeAnimationCacheEntry> sharedNodeAnimationCache;
	std::vector<GltfSharedPaletteCacheEntry> sharedPaletteCache;
	GltfForward::OpaqueSubmissionPlan rigidOpaqueForwardPlan;
	std::vector<Mat4UniformBufferData*> instancedMatrixCbs;
	std::vector<Mat4UniformBufferData*> instancedBoneCbs;
	GltfPaletteIndexedFrameBuffers paletteIndexedFrameBuffers[kGltfPaletteIndexedFrameRingCount];
	size_t paletteIndexedFrameCursor = 0;
	ID3D12RootSignature* shadowRootSignature = nullptr;
	ID3D12PipelineState* shadowPipelineState = nullptr;
	Mat4UniformBufferData* rigidIdentityBones = nullptr;
	DXGI_FORMAT shadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	int shadowDepthBias = 0;
	float shadowSlopeScaledDepthBias = 0.0f;
	std::unique_ptr<GltfIvgCandidate> ivg;

	bool IsReady() const {
		return mesh && !mesh->mSubMeshes.empty() && fallbackMaterial;
	}

	D3D12_GPU_VIRTUAL_ADDRESS EnsureRigidIdentityBones(const DirectX::XMFLOAT4X4& identity) {
		if (!rigidIdentityBones) {
			rigidIdentityBones = new Mat4UniformBufferData(256);
			rigidIdentityBones->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewRigidIdentityPaletteCB", L"GLTF Preview Shared Rigid Identity Palette");
			for (int i = 0; i < 256; ++i) rigidIdentityBones->SetMat4(i, &identity);
		}
		// No writes after the initial upload; forward and shadow command lists
		// can safely bind the same bytes while earlier frames are still in flight.
		if (!rigidIdentityBones->mResource) rigidIdentityBones->UpdateGPUData();
		return rigidIdentityBones->mResource ? rigidIdentityBones->mResource->GetGPUVirtualAddress() : 0;
	}

	Material* ResolveMaterial(const SkinedMeshRenderItem& item) const {
		if (item.mMaterialIndex >= 0 &&
			item.mMaterialIndex < static_cast<int>(materials.size()) &&
			materials[item.mMaterialIndex]) {
			return materials[item.mMaterialIndex];
		}
		return fallbackMaterial;
	}

	Material* ResolveInstancedMaterial(const SkinedMeshRenderItem& item) const {
		if (item.mMaterialIndex >= 0 &&
			item.mMaterialIndex < static_cast<int>(instancedMaterials.size()) &&
			instancedMaterials[item.mMaterialIndex]) {
			return instancedMaterials[item.mMaterialIndex];
		}
		return instancedFallbackMaterial;
	}

	Material* ResolvePaletteInstancedMaterial(const SkinedMeshRenderItem& item) const {
		if (item.mMaterialIndex >= 0 &&
			item.mMaterialIndex < static_cast<int>(paletteInstancedMaterials.size()) &&
			paletteInstancedMaterials[item.mMaterialIndex]) {
			return paletteInstancedMaterials[item.mMaterialIndex];
		}
		return paletteInstancedFallbackMaterial;
	}

	void EnsureInstancedConstantBuffers(size_t groupCount) {
		if (instancedMatrixCbs.size() >= groupCount) {
			return;
		}
		const size_t oldSize = instancedMatrixCbs.size();
		instancedMatrixCbs.resize(groupCount, nullptr);
		instancedBoneCbs.resize(groupCount, nullptr);
		for (size_t i = oldSize; i < groupCount; ++i) {
			instancedMatrixCbs[i] = new Mat4UniformBufferData(1024);
			instancedMatrixCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewInstancedMatrixCB",
				L"GLTF Preview Instanced Matrix Constant Buffer");
			instancedBoneCbs[i] = new Mat4UniformBufferData(256);
			instancedBoneCbs[i]->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
				"GltfPreviewInstancedBonePaletteCB",
				L"GLTF Preview Instanced Bone Palette Constant Buffer");
		}
	}

	void Shutdown() {
		ivg.reset();
		for (auto& entry : fixtureDxrPipelines) DeferredReleaseAndNull(entry.pipeline, "GLTF.FixtureDXR.PSO");
		fixtureDxrPipelines.clear();
		objectConstantPages.Shutdown();
		DeleteSkinedMeshComponentCpu(mesh);
		DeleteMaterialListCpu(paletteInstancedMaterials, paletteInstancedFallbackMaterial);
		DeleteMaterialCpu(paletteInstancedFallbackMaterial);
		DeleteMaterialListCpu(instancedMaterials, instancedFallbackMaterial);
		DeleteMaterialCpu(instancedFallbackMaterial);
		DeleteMaterialListCpu(materials, fallbackMaterial);
		DeleteMaterialCpu(fallbackMaterial);
		for (ID3D12Resource*& texture : sharedMaterialTextures) {
			DeferredReleaseAndNull(texture, "GltfPreviewRenderer.SharedMaterialTexture");
		}
		sharedMaterialTextures.clear();
		ReleaseGltfInstancePrivateState(defaultRuntime);
		for (Mat4UniformBufferData*& cb : instancedMatrixCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		instancedMatrixCbs.clear();
		for (Mat4UniformBufferData*& cb : instancedBoneCbs) {
			DeleteMat4UniformBufferCpu(cb);
		}
		instancedBoneCbs.clear();
		sharedNodeAnimationCache.clear();
		sharedPaletteCache.clear();
		authoredMorphDefaults.clear();
		authoredMorphTracePrimitive = -1;
		for (int i = 0; i < kGltfPaletteIndexedFrameRingCount; ++i) {
			paletteIndexedFrameBuffers[i].Release("GltfPreviewRenderer.Shutdown.PaletteIndexedBuffers");
		}
		paletteIndexedFrameCursor = 0;
		DeleteMat4UniformBufferCpu(rigidIdentityBones);
		DeferredReleaseAndNull(shadowPipelineState, "GltfPreviewRenderer.ShadowPSO");
		DeferredReleaseAndNull(shadowRootSignature, "GltfPreviewRenderer.ShadowRootSignature");
		shadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
		shadowDepthBias = 0;
		shadowSlopeScaledDepthBias = 0.0f;
	}
};

namespace {
struct GltfFixtureDxrShaders {
	Microsoft::WRL::ComPtr<IDxcBlob> vertex, pixel;
};

const GltfFixtureDxrShaders& FixtureDxrShaders() {
	static const auto result = [] {
		GltfFixtureDxrShaders shaders;
		shaders.vertex = DxrPixelShader::Compile(L"Res/skinned_pbr_vs.hlsl", L"vs_6_5");
		shaders.pixel = DxrPixelShader::Compile(L"Res/gltf_pbr_ps.hlsl", L"ps_6_5", true);
		if (!shaders.vertex || !shaders.pixel) printf("[Greenfall.DXR] Raster fallback: DXIL shaders unavailable.\n");
		return shaders;
	}();
	return result;
}

bool IsFixtureDxrInstance(const RenderFrameContext& ctx, const GltfRenderInstanceDesc& desc) {
	if (!ctx.fixtureDxrTlas || ctx.fixtureDxrLightIndex >= RenderFrameContext::kMaxPointLights ||
		desc.animationPlayback.valid || desc.ik.enabled || desc.ragdoll.enabled || desc.cloth.enabled ||
		desc.rootMotion.removeFromPose) return false;
	const auto& lo = ctx.fixtureRoomMin[ctx.fixtureDxrLightIndex];
	const auto& hi = ctx.fixtureRoomMax[ctx.fixtureDxrLightIndex];
	const auto& world = desc.worldTransform;
	// This only limits which submissions need a DXIL draw. Receiver polygons
	// still use the authored room union in the shader, and never this guard.
	return world._41 >= lo.x - 2.0f && world._41 <= hi.x + 2.0f &&
		world._43 >= lo.z - 2.0f && world._43 <= hi.z + 2.0f;
}

ID3D12PipelineState* GetFixtureDxrPipeline(GltfPreviewRendererState& state, const Material& material,
	DXGI_FORMAT color, DXGI_FORMAT depth, DXGI_FORMAT indirect) {
	const auto layout = ForwardRenderTargetLayout::Make(color, depth, indirect);
	for (const auto& entry : state.fixtureDxrPipelines)
		if (entry.material == &material && entry.layout == layout) return entry.pipeline;
	const auto& shaders = FixtureDxrShaders();
	if (!shaders.vertex || !shaders.pixel) return nullptr;
	GPUProgram program;
	program.mVertexShader = { shaders.vertex->GetBufferPointer(), shaders.vertex->GetBufferSize() };
	program.mFragmentShader = { shaders.pixel->GetBufferPointer(), shaders.pixel->GetBufferSize() };
	auto* pipeline = GenPipelineStateObject3(Material::mRootSignature, &program, material.mD3D12_PRIMITIVE_TOPOLOGY_TYPE,
		material.mbEnableDepthTest, material.mbEnableWriteDepth, color, material.mD3D12_CULL_MODE,
		material.mFrontCounterClockwise, false, indirect, depth);
	state.fixtureDxrPipelines.push_back({ &material, layout, pipeline });
	if (!pipeline) printf("[Greenfall.DXR] Raster fallback: fixture PSO creation failed.\n");
	return pipeline;
}
} // namespace

bool GltfPreviewRenderer::PrepareFixtureDxrShaders() {
	if (!DxrStaticScene::QueryCapabilities(GetDirect3DDevice()).SupportsInlineQueries()) return false;
	const auto& shaders = FixtureDxrShaders();
	return shaders.vertex && shaders.pixel;
}

static D3D12_DEPTH_STENCIL_DESC MakeGltfShadowDepthStencilDesc() {
	D3D12_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	depth.StencilEnable = FALSE;
	return depth;
}

static D3D12_RASTERIZER_DESC MakeGltfShadowRasterizerDesc(int depthBias, float slopeScaledDepthBias) {
	D3D12_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D12_FILL_MODE_SOLID;
	raster.CullMode = D3D12_CULL_MODE_NONE;
	raster.FrontCounterClockwise = TRUE;
	raster.DepthBias = depthBias;
	raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	raster.SlopeScaledDepthBias = slopeScaledDepthBias;
	raster.DepthClipEnable = TRUE;
	raster.MultisampleEnable = FALSE;
	raster.AntialiasedLineEnable = FALSE;
	raster.ForcedSampleCount = 0;
	raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
	return raster;
}

static D3D12_BLEND_DESC MakeGltfShadowBlendDesc() {
	D3D12_BLEND_DESC blend = {};
	blend.AlphaToCoverageEnable = FALSE;
	blend.IndependentBlendEnable = FALSE;
	D3D12_RENDER_TARGET_BLEND_DESC rt = {};
	rt.BlendEnable = FALSE;
	rt.LogicOpEnable = FALSE;
	rt.SrcBlend = D3D12_BLEND_ONE;
	rt.DestBlend = D3D12_BLEND_ZERO;
	rt.BlendOp = D3D12_BLEND_OP_ADD;
	rt.SrcBlendAlpha = D3D12_BLEND_ONE;
	rt.DestBlendAlpha = D3D12_BLEND_ZERO;
	rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	rt.LogicOp = D3D12_LOGIC_OP_NOOP;
	rt.RenderTargetWriteMask = 0;
	for (int i = 0; i < 8; ++i) {
		blend.RenderTarget[i] = rt;
	}
	return blend;
}

static ID3D12RootSignature* CreateGltfShadowRootSignature(bool virtualGeometry=false,bool meshShader=false,bool amplifyMesh=false) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_ROOT_PARAMETER rootParameters[5] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[0].Descriptor.ShaderRegister = 0;
	rootParameters[0].Descriptor.RegisterSpace = 0;
	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[1].Descriptor.ShaderRegister = 1;
	rootParameters[1].Descriptor.RegisterSpace = 0;
	rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[2].Descriptor.ShaderRegister = 2;
	rootParameters[2].Descriptor.RegisterSpace = 0;
	rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[3].Descriptor.ShaderRegister = 18;
	rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[4].Constants = {8,0,2};
	if (meshShader) {
		for (auto& p:rootParameters) p.ShaderVisibility=D3D12_SHADER_VISIBILITY_MESH;
		rootParameters[4].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
		rootParameters[4].Descriptor={19,0};
		if (amplifyMesh) {
			for (UINT index:{0u,1u,3u}) rootParameters[index].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
			rootParameters[4].ShaderVisibility=D3D12_SHADER_VISIBILITY_AMPLIFICATION;
		}
	}

	D3D12_ROOT_SIGNATURE_DESC desc = {};
	desc.NumParameters = virtualGeometry ? _countof(rootParameters) : 3;
	desc.pParameters = rootParameters;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS;
	if (!meshShader) desc.Flags|=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	ID3DBlob* signature = nullptr;
	ID3DBlob* error = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
	if (FAILED(hr)) {
		if (error) {
			printf("[GltfPreviewRenderer] Shadow root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
			error->Release();
		}
		return nullptr;
	}
	if (error) {
		error->Release();
	}
	ID3D12RootSignature* rootSignature = nullptr;
	hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
	signature->Release();
	if (FAILED(hr)) {
		printf("[GltfPreviewRenderer] Shadow root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(rootSignature,
		GpuResourceCategory::GlobalObject,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"GltfPreviewRenderer.ShadowRootSignature",
		L"GLTF Preview Shadow Root Signature");
	return rootSignature;
}

static ID3D12PipelineState* CreateGltfShadowPso(
	ID3D12RootSignature* rootSignature,
	GPUProgram* program,
	DXGI_FORMAT depthFormat,
	int depthBias,
	float slopeScaledDepthBias,bool virtualGeometry=false,D3D12_SHADER_BYTECODE meshShader={},D3D12_SHADER_BYTECODE amplify={}) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || !rootSignature || !program) {
		return nullptr;
	}
	D3D12_INPUT_ELEMENT_DESC inputElements[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mPosition), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mTexcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mNormal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mTangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "BONE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mBone), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "WEIGHTS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SkinedMeshVertexData, mWeights), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = rootSignature;
	desc.VS = program->mVertexShader;
	desc.PS = program->mFragmentShader;
	desc.BlendState = MakeGltfShadowBlendDesc();
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState = MakeGltfShadowRasterizerDesc(depthBias, slopeScaledDepthBias);
	desc.DepthStencilState = MakeGltfShadowDepthStencilDesc();
	if (!virtualGeometry) desc.InputLayout = { inputElements, _countof(inputElements) };
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 0;
	desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_D32_FLOAT : depthFormat;
	desc.SampleDesc.Count = 1;
	if (meshShader.BytecodeLength) {
		extern ID3D12PipelineState* CreateIvgMeshPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC&,D3D12_SHADER_BYTECODE,D3D12_SHADER_BYTECODE);
		return CreateIvgMeshPipeline(desc,meshShader,amplify);
	}

	ID3D12PipelineState* pso = nullptr;
	const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
	if (FAILED(hr)) {
		printf("[GltfPreviewRenderer] Shadow PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(pso,
		GpuResourceCategory::PipelineState,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"GltfPreviewRenderer.ShadowPSO",
		L"GLTF Preview Shadow PSO");
	return pso;
}

ID3D12RootSignature* InitializeIvgShadowRootSignature(bool meshShader,bool amplifyMesh) { return CreateGltfShadowRootSignature(true,meshShader,amplifyMesh); }
ID3D12PipelineState* GenIvgShadowPipeline(ID3D12RootSignature* root,GPUProgram* program,DXGI_FORMAT depth,int bias,float slope) {
	return CreateGltfShadowPso(root,program,depth,bias,slope,true);
}
ID3D12PipelineState* GenIvgMeshShadowPipeline(ID3D12RootSignature* root,D3D12_SHADER_BYTECODE mesh,D3D12_SHADER_BYTECODE amplify,DXGI_FORMAT depth,int bias,float slope) {
	GPUProgram noVertexShader;
	return CreateGltfShadowPso(root,&noVertexShader,depth,bias,slope,true,mesh,amplify);
}

static bool EnsureGltfShadowPipelineState(GltfPreviewRendererState& state, DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (state.shadowPipelineState &&
		state.shadowPsoDepthFormat == depthFormat &&
		state.shadowDepthBias == depthBias &&
		std::fabs(state.shadowSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	DeferredReleaseAndNull(state.shadowPipelineState, "GltfPreviewRenderer.ShadowPSO");
	if (!state.shadowRootSignature) {
		state.shadowRootSignature = CreateGltfShadowRootSignature();
	}
	GPUProgram* program = GPUProgram::GetVertexOnlyGPUProgram(L"Res/skinned_shadow_depth_vs.hlsl");
	if (!program || !state.shadowRootSignature) {
		return false;
	}
	state.shadowPipelineState = CreateGltfShadowPso(state.shadowRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias);
	state.shadowPsoDepthFormat = depthFormat;
	state.shadowDepthBias = depthBias;
	state.shadowSlopeScaledDepthBias = slopeScaledDepthBias;
	return state.shadowPipelineState != nullptr;
}

static void CreateInstancedPreviewMaterialVariants(GltfPreviewRendererState& state);

static int QuantizeAnimationSampleTick(float sampleTime, float framesPerSecond) {
	if (!std::isfinite(sampleTime) || !std::isfinite(framesPerSecond) || framesPerSecond <= 0.0001f) {
		return 0;
	}
	return static_cast<int>(std::floor(sampleTime * framesPerSecond + 0.5f));
}

static float GetGltfAnimationPoseCacheFps() {
	return DebugSetting_AnimationPoseCacheFps();
}

static float AnimationSampleTimeFromTick(int sampleTick, float framesPerSecond, float fallbackTime) {
	if (!std::isfinite(framesPerSecond) || framesPerSecond <= 0.0001f) {
		return fallbackTime;
	}
	return static_cast<float>(sampleTick) / framesPerSecond;
}

static bool AnimationCacheKeyMatches(
	int entryClipIndex,
	int entrySampleTick,
	float entrySampleTime,
	int clipIndex,
	int sampleTick,
	float sampleTime,
	bool quantized) {
	if (entryClipIndex != clipIndex) {
		return false;
	}
	if (quantized) {
		return entrySampleTick == sampleTick;
	}
	return std::fabs(entrySampleTime - sampleTime) <= 0.000001f;
}

template <typename T>
static void TrimAnimationCacheForAppend(std::vector<T>& cache, size_t maxEntries) {
	const size_t safeMax = (std::max)(static_cast<size_t>(1), maxEntries);
	while (cache.size() >= safeMax) {
		cache.erase(cache.begin());
	}
}

static bool IsFiniteMatrix(const DirectX::XMFLOAT4X4& matrix) {
	const float* values = &matrix._11;
	for (int i = 0; i < 16; ++i) {
		if (!std::isfinite(values[i])) {
			return false;
		}
	}
	return true;
}

static DirectX::XMFLOAT4X4 ScaleMatrixDeltaFromIdentity(const DirectX::XMFLOAT4X4& matrix, float deltaScale) {
	DirectX::XMFLOAT4X4 result = matrix;
	const float identity[16] = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	float* values = &result._11;
	for (int i = 0; i < 16; ++i) {
		values[i] = identity[i] + (values[i] - identity[i]) * deltaScale;
	}
	return result;
}

static DirectX::XMFLOAT3 MatrixRowScale(const DirectX::XMFLOAT4X4& matrix) {
	return {
		std::sqrt(matrix._11 * matrix._11 + matrix._12 * matrix._12 + matrix._13 * matrix._13),
		std::sqrt(matrix._21 * matrix._21 + matrix._22 * matrix._22 + matrix._23 * matrix._23),
		std::sqrt(matrix._31 * matrix._31 + matrix._32 * matrix._32 + matrix._33 * matrix._33)
	};
}

static bool TryBuildPreviewNodeWorldMatrix(const DirectX::XMFLOAT4X4& source, bool normalizeUniformScale, DirectX::XMFLOAT4X4& result, float& removedScale) {
	removedScale = 1.0f;
	if (!IsFiniteMatrix(source)) {
		return false;
	}
	result = source;
	if (!normalizeUniformScale) {
		return true;
	}

	const DirectX::XMFLOAT3 scale = MatrixRowScale(source);
	const float averageScale = (scale.x + scale.y + scale.z) / 3.0f;
	if (!std::isfinite(averageScale) || averageScale <= 0.00000001f) {
		return false;
	}
	const float maxScaleDiff = (std::max)((std::max)(std::fabs(scale.x - averageScale), std::fabs(scale.y - averageScale)), std::fabs(scale.z - averageScale));
	if (maxScaleDiff > averageScale * 0.001f || std::fabs(averageScale - 1.0f) <= 0.0001f) {
		return true;
	}

	result._11 /= averageScale; result._12 /= averageScale; result._13 /= averageScale;
	result._21 /= averageScale; result._22 /= averageScale; result._23 /= averageScale;
	result._31 /= averageScale; result._32 /= averageScale; result._33 /= averageScale;
	removedScale = averageScale;
	return true;
}

static bool TryBuildPreviewSourceWorldNormalizationMatrix(const DirectX::XMFLOAT4X4& source, bool normalizeUniformScale, DirectX::XMFLOAT4X4& result, float& removedScale) {
	removedScale = 1.0f;
	DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixIdentity());
	if (!IsFiniteMatrix(source) || !normalizeUniformScale) {
		return IsFiniteMatrix(source);
	}

	const DirectX::XMFLOAT3 scale = MatrixRowScale(source);
	const float averageScale = (scale.x + scale.y + scale.z) / 3.0f;
	if (!std::isfinite(averageScale) || averageScale <= 0.00000001f) {
		return false;
	}
	const float maxScaleDiff = (std::max)((std::max)(std::fabs(scale.x - averageScale), std::fabs(scale.y - averageScale)), std::fabs(scale.z - averageScale));
	if (maxScaleDiff > averageScale * 0.001f || std::fabs(averageScale - 1.0f) <= 0.0001f) {
		return true;
	}

	removedScale = averageScale;
	DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixScaling(1.0f / averageScale, 1.0f / averageScale, 1.0f / averageScale));
	return true;
}

static int FindRuntimeSkeletonIndexForSkin(const SkinedMeshComponent* mesh, int skinIndex) {
	if (!mesh || skinIndex < 0) {
		return -1;
	}
	for (int skeletonIndex = 0; skeletonIndex < static_cast<int>(mesh->mRuntimeSkeletons.size()); ++skeletonIndex) {
		if (mesh->mRuntimeSkeletons[skeletonIndex].skinIndex == skinIndex) {
			return skeletonIndex;
		}
	}
	return -1;
}

static bool ContainsNoCaseAscii(const std::string& text, const char* needle) {
	if (!needle || !*needle) {
		return true;
	}
	const size_t needleLen = std::strlen(needle);
	if (needleLen > text.size()) {
		return false;
	}
	for (size_t start = 0; start + needleLen <= text.size(); ++start) {
		bool match = true;
		for (size_t i = 0; i < needleLen; ++i) {
			char a = text[start + i];
			char b = needle[i];
			if (a >= 'A' && a <= 'Z') {
				a = static_cast<char>(a - 'A' + 'a');
			}
			if (b >= 'A' && b <= 'Z') {
				b = static_cast<char>(b - 'A' + 'a');
			}
			if (a != b) {
				match = false;
				break;
			}
		}
		if (match) {
			return true;
		}
	}
	return false;
}

static bool NameLooksLikeHairMaterial(const std::string& name) {
	static const char* kHairTokens[] = {
		"hair", "bang", "ponytail", "pony", "braid", "strand", "lock", "eyebrow", "brow", "eyelash", "lash", "lashes", "beard", "fur"
	};
	for (const char* token : kHairTokens) {
		if (ContainsNoCaseAscii(name, token)) {
			return true;
		}
	}
	return false;
}

static DirectX::XMFLOAT3 TransformPointByRowMatrix(const DirectX::XMFLOAT4& position, const DirectX::XMFLOAT4X4& matrix) {
	DirectX::XMFLOAT4 transformed;
	DirectX::XMStoreFloat4(
		&transformed,
		DirectX::XMVector4Transform(
			DirectX::XMVectorSet(position.x, position.y, position.z, 1.0f),
			DirectX::XMLoadFloat4x4(&matrix)));
	return { transformed.x, transformed.y, transformed.z };
}

static DirectX::XMFLOAT3 Add3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

static DirectX::XMFLOAT3 Sub3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	return { a.x - b.x, a.y - b.y, a.z - b.z };
}

static DirectX::XMFLOAT3 Div3(const DirectX::XMFLOAT3& value, float divisor) {
	if (std::fabs(divisor) <= 0.000001f) {
		return { 0.0f, 0.0f, 0.0f };
	}
	return { value.x / divisor, value.y / divisor, value.z / divisor };
}

static DirectX::XMFLOAT4X4 IdentityMatrix4x4() {
	DirectX::XMFLOAT4X4 result;
	DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixIdentity());
	return result;
}

static DirectX::XMFLOAT4X4 InverseMatrix4x4(const DirectX::XMFLOAT4X4& matrix) {
	DirectX::XMVECTOR determinant;
	DirectX::XMFLOAT4X4 result;
	DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixInverse(&determinant, DirectX::XMLoadFloat4x4(&matrix)));
	return result;
}

static DirectX::XMFLOAT4X4 LerpMatrix4x4(const DirectX::XMFLOAT4X4& from, const DirectX::XMFLOAT4X4& to, float weight) {
	const float t = (std::max)(0.0f, (std::min)(weight, 1.0f));
	const float* a = reinterpret_cast<const float*>(&from);
	const float* b = reinterpret_cast<const float*>(&to);
	DirectX::XMFLOAT4X4 result = {};
	float* r = reinterpret_cast<float*>(&result);
	for (int i = 0; i < 16; ++i) {
		r[i] = a[i] + (b[i] - a[i]) * t;
	}
	return result;
}

static void BlendPaletteMatrices(
	const std::vector<DirectX::XMFLOAT4X4>& previousPalette,
	const std::vector<DirectX::XMFLOAT4X4>& currentPalette,
	float currentWeight,
	std::vector<DirectX::XMFLOAT4X4>& outPalette) {
	const size_t count = (std::min)(previousPalette.size(), currentPalette.size());
	outPalette.resize(count);
	for (size_t i = 0; i < count; ++i) {
		outPalette[i] = LerpMatrix4x4(previousPalette[i], currentPalette[i], currentWeight);
	}
}

static const char* SkinJointName(const SkinedMeshComponent* mesh, int skinIndex, int jointIndex) {
	if (!mesh || skinIndex < 0 || skinIndex >= static_cast<int>(mesh->mGltfSkins.size())) {
		return "";
	}
	const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(mesh, skinIndex);
	if (skeletonIndex >= 0 &&
		skeletonIndex < static_cast<int>(mesh->mRuntimeSkeletons.size()) &&
		jointIndex >= 0 &&
		jointIndex < static_cast<int>(mesh->mRuntimeSkeletons[skeletonIndex].joints.size())) {
		return mesh->mRuntimeSkeletons[skeletonIndex].joints[jointIndex].name.c_str();
	}
	const CgltfSkinData& skin = mesh->mGltfSkins[skinIndex];
	if (jointIndex >= 0 && jointIndex < static_cast<int>(skin.jointNodeIndices.size())) {
		const int nodeIndex = skin.jointNodeIndices[jointIndex];
		if (nodeIndex >= 0 && nodeIndex < static_cast<int>(mesh->mGltfNodes.size())) {
			return mesh->mGltfNodes[nodeIndex].name.c_str();
		}
	}
	return "";
}

static std::string ToLowerAscii(const char* text) {
	std::string result;
	if (!text) {
		return result;
	}
	for (const char* cursor = text; *cursor; ++cursor) {
		const unsigned char ch = static_cast<unsigned char>(*cursor);
		result.push_back(static_cast<char>(std::tolower(ch)));
	}
	return result;
}

static bool ContainsToken(const std::string& text, const char* token) {
	return token && text.find(token) != std::string::npos;
}

static bool StartsWithTokenBoundary(const std::string& text, const std::string& token) {
	if (text.size() < token.size() || token.empty() || text.compare(0, token.size(), token) != 0) {
		return false;
	}
	if (text.size() == token.size()) {
		return true;
	}
	const char next = text[token.size()];
	return next == '_' || next == '-' || next == '.' || next == '|' || next == ' ';
}

static bool ContainsAnyToken(const std::string& text, const char* const* tokens, size_t tokenCount) {
	for (size_t i = 0; i < tokenCount; ++i) {
		if (ContainsToken(text, tokens[i])) {
			return true;
		}
	}
	return false;
}

static bool JointNameLooksLeft(const std::string& name) {
	static const char* kLeftTokens[] = {
		"left", "_l", ".l", "-l", " l", "l_", "left_"
	};
	return ContainsAnyToken(name, kLeftTokens, _countof(kLeftTokens));
}

static bool JointNameLooksRight(const std::string& name) {
	static const char* kRightTokens[] = {
		"right", "_r", ".r", "-r", " r", "r_", "right_"
	};
	return ContainsAnyToken(name, kRightTokens, _countof(kRightTokens));
}

static const float* ResolveDebugIkManualOffsetForJoint(const DebugRuntimeSettings& settings, const std::string& jointName) {
	static const char* kArmTokens[] = {
		"arm", "forearm", "hand", "shoulder", "elbow", "wrist"
	};
	static const char* kLegTokens[] = {
		"leg", "upleg", "thigh", "calf", "knee", "foot", "toe", "ankle"
	};
	static const char* kHeadTokens[] = {
		"head", "neck", "eye", "hair"
	};
	static const char* kChestTokens[] = {
		"chest", "spine", "thorax", "upperbody"
	};
	static const char* kHipsTokens[] = {
		"hip", "hips", "pelvis", "root"
	};
	const bool isLeft = JointNameLooksLeft(jointName);
	const bool isRight = JointNameLooksRight(jointName);
	if (ContainsAnyToken(jointName, kArmTokens, _countof(kArmTokens))) {
		if (isLeft) {
			return settings.ikManualLeftArmOffset;
		}
		if (isRight) {
			return settings.ikManualRightArmOffset;
		}
	}
	if (ContainsAnyToken(jointName, kLegTokens, _countof(kLegTokens))) {
		if (isLeft) {
			return settings.ikManualLeftLegOffset;
		}
		if (isRight) {
			return settings.ikManualRightLegOffset;
		}
	}
	if (ContainsAnyToken(jointName, kHeadTokens, _countof(kHeadTokens))) {
		return settings.ikManualHeadOffset;
	}
	if (ContainsAnyToken(jointName, kChestTokens, _countof(kChestTokens))) {
		return settings.ikManualChestOffset;
	}
	if (ContainsAnyToken(jointName, kHipsTokens, _countof(kHipsTokens))) {
		return settings.ikManualHipsOffset;
	}
	return nullptr;
}

static bool JointNameLooksHairSecondary(const std::string& jointName) {
	static const char* kHairTokens[] = {
		"pony", "ponytail", "braid", "strand", "tail"
	};
	static const char* kHairRootTokens[] = {
		"root", "base", "scalp", "head", "bang"
	};
	return ContainsAnyToken(jointName, kHairTokens, _countof(kHairTokens)) &&
		!ContainsAnyToken(jointName, kHairRootTokens, _countof(kHairRootTokens));
}

static bool JointNameLooksRagdollExcluded(const std::string& jointName) {
	static const char* kExcludedTokens[] = {
		"twist", "roll", "helper", "aux", "ik_", "_ik", "effector", "socket",
		"hair", "bang", "ponytail", "braid", "tail", "cloth", "skirt", "sleeve", "cape", "ribbon",
		"breast", "eye", "eyelash", "brow", "jaw", "tongue", "wing", "horn", "claw", "hoof", "tentacle", "antenna"
	};
	return ContainsAnyToken(jointName, kExcludedTokens, _countof(kExcludedTokens));
}

static DirectX::XMFLOAT3 RagdollJointWorldPosition(const CgltfRuntimeJointData& joint) {
	return { joint.jointWorldMatrix._41, joint.jointWorldMatrix._42, joint.jointWorldMatrix._43 };
}

static float RagdollDistance3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	const float dx = a.x - b.x;
	const float dy = a.y - b.y;
	const float dz = a.z - b.z;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static int FindRagdollJointByTokens(
	const CgltfRuntimeSkeletonData& skeleton,
	const char* const* tokens,
	size_t tokenCount,
	int side) {
	for (int i = 0; i < static_cast<int>(skeleton.joints.size()); ++i) {
		const std::string name = ToLowerAscii(skeleton.joints[i].name.c_str());
		if (!ContainsAnyToken(name, tokens, tokenCount)) {
			continue;
		}
		if (side < 0 && !JointNameLooksLeft(name)) {
			continue;
		}
		if (side > 0 && !JointNameLooksRight(name)) {
			continue;
		}
		return i;
	}
	return -1;
}

struct RagdollSkeletonMorphology {
	bool humanoidLike = false;
	float poseScale = 0.20f;
	float armHeightRatio = 0.0f;
	float legHeightRatio = 0.0f;
};

static RagdollSkeletonMorphology ResolveRagdollSkeletonMorphology(const SkinedMeshComponent* mesh, int skinIndex) {
	RagdollSkeletonMorphology result;
	const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(mesh, skinIndex);
	if (!mesh || skeletonIndex < 0 || skeletonIndex >= static_cast<int>(mesh->mRuntimeSkeletons.size())) {
		return result;
	}
	const CgltfRuntimeSkeletonData& skeleton = mesh->mRuntimeSkeletons[skeletonIndex];
	if (skeleton.joints.empty()) {
		return result;
	}

	float minY = FLT_MAX;
	float maxY = -FLT_MAX;
	for (const CgltfRuntimeJointData& joint : skeleton.joints) {
		const DirectX::XMFLOAT3 p = RagdollJointWorldPosition(joint);
		minY = (std::min)(minY, p.y);
		maxY = (std::max)(maxY, p.y);
	}
	const float height = (std::max)(0.001f, maxY - minY);
	static const char* kUpperArmTokens[] = { "upperarm", "uparm", "arm", "shoulder" };
	static const char* kHandTokens[] = { "hand", "wrist" };
	static const char* kUpperLegTokens[] = { "upleg", "thigh", "leg" };
	static const char* kFootTokens[] = { "foot", "ankle" };
	static const char* kHeadTokens[] = { "head" };
	static const char* kTorsoTokens[] = { "spine", "chest", "thorax", "upperbody", "hip", "hips", "pelvis" };

	auto segmentRatio = [&](const char* const* aTokens, size_t aCount, const char* const* bTokens, size_t bCount, int side) -> float {
		const int a = FindRagdollJointByTokens(skeleton, aTokens, aCount, side);
		const int b = FindRagdollJointByTokens(skeleton, bTokens, bCount, side);
		if (a < 0 || b < 0) {
			return 0.0f;
		}
		return RagdollDistance3(RagdollJointWorldPosition(skeleton.joints[a]), RagdollJointWorldPosition(skeleton.joints[b])) / height;
	};

	const float leftArm = segmentRatio(kUpperArmTokens, _countof(kUpperArmTokens), kHandTokens, _countof(kHandTokens), -1);
	const float rightArm = segmentRatio(kUpperArmTokens, _countof(kUpperArmTokens), kHandTokens, _countof(kHandTokens), 1);
	const float leftLeg = segmentRatio(kUpperLegTokens, _countof(kUpperLegTokens), kFootTokens, _countof(kFootTokens), -1);
	const float rightLeg = segmentRatio(kUpperLegTokens, _countof(kUpperLegTokens), kFootTokens, _countof(kFootTokens), 1);
	result.armHeightRatio = (leftArm + rightArm) * 0.5f;
	result.legHeightRatio = (leftLeg + rightLeg) * 0.5f;

	const bool hasHead = FindRagdollJointByTokens(skeleton, kHeadTokens, _countof(kHeadTokens), 0) >= 0;
	const bool hasTorso = FindRagdollJointByTokens(skeleton, kTorsoTokens, _countof(kTorsoTokens), 0) >= 0;
	const bool hasBothArms = leftArm > 0.001f && rightArm > 0.001f;
	const bool hasBothLegs = leftLeg > 0.001f && rightLeg > 0.001f;
	const bool plausibleArms = result.armHeightRatio >= 0.18f && result.armHeightRatio <= 0.62f;
	const bool plausibleLegs = result.legHeightRatio >= 0.24f && result.legHeightRatio <= 0.78f;
	result.humanoidLike = hasHead && hasTorso && hasBothArms && hasBothLegs && plausibleArms && plausibleLegs;
	if (result.humanoidLike) {
		const float armCenterPenalty = std::fabs(result.armHeightRatio - 0.36f);
		const float legCenterPenalty = std::fabs(result.legHeightRatio - 0.46f);
		result.poseScale = (std::max)(0.35f, (std::min)(1.0f, 1.0f - armCenterPenalty * 1.8f - legCenterPenalty * 0.9f));
	}
	return result;
}

static float RagdollDetailBoneDamping(const std::string& jointName) {
	static const char* kTerminalTokens[] = {
		"hand", "wrist", "finger", "thumb", "toe", "ankle", "ball"
	};
	static const char* kMidLimbTokens[] = {
		"forearm", "lowerarm", "calf", "shin"
	};
	static const char* kNeckShoulderTokens[] = {
		"neck", "shoulder", "clavicle"
	};
	if (ContainsAnyToken(jointName, kTerminalTokens, _countof(kTerminalTokens))) {
		return 0.42f;
	}
	if (ContainsAnyToken(jointName, kMidLimbTokens, _countof(kMidLimbTokens))) {
		return 0.68f;
	}
	if (ContainsAnyToken(jointName, kNeckShoulderTokens, _countof(kNeckShoulderTokens))) {
		return 0.58f;
	}
	return 1.0f;
}

static float RagdollLimbChainDamping(const std::string& jointName, bool isArm, bool isLeg) {
	if (isLeg) {
		static const char* kFootTokens[] = { "foot", "ankle", "ball", "toe" };
		static const char* kLowerLegTokens[] = { "calf", "shin", "lowerleg", "knee" };
		static const char* kUpperLegTokens[] = { "thigh", "upleg" };
		if (ContainsAnyToken(jointName, kFootTokens, _countof(kFootTokens))) {
			return 0.12f;
		}
		if (ContainsAnyToken(jointName, kLowerLegTokens, _countof(kLowerLegTokens))) {
			return 0.38f;
		}
		if (ContainsAnyToken(jointName, kUpperLegTokens, _countof(kUpperLegTokens))) {
			return 0.68f;
		}
		return 0.50f;
	}
	if (isArm) {
		static const char* kHandTokens[] = { "hand", "wrist", "finger", "thumb" };
		static const char* kForearmTokens[] = { "forearm", "lowerarm", "elbow" };
		static const char* kUpperArmTokens[] = { "upperarm", "uparm", "shoulder" };
		if (ContainsAnyToken(jointName, kHandTokens, _countof(kHandTokens))) {
			return 0.18f;
		}
		if (ContainsAnyToken(jointName, kForearmTokens, _countof(kForearmTokens))) {
			return 0.45f;
		}
		if (ContainsAnyToken(jointName, kUpperArmTokens, _countof(kUpperArmTokens))) {
			return 0.70f;
		}
		return 0.55f;
	}
	return 1.0f;
}

static float ClampRagdollAngle(float value, float limit) {
	const float safeLimit = (std::max)(0.0f, limit);
	return (std::max)(-safeLimit, (std::min)(safeLimit, value));
}

static void ClampRagdollAngles(
	float& pitch,
	float& yaw,
	float& roll,
	float pitchLimit,
	float yawLimit,
	float rollLimit) {
	pitch = ClampRagdollAngle(pitch, pitchLimit);
	yaw = ClampRagdollAngle(yaw, yawLimit);
	roll = ClampRagdollAngle(roll, rollLimit);
}

static void ApplyGltfHairSecondaryMotionToBone(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int jointIndex,
	float animationTime,
	DirectX::XMFLOAT4X4& boneForUpload) {
	const DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	if (!settings.gltfHairSecondaryMotion || settings.gltfHairSecondaryStrength <= 0.0001f) {
		return;
	}
	const std::string jointName = ToLowerAscii(SkinJointName(mesh, skinIndex, jointIndex));
	if (!JointNameLooksHairSecondary(jointName)) {
		return;
	}

	const float strength = (std::min)(0.08f, (std::max)(0.0f, settings.gltfHairSecondaryStrength));
	const float frequency = (std::max)(0.0f, settings.gltfHairSecondaryFrequency);
	const float phase = animationTime * frequency * 6.2831853f + static_cast<float>(jointIndex) * 1.37f;
	const float pitch = static_cast<float>(std::sin(phase * 0.73f + 1.2f)) * strength * 0.18f;
	const float yaw = static_cast<float>(std::sin(phase)) * strength;
	const float roll = static_cast<float>(std::cos(phase * 0.82f)) * strength * 0.45f;
	const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
	const DirectX::XMMATRIX offsetMatrix = DirectX::XMMatrixRotationRollPitchYaw(pitch, yaw, roll);
	DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * offsetMatrix);
}

static bool JointNameLooksOutfitSecondary(const std::string& jointName) {
	static const char* kOutfitTokens[] = {
		"cloth", "skirt", "sleeve", "cape", "ribbon", "dress", "coat", "robe",
		"hem", "tassel", "scarf", "sash", "apron", "frill", "ruffle", "bow"
	};
	static const char* kOutfitExcludedTokens[] = {
		"root", "ik_", "_ik", "effector", "socket", "eye", "eyelash", "brow",
		"jaw", "tongue", "finger", "thumb", "toe", "hair", "bang", "pony"
	};
	return ContainsAnyToken(jointName, kOutfitTokens, _countof(kOutfitTokens)) &&
		!ContainsAnyToken(jointName, kOutfitExcludedTokens, _countof(kOutfitExcludedTokens));
}

static float OutfitSecondaryChainFactor(const std::string& jointName) {
	static const char* kRootTokens[] = { "main", "base" };
	if (ContainsAnyToken(jointName, kRootTokens, _countof(kRootTokens))) {
		return 0.35f;
	}
	if (jointName.find("_01") != std::string::npos || jointName.find("01_") != std::string::npos) {
		return 0.45f;
	}
	if (jointName.find("_02") != std::string::npos || jointName.find("02_") != std::string::npos) {
		return 0.65f;
	}
	if (jointName.find("_03") != std::string::npos || jointName.find("03_") != std::string::npos) {
		return 0.85f;
	}
	return 1.0f;
}

static float ClampSignedAngle(float value, float limit) {
	const float safeLimit = (std::max)(0.0f, limit);
	return (std::max)(-safeLimit, (std::min)(safeLimit, value));
}

static void ApplyGltfClothSecondaryMotionToBone(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int jointIndex,
	const GltfRenderClothDesc& cloth,
	DirectX::XMFLOAT4X4& boneForUpload) {
	if (!cloth.enabled || !DebugSetting_GltfClothSecondaryMotion()) {
		return;
	}
	const float strength = (std::max)(0.0f, (std::min)(cloth.strength, 0.30f));
	if (strength <= 0.0001f) {
		return;
	}
	const std::string jointName = ToLowerAscii(SkinJointName(mesh, skinIndex, jointIndex));
	if (!JointNameLooksOutfitSecondary(jointName)) {
		return;
	}

	const float cy = std::cos(cloth.yawRadians);
	const float sy = std::sin(cloth.yawRadians);
	const float localX = cloth.velocityWorld.x * cy - cloth.velocityWorld.z * sy;
	const float localZ = cloth.velocityWorld.x * sy + cloth.velocityWorld.z * cy;
	const float velocityInfluence = (std::max)(0.0f, cloth.velocityInfluence);
	const float swayInfluence = (std::max)(0.0f, cloth.swayInfluence);
	const float chain = OutfitSecondaryChainFactor(jointName);
	const float side = JointNameLooksLeft(jointName) ? -1.0f : (JointNameLooksRight(jointName) ? 1.0f : 0.0f);
	const float forward = ClampSignedAngle(localZ * 0.10f * velocityInfluence, 1.0f);
	const float strafe = ClampSignedAngle(localX * 0.10f * velocityInfluence, 1.0f);
	const float phase = cloth.time * 4.35f + static_cast<float>(jointIndex) * 0.47f;
	const float speedSq = localX * localX + localZ * localZ;
	const float moveBlend = (std::min)(1.0f, std::sqrt((std::max)(0.0f, speedSq)) * 0.18f);
	const float sway = std::sin(phase) * moveBlend * swayInfluence;
	const float maxAngle = (std::max)(0.0f, (std::min)(cloth.maxAngleRadians, 1.0f));

	const float pitch = ClampSignedAngle((-forward * 0.70f + sway * 0.10f) * strength * chain, maxAngle);
	const float yaw = ClampSignedAngle((strafe * 0.22f + sway * side * 0.10f) * strength * chain, maxAngle * 0.65f);
	const float roll = ClampSignedAngle((-strafe * 0.82f + sway * side * 0.18f) * strength * chain, maxAngle);
	if (std::fabs(pitch) <= 0.0001f && std::fabs(yaw) <= 0.0001f && std::fabs(roll) <= 0.0001f) {
		return;
	}
	const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
	const DirectX::XMMATRIX offsetMatrix = DirectX::XMMatrixRotationRollPitchYaw(pitch, yaw, roll);
	DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * offsetMatrix);
}

static void ApplyDebugIkManualOffsetToBone(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int jointIndex,
	DirectX::XMFLOAT4X4& boneForUpload) {
	const DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	if (!settings.ikManualManipulator || settings.ikManualStrength <= 0.0001f) {
		return;
	}
	const std::string jointName = ToLowerAscii(SkinJointName(mesh, skinIndex, jointIndex));
	const float* offset = ResolveDebugIkManualOffsetForJoint(settings, jointName);
	if (!offset) {
		return;
	}
	const float x = offset[0] * settings.ikManualStrength;
	const float y = offset[1] * settings.ikManualStrength;
	const float z = offset[2] * settings.ikManualStrength;
	if (std::fabs(x) <= 0.0001f && std::fabs(y) <= 0.0001f && std::fabs(z) <= 0.0001f) {
		return;
	}
	const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
	const DirectX::XMMATRIX offsetMatrix = DirectX::XMMatrixTranslation(x, y, z);
	DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * offsetMatrix);
}

static float ResolveFootIkLimbWeight(const std::string& jointName) {
	static const char* kSkipTokens[] = {
		"twist", "roll", "helper", "aux", "ik_", "_ik", "effector", "socket",
		"cloth", "skirt", "sleeve", "cape", "ribbon", "hair", "bang", "pony"
	};
	if (ContainsAnyToken(jointName, kSkipTokens, _countof(kSkipTokens))) {
		return 0.0f;
	}
	static const char* kFootTokens[] = { "foot", "ankle", "ball", "toe" };
	static const char* kLowerLegTokens[] = { "calf", "shin", "lowerleg" };
	static const char* kUpperLegTokens[] = { "thigh", "upleg" };
	if (ContainsAnyToken(jointName, kFootTokens, _countof(kFootTokens))) {
		return 1.0f;
	}
	if (ContainsAnyToken(jointName, kLowerLegTokens, _countof(kLowerLegTokens))) {
		return 0.58f;
	}
	if (ContainsAnyToken(jointName, kUpperLegTokens, _countof(kUpperLegTokens))) {
		return 0.22f;
	}
	return 0.0f;
}

static DirectX::XMFLOAT3 NormalizeIkNormalOrUp(const DirectX::XMFLOAT3& normal) {
	const float lengthSq = normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
	if (!std::isfinite(lengthSq) || lengthSq <= 1.0e-8f) {
		return { 0.0f, 1.0f, 0.0f };
	}
	const float invLength = 1.0f / std::sqrt(lengthSq);
	return { normal.x * invLength, normal.y * invLength, normal.z * invLength };
}

static void ApplyGltfFootIkToBone(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int jointIndex,
	const GltfRenderIkDesc& ik,
	const DirectX::XMFLOAT4X4& worldTransform,
	DirectX::XMFLOAT4X4& boneForUpload) {
	if (!ik.enabled || !ik.footIkEnabled) {
		return;
	}
	const std::string jointName = ToLowerAscii(SkinJointName(mesh, skinIndex, jointIndex));
	if (jointName.empty()) {
		return;
	}
	const bool isLeft = JointNameLooksLeft(jointName);
	const bool isRight = JointNameLooksRight(jointName);
	if (!isLeft && !isRight) {
		return;
	}
	const GltfRenderIkTargetDesc& target = isLeft ? ik.leftFoot : ik.rightFoot;
	if (!target.enabled || target.weight <= 0.0001f) {
		return;
	}
	const float limbWeight = ResolveFootIkLimbWeight(jointName);
	if (limbWeight <= 0.0001f) {
		return;
	}
	const float actorY = worldTransform._42;
	const float maxOffset = (std::max)(0.0f, ik.maxFootOffset);
	const float rawOffsetY = target.targetPosition.y - actorY;
	const float offsetY = (std::max)(-maxOffset, (std::min)(rawOffsetY, maxOffset)) * target.weight * limbWeight;

	const DirectX::XMMATRIX world = DirectX::XMLoadFloat4x4(&worldTransform);
	DirectX::XMVECTOR det = DirectX::XMVectorZero();
	const DirectX::XMMATRIX invWorld = DirectX::XMMatrixInverse(&det, world);
	DirectX::XMVECTOR localNormalV = DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&target.targetNormal), invWorld);
	localNormalV = DirectX::XMVector3Normalize(localNormalV);
	DirectX::XMFLOAT3 localNormal = {};
	DirectX::XMStoreFloat3(&localNormal, localNormalV);
	localNormal = NormalizeIkNormalOrUp(localNormal);
	static const char* kFootTiltTokens[] = { "foot", "ankle", "ball", "toe" };
	const float footTiltWeight = ContainsAnyToken(jointName, kFootTiltTokens, _countof(kFootTiltTokens)) ? limbWeight : 0.0f;
	const float normalY = (std::max)(0.001f, localNormal.y);
	const float rawPitch = std::atan2(localNormal.z, normalY);
	const float rawRoll = std::atan2(-localNormal.x, normalY);
	const float pitch = (std::max)(-0.42f, (std::min)(0.42f, rawPitch)) * target.weight * footTiltWeight;
	const float roll = (std::max)(-0.36f, (std::min)(0.36f, rawRoll)) * target.weight * footTiltWeight;
	if (std::fabs(offsetY) <= 0.0001f && std::fabs(pitch) <= 0.0001f && std::fabs(roll) <= 0.0001f) {
		return;
	}
	const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
	const DirectX::XMMATRIX rotationMatrix = DirectX::XMMatrixRotationRollPitchYaw(pitch, 0.0f, roll);
	const DirectX::XMMATRIX offsetMatrix = DirectX::XMMatrixTranslation(0.0f, offsetY, 0.0f);
	DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * rotationMatrix * offsetMatrix);
}

static void ApplyGltfRagdollPoseToBone(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int jointIndex,
	const GltfRenderRagdollDesc& ragdoll,
	DirectX::XMFLOAT4X4& boneForUpload) {
	if (!ragdoll.enabled || ragdoll.strength <= 0.0001f || ragdoll.boneStrength <= 0.0001f) {
		return;
	}
	const std::string jointName = ToLowerAscii(SkinJointName(mesh, skinIndex, jointIndex));
	if (jointName.empty()) {
		return;
	}
	if (JointNameLooksRagdollExcluded(jointName)) {
		return;
	}
	auto poseLengthSq = [](const DirectX::XMFLOAT3& pose) {
		return pose.x * pose.x + pose.y * pose.y + pose.z * pose.z;
	};
	auto averagePose = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return DirectX::XMFLOAT3{
			(a.x + b.x) * 0.5f,
			(a.y + b.y) * 0.5f,
			(a.z + b.z) * 0.5f
		};
	};
	static const char* kArmTokens[] = { "arm", "forearm", "hand", "shoulder", "elbow", "wrist" };
	static const char* kLegTokens[] = { "leg", "upleg", "thigh", "calf", "knee", "foot", "toe", "ankle" };
	const bool isArm = ContainsAnyToken(jointName, kArmTokens, _countof(kArmTokens));
	const bool isLeg = ContainsAnyToken(jointName, kLegTokens, _countof(kLegTokens));
	if (!isArm && !isLeg) {
		return;
	}
	const RagdollSkeletonMorphology morphology = ResolveRagdollSkeletonMorphology(mesh, skinIndex);
	if (!morphology.humanoidLike && (isArm || isLeg)) {
		return;
	}
	const bool isLeft = JointNameLooksLeft(jointName);
	const bool isRight = JointNameLooksRight(jointName);
	const float side = isLeft ? -1.0f : (isRight ? 1.0f : 0.0f);
	const float morphologyScale = morphology.humanoidLike ? morphology.poseScale : 0.18f;
	const float s = (std::max)(0.0f, (std::min)(0.45f, ragdoll.strength * ragdoll.boneStrength * morphologyScale));
	const float phase = ragdoll.time * 7.0f + ragdoll.seed * 5.37f + static_cast<float>(jointIndex) * 0.43f;
	const float settle = (std::max)(0.0f, (std::min)(1.0f, ragdoll.settle));
	const float loose = std::sin(phase) * (1.0f - settle) * 0.055f;
	float pitch = 0.0f;
	float yaw = 0.0f;
	float roll = 0.0f;
	if (isArm) {
		const DirectX::XMFLOAT3 pose = isLeft
			? ragdoll.leftArmRotation
			: (isRight ? ragdoll.rightArmRotation : averagePose(ragdoll.leftArmRotation, ragdoll.rightArmRotation));
		if (poseLengthSq(pose) > 1.0e-5f) {
			pitch = pose.x + loose * 0.35f;
			yaw = pose.y;
			roll = pose.z - loose * 0.25f;
		}
		else {
			pitch = (-0.45f - ragdoll.fallDirection.z * 0.32f) * s + loose;
			yaw = side * (0.42f + 0.18f * std::fabs(ragdoll.fallDirection.x)) * s;
			roll = side * (0.95f + 0.24f * std::fabs(ragdoll.fallDirection.z)) * s - loose * 0.5f;
		}
		ClampRagdollAngles(pitch, yaw, roll, 0.50f, 0.30f, 0.55f);
	}
	else if (isLeg) {
		const DirectX::XMFLOAT3 pose = isLeft
			? ragdoll.leftLegRotation
			: (isRight ? ragdoll.rightLegRotation : averagePose(ragdoll.leftLegRotation, ragdoll.rightLegRotation));
		if (poseLengthSq(pose) > 1.0e-5f) {
			pitch = pose.x + loose * 0.16f;
			yaw = pose.y;
			roll = pose.z + loose * 0.10f;
		}
		else {
			pitch = (0.35f + ragdoll.fallDirection.z * 0.18f) * s + loose * 0.35f;
			yaw = side * 0.18f * s;
			roll = side * 0.34f * s;
		}
		ClampRagdollAngles(pitch, yaw, roll, 0.26f, 0.12f, 0.16f);
	}
	else {
		return;
	}
	const float detailDamping = RagdollDetailBoneDamping(jointName);
	const float chainDamping = RagdollLimbChainDamping(jointName, isArm, isLeg);
	pitch *= detailDamping * chainDamping;
	yaw *= detailDamping * chainDamping;
	roll *= detailDamping * chainDamping;
	if (std::fabs(pitch) <= 0.0001f && std::fabs(yaw) <= 0.0001f && std::fabs(roll) <= 0.0001f) {
		return;
	}
	const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
	const DirectX::XMMATRIX ragdollRotation = DirectX::XMMatrixRotationRollPitchYaw(pitch, yaw, roll);
	DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * ragdollRotation);
}

struct SkinItemDiag {
	int weightedVertices = 0;
	int zeroWeightVertices = 0;
	DirectX::XMFLOAT3 rawCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 skinnedCenter = { 0.0f, 0.0f, 0.0f };
	int topJoint[3] = { -1, -1, -1 };
	float topWeight[3] = { 0.0f, 0.0f, 0.0f };
};

static SkinItemDiag BuildSkinItemDiag(
	const SkinedMeshSubMesh* subMesh,
	const std::vector<DirectX::XMFLOAT4X4>* palette,
	const DirectX::XMFLOAT4X4* postSkinMatrix) {
	SkinItemDiag diag;
	if (!subMesh || !subMesh->mVertexData || subMesh->mVertexCount <= 0) {
		return diag;
	}

	double jointWeight[256] = {};
	DirectX::XMFLOAT3 rawSum = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 skinnedSum = { 0.0f, 0.0f, 0.0f };
	for (int vertexIndex = 0; vertexIndex < subMesh->mVertexCount; ++vertexIndex) {
		const SkinedMeshVertexData& vertex = subMesh->mVertexData[vertexIndex];
		rawSum = Add3(rawSum, { vertex.mPosition.x, vertex.mPosition.y, vertex.mPosition.z });
		const float* weights = &vertex.mWeights.x;
		const float* joints = &vertex.mBone.x;
		float weightSum = 0.0f;
		DirectX::XMFLOAT3 skinnedVertex = { 0.0f, 0.0f, 0.0f };
		for (int influenceIndex = 0; influenceIndex < 4; ++influenceIndex) {
			const float weight = weights[influenceIndex];
			const int jointIndex = static_cast<int>(joints[influenceIndex] + 0.5f);
			if (weight <= 0.0f || jointIndex < 0 || jointIndex >= 256) {
				continue;
			}
			jointWeight[jointIndex] += weight;
			weightSum += weight;
			if (palette && jointIndex < static_cast<int>(palette->size())) {
				const DirectX::XMFLOAT3 transformed = TransformPointByRowMatrix(vertex.mPosition, (*palette)[jointIndex]);
				skinnedVertex.x += transformed.x * weight;
				skinnedVertex.y += transformed.y * weight;
				skinnedVertex.z += transformed.z * weight;
			}
		}
		if (weightSum > 0.000001f) {
			++diag.weightedVertices;
			if (palette) {
				skinnedVertex = Div3(skinnedVertex, weightSum);
				if (postSkinMatrix) {
					skinnedVertex = TransformPointByRowMatrix({ skinnedVertex.x, skinnedVertex.y, skinnedVertex.z, 1.0f }, *postSkinMatrix);
				}
				skinnedSum = Add3(skinnedSum, skinnedVertex);
			}
		}
		else {
			++diag.zeroWeightVertices;
			if (palette) {
				DirectX::XMFLOAT3 fallback = { vertex.mPosition.x, vertex.mPosition.y, vertex.mPosition.z };
				if (postSkinMatrix) {
					fallback = TransformPointByRowMatrix({ fallback.x, fallback.y, fallback.z, 1.0f }, *postSkinMatrix);
				}
				skinnedSum = Add3(skinnedSum, fallback);
			}
		}
	}

	diag.rawCenter = Div3(rawSum, static_cast<float>(subMesh->mVertexCount));
	diag.skinnedCenter = palette ? Div3(skinnedSum, static_cast<float>(subMesh->mVertexCount)) : diag.rawCenter;
	for (int jointIndex = 0; jointIndex < 256; ++jointIndex) {
		const float total = static_cast<float>(jointWeight[jointIndex]);
		for (int slot = 0; slot < 3; ++slot) {
			if (total <= diag.topWeight[slot]) {
				continue;
			}
			for (int move = 2; move > slot; --move) {
				diag.topWeight[move] = diag.topWeight[move - 1];
				diag.topJoint[move] = diag.topJoint[move - 1];
			}
			diag.topWeight[slot] = total;
			diag.topJoint[slot] = jointIndex;
			break;
		}
	}
	return diag;
}

static bool ShouldLogSkinItemDiag(size_t itemIndex, const SkinedMeshSubMesh* subMesh, const SkinedMeshRenderItem& item) {
	if (itemIndex == 0) {
		return true;
	}
	const std::string name = subMesh ? subMesh->mDebugName : "";
	return ContainsNoCaseAscii(name, "eye") ||
		ContainsNoCaseAscii(name, "cloth") ||
		ContainsNoCaseAscii(name, "hair_outer") ||
		(item.mSkinIndex < 0 && itemIndex < 20);
}

static void LogSkinSpaceSummaryOnce(
	const SkinedMeshComponent* mesh,
	int skinIndex,
	int skeletonIndex,
	const CgltfRuntimeAnimationPaletteResult& paletteResult,
	size_t renderItemCount) {
	if (!kGltfSkinDiag || !mesh ||
		skinIndex < 0 ||
		skinIndex >= static_cast<int>(mesh->mGltfSkins.size())) {
		return;
	}
	static bool sLoggedSummary = false;
	if (sLoggedSummary) {
		return;
	}
	const CgltfSkinData& skin = mesh->mGltfSkins[skinIndex];
	int skinnedItems = 0;
	int unskinnedItems = 0;
	for (const SkinedMeshRenderItem& item : mesh->mRenderItems) {
		if (item.mSkinIndex >= 0) {
			++skinnedItems;
		}
		else {
			++unskinnedItems;
		}
	}
	DirectX::XMFLOAT4X4 meshBindWorld = skin.hasMeshBindTransformInverse
		? InverseMatrix4x4(skin.meshBindTransformInverse)
		: IdentityMatrix4x4();
	const DirectX::XMFLOAT3 meshBindScale = MatrixRowScale(meshBindWorld);
	printf("[Scene] SkinSpace summary: skin=%d skeleton=%d sample=%.3f palette=%zu/%d maxAbs=%.6f items=%zu skinned=%d unskinned=%d mode=%s selectedAvgMax=%.6f/%.6f candidates(sourceWorldWorld=%.6f/%.6f sourceMeshLocalLocal=%.6f/%.6f recomputedLocal=%.6f/%.6f) meshBindScale=(%.3f,%.3f,%.3f)\n",
		skinIndex,
		skeletonIndex,
		paletteResult.sampleTime,
		paletteResult.palette.size(),
		paletteResult.mappedChannelCount,
		paletteResult.paletteMaxAbs,
		renderItemCount,
		skinnedItems,
		unskinnedItems,
		CgltfSkinPaletteModeName(skin.paletteMode),
		skin.selectedBindPoseAverageError,
		skin.selectedBindPoseMaxError,
		skin.sourceWorldBindPoseAverageError,
		skin.sourceWorldBindPoseMaxError,
		skin.sourceMeshLocalBindPoseAverageError,
		skin.sourceMeshLocalBindPoseMaxError,
		skin.recomputedBindPoseAverageError,
		skin.recomputedBindPoseMaxError,
		meshBindScale.x,
		meshBindScale.y,
		meshBindScale.z);
	fflush(stdout);
	sLoggedSummary = true;
}

static void LogSkinItemDiagOnce(
	const SkinedMeshComponent* mesh,
	size_t itemIndex,
	const SkinedMeshRenderItem& item,
	const SkinedMeshSubMesh* sub,
	const std::vector<DirectX::XMFLOAT4X4>* activePalette,
	const DirectX::XMFLOAT4X4* postSkinMatrix,
	std::vector<unsigned char>& loggedItems) {
	if (!kGltfSkinDiag || !mesh || !sub || itemIndex >= loggedItems.size() || loggedItems[itemIndex]) {
		return;
	}
	if (!ShouldLogSkinItemDiag(itemIndex, sub, item)) {
		return;
	}
	const SkinItemDiag diag = BuildSkinItemDiag(sub, activePalette, postSkinMatrix);
	const DirectX::XMFLOAT3 delta = Sub3(diag.skinnedCenter, diag.rawCenter);
	printf("[Scene] SkinItem item=%zu name='%s' node=%d skin=%d verts=%d weighted=%d zero=%d centerRaw=(%.3f,%.3f,%.3f) centerSkin=(%.3f,%.3f,%.3f) delta=(%.3f,%.3f,%.3f) topJoints=[%d:'%s':%.1f, %d:'%s':%.1f, %d:'%s':%.1f]\n",
		itemIndex,
		sub->mDebugName.c_str(),
		item.mNodeIndex,
		item.mSkinIndex,
		sub->mVertexCount,
		diag.weightedVertices,
		diag.zeroWeightVertices,
		diag.rawCenter.x,
		diag.rawCenter.y,
		diag.rawCenter.z,
		diag.skinnedCenter.x,
		diag.skinnedCenter.y,
		diag.skinnedCenter.z,
		delta.x,
		delta.y,
		delta.z,
		diag.topJoint[0],
		SkinJointName(mesh, item.mSkinIndex, diag.topJoint[0]),
		diag.topWeight[0],
		diag.topJoint[1],
		SkinJointName(mesh, item.mSkinIndex, diag.topJoint[1]),
		diag.topWeight[1],
		diag.topJoint[2],
		SkinJointName(mesh, item.mSkinIndex, diag.topJoint[2]),
		diag.topWeight[2]);
	fflush(stdout);
	loggedItems[itemIndex] = 1;
}

struct Bounds3 {
	DirectX::XMFLOAT3 min = { FLT_MAX, FLT_MAX, FLT_MAX };
	DirectX::XMFLOAT3 max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
	bool valid = false;
};

static void IncludeBoundsPoint(Bounds3& bounds, const DirectX::XMFLOAT3& point) {
	bounds.min.x = (std::min)(bounds.min.x, point.x);
	bounds.min.y = (std::min)(bounds.min.y, point.y);
	bounds.min.z = (std::min)(bounds.min.z, point.z);
	bounds.max.x = (std::max)(bounds.max.x, point.x);
	bounds.max.y = (std::max)(bounds.max.y, point.y);
	bounds.max.z = (std::max)(bounds.max.z, point.z);
	bounds.valid = true;
}

static void IncludeSubMeshBounds(Bounds3& bounds, const SkinedMeshSubMesh* subMesh, const DirectX::XMFLOAT4X4* transform) {
	if (!subMesh || !subMesh->mVertexData || subMesh->mVertexCount <= 0) {
		return;
	}
	for (int vertexIndex = 0; vertexIndex < subMesh->mVertexCount; ++vertexIndex) {
		const DirectX::XMFLOAT4& p = subMesh->mVertexData[vertexIndex].mPosition;
		DirectX::XMFLOAT3 point = { p.x, p.y, p.z };
		if (transform) {
			point = TransformPointByRowMatrix(p, *transform);
		}
		IncludeBoundsPoint(bounds, point);
	}
}

static void PrintBounds3(const char* label, const Bounds3& bounds) {
	if (!bounds.valid) {
		printf("[Scene] GLB preview bounds '%s': empty\n", label);
		return;
	}
	const DirectX::XMFLOAT3 center = {
		(bounds.min.x + bounds.max.x) * 0.5f,
		(bounds.min.y + bounds.max.y) * 0.5f,
		(bounds.min.z + bounds.max.z) * 0.5f
	};
	const DirectX::XMFLOAT3 extents = {
		(bounds.max.x - bounds.min.x) * 0.5f,
		(bounds.max.y - bounds.min.y) * 0.5f,
		(bounds.max.z - bounds.min.z) * 0.5f
	};
	const float radius = std::sqrt(extents.x * extents.x + extents.y * extents.y + extents.z * extents.z);
	printf("[Scene] GLB preview bounds '%s': min=(%.3f %.3f %.3f) max=(%.3f %.3f %.3f) center=(%.3f %.3f %.3f) radius=%.3f\n",
		label,
		bounds.min.x,
		bounds.min.y,
		bounds.min.z,
		bounds.max.x,
		bounds.max.y,
		bounds.max.z,
		center.x,
		center.y,
		center.z,
		radius);
}

static float BoundsRadius(const Bounds3& bounds) {
	if (!bounds.valid) {
		return 0.0f;
	}
	const DirectX::XMFLOAT3 extents = {
		(bounds.max.x - bounds.min.x) * 0.5f,
		(bounds.max.y - bounds.min.y) * 0.5f,
		(bounds.max.z - bounds.min.z) * 0.5f
	};
	return std::sqrt(extents.x * extents.x + extents.y * extents.y + extents.z * extents.z);
}

static DirectX::XMFLOAT3 BoundsCenter(const Bounds3& bounds) {
	if (!bounds.valid) {
		return { 0.0f, 0.0f, 0.0f };
	}
	return {
		(bounds.min.x + bounds.max.x) * 0.5f,
		(bounds.min.y + bounds.max.y) * 0.5f,
		(bounds.min.z + bounds.max.z) * 0.5f
	};
}

static void LogPreviewBoundsComparison(const Bounds3& identityBounds, const Bounds3& normalizedNodeWorldBounds) {
	if (!identityBounds.valid || !normalizedNodeWorldBounds.valid) {
		return;
	}
	const float identityRadius = BoundsRadius(identityBounds);
	const float normalizedRadius = BoundsRadius(normalizedNodeWorldBounds);
	if (identityRadius <= 0.000001f || normalizedRadius <= 0.000001f) {
		return;
	}
	const DirectX::XMFLOAT3 identityCenter = BoundsCenter(identityBounds);
	const DirectX::XMFLOAT3 normalizedCenter = BoundsCenter(normalizedNodeWorldBounds);

	const float radiusRatio = normalizedRadius / identityRadius;
	const float axisTolerance = identityRadius * 0.05f;
	const bool looksLikeYAxisMovedToZ =
		std::fabs(normalizedCenter.y - identityCenter.z) <= axisTolerance &&
		std::fabs(normalizedCenter.z - identityCenter.y) <= axisTolerance;
	printf("[Scene] GLB preview bounds compare identity->nodeWorldNormalized: radiusRatio=%.3f centerDelta=(%.3f %.3f %.3f)%s\n",
		radiusRatio,
		normalizedCenter.x - identityCenter.x,
		normalizedCenter.y - identityCenter.y,
		normalizedCenter.z - identityCenter.z,
		looksLikeYAxisMovedToZ ? " likelyAxisConversion=1" : "");
}

static void LogPreviewMeshBounds(const SkinedMeshComponent* mesh) {
	if (!mesh) {
		return;
	}
	Bounds3 identityBounds;
	for (const SkinedMeshSubMesh* subMesh : mesh->mSubMeshes) {
		IncludeSubMeshBounds(identityBounds, subMesh, nullptr);
	}
	PrintBounds3("identity", identityBounds);

	Bounds3 nodeWorldBounds;
	for (const SkinedMeshRenderItem& item : mesh->mRenderItems) {
		if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(mesh->mSubMeshes.size())) {
			continue;
		}
		if (!IsFiniteMatrix(item.mWorldMatrix)) {
			continue;
		}
		IncludeSubMeshBounds(nodeWorldBounds, mesh->mSubMeshes[item.mSubMeshIndex], &item.mWorldMatrix);
	}
	PrintBounds3("nodeWorld", nodeWorldBounds);

	Bounds3 normalizedNodeWorldBounds;
	for (const SkinedMeshRenderItem& item : mesh->mRenderItems) {
		if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(mesh->mSubMeshes.size())) {
			continue;
		}
		DirectX::XMFLOAT4X4 normalizedWorld;
		float removedScale = 1.0f;
		if (!TryBuildPreviewNodeWorldMatrix(item.mWorldMatrix, true, normalizedWorld, removedScale)) {
			continue;
		}
		IncludeSubMeshBounds(normalizedNodeWorldBounds, mesh->mSubMeshes[item.mSubMeshIndex], &normalizedWorld);
	}
	PrintBounds3("nodeWorldNormalized", normalizedNodeWorldBounds);
	LogPreviewBoundsComparison(identityBounds, normalizedNodeWorldBounds);
}

bool GltfPreviewRenderer::Init(
	ID3D12GraphicsCommandList* cmd,
	const std::wstring& modelPath,
	const GltfPreviewIblResources& iblResources,
	bool bakedSceneTake, bool authoredMorphCorrections) {
	IsekaiSiegeAssetLoadTrace::Mark("renderer_reset");
	Shutdown();
	if (!mState) {
		mState = new GltfPreviewRendererState;
	}
	GltfPreviewRendererState& state = *mState;
	state.bakedSceneTake = bakedSceneTake;
	state.authoredMorphCorrections = authoredMorphCorrections && !bakedSceneTake;
	IvgComparisonFile ivgSource;
	std::array<std::uint8_t,32> ivgDigest{};
	std::wstring loadPath=modelPath,ivgArchive;
	bool siegeIvg=false,mistbankIvg=false,stagedIvg=false;
	if (!bakedSceneTake&&!authoredMorphCorrections&&!StagedIvgCatalogRoot().empty()) {
		std::error_code error;
		const auto root=std::filesystem::current_path(error);
		const auto archive=error?std::filesystem::path{}:IsekaiIvgAssetCatalog::Resolve(root,StagedIvgCatalogRoot(),modelPath);
		if (!archive.empty()&&ivgSource.ReadDigest(modelPath,ivgDigest)) {
			ivgArchive=archive.native();
			stagedIvg=true; // loadPath always remains modelPath in this mode.
		}
	}
	if (!bakedSceneTake && !authoredMorphCorrections && !GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true)) {
		const auto bindOriginal=[&](const wchar_t* variable,const char* source,const char* label) {
			if (siegeIvg || GetEnvironmentPath(variable).empty()) return;
			std::error_code error;
			if (!std::filesystem::equivalent(modelPath,source,error) || error) return;
			const auto archive=IvgComparisonInput(variable,L".ivg");
			if (archive.empty() || !ivgSource.ReadDigest(modelPath,ivgDigest)) return;
			ivgArchive=archive;
			siegeIvg=true;
			std::printf("[IVG] %s bound to exact original asset; no model substitution\n",label);
		};
		bindOriginal(L"DX12_ISEKAI_MISTBANK_IVG_ARCHIVE",IsekaiMistbankStreetArt::kAsset,"mistbank frontage");
		mistbankIvg=siegeIvg;
		bindOriginal(L"DX12_ISEKAI_GATEHOUSE_IVG_ARCHIVE",IsekaiCastleGatehouseArt::kAsset,"castle gatehouse");
	}
	// The first visible A/B uses the same authored South Gate placement and
	// explicitly chooses one generated source on both sides. Never substitute
	// the installed map or run this path with campaign saving enabled.
	if (!bakedSceneTake&&!authoredMorphCorrections&&!GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true)&&
		std::filesystem::path(modelPath).filename()==L"double-bridge-south-gate.glb") {
		const auto compare=IvgComparisonInput(L"DX12_ISEKAI_IVG_COMPARE_MODEL",L".glb");
		if (!compare.empty()&&ivgSource.ReadDigest(compare,ivgDigest)) {
			loadPath=compare;
			ivgArchive=IvgComparisonInput(L"DX12_ISEKAI_IVG_COMPARE_ARCHIVE",L".ivg");
			std::printf("[IVG] compareSource=%ls candidate=%d\n",loadPath.c_str(),!ivgArchive.empty());
		}
	}
	state.mesh = new SkinedMeshComponent;
	IsekaiSiegeAssetLoadTrace::Mark("begin_mesh");
	using ProfileClock=std::chrono::steady_clock;
	const bool trackStartup=GetEnvironmentFlag(L"DX12_STARTUP_PROFILE",false);
	const auto geometryStarted=trackStartup ? ProfileClock::now() : ProfileClock::time_point{};
	printf("[Scene] Loading preview model: %ls\n", loadPath.c_str());
	if (!state.mesh->InitFromCgltf(cmd, loadPath.c_str(), bakedSceneTake || state.authoredMorphCorrections,
		state.authoredMorphCorrections)) {
		printf("[Scene] Failed to load preview model: %ls\n", modelPath.c_str());
		state.Shutdown();
		return false;
	}
	if (state.authoredMorphCorrections) {
		const auto& mesh = *state.mesh;
		for (const auto& item : mesh.mRenderItems) {
			const auto node = static_cast<size_t>(item.mNodeIndex);
			const auto sub = static_cast<size_t>(item.mSubMeshIndex);
			if (node >= mesh.mGltfNodes.size() || sub >= mesh.mSubMeshes.size() ||
				!mesh.mSubMeshes[sub] || !mesh.mSubMeshes[sub]->HasMorphTargets()) continue;
			const auto& meshDefaults = mesh.mSubMeshes[sub]->mDefaultMorphWeights;
			const auto& nodeDefaults = mesh.mGltfNodes[node].morphWeights;
			if (state.authoredMorphDefaults.empty()) state.authoredMorphDefaults.resize(mesh.mGltfNodes.size());
			state.authoredMorphDefaults[node] = nodeDefaults.size() == meshDefaults.size() ? nodeDefaults : meshDefaults;
			if (state.authoredMorphTracePrimitive < 0) state.authoredMorphTracePrimitive = item.mSubMeshIndex;
		}
	}
	const auto geometryFinished=trackStartup ? ProfileClock::now() : ProfileClock::time_point{};
	IsekaiSiegeAssetLoadTrace::Mark("mesh_ready");
	if (kGltfBoundsLog) {
		LogPreviewMeshBounds(state.mesh);
	}
	GltfPreviewMaterialFactoryConfig materialConfig;
	materialConfig.textureLog = kGltfTextureLog;
	materialConfig.authoredStaticPbr = IsRigidAsset();
	materialConfig.characterMaterialFixups = !bakedSceneTake && !materialConfig.authoredStaticPbr &&
		GetEnvironmentFlag(L"DX12_GLTF_CHARACTER_MATERIALS", true);
	materialConfig.textureMips = GetEnvironmentFlag(L"DX12_GLTF_TEXTURE_MIPS", true);
	materialConfig.textureGpuMips = GetEnvironmentFlag(L"DX12_GLTF_TEXTURE_GPU_MIPS", true);
	materialConfig.emissiveScale = GetEnvironmentFloat(L"DX12_GLTF_EMISSIVE_SCALE", materialConfig.authoredStaticPbr ? 1.0f : 2.0f);
	materialConfig.emissiveTintR = GetEnvironmentFloat(L"DX12_GLTF_EMISSIVE_TINT_R", materialConfig.authoredStaticPbr ? 1.0f : 0.20f);
	materialConfig.emissiveTintG = GetEnvironmentFloat(L"DX12_GLTF_EMISSIVE_TINT_G", materialConfig.authoredStaticPbr ? 1.0f : 0.85f);
	materialConfig.emissiveTintB = GetEnvironmentFloat(L"DX12_GLTF_EMISSIVE_TINT_B", materialConfig.authoredStaticPbr ? 1.0f : 1.40f);
	materialConfig.hairIblSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_HAIR_IBL_SPECULAR", 0.12f);
	materialConfig.hairDirectSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_HAIR_DIRECT_SPECULAR", 0.72f);
	materialConfig.hairMinRoughness = GetEnvironmentFloat(L"DX12_GLTF_HAIR_MIN_ROUGHNESS", 0.48f);
	materialConfig.hairDiffuseIblScale = GetEnvironmentFloat(L"DX12_GLTF_HAIR_DIFFUSE_IBL", 0.62f);
	materialConfig.hairNormalScale = GetEnvironmentFloat(L"DX12_GLTF_HAIR_NORMAL_SCALE", 0.34f);
	materialConfig.hairScatterStrength = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SCATTER", 0.28f);
	materialConfig.hairRimTransmission = GetEnvironmentFloat(L"DX12_GLTF_HAIR_RIM_TRANSMISSION", 0.22f);
	materialConfig.hairAnisotropy = GetEnvironmentFloat(L"DX12_GLTF_HAIR_ANISOTROPY", 0.78f);
	materialConfig.hairSecondarySpecular = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SECONDARY_SPECULAR", 0.35f);
	materialConfig.hairSpecularShift = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SPECULAR_SHIFT", 0.18f);
	materialConfig.hairFiberVisibility = GetEnvironmentFloat(L"DX12_GLTF_HAIR_FIBER_VISIBILITY", 0.65f);
	materialConfig.hairLightingNormalBlend = GetEnvironmentFloat(L"DX12_GLTF_HAIR_LIGHTING_NORMAL_BLEND", 0.22f);
	materialConfig.hairShadowNormalOffset = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SHADOW_NORMAL_OFFSET", 0.010f);
	materialConfig.hairShadowReceiverBias = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SHADOW_RECEIVER_BIAS", 0.0009f);
	materialConfig.hairShadowStrength = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SHADOW_STRENGTH", 0.78f);
	materialConfig.hairShadowPcfRadius = GetEnvironmentFloat(L"DX12_GLTF_HAIR_SHADOW_PCF_RADIUS", 1.45f);
	materialConfig.hairAlphaMode = (std::max)(0, (std::min)(2, GetEnvironmentInt(L"DX12_GLTF_HAIR_ALPHA_MODE", 1)));
	materialConfig.hairForceAlphaBlend = GetEnvironmentFlag(L"DX12_GLTF_HAIR_FORCE_ALPHA_BLEND", false);
	if (materialConfig.hairForceAlphaBlend) {
		materialConfig.hairAlphaMode = 2;
	}
	materialConfig.hairAlphaCutoff = GetEnvironmentFloat(L"DX12_GLTF_HAIR_ALPHA_CUTOFF", 0.34f);
	materialConfig.hairAlphaSoftness = GetEnvironmentFloat(L"DX12_GLTF_HAIR_ALPHA_SOFTNESS", 0.22f);
	materialConfig.hairAlphaDitherStrength = GetEnvironmentFloat(L"DX12_GLTF_HAIR_ALPHA_DITHER", 0.0f);
	materialConfig.hairAlphaBoost = GetEnvironmentFloat(L"DX12_GLTF_HAIR_ALPHA_BOOST", 1.12f);
	materialConfig.skinIblSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_SKIN_IBL_SPECULAR", 0.18f);
	materialConfig.skinDirectSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_SKIN_DIRECT_SPECULAR", 0.54f);
	materialConfig.skinMinRoughness = GetEnvironmentFloat(L"DX12_GLTF_SKIN_MIN_ROUGHNESS", 0.54f);
	materialConfig.skinDiffuseIblScale = GetEnvironmentFloat(L"DX12_GLTF_SKIN_DIFFUSE_IBL", 0.82f);
	materialConfig.skinNormalScale = GetEnvironmentFloat(L"DX12_GLTF_SKIN_NORMAL_SCALE", 0.24f);
	materialConfig.skinSubsurfaceStrength = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SUBSURFACE", 0.48f);
	materialConfig.skinBackScatter = GetEnvironmentFloat(L"DX12_GLTF_SKIN_BACK_SCATTER", 0.18f);
	materialConfig.skinWrapLighting = GetEnvironmentFloat(L"DX12_GLTF_SKIN_WRAP_LIGHTING", 0.42f);
	materialConfig.skinCavityStrength = GetEnvironmentFloat(L"DX12_GLTF_SKIN_CAVITY", 0.52f);
	materialConfig.skinSheenStrength = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHEEN", 0.11f);
	materialConfig.skinBloodTint = GetEnvironmentFloat(L"DX12_GLTF_SKIN_BLOOD_TINT", 0.18f);
	materialConfig.skinLightingNormalBlend = GetEnvironmentFloat(L"DX12_GLTF_SKIN_LIGHTING_NORMAL_BLEND", 0.40f);
	materialConfig.skinShadowNormalOffset = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHADOW_NORMAL_OFFSET", 0.014f);
	materialConfig.skinShadowReceiverBias = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHADOW_RECEIVER_BIAS", 0.0008f);
	materialConfig.skinShadowStrength = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHADOW_STRENGTH", 0.88f);
	materialConfig.skinShadowPcfRadius = GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHADOW_PCF_RADIUS", 1.25f);
	materialConfig.eyeIblSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_EYE_IBL_SPECULAR", 0.28f);
	materialConfig.eyeDirectSpecularScale = GetEnvironmentFloat(L"DX12_GLTF_EYE_DIRECT_SPECULAR", 0.95f);
	materialConfig.eyeMinRoughness = GetEnvironmentFloat(L"DX12_GLTF_EYE_MIN_ROUGHNESS", 0.16f);
	materialConfig.eyeDiffuseIblScale = GetEnvironmentFloat(L"DX12_GLTF_EYE_DIFFUSE_IBL", 0.82f);
	materialConfig.eyeNormalScale = GetEnvironmentFloat(L"DX12_GLTF_EYE_NORMAL_SCALE", 0.30f);
	materialConfig.eyeWetness = GetEnvironmentFloat(L"DX12_GLTF_EYE_WETNESS", 0.85f);
	materialConfig.eyeIrisDepth = GetEnvironmentFloat(L"DX12_GLTF_EYE_IRIS_DEPTH", 0.36f);
	materialConfig.eyeLimbalStrength = GetEnvironmentFloat(L"DX12_GLTF_EYE_LIMBAL", 0.42f);
	materialConfig.eyeScleraWhiten = GetEnvironmentFloat(L"DX12_GLTF_EYE_SCLERA_WHITEN", 0.42f);
	materialConfig.eyeCorneaSpecular = GetEnvironmentFloat(L"DX12_GLTF_EYE_CORNEA_SPECULAR", 0.90f);
	materialConfig.eyePupilGuard = GetEnvironmentFloat(L"DX12_GLTF_EYE_PUPIL_GUARD", 0.70f);
	materialConfig.eyeLightingNormalBlend = GetEnvironmentFloat(L"DX12_GLTF_EYE_LIGHTING_NORMAL_BLEND", 0.12f);
	materialConfig.eyeShadowNormalOffset = GetEnvironmentFloat(L"DX12_GLTF_EYE_SHADOW_NORMAL_OFFSET", 0.008f);
	materialConfig.eyeShadowReceiverBias = GetEnvironmentFloat(L"DX12_GLTF_EYE_SHADOW_RECEIVER_BIAS", 0.0006f);
	materialConfig.eyeShadowStrength = GetEnvironmentFloat(L"DX12_GLTF_EYE_SHADOW_STRENGTH", 0.82f);
	materialConfig.eyeShadowPcfRadius = GetEnvironmentFloat(L"DX12_GLTF_EYE_SHADOW_PCF_RADIUS", 1.20f);
	const auto materialStarted=trackStartup ? ProfileClock::now() : ProfileClock::time_point{};
	IsekaiSiegeAssetLoadTrace::Mark("begin_material_set");
	GltfPreviewMaterialSet materialSet = CreateGltfPreviewMaterialSet(
		cmd,
		state.mesh->mGltfMaterials,
		state.mesh->mGltfImages,
		loadPath,
		state.mesh->mUseDoubleSidedMaterial,
		iblResources,
		materialConfig);
	IsekaiSiegeAssetLoadTrace::Mark("material_set_ready");
	if (trackStartup) {
		const auto ms=[](auto interval) { return std::chrono::duration<double,std::milli>(interval).count(); };
		const double geom=ms(geometryFinished-geometryStarted), materials=ms(ProfileClock::now()-materialStarted);
		if (geom+materials>=100.0) {
			printf("[Startup] glTF load split geometryMs=%.3f materialsMs=%.3f path=%ls\n",
				geom,materials,modelPath.c_str());
			fflush(stdout);
		}
	}
	state.fallbackMaterial = materialSet.fallbackMaterial;
	state.materials = std::move(materialSet.materials);
	state.sharedMaterialTextures = std::move(materialSet.sharedTextures);
	if (!state.fallbackMaterial || std::any_of(state.materials.begin(), state.materials.end(),
		[](const Material* material) { return material == nullptr; })) {
		fprintf(stderr, "[glTF] refusing incomplete material set: %ls\n", modelPath.c_str());
		state.Shutdown();
		return false;
	}
	if (!ivgArchive.empty()&&IsRigidAsset()&&!state.materials.empty()&&state.materials.size()<=Ivg::IndirectLayout::MaxMaterials) {
		// The staged transport is independent of renderer tuning. Only the exact
		// pinned no-save A/B requests the same retained shader/culling profile as
		// the earlier comparison. Generic catalogs keep their conservative mode.
		std::error_code stagedReviewSourceError;
		const bool stagedRetainedReview=stagedIvg&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_STAGED_RETAINED_REVIEW",false)&&
			std::filesystem::equivalent(modelPath,IsekaiMistbankStreetArt::kAsset,stagedReviewSourceError)&&!stagedReviewSourceError;
		const bool retainedTuning=mistbankIvg||stagedRetainedReview;
		bool opaque=true;
		for (const auto& material:state.mesh->mGltfMaterials) opaque&=material.alphaMode==CgltfAlphaMode::Opaque;
		if (opaque) {
			auto candidate=std::make_unique<GltfIvgCandidate>();
			const bool admitted=!stagedIvg||candidate->stagedLease.TryAcquire();
			if (!admitted) candidate.reset();
			if (admitted) {
			if (stagedIvg) candidate->stagedSource=modelPath;
			if (stagedIvg&&!stagedRetainedReview&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_STAGED_MULTI_PLACEMENT",false))
				candidate->placementLanes=Ivg::MaxPlacementLanes;
			const bool parallel=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_PARALLEL",false);
			const bool stableDemand=stagedIvg?candidate->placementLanes>1&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_STAGED_STABLE_DEMAND",false):
				GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_STABLE_DEMAND",false);
			candidate->earlyCull=stagedIvg||(mistbankIvg&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_EARLY_UNION_CULL",false));
			candidate->sparsePageWork=candidate->earlyCull&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_SELECTED_PAGE_WORK",false));
			candidate->separateViewWork=candidate->sparsePageWork&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_PER_VIEW_COMMANDS",false));
			candidate->inheritViews=candidate->separateViewWork&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_INHERIT_VIEW_MASKS",false));
			candidate->nodeQueue=candidate->inheritViews&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_NODE_QUEUE",false));
			candidate->rootTraversal=candidate->nodeQueue&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_ROOT_TRAVERSAL",false));
			candidate->flatResidentLeaf=candidate->rootTraversal&&(stagedIvg||GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_FLAT_RESIDENT_LEAF",false));
			candidate->batchLegacyFallback=mistbankIvg&&candidate->flatResidentLeaf&&
				GetEnvironmentFlag(L"DX12_ISEKAI_MISTBANK_PLAYER_DLSS_REVIEW",false)&&
				GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_BATCH_LEGACY_FALLBACK",false);
			candidate->batchLegacyColor=candidate->batchLegacyFallback&&
				GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_BATCH_LEGACY_COLOR",false);
			candidate->colorOccluders=retainedTuning&&candidate->flatResidentLeaf&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_OPAQUE_WALLS",false);
			candidate->receiverFootprint=retainedTuning&&candidate->flatResidentLeaf&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_RECEIVER_FOOTPRINT",false);
			if (candidate->flatResidentLeaf&&retainedTuning) {
				const auto color=GetEnvironmentPath(L"DX12_ISEKAI_IVG_COMPARE_COLOR_VARIANT");
				if (color==L"early") candidate->colorVariant=Ivg::ColorVariant::Early;
				else if (color==L"packed") candidate->colorVariant=Ivg::ColorVariant::Packed;
				else if (color==L"both") candidate->colorVariant=Ivg::ColorVariant::Both;
			}
			candidate->viewStatistics=mistbankIvg&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_VIEW_STATISTICS",false);
			candidate->viewTiming=mistbankIvg&&GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_VIEW_TIMING",false);
			// A bring-up ceiling, not the formal matched-VRAM benchmark budget.
			const unsigned budgetShare=stagedIvg?kStagedIvgSlots:1;
			const std::uint64_t indexBudget=candidate->nodeQueue?(1ull<<20)/budgetShare:0;
			if (candidate->stream.Create((32ull<<20)/budgetShare,384/budgetShare,16/budgetShare,indexBudget)&&
				candidate->visibility.Create((2ull<<20)/budgetShare-indexBudget,(2ull<<20)/budgetShare,(1ull<<20)/budgetShare,
					!stagedIvg&&parallel,stableDemand,candidate->earlyCull,candidate->sparsePageWork,candidate->inheritViews,candidate->nodeQueue,candidate->rootTraversal,candidate->placementLanes)) {
				std::printf("[IVG] selection=%s stableDemand=%d\n",parallel?"parallel-levels":"group-per-instance",stableDemand);
				if (candidate->rootTraversal) std::printf("[IVG] rootTraversal=1 scope=fully_resident_frontier\n");
				if (candidate->earlyCull) std::printf("[IVG] earlyUnionCull=1 scope=opaque_and_sun_cascades_before_commands\n");
				if (candidate->sparsePageWork&&!candidate->nodeQueue) std::printf("[IVG] selectedPageWork=1 scope=exact_union_cut\n");
				candidate->asset=candidate->stream.OpenArchive(ivgArchive.c_str(),ivgDigest,
					static_cast<std::uint32_t>(state.materials.size()),siegeIvg||stagedIvg,candidate->colorOccluders);
				if (candidate->asset) state.ivg=std::move(candidate);
			}
			} else std::printf("[IVG] stagedCatalog capacity source=\"%ls\" legacy=1\n",modelPath.c_str());
		}
		if (stagedIvg) {
			std::printf("[IVG] stagedCatalog queued=%d source=\"%ls\" archive=\"%ls\"\n",
				state.ivg?1:0,modelPath.c_str(),ivgArchive.c_str());
			if (stagedRetainedReview&&state.ivg) std::printf("[IVG] stagedRetainedReview source=\"%ls\" packed=%d opaqueWalls=%d receiverFootprint=%d\n",
				modelPath.c_str(),state.ivg->colorVariant==Ivg::ColorVariant::Packed,state.ivg->colorOccluders,state.ivg->receiverFootprint);
		}
		if (!state.ivg) std::printf("[IVG] candidate rejected at glTF initialization; using same-source legacy\n");
	}
	// Both accelerated character paths exclude items without a skin. Static
	// world meshes need neither duplicate descriptor heaps nor skin constants.
	if (std::any_of(state.mesh->mRenderItems.begin(), state.mesh->mRenderItems.end(),
		[](const SkinedMeshRenderItem& item) { return item.mSkinIndex >= 0; })) {
		CreateInstancedPreviewMaterialVariants(state);
	}
	printf("[Scene] GLB preview initialized: submeshes=%zu renderItems=%zu materials=%zu skins=%zu animations=%zu runtimeClips=%zu\n",
		state.mesh->mSubMeshes.size(),
		state.mesh->mRenderItems.size(),
		state.materials.size(),
		state.mesh->mGltfSkins.size(),
		state.mesh->mGltfAnimations.size(),
		state.mesh->mRuntimeAnimationClips.size());
	const bool ready = state.IsReady();
	if (!ready) {
		state.Shutdown();
	}
	return ready;
}

bool GltfPreviewRenderer::AppendAnimationClips(const std::wstring& animationPath) {
	if (!mState || !mState->mesh || animationPath.empty()) {
		return false;
	}
	const bool appended = mState->mesh->AppendAnimationClipsFromCgltf(animationPath.c_str());
	// Animation imports can revoke rigid eligibility. A complete model reload
	// already constructs a fresh renderer state.
	mState->rigidOpaqueForwardPlan.Invalidate();
	if (appended) {
		mState->sharedNodeAnimationCache.clear();
		mState->sharedPaletteCache.clear();
		printf("[Scene] GLB external animation ready: %ls runtimeClips=%zu\n",
			animationPath.c_str(),
			mState->mesh->mRuntimeAnimationClips.size());
	}
	return appended;
}

bool GltfPreviewRenderer::IsReady() const {
	return mState && mState->IsReady();
}

static bool BuildBakedSceneSkinPalettes(const SkinedMeshComponent& mesh,
	const CgltfRuntimeNodeAnimationResult& sample,
	std::vector<std::vector<DirectX::XMFLOAT4X4>>& palettes) {
	using namespace DirectX;
	palettes.clear();
	if (mesh.mGltfSkins.empty() || !sample.success || !sample.finite) return false;
	palettes.resize(mesh.mGltfSkins.size());
	for (size_t i = 0; i < mesh.mGltfSkins.size(); ++i) {
		const auto& skin = mesh.mGltfSkins[i];
		if (skin.jointNodeIndices.empty() || skin.jointNodeIndices.size() != skin.inverseBindMatrices.size()) return false;
		XMMATRIX toDrawSpace = XMMatrixIdentity();
		if (skin.paletteMode != CgltfSkinPaletteMode::SourceWorld) {
			const auto item = std::find_if(mesh.mRenderItems.begin(),mesh.mRenderItems.end(),[i](const auto& x) {
				return x.mSkinIndex == static_cast<int>(i);
			});
			if (item == mesh.mRenderItems.end()) return false;
			for (auto x = item; x != mesh.mRenderItems.end(); ++x)
				if (x->mSkinIndex == static_cast<int>(i) && x->mNodeIndex != item->mNodeIndex) return false;
			toDrawSpace = XMMatrixInverse(nullptr,XMLoadFloat4x4(&item->mWorldMatrix));
		}
		auto& palette=palettes[i];
		palette.resize(skin.jointNodeIndices.size());
		for (size_t j=0;j<palette.size();++j) {
			const int node=skin.jointNodeIndices[j];
			if (node < 0 || node >= static_cast<int>(sample.nodeWorldMatrices.size())) return false;
			XMStoreFloat4x4(&palette[j],XMLoadFloat4x4(&skin.inverseBindMatrices[j]) *
				XMLoadFloat4x4(&sample.nodeWorldMatrices[node]) * toDrawSpace);
			if (!IsFiniteMatrix(palette[j])) return false;
		}
	}
	return true;
}

bool GltfPreviewRenderer::SampleBakedSceneSkinPalettes(float seconds,
	std::vector<std::vector<DirectX::XMFLOAT4X4>>& palettes) const {
	palettes.clear();
	if (!mState || !mState->mesh || !std::isfinite(seconds)) return false;
	const auto& mesh = *mState->mesh;
	if (mesh.mGltfAnimations.size() != 1 || mesh.mGltfSkins.empty()) return false;
	CgltfRuntimeNodeAnimationResult sample{};
	return BuildCgltfRuntimeNodeAnimationWorldMatrices(mesh.mGltfNodes,mesh.mGltfAnimations,0,seconds,sample) &&
		BuildBakedSceneSkinPalettes(mesh,sample,palettes);
}

bool GltfPreviewRenderer::SampleAuthoredPose(const char* exactClip, float seconds,
	float nativeWindow, bool loop, GltfAuthoredPoseSample& sample, const GltfAuthoredPoseBlend* blend, bool sampleMorphs) const {
	sample = {};
	if (!IsReady() || !mState->mesh || !exactClip || !*exactClip || !std::isfinite(seconds) ||
		!std::isfinite(nativeWindow) || nativeWindow < 0.f) return false;
	const auto& mesh = *mState->mesh;
	// These authored bodies have one explicit target skin. Reject duplicate
	// clip names or a clip targeting another skeleton; never use index zero.
	if (mesh.mGltfSkins.size() != 1) return false;
	const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(mState->mesh, 0);
	if (skeletonIndex < 0) return false;
	const auto resolve = [&](const char* name,float clock,float window,bool looping,
		int& index,float& time,float& duration) {
		if (!name || !*name || !std::isfinite(clock) || !std::isfinite(window) || window < 0.f) return false;
		const std::string importedSuffix = std::string("__")+name;
		index=-1;
		for (size_t i=0;i<mesh.mRuntimeAnimationClips.size();++i) {
			const auto& candidate=mesh.mRuntimeAnimationClips[i];
			const bool importedMatch=candidate.name.size()>importedSuffix.size() &&
				candidate.name.compare(candidate.name.size()-importedSuffix.size(),importedSuffix.size(),importedSuffix)==0;
			if ((candidate.name!=name && !importedMatch) || candidate.skeletonIndex!=skeletonIndex) continue;
			if (index>=0) return false;
			index=static_cast<int>(i);
		}
		if (index<0) return false;
		const auto& clip=mesh.mRuntimeAnimationClips[index];
		if (!(clip.endTime>clip.startTime) || !std::isfinite(clip.endTime)) return false;
		duration=clip.endTime-clip.startTime;
		const float local=window>0.f ? duration*std::clamp(clock/window,0.f,1.f) : (std::max)(0.f,clock);
		time=looping ? clip.startTime+std::fmod(local,duration)
			: (std::min)(clip.startTime+local,std::nextafter(clip.endTime,clip.startTime));
		return true;
	};
	int clipIndex=-1;
	float time=0.f,duration=0.f;
	if (!resolve(exactClip,seconds,nativeWindow,loop,clipIndex,time,duration)) return false;
	CgltfRuntimePoseBlend secondary{};
	if (blend) {
		if (!std::isfinite(blend->weight) || blend->weight < 0.f || blend->weight > 1.f) return false;
		secondary.weight=blend->weight;
		secondary.includesJoint=blend->includesJoint;
		float secondaryDuration=0.f;
		if (secondary.weight>0.f && !resolve(blend->exactClip,blend->seconds,blend->nativeWindow,blend->loop,
			secondary.clipIndex,secondary.timeSeconds,secondaryDuration)) return false;
	}
	// Gameplay keeps authority for translation/collision. Target clips are
	// authored in-place; no pose adjustment or global height normalization.
	CgltfRuntimeAnimationPaletteResult pose{};
	if (!BuildCgltfRuntimeAnimationPalette(mesh.mRuntimeSkeletons,mesh.mRuntimeAnimationClips,
		skeletonIndex,clipIndex,time,256,pose,nullptr,blend ? &secondary : nullptr) ||
		!pose.success || !pose.finite || pose.sampledChannelCount == 0)
		return false;
	const auto& joints = mesh.mRuntimeSkeletons[skeletonIndex].joints;
	if (pose.jointModelMatrices.size() != joints.size() || pose.palette.size() != joints.size())
		return false;
	for (size_t i=0;i<joints.size();++i) {
		if (!IsFiniteMatrix(pose.jointModelMatrices[i])) { sample = {}; return false; }
		sample.joints.emplace_back(joints[i].name,pose.jointModelMatrices[i]);
	}
	sample.palettes.push_back(std::move(pose.palette));
	sample.sampleTime=pose.sampleTime;
	sample.duration=duration;
	sample.secondarySampleTime=pose.secondarySampleTime;
	sample.secondaryWeight=pose.secondaryWeight;
	if (sampleMorphs && !mState->authoredMorphDefaults.empty()) {
		// Use the raw source index, not the runtime clip index (appended clips
		// and skeleton partitions can shift those independently).
		const auto sampleAt = [&](int clip,float sourceTime) {
			return GltfAuthoredMorph::Sample(mState->authoredMorphDefaults,mesh.mGltfAnimations,
				mesh.mRuntimeAnimationClips[clip].sourceAnimationIndex,sourceTime);
		};
		sample.morphWeights=sampleAt(clipIndex,pose.sampleTime);
		// A legs-only gait or head accent cannot erase a full-body corrective.
		if (blend && !blend->includesJoint && secondary.clipIndex >= 0 && pose.secondaryWeight > 0.f)
			GltfAuthoredMorph::Blend(sample.morphWeights,
				sampleAt(secondary.clipIndex,pose.secondarySampleTime),pose.secondaryWeight);
	}
	return true;
}

bool GltfPreviewRenderer::ReadAuthoredBindJoint(const char* exactJoint, DirectX::XMFLOAT4X4& out) const {
	if (!IsReady() || !mState->mesh || !exactJoint || !*exactJoint || mState->mesh->mGltfSkins.size() != 1)
		return false;
	const auto& mesh = *mState->mesh;
	const int index = FindRuntimeSkeletonIndexForSkin(mState->mesh,0);
	if (index < 0) return false;
	const CgltfRuntimeJointData* match = nullptr;
	for (const auto& joint : mesh.mRuntimeSkeletons[index].joints) {
		if (joint.name != exactJoint) continue;
		if (match) return false;
		match = &joint;
	}
	if (!match || !IsFiniteMatrix(match->jointWorldMatrix)) return false;
	out=match->jointWorldMatrix;
	return true;
}

bool GltfPreviewRenderer::ApplyAuthoredModelPoseOverrides(GltfAuthoredPoseSample& sample,
	const std::vector<std::pair<std::string, DirectX::XMFLOAT4X4>>& overrides) const {
	using namespace DirectX;
	constexpr size_t kMaxPoseOverrides=16; // One torso chain plus both arms.
	if (!IsReady() || !mState->mesh || overrides.empty() || overrides.size()>kMaxPoseOverrides ||
		mState->mesh->mGltfSkins.size()!=1 || sample.palettes.size()!=1) return false;
	const auto& mesh=*mState->mesh;
	const int index=FindRuntimeSkeletonIndexForSkin(mState->mesh,0);
	if (index<0) return false;
	const auto& skeleton=mesh.mRuntimeSkeletons[index];
	if (sample.joints.size()!=skeleton.joints.size() || sample.palettes[0].size()!=sample.joints.size())
		return false;
	const auto meshInverse=skeleton.paletteMode==CgltfSkinPaletteMode::SourceMeshLocal &&
		skeleton.hasMeshBindTransformInverse ? XMLoadFloat4x4(&skeleton.meshBindTransformInverse) : XMMatrixIdentity();
	struct Edit { size_t index; XMFLOAT4X4 pose, skin; };
	std::array<Edit,kMaxPoseOverrides> edits{};
	size_t count=0;
	for (const auto& [name,model] : overrides) {
		const auto match=std::find_if(sample.joints.begin(),sample.joints.end(),
			[&](const auto& value){return value.first==name;});
		if (match==sample.joints.end()) return false;
		const size_t j=static_cast<size_t>(match-sample.joints.begin());
		if (skeleton.joints[j].name!=name || std::any_of(edits.begin(),edits.begin()+count,
			[&](const auto& edit){return edit.index==j;})) return false;
		Edit& out=edits[count++];
		out.index=j;
		out.pose=model;
		XMStoreFloat4x4(&out.skin,XMLoadFloat4x4(&skeleton.joints[j].inverseBindMatrix) *
			XMLoadFloat4x4(&model) * meshInverse);
		if (!IsFiniteMatrix(out.skin)) return false;
	}
	for (size_t i=0;i<count;++i) {
		auto& edit=edits[i];
		sample.joints[edit.index].second=edit.pose;
		sample.palettes[0][edit.index]=edit.skin;
	}
	return true;
}

bool GltfPreviewRenderer::BlendAuthoredPoseFromSnapshot(GltfAuthoredPoseSample& sample,
	const std::vector<std::pair<std::string,DirectX::XMFLOAT4X4>>& previous,
	float previousWeight) const {
	using namespace DirectX;
	if (!std::isfinite(previousWeight) || previousWeight < 0.f || previousWeight > 1.f) return false;
	if (previousWeight == 0.f) return true; // Contact/window endpoints keep the exact original sample.
	if (!IsReady() || !mState->mesh || mState->mesh->mGltfSkins.size() != 1 || sample.palettes.size() != 1)
		return false;
	const int index = FindRuntimeSkeletonIndexForSkin(mState->mesh, 0);
	if (index < 0) return false;
	const auto& skeleton = mState->mesh->mRuntimeSkeletons[index];
	const size_t count = skeleton.joints.size();
	if (!count || count > 256 || sample.joints.size() != count || previous.size() != count ||
		sample.palettes[0].size() != count) return false;
	for (size_t j = 0; j < count; ++j) {
		const auto& name = skeleton.joints[j].name;
		if (sample.joints[j].first != name || previous[j].first != name ||
			!IsFiniteMatrix(sample.joints[j].second) || !IsFiniteMatrix(previous[j].second)) return false;
	}
	const auto meshInverse = skeleton.paletteMode == CgltfSkinPaletteMode::SourceMeshLocal &&
		skeleton.hasMeshBindTransformInverse ? XMLoadFloat4x4(&skeleton.meshBindTransformInverse) : XMMatrixIdentity();
	std::array<XMFLOAT4X4,256> model{}, palettes{};
	std::array<unsigned char,256> evaluated{};
	const auto evaluate = [&](auto&& self, size_t j) -> bool {
		if (evaluated[j] != 0) return evaluated[j] == 2;
		evaluated[j] = 1;
		const int parent = skeleton.joints[j].parentJointIndex;
		if (parent >= static_cast<int>(count) || (parent >= 0 && !self(self, static_cast<size_t>(parent)))) return false;
		const auto a = XMLoadFloat4x4(&sample.joints[j].second);
		const auto b = XMLoadFloat4x4(&previous[j].second);
		if (previousWeight == 1.f) {
			model[j] = previous[j].second;
		} else {
			const auto aLocal = parent < 0 ? a : a * XMMatrixInverse(nullptr,XMLoadFloat4x4(&sample.joints[parent].second));
			const auto bLocal = parent < 0 ? b : b * XMMatrixInverse(nullptr,XMLoadFloat4x4(&previous[parent].second));
			XMVECTOR as, ar, at, bs, br, bt;
			if (!XMMatrixDecompose(&as,&ar,&at,aLocal) || !XMMatrixDecompose(&bs,&br,&bt,bLocal)) return false;
			const auto local = XMMatrixScalingFromVector(XMVectorLerp(as,bs,previousWeight)) *
				XMMatrixRotationQuaternion(XMQuaternionNormalize(XMQuaternionSlerp(ar,br,previousWeight))) *
				XMMatrixTranslationFromVector(XMVectorLerp(at,bt,previousWeight));
			XMStoreFloat4x4(&model[j],parent < 0 ? local : local * XMLoadFloat4x4(&model[parent]));
		}
		XMStoreFloat4x4(&palettes[j],XMLoadFloat4x4(&skeleton.joints[j].inverseBindMatrix) * XMLoadFloat4x4(&model[j]) * meshInverse);
		if (!IsFiniteMatrix(model[j]) || !IsFiniteMatrix(palettes[j])) return false;
		evaluated[j] = 2;
		return true;
	};
	for (size_t j = 0; j < count; ++j) if (!evaluate(evaluate,j)) return false;
	for (size_t j = 0; j < count; ++j) {
		sample.joints[j].second = model[j];
		sample.palettes[0][j] = palettes[j];
	}
	sample.secondaryWeight = previousWeight;
	return true;
}

bool GltfPreviewRenderer::BuildAuthoredSkinPalettes(
	const std::vector<std::pair<std::string, DirectX::XMFLOAT4X4>>& jointDeltas,
	std::vector<std::vector<DirectX::XMFLOAT4X4>>& palettes) const {
	using namespace DirectX;
	if (!IsReady() || !mState->mesh) return false;
	const auto& mesh = *mState->mesh;
	if (mesh.mGltfSkins.empty()) return false;
	palettes.resize(mesh.mGltfSkins.size());
	for (size_t i = 0; i < mesh.mGltfSkins.size(); ++i) {
		const auto& skin = mesh.mGltfSkins[i];
		const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(mState->mesh, static_cast<int>(i));
		if (!skin.bindPosePaletteValid || skeletonIndex < 0) return false;
		const auto& joints = mesh.mRuntimeSkeletons[skeletonIndex].joints;
		if (joints.size() != skin.bindPosePalette.size() || joints.size() > 256) return false;
		auto& palette = palettes[i];
		palette = skin.bindPosePalette;
		const bool meshLocal = skin.paletteMode == CgltfSkinPaletteMode::SourceMeshLocal && skin.hasMeshBindTransformInverse;
		const XMMATRIX fromModel = meshLocal ? XMLoadFloat4x4(&skin.meshBindTransformInverse) : XMMatrixIdentity();
		const XMMATRIX toModel = XMMatrixInverse(nullptr, fromModel);
		for (size_t j = 0; j < joints.size(); ++j) {
			const auto delta = std::find_if(jointDeltas.begin(), jointDeltas.end(),
				[&](const auto& value) { return value.first == joints[j].name; });
			if (delta == jointDeltas.end()) {
				if (j < skin.weightedJoints.size() && skin.weightedJoints[j]) return false;
				continue;
			}
			XMStoreFloat4x4(&palette[j], XMLoadFloat4x4(&palette[j]) * toModel *
				XMLoadFloat4x4(&delta->second) * fromModel);
			if (!IsFiniteMatrix(palette[j])) return false;
		}
	}
	return true;
}

bool GltfPreviewRenderer::IsRigidAsset() const {
	if (!mState || !mState->mesh) return false;
	const auto& mesh = *mState->mesh;
	return mesh.mGltfSkins.empty() && mesh.mRuntimeAnimationClips.empty() &&
		std::none_of(mesh.mSubMeshes.begin(), mesh.mSubMeshes.end(),
			[](const auto* sub) { return sub && sub->HasMorphTargets(); });
}

GltfInstanceTintUploadStats GltfPreviewRenderer::GetInstanceTintUploadStats() const {
	return mState ? mState->objectConstantPages.Stats() : GltfInstanceTintUploadStats{};
}

int GltfPreviewRenderer::GetRuntimeAnimationClipCount() const {
	if (!mState || !mState->mesh) {
		return 0;
	}
	return static_cast<int>(mState->mesh->mRuntimeAnimationClips.size());
}

bool GltfPreviewRenderer::GetRuntimeAnimationClipName(int clipIndex, std::string& outName) const {
	outName.clear();
	if (!mState || !mState->mesh ||
		clipIndex < 0 ||
		clipIndex >= static_cast<int>(mState->mesh->mRuntimeAnimationClips.size())) {
		return false;
	}
	outName = mState->mesh->mRuntimeAnimationClips[clipIndex].name;
	return true;
}

bool GltfPreviewRenderer::GetModelBounds(GltfPreviewModelBounds& outBounds) const {
	outBounds = {};
	if (!IsReady() || !mState || !mState->mesh) {
		return false;
	}
	Bounds3 bounds;
	for (const SkinedMeshSubMesh* subMesh : mState->mesh->mSubMeshes) {
		IncludeSubMeshBounds(bounds, subMesh, nullptr);
	}
	if (!bounds.valid) {
		return false;
	}
	outBounds.valid = true;
	outBounds.min = bounds.min;
	outBounds.max = bounds.max;
	outBounds.height = bounds.max.y - bounds.min.y;
	outBounds.radius = BoundsRadius(bounds);
	return true;
}

void GltfPreviewRenderer::Shutdown() {
	if (!mState) {
		return;
	}
	mState->Shutdown();
	delete mState;
	mState = nullptr;
}

void GltfPreviewRenderer::ReleaseInstanceRuntime(GltfRenderInstanceRuntime& runtime) {
	ReleaseGltfInstancePrivateState(runtime);
}

static Material* ResolvePreviewMaterialForItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	return state.ResolveMaterial(item);
}

static Material* ResolvePreviewInstancedMaterialForItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	return state.ResolveInstancedMaterial(item);
}

static Material* ResolvePreviewPaletteInstancedMaterialForItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	return state.ResolvePaletteInstancedMaterial(item);
}

static void SetMaterialShadowRow(Material* material, int index, const DirectX::XMFLOAT4X4& matrix, int row) {
	switch (row) {
	case 0: material->SetVec4(index, matrix._11, matrix._12, matrix._13, matrix._14); break;
	case 1: material->SetVec4(index, matrix._21, matrix._22, matrix._23, matrix._24); break;
	case 2: material->SetVec4(index, matrix._31, matrix._32, matrix._33, matrix._34); break;
	default: material->SetVec4(index, matrix._41, matrix._42, matrix._43, matrix._44); break;
	}
}

static void ApplyPointLightsToPreviewMaterial(Material* material, const RenderFrameContext& ctx) {
	if (!material) {
		return;
	}
	GltfFixtureLightingUniforms::Apply(ctx,[&](int first,const DirectX::XMFLOAT4* values,std::size_t count) {
		material->SetVec4Range(first,values,count);
	});
}

static void ApplyShadowInputsToPreviewMaterial(Material* material, const RenderFrameContext& ctx) {
	if (!material) {
		return;
	}
	constexpr int kShadowTextureSlot = 15;
	constexpr int kShadowVecBase = 8;
	material->EnableFrameSafeBindings();
	auto* shadowMap = ctx.shadowsEnabled ? ctx.shadowMap : nullptr;
	material->SetTextureView(kShadowTextureSlot, shadowMap, MakeShadowMapSrvDesc(shadowMap));
	const ShadowFrameConstants* shadow = ctx.shadowFrameConstantsCpu;
    for(unsigned i=0;i<16;++i) {
        const auto v=(ctx.shadowsEnabled&&shadow)?shadow->fixtureInfo[i]:DirectX::XMFLOAT4{};
        material->SetVec4(29+976+i,v.x,v.y,v.z,v.w);
    }
    if(ctx.shadowsEnabled&&shadow) for(unsigned i=0;i<12;++i) for(int row=0;row<4;++row)
        SetMaterialShadowRow(material,29+928+i*4+row,shadow->fixtureMatrices[i],row);
	DirectX::XMFLOAT3 cameraForward = { 0.0f, 0.0f, 1.0f };
	if (ctx.camera) {
		const DirectX::XMVECTOR forward = ctx.camera->mViewDirection;
		if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(forward)) > 0.000001f) {
			DirectX::XMStoreFloat3(&cameraForward, DirectX::XMVector3Normalize(forward));
		}
	}
	material->SetVec4(38,
		ctx.environmentLightingParams.x,
		ctx.environmentLightingParams.y,
		ctx.environmentLightingParams.z,
		ctx.environmentLightingParams.w);
	material->SetVec4(39,
		ctx.reflectionProbeCenter.x,
		ctx.reflectionProbeCenter.y,
		ctx.reflectionProbeCenter.z,
		ctx.reflectionProbeCenter.w);
	material->SetVec4(40,
		ctx.reflectionProbeExtents.x,
		ctx.reflectionProbeExtents.y,
		ctx.reflectionProbeExtents.z,
		ctx.reflectionProbeExtents.w);
	material->SetVec4(57,ctx.gltfDirectionalKeyScale,0.f,0.f,0.f);
	ApplyPointLightsToPreviewMaterial(material, ctx);
	if (!ctx.shadowsEnabled || !shadow) {
		material->SetVec4(kShadowVecBase + 16, 0.378f, 0.895f, -0.239f, 0.0f);
		material->SetVec4(kShadowVecBase + 17, 0.0f, 0.0006f, 1.0f / 2048.0f, 1.0f);
		material->SetVec4(kShadowVecBase + 18, 120.0f, 120.0f, 120.0f, 120.0f);
		material->SetVec4(kShadowVecBase + 19, 1.0f, 0.0f, 0.0f, 0.0f);
		material->SetVec4(kShadowVecBase + 20, cameraForward.x, cameraForward.y, cameraForward.z, 0.0f);
		return;
	}
	for (int cascadeIndex = 0; cascadeIndex < static_cast<int>(kMaxShadowCascades); ++cascadeIndex) {
		for (int row = 0; row < 4; ++row) {
			SetMaterialShadowRow(material, kShadowVecBase + cascadeIndex * 4 + row, shadow->lightViewProjection[cascadeIndex], row);
		}
	}
	material->SetVec4(kShadowVecBase + 16,
		shadow->lightDirection.x,
		shadow->lightDirection.y,
		shadow->lightDirection.z,
		shadow->lightDirection.w);
	material->SetVec4(kShadowVecBase + 17,
		shadow->shadowParams.x,
		shadow->shadowParams.y,
		shadow->shadowParams.z,
		shadow->shadowParams.w);
	material->SetVec4(kShadowVecBase + 18,
		shadow->cascadeSplits.x,
		shadow->cascadeSplits.y,
		shadow->cascadeSplits.z,
		shadow->cascadeSplits.w);
	material->SetVec4(kShadowVecBase + 19,
		shadow->cascadeParams.x,
		shadow->cascadeParams.y,
		shadow->cascadeParams.z,
		shadow->cascadeParams.w);
	material->SetVec4(kShadowVecBase + 20, cameraForward.x, cameraForward.y, cameraForward.z, 0.0f);
}

static void CopyPreviewMaterialTextureSlotBorrowed(Material* destination, const Material* source, int slot) {
	if (!destination || !source) {
		return;
	}
	ID3D12Resource* texture = source->GetTexture(slot);
	if (!texture) {
		return;
	}
	const D3D12_RESOURCE_DESC desc = texture->GetDesc();
	const DXGI_FORMAT format = desc.Format;
	const int mipCount = (std::max)(1, static_cast<int>(desc.MipLevels));
	if (desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.DepthOrArraySize >= 6) {
		destination->SetTextureCube(slot, format, texture, mipCount, GpuResourceOwnership::Borrowed);
	}
	else {
		destination->SetTexture(slot, format, texture, mipCount, GpuResourceOwnership::Borrowed);
	}
}

static Material* ClonePreviewMaterialWithVertexShader(const Material* source, LPCWSTR vertexShaderPath) {
	if (!source || !source->mGPUProgram || !vertexShaderPath) {
		return nullptr;
	}
	Material* clone = new Material(vertexShaderPath, source->mGPUProgram->mPixelShaderPath.c_str());
	if (!clone->GetDescriptorHeap()) {
		DeleteMaterialCpu(clone);
		return nullptr;
	}
	clone->mbEnableDepthTest = source->mbEnableDepthTest;
	clone->mbEnableWriteDepth = source->mbEnableWriteDepth;
	clone->mbEnableAlphaBlend = source->mbEnableAlphaBlend;
	clone->mD3D12_PRIMITIVE_TOPOLOGY = source->mD3D12_PRIMITIVE_TOPOLOGY;
	clone->mD3D12_PRIMITIVE_TOPOLOGY_TYPE = source->mD3D12_PRIMITIVE_TOPOLOGY_TYPE;
	clone->mD3D12_CULL_MODE = source->mD3D12_CULL_MODE;
	clone->mFrontCounterClockwise = source->mFrontCounterClockwise;
	clone->mbUseStandardPsoDesc = source->mbUseStandardPsoDesc;
	clone->mStandardPsoDesc = source->mStandardPsoDesc;
	clone->mbNeedUpdatePSO = true;
	if (clone->mVec4s && source->mVec4s) {
		memcpy(clone->mVec4s->mData, source->mVec4s->mData, sizeof(clone->mVec4s->mData));
		clone->mVec4s->mbNeedSyncData = true;
	}
	for (int slot = 0; slot < source->GetTextureSlotCount(); ++slot) {
		CopyPreviewMaterialTextureSlotBorrowed(clone, source, slot);
	}
	return clone;
}

static void CreateInstancedPreviewMaterialVariants(GltfPreviewRendererState& state) {
	state.instancedFallbackMaterial = ClonePreviewMaterialWithVertexShader(
		state.fallbackMaterial,
		L"Res/skinned_pbr_instanced_vs.hlsl");
	state.instancedMaterials.assign(state.materials.size(), nullptr);
	for (size_t materialIndex = 0; materialIndex < state.materials.size(); ++materialIndex) {
		state.instancedMaterials[materialIndex] = ClonePreviewMaterialWithVertexShader(
			state.materials[materialIndex],
			L"Res/skinned_pbr_instanced_vs.hlsl");
	}
	state.paletteInstancedFallbackMaterial = ClonePreviewMaterialWithVertexShader(
		state.fallbackMaterial,
		L"Res/skinned_pbr_palette_indexed_vs.hlsl");
	state.paletteInstancedMaterials.assign(state.materials.size(), nullptr);
	for (size_t materialIndex = 0; materialIndex < state.materials.size(); ++materialIndex) {
		state.paletteInstancedMaterials[materialIndex] = ClonePreviewMaterialWithVertexShader(
			state.materials[materialIndex],
			L"Res/skinned_pbr_palette_indexed_vs.hlsl");
	}
}

static int GetPreviewAlphaModeForItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item);

static bool IsPreviewBlendRenderItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	if (!state.mesh ||
		item.mMaterialIndex < 0 ||
		item.mMaterialIndex >= static_cast<int>(state.mesh->mGltfMaterials.size())) {
		return false;
	}
	return GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Blend);
}

static float EstimatePreviewRenderItemDistanceSq(const SkinedMeshRenderItem& item, const SkinedMeshSubMesh* sub, const DirectX::XMFLOAT4& cameraPosition) {
	const DirectX::XMVECTOR localCenter = sub ? DirectX::XMLoadFloat4(&sub->mLocalCenter) : DirectX::XMVectorZero();
	const DirectX::XMMATRIX world = DirectX::XMLoadFloat4x4(&item.mWorldMatrix);
	const DirectX::XMVECTOR worldCenter = DirectX::XMVector3Transform(DirectX::XMVectorSetW(localCenter, 1.0f), world);
	const DirectX::XMVECTOR camera = DirectX::XMLoadFloat4(&cameraPosition);
	const DirectX::XMVECTOR delta = DirectX::XMVectorSubtract(worldCenter, camera);
	return DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(delta));
}

static float EstimatePreviewRenderItemDistanceSq(
	const SkinedMeshRenderItem& item,
	const SkinedMeshSubMesh* sub,
	const DirectX::XMFLOAT4& cameraPosition,
	const DirectX::XMFLOAT4X4& instanceWorld) {
	const DirectX::XMVECTOR localCenter = sub ? DirectX::XMLoadFloat4(&sub->mLocalCenter) : DirectX::XMVectorZero();
	DirectX::XMMATRIX world = DirectX::XMLoadFloat4x4(&item.mWorldMatrix);
	if (IsFiniteMatrix(instanceWorld)) {
		world = world * DirectX::XMLoadFloat4x4(&instanceWorld);
	}
	const DirectX::XMVECTOR worldCenter = DirectX::XMVector3Transform(DirectX::XMVectorSetW(localCenter, 1.0f), world);
	const DirectX::XMVECTOR camera = DirectX::XMLoadFloat4(&cameraPosition);
	const DirectX::XMVECTOR delta = DirectX::XMVectorSubtract(worldCenter, camera);
	return DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(delta));
}

static bool ShouldRenderGltfItemInMainPass(
	const GltfPreviewRendererState& state,
	const SkinedMeshRenderItem& item,
	const SkinedMeshSubMesh* sub,
	const DirectX::XMFLOAT4& cameraPosition,
	const DirectX::XMFLOAT4X4& instanceWorld) {
	if (state.bakedSceneTake || !DebugSetting_GltfAlphaLod()) {
		return true;
	}
	if (GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Opaque)) {
		return true;
	}
	const float distance = DebugSetting_GltfAlphaLodDistance();
	if (distance <= 0.0f) {
		return true;
	}
	const float distanceSq = EstimatePreviewRenderItemDistanceSq(item, sub, cameraPosition, instanceWorld);
	return distanceSq <= distance * distance;
}

static bool SortPreviewOpaqueByKey() {
	static const bool enabled=GetEnvironmentFlag(L"DX12_RENDER_SORT_OPAQUE_BY_KEY", true);
	return enabled;
}

static bool UseCachedPreviewDrawOrder() {
	static const bool enabled=GetEnvironmentFlag(L"DX12_GLTF_CACHED_DRAW_ORDER", true);
	return enabled;
}

static std::vector<size_t> BuildPreviewDrawOrder(const GltfPreviewRendererState& state, const DirectX::XMFLOAT4& cameraPosition) {
	std::vector<size_t> opaqueItems;
	std::vector<size_t> blendItems;
	if (!state.mesh) {
		return opaqueItems;
	}
	const size_t itemCount = state.mesh->mRenderItems.size();
	opaqueItems.reserve(itemCount);
	blendItems.reserve(itemCount);
	for (size_t itemIndex = 0; itemIndex < itemCount; ++itemIndex) {
		const SkinedMeshRenderItem& item = state.mesh->mRenderItems[itemIndex];
		if (IsPreviewBlendRenderItem(state, item)) {
			blendItems.push_back(itemIndex);
		}
		else {
			opaqueItems.push_back(itemIndex);
		}
	}
	if (SortPreviewOpaqueByKey()) {
		std::stable_sort(opaqueItems.begin(), opaqueItems.end(), [&](size_t lhs, size_t rhs) {
			const SkinedMeshRenderItem& leftItem = state.mesh->mRenderItems[lhs];
			const SkinedMeshRenderItem& rightItem = state.mesh->mRenderItems[rhs];
			if (leftItem.mMaterialIndex != rightItem.mMaterialIndex) {
				return leftItem.mMaterialIndex < rightItem.mMaterialIndex;
			}
			if (leftItem.mSkinIndex != rightItem.mSkinIndex) {
				return leftItem.mSkinIndex < rightItem.mSkinIndex;
			}
			return leftItem.mSubMeshIndex < rightItem.mSubMeshIndex;
			});
	}
	std::sort(blendItems.begin(), blendItems.end(), [&](size_t lhs, size_t rhs) {
		const SkinedMeshRenderItem& leftItem = state.mesh->mRenderItems[lhs];
		const SkinedMeshRenderItem& rightItem = state.mesh->mRenderItems[rhs];
		const SkinedMeshSubMesh* leftSub = (leftItem.mSubMeshIndex >= 0 && leftItem.mSubMeshIndex < static_cast<int>(state.mesh->mSubMeshes.size())) ? state.mesh->mSubMeshes[leftItem.mSubMeshIndex] : nullptr;
		const SkinedMeshSubMesh* rightSub = (rightItem.mSubMeshIndex >= 0 && rightItem.mSubMeshIndex < static_cast<int>(state.mesh->mSubMeshes.size())) ? state.mesh->mSubMeshes[rightItem.mSubMeshIndex] : nullptr;
		return EstimatePreviewRenderItemDistanceSq(leftItem, leftSub, cameraPosition) > EstimatePreviewRenderItemDistanceSq(rightItem, rightSub, cameraPosition);
		});
	opaqueItems.insert(opaqueItems.end(), blendItems.begin(), blendItems.end());
	return opaqueItems;
}

static bool HasCameraMovedForDrawOrder(const DirectX::XMFLOAT4& lhs, const DirectX::XMFLOAT4& rhs) {
	const float dx = lhs.x - rhs.x;
	const float dy = lhs.y - rhs.y;
	const float dz = lhs.z - rhs.z;
	return (dx * dx + dy * dy + dz * dz) > 0.000001f;
}

static float GetGltfDrawInstanceSampleTime(const GltfPreviewDrawInstance& instance) {
	if (instance.desc.animationPlayback.valid) {
		return instance.desc.animationPlayback.primaryTime;
	}
	if (!instance.runtime) {
		return instance.desc.animationTime;
	}
	return (instance.desc.overrideAnimationTime || instance.runtime->overrideAnimationTime)
		? instance.desc.animationTime
		: instance.runtime->animationTime;
}

static bool ShouldAdvanceGltfRuntimeAnimation(bool useExternalAnimationTime) {
	static const bool sUsePreviewBindPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_BIND_PALETTE", true);
	static const bool sDefaultAnimatedPalette =
		kGltfStressTest ||
		GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false) ||
		!GetEnvironmentPath(L"DX12_PLAYER_GLTF_ANIMATION_DIR").empty() ||
		!GetEnvironmentPath(L"DX12_PLAYER_GLTF_ANIMATION").empty() ||
		!GetEnvironmentPath(L"DX12_GLTF_ANIMATION").empty();
	static const bool sUsePreviewAnimatedPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_ANIM_PALETTE", sDefaultAnimatedPalette);
	return sUsePreviewAnimatedPalette && sUsePreviewBindPalette && !useExternalAnimationTime;
}

static bool GltfPreviewAnimatedPaletteEnabled() {
	static const bool sDefaultAnimatedPalette =
		kGltfStressTest ||
		GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false) ||
		!GetEnvironmentPath(L"DX12_PLAYER_GLTF_ANIMATION_DIR").empty() ||
		!GetEnvironmentPath(L"DX12_PLAYER_GLTF_ANIMATION").empty() ||
		!GetEnvironmentPath(L"DX12_GLTF_ANIMATION").empty();
	static const bool sUsePreviewAnimatedPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_ANIM_PALETTE", sDefaultAnimatedPalette);
	return sUsePreviewAnimatedPalette;
}

static float GetGltfDrawInstanceEffectiveSampleTime(const GltfPreviewDrawInstance& instance, float deltaTime) {
	if (instance.desc.animationPlayback.valid) {
		return instance.desc.animationPlayback.primaryTime;
	}
	if (!instance.runtime) {
		return instance.desc.animationTime;
	}
	const bool useExternalAnimationTime = instance.desc.overrideAnimationTime || instance.runtime->overrideAnimationTime;
	float sampleTime = instance.desc.overrideAnimationTime ? instance.desc.animationTime : instance.runtime->animationTime;
	if (ShouldAdvanceGltfRuntimeAnimation(useExternalAnimationTime)) {
		sampleTime += deltaTime;
	}
	return sampleTime;
}

static int ClampGltfAnimationClipIndex(const GltfPreviewRendererState& state, int clipIndex) {
	const int clipCount = state.mesh ? static_cast<int>(state.mesh->mRuntimeAnimationClips.size()) : 0;
	if (clipCount <= 0) {
		return 0;
	}
	if (clipIndex < 0) {
		return 0;
	}
	if (clipIndex >= clipCount) {
		return clipCount - 1;
	}
	return clipIndex;
}

static int GltfAnimationHintMatchScore(const std::string& hint, const std::string& clipName) {
	if (hint.empty() || clipName.empty()) {
		return 0;
	}
	if (clipName == hint) {
		return 130;
	}
	const size_t importedNameSeparator = clipName.find("__");
	if (importedNameSeparator != std::string::npos) {
		const std::string authoredClipName = clipName.substr(importedNameSeparator + 2);
		if (authoredClipName == hint) {
			return 129;
		}
		if (StartsWithTokenBoundary(authoredClipName, hint)) {
			return 127;
		}
		if (authoredClipName.find(hint) != std::string::npos) {
			return 126;
		}
	}
	if (StartsWithTokenBoundary(clipName, hint)) {
		return 128;
	}
	if (clipName.find(hint) != std::string::npos) {
		return 120;
	}
	if (hint.find(clipName) != std::string::npos) {
		return 95;
	}
	if (hint == "interact" && (ContainsToken(clipName, "attack") || ContainsToken(clipName, "use") || ContainsToken(clipName, "pickup"))) {
		return 80;
	}
	if (hint == "fall" && (ContainsToken(clipName, "fall") || ContainsToken(clipName, "air") || ContainsToken(clipName, "loop"))) {
		return 80;
	}
	if (hint == "land" && (ContainsToken(clipName, "land") || ContainsToken(clipName, "landing"))) {
		return 80;
	}
	if (hint == "idle" && (ContainsToken(clipName, "idle") || ContainsToken(clipName, "breathing"))) {
		return 80;
	}
	if (hint == "walk" && (ContainsToken(clipName, "walk") || ContainsToken(clipName, "move"))) {
		return 80;
	}
	if (hint == "run" && (ContainsToken(clipName, "run") || ContainsToken(clipName, "sprint"))) {
		return 80;
	}
	if ((hint == "enemyattack" || hint == "attack") &&
		(ContainsToken(clipName, "attack") || ContainsToken(clipName, "swipe") || ContainsToken(clipName, "swiping"))) {
		return 80;
	}
	if ((hint == "sweep" || hint == "enemysweep") &&
		(ContainsToken(clipName, "sweep") || ContainsToken(clipName, "swipe") || ContainsToken(clipName, "swiping") || ContainsToken(clipName, "attack"))) {
		return ContainsToken(clipName, "sweep") ? 90 : 75;
	}
	if ((hint == "punch" || hint == "enemypunch") &&
		(ContainsToken(clipName, "punch") || ContainsToken(clipName, "jab") || ContainsToken(clipName, "attack"))) {
		return ContainsToken(clipName, "punch") ? 90 : 70;
	}
	if ((hint == "jumpattack" || hint == "enemyjumpattack") &&
		((ContainsToken(clipName, "jump") && ContainsToken(clipName, "attack")) || ContainsToken(clipName, "leap"))) {
		return ContainsToken(clipName, "jump") && ContainsToken(clipName, "attack") ? 95 : 75;
	}
	if ((hint == "hitreact" || hint == "hurt") &&
		(ContainsToken(clipName, "hit") || ContainsToken(clipName, "hurt") || ContainsToken(clipName, "damage"))) {
		return 90;
	}
	if ((hint == "hitreact" || hint == "hurt") &&
		ContainsToken(clipName, "mutant") &&
		(ContainsToken(clipName, "flex") || ContainsToken(clipName, "roar"))) {
		return 45;
	}
	if ((hint == "dead" || hint == "death" || hint == "dying") &&
		(ContainsToken(clipName, "dead") || ContainsToken(clipName, "death") || ContainsToken(clipName, "die") || ContainsToken(clipName, "dying"))) {
		return 90;
	}
	return 0;
}

static int ResolveGltfAnimationClipIndex(const GltfPreviewRendererState& state, int clipIndex, const std::string& nameHint) {
	if (state.mesh) {
		const int clipCount = static_cast<int>(state.mesh->mRuntimeAnimationClips.size());
		if (clipIndex < 0 && !nameHint.empty()) {
			const std::string hint = ToLowerAscii(nameHint.c_str());
			int bestClipIndex = -1;
			int bestScore = 0;
			for (int i = 0; i < clipCount; ++i) {
				const std::string clipName = ToLowerAscii(state.mesh->mRuntimeAnimationClips[i].name.c_str());
				const int score = GltfAnimationHintMatchScore(hint, clipName);
				if (score > bestScore) {
					bestScore = score;
					bestClipIndex = i;
				}
			}
			if (bestClipIndex >= 0) {
				return bestClipIndex;
			}
			int idleClipIndex = -1;
			int idleScore = 0;
			for (int i = 0; i < clipCount; ++i) {
				const std::string clipName = ToLowerAscii(state.mesh->mRuntimeAnimationClips[i].name.c_str());
				const int score = GltfAnimationHintMatchScore("idle", clipName);
				if (score > idleScore) {
					idleScore = score;
					idleClipIndex = i;
				}
			}
			if (idleClipIndex >= 0) {
				static bool sLoggedMissingHintFallback = false;
				if (!sLoggedMissingHintFallback) {
					printf("[AnimationBinding] Warning: clip hint '%s' was not found; falling back to an idle-like clip instead of clip 0/T-pose.\n",
						nameHint.c_str());
					sLoggedMissingHintFallback = true;
				}
				return idleClipIndex;
			}
		}
	}
	return ClampGltfAnimationClipIndex(state, clipIndex);
}

static int ResolveGltfNodeAnimationClipIndex(const GltfPreviewRendererState& state, int runtimeClipIndex) {
	if (state.mesh &&
		runtimeClipIndex >= 0 &&
		runtimeClipIndex < static_cast<int>(state.mesh->mRuntimeAnimationClips.size())) {
		const int sourceAnimationIndex = state.mesh->mRuntimeAnimationClips[runtimeClipIndex].sourceAnimationIndex;
		if (sourceAnimationIndex >= 0 && sourceAnimationIndex < static_cast<int>(state.mesh->mGltfAnimations.size())) {
			return sourceAnimationIndex;
		}
	}
	return runtimeClipIndex;
}

static float Clamp01(float value) {
	if (!std::isfinite(value)) {
		return 1.0f;
	}
	return (std::max)(0.0f, (std::min)(value, 1.0f));
}

static int GetGltfDrawInstanceClipIndex(const GltfPreviewRendererState& state, const GltfPreviewDrawInstance& instance) {
	const int clipIndex = instance.desc.animationPlayback.valid
		? ResolveGltfAnimationClipIndex(state,
			instance.desc.animationPlayback.primaryClipIndex,
			instance.desc.animationPlayback.primaryClipNameHint)
		: instance.desc.animationClipIndex;
	return ClampGltfAnimationClipIndex(state, clipIndex);
}

static bool GltfInstanceUsesCrossfade(const GltfRenderInstanceDesc& desc) {
	return desc.animationPlayback.valid && Clamp01(desc.animationPlayback.blendWeight) < 0.999f;
}

static bool IsDebugIkManualActiveForInstance(const GltfRenderInstanceDesc& instanceDesc) {
	const DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	if (!settings.ikManualManipulator) {
		return false;
	}
	return settings.ikManualAffectsAllGltf || instanceDesc.ik.enabled || instanceDesc.ik.blocksSharedPalette;
}

static bool GltfInstanceBlocksSharedPalette(const GltfPreviewDrawInstance& instance) {
	return instance.desc.authoredSkinPalettes ||
		!GltfObjectConstantSnapshot::IsIdentityTint(instance.desc.tintLinear.x, instance.desc.tintLinear.y, instance.desc.tintLinear.z) ||
		instance.desc.ik.enabled ||
		instance.desc.ik.blocksSharedPalette ||
		instance.desc.ragdoll.enabled ||
		(instance.desc.cloth.enabled && instance.desc.cloth.blocksSharedPalette && DebugSetting_GltfClothSecondaryMotion()) ||
		instance.desc.rootMotion.removeFromPose ||
		IsDebugIkManualActiveForInstance(instance.desc) ||
		GltfInstanceUsesCrossfade(instance.desc);
}

static CgltfRootMotionPoseOptions BuildGltfRootMotionPoseOptions(const GltfRenderInstanceDesc& desc) {
	CgltfRootMotionPoseOptions options = {};
	options.removeFromPose = desc.rootMotion.removeFromPose;
	options.lockY = desc.rootMotion.lockY;
	options.rootJointIndex = -1;
	return options;
}

static bool TryGetGltfPreviewAnimationRange(
	const GltfPreviewRendererState& state,
	int clipIndex,
	float& outStartTime,
	float& outEndTime) {
	outStartTime = 0.0f;
	outEndTime = 0.0f;
	if (clipIndex >= 0 && clipIndex < static_cast<int>(state.mesh ? state.mesh->mRuntimeAnimationClips.size() : 0)) {
		const CgltfRuntimeAnimationClipData& clip = state.mesh->mRuntimeAnimationClips[clipIndex];
		if (std::isfinite(clip.startTime) && std::isfinite(clip.endTime) && clip.endTime > clip.startTime) {
			outStartTime = clip.startTime;
			outEndTime = clip.endTime;
			return true;
		}
	}
	if (clipIndex >= 0 && clipIndex < static_cast<int>(state.mesh ? state.mesh->mGltfAnimations.size() : 0)) {
		const CgltfAnimationData& animation = state.mesh->mGltfAnimations[clipIndex];
		if (std::isfinite(animation.startTime) && std::isfinite(animation.duration) && animation.duration > animation.startTime) {
			outStartTime = animation.startTime;
			outEndTime = animation.duration;
			return true;
		}
	}
	return false;
}

bool GltfPreviewRenderer::SampleRootMotionDelta(
	int clipIndex,
	const std::string& clipNameHint,
	float previousTime,
	float currentTime,
	bool loop,
	DirectX::XMFLOAT3& outLocalDelta,
	float* outDurationSeconds,
	int* outResolvedClipIndex) const {
	outLocalDelta = { 0.0f, 0.0f, 0.0f };
	if (outDurationSeconds) {
		*outDurationSeconds = 0.0f;
	}
	if (outResolvedClipIndex) {
		*outResolvedClipIndex = -1;
	}
	if (!mState || !mState->mesh) {
		return false;
	}
	const int resolvedClipIndex = ResolveGltfAnimationClipIndex(*mState, clipIndex, clipNameHint);
	if (outResolvedClipIndex) {
		*outResolvedClipIndex = resolvedClipIndex;
	}
	if (resolvedClipIndex < 0 || resolvedClipIndex >= static_cast<int>(mState->mesh->mRuntimeAnimationClips.size())) {
		return false;
	}
	const CgltfRuntimeAnimationClipData& clip = mState->mesh->mRuntimeAnimationClips[resolvedClipIndex];
	if (outDurationSeconds) {
		*outDurationSeconds = (std::max)(0.0f, clip.endTime - clip.startTime);
	}
	CgltfRootMotionDeltaResult result = {};
	if (!SampleCgltfRuntimeRootMotionDelta(
		mState->mesh->mRuntimeSkeletons,
		mState->mesh->mRuntimeAnimationClips,
		clip.skeletonIndex,
		resolvedClipIndex,
		previousTime,
		currentTime,
		loop,
		result) ||
		!result.valid) {
		return false;
	}
	outLocalDelta = result.localDelta;
	return true;
}

static float WrapGltfPreviewAnimationSampleTime(
	const GltfPreviewRendererState& state,
	int clipIndex,
	float sampleTime) {
	float startTime = 0.0f;
	float endTime = 0.0f;
	if (!std::isfinite(sampleTime) || !TryGetGltfPreviewAnimationRange(state, clipIndex, startTime, endTime)) {
		return sampleTime;
	}
	const float duration = endTime - startTime;
	if (!std::isfinite(duration) || duration <= 0.0001f) {
		return sampleTime;
	}
	float wrapped = std::fmod(sampleTime - startTime, duration);
	if (wrapped < 0.0f) {
		wrapped += duration;
	}
	return startTime + wrapped;
}

static int FindRuntimeJointIndexByHints(
	const CgltfRuntimeSkeletonData& skeleton,
	const char* const* jointNameHints,
	size_t jointNameHintCount,
	std::string* outResolvedJointName) {
	if (!jointNameHints || jointNameHintCount == 0) {
		return -1;
	}
	std::vector<std::string> normalizedHints;
	normalizedHints.reserve(jointNameHintCount);
	for (size_t i = 0; i < jointNameHintCount; ++i) {
		std::string hint = ToLowerAscii(jointNameHints[i]);
		if (!hint.empty()) {
			normalizedHints.push_back(hint);
		}
	}
	if (normalizedHints.empty()) {
		return -1;
	}

	for (int jointIndex = 0; jointIndex < static_cast<int>(skeleton.joints.size()); ++jointIndex) {
		const std::string jointName = ToLowerAscii(skeleton.joints[jointIndex].name.c_str());
		for (const std::string& hint : normalizedHints) {
			if (jointName == hint) {
				if (outResolvedJointName) {
					*outResolvedJointName = skeleton.joints[jointIndex].name;
				}
				return jointIndex;
			}
		}
	}
	for (int jointIndex = 0; jointIndex < static_cast<int>(skeleton.joints.size()); ++jointIndex) {
		const std::string jointName = ToLowerAscii(skeleton.joints[jointIndex].name.c_str());
		for (const std::string& hint : normalizedHints) {
			if (jointName.find(hint) != std::string::npos) {
				if (outResolvedJointName) {
					*outResolvedJointName = skeleton.joints[jointIndex].name;
				}
				return jointIndex;
			}
		}
	}
	return -1;
}

bool GltfPreviewRenderer::SampleJointWorldPosition(
	const GltfRenderInstanceDesc& instanceDesc,
	const char* const* jointNameHints,
	size_t jointNameHintCount,
	DirectX::XMFLOAT3& outWorldPosition,
	std::string* outResolvedJointName) const {
	outWorldPosition = { 0.0f, 0.0f, 0.0f };
	if (outResolvedJointName) {
		outResolvedJointName->clear();
	}
	if (!mState || !mState->mesh || mState->mesh->mRuntimeSkeletons.empty()) {
		return false;
	}

	const bool hasAnimationPlayback = instanceDesc.animationPlayback.valid;
	const int animationClipIndex = ResolveGltfAnimationClipIndex(
		*mState,
		hasAnimationPlayback ? instanceDesc.animationPlayback.primaryClipIndex : instanceDesc.animationClipIndex,
		hasAnimationPlayback ? instanceDesc.animationPlayback.primaryClipNameHint : std::string());
	const int previousAnimationClipIndex = ResolveGltfAnimationClipIndex(
		*mState,
		hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryClipIndex : animationClipIndex,
		hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryClipNameHint : std::string());

	int skeletonIndex = 0;
	if (animationClipIndex >= 0 && animationClipIndex < static_cast<int>(mState->mesh->mRuntimeAnimationClips.size())) {
		skeletonIndex = mState->mesh->mRuntimeAnimationClips[animationClipIndex].skeletonIndex;
	}
	if (skeletonIndex < 0 || skeletonIndex >= static_cast<int>(mState->mesh->mRuntimeSkeletons.size())) {
		return false;
	}
	const CgltfRuntimeSkeletonData& skeleton = mState->mesh->mRuntimeSkeletons[skeletonIndex];
	const int jointIndex = FindRuntimeJointIndexByHints(skeleton, jointNameHints, jointNameHintCount, outResolvedJointName);
	if (jointIndex < 0 || jointIndex >= static_cast<int>(skeleton.joints.size())) {
		return false;
	}

	DirectX::XMFLOAT4X4 jointModelMatrix = skeleton.joints[jointIndex].jointWorldMatrix;
	if (animationClipIndex >= 0 && animationClipIndex < static_cast<int>(mState->mesh->mRuntimeAnimationClips.size())) {
		const float primaryAnimationTime = hasAnimationPlayback ? instanceDesc.animationPlayback.primaryTime : instanceDesc.animationTime;
		const float secondaryAnimationTime = hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryTime : primaryAnimationTime;
		const float animationSampleTime = WrapGltfPreviewAnimationSampleTime(*mState, animationClipIndex, primaryAnimationTime);
		const float previousAnimationSampleTime = WrapGltfPreviewAnimationSampleTime(*mState, previousAnimationClipIndex, secondaryAnimationTime);
		const float crossfadeWeight = hasAnimationPlayback ? Clamp01(instanceDesc.animationPlayback.blendWeight) : 1.0f;
		const CgltfRootMotionPoseOptions rootMotionPoseOptions = BuildGltfRootMotionPoseOptions(instanceDesc);
		const CgltfRootMotionPoseOptions* rootMotionPose = rootMotionPoseOptions.removeFromPose ? &rootMotionPoseOptions : nullptr;

		CgltfRuntimeAnimationPaletteResult currentPose = {};
		if (BuildCgltfRuntimeAnimationPalette(
			mState->mesh->mRuntimeSkeletons,
			mState->mesh->mRuntimeAnimationClips,
			skeletonIndex,
			animationClipIndex,
			animationSampleTime,
			256,
			currentPose,
			rootMotionPose) &&
			jointIndex < static_cast<int>(currentPose.jointModelMatrices.size())) {
			jointModelMatrix = currentPose.jointModelMatrices[jointIndex];
		}

		const bool useCrossfade =
			hasAnimationPlayback &&
			crossfadeWeight < 0.999f &&
			previousAnimationClipIndex >= 0 &&
			previousAnimationClipIndex < static_cast<int>(mState->mesh->mRuntimeAnimationClips.size()) &&
			mState->mesh->mRuntimeAnimationClips[previousAnimationClipIndex].skeletonIndex == skeletonIndex;
		if (useCrossfade) {
			CgltfRuntimeAnimationPaletteResult previousPose = {};
			if (BuildCgltfRuntimeAnimationPalette(
				mState->mesh->mRuntimeSkeletons,
				mState->mesh->mRuntimeAnimationClips,
				skeletonIndex,
				previousAnimationClipIndex,
				previousAnimationSampleTime,
				256,
				previousPose,
				rootMotionPose) &&
				jointIndex < static_cast<int>(previousPose.jointModelMatrices.size())) {
				jointModelMatrix = LerpMatrix4x4(previousPose.jointModelMatrices[jointIndex], jointModelMatrix, crossfadeWeight);
			}
		}
	}

	DirectX::XMFLOAT4X4 jointWorldMatrix = jointModelMatrix;
	if (IsFiniteMatrix(instanceDesc.worldTransform)) {
		const DirectX::XMMATRIX jointModel = DirectX::XMLoadFloat4x4(&jointModelMatrix);
		const DirectX::XMMATRIX instanceWorld = DirectX::XMLoadFloat4x4(&instanceDesc.worldTransform);
		DirectX::XMStoreFloat4x4(&jointWorldMatrix, jointModel * instanceWorld);
	}
	if (!IsFiniteMatrix(jointWorldMatrix)) {
		return false;
	}
	outWorldPosition = TransformPointByRowMatrix({ 0.0f, 0.0f, 0.0f, 1.0f }, jointWorldMatrix);
	return std::isfinite(outWorldPosition.x) && std::isfinite(outWorldPosition.y) && std::isfinite(outWorldPosition.z);
}

static float GetGltfDrawInstanceEffectiveSampleTime(
	const GltfPreviewRendererState& state,
	const GltfPreviewDrawInstance& instance,
	float deltaTime,
	int clipIndex = 0) {
	return WrapGltfPreviewAnimationSampleTime(state,
		clipIndex,
		GetGltfDrawInstanceEffectiveSampleTime(instance, deltaTime));
}

static int GetGltfDrawInstanceSampleTick(const GltfPreviewDrawInstance& instance, float poseCacheFps) {
	if (poseCacheFps > 0.0001f) {
		return QuantizeAnimationSampleTick(GetGltfDrawInstanceSampleTime(instance), poseCacheFps);
	}
	return QuantizeAnimationSampleTick(GetGltfDrawInstanceSampleTime(instance), 1000000.0f);
}

static int GetGltfDrawInstanceEffectiveSampleTick(const GltfPreviewDrawInstance& instance, float poseCacheFps, float deltaTime) {
	const float sampleTime = GetGltfDrawInstanceEffectiveSampleTime(instance, deltaTime);
	if (poseCacheFps > 0.0001f) {
		return QuantizeAnimationSampleTick(sampleTime, poseCacheFps);
	}
	return QuantizeAnimationSampleTick(sampleTime, 1000000.0f);
}

static int GetGltfDrawInstanceEffectiveSampleTick(
	const GltfPreviewRendererState& state,
	const GltfPreviewDrawInstance& instance,
	float poseCacheFps,
	float deltaTime,
	int clipIndex = 0) {
	const float sampleTime = GetGltfDrawInstanceEffectiveSampleTime(state, instance, deltaTime, clipIndex);
	if (poseCacheFps > 0.0001f) {
		return QuantizeAnimationSampleTick(sampleTime, poseCacheFps);
	}
	return QuantizeAnimationSampleTick(sampleTime, 1000000.0f);
}

static bool GltfHairUsesBlendOverride();

static int GetPreviewAlphaModeForItem(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	if (!state.mesh ||
		item.mMaterialIndex < 0 ||
		item.mMaterialIndex >= static_cast<int>(state.mesh->mGltfMaterials.size())) {
		return static_cast<int>(CgltfAlphaMode::Opaque);
	}
	if (GltfHairUsesBlendOverride()) {
		const CgltfMaterialData& material = state.mesh->mGltfMaterials[item.mMaterialIndex];
		bool hairLike = NameLooksLikeHairMaterial(material.name);
		if (!hairLike &&
			item.mSubMeshIndex >= 0 &&
			item.mSubMeshIndex < static_cast<int>(state.mesh->mSubMeshes.size()) &&
			state.mesh->mSubMeshes[item.mSubMeshIndex]) {
			hairLike = NameLooksLikeHairMaterial(state.mesh->mSubMeshes[item.mSubMeshIndex]->mDebugName);
		}
		if (hairLike) {
			return static_cast<int>(CgltfAlphaMode::Blend);
		}
	}
	return static_cast<int>(state.mesh->mGltfMaterials[item.mMaterialIndex].alphaMode);
}

static bool GltfHairUsesBlendOverride() {
	static const int sHairAlphaMode = (std::max)(0, (std::min)(2, GetEnvironmentInt(L"DX12_GLTF_HAIR_ALPHA_MODE", 1)));
	static const bool sForceHairAlphaBlend = GetEnvironmentFlag(L"DX12_GLTF_HAIR_FORCE_ALPHA_BLEND", false);
	return sForceHairAlphaBlend || sHairAlphaMode >= 2;
}

static bool ShouldRenderGltfItemInShadow(const GltfPreviewRendererState& state, const SkinedMeshRenderItem& item) {
	if (DebugSetting_ShadowGltfAlphaCasters()) {
		return true;
	}
	// The current glTF shadow pass is depth-only and does not sample alpha.
	// Drawing Blend/Mask materials as opaque is both expensive and often wrong
	// for characters, so keep them out unless explicitly requested.
	return GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Opaque);
}

static bool ReadIvgLegacyIndexedEntry(const GltfPreviewRendererState& state,const SkinedMeshRenderItem& item,
	IsekaiRigidLegacyDrawPacket::Entry& entry) {
	if (item.mSkinIndex>=0 || item.mSubMeshIndex<0 ||
			static_cast<size_t>(item.mSubMeshIndex)>=state.mesh->mSubMeshes.size() ||
			GetPreviewAlphaModeForItem(state,item)!=static_cast<int>(CgltfAlphaMode::Opaque)) return false;
	const auto* sub=state.mesh->mSubMeshes[item.mSubMeshIndex];
	if (!sub || !sub->mVBO || !sub->mIBO || sub->HasMorphTargets() || sub->mVertexCount<=0 ||
			sub->mIndexCount<=0 || sub->mIndexCount%3 || !sub->mVBOView.BufferLocation || !sub->mIBOView.BufferLocation ||
			sub->mVBOView.BufferLocation!=sub->mVBO->GetGPUVirtualAddress() ||
			sub->mIBOView.BufferLocation!=sub->mIBO->GetGPUVirtualAddress()) return false;
	entry={sub->mVBOView,sub->mIBOView,{static_cast<UINT>(sub->mIndexCount),1,0,0,0}};
	return true;
}

static bool PrepareIvgLegacyShadowPacket(const GltfPreviewRendererState& state,GltfIvgCandidate& candidate) {
	if (candidate.legacyShadow.Count()) return true;
	if (candidate.legacyShadowAttempted) return false;
	candidate.legacyShadowAttempted=true;
	std::vector<IsekaiRigidLegacyDrawPacket::Entry> entries;
	entries.reserve(state.mesh->mRenderItems.size());
	// Exact original index list, not a visibility cut or a GPU capacity estimate.
	for (const auto& item:state.mesh->mRenderItems) {
		IsekaiRigidLegacyDrawPacket::Entry entry;
		if (!ReadIvgLegacyIndexedEntry(state,item,entry)) return false;
		entries.push_back(entry);
	}
	if (!candidate.legacyShadow.Initialize(GetDirect3DDevice(),entries)) return false;
	std::printf("[IVG] legacyShadowPacket indexedItems=%u preservesSourceOrder=1\n",candidate.legacyShadow.Count());
	return true;
}

static void AccumulateGltfBatchAuditGroup(std::vector<GltfBatchAuditGroup>& groups, const GltfBatchAuditKey& key) {
	for (GltfBatchAuditGroup& group : groups) {
		if (GltfBatchAuditKeyEquals(group.key, key)) {
			++group.count;
			return;
		}
	}
	GltfBatchAuditGroup group = {};
	group.key = key;
	group.count = 1;
	groups.push_back(group);
}

static void MaybeLogGltfBatchAudit(const GltfBatchAuditSummary& summary) {
	if (!IsGltfBatchAuditEnabled()) {
		return;
	}
	struct LogThrottle {
		uint32_t assetId = 0;
		LARGE_INTEGER lastLog = {};
	};
	static std::vector<LogThrottle> sThrottles;
	static LARGE_INTEGER sFrequency = {};
	if (sFrequency.QuadPart == 0) {
		QueryPerformanceFrequency(&sFrequency);
	}
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	LogThrottle* throttle = nullptr;
	for (LogThrottle& candidate : sThrottles) {
		if (candidate.assetId == summary.assetId) {
			throttle = &candidate;
			break;
		}
	}
	if (!throttle) {
		LogThrottle newThrottle = {};
		newThrottle.assetId = summary.assetId;
		sThrottles.push_back(newThrottle);
		throttle = &sThrottles.back();
	}
	const double elapsedSeconds = (throttle->lastLog.QuadPart == 0 || sFrequency.QuadPart == 0)
		? 999.0
		: static_cast<double>(now.QuadPart - throttle->lastLog.QuadPart) / static_cast<double>(sFrequency.QuadPart);
	if (elapsedSeconds < 1.0) {
		return;
	}
	throttle->lastLog = now;
	printf("[GltfBatch] asset=%u instances=%u itemDraws=%u groups=%u staticCandidates=%u skinnedCandidates=%u blocked(alpha=%u morph=%u skin=%u singleGroups=%u)\n",
		summary.assetId,
		summary.instanceCount,
		summary.itemDraws,
		summary.groupCount,
		summary.staticCandidates,
		summary.skinnedCandidates,
		summary.blockedAlpha,
		summary.blockedMorph,
		summary.blockedSkin,
		summary.singleInstanceGroups);
}

static bool CanUseGltfSkinnedInstancedDraw();
static bool CanUseGltfInstancedAlpha();
static bool CanUseGltfInstancedMorph();
static int GetGltfSkinnedInstancedMinCount(bool alphaBlend);
static bool CanUseGltfPaletteIndexedInstancing();
static bool CanUseGltfPaletteIndexedAlpha();
static int GetGltfPaletteIndexedInstancedMinCount();

static void AuditGltfDrawBatch(const GltfPreviewRendererState& state, const std::vector<GltfPreviewDrawInstance>& instances, float deltaTime) {
	if (!IsGltfBatchAuditEnabled() || !state.mesh || instances.empty()) {
		return;
	}
	const float sAnimationPoseCacheFps = GetGltfAnimationPoseCacheFps();
	const bool useQuantizedAnimationPose = sAnimationPoseCacheFps > 0.0001f;
	std::vector<GltfBatchAuditGroup> groups;
	GltfBatchAuditSummary summary = {};
	summary.assetId = instances.front().desc.asset.id;
	for (const GltfPreviewDrawInstance& instance : instances) {
		if (!instance.runtime || !instance.desc.visible || !instance.runtime->visible) {
			continue;
		}
		++summary.instanceCount;
		const int clipIndex = GetGltfDrawInstanceClipIndex(state, instance);
		const int sampleTick = GetGltfDrawInstanceEffectiveSampleTick(
			state,
			instance,
			useQuantizedAnimationPose ? sAnimationPoseCacheFps : 0.0f,
			deltaTime,
			clipIndex);
		for (const SkinedMeshRenderItem& item : state.mesh->mRenderItems) {
			if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
				continue;
			}
			SkinedMeshSubMesh* subMesh = state.mesh->mSubMeshes[item.mSubMeshIndex];
			if (!subMesh) {
				continue;
			}
			GltfBatchAuditKey key = {};
			key.submeshIndex = item.mSubMeshIndex;
			key.materialIndex = item.mMaterialIndex;
			key.alphaMode = GetPreviewAlphaModeForItem(state, item);
			key.skinIndex = item.mSkinIndex;
			key.hasMorph = subMesh->HasMorphTargets() ? 1 : 0;
			key.sampleTick = (CanUseGltfPaletteIndexedInstancing() && key.skinIndex >= 0 && !GltfInstanceBlocksSharedPalette(instance)) ? 0 : sampleTick;
			AccumulateGltfBatchAuditGroup(groups, key);
			++summary.itemDraws;
		}
	}
	summary.groupCount = static_cast<unsigned int>(groups.size());
	for (const GltfBatchAuditGroup& group : groups) {
		if (group.count <= 1) {
			++summary.singleInstanceGroups;
		}
		const bool alphaBlend = group.key.alphaMode == static_cast<int>(CgltfAlphaMode::Blend);
		const bool hasMorph = group.key.hasMorph != 0;
		const bool hasSkin = group.key.skinIndex >= 0;
		const bool palettePath = CanUseGltfPaletteIndexedInstancing();
		const int minInstancedCount = palettePath ? GetGltfPaletteIndexedInstancedMinCount() : GetGltfSkinnedInstancedMinCount(alphaBlend);
		if (alphaBlend && !(palettePath ? CanUseGltfPaletteIndexedAlpha() : CanUseGltfInstancedAlpha())) {
			summary.blockedAlpha += group.count;
			continue;
		}
		if (hasMorph && (palettePath || !CanUseGltfInstancedMorph())) {
			summary.blockedMorph += group.count;
			continue;
		}
		if (hasSkin) {
			if ((palettePath || CanUseGltfSkinnedInstancedDraw()) && group.count >= static_cast<unsigned int>(minInstancedCount)) {
				++summary.skinnedCandidates;
			}
			else {
				summary.blockedSkin += group.count;
			}
			continue;
		}
		if (group.count > 1) {
			++summary.staticCandidates;
		}
	}
	MaybeLogGltfBatchAudit(summary);
}

static bool CanUseGltfSkinnedInstancedDraw() {
	static const bool sEnabled = GetEnvironmentFlag(L"DX12_GLTF_SKINNED_INSTANCED_DRAW", true);
	if (!sEnabled || kGltfGpuSkinProbe) {
		return false;
	}
	if (!kGltfAllowEnvProbes) {
		return true;
	}
	static const float sPreviewForceBoneOffset = GetEnvironmentFloat(L"DX12_PREVIEW_FORCE_BONE_OFFSET", 0.0f);
	static const int sPreviewForceSingleBone = GetEnvironmentInt(L"DX12_PREVIEW_FORCE_SINGLE_BONE", -1);
	static const int sPreviewForceBoneMatrix = GetEnvironmentInt(L"DX12_PREVIEW_FORCE_BONE_MATRIX", -1);
	static const int sPreviewForceBoneReadProbe = GetEnvironmentInt(L"DX12_PREVIEW_FORCE_BONE_READ_PROBE", 0);
	static const bool sPreviewRowMajorBones = GetEnvironmentFlag(L"DX12_PREVIEW_ROW_MAJOR_BONES", false);
	static const bool sPreviewTransposeBoneUpload = GetEnvironmentFlag(L"DX12_PREVIEW_TRANSPOSE_BONE_UPLOAD", false);
	return std::fabs(sPreviewForceBoneOffset) <= 0.0001f &&
		sPreviewForceSingleBone < 0 &&
		sPreviewForceBoneMatrix < 0 &&
		sPreviewForceBoneReadProbe == 0 &&
		!sPreviewRowMajorBones &&
		!sPreviewTransposeBoneUpload;
}

static bool CanUseGltfInstancedAlpha() {
	// Alpha instancing is an approximate draw-order optimization. It can reduce
	// CPU calls, but can also increase GPU overdraw when transparent ordering is
	// no longer strictly per-instance, so keep it opt-in by default.
	static const bool sEnabled = GetEnvironmentFlag(L"DX12_GLTF_INSTANCED_ALPHA", false);
	return sEnabled;
}

static int GetGltfSkinnedInstancedMinCount(bool alphaBlend) {
	static const int sOpaqueMinCount = (std::max)(2, GetEnvironmentInt(L"DX12_GLTF_SKINNED_INSTANCED_MIN_COUNT", 2));
	static const int sAlphaMinCount = (std::max)(2, GetEnvironmentInt(L"DX12_GLTF_INSTANCED_ALPHA_MIN_COUNT", 4));
	return alphaBlend ? sAlphaMinCount : sOpaqueMinCount;
}

static bool CanUseGltfInstancedMorph() {
	// CPU morph currently mutates a shared upload VBO. Instancing it safely needs a
	// per-frame/per-sample VBO snapshot cache, so keep this disabled by default.
	static const bool sEnabled = GetEnvironmentFlag(L"DX12_GLTF_INSTANCED_MORPH", false);
	return sEnabled;
}

static bool CanUseGltfPaletteIndexedInstancing() {
	return DebugSetting_GltfPaletteInstancing() && CanUseGltfSkinnedInstancedDraw();
}

static bool CanUseGltfPaletteIndexedAlpha() {
	return DebugSetting_GltfPaletteInstancedAlpha();
}

static int GetGltfPaletteIndexedInstancedMinCount() {
	static const int sMinCount = (std::max)(2, GetEnvironmentInt(L"DX12_GLTF_PALETTE_INSTANCED_MIN_COUNT", 2));
	return sMinCount;
}

static bool IsGltfSkinnedInstancingEligibleItem(
	const GltfPreviewRendererState& state,
	const SkinedMeshRenderItem& item,
	const SkinedMeshSubMesh* sub) {
	if (!sub || item.mSkinIndex < 0) {
		return false;
	}
	if (sub->HasMorphTargets() && !CanUseGltfInstancedMorph()) {
		return false;
	}
	// BLEND belongs to the deferred one-target pass even when alpha instancing is opted in.
	if (GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Blend)) {
		return false;
	}
	return ResolvePreviewInstancedMaterialForItem(state, item) != nullptr;
}

static bool IsGltfPaletteIndexedInstancingEligibleItem(
	const GltfPreviewRendererState& state,
	const SkinedMeshRenderItem& item,
	const SkinedMeshSubMesh* sub) {
	if (!sub || item.mSkinIndex < 0) {
		return false;
	}
	if (sub->HasMorphTargets()) {
		return false;
	}
	if (GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Blend)) {
		return false;
	}
	return ResolvePreviewPaletteInstancedMaterialForItem(state, item) != nullptr;
}

static const std::vector<DirectX::XMFLOAT4X4>* ResolveGltfInstancedPalette(
	const GltfPreviewRendererState& state,
	int skinIndex,
	int clipIndex,
	float sampleTime,
	CgltfRuntimeAnimationPaletteResult& animatedPaletteStorage) {
	static const bool sUsePreviewBindPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_BIND_PALETTE", true);
	const bool sUsePreviewAnimatedPalette = GltfPreviewAnimatedPaletteEnabled();
	static constexpr float kPreviewAnimatedPaletteMaxAbsLimit = 64.0f;
	if (!state.mesh || skinIndex < 0 || skinIndex >= static_cast<int>(state.mesh->mGltfSkins.size())) {
		return nullptr;
	}
	const CgltfSkinData& skin = state.mesh->mGltfSkins[skinIndex];
	const std::vector<DirectX::XMFLOAT4X4>* activePalette = nullptr;
	if (sUsePreviewBindPalette && skin.bindPosePaletteValid) {
		activePalette = &skin.bindPosePalette;
	}
	if (sUsePreviewAnimatedPalette) {
		const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(state.mesh, skinIndex);
		const bool buildOk =
			skeletonIndex >= 0 &&
			BuildCgltfRuntimeAnimationPalette(
				state.mesh->mRuntimeSkeletons,
				state.mesh->mRuntimeAnimationClips,
				skeletonIndex,
				ClampGltfAnimationClipIndex(state, clipIndex),
				sampleTime,
				256,
				animatedPaletteStorage);
		if (buildOk &&
			animatedPaletteStorage.success &&
			animatedPaletteStorage.finite &&
			!animatedPaletteStorage.palette.empty() &&
			animatedPaletteStorage.paletteMaxAbs <= kPreviewAnimatedPaletteMaxAbsLimit) {
			activePalette = &animatedPaletteStorage.palette;
		}
	}
	return activePalette;
}

static void PrepareGltfInstancedBonePalette(
	Mat4UniformBufferData* boneCb,
	const std::vector<DirectX::XMFLOAT4X4>* activePalette) {
	if (!boneCb) {
		return;
	}
	const DirectX::XMFLOAT4X4 identity = IdentityMatrix4x4();
	for (int i = 0; i < 256; ++i) {
		const DirectX::XMFLOAT4X4* bone = &identity;
		if (activePalette && i < static_cast<int>(activePalette->size())) {
			bone = &(*activePalette)[i];
		}
		boneCb->SetMat4(i, bone);
	}
}

static bool TryBuildGltfInstancedModelMatrix(
	const GltfPreviewRendererState& state,
	const SkinedMeshRenderItem& item,
	const GltfPreviewDrawInstance& instance,
	DirectX::XMFLOAT4X4& outModel,
	DirectX::XMFLOAT4X4& outInverseTranspose,
	std::string* observationUnavailableReason = nullptr) {
	static const bool sUsePreviewNodeWorld = GetEnvironmentFlag(L"DX12_PREVIEW_USE_NODE_WORLD", false);
	static const bool sNormalizePreviewNodeScale = GetEnvironmentFlag(L"DX12_PREVIEW_NORMALIZE_NODE_SCALE", true);
	static const float sPreviewModelScale = GetEnvironmentFloat(L"DX12_PREVIEW_MODEL_SCALE", 1.0f);
	// Observation alone fails closed instead of inheriting draw's legacy fallback.
	// These are the same frozen flags consumed by this actual static draw path.
	if (observationUnavailableReason) {
		if (!std::isfinite(sPreviewModelScale) || !IsFiniteMatrix(instance.desc.worldTransform)) {
			*observationUnavailableReason = "nonfinite_static_draw_matrix"; return false;
		}
		DirectX::XMFLOAT4X4 checkedNode = {};
		float removedScale = 1.0f;
		if (sUsePreviewNodeWorld && !TryBuildPreviewNodeWorldMatrix(
			item.mWorldMatrix, sNormalizePreviewNodeScale, checkedNode, removedScale)) {
			*observationUnavailableReason = "unsupported_static_node_world"; return false;
		}
	}
	DirectX::XMFLOAT4X4 identity = IdentityMatrix4x4();
	const CgltfSkinData* skin = nullptr;
	if (state.mesh && item.mSkinIndex >= 0 && item.mSkinIndex < static_cast<int>(state.mesh->mGltfSkins.size())) {
		skin = &state.mesh->mGltfSkins[item.mSkinIndex];
	}
	const bool skinnedPaletteOutputsMeshLocal =
		skin && skin->paletteMode == CgltfSkinPaletteMode::SourceMeshLocal;
	const bool skinnedPaletteOutputsWorld =
		skin && skin->paletteMode == CgltfSkinPaletteMode::SourceWorld;
	DirectX::XMFLOAT4X4 nodeWorldForDraw = identity;
	DirectX::XMFLOAT4X4 sourceWorldNormalizationForDraw = identity;
	float removedNodeScale = 1.0f;
	const bool canUseSourceWorldNormalization =
		skinnedPaletteOutputsWorld &&
		TryBuildPreviewSourceWorldNormalizationMatrix(item.mWorldMatrix, sNormalizePreviewNodeScale, sourceWorldNormalizationForDraw, removedNodeScale);
	const bool canUseNodeWorld =
		!skinnedPaletteOutputsWorld &&
		(sUsePreviewNodeWorld || skinnedPaletteOutputsMeshLocal) &&
		TryBuildPreviewNodeWorldMatrix(item.mWorldMatrix, sNormalizePreviewNodeScale, nodeWorldForDraw, removedNodeScale);
	const DirectX::XMFLOAT4X4* modelMatrixForDraw = canUseSourceWorldNormalization
		? &sourceWorldNormalizationForDraw
		: (canUseNodeWorld ? &nodeWorldForDraw : &identity);
	DirectX::XMFLOAT4X4 scaledModelMatrix = *modelMatrixForDraw;
	if (std::fabs(sPreviewModelScale - 1.0f) > 0.0001f) {
		const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
		const DirectX::XMMATRIX scale = DirectX::XMMatrixScaling(sPreviewModelScale, sPreviewModelScale, sPreviewModelScale);
		DirectX::XMStoreFloat4x4(&scaledModelMatrix, scale * model);
		modelMatrixForDraw = &scaledModelMatrix;
	}
	outModel = *modelMatrixForDraw;
	if (IsFiniteMatrix(instance.desc.worldTransform)) {
		const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
		const DirectX::XMMATRIX instanceWorld = DirectX::XMLoadFloat4x4(&instance.desc.worldTransform);
		DirectX::XMStoreFloat4x4(&outModel, model * instanceWorld);
	}
	outInverseTranspose = identity;
	DirectX::XMVECTOR determinant;
	const DirectX::XMMATRIX modelMatrix = DirectX::XMLoadFloat4x4(&outModel);
	const DirectX::XMMATRIX inverseModel = DirectX::XMMatrixInverse(&determinant, modelMatrix);
	const float det = DirectX::XMVectorGetX(determinant);
	if (std::isfinite(det) && std::fabs(det) > 0.00000001f) {
		DirectX::XMStoreFloat4x4(&outInverseTranspose, DirectX::XMMatrixTranspose(inverseModel));
	}
	return IsFiniteMatrix(outModel) && IsFiniteMatrix(outInverseTranspose);
}

static SkinedMeshVertexData InterpolateCutVertex(const std::array<SkinedMeshVertexData, 3>& source,
	RigidSurfaceCut::Weights w) {
	const auto mix = [w](const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b, const DirectX::XMFLOAT4& c) {
		const auto component = [w](double x, double y, double z) {
			return static_cast<float>(x + (y - x) * w.u + (z - x) * w.v);
		};
		return DirectX::XMFLOAT4{component(a.x,b.x,c.x), component(a.y,b.y,c.y),
			component(a.z,b.z,c.z), component(a.w,b.w,c.w)};
	};
	// Skin/morph targets are excluded. Preserve the rigid identity palette.
	SkinedMeshVertexData v = source[0];
	v.mPosition = mix(v.mPosition, source[1].mPosition, source[2].mPosition);
	v.mTexcoord = mix(v.mTexcoord, source[1].mTexcoord, source[2].mTexcoord);
	v.mNormal = mix(v.mNormal, source[1].mNormal, source[2].mNormal);
	v.mTangent = mix(v.mTangent, source[1].mTangent, source[2].mTangent);
	return v;
}

static bool AppendCutTriangles(const SkinedMeshSubMesh& sub, const DirectX::XMFLOAT4X4& model,
	const std::vector<RigidSurfaceCut::Box>& boxes, GltfCutGeometry::Range& range,
	std::vector<SkinedMeshVertexData>& vertices) {
	const bool indexed = sub.mIBO != nullptr;
	const int count = indexed ? sub.mIndexCount : sub.mVertexCount;
	if (!sub.mVertexData || sub.mVertexCount <= 0 || count <= 0 || count % 3 ||
		(indexed && (!sub.mIndexes || sub.mIBOView.Format != DXGI_FORMAT_R32_UINT))) return false;
	const auto first = vertices.size();
	std::vector<RigidSurfaceCut::Weights> clipped;
	for (int i = 0; i < count; i += 3) {
		std::array<SkinedMeshVertexData, 3> triangle;
		std::array<DirectX::XMFLOAT3, 3> world;
		for (int j = 0; j < 3; ++j) {
			const auto index = indexed ? sub.mIndexes[i+j] : static_cast<unsigned>(i+j);
			if (index >= static_cast<unsigned>(sub.mVertexCount)) return false;
			triangle[j] = sub.mVertexData[index];
			world[j] = TransformPointByRowMatrix(triangle[j].mPosition, model);
		}
		if (RigidSurfaceCut::ClipTriangle(world, boxes, clipped)) {
			range.replaced = true;
			for (const auto w : clipped) vertices.push_back(InterpolateCutVertex(triangle, w));
		} else {
			vertices.insert(vertices.end(), triangle.begin(), triangle.end());
		}
		if (vertices.size() > INT_MAX / sizeof(SkinedMeshVertexData)) return false;
	}
	if (!range.replaced) vertices.resize(first);
	range.first = static_cast<UINT>(first);
	range.count = static_cast<UINT>(vertices.size() - first);
	return true;
}

static bool BuildGltfCutGeometry(ID3D12GraphicsCommandList* cmd, const GltfPreviewRendererState& state,
	const GltfRenderInstanceDesc& desc, GltfCutGeometry& result) {
	const auto& mesh = *state.mesh;
	result.items.resize(mesh.mRenderItems.size());
	std::vector<SkinedMeshVertexData> vertices;
	std::vector<RigidSurfaceCut::Box> boxes;
	GltfPreviewDrawInstance draw{};
	draw.desc = desc;
	for (size_t i = 0; i < mesh.mRenderItems.size(); ++i) {
		const auto& item = mesh.mRenderItems[i];
		const auto node = static_cast<size_t>(item.mNodeIndex);
		boxes.clear();
		for (const auto& cut : *desc.surfaceCuts) {
			if (cut.node.empty() || (node < mesh.mGltfNodes.size() && mesh.mGltfNodes[node].name == cut.node))
				boxes.push_back(cut.world);
		}
		if (boxes.empty()) continue;
		const auto sub = static_cast<size_t>(item.mSubMeshIndex);
		DirectX::XMFLOAT4X4 model{}, inverseTranspose{};
		if (sub >= mesh.mSubMeshes.size() || !mesh.mSubMeshes[sub] ||
			!TryBuildGltfInstancedModelMatrix(state, item, draw, model, inverseTranspose) ||
			!AppendCutTriangles(*mesh.mSubMeshes[sub], model, boxes, result.items[i], vertices)) return false;
	}
	if (!vertices.empty()) {
		const auto bytes = static_cast<int>(vertices.size() * sizeof(SkinedMeshVertexData));
		result.vertices = GenBufferObject(cmd, vertices.data(), bytes, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
		if (!result.vertices) return false;
		result.view = {result.vertices->GetGPUVirtualAddress(), static_cast<UINT>(bytes), sizeof(SkinedMeshVertexData)};
		result.uploadRecording = GetD3D12CommandRecordingSerial();
	}
	const auto changed = std::count_if(result.items.begin(), result.items.end(), [](const auto& r) { return r.replaced; });
	std::printf("[GltfSurfaceCut] instance=%llu boxes=%zu changedItems=%zu triangles=%zu\n",
		static_cast<unsigned long long>(desc.instanceKey), desc.surfaceCuts->size(),
		static_cast<size_t>(changed), vertices.size()/3);
	return true;
}

static const GltfCutGeometry* PrepareGltfCutGeometry(ID3D12GraphicsCommandList* cmd,
	const GltfPreviewRendererState& state, const GltfRenderInstanceDesc& desc, GltfRenderInstancePrivateState& runtime) {
	auto& cached = runtime.cuts;
	if (!RigidSurfaceCut::Active(desc.surfaceCuts)) {
		cached.reset();
		return nullptr;
	}
	// As in StaticWorldGpuBatch, commands recorded but never submitted
	// cannot make a DEFAULT buffer valid in a different command list.
	if (cached && cached->uploadRecording && cached->uploadRecording != GetD3D12CommandRecordingSerial()) {
		if (cached->uploadRecording != GetD3D12LastSuccessfulCommandSubmissionSerial()) cached.reset();
		else cached->uploadRecording = 0;
	}
	if (!cached || cached->source != desc.surfaceCuts || cached->mesh != state.mesh ||
		std::memcmp(&cached->world, &desc.worldTransform, sizeof(cached->world))) {
		cached = std::make_unique<GltfCutGeometry>();
		cached->source = desc.surfaceCuts;
		cached->mesh = state.mesh;
		cached->world = desc.worldTransform;
		if (!state.mesh->mGltfSkins.empty() || !state.mesh->mGltfAnimations.empty() ||
			std::any_of(state.mesh->mSubMeshes.begin(), state.mesh->mSubMeshes.end(),
				[](const auto* sub) { return !sub || sub->HasMorphTargets(); }) ||
			!BuildGltfCutGeometry(cmd, state, desc, *cached)) {
			// Do not publish a partly prepared mesh to only some views.
			cached->items.clear();
			std::fprintf(stderr, "[GltfSurfaceCut] instance=%llu status=unsupported_or_upload_failed\n",
				static_cast<unsigned long long>(desc.instanceKey));
		}
	}
	return cached->items.empty() ? nullptr : cached.get();
}

bool GltfPreviewRenderer::StagedVirtualGeometryCatalogRequested() { return !StagedIvgCatalogRoot().empty(); }

bool GltfPreviewRenderer::IsStagedVirtualGeometryCandidate() const {
	return HasVirtualGeometryCandidate()&&mState->ivg->stagedLease.held;
}

bool GltfPreviewRenderer::HasVirtualGeometryCandidate() const {
	return mState&&mState->ivg&&!mState->ivg->rejected;
}

unsigned GltfPreviewRenderer::StagedVirtualGeometryPlacementLimit() const {
	return IsStagedVirtualGeometryCandidate()?mState->ivg->placementLanes:1u;
}

static bool MatchesIvgFrame(const GltfIvgPlacement& c,const GltfRenderInstanceDesc& instance) {
	return !RigidSurfaceCut::Active(instance.surfaceCuts)&&c.frame&&
		c.frame.recording==GetD3D12CommandRecordingSerial()&&instance.visible&&
		instance.asset.id==c.instance.asset.id&&instance.instanceKey==c.instance.instanceKey&&
		std::memcmp(&instance.worldTransform,&c.instance.worldTransform,sizeof(instance.worldTransform))==0&&
		std::memcmp(&instance.tintLinear,&c.instance.tintLinear,sizeof(instance.tintLinear))==0;
}

static bool MatchesIvgForwardColor(const GltfIvgPlacement& c,const RenderFrameContext& ctx,const GltfRenderInstanceDesc& instance,bool earlyCull) {
	return MatchesIvgFrame(c,instance)&&MatchesIvgCullColor(c,ctx,earlyCull)&&
		c.layout==ForwardRenderTargetLayout::Make(ctx.colorFormat,ctx.depthFormat,ctx.indirectFormat);
}

static GltfIvgPlacement* FindIvgPlacement(GltfIvgCandidate& c,const GltfPreviewDrawInstance& item) {
	if (c.rejected) return nullptr;
	const auto& instance = item.desc;
	// IVG can omit the legacy draw altogether after the last hole closes.
	// Release the old placement buffer even when DrawInternal is skipped.
	if (!RigidSurfaceCut::Active(instance.surfaceCuts) && item.runtime && item.runtime->privateState)
		item.runtime->privateState->cuts.reset();
	for (unsigned i=0;i<c.placementLanes;++i)
		if (MatchesIvgFrame(c.placements[i],instance)) return &c.placements[i];
	return nullptr;
}

bool GltfPreviewRenderer::PrepareVirtualGeometry(const RenderFrameContext& ctx,const GltfRenderInstanceDesc& instance,
	const GltfVirtualGeometryPrep& pass,unsigned placementLane,unsigned activePlacementMask)
{
	if (!HasVirtualGeometryCandidate()) return false;
	auto& c=*mState->ivg;
	if (placementLane>=c.placementLanes) return false;
	auto& p=c.placements[placementLane];
	const bool stagedIvg=c.stagedLease.held;
	p.frame={};p.selectedPages={};p.selectedVisibility={};
	if (c.shadowReplay) c.shadowReplay->frame={};
	p.statisticsViewsBound=false;
	p.wallsThisFrame=nullptr;
	p.receiversThisFrame=nullptr;
	p.exactCommandClipReady=false;
	if (!ctx.cmd||!ctx.camera||!ctx.projection||!instance.visible||instance.animationPlayback.valid||
		pass.width<=0||pass.height<=0||IsFixtureDxrInstance(ctx,instance)) return false;
	if (c.placementLanes>1&&((placementLane&&!instance.instanceKey)||instance.authoredSkinPalettes||instance.authoredMorphWeights||
		instance.ik.enabled||instance.ragdoll.enabled||instance.cloth.enabled||instance.rootMotion.removeFromPose||
		!IsFiniteMatrix(instance.worldTransform)||!GltfObjectConstantSnapshot::IsValidTint(instance.tintLinear.x,instance.tintLinear.y,instance.tintLinear.z))) return false;
	static const bool diagnostic=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_READBACK",true);
	const bool needsSnapshot=c.placementLanes==1||c.sharedPages.recording!=GetD3D12CommandRecordingSerial();
	if (needsSnapshot) c.priorGpuRequests=c.visibility.CollectFeedback(c.stream);
	Ivg::GeometryGpuDrawReceipt receipt;
	if (c.draw.CollectReceipt(receipt,placementLane)) {
		ObserveMistbankShadowReplay(c,receipt,false);
		const auto& placed=p.drawUses[receipt.recording%p.drawUses.size()];
		const auto& used=placed.draw;
		if (used.serial==receipt.recording) {
			if (receipt.measuredViews) for (unsigned i=0;i<receipt.ViewCount;++i) if (receipt.measuredViews&(1u<<i)) {
				if (receipt.timestamps) {
					std::printf("[IVG] viewTime recording=%llu fence=%llu view=%u assetGpuMs=%.6f\n",
						static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),i,receipt.viewGpuMilliseconds[i]);
					continue;
				}
				const auto& work=receipt.viewWork[i];
				std::printf("[IVG] viewWork recording=%llu fence=%llu view=%u asInvocations=%llu msInvocations=%llu msOutputPrimitives=%llu psInvocations=%llu\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),i,
					static_cast<unsigned long long>(work.amplification),static_cast<unsigned long long>(work.mesh),
					static_cast<unsigned long long>(work.meshOutputPrimitives),static_cast<unsigned long long>(work.pixel));
			}
			if (receipt.measuredViews||!p.lastReceiptLog||receipt.recording>=p.lastReceiptLog+120) {
				if (c.placementLanes>1) std::printf("[IVG] placement recording=%llu fence=%llu lane=%u instance=%llu color=%d cascades=0x%x legacy=%d triangles=%u source=\"%ls\"\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),placementLane,
					static_cast<unsigned long long>(placed.instanceKey),used.opaque,used.cascades,receipt.legacy,receipt.virtualTriangles,c.stagedSource.c_str());
				if (stagedIvg) std::printf("[IVG] stagedCatalog receipt source=\"%ls\" recording=%llu fence=%llu legacy=%d commands=%u triangles=%u color=%d cascades=0x%x resident=%u pinned=%u\n",
					c.stagedSource.c_str(),static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),
					receipt.legacy,receipt.virtualCommands,receipt.virtualTriangles,used.opaque,used.cascades,used.resident,used.pinned);
				for (unsigned i=0;i<receipt.commandViews;++i) {
					const auto& work=receipt.commandWork[i];
					std::printf("[IVG] viewCommands recording=%llu fence=%llu view=%u blocks=%u triangles=%u groups=%u dispatches=%u\n",
						static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),i,
						work.commands,work.triangles,work.groups,work.dispatches);
				}
				if (receipt.pageWorkMeasured) std::printf(used.flatResidentLeaf?"[IVG] flatBlockWork recording=%llu fence=%llu candidateBlocks=%u\n":
					c.nodeQueue?"[IVG] nodeWork recording=%llu fence=%llu selectedNodes=%u\n":
					"[IVG] pageWork recording=%llu fence=%llu scannedPages=%u\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),receipt.scannedPages);
				std::printf("[IVG] gpuReceipt recording=%llu fence=%llu legacy=%d commands=%u triangles=%u colorRecorded=%d cascades=0x%x resident=%u pinned=%u priorGpuRequests=%u uploadsRecorded=%llu meshParentGroups=%u meshDispatches=%u flatResidentLeaf=%d opaqueWalls=%u receiverMask=0x%x\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),
					receipt.legacy,receipt.virtualCommands,receipt.virtualTriangles,used.opaque,used.cascades,used.resident,used.pinned,used.priorGpuRequests,
					static_cast<unsigned long long>(used.uploadsRecorded),receipt.meshParentGroups,receipt.nonEmptyMeshDispatches,used.flatResidentLeaf,used.opaqueWalls,used.receiverMask);
				if (used.legacyRecordingSkipped) std::printf("[IVG] retainedLegacyOmit recording=%llu fence=%llu viewMask=0x%x itemCount=%zu\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),
					used.legacyRecordingSkipped,mState->mesh->mRenderItems.size());
				if (used.batchedLegacyShadows) std::printf("[IVG] batchedLegacyShadow recording=%llu fence=%llu legacy=%d cascadeMask=0x%x indexedItems=%u\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),
					static_cast<int>(receipt.legacy),used.batchedLegacyShadows,c.legacyShadow.Count());
				if (used.batchedLegacyColorRuns) std::printf("[IVG] batchedLegacyColor recording=%llu fence=%llu legacy=%d materialRuns=%u indexedItems=%u\n",
					static_cast<unsigned long long>(receipt.recording),static_cast<unsigned long long>(receipt.fence),
					static_cast<int>(receipt.legacy),used.batchedLegacyColorRuns,c.legacyColor.Count());
				p.lastReceiptLog=receipt.recording;
			}
		}
	}
	if (c.shadowReplay&&c.shadowReplay->draw.CollectReceipt(receipt))
		ObserveMistbankShadowReplay(c,receipt,true);
	if (needsSnapshot&&!c.stream.Service(ctx.cmd)) return false;
	if (c.stream.State(c.asset)==Ivg::StreamState::Rejected) {
		if (stagedIvg) std::printf("[IVG] stagedCatalog rejected source=\"%ls\" legacy=1\n",c.stagedSource.c_str());
		std::printf("[IVG] archive rejected; using same-source legacy\n");
		c.rejected=true;return false;
	}
	// Collect the preceding frame's feedback and retire its pending reads
	// above, even after this placement stops consuming the immutable archive.
	// No page visibility, occlusion, command reuse or depth replay for holes.
	if (RigidSurfaceCut::Active(instance.surfaceCuts)) return false;
	if (needsSnapshot) c.sharedPages=c.stream.Snapshot(ctx.cmd,c.asset,diagnostic||c.rootTraversal);
	const auto& pages=c.sharedPages;
	if (!pages) return false;
	const auto metadata=c.stream.Hierarchy(c.asset);
	if (!metadata||!metadata.maximumCutBlocksPerMaterial||metadata.materials!=mState->materials.size()||mState->mesh->mRenderItems.empty()) return false;
	const auto count=metadata.materials;
	static const bool compareMesh=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_MESH",false);
	static const bool comparePassClip=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_MESH_PASS_CLIP",false);
	static const bool compareAmplify=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_AMPLIFY_MESH",false);
	static const bool pairSmallBlocks=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_PAIR_BLOCKS",false);
	const bool meshShader=stagedIvg||compareMesh;
	const bool passClip=meshShader&&(stagedIvg||comparePassClip);
	const bool amplifyMesh=passClip&&(stagedIvg||compareAmplify);
	if (!c.rasterReady) {
		const bool pairBlocks=c.nodeQueue&&amplifyMesh&&!stagedIvg&&pairSmallBlocks;
		const auto preparation=c.raster.AdvanceCreate(meshShader,passClip,amplifyMesh,pairBlocks,c.colorVariant,c.flatResidentLeaf);
		if (preparation==Ivg::RasterPreparation::Failed) {
			c.rejected=true;std::printf("[IVG] raster pipeline initialization rejected; using same-source legacy\n");return false;
		}
		if (preparation==Ivg::RasterPreparation::Ready) {
			c.rasterReady=true;
			std::printf("[IVG] raster=%s passClip=%d amplify=%d\n",meshShader?"mesh-shader":"vertex-pull",passClip?1:0,amplifyMesh?1:0);
			if (pairBlocks) std::printf("[IVG] pairedBlocks=1 scope=survivors_same_bucket\n");
		} else if (!(c.flatResidentLeaf&&meshShader)) {
			return false;
		}
	}
	// The resident mesh path has independent DXC and FXC bytecode jobs.
	// Start/poll both while keeping D3D12 device creation on this thread.
	// Until both lanes are ready, publish no virtual frame at all.
	if (!c.drawCreated) {
		const auto negativeCap=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_BUDGET_NEGATIVE",false);
		std::array<std::uint32_t,Ivg::IndirectLayout::MaxMaterials> undersized{};
		undersized.fill(1);
		const auto preparation=c.draw.AdvanceCreate(negativeCap?undersized.data():metadata.maximumCutBlocksPerMaterial,count,
			kIvgIndirectCommandBudget/(stagedIvg?kStagedIvgSlots:1),diagnostic,meshShader,amplifyMesh,
			c.viewStatistics,c.separateViewWork,c.inheritViews,c.viewTiming,c.nodeQueue,c.colorOccluders,c.receiverFootprint,c.flatResidentLeaf,c.placementLanes);
		if (preparation==Ivg::CommandPreparation::Pending) return false; // No frame cut; original color and shadows continue.
		c.drawCreated=preparation==Ivg::CommandPreparation::Ready;
		if (!c.drawCreated) { c.rejected=true;std::printf("[IVG] command budget or initialization rejected\n");return false; }
		c.diagnosticCommands=diagnostic;c.meshCommands=meshShader;c.amplifiedCommands=amplifyMesh;c.negativeCommandBudget=negativeCap;
		if (c.separateViewWork) std::printf("[IVG] perViewCommands=1 shadowBuckets=one_per_cascade\n");
		if (c.inheritViews) std::printf("[IVG] inheritedViews=1 scope=validated_nested_bounds\n");
		if (c.nodeQueue) std::printf("[IVG] nodeQueue=1 scope=selected_nodes_only\n");
	}
	if (!c.rasterReady) return false;
	struct Object { DirectX::XMFLOAT4X4 projection,view,model,inverseTranspose;DirectX::XMFLOAT4 tint; } object{};
	static_assert(sizeof(Object)==272);
	const auto& items=mState->mesh->mRenderItems;
	const GltfPreviewDrawInstance input{instance,nullptr};
	static const auto transformReview=GetEnvironmentPath(L"DX12_ISEKAI_MISTBANK_IVG_TRANSFORM_REVIEW");
	const bool reuseIdenticalNode=c.flatResidentLeaf&&transformReview==L"reuse";
	const bool measureTransforms=c.flatResidentLeaf&&(reuseIdenticalNode||transformReview==L"reference");
	using TransformClock=std::chrono::steady_clock;
	const auto transformStart=measureTransforms?TransformClock::now():TransformClock::time_point{};
	std::size_t reusedTransforms=0;
	for (std::size_t i=0;i<items.size();++i) {
		const auto& item=items[i];
		if (item.mSkinIndex>=0||item.mMaterialIndex<0||static_cast<std::uint32_t>(item.mMaterialIndex)>=count||
			GetPreviewAlphaModeForItem(*mState,item)!=static_cast<int>(CgltfAlphaMode::Opaque)) return false;
		// For admitted rigid items, the node matrix is the only per-item input to
		// the same instance solve. Do not short-circuit on a different raw node:
		// preview settings can still produce an identical effective model matrix.
		if (reuseIdenticalNode&&i>0&&std::memcmp(&item.mWorldMatrix,&items.front().mWorldMatrix,sizeof(item.mWorldMatrix))==0) {
			++reusedTransforms;
			continue;
		}
		DirectX::XMFLOAT4X4 model{},normal{};
		if (!TryBuildGltfInstancedModelMatrix(*mState,item,input,model,normal)) return false;
		if (i==0) {object.model=model;object.inverseTranspose=normal;}
		else if (std::memcmp(&object.model,&model,sizeof(model))!=0) return false;
	}
	if (measureTransforms) {
		const double cpuMs=std::chrono::duration<double,std::milli>(TransformClock::now()-transformStart).count();
		std::printf("[MistbankIvgTransformReview] recording=%llu mode=%s items=%zu solves=%zu reused=%zu cpuMs=%.6f\n",
			static_cast<unsigned long long>(GetD3D12CommandRecordingSerial()),reuseIdenticalNode?"reuse":"reference",
			items.size(),items.size()-reusedTransforms,reusedTransforms,cpuMs);
	}
	DirectX::XMStoreFloat4x4(&object.projection,*ctx.projection);
	DirectX::XMStoreFloat4x4(&object.view,ctx.camera->mViewMatrix);
	object.tint={instance.tintLinear.x,instance.tintLinear.y,instance.tintLinear.z,1.f};
	const auto layout=ForwardRenderTargetLayout::Make(ctx.colorFormat,ctx.depthFormat,ctx.indirectFormat);
	if (!c.raster.PrepareShadow(pass.shadowFormat,pass.depthBias,pass.slopeBias)||
		!c.raster.PreparePbr(mState->materials.data(),count,layout)) {
		if (meshShader) {c.rejected=true;std::printf("[IVG] paired mesh PSO preflight rejected; using same-source legacy\n");}
		return false;
	}
	for (auto* material:mState->materials) {
		material->SetCameraWorldPosition(ctx.cameraPosition.x,ctx.cameraPosition.y,ctx.cameraPosition.z);
		ApplyShadowInputsToPreviewMaterial(material,ctx);
		if (!material->PrepareResources()) return false;
	}
	p.colorObject=UploadManager::UploadTransientConstants(&object,sizeof(object));
	p.shadowObject=UploadManager::UploadTransientConstants(&object.model,sizeof(object.model));
	if (!p.colorObject||!p.shadowObject) return false;
	DirectX::XMFLOAT4X4 clip{};
	DirectX::XMStoreFloat4x4(&clip,DirectX::XMLoadFloat4x4(&object.model)*ctx.camera->mViewMatrix*(*ctx.projection));
	const Ivg::VisibilityView view{{clip._11,clip._21,clip._31,clip._41},{clip._12,clip._22,clip._32,clip._42},
		{clip._14,clip._24,clip._34,clip._44},{pass.width*.5f,pass.height*.5f,1.0f,0.0001f}};
	Ivg::VisibilityCullUnion cullUnion{};
	const bool viewsBound=(c.earlyCull||c.viewStatistics||c.viewTiming)&&MakeIvgCullUnion(p,ctx,object.model,cullUnion);
	if (c.earlyCull&&!viewsBound) return false;
	p.statisticsViewsBound=(c.viewStatistics||c.viewTiming)&&viewsBound;
	p.selectedVisibility=c.visibility.Record(ctx.cmd,c.stream,c.asset,pages,&view,1,c.earlyCull?&cullUnion:nullptr,c.flatResidentLeaf,placementLane,activePlacementMask);
	if (!p.selectedVisibility) return false;
	static const bool reuseCommands=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_REUSE_COMMANDS",false);
	if (reuseCommands&&p.selectedVisibility.flatResidentLeaf&&c.earlyCull&&viewsBound) {
		// Keep the exact value uploaded by visibility, not its frame-local GPU address.
		p.exactCommandClipThisFrame=cullUnion;
		p.exactCommandClipReady=true;
	}
	if (c.receiverFootprint&&pass.allowReceiverFootprint&&p.selectedVisibility.flatResidentLeaf&&viewsBound&&p.cullCascadeCount==3) {
		const auto& shadow=*ctx.shadowFrameConstantsCpu;
		// Same process settings as the three displaced character receivers.
		// Any unsupported filter or invalid receiver config keeps the old cull.
		static const std::array<float,3> actorOffsets{
			GetEnvironmentFloat(L"DX12_GLTF_HAIR_SHADOW_NORMAL_OFFSET",0.010f),
			GetEnvironmentFloat(L"DX12_GLTF_SKIN_SHADOW_NORMAL_OFFSET",0.014f),
			GetEnvironmentFloat(L"DX12_GLTF_EYE_SHADOW_NORMAL_OFFSET",0.008f)};
		if ((shadow.shadowParams.w==0.f||shadow.shadowParams.w==2.f)&&
			std::all_of(actorOffsets.begin(),actorOffsets.end(),[](float x){return std::isfinite(x);})) {
			GltfIvgPlacement::ReceiverKey key{};
			key.model=object.model;key.view=p.cullView;key.projection=p.cullProjection;
			std::copy_n(p.cullShadow.begin(),3,key.sun.begin());
			key.normalOffset=(std::max)({.3375f,1.35f*shadow.cascadeParams.z,*std::max_element(actorOffsets.begin(),actorOffsets.end())});
			key.texel=shadow.shadowParams.z;
			if (!p.receiverCached||std::memcmp(&key,&p.receiverKey,sizeof(key))!=0) {
				p.receiverKey=key;p.receiverCached=true;
				if (!Ivg::BuildReceiverFootprint(key.model,key.view,key.projection,key.sun.data(),3,key.normalOffset,key.texel,p.receiverPlanes))
					p.receiverPlanes={};
			}
			if (p.receiverPlanes.counts[1]||p.receiverPlanes.counts[2]) p.receiversThisFrame=&p.receiverPlanes;
		}
	}
	if (c.colorOccluders&&p.selectedVisibility.flatResidentLeaf&&!metadata.opaqueWalls.empty()&&
		std::all_of(mState->materials.begin(),mState->materials.end(),[](const Material* m) {
			return m->mbEnableDepthTest&&m->mbEnableWriteDepth&&!m->mbEnableAlphaBlend&&
				!m->mFrontCounterClockwise&&m->mD3D12_CULL_MODE!=D3D12_CULL_MODE_FRONT;
		})) {
		using namespace DirectX;
		XMFLOAT3 eye{};XMVECTOR det{};
		const auto inverse=XMMatrixInverse(&det,XMLoadFloat4x4(&object.model));
		if (std::isfinite(XMVectorGetX(det))&&std::abs(XMVectorGetX(det))>1e-8f) {
			XMStoreFloat3(&eye,XMVector3TransformCoord(XMVectorSet(ctx.cameraPosition.x,ctx.cameraPosition.y,ctx.cameraPosition.z,1),inverse));
			if (p.wallWidth!=pass.width||p.wallHeight!=pass.height||std::memcmp(&clip,&p.wallProjection,sizeof(clip))!=0||
				std::memcmp(&eye,&p.wallEye,sizeof(eye))!=0) {
				p.wallPlanes={};p.wallProjection=clip;p.wallEye=eye;p.wallWidth=pass.width;p.wallHeight=pass.height;
				if (!Ivg::BuildOpaqueWallConstants(metadata.opaqueWalls,clip,eye,static_cast<float>(pass.width),static_cast<float>(pass.height),p.wallPlanes))
					p.wallPlanes={};
			}
			if (p.wallPlanes.header[0]) p.wallsThisFrame=&p.wallPlanes;
		}
	}
	if (c.viewStatistics&&viewsBound&&!c.receiverAuditReported&&pages.residentPages==pages.pageCount) {
		TraceIvgReceiverInputs(p,ctx,object.model);
		c.receiverAuditReported=true;
	}
	p.selectedPages=pages;p.instance=instance;p.layout=layout;p.pass=pass;
	return true;
}

bool GltfPreviewRenderer::FinalizeVirtualGeometry(ID3D12GraphicsCommandList* cmd,bool* receiverRestricted,bool recordUnrestrictedShadowAudit,unsigned placementLane) {
	if (receiverRestricted) *receiverRestricted=false;
	if (!cmd||!HasVirtualGeometryCandidate()) return false;
	auto& c=*mState->ivg;
	if (placementLane>=c.placementLanes) return false;
	auto& p=c.placements[placementLane];
	const auto pages=std::exchange(p.selectedPages,{});
	const auto visible=std::exchange(p.selectedVisibility,{});
	if (!pages||!visible||visible.placementLane!=placementLane||pages.recording!=GetD3D12CommandRecordingSerial()) return false;
	// Callers that cannot retire a restricted cache get the original cull.
	const auto* receiver=receiverRestricted?p.receiversThisFrame:nullptr;
	const auto* exactClip=!recordUnrestrictedShadowAudit&&visible.flatResidentLeaf&&p.exactCommandClipReady
		? &p.exactCommandClipThisFrame : nullptr;
	p.exactCommandClipReady=false;
	p.frame=c.draw.Record(cmd,pages,visible,p.wallsThisFrame,receiver,exactClip);
	if (!p.frame) return false;
	if (exactClip&&(p.initialCommandReuseLogs<3||p.frame.reusedCommands!=p.lastCommandReuseHit)) {
		std::printf("[IVG] commandReuse recording=%llu state=%s\n",static_cast<unsigned long long>(p.frame.recording),
			p.frame.reusedCommands?"hit":"miss");
		if (p.initialCommandReuseLogs<3) ++p.initialCommandReuseLogs;
		p.lastCommandReuseHit=p.frame.reusedCommands;
	}
	if (visible.residentTraversal&&!c.residentTraversalReported) {
		std::printf("[IVG] residentTraversal recording=%llu residentPages=%u totalPages=%u\n",
			static_cast<unsigned long long>(p.frame.recording),pages.residentPages,pages.pageCount);
		c.residentTraversalReported=true;
	}
	if (visible.flatResidentLeaf&&!c.flatResidentReported) {
		std::printf("[IVG] flatResidentLeaf recording=%llu residentPages=%u totalPages=%u\n",
			static_cast<unsigned long long>(p.frame.recording),pages.residentPages,pages.pageCount);
		c.flatResidentReported=true;
	}
	const auto activeWalls=p.wallsThisFrame?p.wallsThisFrame->header[0]:0u;
	const auto receiverMask=receiver?((receiver->counts[1]?2u:0u)|(receiver->counts[2]?4u:0u)):0u;
	if (receiverMask) {
		*receiverRestricted=true;
		if (!c.receiverReported) {
			std::printf("[IVG] receiverFootprint recording=%llu mask=0x%x mid=%u far=%u\n",static_cast<unsigned long long>(p.frame.recording),
				receiverMask,receiver->counts[1],receiver->counts[2]);
			c.receiverReported=true;
		}
	}
	if (activeWalls&&!c.opaqueWallsReported) {
		std::printf("[IVG] opaqueWalls recording=%llu active=%u\n",static_cast<unsigned long long>(p.frame.recording),activeWalls);
		c.opaqueWallsReported=true;
	}
	p.drawUses[p.frame.recording%p.drawUses.size()]={{p.frame.recording,0,false,pages.residentPages,pages.pinnedPages,c.priorGpuRequests,pages.uploadsRecorded,visible.flatResidentLeaf,activeWalls,receiverMask},p.instance.instanceKey};
	if (!placementLane&&recordUnrestrictedShadowAudit&&receiverMask&&visible.flatResidentLeaf&&p.cullCascadeCount==3&&
		c.diagnosticCommands&&!c.negativeCommandBudget&&!c.viewStatistics&&!c.viewTiming&&c.earlyCull&&c.separateViewWork&&c.nodeQueue) {
		try {
			if (!c.shadowReplay) c.shadowReplay=std::make_unique<GltfIvgCandidate::ShadowReplay>();
			auto& replay=*c.shadowReplay;
			if (!replay.initialized&&!replay.failed) {
				const auto hierarchy=c.stream.Hierarchy(c.asset);
				if (!hierarchy||!hierarchy.maximumCutBlocksPerMaterial) replay.failed=true;
				else {
					const auto prep=replay.draw.AdvanceCreate(hierarchy.maximumCutBlocksPerMaterial,hierarchy.materials,kIvgIndirectCommandBudget,
						c.diagnosticCommands,c.meshCommands,c.amplifiedCommands,c.viewStatistics,c.separateViewWork,c.inheritViews,
						c.viewTiming,c.nodeQueue,c.colorOccluders,c.receiverFootprint,c.flatResidentLeaf);
					replay.initialized=prep==Ivg::CommandPreparation::Ready;
					replay.failed=prep==Ivg::CommandPreparation::Failed;
				}
				if (replay.failed) std::printf("[MistbankIvgShadowReplay] status=init_failed recording=%llu\n",static_cast<unsigned long long>(p.frame.recording));
			}
			if (replay.initialized&&!replay.failed) {
				// Keep the identical shader, page snapshot, visibility, walls and command
				// capacity. Passing null supplies zero receiver planes only in this lane.
				replay.frame=replay.draw.Record(cmd,pages,visible,p.wallsThisFrame,nullptr);
				if (replay.frame) {
					auto& use=replay.uses[replay.frame.recording%replay.uses.size()];
					use={};use.recording=replay.frame.recording;
				}
			}
		} catch (...) {
			// No audit allocation or PSO failure may clear or reject the primary cut.
			if (c.shadowReplay) { c.shadowReplay->failed=true;c.shadowReplay->frame={}; }
			std::printf("[MistbankIvgShadowReplay] status=init_exception recording=%llu\n",static_cast<unsigned long long>(p.frame.recording));
		}
	}
	if (!c.reported) {
		std::printf("[IVG] prepared recording=%llu modelInstance=%llu nodes=%u pages=%u materials=%u\n",
			static_cast<unsigned long long>(p.frame.recording),static_cast<unsigned long long>(p.instance.instanceKey),visible.nodes,pages.pageCount,
			c.stream.Hierarchy(c.asset).materials);
		c.reported=true;
	}
	return true;
}

bool GltfPreviewRenderer::DrawVirtualGeometryMainDepth(const RenderFrameContext& ctx,const GltfRenderInstanceDesc& instance) {
	if (!IsReady()||!HasVirtualGeometryCandidate()||!ctx.cmd||!ctx.colorRtv.ptr||!ctx.depthDsv.ptr||!ctx.sceneDepthResource||
		!ctx.camera||!ctx.projection||!instance.asset.IsValid()||instance.animationPlayback.valid||instance.authoredSkinPalettes||
		instance.authoredMorphWeights||instance.ik.enabled||instance.ragdoll.enabled||instance.cloth.enabled||
		instance.rootMotion.removeFromPose||IsFixtureDxrInstance(ctx,instance)||!IsRigidAsset()) return false;
	auto& c=*mState->ivg;
	const auto& p=c.placements[0]; // The authored depth replay remains a singleton diagnostic.
	if (!c.earlyCull||!c.amplifiedCommands||c.colorVariant!=Ivg::ColorVariant::Original||
		!MatchesIvgForwardColor(p,ctx,instance,c.earlyCull)||!ValidateForwardRenderTargets(ctx)) return false;
	const auto depth=ctx.sceneDepthResource->GetDesc();
	// The scoped forward lane uses a single-sample D24 view of the actual HDR depth texture.
	if (ctx.depthFormat!=DXGI_FORMAT_D24_UNORM_S8_UINT||depth.Format!=DXGI_FORMAT_R24G8_TYPELESS||
		depth.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||!(depth.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)||
		depth.DepthOrArraySize!=1||depth.MipLevels!=1||depth.SampleDesc.Count!=1||depth.SampleDesc.Quality!=0||
		p.pass.width<=0||p.pass.height<=0||depth.Width!=static_cast<UINT64>(p.pass.width)||
		depth.Height!=static_cast<UINT>(p.pass.height)) return false;
	// Raster preflights the same late-color material resources and command counts
	// before binding depth. Only the actual late color draw reports opaque use.
	if (!c.raster.DrawPbrDepth(ctx.cmd,c.draw,p.frame,p.colorObject,mState->materials.data(),
		static_cast<std::uint32_t>(mState->materials.size()),ctx.depthDsv)) return false;
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	return true;
}

bool GltfPreviewRenderer::DrawUnrestrictedIvgShadowAudit(const ShadowRenderContext& ctx,const GltfRenderInstanceDesc& instance) {
	if (!HasVirtualGeometryCandidate()||!ctx.cmd||!ctx.depthDsv.ptr||!ctx.shadowFrameConstants||ctx.cascadeIndex>=3||
		ctx.depthFormat!=DXGI_FORMAT_D32_FLOAT) return false;
	auto& c=*mState->ivg;
	const auto& p=c.placements[0];
	auto* replay=c.shadowReplay.get();
	if (!replay||replay->failed||!replay->frame||replay->frame.recording!=p.frame.recording||!MatchesIvgFrame(p,instance)||
		!MatchesIvgSunView(p,ctx)||ctx.depthFormat!=p.pass.shadowFormat||ctx.depthBias!=p.pass.depthBias||
		ctx.slopeScaledDepthBias!=p.pass.slopeBias) return false;
	const auto& live=p.drawUses[p.frame.recording%p.drawUses.size()].draw;
	auto& use=replay->uses[p.frame.recording%replay->uses.size()];
	const auto bit=1u<<ctx.cascadeIndex;
	if (live.serial!=p.frame.recording||!(live.cascades&bit)||use.recording!=p.frame.recording||(use.cascades&bit)||
		use.liveLight[ctx.cascadeIndex]!=ctx.shadowFrameConstants||!use.liveDsv[ctx.cascadeIndex]||
		use.liveDsv[ctx.cascadeIndex]==ctx.depthDsv.ptr) return false;
	if (!c.raster.DrawShadow(ctx.cmd,replay->draw,replay->frame,ctx.shadowFrameConstants,p.shadowObject,
		static_cast<std::uint32_t>(mState->materials.size()),ctx.cascadeIndex)) return false;
	use.cascades|=bit;
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	return true;
}

bool GltfPreviewRenderer::AppendStaticOpaqueWorldTriangles(const GltfRenderInstanceDesc& desc,
	std::vector<DxrStaticScene::Triangle>& out, std::string& reason) const {
	const size_t original = out.size();
	const auto reject = [&](const char* message) { out.resize(original); reason = message; return false; };
	if (RigidSurfaceCut::Active(desc.surfaceCuts)) return reject("dynamic_cut_not_static");
	if (!IsReady() || !IsRigidAsset() || !desc.visible || desc.animationPlayback.valid ||
		desc.ik.enabled || desc.ragdoll.enabled || desc.cloth.enabled || desc.rootMotion.removeFromPose)
		return reject("not_static_opaque_instance");
	GltfPreviewDrawInstance instance{};
	instance.desc = desc;
	const auto& mesh = *mState->mesh;
	try {
		for (const auto& item : mesh.mRenderItems) {
			if (item.mSkinIndex >= 0 || item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(mesh.mSubMeshes.size()) ||
				GetPreviewAlphaModeForItem(*mState, item) != static_cast<int>(CgltfAlphaMode::Opaque)) return reject("nonopaque_source");
			const auto* sub = mesh.mSubMeshes[item.mSubMeshIndex];
			if (!sub || !sub->mVertexData) return reject("missing_source_vertices");
			const bool indexed = sub->mIBO != nullptr;
			const int elements = indexed ? sub->mIndexCount : sub->mVertexCount;
			if (elements <= 0 || elements % 3 || (indexed && (!sub->mIndexes || sub->mIBOView.Format != DXGI_FORMAT_R32_UINT)))
				return reject("invalid_topology");
			if (out.size() + size_t(elements / 3) > DxrStaticScene::MaxTriangles) return reject("triangle_budget");
			DirectX::XMFLOAT4X4 model{}, inverseTranspose{};
			if (!TryBuildGltfInstancedModelMatrix(*mState, item, instance, model, inverseTranspose) ||
				model._14 != 0.f || model._24 != 0.f || model._34 != 0.f || model._44 != 1.f) return reject("invalid_render_transform");
			for (int i = 0; i < elements; i += 3) {
				DxrStaticScene::Triangle triangle{};
				for (int corner = 0; corner < 3; ++corner) {
					const auto index = indexed ? sub->mIndexes[i + corner] : unsigned(i + corner);
					if (index >= unsigned(sub->mVertexCount)) return reject("index_out_of_range");
					const auto& p = sub->mVertexData[index].mPosition;
					if (p.w != 1.0f) return reject("invalid_vertex_w");
					const auto v = TransformPointByRowMatrix(p, model);
					if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return reject("nonfinite_vertex");
					triangle.vertices[corner] = { v.x, v.y, v.z };
				}
				out.push_back(triangle);
			}
		}
	} catch (const std::bad_alloc&) { return reject("triangle_allocation_failed"); }
	if (out.size() == original) return reject("empty_source");
	reason.clear();
	return true;
}

bool GltfPreviewRenderer::GetStaticDrawLocalBounds(
	GltfPreviewModelBounds& outBounds, std::string& outUnavailableReason) const {
	return MeasureStaticDrawBounds(outBounds, outUnavailableReason, nullptr);
}

bool GltfPreviewRenderer::MeasureStaticDrawBounds(GltfPreviewModelBounds& outBounds,
	std::string& outUnavailableReason, std::vector<GltfPreviewModelBounds>* clusters) const {
	outUnavailableReason.clear();
	if (!IsReady() || !mState || !mState->mesh) {
		outUnavailableReason = "mesh_renderer_not_ready"; return false;
	}
	const auto& mesh = *mState->mesh;
	if (!mesh.mRuntimeAnimationClips.empty() || !mesh.mGltfSkins.empty()) {
		outUnavailableReason = "animated_or_skinned_mesh_unsupported"; return false;
	}
	if (mesh.mRenderItems.empty()) {
		outUnavailableReason = "static_draw_items_missing"; return false;
	}
	constexpr uint64_t maximumObservationVertices = 1000000;
	if (mesh.mSubMeshes.size() > maximumObservationVertices || mesh.mRenderItems.size() > maximumObservationVertices) {
		outUnavailableReason = "static_draw_vertex_budget_exceeded"; return false;
	}
	uint64_t loadedVertices = 0;
	for (const auto* sub : mesh.mSubMeshes) {
		if (!sub || sub->mVertexCount <= 0) continue;
		const auto count = static_cast<uint64_t>(sub->mVertexCount);
		if (count > maximumObservationVertices - loadedVertices) {
			outUnavailableReason = "static_draw_vertex_budget_exceeded"; return false;
		}
		loadedVertices += count;
	}
	uint64_t observationVertices = 0;
	for (const auto& item : mesh.mRenderItems) {
		if (item.mSkinIndex >= 0 || item.mSubMeshIndex < 0 ||
			item.mSubMeshIndex >= static_cast<int>(mesh.mSubMeshes.size())) {
			outUnavailableReason = "unsupported_static_draw_item"; return false;
		}
		const auto* sub = mesh.mSubMeshes[item.mSubMeshIndex];
		if (!sub || !sub->mVertexData || sub->mVertexCount <= 0 || sub->HasMorphTargets()) {
			outUnavailableReason = "missing_or_deforming_static_vertices"; return false;
		}
		const auto count = static_cast<uint64_t>(sub->mVertexCount);
		if (count > maximumObservationVertices - observationVertices) {
			outUnavailableReason = "static_draw_vertex_budget_exceeded"; return false;
		}
		observationVertices += count;
	}
	GltfPreviewDrawInstance instance = {};
	DirectX::XMStoreFloat4x4(&instance.desc.worldTransform, DirectX::XMMatrixIdentity());
	Bounds3 bounds;
	std::vector<GltfPreviewModelBounds> itemBounds;
	if (clusters && mesh.mRenderItems.size() > 1) itemBounds.reserve(mesh.mRenderItems.size());
	for (const auto& item : mesh.mRenderItems) {
		if (item.mSkinIndex >= 0 || item.mSubMeshIndex < 0 ||
			item.mSubMeshIndex >= static_cast<int>(mesh.mSubMeshes.size())) {
			outUnavailableReason = "unsupported_static_draw_item"; return false;
		}
		const auto* sub = mesh.mSubMeshes[item.mSubMeshIndex];
		if (!sub || !sub->mVertexData || sub->mVertexCount <= 0 || sub->HasMorphTargets()) {
			outUnavailableReason = "missing_or_deforming_static_vertices"; return false;
		}
		DirectX::XMFLOAT4X4 model = {}, inverseTranspose = {};
		if (!TryBuildGltfInstancedModelMatrix(*mState, item, instance, model, inverseTranspose, &outUnavailableReason)) {
			if (outUnavailableReason.empty()) outUnavailableReason = "invalid_static_draw_matrix";
			return false;
		}
		if (model._14 != 0.f || model._24 != 0.f || model._34 != 0.f || model._44 != 1.f) {
			outUnavailableReason = "nonaffine_static_draw_matrix"; return false;
		}
		Bounds3 itemBox;
		for (int vertexIndex = 0; vertexIndex < sub->mVertexCount; ++vertexIndex) {
			const auto& p = sub->mVertexData[vertexIndex].mPosition;
			if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || p.w != 1.f) {
				outUnavailableReason = "invalid_static_vertex_position"; return false;
			}
			const auto point = TransformPointByRowMatrix(p, model);
			if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
				outUnavailableReason = "nonfinite_static_draw_bounds"; return false;
			}
			if (clusters && mesh.mRenderItems.size() > 1) IncludeBoundsPoint(itemBox, point);
			else IncludeBoundsPoint(bounds, point);
		}
		if (itemBox.valid) {
			itemBounds.push_back({true, itemBox.min, itemBox.max});
			IncludeBoundsPoint(bounds, itemBox.min);
			IncludeBoundsPoint(bounds, itemBox.max);
		}
	}
	if (!bounds.valid) { outUnavailableReason = "static_draw_bounds_missing"; return false; }
	GltfPreviewModelBounds candidate = {};
	candidate.valid = true; candidate.min = bounds.min; candidate.max = bounds.max;
	candidate.height = bounds.max.y - bounds.min.y; candidate.radius = BoundsRadius(bounds);
	outBounds = candidate;
	if (clusters) *clusters = std::move(itemBounds);
	return true;
}

bool GltfPreviewRenderer::GetRigidShadowLocalBounds(GltfPreviewModelBounds& outBounds) const {
	if (!IsReady() || !mState->mesh->mGltfSkins.empty() || !mState->mesh->mGltfAnimations.empty() ||
		!mState->mesh->mRuntimeAnimationClips.empty()) return false;
	auto& state = *mState;
	if (!state.rigidShadowBoundsChecked) {
		std::string unavailableReason;
		MeasureStaticDrawBounds(state.rigidShadowBounds, unavailableReason, &state.rigidDrawItemBounds);
		state.rigidShadowBoundsChecked = true;
	}
	if (!state.rigidShadowBounds.valid) return false;
	outBounds = state.rigidShadowBounds;
	return true;
}

bool GltfPreviewRenderer::GetRigidMainDrawLocalBounds(GltfPreviewModelBounds& outBounds) const {
	// A baked take forces its own node transforms and normalization. The
	// ordinary rigid measurement is not a bounds certificate for that mode.
	return mState && !mState->bakedSceneTake && GetRigidShadowLocalBounds(outBounds);
}

static UINT64 AlignGltfPaletteIndexedBufferBytes(UINT64 byteSize) {
	return (std::max<UINT64>)(256ull, (byteSize + 255ull) & ~255ull);
}

static bool EnsureGltfPaletteIndexedDefaultBuffer(
	GltfPaletteIndexedGpuBuffer& buffer,
	UINT64 requiredBytes,
	const char* tag,
	const wchar_t* debugName) {
	if (requiredBytes == 0 || IsDirect3DDeviceRemoved()) {
		return false;
	}
	if (buffer.resource && buffer.capacityBytes >= requiredBytes) {
		return true;
	}
	buffer.Release(tag ? tag : "GltfPaletteIndexedBuffer.Grow");
	const UINT64 capacityBytes = AlignGltfPaletteIndexedBufferBytes(requiredBytes);
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = capacityBytes;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	ID3D12Resource* resource = nullptr;
	const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&resource));
	if (FAILED(hr) || !resource) {
		printf("[Scene] Warning: palette indexed default buffer CreateCommittedResource failed hr=0x%08X bytes=%llu\n",
			static_cast<unsigned int>(hr),
			static_cast<unsigned long long>(capacityBytes));
		return false;
	}
	if (debugName) {
		resource->SetName(debugName);
	}
	buffer.resource = resource;
	buffer.capacityBytes = capacityBytes;
	buffer.state = D3D12_RESOURCE_STATE_COPY_DEST;
	buffer.handle = RegisterGpuResource(resource,
		GpuResourceCategory::Buffer,
		GpuResourceOwnerKind::FeatureOwned,
		capacityBytes,
		tag ? tag : "GltfPaletteIndexedBuffer",
		debugName ? debugName : L"GLTF Palette Indexed Buffer");
	return true;
}

static bool UploadGltfPaletteIndexedBuffer(
	ID3D12GraphicsCommandList* cmd,
	GltfPaletteIndexedGpuBuffer& buffer,
	const void* data,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!cmd || !data || byteSize == 0) {
		return false;
	}
	if (!EnsureGltfPaletteIndexedDefaultBuffer(buffer, byteSize, tag, debugName)) {
		return false;
	}
	const auto upload = UploadManager::AllocateTransient(byteSize, 256);
	if (!upload) return false;
	std::memcpy(upload.cpuAddress, data, static_cast<size_t>(byteSize));
	if (buffer.state != D3D12_RESOURCE_STATE_COPY_DEST) {
		D3D12_RESOURCE_BARRIER toCopy = InitResourceBarrier(buffer.resource, buffer.state, D3D12_RESOURCE_STATE_COPY_DEST);
		cmd->ResourceBarrier(1, &toCopy);
		buffer.state = D3D12_RESOURCE_STATE_COPY_DEST;
	}
	cmd->CopyBufferRegion(buffer.resource, 0, upload.resource, upload.offset, byteSize);
	D3D12_RESOURCE_BARRIER toSrv = InitResourceBarrier(buffer.resource, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	cmd->ResourceBarrier(1, &toSrv);
	buffer.state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	return true;
}

static void AppendGltfPaletteRows(
	std::vector<DirectX::XMFLOAT4>& rows,
	const std::vector<DirectX::XMFLOAT4X4>* palette) {
	const DirectX::XMFLOAT4X4 identity = IdentityMatrix4x4();
	for (int i = 0; i < kGltfPaletteIndexedBoneCount; ++i) {
		const DirectX::XMFLOAT4X4* m = &identity;
		if (palette && i < static_cast<int>(palette->size())) {
			m = &(*palette)[i];
		}
		rows.push_back(DirectX::XMFLOAT4(m->_11, m->_12, m->_13, m->_14));
		rows.push_back(DirectX::XMFLOAT4(m->_21, m->_22, m->_23, m->_24));
		rows.push_back(DirectX::XMFLOAT4(m->_31, m->_32, m->_33, m->_34));
		rows.push_back(DirectX::XMFLOAT4(m->_41, m->_42, m->_43, m->_44));
	}
}

struct GltfPaletteIndexedPoseEntry {
	int skinIndex = -1;
	int clipIndex = 0;
	int sampleTick = 0;
	float sampleTime = 0.0f;
	uint32_t baseRow = 0;
};

static uint32_t FindOrAppendGltfPaletteIndexedPose(
	const GltfPreviewRendererState& state,
	int skinIndex,
	int clipIndex,
	int sampleTick,
	float sampleTime,
	std::vector<GltfPaletteIndexedPoseEntry>& poses,
	std::vector<DirectX::XMFLOAT4>& paletteRows) {
	for (const GltfPaletteIndexedPoseEntry& pose : poses) {
		if (pose.skinIndex == skinIndex && pose.clipIndex == clipIndex && pose.sampleTick == sampleTick) {
			return pose.baseRow;
		}
	}
	CgltfRuntimeAnimationPaletteResult paletteStorage;
	const std::vector<DirectX::XMFLOAT4X4>* palette = ResolveGltfInstancedPalette(state, skinIndex, clipIndex, sampleTime, paletteStorage);
	GltfPaletteIndexedPoseEntry pose = {};
	pose.skinIndex = skinIndex;
	pose.clipIndex = clipIndex;
	pose.sampleTick = sampleTick;
	pose.sampleTime = sampleTime;
	pose.baseRow = static_cast<uint32_t>(paletteRows.size());
	AppendGltfPaletteRows(paletteRows, palette);
	poses.push_back(pose);
	return pose.baseRow;
}

struct GltfPaletteIndexedDrawRun {
	size_t itemIndex = 0;
	uint32_t instanceOffset = 0;
	uint32_t instanceCount = 0;
	std::vector<size_t> instanceIndices;
};

static bool UploadGltfPaletteIndexedBuffers(
	GltfPreviewRendererState& state,
	ID3D12GraphicsCommandList* cmd,
	const std::vector<GltfPaletteIndexedInstanceData>& instanceData,
	const std::vector<DirectX::XMFLOAT4>& paletteRows,
	GltfPaletteIndexedFrameBuffers*& outBuffers) {
	if (!cmd || instanceData.empty() || paletteRows.empty()) {
		return false;
	}
	GltfPaletteIndexedFrameBuffers& buffers =
		state.paletteIndexedFrameBuffers[state.paletteIndexedFrameCursor % kGltfPaletteIndexedFrameRingCount];
	state.paletteIndexedFrameCursor = (state.paletteIndexedFrameCursor + 1) % kGltfPaletteIndexedFrameRingCount;
	const UINT64 instanceBytes = static_cast<UINT64>(instanceData.size() * sizeof(GltfPaletteIndexedInstanceData));
	const UINT64 paletteBytes = static_cast<UINT64>(paletteRows.size() * sizeof(DirectX::XMFLOAT4));
	const bool instanceOk = UploadGltfPaletteIndexedBuffer(cmd,
		buffers.instanceBuffer,
		instanceData.data(),
		instanceBytes,
		"GltfPaletteIndexed.InstanceBuffer",
		L"GLTF Palette Indexed Instance Buffer");
	const bool paletteOk = UploadGltfPaletteIndexedBuffer(cmd,
		buffers.paletteBuffer,
		paletteRows.data(),
		paletteBytes,
		"GltfPaletteIndexed.PaletteBuffer",
		L"GLTF Palette Indexed Palette Buffer");
	if (!instanceOk || !paletteOk) {
		return false;
	}
	outBuffers = &buffers;
	return true;
}

static void MaybeLogGltfPaletteIndexedInstancing(
	uint32_t assetId,
	unsigned int instances,
	unsigned int uniquePalettes,
	unsigned int paletteRows,
	unsigned int instancedDraws,
	unsigned int instancedInstanceItems,
	unsigned int fallbackAlpha,
	unsigned int fallbackMorph,
	unsigned int fallbackSingleton,
	UINT64 instanceBytes,
	UINT64 paletteBytes) {
	if (!DebugSetting_GltfPaletteInstancingLog()) {
		return;
	}
	struct LogThrottle {
		uint32_t assetId = 0;
		LARGE_INTEGER lastLog = {};
	};
	static std::vector<LogThrottle> sThrottles;
	static LARGE_INTEGER sFrequency = {};
	if (sFrequency.QuadPart == 0) {
		QueryPerformanceFrequency(&sFrequency);
	}
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	LogThrottle* throttle = nullptr;
	for (LogThrottle& candidate : sThrottles) {
		if (candidate.assetId == assetId) {
			throttle = &candidate;
			break;
		}
	}
	if (!throttle) {
		LogThrottle entry = {};
		entry.assetId = assetId;
		sThrottles.push_back(entry);
		throttle = &sThrottles.back();
	}
	const double elapsedSeconds = (throttle->lastLog.QuadPart == 0 || sFrequency.QuadPart == 0)
		? 999.0
		: static_cast<double>(now.QuadPart - throttle->lastLog.QuadPart) / static_cast<double>(sFrequency.QuadPart);
	if (elapsedSeconds < 1.0) {
		return;
	}
	throttle->lastLog = now;
	printf("[GltfPaletteInstancing] asset=%u instances=%u uniquePalettes=%u paletteRows=%u instancedDraws=%u instanceItems=%u fallback(alpha=%u morph=%u singleton=%u) bufferKB(instance=%.1f palette=%.1f)\n",
		assetId,
		instances,
		uniquePalettes,
		paletteRows,
		instancedDraws,
		instancedInstanceItems,
		fallbackAlpha,
		fallbackMorph,
		fallbackSingleton,
		static_cast<double>(instanceBytes) / 1024.0,
		static_cast<double>(paletteBytes) / 1024.0);
}

static bool DrawGltfPaletteIndexedInstancedRun(
	GltfPreviewRendererState& state,
	const RenderFrameContext& ctx,
	GltfPaletteIndexedFrameBuffers& buffers,
	D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuVA,
	const GltfPaletteIndexedDrawRun& run) {
	if (!state.mesh || !ctx.cmd || !frameCbGpuVA ||
		run.itemIndex >= state.mesh->mRenderItems.size() ||
		run.instanceCount == 0 ||
		!buffers.instanceBuffer.resource ||
		!buffers.paletteBuffer.resource) {
		return false;
	}
	const SkinedMeshRenderItem& item = state.mesh->mRenderItems[run.itemIndex];
	if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
		return false;
	}
	SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
	if (!sub) {
		return false;
	}
	Material* material = ResolvePreviewPaletteInstancedMaterialForItem(state, item);
	if (!material) {
		return false;
	}
	material->SetCameraWorldPosition(ctx.cameraPosition.x, ctx.cameraPosition.y, ctx.cameraPosition.z);
	ApplyShadowInputsToPreviewMaterial(material, ctx);
	if (!material->Active(ctx.cmd, static_cast<int>(sizeof(SkinedMeshVertexData)),
		ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache, ctx.indirectFormat)) return false;
	const D3D12_GPU_VIRTUAL_ADDRESS instanceGpuVA = buffers.instanceBuffer.resource->GetGPUVirtualAddress() +
		static_cast<D3D12_GPU_VIRTUAL_ADDRESS>(run.instanceOffset) * sizeof(GltfPaletteIndexedInstanceData);
	const D3D12_GPU_VIRTUAL_ADDRESS paletteGpuVA = buffers.paletteBuffer.resource->GetGPUVirtualAddress();
	if (frameCbGpuVA == 0 || instanceGpuVA == 0 || paletteGpuVA == 0) {
		return false;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, frameCbGpuVA);
		ctx.commandStateCache->SetRootShaderResourceView(ctx.cmd, 5, instanceGpuVA);
		ctx.commandStateCache->SetRootShaderResourceView(ctx.cmd, 6, paletteGpuVA);
	}
	else {
		ctx.cmd->SetGraphicsRootConstantBufferView(0, frameCbGpuVA);
		ctx.cmd->SetGraphicsRootShaderResourceView(5, instanceGpuVA);
		ctx.cmd->SetGraphicsRootShaderResourceView(6, paletteGpuVA);
	}
	sub->RenderInstanced(ctx.cmd, run.instanceCount);
	return true;
}

static void DrawGltfPaletteIndexedInstancedCandidates(
	GltfPreviewRendererState& state,
	const RenderFrameContext& ctx,
	const std::vector<GltfPreviewDrawInstance>& instances,
	std::vector<std::vector<unsigned char>>& skipMasks) {
	if (!CanUseGltfPaletteIndexedInstancing() || !state.mesh || !ctx.cmd || !ctx.projection || !ctx.camera || instances.size() < 2) {
		return;
	}
	const float sAnimationPoseCacheFps = GetGltfAnimationPoseCacheFps();
	const bool useQuantizedAnimationPose = sAnimationPoseCacheFps > 0.0001f;
	const int minInstancedCount = GetGltfPaletteIndexedInstancedMinCount();
	std::vector<GltfPaletteIndexedInstanceData> instanceData;
	std::vector<DirectX::XMFLOAT4> paletteRows;
	std::vector<GltfPaletteIndexedPoseEntry> palettePoses;
	std::vector<GltfPaletteIndexedDrawRun> drawRuns;
	const std::vector<size_t> drawOrder = BuildPreviewDrawOrder(state, ctx.cameraPosition);
	unsigned int visibleInstances = 0;
	unsigned int fallbackAlpha = 0;
	unsigned int fallbackMorph = 0;
	unsigned int fallbackSingleton = 0;
	for (const GltfPreviewDrawInstance& instance : instances) {
		if (instance.runtime && instance.desc.visible && instance.runtime->visible) {
			++visibleInstances;
		}
	}
	for (size_t itemIndex : drawOrder) {
		if (itemIndex >= state.mesh->mRenderItems.size()) {
			continue;
		}
		const SkinedMeshRenderItem& item = state.mesh->mRenderItems[itemIndex];
		if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
			continue;
		}
		SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
		const int alphaMode = GetPreviewAlphaModeForItem(state, item);
		if (alphaMode == static_cast<int>(CgltfAlphaMode::Blend) && !CanUseGltfPaletteIndexedAlpha()) {
			fallbackAlpha += visibleInstances;
			continue;
		}
		if (sub && sub->HasMorphTargets()) {
			fallbackMorph += visibleInstances;
			continue;
		}
		if (!IsGltfPaletteIndexedInstancingEligibleItem(state, item, sub)) {
			continue;
		}
		std::vector<GltfPaletteIndexedInstanceData> pending;
		std::vector<size_t> pendingInstanceIndices;
		pending.reserve(instances.size());
		pendingInstanceIndices.reserve(instances.size());
		for (size_t instanceIndex = 0; instanceIndex < instances.size(); ++instanceIndex) {
			const GltfPreviewDrawInstance& instance = instances[instanceIndex];
			if (!instance.runtime || !instance.desc.visible || !instance.runtime->visible) {
				continue;
			}
			if (GltfInstanceBlocksSharedPalette(instance)) {
				continue;
			}
			const int clipIndex = GetGltfDrawInstanceClipIndex(state, instance);
			const int sampleTick = GetGltfDrawInstanceEffectiveSampleTick(
				state,
				instance,
				useQuantizedAnimationPose ? sAnimationPoseCacheFps : 0.0f,
				ctx.deltaTime,
				clipIndex);
			const float sampleTime = useQuantizedAnimationPose
				? AnimationSampleTimeFromTick(sampleTick, sAnimationPoseCacheFps, GetGltfDrawInstanceEffectiveSampleTime(state, instance, ctx.deltaTime, clipIndex))
				: GetGltfDrawInstanceEffectiveSampleTime(state, instance, ctx.deltaTime, clipIndex);
			GltfPaletteIndexedInstanceData data = {};
			if (!TryBuildGltfInstancedModelMatrix(state, item, instance, data.modelMatrix, data.inverseTransposeMatrix)) {
				continue;
			}
			data.paletteBaseRow = FindOrAppendGltfPaletteIndexedPose(
				state,
				item.mSkinIndex,
				clipIndex,
				sampleTick,
				sampleTime,
				palettePoses,
				paletteRows);
			pending.push_back(data);
			pendingInstanceIndices.push_back(instanceIndex);
		}
		if (pending.size() < static_cast<size_t>(minInstancedCount)) {
			fallbackSingleton += static_cast<unsigned int>(pending.size());
			continue;
		}
		GltfPaletteIndexedDrawRun run = {};
		run.itemIndex = itemIndex;
		run.instanceOffset = static_cast<uint32_t>(instanceData.size());
		run.instanceCount = static_cast<uint32_t>(pending.size());
		run.instanceIndices = pendingInstanceIndices;
		instanceData.insert(instanceData.end(), pending.begin(), pending.end());
		drawRuns.push_back(run);
	}
	if (drawRuns.empty() || instanceData.empty() || paletteRows.empty()) {
		return;
	}
	DirectX::XMFLOAT4X4 frameMatrices[2];
	DirectX::XMStoreFloat4x4(&frameMatrices[0], *ctx.projection);
	DirectX::XMStoreFloat4x4(&frameMatrices[1], ctx.camera->mViewMatrix);
	const auto frameCbGpuVA = UploadManager::UploadTransientConstants(frameMatrices, sizeof(frameMatrices));
	if (!frameCbGpuVA) return;
	GltfPaletteIndexedFrameBuffers* gpuBuffers = nullptr;
	if (!UploadGltfPaletteIndexedBuffers(state, ctx.cmd, instanceData, paletteRows, gpuBuffers) || !gpuBuffers) {
		return;
	}
	unsigned int instancedDraws = 0;
	unsigned int instancedInstanceItems = 0;
	for (const GltfPaletteIndexedDrawRun& run : drawRuns) {
		if (DrawGltfPaletteIndexedInstancedRun(state, ctx, *gpuBuffers, frameCbGpuVA, run)) {
			++instancedDraws;
			instancedInstanceItems += run.instanceCount;
			for (size_t instanceIndex : run.instanceIndices) {
				if (instanceIndex < skipMasks.size() && run.itemIndex < skipMasks[instanceIndex].size()) {
					skipMasks[instanceIndex][run.itemIndex] = 1;
				}
			}
		}
	}
	MaybeLogGltfPaletteIndexedInstancing(
		instances.empty() ? 0 : instances.front().desc.asset.id,
		visibleInstances,
		static_cast<unsigned int>(palettePoses.size()),
		static_cast<unsigned int>(paletteRows.size()),
		instancedDraws,
		instancedInstanceItems,
		fallbackAlpha,
		fallbackMorph,
		fallbackSingleton,
		static_cast<UINT64>(instanceData.size() * sizeof(GltfPaletteIndexedInstanceData)),
		static_cast<UINT64>(paletteRows.size() * sizeof(DirectX::XMFLOAT4)));
}

static bool DrawGltfSkinnedInstancedRun(
	GltfPreviewRendererState& state,
	const RenderFrameContext& ctx,
	const std::vector<GltfPreviewDrawInstance>& instances,
	const std::vector<size_t>& instanceIndices,
	size_t itemIndex,
	int clipIndex,
	float sampleTime,
	size_t groupCbIndex) {
	if (!state.mesh || !ctx.cmd || !ctx.projection || !ctx.camera || instanceIndices.size() < 2 ||
		itemIndex >= state.mesh->mRenderItems.size() ||
		instanceIndices.size() > static_cast<size_t>(kGltfSkinnedInstancedMaxInstances)) {
		return false;
	}
	const SkinedMeshRenderItem& item = state.mesh->mRenderItems[itemIndex];
	if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
		return false;
	}
	SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
	if (!IsGltfSkinnedInstancingEligibleItem(state, item, sub)) {
		return false;
	}
	state.EnsureInstancedConstantBuffers(groupCbIndex + 1);
	Mat4UniformBufferData* matrixCb = state.instancedMatrixCbs[groupCbIndex];
	Mat4UniformBufferData* boneCb = state.instancedBoneCbs[groupCbIndex];
	if (!matrixCb || !boneCb) {
		return false;
	}
	Material* material = ResolvePreviewInstancedMaterialForItem(state, item);
	if (!material) {
		return false;
	}
	DirectX::XMFLOAT4X4 projection;
	DirectX::XMFLOAT4X4 view;
	DirectX::XMStoreFloat4x4(&projection, *ctx.projection);
	DirectX::XMStoreFloat4x4(&view, ctx.camera->mViewMatrix);
	matrixCb->SetMat4(0, &projection);
	matrixCb->SetMat4(1, &view);
	for (size_t i = 0; i < instanceIndices.size(); ++i) {
		const GltfPreviewDrawInstance& instance = instances[instanceIndices[i]];
		DirectX::XMFLOAT4X4 model;
		DirectX::XMFLOAT4X4 inverseTranspose;
		if (!TryBuildGltfInstancedModelMatrix(state, item, instance, model, inverseTranspose)) {
			return false;
		}
		const int matrixBase = 2 + static_cast<int>(i) * 2;
		matrixCb->SetMat4(matrixBase, &model);
		matrixCb->SetMat4(matrixBase + 1, &inverseTranspose);
	}
	CgltfRuntimeAnimationPaletteResult animatedPaletteStorage;
	const std::vector<DirectX::XMFLOAT4X4>* activePalette = ResolveGltfInstancedPalette(
		state,
		item.mSkinIndex,
		clipIndex,
		sampleTime,
		animatedPaletteStorage);
	PrepareGltfInstancedBonePalette(boneCb, activePalette);
	const auto matrixGpuVA = UploadManager::UploadTransientConstants(matrixCb->mData, matrixCb->mByteSize);
	const auto boneGpuVA = UploadManager::UploadTransientConstants(boneCb->mData, boneCb->mByteSize);
	if (matrixGpuVA == 0 || boneGpuVA == 0) {
		return false;
	}
	material->SetCameraWorldPosition(ctx.cameraPosition.x, ctx.cameraPosition.y, ctx.cameraPosition.z);
	ApplyShadowInputsToPreviewMaterial(material, ctx);
	if (!material->Active(ctx.cmd, static_cast<int>(sizeof(SkinedMeshVertexData)),
		ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache, ctx.indirectFormat)) return false;
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, matrixGpuVA);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, boneGpuVA);
	}
	else {
		ctx.cmd->SetGraphicsRootConstantBufferView(0, matrixGpuVA);
		ctx.cmd->SetGraphicsRootConstantBufferView(1, boneGpuVA);
	}
	sub->RenderInstanced(ctx.cmd, static_cast<UINT>(instanceIndices.size()));
	return true;
}

static void DrawGltfSkinnedInstancedCandidates(
	GltfPreviewRendererState& state,
	const RenderFrameContext& ctx,
	const std::vector<GltfPreviewDrawInstance>& instances,
	std::vector<std::vector<unsigned char>>& skipMasks) {
	if (!CanUseGltfSkinnedInstancedDraw() || !state.mesh || instances.size() < 2) {
		return;
	}
	const float sAnimationPoseCacheFps = GetGltfAnimationPoseCacheFps();
	const bool useQuantizedAnimationPose = sAnimationPoseCacheFps > 0.0001f;
	const std::vector<size_t> drawOrder = BuildPreviewDrawOrder(state, ctx.cameraPosition);
	size_t groupCbIndex = 0;
	unsigned int instancedDraws = 0;
	unsigned int instancedInstanceItems = 0;
	for (size_t itemIndex : drawOrder) {
		if (itemIndex >= state.mesh->mRenderItems.size()) {
			continue;
		}
		const SkinedMeshRenderItem& item = state.mesh->mRenderItems[itemIndex];
		if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
			continue;
		}
		SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
		if (!IsGltfSkinnedInstancingEligibleItem(state, item, sub)) {
			continue;
		}
		std::vector<size_t> run;
		int runTick = 0;
		int runClipIndex = 0;
		float runSampleTime = 0.0f;
		auto flushRun = [&]() {
			const bool alphaBlend = GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Blend);
			const int minInstancedCount = GetGltfSkinnedInstancedMinCount(alphaBlend);
			if (run.size() < static_cast<size_t>(minInstancedCount)) {
				run.clear();
				return;
			}
			size_t begin = 0;
			while (begin < run.size()) {
				const size_t remaining = run.size() - begin;
				const size_t chunkCount = (std::min)(remaining, static_cast<size_t>(kGltfSkinnedInstancedMaxInstances));
				std::vector<size_t> chunk(run.begin() + begin, run.begin() + begin + chunkCount);
				if (DrawGltfSkinnedInstancedRun(state, ctx, instances, chunk, itemIndex, runClipIndex, runSampleTime, groupCbIndex++)) {
					++instancedDraws;
					instancedInstanceItems += static_cast<unsigned int>(chunk.size());
					for (size_t instanceIndex : chunk) {
						if (instanceIndex < skipMasks.size() && itemIndex < skipMasks[instanceIndex].size()) {
							skipMasks[instanceIndex][itemIndex] = 1;
						}
					}
				}
				begin += chunkCount;
			}
			run.clear();
		};
		for (size_t instanceIndex = 0; instanceIndex < instances.size(); ++instanceIndex) {
			const GltfPreviewDrawInstance& instance = instances[instanceIndex];
			if (!instance.runtime || !instance.desc.visible || !instance.runtime->visible) {
				continue;
			}
			if (GltfInstanceBlocksSharedPalette(instance)) {
				continue;
			}
			const int clipIndex = GetGltfDrawInstanceClipIndex(state, instance);
			const int sampleTick = GetGltfDrawInstanceEffectiveSampleTick(
				state,
				instance,
				useQuantizedAnimationPose ? sAnimationPoseCacheFps : 0.0f,
				ctx.deltaTime,
				clipIndex);
			const float sampleTime = useQuantizedAnimationPose
				? AnimationSampleTimeFromTick(sampleTick, sAnimationPoseCacheFps, GetGltfDrawInstanceEffectiveSampleTime(state, instance, ctx.deltaTime, clipIndex))
				: GetGltfDrawInstanceEffectiveSampleTime(state, instance, ctx.deltaTime, clipIndex);
			if (!run.empty() && (sampleTick != runTick || clipIndex != runClipIndex)) {
				flushRun();
			}
			if (run.empty()) {
				runTick = sampleTick;
				runClipIndex = clipIndex;
				runSampleTime = sampleTime;
			}
			run.push_back(instanceIndex);
		}
		flushRun();
	}
	if (instancedDraws > 0 && IsGltfBatchAuditEnabled()) {
		static LARGE_INTEGER sFrequency = {};
		static LARGE_INTEGER sLastLog = {};
		if (sFrequency.QuadPart == 0) {
			QueryPerformanceFrequency(&sFrequency);
		}
		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		const double elapsedSeconds = (sLastLog.QuadPart == 0 || sFrequency.QuadPart == 0)
			? 999.0
			: static_cast<double>(now.QuadPart - sLastLog.QuadPart) / static_cast<double>(sFrequency.QuadPart);
		if (elapsedSeconds >= 1.0) {
			sLastLog = now;
			const uint32_t assetId = instances.empty() ? 0 : instances.front().desc.asset.id;
			printf("[GltfInstancing] asset=%u skinnedDraws=%u instanceItems=%u maxPerDraw=%d fallback(alpha/morph/singleton)=1\n",
				assetId,
				instancedDraws,
				instancedInstanceItems,
				kGltfSkinnedInstancedMaxInstances);
		}
	}
}

void GltfPreviewRenderer::Draw(const RenderFrameContext& ctx, TransparentDrawQueue* transparentQueue) {
	if (!mState) {
		return;
	}
	GltfRenderInstanceDesc defaultInstance = {};
	DirectX::XMStoreFloat4x4(&defaultInstance.worldTransform, DirectX::XMMatrixIdentity());
	defaultInstance.visible = true;
	Draw(ctx, defaultInstance, mState->defaultRuntime, transparentQueue);
}

void GltfPreviewRenderer::Draw(const RenderFrameContext& ctx, const GltfRenderInstanceDesc& instanceDesc, GltfRenderInstanceRuntime& runtime,
	TransparentDrawQueue* transparentQueue) {
	DrawBatch(ctx, { GltfPreviewDrawInstance{ instanceDesc, &runtime } }, transparentQueue);
}

static bool CanOmitRetainedIvgLegacyRecording(const GltfPreviewRendererState& state,const GltfIvgPlacement& c,
	const GltfRenderInstanceDesc& desc) {
	static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_IVG_COMPARE_SKIP_PREDICATED_LEGACY",false);
	// On a retained hit the EXACT unchanged GPU buffer already completed with
	// non-legacy / no-overflow words, and no command writes it this recording.
	// Do NOT infer this from a fresh cut or from a successful indirect enqueue.
	if (!enabled||!c.frame.reusedCommands||c.frame.viewLists!=4||state.bakedSceneTake||state.authoredMorphCorrections||
		desc.animationPlayback.valid||desc.authoredSkinPalettes||desc.authoredMorphWeights||desc.ik.enabled||
		desc.ragdoll.enabled||desc.cloth.enabled||desc.rootMotion.removeFromPose||
		!GltfObjectConstantSnapshot::IsValidTint(desc.tintLinear.x,desc.tintLinear.y,desc.tintLinear.z)) return false;
	return std::all_of(state.materials.begin(),state.materials.end(),[](const Material* m) {
		return m&&m->mbIvgOpaqueEarlyDepth&&m->mbEnableDepthTest&&m->mbEnableWriteDepth&&!m->mbEnableAlphaBlend;
	});
}

static bool PrepareIvgLegacyColorPacket(const GltfPreviewRendererState& state,GltfIvgCandidate& c,
	const std::vector<size_t>& order) {
	if (c.legacyColor.Count()) return true;
	if (c.legacyColorAttempted) return false;
	c.legacyColorAttempted=true;
	const auto& items=state.mesh->mRenderItems;
	if (order.size()!=items.size()||order.size()>(std::numeric_limits<UINT>::max)()) return false;
	std::vector<IsekaiRigidLegacyDrawPacket::Entry> entries;
	std::vector<GltfIvgCandidate::LegacyColorRun> runs;
	std::vector<bool> seen(order.size(),false);
	entries.reserve(order.size());
	for (const auto index:order) {
		if (index>=items.size()||seen[index]) return false;
		seen[index]=true;
		const auto& item=items[index];
		auto* material=ResolvePreviewMaterialForItem(state,item);
		IsekaiRigidLegacyDrawPacket::Entry entry;
		if (!material||!material->mbIvgOpaqueEarlyDepth||!material->mbEnableDepthTest||
			!material->mbEnableWriteDepth||material->mbEnableAlphaBlend||
			material->mD3D12_PRIMITIVE_TOPOLOGY!=D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST||
			!ReadIvgLegacyIndexedEntry(state,item,entry)||entry.vertex.StrideInBytes!=sizeof(SkinedMeshVertexData)) return false;
		if (runs.empty()||runs.back().material!=material) {
			runs.push_back({material,static_cast<UINT>(entries.size()),0});
		}
		++runs.back().count;
		entries.push_back(entry);
	}
	c.legacyColorBindings.resize(runs.size());
	if (!c.legacyColor.Initialize(GetDirect3DDevice(),entries)) return false;
	c.legacyColorRuns=std::move(runs);
	std::printf("[IVG] legacyColorPacket materialRuns=%zu indexedItems=%u preservesForwardOrder=1\n",
		c.legacyColorRuns.size(),c.legacyColor.Count());
	return true;
}

static unsigned DrawIvgLegacyColorPacket(GltfPreviewRendererState& state,GltfIvgCandidate& c,
	const RenderFrameContext& ctx,const GltfPreviewDrawInstance& instance,const std::vector<size_t>& order,
	GltfForwardCpuSample* cpuSample) {
	const auto& desc=instance.desc;
	static const bool nodeWorld=GetEnvironmentFlag(L"DX12_PREVIEW_USE_NODE_WORLD",false);
	static const float modelScale=GetEnvironmentFloat(L"DX12_PREVIEW_MODEL_SCALE",1.f);
	if (!c.batchLegacyColor||!c.earlyCull||kGltfAllowEnvProbes||nodeWorld||modelScale!=1.f||
		!DebugSetting_GltfMaterialBindCache()||!ctx.cmd||!ctx.camera||!ctx.projection||!c.placements[0].colorObject||
		state.bakedSceneTake||state.authoredMorphCorrections||!state.mesh->mGltfAnimations.empty()||
		!state.mesh->mGltfSkins.empty()||desc.animationPlayback.valid||desc.authoredSkinPalettes||
		desc.authoredMorphWeights||desc.ik.enabled||desc.ragdoll.enabled||desc.cloth.enabled||
		desc.rootMotion.removeFromPose||IsFixtureDxrInstance(ctx,desc)||!IsFiniteMatrix(desc.worldTransform)||
		!GltfObjectConstantSnapshot::IsValidTint(desc.tintLinear.x,desc.tintLinear.y,desc.tintLinear.z)||
		!PrepareIvgLegacyColorPacket(state,c,order)) return 0;
	const auto bones=state.EnsureRigidIdentityBones(IdentityMatrix4x4());
	if (!bones) return 0;
	RenderCommandStateCache localCache;
	auto& cache=ctx.commandStateCache?*ctx.commandStateCache:localCache;
	// Let the original material binder validate the PSO/heap/CBV/table for
	// every run before the first draw. Capture only current-recording bindings;
	// the immutable command buffer itself carries no frame-owned addresses.
	for (size_t i=0;i<c.legacyColorRuns.size();++i) {
		auto* material=c.legacyColorRuns[i].material;
		material->SetCameraWorldPosition(ctx.cameraPosition.x,ctx.cameraPosition.y,ctx.cameraPosition.z);
		ApplyShadowInputsToPreviewMaterial(material,ctx);
		if (!material->Active(ctx.cmd,sizeof(SkinedMeshVertexData),ctx.colorFormat,ctx.depthFormat,&cache,ctx.indirectFormat)||
			!cache.pipelineState||!cache.rootSignature||!cache.descriptorHeap||!cache.rootCbv[3]||!cache.rootTable[4].ptr) {
			cache.Reset();
			return 0; // No draw recorded; the whole original list is still safe.
		}
		c.legacyColorBindings[i]={cache.pipelineState,cache.rootSignature,cache.descriptorHeap,cache.rootCbv[3],cache.rootTable[4]};
	}
	const auto submitBegin=cpuSample?GltfForwardCpuSample::Clock::now():GltfForwardCpuSample::Clock::time_point{};
	unsigned submitted=0;
	for (size_t i=0;i<c.legacyColorRuns.size();++i) {
		const auto& run=c.legacyColorRuns[i];
		const auto& binding=c.legacyColorBindings[i];
		cache.SetPrimitiveTopology(ctx.cmd,D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		cache.SetPipelineState(ctx.cmd,binding.pipeline);
		cache.SetRootSignature(ctx.cmd,binding.root);
		cache.SetDescriptorHeap(ctx.cmd,binding.heap);
		cache.SetRootConstantBufferView(ctx.cmd,3,binding.materialConstant);
		cache.SetRootDescriptorTable(ctx.cmd,4,binding.textures);
		cache.SetRootConstantBufferView(ctx.cmd,0,c.placements[0].colorObject);
		cache.SetRootConstantBufferView(ctx.cmd,1,bones);
		const Ivg::LegacyGeometryScope fallback(ctx.cmd,c.placements[0].frame);
		if (c.legacyColor.Execute(ctx.cmd,run.first,run.count)) ++submitted;
	}
	cache.Reset();
	// Published ranges are structurally valid. Never replay a partially recorded
	// list from the start, even if an internal packet invariant is broken.
	if (submitted!=c.legacyColorRuns.size())
		std::printf("[IVG] legacyColorPacket incomplete submitted=%u expected=%zu\n",submitted,c.legacyColorRuns.size());
	if (cpuSample) {
		cpuSample->fallbackSubmissions+=submitted;
		cpuSample->identityPaletteReuses+=submitted;
		cpuSample->submit+=GltfForwardCpuSample::Clock::now()-submitBegin;
	}
	return submitted;
}

void GltfPreviewRenderer::DrawBatch(const RenderFrameContext& ctx, const std::vector<GltfPreviewDrawInstance>& instances,
	TransparentDrawQueue* transparentQueue, GltfForwardCpuSample* cpuSample, bool reuseRigidAssetState,
	const MainViewVisibility* visibility, size_t* mainClustersOmitted) {
	if (!IsReady() || !mState || instances.empty()) {
		return;
	}
	const auto serial = FrameResources::GetStats().totalBegins;
	if (transparentQueue && transparentQueue->GetFrameSerial() != serial) return;
	auto* c=mState->ivg.get();
	const auto findPlacement=[&](const GltfPreviewDrawInstance& item) -> GltfIvgPlacement* {
		if (!c||!item.runtime||!item.runtime->visible) return nullptr;
		auto* p=FindIvgPlacement(*c,item);
		return p&&MatchesIvgForwardColor(*p,ctx,item.desc,c->earlyCull)?p:nullptr;
	};
	if (c&&c->placementLanes>1&&instances.size()==2&&std::any_of(instances.begin(),instances.end(),findPlacement)) {
		// The predicate belongs only to its placement. Preserve order and the
		// same-source ordinary draw for a sibling with no admitted cut.
		std::vector<GltfPreviewDrawInstance> one(1);
		for (const auto& item:instances) {
			one[0]=item;
			DrawBatch(ctx,one,transparentQueue,cpuSample,reuseRigidAssetState,visibility,mainClustersOmitted);
		}
		return;
	}
	const auto sampleTime=[&]() { return cpuSample ? GltfForwardCpuSample::Clock::now() : GltfForwardCpuSample::Clock::time_point{}; };
	const auto prepareBegin=sampleTime();
	if (!BindForwardRenderTargets(ctx)) return;
	const Ivg::GeometryGpuDrawFrame* virtualDraw=nullptr;
	if (auto* p=instances.size()==1?findPlacement(instances[0]):nullptr) {
		const bool sample=p->statisticsViewsBound&&c->draw.BeginViewWork(ctx.cmd,p->frame,0);
		const bool drawn=c->raster.DrawPbr(ctx.cmd,c->draw,p->frame,p->colorObject,mState->materials.data(),static_cast<std::uint32_t>(mState->materials.size()));
		if (sample) c->draw.EndViewWork(ctx.cmd,0,drawn,p->frame.placementLane);
		if (drawn) {
			virtualDraw=&p->frame;
			auto& use=p->drawUses[p->frame.recording%p->drawUses.size()].draw;
			use.opaque=true;
			if (ctx.commandStateCache) ctx.commandStateCache->Reset();
			const auto& instance=instances[0];
			if (CanOmitRetainedIvgLegacyRecording(*mState,*p,instance.desc)&&IsRigidAsset()) {
				AuditGltfDrawBatch(*mState,instances,ctx.deltaTime);
				if (instance.desc.overrideAnimationTime)
					instance.runtime->animationTime=instance.desc.animationTime;
				if (ShouldAdvanceGltfRuntimeAnimation(instance.desc.overrideAnimationTime||instance.runtime->overrideAnimationTime))
					instance.runtime->animationTime+=ctx.deltaTime;
				if (cpuSample) {
					++cpuSample->batches;
					++cpuSample->instances;
					cpuSample->itemCandidates+=mState->mesh->mRenderItems.size();
					cpuSample->prepare+=sampleTime()-prepareBegin;
				}
				use.legacyRecordingSkipped|=1u;
				return;
			}
		}
	}
	auto& rigidOpaquePlan=mState->rigidOpaqueForwardPlan;
	if (reuseRigidAssetState && UseCachedPreviewDrawOrder() && !rigidOpaquePlan.Prepared()) {
		const auto& items=mState->mesh->mRenderItems;
		rigidOpaquePlan.Prepare(IsRigidAsset(),items.size(),SortPreviewOpaqueByKey(),
			[&](size_t i) { return IsPreviewBlendRenderItem(*mState,items[i]); },
			[&](size_t i) { const auto& item=items[i]; return GltfForward::ItemKey{item.mMaterialIndex,item.mSkinIndex,item.mSubMeshIndex}; });
	}
	const bool rigidOpaque=reuseRigidAssetState && rigidOpaquePlan.Eligible();
	if (cpuSample) {
		++cpuSample->batches;
		cpuSample->instances+=instances.size();
		cpuSample->itemCandidates+=instances.size()*mState->mesh->mRenderItems.size();
		if (rigidOpaque) ++cpuSample->rigidOpaqueBatches;
	}
	AuditGltfDrawBatch(*mState, instances, ctx.deltaTime);
	if (virtualDraw&&rigidOpaque&&mState->ivg->batchLegacyColor) {
		auto& c=*mState->ivg;
		const auto fallbackBegin=sampleTime();
		const auto& instance=instances[0];
		const auto runs=DrawIvgLegacyColorPacket(*mState,c,ctx,instance,rigidOpaquePlan.Order(),cpuSample);
		if (runs) {
			if (instance.desc.overrideAnimationTime)
				instance.runtime->animationTime=instance.desc.animationTime;
			if (ShouldAdvanceGltfRuntimeAnimation(instance.desc.overrideAnimationTime||instance.runtime->overrideAnimationTime))
				instance.runtime->animationTime+=ctx.deltaTime;
			auto& primary=c.placements[0];
			primary.drawUses[primary.frame.recording%primary.drawUses.size()].draw.batchedLegacyColorRuns=runs;
			if (cpuSample) {
				cpuSample->prepare+=fallbackBegin-prepareBegin;
				cpuSample->fallback+=sampleTime()-fallbackBegin;
			}
			return;
		}
	}
	static const bool sSortBatchBySampleTick = GetEnvironmentFlag(L"DX12_GLTF_BATCH_SORT_BY_SAMPLE_TICK", true);
	const float sAnimationPoseCacheFps = GetGltfAnimationPoseCacheFps();
	std::vector<GltfPreviewDrawInstance> drawInstances;
	const std::vector<GltfPreviewDrawInstance>* orderedInstances = &instances;
	if (sSortBatchBySampleTick && instances.size() > 1) {
		struct SortKey {
			int clip;
			int tick;
			uint64_t instanceKey;
			size_t inputIndex;
		};
		std::vector<SortKey> keys;
		keys.reserve(instances.size());
		for (size_t i = 0; i < instances.size(); ++i) {
			const auto& instance = instances[i];
			const int clip = GetGltfDrawInstanceClipIndex(*mState, instance);
			const int tick = GetGltfDrawInstanceEffectiveSampleTick(*mState, instance, sAnimationPoseCacheFps, ctx.deltaTime, clip);
			keys.push_back({ clip, tick, instance.desc.instanceKey, i });
		}
		// Resolve animation keys once per instance and move only small keys
		// during the sort. The original ordinal preserves stable equal-key order.
		const auto less = [](const SortKey& lhs, const SortKey& rhs) {
			if (lhs.clip != rhs.clip) {
				return lhs.clip < rhs.clip;
			}
			if (lhs.tick != rhs.tick) {
				return lhs.tick < rhs.tick;
			}
			if (lhs.instanceKey != rhs.instanceKey) {
				return lhs.instanceKey < rhs.instanceKey;
			}
			return lhs.inputIndex < rhs.inputIndex;
		};
		if (!std::is_sorted(keys.begin(), keys.end(), less)) {
			std::sort(keys.begin(), keys.end(), less);
			drawInstances.reserve(keys.size());
			for (const auto& key : keys) {
				drawInstances.push_back(instances[key.inputIndex]);
			}
			orderedInstances = &drawInstances;
		}
	}
	std::vector<std::vector<unsigned char>> skipMasks;
	const bool roomDxrReceiverBatch = ctx.fixtureDxrTlas && IsRigidAsset() && std::any_of(orderedInstances->begin(),
		orderedInstances->end(), [&](const auto& instance) { return IsFixtureDxrInstance(ctx, instance.desc); });
	if (!virtualDraw && mState->mesh && !mState->bakedSceneTake && !orderedInstances->empty() && !roomDxrReceiverBatch &&
		std::none_of(orderedInstances->begin(), orderedInstances->end(),
			[](const auto& instance) { return RigidSurfaceCut::Active(instance.desc.surfaceCuts); }) &&
		(!rigidOpaque || mState->paletteInstancedFallbackMaterial || mState->instancedFallbackMaterial)) {
		skipMasks.assign(orderedInstances->size(), std::vector<unsigned char>(mState->mesh->mRenderItems.size(), 0));
		if (mState->paletteInstancedFallbackMaterial && CanUseGltfPaletteIndexedInstancing()) {
			DrawGltfPaletteIndexedInstancedCandidates(*mState, ctx, *orderedInstances, skipMasks);
		}
		else if (mState->instancedFallbackMaterial) {
			DrawGltfSkinnedInstancedCandidates(*mState, ctx, *orderedInstances, skipMasks);
		}
	}
	const auto fallbackBegin=sampleTime();
	if (cpuSample) cpuSample->prepare+=fallbackBegin-prepareBegin;
	const auto& itemBounds = mState->rigidDrawItemBounds;
	const bool cullOpaqueClusters = visibility && visibility->valid && !virtualDraw && !mState->bakedSceneTake &&
		!itemBounds.empty() && (rigidOpaque || std::none_of(mState->mesh->mRenderItems.begin(), mState->mesh->mRenderItems.end(),
			[&](const auto& item) { return IsPreviewBlendRenderItem(*mState, item); }));
	std::vector<unsigned char> clusterMask;
	for (size_t instanceIndex = 0; instanceIndex < orderedInstances->size(); ++instanceIndex) {
		const GltfPreviewDrawInstance& instance = (*orderedInstances)[instanceIndex];
		if (!instance.runtime) {
			continue;
		}
		const std::vector<unsigned char>* skipMask = instanceIndex < skipMasks.size() ? &skipMasks[instanceIndex] : nullptr;
		if (skipMask && !rigidOpaque) {
			for (size_t itemIndex = 0; itemIndex < mState->mesh->mRenderItems.size(); ++itemIndex) {
				if (IsPreviewBlendRenderItem(*mState, mState->mesh->mRenderItems[itemIndex])) skipMasks[instanceIndex][itemIndex] = 1;
			}
		}
		if (cullOpaqueClusters && instance.mainStaticVisibility) {
			clusterMask.clear();
			for (size_t itemIndex = 0; itemIndex < itemBounds.size(); ++itemIndex) {
				if (skipMask && (*skipMask)[itemIndex]) continue;
				const auto& lo = itemBounds[itemIndex].min;
				const auto& hi = itemBounds[itemIndex].max;
				MainViewDrawBounds box;
				if (!box.Include({(lo.x+hi.x)*.5f, (lo.y+hi.y)*.5f, (lo.z+hi.z)*.5f},
					{(hi.x-lo.x)*.5f, (hi.y-lo.y)*.5f, (hi.z-lo.z)*.5f}, instance.desc.worldTransform) ||
					!visibility->Rejects(box)) continue;
				if (clusterMask.empty()) {
					if (skipMask) clusterMask = *skipMask;
					else clusterMask.assign(itemBounds.size(), 0);
				}
				clusterMask[itemIndex] = 1;
				if (mainClustersOmitted) ++*mainClustersOmitted;
			}
			if (!clusterMask.empty()) skipMask = &clusterMask;
		}
		DrawInternal(ctx, instance.desc, *instance.runtime, skipMask, cpuSample,
			rigidOpaque ? &rigidOpaquePlan.Order() : nullptr,virtualDraw);
	}
	const auto deferredBegin=sampleTime();
	if (cpuSample) cpuSample->fallback+=deferredBegin-fallbackBegin;
	if (rigidOpaque || !ctx.camera || !mState->mesh) return;
	std::vector<unsigned char> alphaMask(mState->mesh->mRenderItems.size(), 1);
	bool hasBlend = false;
	for (size_t itemIndex = 0; itemIndex < mState->mesh->mRenderItems.size(); ++itemIndex) {
		if (IsPreviewBlendRenderItem(*mState, mState->mesh->mRenderItems[itemIndex])) { alphaMask[itemIndex] = 0; hasBlend = true; }
	}
	if (!hasBlend) {
		if (cpuSample) cpuSample->deferred+=sampleTime()-deferredBegin;
		return;
	}
	TransparentDrawQueue localQueue;
	if (!transparentQueue) localQueue.BeginFrame(serial);
	TransparentDrawQueue& queue = transparentQueue ? *transparentQueue : localQueue;
	GltfPreviewModelBounds bounds = {};
	GetModelBounds(bounds);
	const DirectX::XMVECTOR center = bounds.valid ? DirectX::XMVectorSet(
		(bounds.min.x + bounds.max.x) * .5f, (bounds.min.y + bounds.max.y) * .5f, (bounds.min.z + bounds.max.z) * .5f, 1.0f) : DirectX::XMVectorSet(0, 0, 0, 1);
	// Preserve the consumer's per-instance/item ordering; defer its BLEND items
	// until after opaque indirect-AO. This is not triangle-level sorting.
	for (const GltfPreviewDrawInstance& instance : instances) {
		if (!instance.runtime || !instance.desc.visible || !instance.runtime->visible) continue;
		const float depth = DirectX::XMVectorGetZ(DirectX::XMVector3TransformCoord(center,
			DirectX::XMLoadFloat4x4(&instance.desc.worldTransform) * ctx.camera->mViewMatrix));
		const GltfRenderInstanceDesc desc = instance.desc;
		GltfRenderInstanceRuntime* runtime = instance.runtime;
		const auto identity = desc.instanceKey ? desc.instanceKey : static_cast<uint64_t>(reinterpret_cast<uintptr_t>(runtime));
		queue.Enqueue(depth, TransparentPacketSource::Gltf, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(this)), identity, 0,
			[this, desc, runtime, alphaMask, serial](const RenderFrameContext& sharedContext) {
				if (FrameResources::GetStats().totalBegins != serial || !IsReady() || !runtime || !runtime->visible) return false;
				RenderFrameContext alphaContext = sharedContext;
				alphaContext.indirectResource = nullptr; alphaContext.indirectRtv = {}; alphaContext.indirectFormat = DXGI_FORMAT_UNKNOWN;
				// Opaque DrawInternal has already advanced this runtime once, even
				// when all opaque items were masked. Never advance again for BLEND.
				alphaContext.deltaTime = 0.0f;
				if (!BindForwardRenderTargets(alphaContext)) return false;
				if (alphaContext.commandStateCache) alphaContext.commandStateCache->Reset();
				DrawInternal(alphaContext, desc, *runtime, &alphaMask);
				return true;
			}, "gltf_asset_" + std::to_string(desc.asset.id));
	}
	if (!transparentQueue) queue.Execute(ctx);
	if (cpuSample) cpuSample->deferred+=sampleTime()-deferredBegin;
}

static const std::vector<float>* FindSubmittedMorphWeights(const GltfPreviewRendererState& state,
	const GltfRenderInstanceDesc& desc, const SkinedMeshRenderItem& item) {
	const auto node = static_cast<size_t>(item.mNodeIndex);
	if (node >= state.authoredMorphDefaults.size() || state.authoredMorphDefaults[node].empty()) return nullptr;
	const auto& fallback = state.authoredMorphDefaults[node];
	if (!desc.authoredMorphWeights || node >= desc.authoredMorphWeights->size()) return &fallback;
	const auto& weights = (*desc.authoredMorphWeights)[node];
	return weights.size() == fallback.size() ? &weights : &fallback;
}

enum class SubmittedMorphDraw { UseOutput, UpdatedOutput, UseImmutableBase };

static SubmittedMorphDraw ApplySubmittedMorph(const GltfPreviewRendererState& state, const GltfRenderInstanceDesc& desc,
	const SkinedMeshRenderItem& item, SkinedMeshSubMesh& sub, ID3D12GraphicsCommandList* cmd, bool shadow) {
	const auto* weights = FindSubmittedMorphWeights(state,desc,item);
	const bool ready = sub.ApplyMorphWeightsGpu(cmd,weights);
	static const bool trace = GetEnvironmentFlag(L"DX12_COMBAT_SOCKET_LOG", false);
	static bool loggedFailure = false;
	if (!ready && !loggedFailure) {
		printf("[AuthoredGlbMorph] Ordered dispatch unavailable for %s; drawing immutable base, not a valid corrective witness.\n",
			sub.mDebugName.c_str());
		loggedFailure = true;
	}
	if (trace && weights && item.mSubMeshIndex == state.authoredMorphTracePrimitive) {
		const float peak = weights->empty() ? 0.f : *std::max_element(weights->begin(),weights->end());
		printf("[AuthoredGlbMorph] layer=%s record=%llu owner=%llu node=%d weights=%zu peak=%.6f gpuReady=%d dispatch=%d\n",
			shadow ? "shadow" : "color", static_cast<unsigned long long>(GetD3D12CommandRecordingSerial()),
			static_cast<unsigned long long>(desc.instanceKey),item.mNodeIndex,weights->size(),peak,
			ready ? 1 : 0,ready && sub.DidLastGpuMorphDispatch() ? 1 : 0);
	}
	if (!ready) return SubmittedMorphDraw::UseImmutableBase;
	return sub.DidLastGpuMorphDispatch() ? SubmittedMorphDraw::UpdatedOutput : SubmittedMorphDraw::UseOutput;
}

size_t GltfPreviewRenderer::DrawShadow(const ShadowRenderContext& ctx, const std::vector<GltfPreviewDrawInstance>& instances) {
	// An isolated, authored stage never contributes to the live battle's shadow map.
	if (!mState || !mState->IsReady() || mState->bakedSceneTake || instances.empty() || !ctx.cmd || ctx.shadowFrameConstants == 0) {
		return 0;
	}
	GltfPreviewRendererState& state = *mState;
	if (!EnsureGltfShadowPipelineState(state, ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
		return 0;
	}
	auto* c=state.ivg.get();
	const auto findPlacement=[&](const GltfPreviewDrawInstance& item) -> GltfIvgPlacement* {
		if (!c||!item.runtime||!item.runtime->visible) return nullptr;
		auto* p=FindIvgPlacement(*c,item);
		return p&&(!c->earlyCull||MatchesIvgSunView(*p,ctx))&&ctx.depthFormat==p->pass.shadowFormat&&
			ctx.depthBias==p->pass.depthBias&&ctx.slopeScaledDepthBias==p->pass.slopeBias?p:nullptr;
	};
	if (c&&c->placementLanes>1&&instances.size()==2&&std::any_of(instances.begin(),instances.end(),findPlacement)) {
		std::vector<GltfPreviewDrawInstance> one(1);
		size_t draws=0;
		for (const auto& item:instances) {
			one[0]=item;
			draws+=DrawShadow(ctx,one);
		}
		return draws;
	}
	Ivg::GeometryGpuDrawFrame virtualDraw;
	if (auto* p=instances.size()==1?findPlacement(instances[0]):nullptr) {
		const auto view=ctx.cascadeIndex+1;
		const bool sample=p->statisticsViewsBound&&MatchesIvgSunView(*p,ctx)&&c->draw.BeginViewWork(ctx.cmd,p->frame,view);
		const bool drawn=c->raster.DrawShadow(ctx.cmd,c->draw,p->frame,ctx.shadowFrameConstants,p->shadowObject,static_cast<std::uint32_t>(state.materials.size()),ctx.cascadeIndex);
		if (sample) c->draw.EndViewWork(ctx.cmd,view,drawn,p->frame.placementLane);
		if (drawn) {
			virtualDraw=p->frame;
			auto& use=p->drawUses[p->frame.recording%p->drawUses.size()].draw;
			if (ctx.cascadeIndex<32) use.cascades|=1u<<ctx.cascadeIndex;
			if (c->shadowReplay&&ctx.cascadeIndex<3) {
				auto& replayUse=c->shadowReplay->uses[p->frame.recording%c->shadowReplay->uses.size()];
				if (replayUse.recording==p->frame.recording) {
					replayUse.liveLight[ctx.cascadeIndex]=ctx.shadowFrameConstants;
					replayUse.liveDsv[ctx.cascadeIndex]=ctx.depthDsv.ptr;
				}
			}
			if (ctx.commandStateCache) ctx.commandStateCache->Reset();
			if (ctx.cascadeIndex<3&&CanOmitRetainedIvgLegacyRecording(state,*p,instances[0].desc)&&IsRigidAsset()) {
				if (instances[0].desc.overrideAnimationTime)
					instances[0].runtime->animationTime=instances[0].desc.animationTime;
				use.legacyRecordingSkipped|=2u<<ctx.cascadeIndex;
				return 0; // No legacy indexed draw was recorded. IVG work is in its own native receipt.
			}
		}
	}

	const auto bindShadowPipeline = [&]() {
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootSignature(ctx.cmd, state.shadowRootSignature);
			ctx.commandStateCache->SetPipelineState(ctx.cmd, state.shadowPipelineState);
			ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, ctx.shadowFrameConstants);
		}
		else {
			ctx.cmd->SetGraphicsRootSignature(state.shadowRootSignature);
			ctx.cmd->SetPipelineState(state.shadowPipelineState);
			ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
		}
	};
	bindShadowPipeline();

	static const bool sUsePreviewNodeWorld = GetEnvironmentFlag(L"DX12_PREVIEW_USE_NODE_WORLD", false);
	static const bool sNormalizePreviewNodeScale = GetEnvironmentFlag(L"DX12_PREVIEW_NORMALIZE_NODE_SCALE", true);
	static const bool sUsePreviewBindPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_BIND_PALETTE", true);
	const bool sUsePreviewAnimatedPalette = GltfPreviewAnimatedPaletteEnabled();
	static const float sPreviewModelScale = GetEnvironmentFloat(L"DX12_PREVIEW_MODEL_SCALE", 1.0f);
	const DirectX::XMFLOAT4X4 identity = IdentityMatrix4x4();
	const size_t itemCount = state.mesh->mRenderItems.size();
	size_t drawCalls = 0;
	// The mesh and original shadow lane use the same model matrix here:
	// no node-world override, no preview scale, no skin/morph correction.
	// Only bind the already prepared per-frame matrix; the packet itself holds
	// no transform, projection, heap, or frames-in-flight state.
	if (c && c->batchLegacyFallback && virtualDraw && ctx.cascadeIndex<3 &&
		!state.authoredMorphCorrections && !sUsePreviewNodeWorld && sPreviewModelScale==1.f && IsRigidAsset() &&
		!instances[0].desc.animationPlayback.valid && IsFiniteMatrix(instances[0].desc.worldTransform) &&
		c->placements[0].shadowObject && PrepareIvgLegacyShadowPacket(state,*c)) {
		auto& primary=c->placements[0];
		const auto bones=state.EnsureRigidIdentityBones(identity);
		if (bones) {
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd,1,primary.shadowObject);
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd,2,bones);
			} else {
				ctx.cmd->SetGraphicsRootConstantBufferView(1,primary.shadowObject);
				ctx.cmd->SetGraphicsRootConstantBufferView(2,bones);
			}
			bool submitted=false;
			{
				const Ivg::LegacyGeometryScope fallback(ctx.cmd,virtualDraw);
				submitted=c->legacyShadow.Execute(ctx.cmd,0,c->legacyShadow.Count());
			}
			if (submitted) {
				// ExecuteIndirect resets its VB/IB bindings, unlike the original loop.
				if (ctx.commandStateCache) ctx.commandStateCache->Reset();
				if (instances[0].desc.overrideAnimationTime)
					instances[0].runtime->animationTime=instances[0].desc.animationTime;
				primary.drawUses[primary.frame.recording%primary.drawUses.size()].draw.batchedLegacyShadows|=1u<<ctx.cascadeIndex;
				return 1; // One submitted fallback packet, executed only if the GPU selects legacy.
			}
		}
	}

	auto writeBonePalette = [&](
		Mat4UniformBufferData* boneCb,
		const std::vector<DirectX::XMFLOAT4X4>* activePalette,
		int skinIndex,
		const GltfRenderInstanceDesc& instanceDesc,
		float animationTime,
		bool useInstanceIk,
		bool useRagdollPose) {
		if (!boneCb) {
			return;
		}
		for (int i = 0; i < 256; ++i) {
			const DirectX::XMFLOAT4X4* bone = &identity;
			if (activePalette && i < static_cast<int>(activePalette->size())) {
				bone = &(*activePalette)[i];
			}
			DirectX::XMFLOAT4X4 boneForUpload = *bone;
			if (activePalette) {
				ApplyGltfHairSecondaryMotionToBone(state.mesh, skinIndex, i, animationTime, boneForUpload);
				ApplyGltfClothSecondaryMotionToBone(state.mesh, skinIndex, i, instanceDesc.cloth, boneForUpload);
			}
			if (activePalette && useInstanceIk) {
				ApplyDebugIkManualOffsetToBone(state.mesh, skinIndex, i, boneForUpload);
				ApplyGltfFootIkToBone(state.mesh, skinIndex, i, instanceDesc.ik, instanceDesc.worldTransform, boneForUpload);
			}
			if (activePalette && useRagdollPose) {
				ApplyGltfRagdollPoseToBone(state.mesh, skinIndex, i, instanceDesc.ragdoll, boneForUpload);
			}
			boneCb->SetMat4(i, &boneForUpload);
		}
	};

	for (const GltfPreviewDrawInstance& instance : instances) {
		if (!instance.runtime || !instance.desc.visible || !instance.runtime->visible) {
			continue;
		}
		GltfRenderInstanceRuntime& runtime = *instance.runtime;
		if (instance.desc.overrideAnimationTime) {
			runtime.animationTime = instance.desc.animationTime;
		}
		GltfRenderInstancePrivateState& instanceState = EnsureGltfInstancePrivateState(runtime, itemCount);
		const auto* cuts = PrepareGltfCutGeometry(ctx.cmd, state, instance.desc, instanceState);
		instanceState.EnsurePerItemShadowConstantBuffers(itemCount);
		instanceState.EnsureAnimationPoseCache(state.mesh->mGltfSkins.size());
		const bool hasAnimationPlayback = instance.desc.animationPlayback.valid;
		const int animationClipIndex = ResolveGltfAnimationClipIndex(
			state,
			hasAnimationPlayback ? instance.desc.animationPlayback.primaryClipIndex : instance.desc.animationClipIndex,
			hasAnimationPlayback ? instance.desc.animationPlayback.primaryClipNameHint : std::string());
		const int previousAnimationClipIndex = ResolveGltfAnimationClipIndex(
			state,
			hasAnimationPlayback ? instance.desc.animationPlayback.secondaryClipIndex : animationClipIndex,
			hasAnimationPlayback ? instance.desc.animationPlayback.secondaryClipNameHint : std::string());
		const float crossfadeWeight = hasAnimationPlayback ? Clamp01(instance.desc.animationPlayback.blendWeight) : 1.0f;
		const bool useCrossfade = hasAnimationPlayback && crossfadeWeight < 0.999f;
		const bool useRagdollPose = instance.desc.ragdoll.enabled && instance.desc.ragdoll.strength > 0.0001f;
		const bool useManualIkManipulator = IsDebugIkManualActiveForInstance(instance.desc);
		const bool useClothPose = instance.desc.cloth.enabled && DebugSetting_GltfClothSecondaryMotion();
		const bool useInstanceIk = (instance.desc.ik.enabled && DebugSetting_IkEnabled()) ||
			useManualIkManipulator ||
			useRagdollPose ||
			useClothPose;
		const float primaryAnimationTime = hasAnimationPlayback ? instance.desc.animationPlayback.primaryTime : runtime.animationTime;
		const float secondaryAnimationTime = hasAnimationPlayback ? instance.desc.animationPlayback.secondaryTime : primaryAnimationTime;
		const float animationSampleTime = WrapGltfPreviewAnimationSampleTime(state, animationClipIndex, primaryAnimationTime);
		const float previousAnimationSampleTime = WrapGltfPreviewAnimationSampleTime(state, previousAnimationClipIndex, secondaryAnimationTime);
		const CgltfRootMotionPoseOptions rootMotionPoseOptions = BuildGltfRootMotionPoseOptions(instance.desc);
		const CgltfRootMotionPoseOptions* rootMotionPose = rootMotionPoseOptions.removeFromPose ? &rootMotionPoseOptions : nullptr;
		std::vector<unsigned char> shadowPaletteResolved(state.mesh->mGltfSkins.size(), 0);
		std::vector<CgltfRuntimeAnimationPaletteResult> shadowPaletteStorage(state.mesh->mGltfSkins.size());
		std::vector<CgltfRuntimeAnimationPaletteResult> shadowPreviousPaletteStorage(state.mesh->mGltfSkins.size());
		std::vector<std::vector<DirectX::XMFLOAT4X4>> shadowBlendedPaletteStorage(state.mesh->mGltfSkins.size());
		std::vector<const std::vector<DirectX::XMFLOAT4X4>*> shadowActivePalettes(state.mesh->mGltfSkins.size(), nullptr);
		auto buildShadowPalette = [&](int skinIndex, int clipIndex, float sampleTime, CgltfRuntimeAnimationPaletteResult& result) -> bool {
			const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(state.mesh, skinIndex);
			return skeletonIndex >= 0 &&
				BuildCgltfRuntimeAnimationPalette(
					state.mesh->mRuntimeSkeletons,
					state.mesh->mRuntimeAnimationClips,
					skeletonIndex,
					clipIndex,
					sampleTime,
					256,
					result,
					rootMotionPose) &&
				result.success &&
				result.finite &&
				!result.palette.empty() &&
				result.paletteMaxAbs <= 64.0f;
		};
		auto blendShadowPaletteIfNeeded = [&](int skinIndex, const std::vector<DirectX::XMFLOAT4X4>* activePalette) -> const std::vector<DirectX::XMFLOAT4X4>* {
			if (!useCrossfade || !activePalette || skinIndex < 0 || skinIndex >= static_cast<int>(shadowPreviousPaletteStorage.size())) {
				return activePalette;
			}
			CgltfRuntimeAnimationPaletteResult& previousPalette = shadowPreviousPaletteStorage[skinIndex];
			if (buildShadowPalette(skinIndex, previousAnimationClipIndex, previousAnimationSampleTime, previousPalette) &&
				previousPalette.palette.size() == activePalette->size()) {
				BlendPaletteMatrices(previousPalette.palette, *activePalette, crossfadeWeight, shadowBlendedPaletteStorage[skinIndex]);
				return &shadowBlendedPaletteStorage[skinIndex];
			}
			return activePalette;
		};
		auto resolveShadowPalette = [&](const CgltfSkinData* skin, int skinIndex) -> const std::vector<DirectX::XMFLOAT4X4>* {
			if (!skin || skinIndex < 0 || skinIndex >= static_cast<int>(shadowPaletteResolved.size())) {
				return nullptr;
			}
			if (instance.desc.authoredSkinPalettes &&
				skinIndex < static_cast<int>(instance.desc.authoredSkinPalettes->size()))
				return &(*instance.desc.authoredSkinPalettes)[skinIndex];
			if (!DebugSetting_GltfShadowPaletteCache()) {
				const std::vector<DirectX::XMFLOAT4X4>* activePalette = nullptr;
				if (sUsePreviewBindPalette && skin->bindPosePaletteValid) {
					activePalette = &skin->bindPosePalette;
				}
				if (sUsePreviewAnimatedPalette) {
					if (buildShadowPalette(skinIndex, animationClipIndex, animationSampleTime, shadowPaletteStorage[skinIndex])) {
						activePalette = &shadowPaletteStorage[skinIndex].palette;
					}
				}
				return blendShadowPaletteIfNeeded(skinIndex, activePalette);
			}
			if (shadowPaletteResolved[skinIndex]) {
				return shadowActivePalettes[skinIndex];
			}
			shadowPaletteResolved[skinIndex] = 1;
			const std::vector<DirectX::XMFLOAT4X4>* activePalette = nullptr;
			if (sUsePreviewBindPalette && skin->bindPosePaletteValid) {
				activePalette = &skin->bindPosePalette;
			}
			if (sUsePreviewAnimatedPalette) {
				if (buildShadowPalette(skinIndex, animationClipIndex, animationSampleTime, shadowPaletteStorage[skinIndex])) {
					activePalette = &shadowPaletteStorage[skinIndex].palette;
				}
			}
			activePalette = blendShadowPaletteIfNeeded(skinIndex, activePalette);
			shadowActivePalettes[skinIndex] = activePalette;
			return activePalette;
		};

		for (size_t itemIndex = 0; itemIndex < itemCount; ++itemIndex) {
			const SkinedMeshRenderItem& item = state.mesh->mRenderItems[itemIndex];
			if (!ShouldRenderGltfItemInShadow(state, item)) {
				continue;
			}
			if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
				continue;
			}
			SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
			if (!sub) {
				continue;
			}
			Mat4UniformBufferData* matrixCb = itemIndex < instanceState.shadowMatrixCbs.size() ? instanceState.shadowMatrixCbs[itemIndex] : nullptr;
			if (!matrixCb) {
				continue;
			}

			const CgltfSkinData* skin = nullptr;
			if (item.mSkinIndex >= 0 && item.mSkinIndex < static_cast<int>(state.mesh->mGltfSkins.size())) {
				skin = &state.mesh->mGltfSkins[item.mSkinIndex];
			}
			const bool skinnedPaletteOutputsMeshLocal =
				skin && skin->paletteMode == CgltfSkinPaletteMode::SourceMeshLocal;
			const bool skinnedPaletteOutputsWorld =
				skin && skin->paletteMode == CgltfSkinPaletteMode::SourceWorld;
			DirectX::XMFLOAT4X4 nodeWorldForDraw = identity;
			DirectX::XMFLOAT4X4 sourceWorldNormalizationForDraw = identity;
			float removedNodeScale = 1.0f;
			const bool canUseSourceWorldNormalization =
				skinnedPaletteOutputsWorld &&
				TryBuildPreviewSourceWorldNormalizationMatrix(item.mWorldMatrix, sNormalizePreviewNodeScale, sourceWorldNormalizationForDraw, removedNodeScale);
			const bool canUseNodeWorld =
				!skinnedPaletteOutputsWorld &&
				(sUsePreviewNodeWorld || skinnedPaletteOutputsMeshLocal) &&
				TryBuildPreviewNodeWorldMatrix(item.mWorldMatrix, sNormalizePreviewNodeScale, nodeWorldForDraw, removedNodeScale);
			const DirectX::XMFLOAT4X4* modelMatrixForDraw = canUseSourceWorldNormalization
				? &sourceWorldNormalizationForDraw
				: (canUseNodeWorld ? &nodeWorldForDraw : &identity);
			DirectX::XMFLOAT4X4 scaledModelMatrix = *modelMatrixForDraw;
			if (std::fabs(sPreviewModelScale - 1.0f) > 0.0001f) {
				const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
				const DirectX::XMMATRIX scale = DirectX::XMMatrixScaling(sPreviewModelScale, sPreviewModelScale, sPreviewModelScale);
				DirectX::XMStoreFloat4x4(&scaledModelMatrix, scale * model);
				modelMatrixForDraw = &scaledModelMatrix;
			}
			DirectX::XMFLOAT4X4 instanceModelMatrix = *modelMatrixForDraw;
			if (IsFiniteMatrix(instance.desc.worldTransform)) {
				const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
				const DirectX::XMMATRIX instanceWorld = DirectX::XMLoadFloat4x4(&instance.desc.worldTransform);
				DirectX::XMStoreFloat4x4(&instanceModelMatrix, model * instanceWorld);
				modelMatrixForDraw = &instanceModelMatrix;
			}
			matrixCb->SetMat4(0, modelMatrixForDraw);
			auto& snapshot = instanceState.shadowConstantSnapshots[itemIndex];
			const auto serial = GetD3D12CommandRecordingSerial();
			if (snapshot.serial != serial) snapshot = {serial, 0, 0};
			if (!snapshot.object || matrixCb->mbNeedSyncData) {
				snapshot.object = UploadManager::UploadTransientConstants(matrixCb->mData, matrixCb->mByteSize);
				if (snapshot.object) matrixCb->mbNeedSyncData = false;
			}

			// With no skin, the old path always wrote the same 256 matrices
			// and never applied secondary motion, IK or ragdoll. Preserve b2
			// and all its bytes, but share them across items, actors and cascades.
			D3D12_GPU_VIRTUAL_ADDRESS boneGpuVA = skin ? 0 : state.EnsureRigidIdentityBones(identity);
			if (!boneGpuVA) {
				auto* boneCb = instanceState.GetOrCreateShadowBoneBuffer(itemIndex);
				if (!boneCb) continue;
				const auto* activePalette = resolveShadowPalette(skin, item.mSkinIndex);
				writeBonePalette(boneCb, activePalette, item.mSkinIndex, instance.desc,
					runtime.animationTime, useInstanceIk, useRagdollPose);
				if (!snapshot.bones || boneCb->mbNeedSyncData) {
					snapshot.bones = UploadManager::UploadTransientConstants(boneCb->mData, boneCb->mByteSize);
					if (snapshot.bones) boneCb->mbNeedSyncData = false;
				}
				boneGpuVA = snapshot.bones;
			}

			const auto matrixGpuVA = snapshot.object;
			if (matrixGpuVA == 0 || boneGpuVA == 0) {
				continue;
			}
			const auto morphDraw = state.authoredMorphCorrections && sub->HasMorphTargets()
				? ApplySubmittedMorph(state,instance.desc,item,*sub,ctx.cmd,true) : SubmittedMorphDraw::UseOutput;
			if (morphDraw == SubmittedMorphDraw::UpdatedOutput) {
				// The compute dispatch changed the PSO and descriptor heaps.
				if (ctx.commandStateCache) ctx.commandStateCache->Reset();
				bindShadowPipeline();
			}
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, matrixGpuVA);
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 2, boneGpuVA);
			}
			else {
				ctx.cmd->SetGraphicsRootConstantBufferView(1, matrixGpuVA);
				ctx.cmd->SetGraphicsRootConstantBufferView(2, boneGpuVA);
			}
			if (cuts && cuts->items[itemIndex].replaced) {
				if (!cuts->Draw(ctx.cmd, itemIndex)) continue;
			} else if (virtualDraw) {
				const Ivg::LegacyGeometryScope fallback(ctx.cmd,virtualDraw);
				sub->Render(ctx.cmd,morphDraw == SubmittedMorphDraw::UseImmutableBase);
			} else sub->Render(ctx.cmd,morphDraw == SubmittedMorphDraw::UseImmutableBase);
			++drawCalls;
		}
	}
	return drawCalls;
}

void GltfPreviewRenderer::DrawInternal(const RenderFrameContext& ctx, const GltfRenderInstanceDesc& instanceDesc, GltfRenderInstanceRuntime& runtime,
	const std::vector<unsigned char>* skipItemMask,GltfForwardCpuSample* cpuSample,const std::vector<size_t>* rigidOpaqueOrder,
	const Ivg::GeometryGpuDrawFrame* virtualDraw) {
	const bool roomDxr = IsFixtureDxrInstance(ctx, instanceDesc) && IsRigidAsset();
	if (!instanceDesc.visible || !runtime.visible) {
		return;
	}
	if (!IsReady() || !ctx.cmd || !ctx.projection || !ctx.camera || !mState) {
		return;
	}
	if (!GltfObjectConstantSnapshot::IsValidTint(instanceDesc.tintLinear.x, instanceDesc.tintLinear.y, instanceDesc.tintLinear.z)) {
		if (++mState->objectConstantPages.counters.invalidTintDrawCalls <= 8)
			printf("[GLTF] Invalid instance tint; draw refused, never replaced with white.\n");
		return;
	}
	ID3D12GraphicsCommandList* cmd = ctx.cmd;
	const DirectX::XMMATRIX& projectionMatrix = *ctx.projection;
	const Camera& camera = *ctx.camera;
	const DXGI_FORMAT colorFormat = ctx.colorFormat;
	const DXGI_FORMAT depthFormat = ctx.depthFormat;
	const float deltaTime = ctx.deltaTime;
	GltfPreviewRendererState& state = *mState;
	static GltfPerfAccumulator sGltfPerfStats;
	const LARGE_INTEGER gltfTotalStart = BeginGltfPerfTimer();
	static std::vector<unsigned char> sLoggedSkinItemDiag;
	const size_t previewItemCount = state.mesh->mRenderItems.size();
	GltfRenderInstancePrivateState& instanceState = EnsureGltfInstancePrivateState(runtime, previewItemCount);
	const auto* cuts = PrepareGltfCutGeometry(ctx.cmd, state, instanceDesc, instanceState);
	instanceState.EnsureSharedSkinBoneConstantBuffers(state.mesh->mGltfSkins.size());
	instanceState.EnsureAnimationPoseCache(state.mesh->mGltfSkins.size());
	if (sLoggedSkinItemDiag.size() < previewItemCount) {
		sLoggedSkinItemDiag.resize(previewItemCount, 0);
	}
	DirectX::XMFLOAT4 cameraPosition = ctx.cameraPosition;
	DirectX::XMFLOAT4X4 projection;
	DirectX::XMFLOAT4X4 view;
	DirectX::XMStoreFloat4x4(&projection, projectionMatrix);
	DirectX::XMStoreFloat4x4(&view, camera.mViewMatrix);
	DirectX::XMFLOAT4X4 identity;
	DirectX::XMStoreFloat4x4(&identity, DirectX::XMMatrixIdentity());
	static const bool sUsePreviewNodeWorldDefault = GetEnvironmentFlag(L"DX12_PREVIEW_USE_NODE_WORLD", false);
	static const bool sNormalizePreviewNodeScaleDefault = GetEnvironmentFlag(L"DX12_PREVIEW_NORMALIZE_NODE_SCALE", true);
	const bool sUsePreviewNodeWorld = state.bakedSceneTake || sUsePreviewNodeWorldDefault;
	const bool sNormalizePreviewNodeScale = !state.bakedSceneTake && sNormalizePreviewNodeScaleDefault;
	static const bool sUsePreviewBindPalette = GetEnvironmentFlag(L"DX12_PREVIEW_USE_BIND_PALETTE", true);
	const bool sUsePreviewAnimatedPalette = state.bakedSceneTake || GltfPreviewAnimatedPaletteEnabled();
	static const float sPreviewModelScaleDefault = GetEnvironmentFloat(L"DX12_PREVIEW_MODEL_SCALE", 1.0f);
	const float sPreviewModelScale = state.bakedSceneTake ? 1.0f : sPreviewModelScaleDefault;
	static const float sPreviewAnimationDeltaScaleDefault = GetEnvironmentFloat(L"DX12_PREVIEW_ANIM_DELTA_SCALE", 1.0f);
	const float sPreviewAnimationDeltaScale = state.bakedSceneTake ? 1.0f : sPreviewAnimationDeltaScaleDefault;
	static const float sPreviewForceBoneOffset = kGltfAllowEnvProbes ? GetEnvironmentFloat(L"DX12_PREVIEW_FORCE_BONE_OFFSET", 0.0f) : 0.0f;
	static const int sPreviewForceSingleBone = kGltfAllowEnvProbes ? GetEnvironmentInt(L"DX12_PREVIEW_FORCE_SINGLE_BONE", -1) : -1;
	static const int sPreviewForceBoneMatrix = kGltfAllowEnvProbes ? GetEnvironmentInt(L"DX12_PREVIEW_FORCE_BONE_MATRIX", -1) : -1;
	static const int sPreviewForceBoneReadProbe = kGltfAllowEnvProbes ? GetEnvironmentInt(L"DX12_PREVIEW_FORCE_BONE_READ_PROBE", 0) : 0;
	static const bool sPreviewRowMajorBones = kGltfAllowEnvProbes ? GetEnvironmentFlag(L"DX12_PREVIEW_ROW_MAJOR_BONES", false) : false;
	static const bool sPreviewTransposeBoneUpload = kGltfAllowEnvProbes ? GetEnvironmentFlag(L"DX12_PREVIEW_TRANSPOSE_BONE_UPLOAD", false) : false;
	static const bool sUseSharedSkinBoneCb = GetEnvironmentFlag(L"DX12_GLTF_SHARED_BONE_CB", true);
	const bool useExternalAnimationTime = instanceDesc.overrideAnimationTime || runtime.overrideAnimationTime;
	if (instanceDesc.overrideAnimationTime) {
		runtime.animationTime = instanceDesc.animationTime;
	}
	if (sUsePreviewAnimatedPalette && sUsePreviewBindPalette && !useExternalAnimationTime) {
		runtime.animationTime += deltaTime;
	}
	if (skipItemMask &&
		skipItemMask->size() >= previewItemCount &&
		std::all_of(skipItemMask->begin(), skipItemMask->begin() + previewItemCount, [](unsigned char value) { return value != 0; })) {
		return;
	}
	static bool sLoggedMordredPreviewFallback = false;
	if (kGltfFrameLog && !sLoggedMordredPreviewFallback) {
		printf("[Scene] GLB preview safety: stressTest=%d envProbes=%d nodeWorld=%d normalizeNodeScale=%d bindPalette=%d animPalette=%d modelScale=%.3f animDeltaScale=%.3f forceBoneOffset=%.3f forceSingleBone=%d forceBoneMatrix=%d forceBoneReadProbe=%d rowMajorBones=%d transposeBoneUpload=%d. Stress test defaults animated palettes on and ignores FORCE_BONE probes unless DX12_GLTF_ALLOW_ENV_PROBES is enabled at compile time.\n",
			kGltfStressTest ? 1 : 0,
			kGltfAllowEnvProbes ? 1 : 0,
			sUsePreviewNodeWorld ? 1 : 0,
			sNormalizePreviewNodeScale ? 1 : 0,
			sUsePreviewBindPalette ? 1 : 0,
			sUsePreviewAnimatedPalette ? 1 : 0,
			sPreviewModelScale,
			sPreviewAnimationDeltaScale,
			sPreviewForceBoneOffset,
			sPreviewForceSingleBone,
			sPreviewForceBoneMatrix,
			sPreviewForceBoneReadProbe,
			sPreviewRowMajorBones ? 1 : 0,
			sPreviewTransposeBoneUpload ? 1 : 0);
		sLoggedMordredPreviewFallback = true;
	}
	static bool sLoggedInvalidNodeWorld = false;
	static bool sLoggedNormalizedNodeWorld = false;
	static bool sLoggedInvalidPalette = false;
	static bool sLoggedActivePalette = false;
	static bool sLoggedAnimatedPalette = false;
	static bool sLoggedAnimatedPaletteFallback = false;
	static bool sLoggedAnimatedNodeWorld = false;
	static bool sLoggedForceBoneMatrixDebug = false;
	static bool sLoggedAutoGpuSkinProbe = false;
	static bool sLoggedBoneUploadProbe = false;
	static bool sLoggedMorphActive = false;
	static bool sLoggedMorphWarning = false;
	static int sAnimatedPaletteLogCount = 0;
	static float sLastAnimatedPaletteLogSampleTime = -1000.0f;
	static const bool sUseAnimationPoseCacheDefault = GetEnvironmentFlag(L"DX12_ANIMATION_POSE_CACHE", true);
	const bool sUseAnimationPoseCache = !state.bakedSceneTake && sUseAnimationPoseCacheDefault;
	static const bool sUseSharedAnimationPoseCache = GetEnvironmentFlag(L"DX12_ANIMATION_SHARED_POSE_CACHE", true);
	const float sAnimationPoseCacheFps = GetGltfAnimationPoseCacheFps();
	static const int sAnimationPoseCacheMaxEntries = (std::max)(1, GetEnvironmentInt(L"DX12_ANIMATION_POSE_CACHE_MAX_ENTRIES", 96));
	const bool hasAnimationPlayback = instanceDesc.animationPlayback.valid;
	const int animationClipIndex = ResolveGltfAnimationClipIndex(
		state,
		hasAnimationPlayback ? instanceDesc.animationPlayback.primaryClipIndex : instanceDesc.animationClipIndex,
		hasAnimationPlayback ? instanceDesc.animationPlayback.primaryClipNameHint : std::string());
	const int previousAnimationClipIndex = ResolveGltfAnimationClipIndex(
		state,
		hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryClipIndex : animationClipIndex,
		hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryClipNameHint : std::string());
	const int nodeAnimationClipIndex = state.bakedSceneTake ? 0 : ResolveGltfNodeAnimationClipIndex(state, animationClipIndex);
	const int previousNodeAnimationClipIndex = ResolveGltfNodeAnimationClipIndex(state, previousAnimationClipIndex);
	const float crossfadeWeight = hasAnimationPlayback ? Clamp01(instanceDesc.animationPlayback.blendWeight) : 1.0f;
	const bool useCrossfade = !state.bakedSceneTake && hasAnimationPlayback && crossfadeWeight < 0.999f;
	const bool useRagdollPose = instanceDesc.ragdoll.enabled && instanceDesc.ragdoll.strength > 0.0001f;
	const bool useManualIkManipulator = IsDebugIkManualActiveForInstance(instanceDesc);
	const bool useClothPose = instanceDesc.cloth.enabled && DebugSetting_GltfClothSecondaryMotion();
	const bool useInstanceIk = (instanceDesc.ik.enabled && DebugSetting_IkEnabled()) || useManualIkManipulator || useCrossfade || useRagdollPose || useClothPose;
	const CgltfRootMotionPoseOptions rootMotionPoseOptions = BuildGltfRootMotionPoseOptions(instanceDesc);
	const CgltfRootMotionPoseOptions* rootMotionPose =
		!state.bakedSceneTake && rootMotionPoseOptions.removeFromPose ? &rootMotionPoseOptions : nullptr;
	static bool sLoggedIkPosePath = false;
	if (useInstanceIk && DebugSetting_IkLog() && !sLoggedIkPosePath) {
		printf("[GltfIK] CPU pose hook active: clip=%d foot=%d lookAt=%d manual=%d ragdoll=%d cloth=%d blocksSharedPalette=%d. IK/ragdoll/cloth instances stay out of shared-palette batching.\n",
			animationClipIndex,
			instanceDesc.ik.footIkEnabled ? 1 : 0,
			instanceDesc.ik.lookAtEnabled ? 1 : 0,
			useManualIkManipulator ? 1 : 0,
			useRagdollPose ? 1 : 0,
			useClothPose ? 1 : 0,
			instanceDesc.ik.blocksSharedPalette ? 1 : 0);
		sLoggedIkPosePath = true;
	}
	const float primaryAnimationTime = hasAnimationPlayback ? instanceDesc.animationPlayback.primaryTime : runtime.animationTime;
	const float secondaryAnimationTime = hasAnimationPlayback ? instanceDesc.animationPlayback.secondaryTime : primaryAnimationTime;
	if (state.bakedSceneTake && (!useExternalAnimationTime || !std::isfinite(primaryAnimationTime) ||
		state.mesh->mGltfAnimations.size() != 1 || !(state.mesh->mGltfAnimations.front().duration > 0.0f))) {
		return;
	}
	const float animationPoseRawSampleTime = state.bakedSceneTake
		? (std::clamp)(primaryAnimationTime, 0.0f, std::nextafter(state.mesh->mGltfAnimations.front().duration, 0.0f))
		: WrapGltfPreviewAnimationSampleTime(state, animationClipIndex, primaryAnimationTime);
	const float previousAnimationPoseRawSampleTime =
		WrapGltfPreviewAnimationSampleTime(state, previousAnimationClipIndex, secondaryAnimationTime);
	const bool useQuantizedAnimationPose = sUseAnimationPoseCache && sAnimationPoseCacheFps > 0.0001f;
	const int animationPoseSampleTick = useQuantizedAnimationPose
		? QuantizeAnimationSampleTick(animationPoseRawSampleTime, sAnimationPoseCacheFps)
		: QuantizeAnimationSampleTick(animationPoseRawSampleTime, 1000000.0f);
	const float animationPoseSampleTime = useQuantizedAnimationPose
		? AnimationSampleTimeFromTick(animationPoseSampleTick, sAnimationPoseCacheFps, animationPoseRawSampleTime)
		: animationPoseRawSampleTime;
	const int previousAnimationPoseSampleTick = useQuantizedAnimationPose
		? QuantizeAnimationSampleTick(previousAnimationPoseRawSampleTime, sAnimationPoseCacheFps)
		: QuantizeAnimationSampleTick(previousAnimationPoseRawSampleTime, 1000000.0f);
	const float previousAnimationPoseSampleTime = useQuantizedAnimationPose
		? AnimationSampleTimeFromTick(previousAnimationPoseSampleTick, sAnimationPoseCacheFps, previousAnimationPoseRawSampleTime)
		: previousAnimationPoseRawSampleTime;
	CgltfRuntimeNodeAnimationResult nodeAnimationResult;
	bool hasAnimatedNodeWorld = false;
	const LARGE_INTEGER nodeAnimationPerfStart = BeginGltfPerfTimer();
	if (sUsePreviewAnimatedPalette && !state.mesh->mGltfNodes.empty() && !state.mesh->mGltfAnimations.empty()) {
		const bool canUseSharedPose = sUseAnimationPoseCache && sUseSharedAnimationPoseCache && !useInstanceIk && !rootMotionPose;
		const GltfSharedNodeAnimationCacheEntry* cachedNodeAnimation = nullptr;
		if (canUseSharedPose) {
			for (const GltfSharedNodeAnimationCacheEntry& entry : state.sharedNodeAnimationCache) {
				if (entry.valid &&
					AnimationCacheKeyMatches(
						entry.clipIndex,
						entry.sampleTick,
						entry.sampleTime,
						nodeAnimationClipIndex,
						animationPoseSampleTick,
						animationPoseSampleTime,
						useQuantizedAnimationPose)) {
					cachedNodeAnimation = &entry;
					break;
				}
			}
		}
		if (cachedNodeAnimation) {
			nodeAnimationResult = cachedNodeAnimation->result;
			hasAnimatedNodeWorld = nodeAnimationResult.success && nodeAnimationResult.finite;
		}
		else {
			hasAnimatedNodeWorld = BuildCgltfRuntimeNodeAnimationWorldMatrices(
				state.mesh->mGltfNodes,
				state.mesh->mGltfAnimations,
				nodeAnimationClipIndex,
				animationPoseSampleTime,
				nodeAnimationResult,
				rootMotionPose);
			if (canUseSharedPose && hasAnimatedNodeWorld) {
				TrimAnimationCacheForAppend(state.sharedNodeAnimationCache, static_cast<size_t>(sAnimationPoseCacheMaxEntries));
				GltfSharedNodeAnimationCacheEntry entry = {};
				entry.valid = true;
				entry.clipIndex = nodeAnimationClipIndex;
				entry.sampleTick = animationPoseSampleTick;
				entry.sampleTime = animationPoseSampleTime;
				entry.result = nodeAnimationResult;
				state.sharedNodeAnimationCache.push_back(entry);
			}
		}
		if (kGltfFrameLog && hasAnimatedNodeWorld && !sLoggedAnimatedNodeWorld) {
			int animatedUnskinnedItemCount = 0;
			for (const SkinedMeshRenderItem& item : state.mesh->mRenderItems) {
				if (item.mSkinIndex >= 0 ||
					item.mNodeIndex < 0 ||
					item.mNodeIndex >= static_cast<int>(nodeAnimationResult.nodeWorldAnimated.size())) {
					continue;
				}
				if (nodeAnimationResult.nodeWorldAnimated[item.mNodeIndex]) {
					++animatedUnskinnedItemCount;
				}
			}
			printf("[Scene] GLB preview node animation active: animation=%d sampleTime=%.3f sampledNodeChannels=%d/%d animatedUnskinnedItems=%d morphWeightChannels=%d. Morph weights drive CPU upload VBOs for morphable preview meshes.\n",
				nodeAnimationClipIndex,
				nodeAnimationResult.sampleTime,
				nodeAnimationResult.sampledChannelCount,
				nodeAnimationResult.mappedChannelCount,
				animatedUnskinnedItemCount,
				nodeAnimationResult.morphWeightChannelCount);
			sLoggedAnimatedNodeWorld = true;
		}
	}
	if (useCrossfade && sUsePreviewAnimatedPalette && !state.mesh->mGltfNodes.empty() && !state.mesh->mGltfAnimations.empty()) {
		CgltfRuntimeNodeAnimationResult previousNodeAnimationResult;
		const bool hasPreviousNodeWorld = BuildCgltfRuntimeNodeAnimationWorldMatrices(
			state.mesh->mGltfNodes,
			state.mesh->mGltfAnimations,
			previousNodeAnimationClipIndex,
			previousAnimationPoseSampleTime,
			previousNodeAnimationResult,
			rootMotionPose);
		if (hasAnimatedNodeWorld &&
			hasPreviousNodeWorld &&
			previousNodeAnimationResult.finite &&
			previousNodeAnimationResult.nodeWorldMatrices.size() == nodeAnimationResult.nodeWorldMatrices.size()) {
			for (size_t nodeIndex = 0; nodeIndex < nodeAnimationResult.nodeWorldMatrices.size(); ++nodeIndex) {
				const bool currentAnimated =
					nodeIndex < nodeAnimationResult.nodeWorldAnimated.size() &&
					nodeAnimationResult.nodeWorldAnimated[nodeIndex] != 0;
				const bool previousAnimated =
					nodeIndex < previousNodeAnimationResult.nodeWorldAnimated.size() &&
					previousNodeAnimationResult.nodeWorldAnimated[nodeIndex] != 0;
				if (currentAnimated || previousAnimated) {
					nodeAnimationResult.nodeWorldMatrices[nodeIndex] = LerpMatrix4x4(
						previousNodeAnimationResult.nodeWorldMatrices[nodeIndex],
						nodeAnimationResult.nodeWorldMatrices[nodeIndex],
						crossfadeWeight);
					if (nodeIndex < nodeAnimationResult.nodeWorldAnimated.size()) {
						nodeAnimationResult.nodeWorldAnimated[nodeIndex] = 1;
					}
				}
			}
			nodeAnimationResult.sampleTime = animationPoseSampleTime;
		}
	}
	EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::NodeAnimation, nodeAnimationPerfStart);

	// One continuous authored node sample drives rigid pieces, morph weights and all skin palettes.
	std::vector<std::vector<DirectX::XMFLOAT4X4>> bakedScenePalettes;
	const auto* authoredPalettes = instanceDesc.authoredSkinPalettes.get();
	if (state.bakedSceneTake) {
		if (!hasAnimatedNodeWorld) return;
		if (!authoredPalettes) {
			if (!BuildBakedSceneSkinPalettes(*state.mesh, nodeAnimationResult, bakedScenePalettes)) return;
			authoredPalettes = &bakedScenePalettes;
		}
		if (authoredPalettes->size() != state.mesh->mGltfSkins.size()) return;
	}

	constexpr float kPreviewAnimatedPaletteMaxAbsLimit = 64.0f;
	std::vector<D3D12_GPU_VIRTUAL_ADDRESS> sharedSkinBoneAddresses(state.mesh->mGltfSkins.size(), 0);
	struct AnimatedPaletteLookup {
		bool attempted = false;
		bool paletteReady = false;
		int skeletonIndex = -1;
		float rejectedMaxAbs = 0.0f;
		const CgltfRuntimeAnimationPaletteResult* result = nullptr;
	};
	auto getAnimatedPalette = [&](int skinIndex) -> AnimatedPaletteLookup {
		AnimatedPaletteLookup lookup = {};
		if (!sUsePreviewAnimatedPalette ||
			skinIndex < 0 ||
			skinIndex >= static_cast<int>(instanceState.animationPaletteCache.size())) {
			return lookup;
		}
		const bool canUseSharedPose = sUseAnimationPoseCache && sUseSharedAnimationPoseCache && !useInstanceIk && !rootMotionPose;
		if (canUseSharedPose) {
			for (const GltfSharedPaletteCacheEntry& entry : state.sharedPaletteCache) {
				if (entry.skinIndex == skinIndex &&
					entry.attempted &&
					AnimationCacheKeyMatches(
						entry.clipIndex,
						entry.sampleTick,
						entry.sampleTime,
						animationClipIndex,
						animationPoseSampleTick,
						animationPoseSampleTime,
						useQuantizedAnimationPose)) {
					lookup.attempted = true;
					lookup.paletteReady = entry.paletteReady;
					lookup.skeletonIndex = entry.skeletonIndex;
					lookup.rejectedMaxAbs = entry.result.paletteMaxAbs;
					lookup.result = &entry.result;
					return lookup;
				}
			}
			TrimAnimationCacheForAppend(state.sharedPaletteCache, static_cast<size_t>(sAnimationPoseCacheMaxEntries));
			GltfSharedPaletteCacheEntry entry = {};
			entry.attempted = true;
			entry.paletteReady = false;
			entry.skinIndex = skinIndex;
			entry.clipIndex = animationClipIndex;
			entry.sampleTick = animationPoseSampleTick;
			entry.sampleTime = animationPoseSampleTime;
			entry.skeletonIndex = FindRuntimeSkeletonIndexForSkin(state.mesh, skinIndex);
			const bool buildOk =
				entry.skeletonIndex >= 0 &&
				BuildCgltfRuntimeAnimationPalette(
					state.mesh->mRuntimeSkeletons,
					state.mesh->mRuntimeAnimationClips,
					entry.skeletonIndex,
					animationClipIndex,
					animationPoseSampleTime,
					256,
					entry.result,
					nullptr);
			entry.paletteReady =
				buildOk &&
				entry.result.success &&
				entry.result.finite &&
				!entry.result.palette.empty() &&
				entry.result.paletteMaxAbs <= kPreviewAnimatedPaletteMaxAbsLimit;
			state.sharedPaletteCache.push_back(entry);
			const GltfSharedPaletteCacheEntry& stored = state.sharedPaletteCache.back();
			lookup.attempted = true;
			lookup.paletteReady = stored.paletteReady;
			lookup.skeletonIndex = stored.skeletonIndex;
			lookup.rejectedMaxAbs = stored.result.paletteMaxAbs;
			lookup.result = &stored.result;
			return lookup;
		}
		GltfRenderInstancePrivateState::AnimationPaletteCacheEntry& entry = instanceState.animationPaletteCache[skinIndex];
		const bool cacheMatches =
			sUseAnimationPoseCache &&
			entry.attempted &&
			entry.clipIndex == animationClipIndex &&
			std::fabs(entry.sampleTimeKey - animationPoseSampleTime) <= 0.000001f &&
			entry.rootMotionRemoveFromPose == rootMotionPoseOptions.removeFromPose &&
			entry.rootMotionLockY == rootMotionPoseOptions.lockY;
		if (!cacheMatches) {
			entry.attempted = true;
			entry.paletteReady = false;
			entry.clipIndex = animationClipIndex;
			entry.sampleTimeKey = animationPoseSampleTime;
			entry.rootMotionRemoveFromPose = rootMotionPoseOptions.removeFromPose;
			entry.rootMotionLockY = rootMotionPoseOptions.lockY;
			entry.skeletonIndex = FindRuntimeSkeletonIndexForSkin(state.mesh, skinIndex);
			const bool buildOk =
				entry.skeletonIndex >= 0 &&
				BuildCgltfRuntimeAnimationPalette(
					state.mesh->mRuntimeSkeletons,
					state.mesh->mRuntimeAnimationClips,
					entry.skeletonIndex,
					animationClipIndex,
					animationPoseSampleTime,
					256,
					entry.result,
					rootMotionPose);
			entry.paletteReady =
				buildOk &&
				entry.result.success &&
				entry.result.finite &&
				!entry.result.palette.empty() &&
				entry.result.paletteMaxAbs <= kPreviewAnimatedPaletteMaxAbsLimit;
		}
		lookup.attempted = entry.attempted;
		lookup.paletteReady = entry.paletteReady;
		lookup.skeletonIndex = entry.skeletonIndex;
		lookup.rejectedMaxAbs = entry.result.paletteMaxAbs;
		lookup.result = &entry.result;
		return lookup;
	};
	auto buildUncachedPalette = [&](int skinIndex, int clipIndex, float sampleTime, CgltfRuntimeAnimationPaletteResult& result) -> bool {
		const int skeletonIndex = FindRuntimeSkeletonIndexForSkin(state.mesh, skinIndex);
		return skeletonIndex >= 0 &&
			BuildCgltfRuntimeAnimationPalette(
				state.mesh->mRuntimeSkeletons,
				state.mesh->mRuntimeAnimationClips,
				skeletonIndex,
				clipIndex,
				sampleTime,
				256,
				result,
				rootMotionPose) &&
			result.success &&
			result.finite &&
			!result.palette.empty() &&
			result.paletteMaxAbs <= kPreviewAnimatedPaletteMaxAbsLimit;
	};

	const LARGE_INTEGER drawOrderPerfStart = BeginGltfPerfTimer();
	const bool useRigidOpaqueOrder=rigidOpaqueOrder!=nullptr;
	if (!useRigidOpaqueOrder && (!UseCachedPreviewDrawOrder() ||
		!instanceState.cachedDrawOrderValid ||
		instanceState.cachedDrawOrderItemCount != state.mesh->mRenderItems.size() ||
		HasCameraMovedForDrawOrder(instanceState.cachedDrawOrderCamera, cameraPosition))) {
		instanceState.cachedDrawOrder = BuildPreviewDrawOrder(state, cameraPosition);
		instanceState.cachedDrawOrderCamera = cameraPosition;
		instanceState.cachedDrawOrderItemCount = state.mesh->mRenderItems.size();
		instanceState.cachedDrawOrderValid = true;
	}
	EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::DrawOrder, drawOrderPerfStart);
	const std::vector<size_t>& previewDrawOrder = useRigidOpaqueOrder
		? *rigidOpaqueOrder : instanceState.cachedDrawOrder;
	Material* lastBoundMaterial = nullptr;
	for (size_t previewDrawOrderIndex = 0; previewDrawOrderIndex < previewDrawOrder.size(); ++previewDrawOrderIndex) {
		const size_t previewItemIndex = previewDrawOrder[previewDrawOrderIndex];
		if (skipItemMask && previewItemIndex < skipItemMask->size() && (*skipItemMask)[previewItemIndex] != 0) {
			continue;
		}
		const SkinedMeshRenderItem& item = state.mesh->mRenderItems[previewItemIndex];
		if (item.mSubMeshIndex < 0 || item.mSubMeshIndex >= static_cast<int>(state.mesh->mSubMeshes.size())) {
			continue;
		}
		SkinedMeshSubMesh* sub = state.mesh->mSubMeshes[item.mSubMeshIndex];
		if (!sub) {
			continue;
		}
		if (!ShouldRenderGltfItemInMainPass(state, item, sub, cameraPosition, instanceDesc.worldTransform)) {
			continue;
		}
		bool forceMaterialBind = false;
		auto morphDraw = SubmittedMorphDraw::UseOutput;
		const LARGE_INTEGER morphPerfStart = BeginGltfPerfTimer();
		if (state.authoredMorphCorrections && sub->HasMorphTargets()) {
			morphDraw = ApplySubmittedMorph(state,instanceDesc,item,*sub,cmd,false);
			if (morphDraw == SubmittedMorphDraw::UpdatedOutput) {
				if (ctx.commandStateCache) ctx.commandStateCache->Reset();
				forceMaterialBind = true;
				lastBoundMaterial = nullptr;
			}
		}
		else if (sub->HasMorphTargets()) {
			const std::vector<float>* morphWeights = nullptr;
			if (hasAnimatedNodeWorld &&
				item.mNodeIndex >= 0 &&
				item.mNodeIndex < static_cast<int>(nodeAnimationResult.nodeMorphWeights.size()) &&
				item.mNodeIndex < static_cast<int>(nodeAnimationResult.nodeMorphWeightsAnimated.size()) &&
				nodeAnimationResult.nodeMorphWeightsAnimated[item.mNodeIndex] != 0) {
				morphWeights = &nodeAnimationResult.nodeMorphWeights[item.mNodeIndex];
			}
			else if (item.mNodeIndex >= 0 &&
				item.mNodeIndex < static_cast<int>(state.mesh->mGltfNodes.size()) &&
				!state.mesh->mGltfNodes[item.mNodeIndex].morphWeights.empty()) {
				morphWeights = &state.mesh->mGltfNodes[item.mNodeIndex].morphWeights;
			}
			if (!sLoggedMorphActive) {
				int morphKeyCount = 0;
				if (!state.mesh->mGltfAnimations.empty()) {
					for (const CgltfAnimationChannelData& channel : state.mesh->mGltfAnimations[0].channels) {
						if (channel.targetPath == "weights" && channel.targetNodeIndex == item.mNodeIndex) {
							morphKeyCount = channel.keyCount;
							break;
						}
					}
				}
				printf("[Scene] Morph active: node=%d mesh=%d name='%s' targets=%zu keys=%d mode=%s\n",
					item.mNodeIndex,
					item.mSubMeshIndex,
					sub->mDebugName.c_str(),
					sub->mMorphTargets.size(),
					morphKeyCount,
					sub->HasGpuMorphTargets() ? "GPUComputeVBO" : "CPUUploadVBO");
				sLoggedMorphActive = true;
			}
			const bool gpuMorphUpdated = sub->ApplyMorphWeightsGpu(cmd, morphWeights);
			if (gpuMorphUpdated && sub->DidLastGpuMorphDispatch() && ctx.commandStateCache) {
				ctx.commandStateCache->Reset();
				forceMaterialBind = true;
				lastBoundMaterial = nullptr;
			}
			if (!gpuMorphUpdated &&
				!sub->ApplyMorphWeights(morphWeights) &&
				!sLoggedMorphWarning) {
				printf("[Scene] Warning: morph update skipped for node=%d mesh=%d name='%s'.\n",
					item.mNodeIndex,
					item.mSubMeshIndex,
					sub->mDebugName.c_str());
				sLoggedMorphWarning = true;
			}
		}
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::Morph, morphPerfStart);
		Material* itemMaterial = ResolvePreviewMaterialForItem(state, item);
		if (!itemMaterial) {
			continue;
		}
		const LARGE_INTEGER materialPerfStart = BeginGltfPerfTimer();
		const bool bindMaterial = forceMaterialBind ||
			!DebugSetting_GltfMaterialBindCache() ||
			lastBoundMaterial != itemMaterial;
		if (bindMaterial) {
			itemMaterial->SetCameraWorldPosition(cameraPosition.x, cameraPosition.y, cameraPosition.z);
			ApplyShadowInputsToPreviewMaterial(itemMaterial, ctx);
			const bool useDxr = roomDxr && !itemMaterial->mbEnableAlphaBlend &&
				GetPreviewAlphaModeForItem(state, item) == static_cast<int>(CgltfAlphaMode::Opaque);
			if (useDxr) itemMaterial->SetVec4(56, float(ctx.fixtureDxrLightIndex), 0.f, 0.f, 0.f);
			const bool materialBound = itemMaterial->Active(cmd, (int)sizeof(SkinedMeshVertexData), colorFormat, depthFormat,
				ctx.commandStateCache, ctx.indirectFormat);
			if (useDxr && materialBound) {
				if (auto* pso = GetFixtureDxrPipeline(state, *itemMaterial, colorFormat, depthFormat, ctx.indirectFormat)) {
					if (ctx.commandStateCache) {
						ctx.commandStateCache->SetPipelineState(cmd, pso);
						ctx.commandStateCache->SetRootShaderResourceView(cmd, 7, ctx.fixtureDxrTlas);
					} else {
						cmd->SetPipelineState(pso);
						cmd->SetGraphicsRootShaderResourceView(7, ctx.fixtureDxrTlas);
					}
					static bool logged = false;
					if (!logged) {
						logged = true;
						printf("[Greenfall.DXR] First DXIL opaque draw: frame=%llu lightSlot=%u asset=%u\n",
							FrameResources::GetStats().totalBegins,ctx.fixtureDxrLightIndex,instanceDesc.asset.id);
					}
				}
			}
			lastBoundMaterial = materialBound ? itemMaterial : nullptr;
		}
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::Material, materialPerfStart);
		if (lastBoundMaterial != itemMaterial) {
			continue;
		}
		Mat4UniformBufferData* cb = instanceState.matrixCbs[previewItemIndex];
		Mat4UniformBufferData* boneCb = instanceState.boneCbs[previewItemIndex];
		if (!cb || !boneCb) {
			continue;
		}

		const LARGE_INTEGER matrixPerfStart = BeginGltfPerfTimer();
		cb->SetMat4(0, &projection);
		cb->SetMat4(1, &view);
		const CgltfSkinData* skin = nullptr;
		if (item.mSkinIndex >= 0 && item.mSkinIndex < static_cast<int>(state.mesh->mGltfSkins.size())) {
			skin = &state.mesh->mGltfSkins[item.mSkinIndex];
		}
		const bool skinnedPaletteOutputsMeshLocal =
			skin && skin->paletteMode == CgltfSkinPaletteMode::SourceMeshLocal;
		const bool skinnedPaletteOutputsWorld =
			skin && skin->paletteMode == CgltfSkinPaletteMode::SourceWorld;
		DirectX::XMFLOAT4X4 nodeWorldForDraw = identity;
		DirectX::XMFLOAT4X4 sourceWorldNormalizationForDraw = identity;
		float removedNodeScale = 1.0f;
		const bool canUseAnimatedNodeWorld =
			hasAnimatedNodeWorld &&
			item.mSkinIndex < 0 &&
			item.mNodeIndex >= 0 &&
			item.mNodeIndex < static_cast<int>(nodeAnimationResult.nodeWorldMatrices.size()) &&
			item.mNodeIndex < static_cast<int>(nodeAnimationResult.nodeWorldAnimated.size()) &&
			nodeAnimationResult.nodeWorldAnimated[item.mNodeIndex] != 0;
		const DirectX::XMFLOAT4X4& nodeWorldSource =
			canUseAnimatedNodeWorld ? nodeAnimationResult.nodeWorldMatrices[item.mNodeIndex] : item.mWorldMatrix;
		const bool canUseSourceWorldNormalization =
			skinnedPaletteOutputsWorld &&
			TryBuildPreviewSourceWorldNormalizationMatrix(nodeWorldSource, sNormalizePreviewNodeScale, sourceWorldNormalizationForDraw, removedNodeScale);
		const bool canUseNodeWorld =
			!skinnedPaletteOutputsWorld &&
			(sUsePreviewNodeWorld || canUseAnimatedNodeWorld || skinnedPaletteOutputsMeshLocal) &&
			TryBuildPreviewNodeWorldMatrix(nodeWorldSource, sNormalizePreviewNodeScale, nodeWorldForDraw, removedNodeScale);
		const DirectX::XMFLOAT4X4* modelMatrixForDraw = canUseSourceWorldNormalization
			? &sourceWorldNormalizationForDraw
			: (canUseNodeWorld ? &nodeWorldForDraw : &identity);
		if (kGltfFrameLog && (sUsePreviewNodeWorld || canUseAnimatedNodeWorld || skinnedPaletteOutputsMeshLocal || skinnedPaletteOutputsWorld) && !canUseNodeWorld && !canUseSourceWorldNormalization && !sLoggedInvalidNodeWorld) {
			printf("[Scene] GLB preview node world requested, but an item matrix is invalid; falling back to identity for unsafe items.\n");
			sLoggedInvalidNodeWorld = true;
		}
		if (kGltfFrameLog && (canUseNodeWorld || canUseSourceWorldNormalization) && sNormalizePreviewNodeScale && std::fabs(removedNodeScale - 1.0f) > 0.0001f && !sLoggedNormalizedNodeWorld) {
			printf("[Scene] GLB preview node world normalized: removed uniform scale %.6f from node=%d submesh=%d.\n",
				removedNodeScale,
				item.mNodeIndex,
				item.mSubMeshIndex);
			sLoggedNormalizedNodeWorld = true;
		}
		DirectX::XMFLOAT4X4 scaledModelMatrix = *modelMatrixForDraw;
		if (std::fabs(sPreviewModelScale - 1.0f) > 0.0001f) {
			const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
			const DirectX::XMMATRIX scale = DirectX::XMMatrixScaling(sPreviewModelScale, sPreviewModelScale, sPreviewModelScale);
			DirectX::XMStoreFloat4x4(&scaledModelMatrix, scale * model);
			modelMatrixForDraw = &scaledModelMatrix;
		}
		DirectX::XMFLOAT4X4 instanceModelMatrix = *modelMatrixForDraw;
		if (IsFiniteMatrix(instanceDesc.worldTransform)) {
			const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
			const DirectX::XMMATRIX instanceWorld = DirectX::XMLoadFloat4x4(&instanceDesc.worldTransform);
			DirectX::XMStoreFloat4x4(&instanceModelMatrix, model * instanceWorld);
			modelMatrixForDraw = &instanceModelMatrix;
		}
		cb->SetMat4(2, modelMatrixForDraw);
		DirectX::XMFLOAT4X4 inverseTranspose = identity;
		DirectX::XMVECTOR determinant;
		const DirectX::XMMATRIX modelMatrix = DirectX::XMLoadFloat4x4(modelMatrixForDraw);
		const DirectX::XMMATRIX inverseModel = DirectX::XMMatrixInverse(&determinant, modelMatrix);
		const float det = DirectX::XMVectorGetX(determinant);
		if (std::isfinite(det) && std::fabs(det) > 0.00000001f) {
			DirectX::XMStoreFloat4x4(&inverseTranspose, DirectX::XMMatrixTranspose(inverseModel));
		}
		cb->SetMat4(3, &inverseTranspose);
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::Matrix, matrixPerfStart);
		const LARGE_INTEGER skinPosePerfStart = BeginGltfPerfTimer();
		const std::vector<DirectX::XMFLOAT4X4>* activePalette = nullptr;
		CgltfRuntimeAnimationPaletteResult previousPaletteResult = {};
		std::vector<DirectX::XMFLOAT4X4> blendedPalette;
		if (sUsePreviewBindPalette && item.mSkinIndex >= 0 &&
			item.mSkinIndex < static_cast<int>(state.mesh->mGltfSkins.size())) {
			const CgltfSkinData& candidate = state.mesh->mGltfSkins[item.mSkinIndex];
			if (candidate.bindPosePaletteValid) {
				activePalette = &candidate.bindPosePalette;
				if (kGltfFrameLog && !sUsePreviewAnimatedPalette && !sLoggedActivePalette) {
					printf("[Scene] GLB preview bind palette active: skin=%d joints=%zu weighted=%d mode=%s selectedAvgMax=%.6f/%.6f\n",
						item.mSkinIndex,
						candidate.bindPosePalette.size(),
						candidate.weightedJointCount,
						CgltfSkinPaletteModeName(candidate.paletteMode),
						candidate.selectedBindPoseAverageError,
						candidate.selectedBindPoseMaxError);
					sLoggedActivePalette = true;
				}
			}
			else if (kGltfFrameLog && !sLoggedInvalidPalette) {
				printf("[Scene] GLB preview bind palette invalid: skin=%d selected=%s selectedAvgMax=%.6f/%.6f. %s\n",
					item.mSkinIndex,
					CgltfSkinPaletteModeName(candidate.paletteMode),
					candidate.selectedBindPoseAverageError,
					candidate.selectedBindPoseMaxError,
					sUsePreviewAnimatedPalette ? "Animated runtime palette will be tried next." : "Falling back to identity bones.");
				sLoggedInvalidPalette = true;
			}
		}
		if (skin && sUsePreviewAnimatedPalette && !state.bakedSceneTake) {
			const AnimatedPaletteLookup animationPalette = getAnimatedPalette(item.mSkinIndex);
			if (animationPalette.paletteReady && animationPalette.result) {
					const CgltfRuntimeAnimationPaletteResult& animationPaletteResult = *animationPalette.result;
					activePalette = &animationPaletteResult.palette;
					LogSkinSpaceSummaryOnce(
						state.mesh,
						item.mSkinIndex,
						animationPalette.skeletonIndex,
						animationPaletteResult,
						previewItemCount);
					const bool shouldLogAnimatedPalette =
						kGltfFrameLog &&
						(!sLoggedAnimatedPalette ||
							(sAnimatedPaletteLogCount < 6 && std::fabs(animationPaletteResult.sampleTime - sLastAnimatedPaletteLogSampleTime) >= 0.5f));
					if (shouldLogAnimatedPalette) {
						printf("[Scene] GLB preview animated palette active: skin=%d skeleton=%d clip=%d sampleTime=%.3f sampledChannels=%d/%d paletteCount=%zu maxAbs=%.6f bindPoseVerified=%d mode=%s selectedAvgMax=%.6f/%.6f\n",
							item.mSkinIndex,
							animationPalette.skeletonIndex,
							animationClipIndex,
							animationPaletteResult.sampleTime,
							animationPaletteResult.sampledChannelCount,
							animationPaletteResult.mappedChannelCount,
							animationPaletteResult.palette.size(),
							animationPaletteResult.paletteMaxAbs,
							skin->bindPosePaletteValid ? 1 : 0,
							CgltfSkinPaletteModeName(skin->paletteMode),
							skin->selectedBindPoseAverageError,
							skin->selectedBindPoseMaxError);
						sLoggedAnimatedPalette = true;
						sLastAnimatedPaletteLogSampleTime = animationPaletteResult.sampleTime;
						++sAnimatedPaletteLogCount;
					}
			}
			else if (kGltfFrameLog && animationPalette.attempted && animationPalette.rejectedMaxAbs > kPreviewAnimatedPaletteMaxAbsLimit && !sLoggedAnimatedPaletteFallback) {
				printf("[Scene] GLB preview animated palette rejected: skin=%d maxAbs=%.6f exceeds safety limit %.6f; falling back.\n",
					item.mSkinIndex,
					animationPalette.rejectedMaxAbs,
					kPreviewAnimatedPaletteMaxAbsLimit);
				sLoggedAnimatedPaletteFallback = true;
			}
			else if (kGltfFrameLog && !sLoggedAnimatedPaletteFallback) {
				printf("[Scene] GLB preview animated palette requested, but no valid runtime palette was produced for skin=%d; falling back.\n",
					item.mSkinIndex);
				sLoggedAnimatedPaletteFallback = true;
			}
		}
		if (skin &&
			useCrossfade &&
			activePalette &&
			buildUncachedPalette(item.mSkinIndex, previousAnimationClipIndex, previousAnimationPoseSampleTime, previousPaletteResult) &&
			previousPaletteResult.palette.size() == activePalette->size()) {
			BlendPaletteMatrices(previousPaletteResult.palette, *activePalette, crossfadeWeight, blendedPalette);
			activePalette = &blendedPalette;
		}
		if (authoredPalettes && item.mSkinIndex >= 0 && item.mSkinIndex < static_cast<int>(authoredPalettes->size()))
			activePalette = &(*authoredPalettes)[item.mSkinIndex];
		if (kGltfFrameLog && skin && activePalette == &skin->bindPosePalette && sUsePreviewAnimatedPalette && !sLoggedActivePalette) {
			printf("[Scene] GLB preview bind palette active: skin=%d joints=%zu weighted=%d mode=%s selectedAvgMax=%.6f/%.6f\n",
				item.mSkinIndex,
				skin->bindPosePalette.size(),
				skin->weightedJointCount,
				CgltfSkinPaletteModeName(skin->paletteMode),
				skin->selectedBindPoseAverageError,
				skin->selectedBindPoseMaxError);
			sLoggedActivePalette = true;
		}
		const bool useAutoGpuSkinProbe =
			kGltfGpuSkinProbe &&
			activePalette != nullptr &&
			item.mSkinIndex >= 0;
		if (kGltfFrameLog && useAutoGpuSkinProbe && !sLoggedAutoGpuSkinProbe) {
			printf("[Scene] GLB preview GPU skin probe active: b1BoneWave=bone0. If this warps, root CBV b1 bone palette is reaching the shader.\n");
			sLoggedAutoGpuSkinProbe = true;
		}
		LogSkinItemDiagOnce(
			state.mesh,
			previewItemIndex,
			item,
			sub,
			activePalette,
			modelMatrixForDraw,
			sLoggedSkinItemDiag);
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::SkinPose, skinPosePerfStart);
		DirectX::XMFLOAT4X4 firstBoneForUpload = identity;
		bool capturedFirstBoneForUpload = false;
		auto writeBonePaletteToCb = [&](Mat4UniformBufferData* targetBoneCb, bool enableAutoGpuSkinProbe, DirectX::XMFLOAT4X4& outFirstBone, bool& outCapturedFirstBone) {
			if (!targetBoneCb) {
				return;
			}
			outFirstBone = identity;
			outCapturedFirstBone = false;
			for (int i = 0; i < 256; ++i) {
				const DirectX::XMFLOAT4X4* bone = &identity;
				if (activePalette && i < static_cast<int>(activePalette->size())) {
					bone = &(*activePalette)[i];
				}
				DirectX::XMFLOAT4X4 boneForUpload = *bone;
				if (enableAutoGpuSkinProbe && i == 0) {
					DirectX::XMStoreFloat4x4(&boneForUpload, DirectX::XMMatrixIdentity());
					const float probePhase = runtime.animationTime * 3.14159265f * 2.0f;
					boneForUpload._14 = probePhase;
					boneForUpload._41 = probePhase;
					boneForUpload._44 = 1234.0f;
				}
				if (activePalette && std::fabs(sPreviewAnimationDeltaScale - 1.0f) > 0.0001f) {
					boneForUpload = ScaleMatrixDeltaFromIdentity(boneForUpload, sPreviewAnimationDeltaScale);
				}
				const bool useSingleBoneDebugOffset = sPreviewForceSingleBone >= 0 && std::fabs(sPreviewForceBoneOffset) > 0.0001f;
				const bool useBoneMatrixDebugOffset = sPreviewForceBoneMatrix >= 0 && std::fabs(sPreviewForceBoneOffset) > 0.0001f;
				if (activePalette && useBoneMatrixDebugOffset && i == sPreviewForceBoneMatrix) {
					const float offset = sPreviewForceBoneOffset;
					DirectX::XMStoreFloat4x4(&boneForUpload, DirectX::XMMatrixIdentity());
					boneForUpload._41 += offset;
					if (!sPreviewRowMajorBones) {
						boneForUpload._14 += offset;
					}
					if (kGltfFrameLog && !sLoggedForceBoneMatrixDebug) {
						printf("[Scene] GLB preview force bone matrix debug: bone=%d offset=%.3f syntheticIdentity=1 rowMajorBones=%d translationSlots=%s readProbeMode=%d upload(_14=%.3f _41=%.3f). If this does not move local vertices, normal bone-matrix skinning is not interpreting uploaded palette as expected.\n",
							sPreviewForceBoneMatrix,
							offset,
							sPreviewRowMajorBones ? 1 : 0,
							sPreviewRowMajorBones ? "_41" : "_14+_41",
							sPreviewForceBoneReadProbe,
							boneForUpload._14,
							boneForUpload._41);
						sLoggedForceBoneMatrixDebug = true;
					}
				}
				else if (activePalette && !useSingleBoneDebugOffset && !useBoneMatrixDebugOffset && std::fabs(sPreviewForceBoneOffset) > 0.0001f) {
					const float offset = std::sinf(runtime.animationTime * 3.14159265f * 2.0f) * sPreviewForceBoneOffset;
					const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
					const DirectX::XMMATRIX offsetMatrix = DirectX::XMMatrixTranslation(offset, 0.0f, 0.0f);
					DirectX::XMStoreFloat4x4(&boneForUpload, boneMatrix * offsetMatrix);
				}
				if (activePalette && !useSingleBoneDebugOffset && !useBoneMatrixDebugOffset) {
					ApplyGltfHairSecondaryMotionToBone(state.mesh, item.mSkinIndex, i, runtime.animationTime, boneForUpload);
					ApplyGltfClothSecondaryMotionToBone(state.mesh, item.mSkinIndex, i, instanceDesc.cloth, boneForUpload);
				}
				if (activePalette && useInstanceIk) {
					ApplyDebugIkManualOffsetToBone(state.mesh, item.mSkinIndex, i, boneForUpload);
					ApplyGltfFootIkToBone(state.mesh, item.mSkinIndex, i, instanceDesc.ik, instanceDesc.worldTransform, boneForUpload);
				}
				if (activePalette && useRagdollPose) {
					ApplyGltfRagdollPoseToBone(state.mesh, item.mSkinIndex, i, instanceDesc.ragdoll, boneForUpload);
				}
				if (sPreviewTransposeBoneUpload) {
					const DirectX::XMMATRIX boneMatrix = DirectX::XMLoadFloat4x4(&boneForUpload);
					DirectX::XMStoreFloat4x4(&boneForUpload, DirectX::XMMatrixTranspose(boneMatrix));
				}
				if (i == 255 && sPreviewRowMajorBones) {
					boneForUpload._33 = 3456.0f;
				}
				if (i == 255 && std::fabs(sPreviewForceBoneOffset) > 0.0001f) {
					const float offset = std::sinf(runtime.animationTime * 3.14159265f * 2.0f) * sPreviewForceBoneOffset;
					DirectX::XMStoreFloat4x4(&boneForUpload, DirectX::XMMatrixIdentity());
					boneForUpload._14 = offset;
					boneForUpload._41 = offset;
					if (sPreviewRowMajorBones) {
						boneForUpload._33 = 3456.0f;
					}
					if (sPreviewForceBoneReadProbe > 0 && useBoneMatrixDebugOffset) {
						boneForUpload._24 = static_cast<float>(sPreviewForceBoneMatrix);
						boneForUpload._42 = static_cast<float>(sPreviewForceBoneMatrix);
						boneForUpload._34 = static_cast<float>(sPreviewForceBoneReadProbe);
						boneForUpload._43 = static_cast<float>(sPreviewForceBoneReadProbe);
						boneForUpload._44 = 4567.0f;
					}
					else if (useSingleBoneDebugOffset) {
						boneForUpload._24 = static_cast<float>(sPreviewForceSingleBone);
						boneForUpload._42 = static_cast<float>(sPreviewForceSingleBone);
						boneForUpload._44 = 2345.0f;
					}
					else if (!useBoneMatrixDebugOffset) {
						boneForUpload._44 = 1234.0f;
					}
				}
				if (i == 0) {
					outFirstBone = boneForUpload;
					outCapturedFirstBone = true;
				}
				targetBoneCb->SetMat4(i, &boneForUpload);
			}
		};
		Mat4UniformBufferData* boneCbForDraw = boneCb;
		const bool canUseSharedBoneCb =
			sUseSharedSkinBoneCb &&
			!useAutoGpuSkinProbe &&
			activePalette != nullptr &&
			item.mSkinIndex >= 0 &&
			item.mSkinIndex < static_cast<int>(sharedSkinBoneAddresses.size()) &&
			item.mSkinIndex < static_cast<int>(instanceState.sharedSkinBoneCbs.size()) &&
			instanceState.sharedSkinBoneCbs[item.mSkinIndex] != nullptr &&
			sPreviewForceSingleBone < 0 &&
			sPreviewForceBoneMatrix < 0 &&
			std::fabs(sPreviewForceBoneOffset) <= 0.0001f &&
			sPreviewForceBoneReadProbe == 0 &&
			!sPreviewRowMajorBones &&
			!sPreviewTransposeBoneUpload &&
			!useInstanceIk;
		const LARGE_INTEGER boneUploadPerfStart = BeginGltfPerfTimer();
		const auto uploadBegin=cpuSample ? GltfForwardCpuSample::Clock::now() : GltfForwardCpuSample::Clock::time_point{};
		const bool hasBoneProbe=useAutoGpuSkinProbe || useInstanceIk || sPreviewRowMajorBones || sPreviewTransposeBoneUpload ||
			sPreviewForceSingleBone>=0 || sPreviewForceBoneMatrix>=0 || sPreviewForceBoneReadProbe!=0 ||
			std::fabs(sPreviewForceBoneOffset)>0.0001f;
		const D3D12_GPU_VIRTUAL_ADDRESS rigidIdentityGpuVA=
			GltfForward::CanReuseIdentityPalette(useRigidOpaqueOrder,item.mSkinIndex,activePalette!=nullptr,hasBoneProbe)
			? state.EnsureRigidIdentityBones(identity) : 0;
		D3D12_GPU_VIRTUAL_ADDRESS boneCbGpuVA = rigidIdentityGpuVA;
		FrameUploadAllocation boneUpload;
		if (rigidIdentityGpuVA) {
			if (cpuSample) ++cpuSample->identityPaletteReuses;
		}
		else if (canUseSharedBoneCb) {
			const int sharedSkinIndex = item.mSkinIndex;
			boneCbForDraw = instanceState.sharedSkinBoneCbs[sharedSkinIndex];
			if (!sharedSkinBoneAddresses[sharedSkinIndex]) {
				writeBonePaletteToCb(boneCbForDraw, false, firstBoneForUpload, capturedFirstBoneForUpload);
				sharedSkinBoneAddresses[sharedSkinIndex] = UploadManager::UploadTransientConstants(boneCbForDraw->mData, boneCbForDraw->mByteSize);
				if (cpuSample) ++cpuSample->paletteBuilds;
			}
			boneCbGpuVA = sharedSkinBoneAddresses[sharedSkinIndex];
		}
		else {
			writeBonePaletteToCb(boneCb, useAutoGpuSkinProbe, firstBoneForUpload, capturedFirstBoneForUpload);
			boneUpload = UploadManager::AllocateTransient(boneCb->mByteSize, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
			if (boneUpload) {
				std::memcpy(boneUpload.cpuAddress, boneCb->mData, static_cast<size_t>(boneCb->mByteSize));
				boneCbGpuVA = boneUpload.gpuAddress;
			}
			if (cpuSample) ++cpuSample->paletteBuilds;
		}
		const D3D12_GPU_VIRTUAL_ADDRESS matrixCbGpuVA = state.objectConstantPages.Upload(cb->mData, instanceDesc.tintLinear);
		if (cpuSample) cpuSample->upload+=GltfForwardCpuSample::Clock::now()-uploadBegin;
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::BoneUpload, boneUploadPerfStart);
		if (!matrixCbGpuVA || !boneCbGpuVA) continue;
		if (kGltfFrameLog && useAutoGpuSkinProbe && !sLoggedBoneUploadProbe) {
			float uploadedFirstBone[16] = {};
			const bool uploadReadOk = static_cast<bool>(boneUpload);
			if (uploadReadOk) std::memcpy(uploadedFirstBone, boneUpload.cpuAddress, sizeof(uploadedFirstBone));
			DirectX::XMFLOAT4 firstVertexBones = {};
			DirectX::XMFLOAT4 firstVertexWeights = {};
			float firstVertexWeightSum = 0.0f;
			if (sub->mVertexData && sub->mVertexCount > 0) {
				firstVertexBones = sub->mVertexData[0].mBone;
				firstVertexWeights = sub->mVertexData[0].mWeights;
				firstVertexWeightSum =
					firstVertexWeights.x +
					firstVertexWeights.y +
					firstVertexWeights.z +
					firstVertexWeights.w;
			}
			printf("[Scene] GLB preview bone upload probe: item=%zu/%zu itemSubmesh=%d skin=%d vertexSize=%zu firstVertexBones=(%.3f,%.3f,%.3f,%.3f) firstVertexWeights=(%.3f,%.3f,%.3f,%.3f) firstWeightSum=%.3f capturedBone0=%d cpu(_14=%.3f _41=%.3f _44=%.3f raw3=%.3f raw12=%.3f raw15=%.3f) uploadRead=%d upload(raw3=%.3f raw12=%.3f raw15=%.3f) root0=0x%llX root1=0x%llX root1Aligned256=%d resourceBytes=%llu rootSig=%p pso=%p cmd=%p perItemCb=1\n",
				previewItemIndex,
				previewItemCount,
				item.mSubMeshIndex,
				item.mSkinIndex,
				sizeof(SkinedMeshVertexData),
				firstVertexBones.x,
				firstVertexBones.y,
				firstVertexBones.z,
				firstVertexBones.w,
				firstVertexWeights.x,
				firstVertexWeights.y,
				firstVertexWeights.z,
				firstVertexWeights.w,
				firstVertexWeightSum,
				capturedFirstBoneForUpload ? 1 : 0,
				firstBoneForUpload._14,
				firstBoneForUpload._41,
				firstBoneForUpload._44,
				boneCb->mData[3],
				boneCb->mData[12],
				boneCb->mData[15],
				uploadReadOk ? 1 : 0,
				uploadedFirstBone[3],
				uploadedFirstBone[12],
				uploadedFirstBone[15],
				static_cast<unsigned long long>(matrixCbGpuVA),
				static_cast<unsigned long long>(boneCbGpuVA),
				((static_cast<unsigned long long>(boneCbGpuVA) & 255ull) == 0ull) ? 1 : 0,
				static_cast<unsigned long long>(boneCb->mByteSize),
				Material::mRootSignature,
				itemMaterial->mPipelineState,
				cmd);
			sLoggedBoneUploadProbe = true;
		}
		const LARGE_INTEGER drawSubmitPerfStart = BeginGltfPerfTimer();
		const auto submitBegin=cpuSample ? GltfForwardCpuSample::Clock::now() : GltfForwardCpuSample::Clock::time_point{};
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(cmd, 0, matrixCbGpuVA);
			ctx.commandStateCache->SetRootConstantBufferView(cmd, 1, boneCbGpuVA);
		}
		else {
			cmd->SetGraphicsRootConstantBufferView(0, matrixCbGpuVA);
			cmd->SetGraphicsRootConstantBufferView(1, boneCbGpuVA);
		}
		if (cuts && cuts->items[previewItemIndex].replaced) {
			cuts->Draw(cmd, previewItemIndex);
		} else if (virtualDraw) {
			const Ivg::LegacyGeometryScope fallback(cmd,*virtualDraw);
			sub->Render(cmd,morphDraw == SubmittedMorphDraw::UseImmutableBase);
		} else sub->Render(cmd,morphDraw == SubmittedMorphDraw::UseImmutableBase);
		if (cpuSample) {
			++cpuSample->fallbackSubmissions;
			cpuSample->submit+=GltfForwardCpuSample::Clock::now()-submitBegin;
		}
		EndGltfPerfTimer(sGltfPerfStats, GltfPerfSegment::DrawSubmit, drawSubmitPerfStart);
	}
	if (IsGltfPerfBreakdownEnabled()) {
		LARGE_INTEGER gltfTotalEnd = {};
		QueryPerformanceCounter(&gltfTotalEnd);
		sGltfPerfStats.EndSample(gltfTotalStart, gltfTotalEnd, static_cast<double>(DebugSetting_PerfIntervalSeconds()));
	}
}
