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

class SkyboxRenderer {
public:
	bool Init(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdriCubeMap);
	bool IsReady() const;
	void Draw(const RenderFrameContext& ctx);
	void Shutdown();

private:
	Node* mNode = nullptr;
};
