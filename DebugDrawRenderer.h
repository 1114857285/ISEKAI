/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "DebugDrawSystem.h"
#include "Direct3D12.h"

#include <vector>

struct RenderFrameContext;

class DebugDrawRenderer {
public:
	bool Init();
	void Draw(const RenderFrameContext& ctx, const DebugDrawSystem& debugDraw, const DebugDrawSettings& settings);
	void Shutdown();

	DebugDrawStats GetLastStats() const { return mLastStats; }
	size_t GetVertexBufferBytes() const { return mVertexBufferBytes; }

private:
	bool EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat);
	bool DrawVertexRange(const RenderFrameContext& ctx,
		const D3D12_VERTEX_BUFFER_VIEW& vertexView,
		D3D12_GPU_VIRTUAL_ADDRESS constantsAddress,
		size_t startVertex,
		size_t vertexCount,
		DebugDrawDepthMode mode,
		bool useDepth);
	void ReleasePipelineState();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mDepthPso = nullptr;
	ID3D12PipelineState* mXRayPso = nullptr;
	size_t mVertexBufferBytes = 0;
	DXGI_FORMAT mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	std::vector<DebugDrawLineVertex> mDepthVertices;
	std::vector<DebugDrawLineVertex> mXRayVertices;
	std::vector<DebugDrawLineVertex> mCombinedVertices;
	DebugDrawStats mLastStats = {};
};
