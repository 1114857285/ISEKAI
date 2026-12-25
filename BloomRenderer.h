/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"

struct RenderFrameContext;
class Node;

struct BloomPyramidDesc {
	static constexpr int MaxLevels = 6;
	ID3D12Resource* levels[MaxLevels] = {};
	int levelCount = 0;
	DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	bool enabled = false;
};

class BloomRenderer {
public:
	static constexpr int MaxLevels = BloomPyramidDesc::MaxLevels;

	bool Prepare(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdrColorBuffer);
	bool IsActive() const;
	int GetLevelCount() const;
	ID3D12Resource* GetLevelResource(int index) const;
	BloomPyramidDesc GetPyramidDesc() const;
	void DrawPrefilter(const RenderFrameContext& ctx, ID3D12Resource* hdrColorBuffer);
	void DrawDownsample(const RenderFrameContext& ctx, int targetLevel);
	void Shutdown();

private:
	struct Level {
		ID3D12Resource* texture = nullptr;
		ID3D12DescriptorHeap* rtvHeap = nullptr;
		GpuResourceHandle textureHandle = {};
		GpuResourceHandle rtvHeapHandle = {};
		D3D12_CPU_DESCRIPTOR_HANDLE rtv = {};
		int width = 0;
		int height = 0;
	};

	bool EnsureNodes(ID3D12GraphicsCommandList* cmd);
	bool EnsureLevels(int hdrWidth, int hdrHeight, int desiredLevels);
	bool CreateLevel(int index, int width, int height);
	void ReleaseLevel(Level& level, const char* reason);
	void DrawNodeToLevel(const RenderFrameContext& ctx, Node* node, Level& level);
	int ComputeDesiredLevelCount(int hdrWidth, int hdrHeight) const;

	Node* mPrefilterNode = nullptr;
	Node* mDownsampleNodes[MaxLevels] = {};
	Level mLevels[MaxLevels] = {};
	int mLevelCount = 0;
	int mSourceWidth = 0;
	int mSourceHeight = 0;
	int mQuality = -1;
	DXGI_FORMAT mFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	bool mActive = false;
};
