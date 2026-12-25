#include "SnowTessellationRenderer.h"

#include "Camera.h"
#include "ForwardRenderTargets.h"
#include "FrameResources.h"
#include "ShadowRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <wrl/client.h>

namespace {
using namespace DirectX;
using Microsoft::WRL::ComPtr;

constexpr uint32_t kMaximumGridAxis = 512;
constexpr float kPatchMeters = 1.25f;
constexpr uint32_t kMaximumPatchAxis = 32;
constexpr float kMaximumBedAxisMeters = 128.0f;

struct SnowFrameConstants {
	XMFLOAT4X4 projection;
	XMFLOAT4X4 view;
	XMFLOAT4 camera;
	XMFLOAT4 bounds;
	XMFLOAT4 surface;
	XMUINT4 gridAndPatchCounts;
	XMFLOAT4 sun;
	XMFLOAT4 lighting;
	XMFLOAT4X4 shadowMatrices[4];
	XMFLOAT4 shadowParams;
	XMFLOAT4 shadowSplits;
	XMFLOAT4 shadowCascades;
	XMFLOAT4 pointPositionRadius[RenderFrameContext::kMaxPointLights];
	XMFLOAT4 pointColorIntensity[RenderFrameContext::kMaxPointLights];
	XMFLOAT4 cullBounds;
	XMFLOAT4 frustumPlanes[6];
};
static_assert(RenderFrameContext::kMaxPointLights == 16 && kMaxShadowCascades == 4,
	"Snow shader lighting ABI expects 16 point lights and 4 sun cascades.");
static_assert(sizeof(SnowFrameConstants) == 1152 && offsetof(SnowFrameConstants, shadowMatrices) == 224 &&
	offsetof(SnowFrameConstants, pointPositionRadius) == 528 && offsetof(SnowFrameConstants, frustumPlanes) == 1056,
	"SnowFrameConstants must match HLSL b0.");
static_assert(sizeof(XMFLOAT2) == 8, "Packed snow grid must match StructuredBuffer<float2>.");
constexpr size_t kConstantAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
constexpr size_t kGridOffset = (sizeof(SnowFrameConstants) + kConstantAlignment - 1u) & ~(kConstantAlignment - 1u);

void StoreFrustumPlanes(const XMMATRIX& view, const XMMATRIX& projection, XMFLOAT4 (&planes)[6]) {
	// The transpose exposes the X/Y/Z/W clip coefficient vectors of the
	// renderer's CPU row-vector VP convention. Plane normals point inward.
	const XMMATRIX r = XMMatrixTranspose(XMMatrixMultiply(view, projection));
	XMStoreFloat4(&planes[0], XMVectorAdd(r.r[3], r.r[0]));
	XMStoreFloat4(&planes[1], XMVectorSubtract(r.r[3], r.r[0]));
	XMStoreFloat4(&planes[2], XMVectorAdd(r.r[3], r.r[1]));
	XMStoreFloat4(&planes[3], XMVectorSubtract(r.r[3], r.r[1]));
	XMStoreFloat4(&planes[4], r.r[2]);
	XMStoreFloat4(&planes[5], XMVectorSubtract(r.r[3], r.r[2]));
}

ComPtr<ID3DBlob> CompileSnowShader(const wchar_t* path, const char* profile) {
	ComPtr<ID3DBlob> bytecode, error;
	const HRESULT hr = D3DCompileFromFile(path, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, bytecode.GetAddressOf(), error.GetAddressOf());
	if (FAILED(hr)) {
		printf("[SnowTessellation] %s compile failed (0x%08X): %s\n", profile, static_cast<unsigned>(hr),
			error ? static_cast<const char*>(error->GetBufferPointer()) : "");
		return {};
	}
	return bytecode;
}

ID3D12RootSignature* CreateSnowRoot(ID3D12Device* device) {
	D3D12_DESCRIPTOR_RANGE shadowRange = {};
	shadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	shadowRange.NumDescriptors = 1;
	shadowRange.BaseShaderRegister = 1;
	D3D12_ROOT_PARAMETER roots[3] = {};
	roots[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	roots[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	roots[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	roots[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_DOMAIN;
	roots[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	roots[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	roots[2].DescriptorTable = { 1, &shadowRange };
	D3D12_ROOT_SIGNATURE_DESC desc = {};
	desc.NumParameters = _countof(roots);
	desc.pParameters = roots;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	ComPtr<ID3DBlob> blob, error;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), error.GetAddressOf());
	if (FAILED(hr)) {
		printf("[SnowTessellation] root serialization failed (0x%08X): %s\n", static_cast<unsigned>(hr),
			error ? static_cast<const char*>(error->GetBufferPointer()) : "");
		return nullptr;
	}
	ID3D12RootSignature* root = nullptr;
	hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root));
	if (FAILED(hr)) {
		printf("[SnowTessellation] root creation failed (0x%08X)\n", static_cast<unsigned>(hr));
		return nullptr;
	}
	RegisterGpuResource(root, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0,
		"SnowTessellation.Root", L"Snow Tessellation Root");
	return root;
}
} // namespace

bool SnowTessellationRenderer::EnsurePipeline(const ForwardRenderTargetLayout& layout) {
	if (mPipelineAttempted && layout == mLayout) return mPipeline != nullptr;
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || IsDirect3DDeviceRemoved()) return false;
	DeferredReleaseAndNull(mPipeline, "SnowTessellation.PSO");
	mLayout = layout;
	mPipelineAttempted = true;
	if (!mRoot) mRoot = CreateSnowRoot(device);
	if (!mRoot) return false;

	const auto vs = CompileSnowShader(L"Res/snow_tessellation_vs.hlsl", "vs_5_0");
	const auto hs = CompileSnowShader(L"Res/snow_tessellation_hs.hlsl", "hs_5_0");
	const auto ds = CompileSnowShader(L"Res/snow_tessellation_ds.hlsl", "ds_5_0");
	const auto ps = CompileSnowShader(L"Res/snow_tessellation_ps.hlsl", "ps_5_0");
	if (!vs || !hs || !ds || !ps) return false;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = mRoot;
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.HS = { hs->GetBufferPointer(), hs->GetBufferSize() };
	desc.DS = { ds->GetBufferPointer(), ds->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.BlendState.RenderTarget[0] = {
		FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL
	};
	desc.SampleMask = UINT_MAX;
	desc.SampleDesc.Count = 1;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = TRUE;
	desc.DepthStencilState.DepthEnable = TRUE;
	desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	desc.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
	desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
	layout.ApplyTo(desc);
	const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&mPipeline));
	if (FAILED(hr)) {
		printf("[SnowTessellation] HS/DS PSO creation failed (0x%08X)\n", static_cast<unsigned>(hr));
		return false;
	}
	RegisterGpuResource(mPipeline, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0,
		"SnowTessellation.PSO", L"Snow Tessellation PSO");
	return true;
}

bool SnowTessellationRenderer::EnsureFrame(Frame& frame, size_t bytes) {
	if (!frame.shadowHeap) {
		frame.shadowHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned, "SnowTessellation.ShadowSRV", L"Snow Tessellation Shadow SRV");
	}
	if (!frame.shadowHeap) return false;
	if (frame.upload && frame.mapped && frame.bytes >= bytes) return true;
	if (frame.upload && frame.mapped) frame.upload->Unmap(0, nullptr);
	frame.mapped = nullptr;
	frame.bytes = 0;
	frame.snapshotId = 0;
	DeferredReleaseAndNull(frame.upload, "SnowTessellation.FrameUpload.Grow");
	D3D12_RESOURCE_DESC buffer = {};
	buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	buffer.Width = bytes;
	buffer.Height = 1;
	buffer.DepthOrArraySize = 1;
	buffer.MipLevels = 1;
	buffer.SampleDesc.Count = 1;
	buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	const D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&frame.upload));
	if (FAILED(hr)) {
		printf("[SnowTessellation] frame upload allocation failed (0x%08X)\n", static_cast<unsigned>(hr));
		return false;
	}
	RegisterGpuResource(frame.upload, GpuResourceCategory::UploadBuffer, GpuResourceOwnerKind::FeatureOwned, bytes,
		"SnowTessellation.FrameUpload", L"Snow Tessellation Frame Upload");
	const D3D12_RANGE noReads = { 0, 0 };
	hr = frame.upload->Map(0, &noReads, &frame.mapped);
	if (FAILED(hr) || !frame.mapped) {
		printf("[SnowTessellation] frame upload mapping failed (0x%08X)\n", static_cast<unsigned>(hr));
		DeferredReleaseAndNull(frame.upload, "SnowTessellation.FrameUpload.MapFailed");
		return false;
	}
	frame.bytes = bytes;
	return true;
}

bool SnowTessellationRenderer::Draw(const RenderFrameContext& ctx, const SnowTessellationDrawDesc& desc) {
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !ctx.colorRtv.ptr || !ctx.depthDsv.ptr ||
		ctx.colorFormat == DXGI_FORMAT_UNKNOWN || ctx.depthFormat == DXGI_FORMAT_UNKNOWN ||
		!ValidateForwardRenderTargets(ctx) || !desc.heightOffsetsMeters || !std::isfinite(desc.surfaceY) ||
		desc.gridWidth < 2 || desc.gridHeight < 2 || desc.gridWidth > kMaximumGridAxis || desc.gridHeight > kMaximumGridAxis) return false;
	const float dx = desc.maxX - desc.minX, dz = desc.maxZ - desc.minZ;
	if (!std::isfinite(dx) || !std::isfinite(dz) || dx < 0.1f || dz < 0.1f ||
		dx > kMaximumBedAxisMeters || dz > kMaximumBedAxisMeters) return false;
	const FrameResourcesStats frameStats = FrameResources::GetStats();
	if (!frameStats.totalBegins || frameStats.activeFrameIndex >= frameStats.slots ||
		!EnsurePipeline(ForwardRenderTargetLayout::Make(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat))) return false;
	if (mFrames.size() != frameStats.slots) {
		ReleaseFrames();
		mFrames.resize(frameStats.slots);
	}
	Frame& frame = mFrames[frameStats.activeFrameIndex];
	if (frame.lastDrawSerial == frameStats.totalBegins) return false;
	const size_t gridSamples = static_cast<size_t>(desc.gridWidth) * desc.gridHeight;
	const size_t gridBytes = gridSamples * sizeof(XMFLOAT2);
	if (!EnsureFrame(frame, kGridOffset + gridBytes)) return false;
	auto* mapped = static_cast<unsigned char*>(frame.mapped);
	const float* movement = desc.movementOffsetsMeters ? desc.movementOffsetsMeters : desc.heightOffsetsMeters;
	const bool reuseSnapshot = desc.snapshotId != 0 && desc.snapshotId == frame.snapshotId &&
		frame.gridWidth == desc.gridWidth && frame.gridHeight == desc.gridHeight &&
		frame.heights == desc.heightOffsetsMeters && frame.movement == movement;
	if (!reuseSnapshot) {
		// Keep the authoritative geometry and material movement in one SRV.
		// Cache only in this fence-owned slot; a reset uses a fresh snapshot ID.
		auto* grid = reinterpret_cast<XMFLOAT2*>(mapped + kGridOffset);
		float minOffset = desc.heightOffsetsMeters[0], maxOffset = minOffset;
		for (size_t i = 0; i < gridSamples; ++i) {
			const float height = desc.heightOffsetsMeters[i];
			grid[i] = { height, movement[i] };
			minOffset = (std::min)(minOffset, height);
			maxOffset = (std::max)(maxOffset, height);
		}
		frame.snapshotId = desc.snapshotId;
		frame.gridWidth = desc.gridWidth;
		frame.gridHeight = desc.gridHeight;
		frame.heights = desc.heightOffsetsMeters;
		frame.movement = movement;
		frame.minOffset = minOffset;
		frame.maxOffset = maxOffset;
	}

	const uint32_t patchX = (std::min)(kMaximumPatchAxis, static_cast<uint32_t>(std::ceil(dx / kPatchMeters)));
	const uint32_t patchZ = (std::min)(kMaximumPatchAxis, static_cast<uint32_t>(std::ceil(dz / kPatchMeters)));
	SnowFrameConstants data = {};
	XMStoreFloat4x4(&data.projection, *ctx.projection);
	XMStoreFloat4x4(&data.view, ctx.camera->mViewMatrix);
	data.camera = ctx.cameraPosition;
	data.bounds = { desc.minX, desc.minZ, dx, dz };
	data.surface = { desc.surfaceY, (desc.gridWidth - 1u) / dx, (desc.gridHeight - 1u) / dz, 0.0f };
	data.gridAndPatchCounts = { desc.gridWidth, desc.gridHeight, patchX, patchZ };
	data.sun = { 0.378f, 0.895f, -0.239f, 0.72f };
	data.lighting = { ctx.environmentLightingParams.x, ctx.environmentLightingParams.y,
		ctx.pointLightParams.z > 0.5f ? ctx.pointLightParams.x : 0.0f, ctx.pointLightParams.y };
	const bool useShadow = ctx.shadowsEnabled && ctx.shadowMap && ctx.shadowFrameConstantsCpu;
	if (ctx.shadowFrameConstantsCpu) {
		const ShadowFrameConstants& shadow = *ctx.shadowFrameConstantsCpu;
		data.sun = shadow.lightDirection;
		std::copy_n(shadow.lightViewProjection, _countof(data.shadowMatrices), data.shadowMatrices);
		data.shadowParams = shadow.shadowParams;
		data.shadowParams.x = useShadow ? shadow.shadowParams.x : 0.0f;
		data.shadowSplits = shadow.cascadeSplits;
		data.shadowCascades = shadow.cascadeParams;
	}
	std::copy_n(ctx.pointLightPositionRadius, _countof(data.pointPositionRadius), data.pointPositionRadius);
	std::copy_n(ctx.pointLightColorIntensity, _countof(data.pointColorIntensity), data.pointColorIntensity);
	const float minY = desc.surfaceY + frame.minOffset, maxY = desc.surfaceY + frame.maxOffset;
	if (ctx.mainViewFrustumCullingEnabled && std::isfinite(minY) && std::isfinite(maxY)) {
		data.cullBounds = { minY, maxY, 1.0f, 0.0f };
		StoreFrustumPlanes(ctx.camera->mViewMatrix, *ctx.projection, data.frustumPlanes);
	}
	std::memcpy(mapped, &data, sizeof(data));
	WriteShadowMapSrv(useShadow ? ctx.shadowMap : nullptr, frame.shadowHeap->GetCPUDescriptorHandleForHeapStart());
	if (!BindForwardRenderTargets(ctx)) return false;
	const D3D12_GPU_VIRTUAL_ADDRESS buffer = frame.upload->GetGPUVirtualAddress();
	const auto shadowTable = frame.shadowHeap->GetGPUDescriptorHandleForHeapStart();
	constexpr auto topology = D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST;
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRoot);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mPipeline);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, topology);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, buffer);
		ctx.commandStateCache->SetRootShaderResourceView(ctx.cmd, 1, buffer + kGridOffset);
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, frame.shadowHeap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, shadowTable);
	} else {
		ctx.cmd->SetGraphicsRootSignature(mRoot);
		ctx.cmd->SetPipelineState(mPipeline);
		ctx.cmd->IASetPrimitiveTopology(topology);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, buffer);
		ctx.cmd->SetGraphicsRootShaderResourceView(1, buffer + kGridOffset);
		ctx.cmd->SetDescriptorHeaps(1, &frame.shadowHeap);
		ctx.cmd->SetGraphicsRootDescriptorTable(2, shadowTable);
	}
	ctx.cmd->DrawInstanced(4u * patchX * patchZ, 1, 0, 0);
	frame.lastDrawSerial = frameStats.totalBegins;
	return true;
}

void SnowTessellationRenderer::ReleaseFrames() {
	for (Frame& frame : mFrames) {
		if (frame.upload && frame.mapped) frame.upload->Unmap(0, nullptr);
		DeferredReleaseAndNull(frame.upload, "SnowTessellation.FrameUpload");
		DeferredReleaseAndNull(frame.shadowHeap, "SnowTessellation.ShadowSRV");
	}
	mFrames.clear();
}

void SnowTessellationRenderer::Shutdown() {
	ReleaseFrames();
	DeferredReleaseAndNull(mPipeline, "SnowTessellation.PSO");
	DeferredReleaseAndNull(mRoot, "SnowTessellation.Root");
	mLayout = {};
	mPipelineAttempted = false;
}
