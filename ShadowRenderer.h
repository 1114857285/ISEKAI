/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "RenderFrameContext.h"

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>

class Camera;

static constexpr uint32_t kMaxShadowCascades = 4;
static constexpr uint32_t kMaxFixtureShadowLights = 2;
static constexpr uint32_t kMaxFixtureShadowFaces = 12;

struct ShadowSettings {
	bool fixtureShadows = false;
	bool enabled = false;
	uint32_t resolution = 2048;
	uint32_t cascadeCount = 1;
	bool pcf = true;
	bool debug = false;
	bool freeze = false;
	bool terrain = true;
	bool foliage = true;
	uint32_t foliageCascadeLimit = 2;
	bool skinned = false;
	bool casterCulling = true;
	bool cascadeDecimation = true;
	uint32_t skinnedCascadeLimit = kMaxShadowCascades;
	uint32_t cascadeUpdateIntervals[kMaxShadowCascades] = { 1, 2, 3, 4 };
	float distance = 120.0f;
	DirectX::XMFLOAT3 lightDirection = { 0.378f, 0.895f, -0.239f };
	int depthBias = 350;
	float slopeScaledDepthBias = 0.8f;
	float receiverDepthBias = 0.0006f;
	int terrainDepthBias = 96;
	float terrainSlopeScaledDepthBias = 0.35f;
	float terrainReceiverBiasScale = 1.8f;
	float terrainNormalBias = 0.028f;
	float normalBias = 0.0f;
	float strength = 0.85f;
	// AI_NAV_CROWN_SHADOW_R2. Cascades from this index on (0 = none) are
	// centred on the camera and snapped to a world grid of anchorCells steps
	// per extent: turning never changes them and moving changes them once a
	// grid step, so a depth cache of their static casters stays valid. They
	// cover more ground, so their texels are about 1.6x larger.
	uint32_t anchoredFrom = 0;
	float anchorCells = 24.0f;
};

struct ShadowDepthConstants {
	DirectX::XMFLOAT4X4 lightViewProjection = {};
	DirectX::XMFLOAT4 lightDirection = { 0.378f, 0.895f, -0.239f, 0.72f };
	DirectX::XMFLOAT4 shadowParams = { 0.0f, 0.0015f, 1.0f / 2048.0f, 1.0f };
};

struct ShadowFrameConstants {
	DirectX::XMFLOAT4X4 lightViewProjection[kMaxShadowCascades] = {};
	DirectX::XMFLOAT4 lightDirection = { 0.378f, 0.895f, -0.239f, 0.72f };
	DirectX::XMFLOAT4 shadowParams = { 0.0f, 0.0015f, 1.0f / 2048.0f, 1.0f };
	DirectX::XMFLOAT4 cascadeSplits = { 120.0f, 120.0f, 120.0f, 120.0f };
	DirectX::XMFLOAT4 cascadeParams = { 1.0f, 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4X4 fixtureMatrices[kMaxFixtureShadowFaces] = {};
	DirectX::XMFLOAT4 fixtureInfo[16] = {}; // x=matrix base, y=array slice base, z=near, w=enabled
};

struct ShadowCascadeStats {
	bool updated = false;
	bool valid = false;
	uint32_t updateInterval = 1;
	uint32_t framesSinceUpdate = 0;
	float cpuRecordMs = 0.0f;
	size_t drawCalls = 0;
	size_t terrainDrawCalls = 0;
	size_t foliageDrawCalls = 0;
	size_t primitiveDrawCalls = 0;
	size_t staticPbrDrawCalls = 0;
	size_t gltfDrawCalls = 0;
	size_t casterCullCandidates = 0;
	size_t casterCullRejected = 0;
};

struct ShadowRendererStats {
	bool enabled = false;
	bool ready = false;
	uint32_t resolution = 0;
	uint32_t cascadeCount = 1;
	bool pcf = true;
	bool frozen = false;
	bool cascadeDecimation = true;
	size_t drawCalls = 0;
	size_t terrainDrawCalls = 0;
	size_t foliageDrawCalls = 0;
	size_t primitiveDrawCalls = 0;
	size_t staticPbrDrawCalls = 0;
	size_t gltfDrawCalls = 0;
	bool casterCulling = true;
	size_t casterCullCandidates = 0;
	size_t casterCullRejected = 0;
	uint32_t skinnedCascadeLimit = kMaxShadowCascades;
	DirectX::XMFLOAT3 lightDirection = { 0.378f, 0.895f, -0.239f };
	float cascadeSplits[kMaxShadowCascades] = {};
	float cascadeTexelWorldSize[kMaxShadowCascades] = {};
	ShadowCascadeStats cascades[kMaxShadowCascades] = {};
};

struct ShadowRenderContext {
	ID3D12GraphicsCommandList* cmd = nullptr;
	const DirectX::XMFLOAT4X4* lightViewProjection = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS shadowFrameConstants = 0;
	DXGI_FORMAT depthFormat = DXGI_FORMAT_D32_FLOAT;
	D3D12_CPU_DESCRIPTOR_HANDLE depthDsv = {};
	RenderCommandStateCache* commandStateCache = nullptr;
	int depthBias = 1200;
	float slopeScaledDepthBias = 2.0f;
	uint32_t cascadeIndex = 0;
	// Edge length of the cascade depth map in texels. 0 = unknown; callers
	// that cull casters by projected size (AI_NAV_PHYSICS_RENDER_SHADOW_SIZE)
	// then keep everything.
	uint32_t mapResolution = 0;
};

class ShadowRenderer {
public:
	bool Init(const ShadowSettings& settings);
	bool IsReady() const;
	void BeginFrame(const ShadowSettings& settings, const Camera& camera);
	void BeginShadowPass(ID3D12GraphicsCommandList* cmd, uint32_t cascadeIndex = 0);
	void Shutdown();
	void BeginFixtureFrame(const RenderFrameContext& lights);
	uint32_t GetFixtureFaceCount() const { return mFixtureFaces; }
	uint32_t GetFixtureSlice(uint32_t face) const { return mCascadeCount + face; }
	const DirectX::XMFLOAT4X4& GetFixtureMatrix(uint32_t face) const { return mFrameConstants.fixtureMatrices[face]; }
	void RecordFixtureDraws(size_t primitive, size_t mesh) { mFixturePrimitiveDraws+=primitive; mFixtureMeshDraws+=mesh; }
	size_t GetFixtureMeshDraws() const { return mFixtureMeshDraws; }
	size_t GetFixturePrimitiveDraws() const { return mFixturePrimitiveDraws; }
	bool FixtureBudgetRejected() const { return mFixtureBudgetRejected; }

	ID3D12Resource* GetShadowMapResource() const { return mShadowMap; }
	D3D12_CPU_DESCRIPTOR_HANDLE GetDsv(uint32_t cascadeIndex = 0) const;
	D3D12_GPU_VIRTUAL_ADDRESS GetFrameConstantBufferGpuAddress() const;
	D3D12_GPU_VIRTUAL_ADDRESS GetCascadeConstantBufferGpuAddress(uint32_t cascadeIndex) const;
	const ShadowFrameConstants& GetFrameConstants() const { return mFrameConstants; }
	const DirectX::XMFLOAT4X4& GetCascadeLightViewProjection(uint32_t cascadeIndex) const;
	ShadowRendererStats GetStats() const { return mStats; }
	uint32_t GetCascadeCount() const { return mCascadeCount; }
	bool ShouldRenderCascade(uint32_t cascadeIndex) const;
	// Receiver-aware casters may only be written by the fresh-slice path.
	// Retire their contents before a later freeze/reuse can consume them.
	void MarkReceiverRestrictedDepth() noexcept { mReceiverRestrictedDepth=true; }

	void AddTerrainDrawCalls(uint32_t cascadeIndex, size_t count);
	void AddFoliageDrawCalls(uint32_t cascadeIndex, size_t count);
	void AddPrimitiveDrawCalls(uint32_t cascadeIndex, size_t count);
	void AddStaticPbrDrawCalls(uint32_t cascadeIndex, size_t count);
	void AddGltfDrawCalls(uint32_t cascadeIndex, size_t count);
	void AddCasterCullStats(uint32_t cascadeIndex, size_t candidates, size_t rejected);
	void AddCascadeRecordTimeMs(uint32_t cascadeIndex, float cpuRecordMs);

private:
	bool EnsureResources(uint32_t resolution, uint32_t cascadeCount, bool fixtureShadows);
	void UpdateLightMatrices(const ShadowSettings& settings, const Camera& camera);
	void ReleaseResources();
	bool ShouldUpdateCascade(const ShadowSettings& settings, uint32_t cascadeIndex) const;
	void ResetCascadeValidity();
	void UpdateCameraChangeState(const Camera& camera);

	ID3D12Resource* mShadowMap = nullptr;
	ID3D12DescriptorHeap* mDsvHeap = nullptr;
	uint64_t mShadowConstantSerial = 0;
	D3D12_GPU_VIRTUAL_ADDRESS mFrameConstantAddress = 0;
	D3D12_GPU_VIRTUAL_ADDRESS mCascadeConstantAddresses[kMaxShadowCascades + kMaxFixtureShadowFaces] = {};
	uint32_t mLayerCount = 0, mFixtureFaces = 0;
	size_t mFixturePrimitiveDraws = 0, mFixtureMeshDraws = 0;
	bool mFixtureBudgetRejected = false;
	uint32_t mResolution = 0;
	uint32_t mCascadeCount = 1;
	ShadowFrameConstants mFrameConstants = {};
	ShadowDepthConstants mCascadeConstants[kMaxShadowCascades] = {};
	ShadowRendererStats mStats = {};
	bool mHasFrozenFrame = false;
	bool mCascadeDepthValid[kMaxShadowCascades] = {};
	bool mReceiverRestrictedDepth = false;
	uint32_t mCascadeFramesSinceUpdate[kMaxShadowCascades] = {};
	uint64_t mFrameIndex = 0;
	bool mHasLastCameraState = false;
	bool mForceCascadeUpdateThisFrame = false;
	DirectX::XMFLOAT3 mLastCameraPosition = {};
	DirectX::XMFLOAT3 mLastCameraForward = { 0.0f, 0.0f, 1.0f };
};

D3D12_SHADER_RESOURCE_VIEW_DESC MakeShadowMapSrvDesc(ID3D12Resource* shadowMap);
void WriteShadowMapSrv(ID3D12Resource* shadowMap, D3D12_CPU_DESCRIPTOR_HANDLE handle);
