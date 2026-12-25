/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "EffectsSystem.h"

#include <array>
#include <vector>

struct RenderFrameContext;

class EffectsRenderer {
public:
	// One GPU instance describes a complete billboard, ribbon segment, or mesh
	// proxy. The vertex shader expands it with SV_VertexID, replacing the old
	// six-to-thirty-six CPU vertices per particle.
	struct EffectInstance {
		DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 axisRight = { 1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 axisUp = { 0.0f, 1.0f, 0.0f };
		DirectX::XMFLOAT3 axisForward = { 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT4 drawParams = { 0.0f, 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT4 colorEnd = { 1.0f, 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT4 params = { 0.0f, 1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 params2 = { 0.0f, 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 params3 = { 0.0f, 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 params4 = { 0.0f, 1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 params5 = { 0.0f, 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 params6 = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	bool Init();
	enum class BattlefieldPrepareStep { Pending, Ready, Fallback };
	// Called on the normal graphics command list during visible arena loading.
	// Compiles the actual draw format and uploads at most one warm texture per
	// call. Does not submit particles, modify their clock, or draw a proxy.
	BattlefieldPrepareStep PrepareBattlefieldStep(ID3D12GraphicsCommandList* cmd,
		DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, size_t& textureCursor);
	// Same preparation for synchronous field admission (no progressive loading screen).
	bool PrepareBattlefield(ID3D12GraphicsCommandList* cmd, DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat);
	void Draw(const RenderFrameContext& ctx, const EffectsSystem& effects);
	void Shutdown();

	size_t GetVertexBufferBytes() const { return mVertexBufferBytes; }
	size_t GetLastVertexCount() const { return mLastVertexCount; }
	bool DidBufferGrowLastFrame() const { return mBufferGrewLastFrame; }
	bool DidUseGpuDrivenLastFrame() const { return mGpuDrivenLastFrame; }
	bool DidUseGpuIndirectLastFrame() const { return mGpuIndirectLastFrame; }
	size_t GetLastSourceMeshTriangles() const { return mLastSourceMeshTriangles; }
	size_t GetLastSourceSprites() const { return mLastSourceSprites; }

private:
	struct InstanceDrawRanges {
		size_t additiveQuadStart = 0;
		size_t additiveQuadCount = 0;
		size_t additiveMeshStart = 0;
		size_t additiveMeshCount = 0;
		size_t alphaQuadStart = 0;
		size_t alphaQuadCount = 0;
		size_t alphaMeshStart = 0;
		size_t alphaMeshCount = 0;
	};
	struct RibbonSegmentScratch {
		const EffectParticle* particle = nullptr;
		const EffectParticle* nextParticle = nullptr;
		float depth = 0.0f;
		float normalizedAge = 0.0f;
		VfxSortMode sortMode = VfxSortMode::DepthBackToFront;
	};

	bool EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat);
	bool EnsureTextureAtlas(ID3D12GraphicsCommandList* cmd);
	bool EnsureExtraTextureSlot(ID3D12GraphicsCommandList* cmd, uint32_t textureSlot);
	void EnsureRequiredExtraTextures(ID3D12GraphicsCommandList* cmd);
	bool EnsureGpuDrivenPipeline();
	bool EnsureGpuDrivenBuffers(size_t instanceCount);
	bool DispatchGpuDrivenCull(const RenderFrameContext& ctx, const InstanceDrawRanges& ranges,
		D3D12_GPU_VIRTUAL_ADDRESS sourceInstances);
	bool EnsureGpuParticlePipeline();
	bool EnsureGpuParticleBuffers(size_t requestedCapacity);
	bool DispatchGpuParticleSimulation(const RenderFrameContext& ctx, const EffectsSystem& effects);
	void ReleaseGpuParticleResources();
	void ReleaseGpuDrivenResources();
	void BuildInstances(const RenderFrameContext& ctx, const EffectsSystem& effects, std::vector<EffectInstance>& outInstances, InstanceDrawRanges& outRanges) const;
	void ReleasePipelineState();
	void DrawSourceSurfaces(const RenderFrameContext& ctx, const EffectsSystem& effects,
		ID3D12DescriptorHeap* graphicsHeap);
	void ReleaseSourceSurfaces();
	struct SourceGeometryBinding {
		std::string key;
		ID3D12Resource* buffer = nullptr;
		D3D12_VERTEX_BUFFER_VIEW vertices{};
		D3D12_INDEX_BUFFER_VIEW indices{};
		UINT indexCount = 0;
		std::array<float,3> localMin{}, localMax{};
	};
	struct SourceTextureBinding { std::string key; ID3D12Resource* texture = nullptr; };
	std::vector<SourceGeometryBinding> mSourceGeometry;
	std::vector<SourceTextureBinding> mSourceTextures;
	ID3D12PipelineState* mSourcePso = nullptr;
	size_t mLastSourceMeshTriangles = 0, mLastSourceSprites = 0;

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mAdditivePso = nullptr;
	ID3D12PipelineState* mAlphaPso = nullptr;
	ID3D12Resource* mAtlasTexture = nullptr;
	std::array<ID3D12Resource*, 60> mExtraTextures = {};
	std::array<bool, 60> mExtraTextureLoadAttempted = {};
	bool mBattlefieldTexturesPrewarmed = false;
	ID3D12DescriptorHeap* mAtlasSrvHeap = nullptr;
	ID3D12RootSignature* mGpuCullRootSignature = nullptr;
	ID3D12PipelineState* mGpuCullPipelineState = nullptr;
	ID3D12Resource* mGpuInstanceOutput = nullptr;
	ID3D12Resource* mIndirectArgsBuffer = nullptr;
	ID3D12CommandSignature* mDrawCommandSignature = nullptr;
	ID3D12RootSignature* mGpuParticleRootSignature = nullptr;
	ID3D12PipelineState* mGpuParticlePipelineState = nullptr;
	ID3D12Resource* mGpuParticlePool = nullptr;
	ID3D12Resource* mSourceSpritePrograms = nullptr;
	size_t mSourceSpriteProgramWords = 0;
	const EffectsSystem* mSourceSpriteOwner = nullptr;
	std::array<ID3D12Resource*, 2> mGpuAliveIndices = {};
	ID3D12Resource* mGpuDeadIndices = nullptr;
	ID3D12Resource* mGpuParticleCounters = nullptr;
	ID3D12Resource* mGpuParticleInstances = nullptr;
	ID3D12Resource* mGpuParticleIndirectArgs = nullptr;
	size_t mGpuOutputCapacity = 0;
	size_t mGpuParticleCapacity = 0;
	uint32_t mGpuParticleReadAliveIndex = 0;
	uint32_t mGpuParticleFrameIndex = 0;
	uint64_t mLastGpuParticleResetSerial = 0;
	size_t mVertexBufferBytes = 0;
	size_t mLastVertexCount = 0;
	bool mBufferGrewLastFrame = false;
	bool mGpuDrivenLastFrame = false;
	bool mGpuIndirectLastFrame = false;
	bool mGpuCullInitializationAttempted = false;
	bool mGpuParticleInitializationAttempted = false;
	bool mGpuParticlePoolInitialized = false;
	DXGI_FORMAT mAtlasFormat = DXGI_FORMAT_UNKNOWN;
	std::array<DXGI_FORMAT, 60> mExtraFormats = {};
	DXGI_FORMAT mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	std::vector<EffectInstance> mScratchInstances;
	mutable std::array<std::vector<const EffectParticle*>, 4> mParticleGroupScratch;
	mutable std::array<std::vector<const EffectParticle*>, 2> mRibbonParticleScratch;
	mutable std::vector<RibbonSegmentScratch> mRibbonSegmentScratch;
	mutable std::array<bool, 61> mRequiredTextureSlots = {};
};
