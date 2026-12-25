/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "RenderFrameContext.h"
#include <cstdint>

class FullScreenQuadMeshComponent;
class Node;

struct GBufferRuntimeDesc {
	int width = 0;
	int height = 0;
	DXGI_FORMAT albedoFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	DXGI_FORMAT normalRoughnessFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	DXGI_FORMAT materialFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	DXGI_FORMAT objectIdFormat = DXGI_FORMAT_R32_UINT;
	DXGI_FORMAT materialIdFormat = DXGI_FORMAT_R32_UINT;
};

struct GBufferFrameResources {
	static constexpr int TargetCount = 5;

	ID3D12Resource* target[TargetCount] = {};
	DXGI_FORMAT format[TargetCount] = {};
	D3D12_CPU_DESCRIPTOR_HANDLE rtv[TargetCount] = {};
	D3D12_CPU_DESCRIPTOR_HANDLE srv[TargetCount] = {};
	ID3D12DescriptorHeap* srvHeap = nullptr;
};

class GBufferRenderer {
public:
	enum Target : int {
		Albedo = 0,
		NormalRoughness = 1,
		Material = 2,
		ObjectId = 3,
		MaterialId = 4,
		TargetCount = 5
	};

	bool Init(ID3D12GraphicsCommandList* cmd, int width, int height);
	bool Resize(ID3D12GraphicsCommandList* cmd, int width, int height);
	bool IsReady() const;
	void Shutdown();
	void BeginFrame(std::uint64_t serial);
	bool ResolveFromForward(const RenderFrameContext& ctx, ID3D12Resource* hdrColor, ID3D12Resource* depth,
		ID3D12Resource* surfacePayload);
	// Validity means this frame recorded the resolve draw, not GPU completion.
	// RenderGraph owns the target transitions before downstream consumption.
	bool IsResolveValid(std::uint64_t serial) const;
	ID3D12Resource* GetValidTargetResource(Target target, std::uint64_t serial) const;
	void DrawDebug(const RenderFrameContext& ctx, Target target);

	const GBufferRuntimeDesc& GetDesc() const { return mDesc; }
	GBufferFrameResources GetFrameResources() const;
	// Allocation/graph registration only; use the valid getter to consume data.
	ID3D12Resource* GetTargetResource(Target target) const;
	DXGI_FORMAT GetTargetFormat(Target target) const;
	D3D12_CPU_DESCRIPTOR_HANDLE GetTargetRtv(Target target) const;

private:
	struct TargetResource {
		ID3D12Resource* resource = nullptr;
		GpuResourceHandle resourceHandle = {};
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};

	bool EnsureResources(int width, int height);
	bool EnsureResolvePipeline();
	bool EnsureDebugNode(ID3D12GraphicsCommandList* cmd);
	bool CreateTarget(Target target, DXGI_FORMAT format);
	void ReleaseTargets(const char* reason);
	void RebuildDescriptors();
	D3D12_CPU_DESCRIPTOR_HANDLE OutputSrvCpuHandle(Target target) const;

	GBufferRuntimeDesc mDesc = {};
	TargetResource mTargets[TargetCount] = {};
	ID3D12DescriptorHeap* mRtvHeap = nullptr;
	ID3D12DescriptorHeap* mSrvHeap = nullptr;
	GpuResourceHandle mRtvHeapHandle = {};
	GpuResourceHandle mSrvHeapHandle = {};
	ID3D12RootSignature* mResolveRootSignature = nullptr;
	ID3D12PipelineState* mResolvePso = nullptr;
	FullScreenQuadMeshComponent* mFullscreenQuad = nullptr;
	Node* mDebugNode = nullptr;
	std::uint64_t mResolveFrameSerial = 0;
	bool mHasResolveFrame = false;
	bool mResolveValid = false;
};
