/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "SkyboxRenderer.h"

#include "Camera.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"

#include <cstdio>

bool SkyboxRenderer::Init(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdriCubeMap) {
	Shutdown();
	if (!hdriCubeMap) {
		return false;
	}
	mNode = new Node;
	StaticMeshComponent* mesh = new StaticMeshComponent;
	if (!mesh->InitFromFile(cmd, "Res/Model/skybox.staticmesh")) {
		printf("[SkyboxRenderer] Falling back to procedural skybox cube.\n");
		if (!mesh->InitSkyboxCube(cmd)) {
			DeleteStaticMeshComponentCpu(mesh);
			DeleteNodeCpu(mNode);
			return false;
		}
	}
	Material* material = new Material(L"Res/skybox_vs.hlsl", L"Res/skybox_ps.hlsl");
	material->SetCullMode(D3D12_CULL_MODE_NONE);
	material->EnableDepthTest(false);
	material->SetTextureCube(0, DXGI_FORMAT_R32G32B32A32_FLOAT, hdriCubeMap, 1, GpuResourceOwnership::Borrowed);
	mNode->mStaticMeshComponent = mesh;
	mNode->mStaticMeshComponent->mMaterial = material;
	return true;
}

bool SkyboxRenderer::IsReady() const {
	return mNode &&
		mNode->mStaticMeshComponent &&
		mNode->mStaticMeshComponent->mMaterial;
}

void SkyboxRenderer::Draw(const RenderFrameContext& ctx) {
	if (!IsReady() || !ctx.cmd || !ctx.projection || !ctx.camera) {
		return;
	}
	mNode->SetPosition(ctx.cameraPosition.x, ctx.cameraPosition.y, ctx.cameraPosition.z);
	DirectX::XMMATRIX projection = *ctx.projection;
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	mNode->Draw(ctx.cmd, projection, camera, ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache);
}

void SkyboxRenderer::Shutdown() {
	DeleteNodeCpu(mNode);
}
