/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"

struct RenderFrameContext;

class ShadowDebugRenderer {
public:
	bool Init();
	bool IsReady() const;
	void Draw(const RenderFrameContext& ctx, ID3D12Resource* shadowMap, uint32_t cascadeIndex, float contrast);
	void Shutdown();

private:
	struct Constants {
		float cascadeIndex = 0.0f;
		float contrast = 8.0f;
		float nearDepth = 0.0f;
		float farDepth = 1.0f;
	};

	bool EnsurePipelineState(DXGI_FORMAT colorFormat);
	void ReleasePipelineState();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	DXGI_FORMAT mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
};
