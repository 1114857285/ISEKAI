#pragma once

#include "Direct3D12.h"
#include "SurfaceMarkSystem.h"

#include <array>
#include <cstddef>
#include <vector>

struct RenderFrameContext;

struct SurfaceMarkRendererStats {
	size_t activeMarks = 0;
	size_t renderedMarks = 0;
	size_t drawCalls = 0;
	size_t uploadBytes = 0;
};

class SurfaceMarkRenderer {
public:
	bool Init();
	bool Prepare(DXGI_FORMAT colorFormat);
	void Draw(const RenderFrameContext& ctx, const SurfaceMarkSystem& system);
	void InvalidateSceneResources();
	void Shutdown();

	SurfaceMarkRendererStats GetLastStats() const { return mLastStats; }

private:
	struct GpuSurfaceMark {
		DirectX::XMFLOAT4 centerRadius = {};
		DirectX::XMFLOAT4 colorOpacity = {};
		DirectX::XMFLOAT4 params = {};
		DirectX::XMFLOAT4 shape = {};
		// Conservative NDC bounds (minX, minY, maxX, maxY). The pixel shader
		// reconstructs the actual ground receiver from scene depth inside it.
		DirectX::XMFLOAT4 clipRect = {};
	};

	static constexpr size_t FrameBufferCount = 3;
	bool EnsurePipelineState(DXGI_FORMAT colorFormat);
	bool EnsureUploadBuffers();
	void ReleasePipelineState();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	std::array<ID3D12Resource*, FrameBufferCount> mConstantBuffers = {};
	ID3D12DescriptorHeap* mSrvHeap = nullptr;
	ID3D12DescriptorHeap* mReadOnlyDsvHeap = nullptr;
	ID3D12Resource* mDepthSrvResource = nullptr;
	std::array<ID3D12Resource*, FrameBufferCount> mInstanceBuffers = {};
	std::array<void*, FrameBufferCount> mInstanceMapped = {};
	std::vector<GpuSurfaceMark> mScratchInstances;
	DXGI_FORMAT mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	SurfaceMarkRendererStats mLastStats = {};
};
