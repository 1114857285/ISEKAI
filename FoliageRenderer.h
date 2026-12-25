/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "TerrainAsset.h"

#include <cstddef>
#include <cstdint>
#include <vector>

struct RenderFrameContext;
struct ShadowRenderContext;

struct FoliageRendererStats {
	bool enabled = false;
	bool ready = false;
	size_t instanceCount = 0;
	size_t drawCalls = 0;
	size_t vertexCount = 0;
	size_t indexCount = 0;
	size_t instanceBufferBytes = 0;
	size_t textureBytes = 0;
};

class FoliageRenderer {
public:
	bool Init(ID3D12GraphicsCommandList* cmd);
	bool IsReady() const;
	void RebuildFromTerrain(const TerrainAsset& terrain);
	void Draw(const RenderFrameContext& ctx);
	size_t DrawShadow(const ShadowRenderContext& ctx);
	void Shutdown();

	FoliageRendererStats GetLastStats() const { return mLastStats; }

	struct FoliageVertex {
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 texcoordBlade = { 0.0f, 0.0f, 0.0f };
	};

	struct FoliageInstance {
		DirectX::XMFLOAT4 positionScale = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT4 normalYaw = { 0.0f, 1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 colorWind = { 1.0f, 1.0f, 1.0f, 0.0f };
	};

private:

	bool EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat = DXGI_FORMAT_UNKNOWN);
	bool EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias);
	bool EnsureInstanceBuffer(ID3D12GraphicsCommandList* cmd);
	bool LoadTextures(ID3D12GraphicsCommandList* cmd);
	void ReleasePipelineState();
	void ReleaseMesh();
	void ReleaseTextures();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	ID3D12PipelineState* mShadowPipelineState = nullptr;
	ForwardRenderTargetLayout mPsoTargetLayout = {};
	DXGI_FORMAT mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	int mShadowPsoDepthBias = 0;
	float mShadowPsoSlopeScaledDepthBias = 0.0f;
	ID3D12Resource* mVertexBuffer = nullptr;
	ID3D12Resource* mIndexBuffer = nullptr;
	ID3D12Resource* mInstanceBuffer = nullptr;
	size_t mInstanceBufferCapacity = 0;
	bool mInstanceBufferDirty = true;
	ID3D12Resource* mColorTexture = nullptr;
	ID3D12Resource* mOpacityTexture = nullptr;
	ID3D12Resource* mNormalTexture = nullptr;
	ID3D12Resource* mRoughnessTexture = nullptr;
	DXGI_FORMAT mColorFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mOpacityFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mNormalFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mRoughnessFormat = DXGI_FORMAT_UNKNOWN;
	ID3D12DescriptorHeap* mSrvHeap = nullptr;
	D3D12_VERTEX_BUFFER_VIEW mVertexView = {};
	D3D12_VERTEX_BUFFER_VIEW mInstanceView = {};
	D3D12_INDEX_BUFFER_VIEW mIndexView = {};
	size_t mVertexCount = 0;
	size_t mIndexCount = 0;
	std::vector<FoliageInstance> mInstances;
	FoliageRendererStats mLastStats = {};
	float mTimeSeconds = 0.0f;
};
