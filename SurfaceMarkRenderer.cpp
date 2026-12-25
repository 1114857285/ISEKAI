#include "SurfaceMarkRenderer.h"

#include "Camera.h"
#include "FrameResources.h"
#include "RenderFrameContext.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace DirectX;

namespace {
	struct SurfaceMarkFrameConstants {
		XMFLOAT4X4 viewProjection = {};
		XMFLOAT4X4 invProjection = {};
		XMFLOAT4X4 invView = {};
		XMFLOAT4 screenParams = {};
	};

	D3D12_RESOURCE_DESC MakeBufferDesc(UINT64 byteSize) {
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = byteSize;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		return desc;
	}

	D3D12_BLEND_DESC MakeAlphaBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		D3D12_RENDER_TARGET_BLEND_DESC target = {};
		target.BlendEnable = TRUE;
		target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		target.BlendOp = D3D12_BLEND_OP_ADD;
		target.SrcBlendAlpha = D3D12_BLEND_ONE;
		target.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (D3D12_RENDER_TARGET_BLEND_DESC& slot : blend.RenderTarget) {
			slot = target;
		}
		return blend;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		// Each mark is a conservative screen-space rectangle. It has no projection
		// volume faces whose winding should be culled, and cannot be cut open by the
		// camera near plane like the old cube proxy.
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthClipEnable = TRUE;
		return raster;
	}

	D3D12_DEPTH_STENCIL_DESC MakeGroundReceiverStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = FALSE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		// Primitive characters write bit 0 while rendering opaque depth. Surface
		// marks sample that same depth through an SRV and bind a read-only DSV so the
		// fixed-function stencil test rejects corpses/actors before the pixel shader.
		depth.StencilEnable = TRUE;
		depth.StencilReadMask = 0x01;
		depth.StencilWriteMask = 0x00;
		depth.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
		depth.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
		depth.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
		depth.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_EQUAL;
		depth.BackFace = depth.FrontFace;
		return depth;
	}

	ID3D12RootSignature* CreateSurfaceMarkRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}

		D3D12_DESCRIPTOR_RANGE textureRange = {};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = 1;
		textureRange.BaseShaderRegister = 0;
		textureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER parameters[3] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[0].Descriptor.ShaderRegister = 0;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		parameters[1].DescriptorTable.NumDescriptorRanges = 1;
		parameters[1].DescriptorTable.pDescriptorRanges = &textureRange;
		parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		parameters[2].Descriptor.ShaderRegister = 2;

		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
		sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = 0;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers = &sampler;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT serializeHr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(serializeHr)) {
			if (error) {
				std::printf("[SurfaceMarks] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}

		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(
			0,
			signature->GetBufferPointer(),
			signature->GetBufferSize(),
			IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(createHr)) {
			std::printf("[SurfaceMarks] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(createHr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"SurfaceMarks.RootSignature",
			L"Surface Marks Root Signature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateSurfaceMarkPso(ID3D12RootSignature* rootSignature, GPUProgram* program, DXGI_FORMAT colorFormat) {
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
		desc.DepthStencilState = MakeGroundReceiverStencilDesc();
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = colorFormat;
		desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			std::printf("[SurfaceMarks] PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"SurfaceMarks.PSO",
			L"Surface Marks PSO");
		return pso;
	}

	void WriteDepthSrv(ID3D12Resource* resource, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
		desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		desc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		desc.Texture2D.MipLevels = 1;
		GetDirect3DDevice()->CreateShaderResourceView(resource, &desc, handle);
	}

	void WriteReadOnlyDepthDsv(ID3D12Resource* resource, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_DEPTH_STENCIL_VIEW_DESC desc = {};
		desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		desc.Flags = static_cast<D3D12_DSV_FLAGS>(
			D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL);
		desc.Texture2D.MipSlice = 0;
		GetDirect3DDevice()->CreateDepthStencilView(resource, &desc, handle);
	}

	bool BuildConservativeClipRect(
		const GroundSurfaceMarkDesc& mark,
		const XMMATRIX& viewProjection,
		float viewportWidth,
		float viewportHeight,
		XMFLOAT4& outClipRect) {
		const float radius = (std::max)(mark.radius, 0.01f) * 1.05f;
		const float requestedHalfHeight = (std::max)(mark.projectionHeight * 0.5f, 0.06f);
		const float halfHeight = (std::min)(
			requestedHalfHeight,
			mark.kind == GroundSurfaceMarkKind::Blood ? 0.12f : 0.18f);
		const float rotation = static_cast<float>(mark.seed & 0xffffu) * 0.0000958738f;
		const float cs = std::cos(rotation);
		const float sn = std::sin(rotation);

		float minX = 1.0e30f;
		float minY = 1.0e30f;
		float maxX = -1.0e30f;
		float maxY = -1.0e30f;
		bool anyPositiveW = false;
		bool anyInFrontOfNearPlane = false;
		bool crossesNearPlane = false;

		for (int yIndex = 0; yIndex < 2; ++yIndex) {
			const float localY = yIndex == 0 ? -halfHeight : halfHeight;
			for (int zIndex = 0; zIndex < 2; ++zIndex) {
				const float localZ = zIndex == 0 ? -radius : radius;
				for (int xIndex = 0; xIndex < 2; ++xIndex) {
					const float localX = xIndex == 0 ? -radius : radius;
					const float rotatedX = localX * cs - localZ * sn;
					const float rotatedZ = localX * sn + localZ * cs;
					const XMVECTOR world = XMVectorSet(
						mark.position.x + rotatedX,
						mark.position.y + localY,
						mark.position.z + rotatedZ,
						1.0f);
					const XMVECTOR clip = XMVector4Transform(world, viewProjection);
					XMFLOAT4 clipValue = {};
					XMStoreFloat4(&clipValue, clip);
					if (!std::isfinite(clipValue.x) || !std::isfinite(clipValue.y) ||
						!std::isfinite(clipValue.z) || !std::isfinite(clipValue.w)) {
						outClipRect = { -1.0f, -1.0f, 1.0f, 1.0f };
						return true;
					}

					if (clipValue.w > 0.0001f) {
						anyPositiveW = true;
					}
					// D3D's visible near half-space is z >= 0 with positive w. If a
					// bound touches it, projected corner division is not a finite screen
					// bound. Use full-screen coverage and let depth reconstruction reject.
					if (clipValue.w <= 0.0001f || clipValue.z <= 0.0001f) {
						crossesNearPlane = true;
						continue;
					}

					anyInFrontOfNearPlane = true;
					const float inverseW = 1.0f / clipValue.w;
					const float ndcX = clipValue.x * inverseW;
					const float ndcY = clipValue.y * inverseW;
					minX = (std::min)(minX, ndcX);
					minY = (std::min)(minY, ndcY);
					maxX = (std::max)(maxX, ndcX);
					maxY = (std::max)(maxY, ndcY);
				}
			}
		}

		if (crossesNearPlane && anyPositiveW) {
			outClipRect = { -1.0f, -1.0f, 1.0f, 1.0f };
			return true;
		}
		if (!anyInFrontOfNearPlane || maxX < -1.0f || minX > 1.0f || maxY < -1.0f || minY > 1.0f) {
			return false;
		}

		// Cover sub-pixel projection and floating-point differences between CPU
		// bounds and shader reconstruction without materially increasing overdraw.
		const float padX = 4.0f / (std::max)(viewportWidth, 1.0f);
		const float padY = 4.0f / (std::max)(viewportHeight, 1.0f);
		outClipRect = {
			(std::max)(-1.0f, minX - padX),
			(std::max)(-1.0f, minY - padY),
			(std::min)(1.0f, maxX + padX),
			(std::min)(1.0f, maxY + padY)
		};
		return outClipRect.x < outClipRect.z && outClipRect.y < outClipRect.w;
	}

}

bool SurfaceMarkRenderer::Init() {
	if (mRootSignature && mConstantBuffers[0] && mConstantBuffers[1] && mConstantBuffers[2] && mSrvHeap && mReadOnlyDsvHeap) {
		return EnsureUploadBuffers();
	}
	if (!mRootSignature) {
		mRootSignature = CreateSurfaceMarkRootSignature();
	}
	for (size_t i = 0; i < FrameBufferCount; ++i) {
		if (!mConstantBuffers[i]) {
			mConstantBuffers[i] = GenConstantBuffer(
				256,
				GpuResourceOwnerKind::FeatureOwned,
				"SurfaceMarks.Constants",
				L"Surface Marks Constants");
		}
	}
	if (!mSrvHeap) {
		mSrvHeap = CreateDescriptorHeap(
			1,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"SurfaceMarks.SrvHeap",
			L"Surface Marks SRV Heap");
	}
	if (!mReadOnlyDsvHeap) {
		mReadOnlyDsvHeap = CreateDescriptorHeap(
			1,
			D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
			GpuResourceOwnerKind::FeatureOwned,
			"SurfaceMarks.ReadOnlyDsvHeap",
			L"Surface Marks Read-Only DSV Heap");
	}
	mScratchInstances.reserve(SurfaceMarkSystem::MaxGroundMarks);
	return mRootSignature && mConstantBuffers[0] && mConstantBuffers[1] && mConstantBuffers[2] &&
		mSrvHeap && mReadOnlyDsvHeap && EnsureUploadBuffers();
}

bool SurfaceMarkRenderer::Prepare(DXGI_FORMAT colorFormat) {
	return colorFormat != DXGI_FORMAT_UNKNOWN && Init() && EnsurePipelineState(colorFormat);
}

void SurfaceMarkRenderer::Draw(const RenderFrameContext& ctx, const SurfaceMarkSystem& system) {
	mLastStats = {};
	mLastStats.activeMarks = system.GetActiveGroundMarkCount();
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !ctx.sceneDepthResource ||
		ctx.colorRtv.ptr == 0 || mLastStats.activeMarks == 0 || !Prepare(ctx.colorFormat)) {
		return;
	}

	const XMMATRIX viewProjection = ctx.camera->mViewMatrix * *ctx.projection;
	const auto depthDesc = ctx.sceneDepthResource->GetDesc();
	const float width = static_cast<float>(depthDesc.Width);
	const float height = static_cast<float>(depthDesc.Height);
	mScratchInstances.clear();
	for (const GroundSurfaceMark& mark : system.GetGroundMarks()) {
		if (!mark.active || mark.desc.opacity <= 0.001f || mark.desc.radius <= 0.01f) {
			continue;
		}
		const float lifeT = mark.desc.lifetime > 0.001f ? mark.age / mark.desc.lifetime : 1.0f;
		const float fadeT = (std::max)(0.0f, (std::min)(1.0f, (lifeT - 0.72f) / 0.28f));
		const float fade = 1.0f - fadeT * fadeT * (3.0f - 2.0f * fadeT);
		if (fade <= 0.001f) {
			continue;
		}
		XMFLOAT4 clipRect = {};
		if (!BuildConservativeClipRect(mark.desc, viewProjection, width, height, clipRect)) {
			continue;
		}
		GpuSurfaceMark gpu = {};
		gpu.centerRadius = { mark.desc.position.x, mark.desc.position.y, mark.desc.position.z, mark.desc.radius };
		gpu.colorOpacity = { mark.desc.color.x, mark.desc.color.y, mark.desc.color.z, mark.desc.opacity * fade };
		gpu.params = {
			static_cast<float>((mark.desc.seed & 0xffffu)) * 0.0000958738f,
			static_cast<float>(mark.desc.kind),
			static_cast<float>(mark.desc.seed & 0x00ffffffu) / static_cast<float>(0x01000000u),
			mark.desc.projectionHeight
		};
		gpu.shape = { mark.desc.importance, lifeT, 0.0f, 0.0f };
		gpu.clipRect = clipRect;
		mScratchInstances.push_back(gpu);
	}
	if (mScratchInstances.empty()) {
		return;
	}

	const FrameResourcesStats frameStats = FrameResources::GetStats();
	const size_t frameIndex = static_cast<size_t>(frameStats.activeFrameIndex) % FrameBufferCount;
	std::memcpy(mInstanceMapped[frameIndex], mScratchInstances.data(), mScratchInstances.size() * sizeof(GpuSurfaceMark));

	SurfaceMarkFrameConstants constants = {};
	XMStoreFloat4x4(&constants.viewProjection, viewProjection);
	XMVECTOR determinant = {};
	XMStoreFloat4x4(&constants.invProjection, XMMatrixInverse(&determinant, *ctx.projection));
	XMStoreFloat4x4(&constants.invView, XMMatrixInverse(&determinant, ctx.camera->mViewMatrix));
	constants.screenParams = { width, height, 1.0f / width, 1.0f / height };
	UpdateConstantBuffer(mConstantBuffers[frameIndex], &constants, sizeof(constants));

	D3D12_CPU_DESCRIPTOR_HANDLE depthHandle = mSrvHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_CPU_DESCRIPTOR_HANDLE readOnlyDepthHandle = mReadOnlyDsvHeap->GetCPUDescriptorHandleForHeapStart();
	if (mDepthSrvResource != ctx.sceneDepthResource) {
		WriteDepthSrv(ctx.sceneDepthResource, depthHandle);
		WriteReadOnlyDepthDsv(ctx.sceneDepthResource, readOnlyDepthHandle);
		mDepthSrvResource = ctx.sceneDepthResource;
	}

	ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, &readOnlyDepthHandle);
	ctx.cmd->OMSetStencilRef(0u);
	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, width, height, 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	ID3D12DescriptorHeap* heaps[] = { mSrvHeap };
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetGraphicsRootSignature(mRootSignature);
	ctx.cmd->SetPipelineState(mPipelineState);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, mConstantBuffers[frameIndex]->GetGPUVirtualAddress());
	ctx.cmd->SetGraphicsRootDescriptorTable(1, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->SetGraphicsRootShaderResourceView(2, mInstanceBuffers[frameIndex]->GetGPUVirtualAddress());
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->DrawInstanced(6, static_cast<UINT>(mScratchInstances.size()), 0, 0);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->Reset();
	}

	mLastStats.renderedMarks = mScratchInstances.size();
	mLastStats.drawCalls = 1;
	mLastStats.uploadBytes = mScratchInstances.size() * sizeof(GpuSurfaceMark);
}

void SurfaceMarkRenderer::Shutdown() {
	ReleasePipelineState();
	DeferredReleaseAndNull(mRootSignature, "SurfaceMarks.RootSignature");
	for (ID3D12Resource*& constantBuffer : mConstantBuffers) {
		DeferredReleaseAndNull(constantBuffer, "SurfaceMarks.Constants");
	}
	DeferredReleaseAndNull(mSrvHeap, "SurfaceMarks.SrvHeap");
	DeferredReleaseAndNull(mReadOnlyDsvHeap, "SurfaceMarks.ReadOnlyDsvHeap");
	mDepthSrvResource = nullptr;
	for (size_t i = 0; i < FrameBufferCount; ++i) {
		if (mInstanceBuffers[i] && mInstanceMapped[i]) {
			mInstanceBuffers[i]->Unmap(0, nullptr);
			mInstanceMapped[i] = nullptr;
		}
		DeferredReleaseAndNull(mInstanceBuffers[i], "SurfaceMarks.InstanceUpload");
	}
	mScratchInstances.clear();
	mLastStats = {};
}

bool SurfaceMarkRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat) {
	if (mPipelineState && mPsoColorFormat == colorFormat) {
		return true;
	}
	ReleasePipelineState();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/surface_mark_vs.hlsl", L"Res/surface_mark_ps.hlsl");
	if (!program) {
		return false;
	}
	mPipelineState = CreateSurfaceMarkPso(mRootSignature, program, colorFormat);
	mPsoColorFormat = colorFormat;
	return mPipelineState != nullptr;
}

bool SurfaceMarkRenderer::EnsureUploadBuffers() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return false;
	}
	const UINT64 byteSize = static_cast<UINT64>(SurfaceMarkSystem::MaxGroundMarks * sizeof(GpuSurfaceMark));
	for (size_t i = 0; i < FrameBufferCount; ++i) {
		if (mInstanceBuffers[i] && mInstanceMapped[i]) {
			continue;
		}
		D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
		D3D12_RESOURCE_DESC desc = MakeBufferDesc(byteSize);
		const HRESULT createHr = device->CreateCommittedResource(
			&heap,
			D3D12_HEAP_FLAG_NONE,
			&desc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(&mInstanceBuffers[i]));
		if (FAILED(createHr)) {
			std::printf("[SurfaceMarks] Instance upload create failed frame=%zu hr=0x%08X\n", i, static_cast<unsigned int>(createHr));
			return false;
		}
		D3D12_RANGE readRange = { 0, 0 };
		if (FAILED(mInstanceBuffers[i]->Map(0, &readRange, &mInstanceMapped[i])) || !mInstanceMapped[i]) {
			std::printf("[SurfaceMarks] Instance upload map failed frame=%zu\n", i);
			DeferredReleaseAndNull(mInstanceBuffers[i], "SurfaceMarks.InstanceUpload");
			mInstanceMapped[i] = nullptr;
			return false;
		}
		RegisterGpuResource(mInstanceBuffers[i],
			GpuResourceCategory::UploadBuffer,
			GpuResourceOwnerKind::FeatureOwned,
			byteSize,
			"SurfaceMarks.InstanceUpload",
			L"Surface Marks Instance Upload");
	}
	return true;
}

void SurfaceMarkRenderer::InvalidateSceneResources() {
	// ResizeScene replaces the depth resource. Do not keep a descriptor-cache hit
	// if the allocator happens to reuse the same COM object address.
	mDepthSrvResource = nullptr;
}

void SurfaceMarkRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPipelineState, "SurfaceMarks.PSO");
	mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
}
