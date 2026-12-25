/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "BloomRenderer.h"
#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>

struct RenderFrameContext;
class Node;

class PostProcessRenderer {
public:
	bool Init(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdrColorBuffer);
	bool IsReady() const;
	void TriggerExplosionShockwave(
		const DirectX::XMFLOAT3& worldPosition,
		float worldRadius,
		float strength,
		float duration);
	void Draw(const RenderFrameContext& ctx, const BloomPyramidDesc* bloomPyramid = nullptr,
		ID3D12Resource* sceneColor = nullptr, float presentationOpacity = 1.f);
	void Shutdown();

private:
	struct ExplosionShockwave {
		DirectX::XMFLOAT3 worldPosition = { 0.0f, 0.0f, 0.0f };
		float worldRadius = 1.0f;
		float strength = 0.0f;
		float age = 0.0f;
		float duration = 0.5f;
		uint64_t serial = 0;
		bool active = false;
	};

	static constexpr size_t kMaxExplosionShockwaves = 4;
	Node* mNode = nullptr;
	std::array<ExplosionShockwave, kMaxExplosionShockwaves> mExplosionShockwaves = {};
	uint64_t mNextExplosionShockwaveSerial = 1;
};
