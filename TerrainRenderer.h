/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "TerrainAsset.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <wrl/client.h>

struct RenderFrameContext;
struct ShadowRenderContext;

struct TerrainRendererLightingResources {
	ID3D12Resource* diffuseIrradianceCubeMap = nullptr;
	ID3D12Resource* prefilteredColorCubeMap = nullptr;
	ID3D12Resource* brdfLut = nullptr;
};

// Optional colour-only detail for painted stone-road vertices, in world metres.
// A zero stone size keeps the existing vertex material unchanged.
struct TerrainVertexRoadDetail {
	float fadeStartX = 0.0f;
	float fadeLength = 0.0f;
	float stoneWidth = 0.0f;
	float stoneDepth = 0.0f;
	bool townGround = false;
};

struct TerrainRendererStats {
	bool enabled = false;
	bool ready = false;
	bool loadedFromFile = false;
	size_t drawCalls = 0;
	size_t vertexCount = 0;
	size_t indexCount = 0;
	size_t vertexBufferBytes = 0;
	size_t indexBufferBytes = 0;
	size_t chunkCount = 0;
	size_t visibleChunkCount = 0;
	size_t culledChunkCount = 0;
	size_t drawnIndexCount = 0;
	size_t chunkIndexCount = 0;
	size_t lodDrawCalls[3] = {};
	size_t lodIndexCount[3] = {};
	bool chunkCullingEnabled = true;
	bool lodEnabled = true;
	bool layerTexturesEnabled = true;
	bool gpuMipsEnabled = true;
	size_t layerTextureCount = 0;
	size_t layerTextureLoadedCount = 0;
	size_t layerTextureProceduralCount = 0;
	size_t layerTextureGpuMipCount = 0;
	size_t layerTextureGpuBytes = 0;
	TerrainAssetStats asset = {};
	TerrainLayerDesc layers[4] = {};
};

struct TerrainChunkDebugInfo {
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.0f, 0.0f, 0.0f };
	uint32_t lod = 0;
	bool visible = false;
};

struct TerrainShadowSubmissionStats {
	std::size_t chunks{};
	std::uint64_t indices{};
	std::uint32_t lod{};
	bool culling{};
	bool coalesced{};
};

class TerrainRenderer {
public:
	enum class ChunkSide { All, LowX, HighX };
	enum class PinnedMaterials { VertexLayers, AuthoredPbr, AuthoredPbrStochasticPasture };
	enum class PreparationStep { Pending, Ready, Failed };

	bool Init(ID3D12GraphicsCommandList* cmd, const TerrainRendererLightingResources& lightingResources, const wchar_t* assetPath = L"Res/Terrain/Default.dxterrain",
		const TerrainAsset* pinnedWalkable = nullptr, DirectX::XMFLOAT2 walkableCenterXZ = {}, uint32_t walkableSplitColumn = 0,
		TerrainVertexRoadDetail vertexRoadDetail = {}, PinnedMaterials pinnedMaterials = PinnedMaterials::VertexLayers,
		bool deferAuthoredPbrUploads = false, bool allowMistbankForwardExperiments = false);
	// For a fresh staged PBR renderer: keep it unpublished until Ready.
	// Each advance records one used texture slot, or finalizes the mesh.
	PreparationStep AdvanceAuthoredPbrUploads(ID3D12GraphicsCommandList* cmd);
	PreparationStep AdvanceAuthoredPbrForwardPipeline(const ForwardRenderTargetLayout& layout);
	bool LoadOrCreate(ID3D12GraphicsCommandList* cmd, const wchar_t* assetPath);
	bool UpdateAsset(ID3D12GraphicsCommandList* cmd, const TerrainAsset& asset);
	bool UpdateAssetSourceOnly(const TerrainAsset& asset);
	bool IsReady() const;
	bool PrepareForwardPipeline(const ForwardRenderTargetLayout& layout) {
		return (layout.count == 1 || layout.count == 2) && IsReady() &&
			EnsurePipelineState(layout.formats[0], layout.depthFormat, layout.formats[1]);
	}
	void Draw(const RenderFrameContext& ctx, ChunkSide side = ChunkSide::All);
	bool PrepareDeferred(const RenderFrameContext& ctx);
	// Acquires both pipelines and the matching SRV heap before writing depth.
	// False leaves the normal forward path available; true may cull all chunks.
	bool DrawDeferredGeometry(const RenderFrameContext& ctx,
		const std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 5>& targets,
		const std::array<ID3D12Resource*, 5>& textures, ChunkSide side = ChunkSide::All);
	// True only when this pass records its fullscreen draw.
	bool DrawDeferredLighting(const RenderFrameContext& ctx);
	size_t DrawShadow(const ShadowRenderContext& ctx, ChunkSide side = ChunkSide::All,
		bool coalesceFullLod0 = false, TerrainShadowSubmissionStats* stats = nullptr);
	void Shutdown();

	const TerrainAsset& GetAsset() const { return mAsset; }
	const TerrainCookedMesh& GetCookedMesh() const { return mCookedMesh; }
	const TerrainRendererStats& GetLastStats() const { return mLastStats; }
	const std::vector<TerrainChunkDebugInfo>& GetChunkDebugInfo() const { return mChunkDebugInfo; }

private:
	struct TerrainChunkRange {
		uint32_t startIndex = 0;
		uint32_t indexCount = 0;
	};

	struct TerrainChunk {
		DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 halfExtents = { 0.0f, 0.0f, 0.0f };
		TerrainChunkRange lod[3] = {};
		uint8_t exactLayerMask = 0x0f;
		bool highX = false;
	};

	struct TerrainLayerTexture {
		std::string sourcePath;
		ID3D12Resource* resource = nullptr;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		size_t bytes = 0;
		bool loadedFromFile = false;
		bool procedural = false;
		bool gpuMips = false;
	};

	enum TerrainLayerTextureSlot : uint32_t {
		LayerTextureBaseColor = 0,
		LayerTextureNormal = 1,
		LayerTextureOrm = 2,
		LayerTextureHeight = 3,
		LayerTextureSlotCount = 4
	};
	bool UsesAuthoredPbr() const { return mPinnedWalkable && mPinnedMaterials != PinnedMaterials::VertexLayers; }
	const wchar_t* AuthoredPbrPixelShader() const {
		if (mExactLayerMask) return L"Res/terrain_authored_pbr_pasture_exact_ps.hlsl";
		if (mSoftShadowGather) return L"Res/terrain_authored_pbr_pasture_gather_ps.hlsl";
		return mPinnedMaterials == PinnedMaterials::AuthoredPbrStochasticPasture ?
			L"Res/terrain_authored_pbr_pasture_ps.hlsl" : L"Res/terrain_authored_pbr_ps.hlsl";
	}
	void DisableExactLayerMask(const char* reason);
	void DisableSoftShadowGather(const char* reason);
	const wchar_t* MaterialPixelShader() const;
	bool UsesLayerTexture(uint32_t slot) const { return !mPinnedWalkable || (UsesAuthoredPbr() && slot != LayerTextureHeight); }

	bool UploadCookedMesh(ID3D12GraphicsCommandList* cmd);
	void BuildChunksAndIndices();
	void FillBaseStats(bool ready);
	bool EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat = DXGI_FORMAT_UNKNOWN);
	bool EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias);
	bool EnsureIblDescriptorHeap();
	ID3D12DescriptorHeap* CreateIblDescriptorHeap(ID3D12Resource* shadowMap) const;
	ID3D12DescriptorHeap* GetForwardDescriptorHeap(ID3D12Resource* shadowMap);
	void ReleaseMaterialDescriptorHeaps();
	bool EnsureDeferredLightingHeap(const RenderFrameContext& ctx, const std::array<ID3D12Resource*, 5>& textures);
	bool EnsureLayerTextures(ID3D12GraphicsCommandList* cmd, bool& outChanged);
	bool EnsureLayerTexture(ID3D12GraphicsCommandList* cmd, uint32_t layerIndex, uint32_t slot, bool& outChanged);
	bool PrepareAssetMesh(const TerrainAsset& asset);
	bool FinishAssetUpload(ID3D12GraphicsCommandList* cmd);
	void ReleasePipelineState();
	void ReleaseDeferredPipelineStates();
	void ReleaseDeferredLightingHeap();
	struct DrawConstants {
		D3D12_GPU_VIRTUAL_ADDRESS frame = 0;
		D3D12_GPU_VIRTUAL_ADDRESS object = 0;
		explicit operator bool() const { return frame && object; }
	};
	DrawConstants PrepareDrawConstants(const RenderFrameContext& ctx);
	void BindDrawGeometry(const RenderFrameContext& ctx, ID3D12PipelineState* pso,
		ID3D12DescriptorHeap* heap, const DrawConstants& constants);
	void DrawVisibleChunks(const RenderFrameContext& ctx, ChunkSide side);
	void ReleaseShadowPipelineState();
	void ReleaseMesh();
	void ReleaseLayerTextures();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	ID3D12RootSignature* mDeferredLightingRoot = nullptr;
	ID3D12PipelineState* mDeferredGeometryPso = nullptr;
	ID3D12PipelineState* mDeferredLightingPso = nullptr;
	ID3D12DescriptorHeap* mDeferredLightingSrvHeap = nullptr;
	std::array<ID3D12Resource*, 5> mDeferredTextures = {};
	ID3D12Resource* mDeferredShadowMap = nullptr;
	DrawConstants mDeferredDrawConstants;
	uint64_t mDeferredGeometryRecordingSerial = 0;
	ForwardRenderTargetLayout mDeferredLayout = {};
	bool mDeferredAttempted = false;
	ID3D12RootSignature* mShadowRootSignature = nullptr;
	ID3D12PipelineState* mShadowPipelineState = nullptr;
	ID3D12Resource* mShadowObjectConstantBuffer = nullptr;
	ID3D12Resource* mVertexBuffer = nullptr;
	ID3D12Resource* mIndexBuffer = nullptr;
	ID3D12DescriptorHeap* mIblSrvHeap = nullptr;
	ID3D12DescriptorHeap* mForwardShadowSrvHeap = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> mForwardShadowMap;
	D3D12_VERTEX_BUFFER_VIEW mVertexView = {};
	D3D12_INDEX_BUFFER_VIEW mIndexView = {};
	TerrainRendererLightingResources mLightingResources = {};
	TerrainAsset mAsset = {};
	bool mPinnedWalkable = false;
	PinnedMaterials mPinnedMaterials = PinnedMaterials::VertexLayers;
	bool mPreparingAuthoredPbr = false;
	bool mExactLayerMask = false;
	bool mExactLayerMaskReported = false;
	bool mSoftShadowGather = false;
	bool mReportMistbankShadowFilter = false;
	bool mStaticViewCull = false;
	bool mStaticViewCullReported = false;
	uint32_t mPreparationTexture = 0;
	DirectX::XMFLOAT2 mWalkableCenterXZ = {};
	uint32_t mWalkableSplitColumn = 0;
	TerrainVertexRoadDetail mVertexRoadDetail = {};
	TerrainCookedMesh mCookedMesh = {};
	TerrainLayerTexture mLayerTextures[4][LayerTextureSlotCount] = {};
	std::vector<uint32_t> mChunkIndices;
	std::vector<TerrainChunk> mChunks;
	std::uint32_t mExactWholeShadowLod0Indices{};
	std::vector<TerrainChunkDebugInfo> mChunkDebugInfo;
	TerrainRendererStats mLastStats = {};
	ForwardRenderTargetLayout mPsoTargetLayout = {};
	DXGI_FORMAT mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	int mShadowDepthBias = 0;
	float mShadowSlopeScaledDepthBias = 0.0f;
};
