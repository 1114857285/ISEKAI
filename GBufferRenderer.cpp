/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "GBufferRenderer.h"

#include "Camera.h"
#include "DescriptorAllocator.h"
#include "FrameResources.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RendererCleanup.h"
#include "UploadManager.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {
constexpr int kOutputSrvBase = 0;
constexpr int kResolveInputCount = 3;
constexpr int kSrvCount = GBufferRenderer::TargetCount;

struct GBufferOneShotFault {
	bool enabled = false;
	std::uint64_t afterFrame = 0;
	bool triggered = false;
	std::uint64_t triggerFrame = 0;
	bool ShouldFail(std::uint64_t serial) {
		if (!enabled || triggered || serial <= afterFrame) return false;
		triggered = true;
		triggerFrame = serial;
		return true;
	}
};

GBufferOneShotFault& GBufferFaultInjection() {
	static GBufferOneShotFault fault = [] {
		wchar_t text[32] = {};
		const DWORD length = GetEnvironmentVariableW(L"DX12_GBUFFER_FAIL_RESOLVE_ONCE_AFTER_FRAME", text, _countof(text));
		if (length == 0) return GBufferOneShotFault{};
		bool digits = length < _countof(text);
		if (digits) for (DWORD i = 0; i < length; ++i) digits = digits && text[i] >= L'0' && text[i] <= L'9';
		wchar_t* end = nullptr;
		errno = 0;
		std::uint64_t afterFrame = digits ? std::wcstoull(text, &end, 10) : 0;
		if (!digits || errno == ERANGE || !end || *end != L'\0') {
			printf("[GBuffer.Fault] invalid_after_frame enabled=0 triggered=0\n");
			return GBufferOneShotFault{};
		}
		printf("[GBuffer.Fault] armed after_frame=%llu enabled=1 triggered=0 kind=resolve_pipeline_failure_simulation\n",
			static_cast<unsigned long long>(afterFrame));
		return GBufferOneShotFault{ true, afterFrame, false, 0 };
	}();
	return fault;
}

bool GBufferResolveResult(std::uint64_t serial, bool success, bool valid, const char* reason) {
	const auto& fault = GBufferFaultInjection();
	if (fault.triggered && serial >= fault.triggerFrame && serial - fault.triggerFrame <= 2) {
		printf("[GBuffer.Frame] serial=%llu success=%d resolve_valid=%d reason=%s\n",
			static_cast<unsigned long long>(serial), success ? 1 : 0, valid ? 1 : 0, reason);
	}
	return success;
}

struct GBufferResolveConstants {
	DirectX::XMFLOAT4X4 invProjection = {};
	DirectX::XMFLOAT4X4 invView = {};
	DirectX::XMFLOAT4 screenParams = {}; // width, height, invWidth, invHeight
	DirectX::XMFLOAT4 options = {}; // x=normal strength, y=enabled
};

DXGI_FORMAT TargetSrvFormat(DXGI_FORMAT format) {
	return format;
}

UINT64 EstimateTargetBytes(int width, int height, DXGI_FORMAT format) {
	const UINT64 pixels = static_cast<UINT64>((std::max)(1, width)) * static_cast<UINT64>((std::max)(1, height));
	switch (format) {
	case DXGI_FORMAT_R16G16B16A16_FLOAT:
		return pixels * 8ull;
	case DXGI_FORMAT_R8G8B8A8_UNORM:
	case DXGI_FORMAT_R32_UINT:
		return pixels * 4ull;
	default:
		return pixels * 8ull;
	}
}

ID3D12RootSignature* CreateGBufferResolveRootSignature() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}

	D3D12_DESCRIPTOR_RANGE textureRange = {};
	textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	textureRange.NumDescriptors = kResolveInputCount;
	textureRange.BaseShaderRegister = 0;
	textureRange.RegisterSpace = 0;
	textureRange.OffsetInDescriptorsFromTableStart = 0;

	D3D12_ROOT_PARAMETER rootParameters[2] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[0].Descriptor.ShaderRegister = 0;
	rootParameters[0].Descriptor.RegisterSpace = 0;

	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;
	rootParameters[1].DescriptorTable.pDescriptorRanges = &textureRange;

	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MipLODBias = 0.0f;
	sampler.MaxAnisotropy = 1;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
	sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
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
			printf("[GBuffer] Resolve root signature serialize failed: %s\n",
				static_cast<const char*>(error->GetBufferPointer()));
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
		printf("[GBuffer] Resolve root signature create failed: 0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(rootSignature,
		GpuResourceCategory::GlobalObject,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"GBuffer.ResolveRootSignature",
		L"GBuffer Resolve Root Signature");
	return rootSignature;
}

ID3D12PipelineState* CreateGBufferResolvePso(ID3D12RootSignature* rootSignature, const GBufferRuntimeDesc& desc) {
	ID3D12Device* device = GetDirect3DDevice();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/gbuffer_fullscreen_vs.hlsl", L"Res/gbuffer_from_forward_ps.hlsl");
	if (!device || !rootSignature || !program) {
		return nullptr;
	}

	D3D12_INPUT_ELEMENT_DESC inputElements[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 4, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};

	D3D12_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D12_FILL_MODE_SOLID;
	rasterizer.CullMode = D3D12_CULL_MODE_NONE;
	rasterizer.DepthClipEnable = TRUE;

	D3D12_DEPTH_STENCIL_DESC depthStencil = {};
	depthStencil.DepthEnable = FALSE;
	depthStencil.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	depthStencil.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
	depthStencil.StencilEnable = FALSE;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	psoDesc.pRootSignature = rootSignature;
	psoDesc.VS = program->mVertexShader;
	psoDesc.PS = program->mFragmentShader;
	psoDesc.BlendState = InitDefaultBlendDesc();
	psoDesc.BlendState.IndependentBlendEnable = TRUE;
	for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
		psoDesc.BlendState.RenderTarget[i].BlendEnable = FALSE;
		psoDesc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	}
	psoDesc.SampleMask = UINT_MAX;
	psoDesc.RasterizerState = rasterizer;
	psoDesc.DepthStencilState = depthStencil;
	psoDesc.InputLayout = { inputElements, _countof(inputElements) };
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.NumRenderTargets = GBufferRenderer::TargetCount;
	psoDesc.RTVFormats[GBufferRenderer::Albedo] = desc.albedoFormat;
	psoDesc.RTVFormats[GBufferRenderer::NormalRoughness] = desc.normalRoughnessFormat;
	psoDesc.RTVFormats[GBufferRenderer::Material] = desc.materialFormat;
	psoDesc.RTVFormats[GBufferRenderer::ObjectId] = desc.objectIdFormat;
	psoDesc.RTVFormats[GBufferRenderer::MaterialId] = desc.materialIdFormat;
	psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleDesc.Quality = 0;

	ID3D12PipelineState* pso = nullptr;
	const HRESULT hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pso));
	if (FAILED(hr)) {
		printf("[GBuffer] Resolve PSO create failed hr=0x%08X.\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(pso,
		GpuResourceCategory::PipelineState,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"GBuffer.ResolvePso",
		L"GBuffer Resolve PSO");
	return pso;
}
}

bool GBufferRenderer::Init(ID3D12GraphicsCommandList* cmd, int width, int height) {
	Shutdown();
	mDesc.width = (std::max)(1, width);
	mDesc.height = (std::max)(1, height);
	if (!EnsureResources(mDesc.width, mDesc.height)) {
		return false;
	}
	if (!mFullscreenQuad && cmd) {
		mFullscreenQuad = new FullScreenQuadMeshComponent;
		mFullscreenQuad->Init(cmd);
	}
	EnsureDebugNode(cmd);
	return IsReady();
}

bool GBufferRenderer::Resize(ID3D12GraphicsCommandList* cmd, int width, int height) {
	mResolveValid = false;
	if (width <= 0 || height <= 0) {
		return false;
	}
	if (mDesc.width == width && mDesc.height == height && IsReady()) {
		return true;
	}
	mDesc.width = width;
	mDesc.height = height;
	ReleaseTargets("GBuffer.Resize");
	const bool ready = EnsureResources(width, height);
	if (!mFullscreenQuad && cmd) {
		mFullscreenQuad = new FullScreenQuadMeshComponent;
		mFullscreenQuad->Init(cmd);
	}
	EnsureDebugNode(cmd);
	return ready && IsReady();
}

bool GBufferRenderer::IsReady() const {
	return mTargets[Albedo].resource &&
		mTargets[NormalRoughness].resource &&
		mTargets[Material].resource &&
		mTargets[ObjectId].resource &&
		mTargets[MaterialId].resource &&
		mRtvHeap &&
		mSrvHeap &&
		mFullscreenQuad && mFullscreenQuad->mVBO &&
		mFullscreenQuad->mVBOView.BufferLocation != 0 &&
		mFullscreenQuad->mVBOView.StrideInBytes == sizeof(StaticMeshVertexData) &&
		mFullscreenQuad->mVBOView.SizeInBytes >= sizeof(StaticMeshVertexData) * 4;
}

void GBufferRenderer::Shutdown() {
	mResolveValid = false;
	mHasResolveFrame = false;
	ReleaseTargets("GBuffer.Shutdown");
	DeferredReleaseAndNull(mRtvHeap, "GBuffer.RTVHeap");
	DeferredReleaseAndNull(mSrvHeap, "GBuffer.SRVHeap");
	DeferredReleaseAndNull(mResolveRootSignature, "GBuffer.ResolveRootSignature");
	DeferredReleaseAndNull(mResolvePso, "GBuffer.ResolvePso");
	mRtvHeapHandle = {};
	mSrvHeapHandle = {};
	if (mFullscreenQuad) {
		mFullscreenQuad->ReleaseOwnedGpuResources("GBuffer.FullscreenQuad");
		delete mFullscreenQuad;
		mFullscreenQuad = nullptr;
	}
	DeleteNodeCpu(mDebugNode);
}

void GBufferRenderer::BeginFrame(std::uint64_t serial) {
	if (!mHasResolveFrame || mResolveFrameSerial != serial) {
		mHasResolveFrame = true;
		mResolveFrameSerial = serial;
		mResolveValid = false;
	}
}

bool GBufferRenderer::IsResolveValid(std::uint64_t serial) const {
	return mHasResolveFrame && mResolveFrameSerial == serial && mResolveValid;
}

ID3D12Resource* GBufferRenderer::GetValidTargetResource(Target target, std::uint64_t serial) const {
	return IsResolveValid(serial) ? GetTargetResource(target) : nullptr;
}

bool GBufferRenderer::ResolveFromForward(const RenderFrameContext& ctx, ID3D12Resource* hdrColor,
	ID3D12Resource* depth, ID3D12Resource* surfacePayload) {
	const std::uint64_t serial = FrameResources::GetStats().totalBegins;
	BeginFrame(serial);
	mResolveValid = false;
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !hdrColor || !depth || !IsReady() || !mFullscreenQuad) {
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "invalid_input_or_resources");
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || IsDirect3DDeviceRemoved()) {
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "device_unavailable");
	}
	if (GBufferFaultInjection().ShouldFail(serial)) {
		printf("[GBuffer.Fault] serial=%llu triggered=1 kind=resolve_pipeline_failure_simulation\n",
			static_cast<unsigned long long>(serial));
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "injected_pipeline_failure_simulation");
	}
	if (!EnsureResolvePipeline()) {
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "resolve_pipeline_unavailable");
	}
	auto* inputHeap = DescriptorAllocator::AllocateTransientShaderHeap(kResolveInputCount);
	if (!inputHeap) {
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "resolve_input_heap_unavailable");
	}
	const auto inputSrv = [inputHeap, device](UINT index) {
		auto handle = inputHeap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += static_cast<SIZE_T>(index) *
			device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		return handle;
	};

	D3D12_SHADER_RESOURCE_VIEW_DESC hdrSrv = {};
	hdrSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	hdrSrv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	hdrSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	hdrSrv.Texture2D.MostDetailedMip = 0;
	hdrSrv.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(hdrColor, &hdrSrv, inputSrv(0));

	D3D12_SHADER_RESOURCE_VIEW_DESC depthSrv = {};
	depthSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	depthSrv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	depthSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	depthSrv.Texture2D.MostDetailedMip = 0;
	depthSrv.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(depth, &depthSrv, inputSrv(1));

	if (surfacePayload) {
		const auto desc = surfacePayload->GetDesc();
		if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.Format != hdrSrv.Format ||
			desc.Width != static_cast<UINT64>(mDesc.width) || desc.Height != static_cast<UINT>(mDesc.height) ||
			desc.DepthOrArraySize != 1 || desc.SampleDesc.Count != 1) {
			surfacePayload = nullptr;
		}
	}
	device->CreateShaderResourceView(surfacePayload, &hdrSrv, inputSrv(2));

	GBufferResolveConstants constants = {};
	DirectX::XMVECTOR determinant = {};
	DirectX::XMMATRIX invProjection = DirectX::XMMatrixInverse(&determinant, *ctx.projection);
	DirectX::XMMATRIX invView = DirectX::XMMatrixInverse(&determinant, ctx.camera->mViewMatrix);
	DirectX::XMStoreFloat4x4(&constants.invProjection, invProjection);
	DirectX::XMStoreFloat4x4(&constants.invView, invView);
	const float width = static_cast<float>((std::max)(1, mDesc.width));
	const float height = static_cast<float>((std::max)(1, mDesc.height));
	constants.screenParams = { width, height, 1.0f / width, 1.0f / height };
	constants.options.z = surfacePayload ? 1.0f : 0.0f;
	const auto constantAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantAddress) {
		return GBufferResolveResult(serial, false, IsResolveValid(serial), "constant_upload_failed");
	}

	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, width, height, 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, mDesc.width, mDesc.height };
	D3D12_CPU_DESCRIPTOR_HANDLE rtvs[TargetCount] = {
		GetTargetRtv(Albedo),
		GetTargetRtv(NormalRoughness),
		GetTargetRtv(Material),
		GetTargetRtv(ObjectId),
		GetTargetRtv(MaterialId)
	};

	const float clearAlbedo[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	const float clearNormal[4] = { 0.5f, 1.0f, 0.5f, 0.65f };
	const float clearMaterial[4] = { 0.0f, 0.65f, 1.0f, 0.0f };
	const float clearId[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	ctx.cmd->OMSetRenderTargets(TargetCount, rtvs, FALSE, nullptr);
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	ctx.cmd->ClearRenderTargetView(rtvs[Albedo], clearAlbedo, 0, nullptr);
	ctx.cmd->ClearRenderTargetView(rtvs[NormalRoughness], clearNormal, 0, nullptr);
	ctx.cmd->ClearRenderTargetView(rtvs[Material], clearMaterial, 0, nullptr);
	ctx.cmd->ClearRenderTargetView(rtvs[ObjectId], clearId, 0, nullptr);
	ctx.cmd->ClearRenderTargetView(rtvs[MaterialId], clearId, 0, nullptr);

	ID3D12DescriptorHeap* heaps[] = { inputHeap };
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetGraphicsRootSignature(mResolveRootSignature);
	ctx.cmd->SetPipelineState(mResolvePso);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, constantAddress);
	ctx.cmd->SetGraphicsRootDescriptorTable(1, inputHeap->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx.cmd->IASetVertexBuffers(0, 1, &mFullscreenQuad->mVBOView);
	ctx.cmd->DrawInstanced(4, 1, 0, 0);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->Reset();
	}
	// RenderGraph supplies the RTV/SRV barriers; do not duplicate transitions
	// here or disagree with its resource-state tracker. Downstream pass getters
	// may consume this only for the same serial after their graph transitions.
	mResolveValid = true;
	return GBufferResolveResult(serial, true, IsResolveValid(serial), "draw_recorded");
}

void GBufferRenderer::DrawDebug(const RenderFrameContext& ctx, Target target) {
	const bool targetIsFloatReadable = target == Albedo || target == NormalRoughness || target == Material;
	const std::uint64_t serial = FrameResources::GetStats().totalBegins;
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !IsReady() || !mDebugNode || !targetIsFloatReadable || !IsResolveValid(serial)) {
		return;
	}
	::Material* material = mDebugNode->mStaticMeshComponent ? mDebugNode->mStaticMeshComponent->mMaterial : nullptr;
	if (!material) {
		return;
	}
	material->SetTexture(0, GetTargetFormat(target), GetValidTargetResource(target, serial), GpuResourceOwnership::Borrowed);
	material->SetVec4(2, static_cast<float>(target), 0.0f, 0.0f, 0.0f);
	DirectX::XMMATRIX projection = *ctx.projection;
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	if (ctx.colorRtv.ptr != 0) {
		ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
	}
	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(GetD3D12ViewportWidth()), static_cast<float>(GetD3D12ViewportHeight()), 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, static_cast<LONG>(GetD3D12ViewportWidth()), static_cast<LONG>(GetD3D12ViewportHeight()) };
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	mDebugNode->Draw(ctx.cmd, projection, camera, ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache);
}

GBufferFrameResources GBufferRenderer::GetFrameResources() const {
	GBufferFrameResources resources = {};
	resources.srvHeap = mSrvHeap;
	for (int i = 0; i < TargetCount; ++i) {
		resources.target[i] = mTargets[i].resource;
		resources.format[i] = mTargets[i].format;
		resources.rtv[i] = GetTargetRtv(static_cast<Target>(i));
		resources.srv[i] = OutputSrvCpuHandle(static_cast<Target>(i));
	}
	return resources;
}

ID3D12Resource* GBufferRenderer::GetTargetResource(Target target) const {
	return target >= 0 && target < TargetCount ? mTargets[target].resource : nullptr;
}

DXGI_FORMAT GBufferRenderer::GetTargetFormat(Target target) const {
	return target >= 0 && target < TargetCount ? mTargets[target].format : DXGI_FORMAT_UNKNOWN;
}

D3D12_CPU_DESCRIPTOR_HANDLE GBufferRenderer::GetTargetRtv(Target target) const {
	D3D12_CPU_DESCRIPTOR_HANDLE handle = {};
	if (!mRtvHeap || target < 0 || target >= TargetCount) {
		return handle;
	}
	handle = mRtvHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(target) * GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	return handle;
}

bool GBufferRenderer::EnsureResources(int width, int height) {
	if (!mRtvHeap) {
		mRtvHeap = CreateDescriptorHeap(TargetCount,
			D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
			GpuResourceOwnerKind::FeatureOwned,
			"GBuffer.RTVHeap",
			L"GBuffer RTV Heap");
		mRtvHeapHandle = FindGpuResourceHandle(mRtvHeap);
	}
	if (!mSrvHeap) {
		mSrvHeap = CreateDescriptorHeap(kSrvCount,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"GBuffer.SRVHeap",
			L"GBuffer SRV Heap");
		mSrvHeapHandle = FindGpuResourceHandle(mSrvHeap);
	}
	if (!mRtvHeap || !mSrvHeap) {
		return false;
	}
	mDesc.width = (std::max)(1, width);
	mDesc.height = (std::max)(1, height);
	if (!mTargets[Albedo].resource && !CreateTarget(Albedo, mDesc.albedoFormat)) {
		return false;
	}
	if (!mTargets[NormalRoughness].resource && !CreateTarget(NormalRoughness, mDesc.normalRoughnessFormat)) {
		return false;
	}
	if (!mTargets[Material].resource && !CreateTarget(Material, mDesc.materialFormat)) {
		return false;
	}
	if (!mTargets[ObjectId].resource && !CreateTarget(ObjectId, mDesc.objectIdFormat)) {
		return false;
	}
	if (!mTargets[MaterialId].resource && !CreateTarget(MaterialId, mDesc.materialIdFormat)) {
		return false;
	}
	RebuildDescriptors();
	return true;
}

bool GBufferRenderer::EnsureResolvePipeline() {
	if (!mResolveRootSignature) {
		mResolveRootSignature = CreateGBufferResolveRootSignature();
	}
	if (!mResolvePso && mResolveRootSignature) {
		mResolvePso = CreateGBufferResolvePso(mResolveRootSignature, mDesc);
	}
	return mResolveRootSignature && mResolvePso;
}

bool GBufferRenderer::EnsureDebugNode(ID3D12GraphicsCommandList* cmd) {
	if (mDebugNode || !cmd) {
		return mDebugNode != nullptr;
	}
	mDebugNode = new Node;
	FullScreenQuadMeshComponent* mesh = new FullScreenQuadMeshComponent;
	mesh->Init(cmd);
	::Material* material = new ::Material(L"Res/fsq_vs.hlsl", L"Res/gbuffer_debug_ps.hlsl");
	material->SetPrimitiveType(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	material->EnableDepthTest(false);
	material->SetDepthWrite(false);
	material->SetCullMode(D3D12_CULL_MODE_NONE);
	mesh->mMaterial = material;
	mDebugNode->mStaticMeshComponent = mesh;
	return true;
}

bool GBufferRenderer::CreateTarget(Target target, DXGI_FORMAT format) {
	if (target < 0 || target >= TargetCount || !GetDirect3DDevice()) {
		return false;
	}
	DeferredReleaseAndNull(mTargets[target].resource, "GBuffer.TargetReplace");
	mTargets[target].resourceHandle = {};
	mTargets[target].format = format;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = static_cast<UINT64>(mDesc.width);
	desc.Height = static_cast<UINT>(mDesc.height);
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

	D3D12_CLEAR_VALUE clear = {};
	clear.Format = format;
	clear.Color[0] = target == NormalRoughness ? 0.5f : 0.0f;
	clear.Color[1] = target == NormalRoughness ? 1.0f : 0.0f;
	clear.Color[2] = target == NormalRoughness ? 0.5f : 0.0f;
	clear.Color[3] = target == NormalRoughness ? 0.65f : 0.0f;

	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	ID3D12Resource* resource = nullptr;
	const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		&clear,
		IID_PPV_ARGS(&resource));
	if (FAILED(hr) || !resource) {
		printf("[GBuffer] Failed to create target %d %dx%d fmt=%d hr=0x%08X.\n",
			static_cast<int>(target),
			mDesc.width,
			mDesc.height,
			static_cast<int>(format),
			static_cast<unsigned int>(hr));
		return false;
	}

	const wchar_t* names[] = {
		L"GBuffer Albedo",
		L"GBuffer NormalRoughness",
		L"GBuffer Material",
		L"GBuffer ObjectId",
		L"GBuffer MaterialId"
	};
	const char* tags[] = {
		"GBuffer.Albedo",
		"GBuffer.NormalRoughness",
		"GBuffer.Material",
		"GBuffer.ObjectId",
		"GBuffer.MaterialId"
	};
	resource->SetName(names[target]);
	mTargets[target].resource = resource;
	mTargets[target].resourceHandle = RegisterGpuResource(resource,
		GpuResourceCategory::RenderTarget,
		GpuResourceOwnerKind::FeatureOwned,
		EstimateTargetBytes(mDesc.width, mDesc.height, format),
		tags[target],
		names[target]);
	return true;
}

void GBufferRenderer::ReleaseTargets(const char* reason) {
	for (TargetResource& target : mTargets) {
		DeferredReleaseAndNull(target.resource, reason ? reason : "GBuffer.Target");
		target.resourceHandle = {};
		target.format = DXGI_FORMAT_UNKNOWN;
	}
}

void GBufferRenderer::RebuildDescriptors() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || !mRtvHeap || !mSrvHeap) {
		return;
	}
	for (int i = 0; i < TargetCount; ++i) {
		if (!mTargets[i].resource) {
			continue;
		}
		D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
		rtvDesc.Format = mTargets[i].format;
		rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		rtvDesc.Texture2D.MipSlice = 0;
		device->CreateRenderTargetView(mTargets[i].resource, &rtvDesc, GetTargetRtv(static_cast<Target>(i)));

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = TargetSrvFormat(mTargets[i].format);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(mTargets[i].resource, &srvDesc, OutputSrvCpuHandle(static_cast<Target>(i)));
	}
}

D3D12_CPU_DESCRIPTOR_HANDLE GBufferRenderer::OutputSrvCpuHandle(Target target) const {
	D3D12_CPU_DESCRIPTOR_HANDLE handle = {};
	if (!mSrvHeap || !GetDirect3DDevice() || target < 0 || target >= TargetCount) {
		return handle;
	}
	handle = mSrvHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(kOutputSrvBase + target) * GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	return handle;
}
