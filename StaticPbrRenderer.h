/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include <vector>

struct RenderFrameContext;
struct ShadowRenderContext;
class Node;

class StaticPbrRenderer {
public:
	bool Init(
		ID3D12GraphicsCommandList* cmd,
		ID3D12Resource* diffuseIrradianceCubeMap,
		ID3D12Resource* prefilteredColorCubeMap,
		ID3D12Resource* brdfLut);
	bool IsReady() const;
	void BeginFrame();
	void Draw(const RenderFrameContext& ctx);
	void Draw(const RenderFrameContext& ctx, const DirectX::XMFLOAT4X4& worldTransform);
	void DrawBatch(const RenderFrameContext& ctx, const std::vector<DirectX::XMFLOAT4X4>& worldTransforms);
	size_t DrawShadow(const ShadowRenderContext& ctx, const std::vector<DirectX::XMFLOAT4X4>& worldTransforms);
	void Shutdown();

private:
	void DrawSingle(const RenderFrameContext& ctx, const DirectX::XMFLOAT4X4& worldTransform);
	bool EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias);
	void ReleaseShadowPipelineState();

	Node* mNode = nullptr;
	ID3D12RootSignature* mShadowRootSignature = nullptr;
	ID3D12PipelineState* mShadowPipelineState = nullptr;
	DXGI_FORMAT mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	int mShadowDepthBias = 0;
	float mShadowSlopeScaledDepthBias = 0.0f;
	bool mUseInstancedDraw = true;
};
