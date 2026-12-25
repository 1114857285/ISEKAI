/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "BloomRenderer.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"

#include <algorithm>
#include <climits>
#include <cstdio>

namespace {
Node* CreateBloomFullscreenNode(ID3D12GraphicsCommandList* cmd, LPCWSTR pixelShaderPath) {
	if (!cmd || !pixelShaderPath) {
		return nullptr;
	}
	Node* node = new Node;
	FullScreenQuadMeshComponent* mesh = new FullScreenQuadMeshComponent;
	mesh->Init(cmd);
	Material* material = new Material(L"Res/fsq_vs.hlsl", pixelShaderPath);
	material->SetPrimitiveType(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	material->EnableDepthTest(false);
	material->SetDepthWrite(false);
	material->SetCullMode(D3D12_CULL_MODE_NONE);
	mesh->mMaterial = material;
	node->mStaticMeshComponent = mesh;
	return node;
}

int ClampBloomQuality(int quality) {
	return (std::max)(0, (std::min)(quality, 3));
}

bool UsesStableBloomFilter(PostLookProfile profile) {
	return profile == PostLookProfile::Studio;
}
}

bool BloomRenderer::Prepare(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdrColorBuffer) {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	mActive = false;
	if (!settings.postBloomEnabled || !settings.postBloomPyramid || !cmd || !hdrColorBuffer) {
		return false;
	}
	if (settings.postBloomStrength <= 0.0001f) {
		return false;
	}
	const D3D12_RESOURCE_DESC desc = hdrColorBuffer->GetDesc();
	if (desc.Width <= 2 || desc.Height <= 2) {
		return false;
	}
	const int hdrWidth = static_cast<int>((std::min)(desc.Width, static_cast<UINT64>(INT_MAX)));
	const int hdrHeight = static_cast<int>((std::min)(static_cast<UINT64>(desc.Height), static_cast<UINT64>(INT_MAX)));
	const int desiredLevels = ComputeDesiredLevelCount(hdrWidth, hdrHeight);
	if (desiredLevels <= 0) {
		return false;
	}
	if (!EnsureNodes(cmd)) {
		return false;
	}
	if (!EnsureLevels(hdrWidth, hdrHeight, desiredLevels)) {
		return false;
	}
	mActive = mLevelCount > 0;
	return mActive;
}

bool BloomRenderer::IsActive() const {
	return mActive && mLevelCount > 0;
}

int BloomRenderer::GetLevelCount() const {
	return mActive ? mLevelCount : 0;
}

ID3D12Resource* BloomRenderer::GetLevelResource(int index) const {
	if (index < 0 || index >= mLevelCount) {
		return nullptr;
	}
	return mLevels[index].texture;
}

BloomPyramidDesc BloomRenderer::GetPyramidDesc() const {
	BloomPyramidDesc desc = {};
	desc.enabled = IsActive();
	desc.levelCount = desc.enabled ? mLevelCount : 0;
	desc.format = mFormat;
	for (int i = 0; i < desc.levelCount && i < BloomPyramidDesc::MaxLevels; ++i) {
		desc.levels[i] = mLevels[i].texture;
	}
	return desc;
}

void BloomRenderer::DrawPrefilter(const RenderFrameContext& ctx, ID3D12Resource* hdrColorBuffer) {
	if (!IsActive() || !mPrefilterNode || !hdrColorBuffer || !ctx.cmd) {
		return;
	}
	Material* material = mPrefilterNode->mStaticMeshComponent ? mPrefilterNode->mStaticMeshComponent->mMaterial : nullptr;
	if (!material) {
		return;
	}
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	const float threshold = (std::max)(0.0f, (std::min)(settings.postBloomThreshold, 64.0f));
	const float softKnee = (std::max)(0.0f, (std::min)(settings.postBloomSoftKnee, 1.0f));
	material->SetVec4(2, threshold, softKnee, UsesStableBloomFilter(settings.postLookProfile) ? 1.0f : 0.0f, 0.0f);
	material->SetTexture(0, hdrColorBuffer->GetDesc().Format, hdrColorBuffer, GpuResourceOwnership::Borrowed);
	DrawNodeToLevel(ctx, mPrefilterNode, mLevels[0]);
}

void BloomRenderer::DrawDownsample(const RenderFrameContext& ctx, int targetLevel) {
	if (!IsActive() || targetLevel <= 0 || targetLevel >= mLevelCount || targetLevel >= MaxLevels || !ctx.cmd) {
		return;
	}
	Node* node = mDownsampleNodes[targetLevel];
	if (!node) {
		return;
	}
	ID3D12Resource* source = mLevels[targetLevel - 1].texture;
	if (!source) {
		return;
	}
	Material* material = node->mStaticMeshComponent ? node->mStaticMeshComponent->mMaterial : nullptr;
	if (!material) {
		return;
	}
	material->SetVec4(2, 0.0f, 0.0f, UsesStableBloomFilter(GetDebugRuntimeSettings().postLookProfile) ? 1.0f : 0.0f, 0.0f);
	material->SetTexture(0, mFormat, source, GpuResourceOwnership::Borrowed);
	DrawNodeToLevel(ctx, node, mLevels[targetLevel]);
}

void BloomRenderer::Shutdown() {
	DeleteNodeCpu(mPrefilterNode);
	for (Node*& node : mDownsampleNodes) {
		DeleteNodeCpu(node);
	}
	for (Level& level : mLevels) {
		ReleaseLevel(level, "BloomRenderer.Shutdown");
	}
	mLevelCount = 0;
	mSourceWidth = 0;
	mSourceHeight = 0;
	mQuality = -1;
	mActive = false;
}

bool BloomRenderer::EnsureNodes(ID3D12GraphicsCommandList* cmd) {
	if (!mPrefilterNode) {
		mPrefilterNode = CreateBloomFullscreenNode(cmd, L"Res/bloom_prefilter_ps.hlsl");
	}
	bool downsampleReady = true;
	for (int i = 1; i < MaxLevels; ++i) {
		if (!mDownsampleNodes[i]) {
			mDownsampleNodes[i] = CreateBloomFullscreenNode(cmd, L"Res/bloom_downsample_ps.hlsl");
		}
		downsampleReady = downsampleReady && mDownsampleNodes[i];
	}
	return mPrefilterNode && downsampleReady;
}

bool BloomRenderer::EnsureLevels(int hdrWidth, int hdrHeight, int desiredLevels) {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	const int quality = ClampBloomQuality(settings.postBloomQuality);
	if (mSourceWidth == hdrWidth && mSourceHeight == hdrHeight && mQuality == quality && mLevelCount == desiredLevels) {
		bool allReady = true;
		for (int i = 0; i < mLevelCount; ++i) {
			allReady = allReady && mLevels[i].texture && mLevels[i].rtvHeap;
		}
		if (allReady) {
			return true;
		}
	}

	for (Level& level : mLevels) {
		ReleaseLevel(level, "BloomRenderer.Resize");
	}
	mSourceWidth = hdrWidth;
	mSourceHeight = hdrHeight;
	mQuality = quality;
	mLevelCount = desiredLevels;

	int width = (std::max)(2, hdrWidth / 2);
	int height = (std::max)(2, hdrHeight / 2);
	for (int i = 0; i < mLevelCount; ++i) {
		if (!CreateLevel(i, width, height)) {
			mLevelCount = i;
			return i > 0;
		}
		width = (std::max)(2, width / 2);
		height = (std::max)(2, height / 2);
	}
	return true;
}

bool BloomRenderer::CreateLevel(int index, int width, int height) {
	if (index < 0 || index >= MaxLevels || width <= 0 || height <= 0) {
		return false;
	}
	Level& level = mLevels[index];
	ReleaseLevel(level, "BloomRenderer.CreateLevel");
	level.width = width;
	level.height = height;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = static_cast<UINT64>(width);
	desc.Height = static_cast<UINT>(height);
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = mFormat;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

	D3D12_CLEAR_VALUE clearValue = {};
	clearValue.Format = mFormat;
	clearValue.Color[0] = 0.0f;
	clearValue.Color[1] = 0.0f;
	clearValue.Color[2] = 0.0f;
	clearValue.Color[3] = 0.0f;

	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		&clearValue,
		IID_PPV_ARGS(&level.texture));
	if (FAILED(hr) || !level.texture) {
		printf("[Bloom] Failed to create level %d %dx%d hr=0x%08X.\n", index, width, height, static_cast<unsigned int>(hr));
		return false;
	}
	wchar_t name[64] = {};
	swprintf_s(name, L"Bloom Pyramid Level %d", index);
	level.texture->SetName(name);
	level.textureHandle = RegisterGpuResource(level.texture,
		GpuResourceCategory::RenderTarget,
		GpuResourceOwnerKind::FeatureOwned,
		static_cast<UINT64>(width) * static_cast<UINT64>(height) * 8ull,
		"BloomPyramidLevel",
		name);

	level.rtvHeap = CreateDescriptorHeap(1,
		D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
		GpuResourceOwnerKind::FeatureOwned,
		"BloomRTVHeap",
		L"Bloom RTV Heap");
	if (!level.rtvHeap) {
		ReleaseLevel(level, "BloomRenderer.CreateLevelFailed");
		return false;
	}
	level.rtvHeapHandle = FindGpuResourceHandle(level.rtvHeap);
	level.rtv = level.rtvHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
	rtvDesc.Format = mFormat;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	rtvDesc.Texture2D.MipSlice = 0;
	GetDirect3DDevice()->CreateRenderTargetView(level.texture, &rtvDesc, level.rtv);
	return true;
}

void BloomRenderer::ReleaseLevel(Level& level, const char* reason) {
	DeferredReleaseAndNull(level.texture, reason ? reason : "BloomLevelTexture");
	DeferredReleaseAndNull(level.rtvHeap, "BloomLevelRTVHeap");
	level.textureHandle = {};
	level.rtvHeapHandle = {};
	level.rtv = {};
	level.width = 0;
	level.height = 0;
}

void BloomRenderer::DrawNodeToLevel(const RenderFrameContext& ctx, Node* node, Level& level) {
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !node || !level.texture || !level.rtvHeap) {
		return;
	}
	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(level.width), static_cast<float>(level.height), 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, level.width, level.height };
	const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	ctx.cmd->OMSetRenderTargets(1, &level.rtv, FALSE, nullptr);
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);
	ctx.cmd->ClearRenderTargetView(level.rtv, clearColor, 0, nullptr);

	DirectX::XMMATRIX projection = *ctx.projection;
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	node->Draw(ctx.cmd, projection, camera, mFormat, DXGI_FORMAT_D24_UNORM_S8_UINT, ctx.commandStateCache);
}

int BloomRenderer::ComputeDesiredLevelCount(int hdrWidth, int hdrHeight) const {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	const int quality = ClampBloomQuality(settings.postBloomQuality);
	int desired = 3 + quality;
	desired = (std::max)(1, (std::min)(desired, MaxLevels));
	int width = (std::max)(2, hdrWidth / 2);
	int height = (std::max)(2, hdrHeight / 2);
	int possible = 0;
	for (int i = 0; i < MaxLevels; ++i) {
		if (width < 2 || height < 2) {
			break;
		}
		++possible;
		width /= 2;
		height /= 2;
	}
	return (std::max)(0, (std::min)(desired, possible));
}
