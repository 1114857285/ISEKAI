/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "ShadowDebugRenderer.h"

#include "RenderFrameContext.h"
#include "RendererCleanup.h"
#include "ShadowRenderer.h"
#include "DescriptorAllocator.h"
#include "UploadManager.h"

#include <algorithm>
#include <cstdio>

namespace {
	D3D12_BLEND_DESC MakeAlphaBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		blend.AlphaToCoverageEnable = FALSE;
		blend.IndependentBlendEnable = FALSE;
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = TRUE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
		raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
		raster.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
		raster.DepthClipEnable = TRUE;
		raster.MultisampleEnable = FALSE;
		raster.AntialiasedLineEnable = FALSE;
		raster.ForcedSampleCount = 0;
		raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
		return raster;
	}

	D3D12_DEPTH_STENCIL_DESC MakeDepthDisabledDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = FALSE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		depth.StencilEnable = FALSE;
		return depth;
	}

	ID3D12RootSignature* CreateShadowViewerRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}

		D3D12_DESCRIPTOR_RANGE shadowRange = {};
		shadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		shadowRange.NumDescriptors = 1;
		shadowRange.BaseShaderRegister = 0;
		shadowRange.RegisterSpace = 0;
		shadowRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[2] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[0].Descriptor.RegisterSpace = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;
		rootParameters[1].DescriptorTable.pDescriptorRanges = &shadowRange;

		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
		sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.MipLODBias = 0.0f;
		sampler.MaxAnisotropy = 1;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
		sampler.MinLOD = 0.0f;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = 0;
		sampler.RegisterSpace = 0;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(rootParameters);
		desc.pParameters = rootParameters;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers = &sampler;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[ShadowDebugViewer] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[ShadowDebugViewer] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"ShadowDebugViewer.RootSignature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateShadowViewerPso(ID3D12RootSignature* rootSignature, GPUProgram* program, DXGI_FORMAT colorFormat) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = MakeAlphaBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeDepthDisabledDesc();
		desc.InputLayout = { nullptr, 0 };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = colorFormat == DXGI_FORMAT_UNKNOWN ? GetBackBufferFormat() : colorFormat;
		desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[ShadowDebugViewer] PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"ShadowDebugViewer.PSO",
			0);
		return pso;
	}
}

bool ShadowDebugRenderer::Init() {
	if (!mRootSignature) {
		mRootSignature = CreateShadowViewerRootSignature();
	}
	return IsReady();
}

bool ShadowDebugRenderer::IsReady() const {
	return mRootSignature != nullptr;
}

bool ShadowDebugRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat) {
	if (mPipelineState && mPsoColorFormat == colorFormat) {
		return true;
	}
	ReleasePipelineState();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/shadow_viewer_vs.hlsl", L"Res/shadow_viewer_ps.hlsl");
	if (!program) {
		return false;
	}
	mPipelineState = CreateShadowViewerPso(mRootSignature, program, colorFormat);
	mPsoColorFormat = colorFormat;
	return mPipelineState != nullptr;
}

void ShadowDebugRenderer::Draw(const RenderFrameContext& ctx, ID3D12Resource* shadowMap, uint32_t cascadeIndex, float contrast) {
	if (!ctx.cmd || !shadowMap || ctx.colorRtv.ptr == 0) {
		return;
	}
	if (!Init() || !EnsurePipelineState(ctx.colorFormat)) {
		return;
	}

	const D3D12_RESOURCE_DESC shadowDesc = shadowMap->GetDesc();
	const uint32_t cascadeCount = (std::max)(1u, static_cast<uint32_t>(shadowDesc.DepthOrArraySize));
	Constants constants = {};
	constants.cascadeIndex = static_cast<float>((std::min)(cascadeIndex, cascadeCount - 1u));
	constants.contrast = (std::max)(0.1f, (std::min)(contrast, 64.0f));
	constants.nearDepth = 0.0f;
	constants.farDepth = 1.0f;
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	auto* srvHeap = DescriptorAllocator::AllocateTransientShaderHeap(1);
	if (!constantsAddress || !srvHeap) return;
	WriteShadowMapSrv(shadowMap, srvHeap->GetCPUDescriptorHandleForHeapStart());

	D3D12_VIEWPORT oldViewport = {};
	D3D12_RECT oldScissor = {};
	D3D12_VIEWPORT viewport = {};
	viewport.TopLeftX = 16.0f;
	viewport.TopLeftY = 48.0f;
	viewport.Width = 320.0f;
	viewport.Height = 320.0f;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	D3D12_RECT scissor = {};
	scissor.left = static_cast<LONG>(viewport.TopLeftX);
	scissor.top = static_cast<LONG>(viewport.TopLeftY);
	scissor.right = static_cast<LONG>(viewport.TopLeftX + viewport.Width);
	scissor.bottom = static_cast<LONG>(viewport.TopLeftY + viewport.Height);

	ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	ctx.cmd->SetGraphicsRootSignature(mRootSignature);
	ctx.cmd->SetPipelineState(mPipelineState);
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, constantsAddress);
	ID3D12DescriptorHeap* heaps[] = { srvHeap };
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetGraphicsRootDescriptorTable(1, srvHeap->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->DrawInstanced(3, 1, 0, 0);

	oldViewport.TopLeftX = 0.0f;
	oldViewport.TopLeftY = 0.0f;
	oldViewport.Width = static_cast<float>(GetD3D12ViewportWidth());
	oldViewport.Height = static_cast<float>(GetD3D12ViewportHeight());
	oldViewport.MinDepth = 0.0f;
	oldViewport.MaxDepth = 1.0f;
	oldScissor.left = 0;
	oldScissor.top = 0;
	oldScissor.right = static_cast<LONG>(GetD3D12ViewportWidth());
	oldScissor.bottom = static_cast<LONG>(GetD3D12ViewportHeight());
	ctx.cmd->RSSetViewports(1, &oldViewport);
	ctx.cmd->RSSetScissorRects(1, &oldScissor);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->Reset();
	}
}

void ShadowDebugRenderer::Shutdown() {
	ReleasePipelineState();
	DeferredReleaseAndNull(mRootSignature, "ShadowDebugViewer.RootSignature");
}

void ShadowDebugRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPipelineState, "ShadowDebugViewer.PSO");
	mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
}
