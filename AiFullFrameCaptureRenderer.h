#pragma once

#include "Direct3D12.h"

struct RenderFrameContext;
class Node;

class AiFullFrameCaptureRenderer {
public:
	bool Prepare(
		ID3D12GraphicsCommandList* cmd,
		uint32_t outputWidth,
		uint32_t outputHeight,
		DXGI_FORMAT outputFormat);
	bool Draw(
		const RenderFrameContext& ctx,
		ID3D12Resource* sourceResource,
		DXGI_FORMAT sourceFormat,
		uint32_t sourceWidth,
		uint32_t sourceHeight);
	ID3D12Resource* GetOutputResource() const;
	void Shutdown();

private:
	bool EnsureNode(ID3D12GraphicsCommandList* cmd);
	bool EnsureOutput(uint32_t width, uint32_t height, DXGI_FORMAT format);
	void ReleaseOutput(const char* reason);

	Node* mNode = nullptr;
	ID3D12Resource* mOutputTexture = nullptr;
	ID3D12DescriptorHeap* mRtvHeap = nullptr;
	GpuResourceHandle mOutputTextureHandle = {};
	GpuResourceHandle mRtvHeapHandle = {};
	D3D12_CPU_DESCRIPTOR_HANDLE mRtv = {};
	uint32_t mWidth = 0;
	uint32_t mHeight = 0;
	DXGI_FORMAT mFormat = DXGI_FORMAT_UNKNOWN;
};
