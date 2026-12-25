/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "StaticPbrRenderer.h"
#include "ForwardRenderTargets.h"

#include "Camera.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"
#include "RuntimeEnvironment.h"
#include "ShadowRenderer.h"
#include "UploadManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace {
constexpr size_t kStaticPbrMaxInstancesPerDraw = 511;
constexpr size_t kStaticPbrModelMatrixBaseIndex = 2;
constexpr size_t kStaticPbrITModelMatrixBaseIndex = kStaticPbrModelMatrixBaseIndex + kStaticPbrMaxInstancesPerDraw;

void SetMaterialShadowRow(Material* material, int index, const DirectX::XMFLOAT4X4& matrix, int row) {
	switch (row) {
	case 0: material->SetVec4(index, matrix._11, matrix._12, matrix._13, matrix._14); break;
	case 1: material->SetVec4(index, matrix._21, matrix._22, matrix._23, matrix._24); break;
	case 2: material->SetVec4(index, matrix._31, matrix._32, matrix._33, matrix._34); break;
	default: material->SetVec4(index, matrix._41, matrix._42, matrix._43, matrix._44); break;
	}
}

void ApplyPointLightsToStaticPbrMaterial(Material* material, const RenderFrameContext& ctx) {
	if (!material) {
		return;
	}
	constexpr int kPointLightVecBase = 93;
	// MaterialCB has 29 named float4 slots before Reserved[]. Same native volumes as primitive/terrain.
	auto setFixture=[&](int reserved, const DirectX::XMFLOAT4& v) {material->SetVec4(29+reserved,v.x,v.y,v.z,v.w);};
	for(unsigned i=0;i<16;++i) {setFixture(97+i,ctx.fixtureRoomMin[i]);setFixture(113+i,ctx.fixtureRoomMax[i]);}
	// Write all receiver slots, including zeros after clear/undo.
	for(unsigned i=0;i<256;++i) {setFixture(1763+i,ctx.fixtureReceiverMin[i]);setFixture(2019+i,ctx.fixtureReceiverMax[i]);}
	for(unsigned light=0;light<16;++light) for(unsigned b=0;b<unsigned(ctx.fixtureRoomMax[light].w);++b) {
		const unsigned i=light*24+b;setFixture(160+i,ctx.fixtureBlockerMin[i]);setFixture(544+i,ctx.fixtureBlockerMax[i]);}
	for(unsigned i=0;i<RenderFrameContext::kMaxPointLights*48;++i) {
		const auto& v=ctx.fixtureBounce[i];material->SetVec4(1024+i,v.x,v.y,v.z,v.w);
	}
	for (unsigned int i = 0; i < RenderFrameContext::kMaxPointLights; ++i) {
		const DirectX::XMFLOAT4& positionRadius = ctx.pointLightPositionRadius[i];
		const DirectX::XMFLOAT4& colorIntensity = ctx.pointLightColorIntensity[i];
		material->SetVec4(
			kPointLightVecBase + static_cast<int>(i),
			positionRadius.x,
			positionRadius.y,
			positionRadius.z,
			positionRadius.w);
		material->SetVec4(
			kPointLightVecBase + static_cast<int>(RenderFrameContext::kMaxPointLights + i),
			colorIntensity.x,
			colorIntensity.y,
			colorIntensity.z,
			colorIntensity.w);
	}
	material->SetVec4(
		kPointLightVecBase + static_cast<int>(RenderFrameContext::kMaxPointLights * 2),
		ctx.pointLightParams.x,
		ctx.pointLightParams.y,
		ctx.pointLightParams.z,
		ctx.pointLightParams.w);
}

void ApplyShadowInputsToStaticPbrMaterial(Material* material, const RenderFrameContext& ctx) {
	if (!material) {
		return;
	}
	constexpr int kShadowTextureSlot = 15;
	constexpr int kShadowVecBase = 8;
	auto* shadowMap = ctx.shadowsEnabled ? ctx.shadowMap : nullptr;
	material->SetTextureView(kShadowTextureSlot, shadowMap, MakeShadowMapSrvDesc(shadowMap));
	const ShadowFrameConstants* shadow = ctx.shadowFrameConstantsCpu;
    for(unsigned i=0;i<16;++i) {
        const auto v=(ctx.shadowsEnabled&&shadow)?shadow->fixtureInfo[i]:DirectX::XMFLOAT4{};
        material->SetVec4(29+976+i,v.x,v.y,v.z,v.w);
    }
    if(ctx.shadowsEnabled&&shadow) for(unsigned i=0;i<12;++i) for(int row=0;row<4;++row)
        SetMaterialShadowRow(material,29+928+i*4+row,shadow->fixtureMatrices[i],row);
	DirectX::XMFLOAT3 cameraForward = { 0.0f, 0.0f, 1.0f };
	if (ctx.camera) {
		const DirectX::XMVECTOR forward = ctx.camera->mViewDirection;
		if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(forward)) > 0.000001f) {
			DirectX::XMStoreFloat3(&cameraForward, DirectX::XMVector3Normalize(forward));
		}
	}
	material->SetVec4(29,
		ctx.environmentLightingParams.x,
		ctx.environmentLightingParams.y,
		ctx.environmentLightingParams.z,
		ctx.environmentLightingParams.w);
	material->SetVec4(30,
		ctx.reflectionProbeCenter.x,
		ctx.reflectionProbeCenter.y,
		ctx.reflectionProbeCenter.z,
		ctx.reflectionProbeCenter.w);
	material->SetVec4(31,
		ctx.reflectionProbeExtents.x,
		ctx.reflectionProbeExtents.y,
		ctx.reflectionProbeExtents.z,
		ctx.reflectionProbeExtents.w);
	ApplyPointLightsToStaticPbrMaterial(material, ctx);
	if (!ctx.shadowsEnabled || !shadow) {
		material->SetVec4(kShadowVecBase + 16, 0.378f, 0.895f, -0.239f, 0.0f);
		material->SetVec4(kShadowVecBase + 17, 0.0f, 0.0006f, 1.0f / 2048.0f, 1.0f);
		material->SetVec4(kShadowVecBase + 18, 120.0f, 120.0f, 120.0f, 120.0f);
		material->SetVec4(kShadowVecBase + 19, 1.0f, 0.0f, 0.0f, 0.0f);
		material->SetVec4(kShadowVecBase + 20, cameraForward.x, cameraForward.y, cameraForward.z, 0.0f);
		return;
	}
	for (int cascadeIndex = 0; cascadeIndex < static_cast<int>(kMaxShadowCascades); ++cascadeIndex) {
		for (int row = 0; row < 4; ++row) {
			SetMaterialShadowRow(material, kShadowVecBase + cascadeIndex * 4 + row, shadow->lightViewProjection[cascadeIndex], row);
		}
	}
	material->SetVec4(kShadowVecBase + 16,
		shadow->lightDirection.x,
		shadow->lightDirection.y,
		shadow->lightDirection.z,
		shadow->lightDirection.w);
	material->SetVec4(kShadowVecBase + 17,
		shadow->shadowParams.x,
		shadow->shadowParams.y,
		shadow->shadowParams.z,
		shadow->shadowParams.w);
	material->SetVec4(kShadowVecBase + 18,
		shadow->cascadeSplits.x,
		shadow->cascadeSplits.y,
		shadow->cascadeSplits.z,
		shadow->cascadeSplits.w);
	material->SetVec4(kShadowVecBase + 19,
		shadow->cascadeParams.x,
		shadow->cascadeParams.y,
		shadow->cascadeParams.z,
		shadow->cascadeParams.w);
	material->SetVec4(kShadowVecBase + 20, cameraForward.x, cameraForward.y, cameraForward.z, 0.0f);
}

DirectX::XMFLOAT4X4 IdentityMatrix() {
	DirectX::XMFLOAT4X4 identity;
	DirectX::XMStoreFloat4x4(&identity, DirectX::XMMatrixIdentity());
	return identity;
}

DirectX::XMFLOAT4X4 InverseTransposeOrIdentity(const DirectX::XMFLOAT4X4& worldTransform) {
	DirectX::XMFLOAT4X4 inverseTranspose = IdentityMatrix();
	DirectX::XMVECTOR determinant;
	const DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(&worldTransform);
	const DirectX::XMMATRIX inverseModel = DirectX::XMMatrixInverse(&determinant, model);
	const float det = DirectX::XMVectorGetX(determinant);
	if (std::isfinite(det) && std::fabs(det) > 0.00000001f) {
		DirectX::XMStoreFloat4x4(&inverseTranspose, DirectX::XMMatrixTranspose(inverseModel));
	}
	return inverseTranspose;
}

D3D12_DEPTH_STENCIL_DESC MakeShadowDepthStencilDesc() {
	D3D12_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	depth.StencilEnable = FALSE;
	return depth;
}

D3D12_RASTERIZER_DESC MakeShadowRasterizerDesc(int depthBias, float slopeScaledDepthBias) {
	D3D12_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D12_FILL_MODE_SOLID;
	raster.CullMode = D3D12_CULL_MODE_BACK;
	raster.FrontCounterClockwise = TRUE;
	raster.DepthBias = depthBias;
	raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	raster.SlopeScaledDepthBias = slopeScaledDepthBias;
	raster.DepthClipEnable = TRUE;
	raster.MultisampleEnable = FALSE;
	raster.AntialiasedLineEnable = FALSE;
	raster.ForcedSampleCount = 0;
	raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
	return raster;
}

D3D12_BLEND_DESC MakeShadowBlendDesc() {
	D3D12_BLEND_DESC blend = {};
	blend.AlphaToCoverageEnable = FALSE;
	blend.IndependentBlendEnable = FALSE;
	D3D12_RENDER_TARGET_BLEND_DESC rt = {};
	rt.BlendEnable = FALSE;
	rt.LogicOpEnable = FALSE;
	rt.SrcBlend = D3D12_BLEND_ONE;
	rt.DestBlend = D3D12_BLEND_ZERO;
	rt.BlendOp = D3D12_BLEND_OP_ADD;
	rt.SrcBlendAlpha = D3D12_BLEND_ONE;
	rt.DestBlendAlpha = D3D12_BLEND_ZERO;
	rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	rt.LogicOp = D3D12_LOGIC_OP_NOOP;
	rt.RenderTargetWriteMask = 0;
	for (int i = 0; i < 8; ++i) {
		blend.RenderTarget[i] = rt;
	}
	return blend;
}

ID3D12RootSignature* CreateStaticPbrShadowRootSignature() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_ROOT_PARAMETER rootParameters[2] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[0].Descriptor.ShaderRegister = 0;
	rootParameters[0].Descriptor.RegisterSpace = 0;
	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[1].Descriptor.ShaderRegister = 1;
	rootParameters[1].Descriptor.RegisterSpace = 0;

	D3D12_ROOT_SIGNATURE_DESC desc = {};
	desc.NumParameters = _countof(rootParameters);
	desc.pParameters = rootParameters;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
		D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS;

	ID3DBlob* signature = nullptr;
	ID3DBlob* error = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
	if (FAILED(hr)) {
		if (error) {
			printf("[StaticPbrRenderer] Shadow root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
			error->Release();
		}
		return nullptr;
	}
	if (error) {
		error->Release();
	}
	ID3D12RootSignature* rootSignature = nullptr;
	hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
	signature->Release();
	if (FAILED(hr)) {
		printf("[StaticPbrRenderer] Shadow root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(rootSignature,
		GpuResourceCategory::GlobalObject,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"StaticPbrRenderer.ShadowRootSignature",
		L"Static PBR Renderer Shadow Root Signature");
	return rootSignature;
}

ID3D12PipelineState* CreateStaticPbrShadowPso(
	ID3D12RootSignature* rootSignature,
	GPUProgram* program,
	DXGI_FORMAT depthFormat,
	int depthBias,
	float slopeScaledDepthBias) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || !rootSignature || !program) {
		return nullptr;
	}
	D3D12_INPUT_ELEMENT_DESC inputElements[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(StaticMeshVertexDataEx, mPosition), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(StaticMeshVertexDataEx, mTexcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(StaticMeshVertexDataEx, mNormal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(StaticMeshVertexDataEx, mTangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = rootSignature;
	desc.VS = program->mVertexShader;
	desc.PS = program->mFragmentShader;
	desc.BlendState = MakeShadowBlendDesc();
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState = MakeShadowRasterizerDesc(depthBias, slopeScaledDepthBias);
	desc.DepthStencilState = MakeShadowDepthStencilDesc();
	desc.InputLayout = { inputElements, _countof(inputElements) };
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 0;
	desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_D32_FLOAT : depthFormat;
	desc.SampleDesc.Count = 1;

	ID3D12PipelineState* pso = nullptr;
	const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
	if (FAILED(hr)) {
		printf("[StaticPbrRenderer] Shadow PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(pso,
		GpuResourceCategory::PipelineState,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"StaticPbrRenderer.ShadowPSO",
		L"Static PBR Renderer Shadow PSO");
	return pso;
}
}

bool StaticPbrRenderer::Init(
	ID3D12GraphicsCommandList* cmd,
	ID3D12Resource* diffuseIrradianceCubeMap,
	ID3D12Resource* prefilteredColorCubeMap,
	ID3D12Resource* brdfLut) {
	Shutdown();
	mUseInstancedDraw = GetEnvironmentFlag(L"DX12_STATIC_PBR_INSTANCED_DRAW", true);
	mShadowRootSignature = CreateStaticPbrShadowRootSignature();
	mNode = new Node;
	StaticMeshComponent* mesh = new StaticMeshComponent;
	if (!mesh->InitFromFile2(cmd, "Res/Model/DamagedHelmet.staticmesh")) {
		printf("[StaticPbrRenderer] Static PBR preview mesh missing; renderer disabled.\n");
		DeleteStaticMeshComponentCpu(mesh);
		DeleteNodeCpu(mNode);
		return false;
	}
	Material* material = new Material(
		mUseInstancedDraw ? L"Res/pbr_1_instanced_vs.hlsl" : L"Res/pbr_1_vs.hlsl",
		L"Res/pbr_1_ps.hlsl");
	material->SetCullMode(D3D12_CULL_MODE_FRONT);
	material->SetTextureCube(0, DXGI_FORMAT_R32G32B32A32_FLOAT, diffuseIrradianceCubeMap, 1, GpuResourceOwnership::Borrowed);
	material->SetTextureCube(1, DXGI_FORMAT_R32G32B32A32_FLOAT, prefilteredColorCubeMap, 5, GpuResourceOwnership::Borrowed);
	material->SetTexture(2, DXGI_FORMAT_R32G32_FLOAT, brdfLut, GpuResourceOwnership::Borrowed);
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	ID3D12Resource* texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/Albedo.jpg", format);
	material->SetTexture(3, format, texture, GpuResourceOwnership::Owned);
	texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/AO.jpg", format);
	material->SetTexture(4, format, texture, GpuResourceOwnership::Owned);
	texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/Emissive.jpg", format);
	material->SetTexture(5, format, texture, GpuResourceOwnership::Owned);
	texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/Metallic.png", format);
	material->SetTexture(6, format, texture, GpuResourceOwnership::Owned);
	texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/Normal.jpg", format);
	material->SetTexture(7, format, texture, GpuResourceOwnership::Owned);
	texture = CreateTexture2D(cmd, L"Res/Image/DamagedHelmet/Roughness.png", format);
	material->SetTexture(8, format, texture, GpuResourceOwnership::Owned);
	mNode->mStaticMeshComponent = mesh;
	material->EnableFrameSafeBindings();
	mNode->mStaticMeshComponent->mMaterial = material;
	return true;
}

bool StaticPbrRenderer::IsReady() const {
	return mNode &&
		mNode->mStaticMeshComponent &&
		mNode->mStaticMeshComponent->mMaterial;
}

void StaticPbrRenderer::BeginFrame() {
	// Matrix uploads are now owned by the recording slot.
}

bool StaticPbrRenderer::EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (mShadowPipelineState &&
		mShadowPsoDepthFormat == depthFormat &&
		mShadowDepthBias == depthBias &&
		std::fabs(mShadowSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	ReleaseShadowPipelineState();
	if (!mShadowRootSignature) {
		mShadowRootSignature = CreateStaticPbrShadowRootSignature();
	}
	GPUProgram* program = GPUProgram::GetVertexOnlyGPUProgram(L"Res/shadow_depth_static_vs.hlsl");
	if (!program || !mShadowRootSignature) {
		return false;
	}
	mShadowPipelineState = CreateStaticPbrShadowPso(mShadowRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias);
	mShadowPsoDepthFormat = depthFormat;
	mShadowDepthBias = depthBias;
	mShadowSlopeScaledDepthBias = slopeScaledDepthBias;
	return mShadowPipelineState != nullptr;
}

void StaticPbrRenderer::Draw(const RenderFrameContext& ctx) {
	const DirectX::XMFLOAT4X4 identity = IdentityMatrix();
	Draw(ctx, identity);
}

void StaticPbrRenderer::Draw(const RenderFrameContext& ctx, const DirectX::XMFLOAT4X4& worldTransform) {
	if (mUseInstancedDraw) {
		std::vector<DirectX::XMFLOAT4X4> single;
		single.push_back(worldTransform);
		DrawBatch(ctx, single);
		return;
	}
	DrawSingle(ctx, worldTransform);
}

void StaticPbrRenderer::DrawSingle(const RenderFrameContext& ctx, const DirectX::XMFLOAT4X4& worldTransform) {
	if (!IsReady() || !ctx.cmd || !ctx.projection || !ctx.camera) {
		return;
	}
	if (!BindForwardRenderTargets(ctx)) return;
	mNode->mStaticMeshComponent->mMaterial->SetCameraWorldPosition(
		ctx.cameraPosition.x,
		ctx.cameraPosition.y,
		ctx.cameraPosition.z);
	Material* material = mNode->mStaticMeshComponent->mMaterial;
	ApplyShadowInputsToStaticPbrMaterial(material, ctx);
	if (!material->Active(ctx.cmd, mNode->mStaticMeshComponent->mVertexDataSize,
		ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache, ctx.indirectFormat)) return;
	DirectX::XMFLOAT4X4 matrices[4];
	DirectX::XMStoreFloat4x4(&matrices[0], *ctx.projection);
	DirectX::XMStoreFloat4x4(&matrices[1], ctx.camera->mViewMatrix);
	matrices[2] = worldTransform;
	matrices[3] = InverseTransposeOrIdentity(worldTransform);
	const auto matrixGpuVA = UploadManager::UploadTransientConstants(matrices, sizeof(matrices));
	if (!matrixGpuVA) {
		std::fprintf(stderr, "[StaticPBR] Object matrices could not be uploaded.\n");
		return;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, matrixGpuVA);
	}
	else {
		ctx.cmd->SetGraphicsRootConstantBufferView(0, matrixGpuVA);
	}
	mNode->mStaticMeshComponent->Render(ctx.cmd);
}

void StaticPbrRenderer::DrawBatch(const RenderFrameContext& ctx, const std::vector<DirectX::XMFLOAT4X4>& worldTransforms) {
	if (!IsReady() || !ctx.cmd || !ctx.projection || !ctx.camera || worldTransforms.empty()) {
		return;
	}
	if (!BindForwardRenderTargets(ctx)) return;
	if (!mUseInstancedDraw) {
		for (const DirectX::XMFLOAT4X4& worldTransform : worldTransforms) {
			DrawSingle(ctx, worldTransform);
		}
		return;
	}
	mNode->mStaticMeshComponent->mMaterial->SetCameraWorldPosition(
		ctx.cameraPosition.x,
		ctx.cameraPosition.y,
		ctx.cameraPosition.z);
	Material* material = mNode->mStaticMeshComponent->mMaterial;
	ApplyShadowInputsToStaticPbrMaterial(material, ctx);
	if (!material->Active(ctx.cmd, mNode->mStaticMeshComponent->mVertexDataSize,
		ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache, ctx.indirectFormat)) return;
	DirectX::XMFLOAT4X4 projectionMatrix;
	DirectX::XMFLOAT4X4 viewMatrix;
	DirectX::XMStoreFloat4x4(&projectionMatrix, *ctx.projection);
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	DirectX::XMStoreFloat4x4(&viewMatrix, camera.mViewMatrix);

	size_t offset = 0;
	while (offset < worldTransforms.size()) {
		const size_t chunkCount = (std::min)(kStaticPbrMaxInstancesPerDraw, worldTransforms.size() - offset);
		constexpr auto matrixBytes = sizeof(DirectX::XMFLOAT4X4);
		constexpr auto bufferBytes = (kStaticPbrITModelMatrixBaseIndex + kStaticPbrMaxInstancesPerDraw) * matrixBytes;
		static_assert(bufferBytes == 65536, "Static PBR instancing uses a 64 KiB shader constant buffer.");
		const auto matrices = UploadManager::AllocateTransient(bufferBytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
		if (!matrices) {
			std::fprintf(stderr, "[StaticPBR] Instanced matrices could not be uploaded.\n");
			return;
		}
		std::memcpy(matrices.cpuAddress, &projectionMatrix, matrixBytes);
		std::memcpy(matrices.cpuAddress + matrixBytes, &viewMatrix, matrixBytes);
		std::memcpy(matrices.cpuAddress + kStaticPbrModelMatrixBaseIndex * matrixBytes,
			worldTransforms.data() + offset, chunkCount * matrixBytes);
		for (size_t i = 0; i < chunkCount; ++i) {
			const auto inverseTranspose = InverseTransposeOrIdentity(worldTransforms[offset + i]);
			std::memcpy(matrices.cpuAddress + (kStaticPbrITModelMatrixBaseIndex + i) * matrixBytes, &inverseTranspose, matrixBytes);
		}
		const auto matrixGpuVA = matrices.gpuAddress;
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, matrixGpuVA);
		}
		else {
			ctx.cmd->SetGraphicsRootConstantBufferView(0, matrixGpuVA);
		}
		mNode->mStaticMeshComponent->RenderInstanced(ctx.cmd, static_cast<UINT>(chunkCount));
		offset += chunkCount;
	}
}

size_t StaticPbrRenderer::DrawShadow(const ShadowRenderContext& ctx, const std::vector<DirectX::XMFLOAT4X4>& worldTransforms) {
	if (!IsReady() || !ctx.cmd || !ctx.lightViewProjection || ctx.shadowFrameConstants == 0 || worldTransforms.empty()) {
		return 0;
	}
	if (!EnsureShadowPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
		return 0;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mShadowRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mShadowPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, ctx.shadowFrameConstants);
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mShadowRootSignature);
		ctx.cmd->SetPipelineState(mShadowPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
	}

	size_t drawCalls = 0;
	for (const DirectX::XMFLOAT4X4& worldTransform : worldTransforms) {
		const auto matrixGpuVA = UploadManager::UploadTransientConstants(&worldTransform, sizeof(worldTransform));
		if (!matrixGpuVA) {
			std::fprintf(stderr, "[StaticPBR] Shadow matrices could not be uploaded.\n");
			break;
		}
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, matrixGpuVA);
		}
		else {
			ctx.cmd->SetGraphicsRootConstantBufferView(1, matrixGpuVA);
		}
		mNode->mStaticMeshComponent->Render(ctx.cmd);
		++drawCalls;
	}
	return drawCalls;
}

void StaticPbrRenderer::Shutdown() {
	ReleaseShadowPipelineState();
	DeferredReleaseAndNull(mShadowRootSignature, "StaticPbrRenderer.ShadowRootSignature");
	DeleteNodeCpu(mNode);
}

void StaticPbrRenderer::ReleaseShadowPipelineState() {
	DeferredReleaseAndNull(mShadowPipelineState, "StaticPbrRenderer.ShadowPSO");
	mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	mShadowDepthBias = 0;
	mShadowSlopeScaledDepthBias = 0.0f;
}
