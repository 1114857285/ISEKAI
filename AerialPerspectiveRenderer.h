#pragma once

#include "Camera.h"
#include "DescriptorAllocator.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include <cmath>
#include <wrl/client.h>

// Composites atmospheric light into the opaque HDR target. The graph provides
// read-only scene depth and the HDR render target. No scene color copy is needed.
class AerialPerspectiveRenderer {
public:
	bool Init(DXGI_FORMAT colorFormat) {
		if (mAttemptedColorFormat == colorFormat) return mPipelineState != nullptr;
		Shutdown();
		mAttemptedColorFormat = colorFormat;
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) return false;
		D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { colorFormat };
		const UINT required = D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE;
		if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
			(support.Support1 & required) != required) return false;

		D3D12_DESCRIPTOR_RANGE depthRange = {};
		depthRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		depthRange.NumDescriptors = 1;
		D3D12_ROOT_PARAMETER parameters[2] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants.Num32BitValues = sizeof(Constants) / sizeof(UINT);
		parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[1].DescriptorTable.NumDescriptorRanges = 1;
		parameters[1].DescriptorTable.pDescriptorRanges = &depthRange;
		parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		D3D12_ROOT_SIGNATURE_DESC root = {};
		root.NumParameters = _countof(parameters);
		root.pParameters = parameters;
		Microsoft::WRL::ComPtr<ID3DBlob> serialized;
		if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1,
			serialized.GetAddressOf(), nullptr))) return false;
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
		if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(),
			serialized->GetBufferSize(), IID_PPV_ARGS(rootSignature.GetAddressOf())))) return false;

		GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/indirect_ao_apply_vs.hlsl", L"Res/aerial_perspective_ps.hlsl");
		if (!program || !program->mVertexShader.pShaderBytecode || !program->mFragmentShader.pShaderBytecode) return false;
		D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline = {};
		pipeline.pRootSignature = rootSignature.Get();
		pipeline.VS = program->mVertexShader;
		pipeline.PS = program->mFragmentShader;
		pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		ForwardRenderTargetLayout::Make(colorFormat, DXGI_FORMAT_UNKNOWN).ApplyTo(pipeline);
		pipeline.SampleDesc.Count = 1;
		pipeline.SampleMask = UINT_MAX;
		pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		pipeline.RasterizerState.DepthClipEnable = TRUE;
		pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		pipeline.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
		pipeline.DepthStencilState.BackFace = pipeline.DepthStencilState.FrontFace;
		pipeline.BlendState = InitDefaultBlendDesc();
		auto& blend = pipeline.BlendState.RenderTarget[0];
		blend.BlendEnable = TRUE;
		blend.SrcBlend = D3D12_BLEND_ONE;
		blend.DestBlend = D3D12_BLEND_SRC_ALPHA;
		blend.BlendOp = D3D12_BLEND_OP_ADD;
		blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
		if (FAILED(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&mPipelineState)))) return false;
		mRootSignature = rootSignature.Detach();
		RegisterGpuResource(mRootSignature, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0,
			"AerialPerspective.Root", L"Aerial Perspective Root");
		RegisterGpuResource(mPipelineState, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0,
			"AerialPerspective.PSO", L"Aerial Perspective Composite");
		mColorFormat = colorFormat;
		return true;
	}

	void Draw(const RenderFrameContext& ctx, float baseHeightMeters) const {
		if (!mPipelineState || !ctx.cmd || !ctx.colorRtv.ptr || ctx.colorFormat != mColorFormat ||
			!ctx.camera || !ctx.projection || !ctx.sceneDepthResource) return;
		const auto depthDesc = ctx.sceneDepthResource->GetDesc();
		if (depthDesc.Format != DXGI_FORMAT_R24G8_TYPELESS || depthDesc.SampleDesc.Count != 1 ||
			depthDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || depthDesc.DepthOrArraySize != 1 ||
			!depthDesc.Width || !depthDesc.Height) return;
		DirectX::XMVECTOR determinant;
		const auto inverse = DirectX::XMMatrixInverse(&determinant, ctx.camera->mViewMatrix * *ctx.projection);
		const float determinantValue = DirectX::XMVectorGetX(determinant);
		if (!std::isfinite(determinantValue) || determinantValue == 0.0f) return;
		Constants constants = {};
		DirectX::XMStoreFloat4x4(&constants.inverseViewProjection, inverse);
		constants.cameraAndBaseHeight = ctx.cameraPosition;
		constants.cameraAndBaseHeight.w = baseHeightMeters;
		constants.sunDirectionAndStrength = ctx.shadowFrameConstantsCpu
			? ctx.shadowFrameConstantsCpu->lightDirection : ShadowFrameConstants{}.lightDirection;

		ID3D12Device* device = GetDirect3DDevice();
		if (!device) return;
		DescriptorAllocation descriptor = DescriptorAllocator::AllocateShaderVisible(1, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::Temporary, "AerialPerspective.DepthDescriptors", L"Aerial Perspective Depth Descriptor");
		if (!descriptor.IsValid()) return;
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(ctx.sceneDepthResource, &srv, descriptor.CpuHandle());
		ID3D12DescriptorHeap* heaps[] = { descriptor.heap };
		ctx.cmd->SetDescriptorHeaps(1, heaps);
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(depthDesc.Width), static_cast<float>(depthDesc.Height), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, static_cast<LONG>(depthDesc.Width), static_cast<LONG>(depthDesc.Height) };
		ctx.cmd->RSSetViewports(1, &viewport);
		ctx.cmd->RSSetScissorRects(1, &scissor);
		ctx.cmd->SetGraphicsRoot32BitConstants(0, sizeof(Constants) / sizeof(UINT), &constants, 0);
		ctx.cmd->SetGraphicsRootDescriptorTable(1, descriptor.GpuHandle());
		ctx.cmd->DrawInstanced(3, 1, 0, 0);
		DescriptorAllocator::Release(descriptor, "AerialPerspective.DepthDescriptors");
		if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	}

	void Shutdown() {
		DeferredReleaseAndNull(mPipelineState, "AerialPerspective.PSO");
		DeferredReleaseAndNull(mRootSignature, "AerialPerspective.Root");
		mColorFormat = DXGI_FORMAT_UNKNOWN;
		mAttemptedColorFormat = DXGI_FORMAT_UNKNOWN;
	}

private:
	struct Constants {
		DirectX::XMFLOAT4X4 inverseViewProjection;
		DirectX::XMFLOAT4 cameraAndBaseHeight;
		DirectX::XMFLOAT4 sunDirectionAndStrength;
	};
	static_assert(sizeof(Constants) == 24 * sizeof(UINT));
	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	DXGI_FORMAT mColorFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT mAttemptedColorFormat = DXGI_FORMAT_UNKNOWN;
};
