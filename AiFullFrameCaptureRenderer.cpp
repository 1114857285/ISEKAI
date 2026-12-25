#include "AiFullFrameCaptureRenderer.h"

#include "Camera.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"

#include <cstdio>

namespace {
bool IsSupportedCaptureFormat(DXGI_FORMAT format) {
	switch (format) {
	case DXGI_FORMAT_R8G8B8A8_UNORM:
	case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
	case DXGI_FORMAT_B8G8R8A8_UNORM:
	case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
		return true;
	default:
		return false;
	}
}
}

bool AiFullFrameCaptureRenderer::Prepare(
	ID3D12GraphicsCommandList* cmd,
	uint32_t outputWidth,
	uint32_t outputHeight,
	DXGI_FORMAT outputFormat) {
	if (!cmd || outputWidth == 0 || outputHeight == 0 || !IsSupportedCaptureFormat(outputFormat)) return false;
	return EnsureNode(cmd) && EnsureOutput(outputWidth, outputHeight, outputFormat);
}

bool AiFullFrameCaptureRenderer::Draw(
	const RenderFrameContext& ctx,
	ID3D12Resource* sourceResource,
	DXGI_FORMAT sourceFormat,
	uint32_t sourceWidth,
	uint32_t sourceHeight) {
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !mNode || !mNode->mStaticMeshComponent ||
		!mNode->mStaticMeshComponent->mMaterial || !mOutputTexture || !mRtvHeap ||
		!sourceResource || sourceWidth == 0 || sourceHeight == 0) return false;

	Material* material = mNode->mStaticMeshComponent->mMaterial;
	material->SetTexture(0, sourceFormat, sourceResource, GpuResourceOwnership::Borrowed);
	material->SetVec4(2, static_cast<float>(sourceWidth), static_cast<float>(sourceHeight),
		static_cast<float>(mWidth), static_cast<float>(mHeight));
	const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(mWidth), static_cast<float>(mHeight), 0.0f, 1.0f };
	const D3D12_RECT scissor = { 0, 0, static_cast<LONG>(mWidth), static_cast<LONG>(mHeight) };
	const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	ctx.cmd->OMSetRenderTargets(1, &mRtv, FALSE, nullptr);
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	ctx.cmd->ClearRenderTargetView(mRtv, clearColor, 0, nullptr);
	DirectX::XMMATRIX projection = *ctx.projection;
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	mNode->Draw(ctx.cmd, projection, camera, mFormat, DXGI_FORMAT_D24_UNORM_S8_UINT, ctx.commandStateCache);
	return true;
}

ID3D12Resource* AiFullFrameCaptureRenderer::GetOutputResource() const { return mOutputTexture; }

void AiFullFrameCaptureRenderer::Shutdown() {
	if (mNode) DeleteNodeCpu(mNode);
	ReleaseOutput("AiFullFrameCaptureRenderer.Shutdown");
}

bool AiFullFrameCaptureRenderer::EnsureNode(ID3D12GraphicsCommandList* cmd) {
	if (mNode) return true;
	if (!cmd) return false;
	mNode = new Node;
	FullScreenQuadMeshComponent* mesh = new FullScreenQuadMeshComponent;
	mesh->Init(cmd);
	Material* material = new Material(L"Res/fsq_vs.hlsl", L"Res/ai_full_frame_capture_downsample_ps.hlsl");
	material->SetPrimitiveType(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	material->EnableDepthTest(false);
	material->SetDepthWrite(false);
	material->SetCullMode(D3D12_CULL_MODE_NONE);
	mesh->mMaterial = material;
	mNode->mStaticMeshComponent = mesh;
	return true;
}

bool AiFullFrameCaptureRenderer::EnsureOutput(uint32_t width, uint32_t height, DXGI_FORMAT format) {
	if (mOutputTexture && mRtvHeap && mWidth == width && mHeight == height && mFormat == format) return true;
	ReleaseOutput("AiFullFrameCaptureRenderer.Resize");
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_CLEAR_VALUE clearValue = {};
	clearValue.Format = format;
	clearValue.Color[3] = 1.0f;
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, &clearValue, IID_PPV_ARGS(&mOutputTexture));
	if (FAILED(hr) || !mOutputTexture) {
		std::printf("[AI Capture] Full-frame output creation failed %ux%u hr=0x%08X.\n", width, height, static_cast<unsigned int>(hr));
		ReleaseOutput("AiFullFrameCaptureRenderer.CreateFailed");
		return false;
	}
	mOutputTexture->SetName(L"AI Full Frame Capture Downsample");
	mOutputTextureHandle = RegisterGpuResource(mOutputTexture, GpuResourceCategory::RenderTarget,
		GpuResourceOwnerKind::FeatureOwned, static_cast<UINT64>(width) * static_cast<UINT64>(height) * 4ull,
		"AiFullFrameCaptureDownsample", L"AI Full Frame Capture Downsample");
	mRtvHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, GpuResourceOwnerKind::FeatureOwned,
		"AiFullFrameCaptureRTVHeap", L"AI Full Frame Capture RTV Heap");
	if (!mRtvHeap) {
		ReleaseOutput("AiFullFrameCaptureRenderer.RtvCreateFailed");
		return false;
	}
	mRtvHeapHandle = FindGpuResourceHandle(mRtvHeap);
	mRtv = mRtvHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
	rtvDesc.Format = format;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	rtvDesc.Texture2D.MipSlice = 0;
	GetDirect3DDevice()->CreateRenderTargetView(mOutputTexture, &rtvDesc, mRtv);
	mWidth = width;
	mHeight = height;
	mFormat = format;
	return true;
}

void AiFullFrameCaptureRenderer::ReleaseOutput(const char* reason) {
	DeferredReleaseAndNull(mOutputTexture, reason ? reason : "AiFullFrameCaptureRenderer.Output");
	DeferredReleaseAndNull(mRtvHeap, "AiFullFrameCaptureRenderer.RtvHeap");
	mOutputTextureHandle = {};
	mRtvHeapHandle = {};
	mRtv = {};
	mWidth = 0;
	mHeight = 0;
	mFormat = DXGI_FORMAT_UNKNOWN;
}
