#pragma once
#include "Direct3D12.h"
#include "DescriptorAllocator.h"
#include "RenderFrameContext.h"
#include <algorithm>
#include <cmath>

// Header-only forward-lighting composite. The graph owns all resource states:
// HDR=RENDER_TARGET, actual I=PIXEL_SHADER_RESOURCE, valid AO=GENERIC_READ.
// There is deliberately no whole-HDR fallback when this contract is unavailable.
class IndirectAoCompositeRenderer {
public:
	bool Init(ID3D12GraphicsCommandList*, DXGI_FORMAT colorFormat) {
		if (IsReady() && mColorFormat == colorFormat) return true;
		Shutdown();
		ID3D12Device* device = GetDirect3DDevice();
		D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { colorFormat };
		const D3D12_FORMAT_SUPPORT1 required = static_cast<D3D12_FORMAT_SUPPORT1>(D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE);
		if (!device || colorFormat == DXGI_FORMAT_UNKNOWN ||
			FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
			(support.Support1 & required) != required) {
			printf("[IndirectAO] HDR format %d lacks render-target reverse-subtract blend support; no fallback\n", colorFormat);
			return false;
		}
		D3D12_DESCRIPTOR_RANGE range = {};
		range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		range.NumDescriptors = 2;
		range.BaseShaderRegister = 0;
		range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
		D3D12_ROOT_PARAMETER parameters[2] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants.ShaderRegister = 0;
		parameters[0].Constants.Num32BitValues = 2;
		parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[1].DescriptorTable.NumDescriptorRanges = 1;
		parameters[1].DescriptorTable.pDescriptorRanges = &range;
		parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.MaxAnisotropy = 1;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = 0;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
		rootDesc.NumParameters = _countof(parameters);
		rootDesc.pParameters = parameters;
		rootDesc.NumStaticSamplers = 1;
		rootDesc.pStaticSamplers = &sampler;
		ID3DBlob* serialized = nullptr;
		ID3DBlob* errors = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors);
		if (FAILED(hr)) {
			printf("[IndirectAO] root serialization failed hr=0x%08X %s\n", static_cast<unsigned int>(hr), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
			if (errors) errors->Release();
			if (serialized) serialized->Release();
			return false;
		}
		if (errors) errors->Release();
		hr = device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&mRootSignature));
		serialized->Release();
		if (FAILED(hr) || !mRootSignature) {
			printf("[IndirectAO] root creation failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return false;
		}
		RegisterGpuResource(mRootSignature, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0, "IndirectAO.Root", L"Actual Indirect AO Root");
		GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/indirect_ao_apply_vs.hlsl", L"Res/indirect_ao_apply_ps.hlsl");
		if (!program || !program->mVertexShader.pShaderBytecode || !program->mFragmentShader.pShaderBytecode) {
			printf("[IndirectAO] composite shaders unavailable; no fallback\n");
			Shutdown();
			return false;
		}
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = mRootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		ForwardRenderTargetLayout::Make(colorFormat, DXGI_FORMAT_UNKNOWN).ApplyTo(desc);
		desc.SampleDesc.Count = 1;
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		desc.RasterizerState.DepthClipEnable = TRUE;
		desc.DepthStencilState.DepthEnable = FALSE;
		desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		desc.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
		desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
		desc.BlendState = InitDefaultBlendDesc();
		D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
		blend.BlendEnable = TRUE;
		blend.SrcBlend = D3D12_BLEND_ONE;
		blend.DestBlend = D3D12_BLEND_ONE;
		blend.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
		blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
		hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&mPipelineState));
		if (FAILED(hr) || !mPipelineState) {
			printf("[IndirectAO] reverse-subtract PSO failed hr=0x%08X; no fallback\n", static_cast<unsigned int>(hr));
			Shutdown();
			return false;
		}
		RegisterGpuResource(mPipelineState, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0, "IndirectAO.PSO", L"Actual Indirect AO Composite");
		mColorFormat = colorFormat;
		return true;
	}
	bool IsReady() const { return mRootSignature && mPipelineState; }
	bool Apply(const RenderFrameContext& ctx, ID3D12Resource* indirectResource, DXGI_FORMAT indirectFormat,
		ID3D12Resource* aoResource, DXGI_FORMAT aoFormat, float intensity, float minimumAO) {
		if (!IsReady() || !ctx.cmd || !ctx.colorRtv.ptr || ctx.colorFormat != mColorFormat ||
			!indirectResource || !aoResource || !std::isfinite(intensity) || !std::isfinite(minimumAO)) {
			printf("[IndirectAO] Apply missing ready/valid-current resource contract; no fallback\n");
			return false;
		}
		const D3D12_RESOURCE_DESC indirectDesc = indirectResource->GetDesc();
		const D3D12_RESOURCE_DESC aoDesc = aoResource->GetDesc();
		if (indirectFormat != DXGI_FORMAT_R32G32B32A32_FLOAT ||
			(aoFormat != DXGI_FORMAT_R16_FLOAT && aoFormat != DXGI_FORMAT_R32_FLOAT) ||
			indirectDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || indirectDesc.Format != indirectFormat ||
			indirectDesc.DepthOrArraySize != 1 || indirectDesc.SampleDesc.Count != 1 || !indirectDesc.Width || !indirectDesc.Height ||
			aoDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || aoDesc.Format != aoFormat ||
			aoDesc.DepthOrArraySize != 1 || aoDesc.SampleDesc.Count != 1 || !aoDesc.Width || !aoDesc.Height ||
			indirectResource == aoResource) {
			printf("[IndirectAO] Apply incompatible I/AO texture contract; no fallback\n");
			return false;
		}
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) return false;
		D3D12_FEATURE_DATA_FORMAT_SUPPORT indirectSupport = { indirectFormat }, aoSupport = { aoFormat };
		if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &indirectSupport, sizeof(indirectSupport))) ||
			FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &aoSupport, sizeof(aoSupport))) ||
			(indirectSupport.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) == 0 ||
			(aoSupport.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) == 0) {
			printf("[IndirectAO] Apply lacks I-load/AO-sample format support; no fallback\n");
			return false;
		}
		// A per-draw immutable descriptor allocation avoids overwriting a heap
		// still referenced by an earlier queued frame. Release is fence-deferred.
		DescriptorAllocation descriptors = DescriptorAllocator::AllocateShaderVisible(2, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::Temporary, "IndirectAO.DrawDescriptors", L"Indirect AO Draw Descriptors");
		if (!descriptors.IsValid()) {
			printf("[IndirectAO] Apply descriptor allocation failed; no fallback\n");
			return false;
		}
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = 1;
		srv.Format = indirectFormat;
		device->CreateShaderResourceView(indirectResource, &srv, descriptors.CpuHandle(0));
		srv.Format = aoFormat;
		device->CreateShaderResourceView(aoResource, &srv, descriptors.CpuHandle(1));
		ID3D12DescriptorHeap* heaps[] = { descriptors.heap };
		ctx.cmd->SetDescriptorHeaps(1, heaps);
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
		const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(indirectDesc.Width), static_cast<float>(indirectDesc.Height), 0.0f, 1.0f };
		const D3D12_RECT scissor = { 0, 0, static_cast<LONG>(indirectDesc.Width), static_cast<LONG>(indirectDesc.Height) };
		ctx.cmd->RSSetViewports(1, &viewport);
		ctx.cmd->RSSetScissorRects(1, &scissor);
		const float constants[] = { (std::max)(0.0f, (std::min)(1.0f, intensity)), (std::max)(0.0f, (std::min)(1.0f, minimumAO)) };
		ctx.cmd->SetGraphicsRoot32BitConstants(0, 2, constants, 0);
		ctx.cmd->SetGraphicsRootDescriptorTable(1, descriptors.GpuHandle());
		ctx.cmd->DrawInstanced(3, 1, 0, 0);
		DescriptorAllocator::Release(descriptors, "IndirectAO.DrawDescriptors");
		if (ctx.commandStateCache) ctx.commandStateCache->Reset();
		return true;
	}
	void Shutdown() {
		DeferredReleaseAndNull(mPipelineState, "IndirectAO.PSO");
		DeferredReleaseAndNull(mRootSignature, "IndirectAO.Root");
		mColorFormat = DXGI_FORMAT_UNKNOWN;
	}
private:
	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	DXGI_FORMAT mColorFormat = DXGI_FORMAT_UNKNOWN;
};
