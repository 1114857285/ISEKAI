/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once
#include "Utils.h"
#include "Mesh.h"
#include "Direct3D12.h"
#include "RenderFrameContext.h"
class Camera;
class Node {
public:
	StaticMeshComponent* mStaticMeshComponent;
	SkinedMeshComponent* mSkinedMeshComponent;
	Mat4UniformBufferData* mMat4UniformBufferData;
	DirectX::XMMATRIX mModelMatrix;
	Node();
	void UpdateConstantBufferData(DirectX::XMMATRIX&inProjectionMatrix, DirectX::XMMATRIX& inViewMatrix);
	void UpdateModelMatrix();
	void SetPosition(float inX, float inY, float inZ);
	void Draw(ID3D12GraphicsCommandList* inCommandList, DirectX::XMMATRIX& inProjectionMatrix, Camera& inCamera, DXGI_FORMAT inColorRTFormat, DXGI_FORMAT inDSRTFormat, RenderCommandStateCache* inStateCache = nullptr);
};
