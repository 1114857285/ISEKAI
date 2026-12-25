/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "PrimitiveMeshFactory.h"
#include "RenderScene.h"

#include <array>
#include <cstddef>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

struct RenderFrameContext;
struct ShadowRenderContext;
struct PrimitiveInstanceData;
namespace StaticWorldGpuBatch { struct Frame; struct Bin; }
class TransparentDrawQueue;

struct PrimitiveRendererLightingResources {
	ID3D12Resource* diffuseIrradianceCubeMap = nullptr;
	ID3D12Resource* prefilteredColorCubeMap = nullptr;
	ID3D12Resource* brdfLut = nullptr;
};

struct PrimitiveModelMaterialDesc {
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
};

struct PrimitiveRendererStats {
	bool enabled = false;
	size_t submissions = 0;
	size_t visibleSubmissions = 0;
	size_t drawCalls = 0;
	size_t instancedDrawCalls = 0;
	size_t instancedItems = 0;
	size_t instanceBufferBytes = 0;
	size_t meshCount = 0;
	size_t modelTextureCount = 0;
	size_t vertexCount = 0;
	size_t indexCount = 0;
	size_t vertexBufferBytes = 0;
	size_t indexBufferBytes = 0;
	size_t textureBytes = 0;
	bool ready = false;
};

struct PrimitiveDirectInstanceDesc {
	// Direct-instance batches are usually homogeneous, but animated modular
	// characters can mix authored primitive silhouettes (cube body, cylindrical
	// grips, wedge limbs and faceted tips). The caller still groups by kind before
	// issuing DrawPrimitiveInstances.
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT4X4 world = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
	float roughness = 0.78f;
	float metallic = 0.0f;
	float alpha = 1.0f;
	float textureTiling = 1.0f;
	uint32_t materialFlags = 0;
	uint32_t entityId = 0;
	uint32_t partId = 0;
	DirectX::XMFLOAT4 surfaceStain = { 0.0f, 0.0f, 0.0f, 0.0f };
};

struct PrimitiveDirectRayHit {
	uint32_t entityId = 0;
	uint32_t partId = 0;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	float distance = 0.0f;
};

// Fur is a presentation-only second draw of the same animated cube. Its
// authoring data is separate from the ordinary direct-instance contract.
enum class PrimitiveFurMask : uint8_t { Full, Face, Muzzle };
inline constexpr size_t kPrimitiveFurInstanceBudget = 64;
struct PrimitiveFurInstanceDesc {
	PrimitiveDirectInstanceDesc primitive;
	float lengthMeters = 0.025f;
	float density = 0.85f;
	PrimitiveFurMask mask = PrimitiveFurMask::Full;
};

class PrimitiveRenderer {
public:
	bool Init(ID3D12GraphicsCommandList* cmd, const PrimitiveRendererLightingResources& lightingResources = PrimitiveRendererLightingResources{});
	bool IsReady() const;
	// Compile the actual scene's fur permutation during loading, before the
	// first near furred actor can introduce a shader/driver stall while playing.
	bool PrepareFurPipeline(const ForwardRenderTargetLayout& layout);
	bool PrepareCharacterAtlas(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& material);
	bool RegisterModelMesh(ID3D12GraphicsCommandList* cmd, RenderAssetHandle asset, const PrimitiveMeshData& mesh, const PrimitiveModelMaterialDesc& material = PrimitiveModelMaterialDesc{});
	bool HasModelMesh(RenderAssetHandle asset) const;
	bool GetPrimitiveLocalBounds(PrimitiveMeshKind kind, DirectX::XMFLOAT3& center, DirectX::XMFLOAT3& extent) const;
	bool GetRigidModelLocalBounds(RenderAssetHandle asset, DirectX::XMFLOAT3& center, DirectX::XMFLOAT3& extent) const;
	// Fixed topology, deformed vertices for the current frame only. When no
	// vertices are supplied this frame, all passes use the registered base mesh.
	bool UpdateModelMeshVertices(RenderAssetHandle asset, const std::vector<PrimitiveMeshVertex>& vertices);
	void Draw(const RenderFrameContext& ctx, const std::vector<RenderSubmission>& submissions,
		size_t omitFirst = 0, const std::vector<uint8_t>* omitMask = nullptr);
	size_t DrawPrimitiveInstances(
		const RenderFrameContext& ctx,
		PrimitiveMeshKind kind,
		const PrimitiveDirectInstanceDesc* instances,
		size_t instanceCount,
		const PrimitiveRenderDesc& material = PrimitiveRenderDesc{}, uint32_t cameraNearKeepEntity = 0,
		TransparentDrawQueue* cameraNearQueue = nullptr, bool includeFollowedActorInNearCoverage = false);
	bool PrepareGpuPrimitiveInstances(ID3D12GraphicsCommandList* cmd, DXGI_FORMAT color, DXGI_FORMAT depth,
		DXGI_FORMAT indirect, const PrimitiveRenderDesc& material, uint32_t& baseFlags);
	// Preserve the existing instance ABI and PBR defaults for immutable items.
	// Zero means do not remove this submission from the old path.
	uint32_t PackImmutableDefaultMaterial(const RenderSubmission& source, PrimitiveInstanceData& out) const;
	uint32_t PrimitiveIndexCount(PrimitiveMeshKind kind) const;
	// Optional opaque programs share the canonical instance layout and root
	// constants. The caller owns the registered PSO. An absent PS writes depth only.
	ID3D12PipelineState* CreateOpaqueBatchPso(DXGI_FORMAT color, DXGI_FORMAT depth,
		D3D12_SHADER_BYTECODE vertex, D3D12_SHADER_BYTECODE pixel = {}, DXGI_FORMAT auxiliary = DXGI_FORMAT_UNKNOWN);
	bool DrawStaticGpuBatches(const RenderFrameContext&, const StaticWorldGpuBatch::Frame&,
		ID3D12CommandSignature*, const std::vector<StaticWorldGpuBatch::Bin>&, const std::vector<PrimitiveMeshKind>&,
		const PrimitiveRenderDesc* characterMaterial = nullptr, ID3D12PipelineState* opaque = nullptr, bool depthOnly = false,
		D3D12_CPU_DESCRIPTOR_HANDLE auxiliary = {}, const D3D12_CPU_DESCRIPTOR_HANDLE* targets = nullptr, UINT targetCount = 0,
		bool frontCube = false);
	// AI_NAV_CROWN_DEFERRED. The G-buffer pass of the canonical instance
	// stream writes `count` targets; the lighting pass is one fullscreen
	// triangle with the same root signature, frame constants, IBL and shadow
	// map, its own constants at b1 and `count` textures in slots t3.. .
	ID3D12PipelineState* CreateGBufferBatchPso(const DXGI_FORMAT* targets, UINT count, DXGI_FORMAT depth,
		D3D12_SHADER_BYTECODE vertex, D3D12_SHADER_BYTECODE pixel);
	ID3D12PipelineState* CreateFullscreenPso(DXGI_FORMAT color, D3D12_SHADER_BYTECODE vertex, D3D12_SHADER_BYTECODE pixel);
	bool DrawFullscreenLighting(const RenderFrameContext&, ID3D12PipelineState*, D3D12_GPU_VIRTUAL_ADDRESS constants,
		ID3D12Resource* const* textures, const DXGI_FORMAT* formats, UINT count);
	bool DrawStaticGpuShadows(const ShadowRenderContext&, const StaticWorldGpuBatch::Frame&,
		ID3D12CommandSignature*, const std::vector<StaticWorldGpuBatch::Bin>&, const std::vector<PrimitiveMeshKind>&);
	size_t DrawGpuPrimitiveInstances(const RenderFrameContext& ctx, PrimitiveMeshKind kind,
		const D3D12_VERTEX_BUFFER_VIEW& view, uint32_t count, const PrimitiveRenderDesc& material, bool dynamicReceiver = true);
	size_t DrawGpuPrimitiveInstanceShadows(const ShadowRenderContext& ctx, PrimitiveMeshKind kind,
		const D3D12_VERTEX_BUFFER_VIEW& view, uint32_t count);
	// The prepared range belongs to the current recording frame and can be bound by each cascade.
	bool PrepareDirectPrimitiveInstanceShadowView(PrimitiveMeshKind kind,
		const PrimitiveDirectInstanceDesc* instances, size_t count, D3D12_VERTEX_BUFFER_VIEW& view,
		uint32_t& opaqueCount);
	size_t DrawDirectPrimitiveInstanceShadows(const ShadowRenderContext& ctx, PrimitiveMeshKind kind,
		const PrimitiveDirectInstanceDesc* instances, size_t count);
	// Capture diagnostics only. The caller supplies a successfully submitted
	// batch, normalized world-space direction and an initial distance bound.
	// This checks indexed geometry, not material clipping or GPU depth order.
	static void TraceSubmittedDirectInstances(const PrimitiveDirectInstanceDesc* instances, size_t count,
		const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, PrimitiveDirectRayHit& nearest);
	// Pass the nearest cubes first. Reuses the opaque forward HDR/depth targets;
	// only covered hairs replace their depth, scene color and indirect lighting.
	size_t DrawFurInstances(const RenderFrameContext& ctx, const PrimitiveFurInstanceDesc* instances, size_t instanceCount);
	void DrawIdTargets(
		const RenderFrameContext& ctx,
		const std::vector<RenderSubmission>& submissions,
		D3D12_CPU_DESCRIPTOR_HANDLE objectIdRtv,
		D3D12_CPU_DESCRIPTOR_HANDLE materialIdRtv,
		DXGI_FORMAT objectIdFormat,
		DXGI_FORMAT materialIdFormat);
	size_t DrawShadow(const ShadowRenderContext& ctx, const std::vector<RenderSubmission>& submissions);
	void Shutdown();

	PrimitiveRendererStats GetLastStats() const { return mLastStats; }

private:
	struct PrimitiveGpuMesh {
		PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
		ID3D12Resource* vertexBuffer = nullptr;
		ID3D12Resource* indexBuffer = nullptr;
		D3D12_VERTEX_BUFFER_VIEW vertexView = {};
		D3D12_INDEX_BUFFER_VIEW indexView = {};
		// Optional position-only view into the same allocation for closed fracture hulls.
		D3D12_VERTEX_BUFFER_VIEW hullVertices = {};
		D3D12_INDEX_BUFFER_VIEW hullIndices = {};
		// AI_NAV_CROWN_FRONT_FACES: the first three colour quads, then 18
		// degenerate indices (same count as the cube, so arguments and bins
		// shared with the shadow passes stay valid).
		D3D12_INDEX_BUFFER_VIEW frontIndices = {};
		UINT vertexCount = 0;
		UINT indexCount = 0;
		size_t vertexBytes = 0;
		size_t indexBytes = 0;
		DirectX::XMFLOAT3 localCenter{}, localHalfExtents{};
		bool ready = false;
	};

	struct ModelGpuSubmesh {
		UINT startIndex = 0;
		UINT indexCount = 0;
		DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		size_t baseColorTextureIndex = static_cast<size_t>(-1);
		size_t normalTextureIndex = static_cast<size_t>(-1);
		size_t roughnessTextureIndex = static_cast<size_t>(-1);
		size_t metallicTextureIndex = static_cast<size_t>(-1);
		size_t aoTextureIndex = static_cast<size_t>(-1);
		size_t emissiveTextureIndex = static_cast<size_t>(-1);
		bool clampTextureUv = false;
		DirectX::XMFLOAT4 textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
	};

	struct ModelGpuMesh {
		RenderAssetHandle asset = {};
		DirectX::XMFLOAT3 localCenter{}, localHalfExtents{};
		bool localBoundsValid = false;
		ID3D12Resource* vertexBuffer = nullptr;
		ID3D12Resource* indexBuffer = nullptr;
		D3D12_VERTEX_BUFFER_VIEW vertexView = {};
		D3D12_VERTEX_BUFFER_VIEW deformedVertexView = {};
		uint64_t deformationFrame = 0;
		const D3D12_VERTEX_BUFFER_VIEW& VertexViewForFrame(uint64_t serial) const {
			return deformedVertexView.BufferLocation && deformationFrame == serial
				? deformedVertexView : vertexView;
		}
		D3D12_INDEX_BUFFER_VIEW indexView = {};
		UINT vertexCount = 0;
		UINT indexCount = 0;
		size_t vertexBytes = 0;
		size_t indexBytes = 0;
		size_t baseColorTextureIndex = static_cast<size_t>(-1);
		size_t normalTextureIndex = static_cast<size_t>(-1);
		size_t roughnessTextureIndex = static_cast<size_t>(-1);
		size_t metallicTextureIndex = static_cast<size_t>(-1);
		size_t aoTextureIndex = static_cast<size_t>(-1);
		size_t emissiveTextureIndex = static_cast<size_t>(-1);
		std::vector<ModelGpuSubmesh> submeshes;
		PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
		PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
		bool ready = false;
	};

	struct ModelGpuTexture {
		std::wstring sourcePath;
		ID3D12Resource* texture = nullptr;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		size_t bytes = 0;
		bool ready = false;
	};

	struct MaterialTextureSetKey {
		size_t baseColor = static_cast<size_t>(-1);
		size_t normal = static_cast<size_t>(-1);
		size_t roughness = static_cast<size_t>(-1);
		size_t metallic = static_cast<size_t>(-1);
		size_t ao = static_cast<size_t>(-1);
		size_t emissive = static_cast<size_t>(-1);
	};

	struct MaterialTextureSet {
		MaterialTextureSetKey key = {};
		ID3D12DescriptorHeap* srvHeap = nullptr;
		bool ready = false;
	};

	bool UploadMesh(ID3D12GraphicsCommandList* cmd, PrimitiveMeshKind kind);
	const PrimitiveGpuMesh* FindMesh(PrimitiveMeshKind kind) const;
	const ModelGpuMesh* FindModelMesh(RenderAssetHandle asset) const;
	size_t FindModelTexture(const std::wstring& sourcePath) const;
	size_t GetOrCreateModelTexture(ID3D12GraphicsCommandList* cmd, const std::wstring& sourcePath);
	MaterialTextureSetKey ResolveMaterialTextureKey(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& desc, const ModelGpuMesh* mesh = nullptr);
	MaterialTextureSetKey ResolveMaterialTextureKeyFromDefaults(
		ID3D12GraphicsCommandList* cmd,
		const PrimitiveRenderDesc& desc,
		size_t baseColor,
		size_t normal,
		size_t roughness,
		size_t metallic,
		size_t ao,
		size_t emissive,
		bool requireExplicitOverride = false);
	size_t ResolveMaterialTextureSet(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& desc, const ModelGpuMesh* mesh = nullptr);
	size_t ResolveMaterialTextureSet(const MaterialTextureSetKey& key);
	bool IsTextureReady(size_t textureIndex) const;
	uint32_t MaterialFlagsForTextureSet(uint32_t baseFlags, size_t textureSetIndex) const;
	bool CreateDefaultTexture(ID3D12GraphicsCommandList* cmd);
	ID3D12DescriptorHeap* GetFrameMaterialTextureSetHeap(const RenderFrameContext& ctx, size_t textureSetIndex);
	bool EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat = DXGI_FORMAT_UNKNOWN);
	bool EnsureInstancedPipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat = DXGI_FORMAT_UNKNOWN);
	bool EnsureCameraNearBlendPipeline(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat);
	size_t SubmitDirectInstanceView(const RenderFrameContext& ctx, const PrimitiveGpuMesh& mesh,
		ID3D12PipelineState* pipeline, size_t textureSet, const D3D12_VERTEX_BUFFER_VIEW& instanceView,
		size_t count, bool dynamicReceiver);
	size_t DrawDirectInstances(const RenderFrameContext& ctx, PrimitiveMeshKind kind,
		const PrimitiveDirectInstanceDesc* instances, size_t instanceCount, const PrimitiveRenderDesc& material,
		uint32_t cameraNearKeepEntity, TransparentDrawQueue* cameraNearQueue, bool cameraNearTransition,
		bool includeFollowedActorInNearCoverage);
	bool EnsureFurPipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat);
	bool EnsureIdPipelineState(DXGI_FORMAT objectIdFormat, DXGI_FORMAT materialIdFormat, DXGI_FORMAT depthFormat);
	bool EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias);
	bool EnsureShadowInstancedPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias);
	struct DirectInstanceUploadFrame {
		ID3D12Resource* resource = nullptr;
		void* mapped = nullptr;
		size_t capacity = 0;
		size_t cursor = 0;
		unsigned long long frameSerial = (std::numeric_limits<unsigned long long>::max)();
	};
	bool AcquireDirectInstanceUploadRange(
		size_t requiredBytes,
		DirectInstanceUploadFrame*& outFrame,
		size_t& outOffset,
		size_t alignment = 16u);
	void ReleasePipelineState();
	void ReleaseShadowPipelineState();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	ID3D12PipelineState* mInstancedPipelineState = nullptr;
	ID3D12PipelineState* mCameraNearBlendPipeline = nullptr;
	ID3D12PipelineState* mFurPipelineState = nullptr;
	ID3D12PipelineState* mIdPipelineState = nullptr;
	ID3D12RootSignature* mShadowRootSignature = nullptr;
	ID3D12PipelineState* mShadowPipelineState = nullptr;
	ID3D12PipelineState* mShadowInstancedPipelineState = nullptr;
	ID3D12Resource* mDefaultWhiteTexture = nullptr;
	ID3D12Resource* mDefaultNormalTexture = nullptr;
	ID3D12Resource* mDefaultRoughnessTexture = nullptr;
	ID3D12Resource* mDefaultMetallicTexture = nullptr;
	ID3D12Resource* mDefaultAoTexture = nullptr;
	ID3D12Resource* mDefaultEmissiveTexture = nullptr;
	ID3D12DescriptorHeap* mDefaultMaterialTextureHeap = nullptr;
	std::unordered_map<ID3D12DescriptorHeap*, ID3D12DescriptorHeap*> mFrameMaterialTables;
	ID3D12Resource* mFrameMaterialShadowMap = nullptr;
	uint64_t mMaterialRecordingSerial = 0;
	PrimitiveRendererLightingResources mLightingResources = {};
	std::vector<DirectInstanceUploadFrame> mDirectInstanceUploadFrames;
	ForwardRenderTargetLayout mPsoTargetLayout = {};
	ForwardRenderTargetLayout mInstancedPsoTargetLayout = {};
	ForwardRenderTargetLayout mCameraNearBlendTargetLayout = {};
	bool mCameraNearBlendAttempted = false;
	ForwardRenderTargetLayout mFurPsoTargetLayout = {};
	bool mFurPsoAttempted = false;
	DXGI_FORMAT mIdPsoObjectIdFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mIdPsoMaterialIdFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mIdPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mShadowInstancedPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	int mShadowDepthBias = 0;
	int mShadowInstancedDepthBias = 0;
	float mShadowSlopeScaledDepthBias = 0.0f;
	float mShadowInstancedSlopeScaledDepthBias = 0.0f;
	std::array<PrimitiveGpuMesh, kPrimitiveMeshKindCount> mMeshes = {};
	std::vector<ModelGpuMesh> mModelMeshes;
	std::vector<ModelGpuTexture> mModelTextures;
	std::vector<MaterialTextureSet> mMaterialTextureSets;
	PrimitiveRendererStats mLastStats = {};
};
