/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once
#include "utils.h"
#include "Direct3D12.h"
class FrameBuffer {
public:
	static constexpr DXGI_FORMAT DepthViewFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	ForwardRenderTargetLayout GetForwardTargetLayout() const {
		return ForwardRenderTargetLayout::Make(mFormat, DepthViewFormat, GetIndirectFormat());
	}
	ID3D12DescriptorHeap* mRTVDescriptorHeap,*mDSVDescriptorHeap,* mCSRVDescriptorHeap, * mDSRVDescriptorHeap;
	ID3D12Resource* mColorBuffer,*mDSBuffer;
	ID3D12Resource* mIndirectBuffer = nullptr;
	ID3D12DescriptorHeap* mIndirectRTVDescriptorHeap = nullptr;
	ID3D12DescriptorHeap* mIndirectSRVDescriptorHeap = nullptr;
	GpuResourceHandle mIndirectBufferHandle = {};
	DXGI_FORMAT mIndirectFormat = DXGI_FORMAT_UNKNOWN;
	GpuResourceHandle mRTVDescriptorHeapHandle;
	GpuResourceHandle mDSVDescriptorHeapHandle;
	GpuResourceHandle mCSRVDescriptorHeapHandle;
	GpuResourceHandle mDSRVDescriptorHeapHandle;
	GpuResourceHandle mColorBufferHandle;
	GpuResourceHandle mDSBufferHandle;
	DXGI_FORMAT mFormat;
	int mWidth, mHeight;
	GpuResourceOwnerKind mOwner;
	FrameBuffer(GpuResourceOwnerKind owner = GpuResourceOwnerKind::SceneOwned);
	void Shutdown();
	void ReleaseOwnedGpuResources(const char* reason = "FrameBuffer");
	GpuResourceHandle GetColorBufferHandle() const;
	GpuResourceHandle GetDepthBufferHandle() const;
	void SetSize(uint32_t width, uint32_t height);
	void AttachColorBuffer(DXGI_FORMAT inFormat = DXGI_FORMAT_R32G32B32A32_FLOAT);
	bool AttachIndirectBuffer(DXGI_FORMAT inFormat = DXGI_FORMAT_R32G32B32A32_FLOAT);
	ID3D12Resource* GetIndirectResource() const { return mIndirectBuffer; }
	D3D12_CPU_DESCRIPTOR_HANDLE GetIndirectRtv() const;
	DXGI_FORMAT GetIndirectFormat() const { return mIndirectBuffer ? mIndirectFormat : DXGI_FORMAT_UNKNOWN; }
	D3D12_CPU_DESCRIPTOR_HANDLE GetDepthReadOnlyDsv() const;
	void AttachDepthBuffer();
	void Finish();
	void SetClearColor(int inIndex, float inR, float inG, float inB, float inA);
	void SetClearDepthStencil(float depth, uint32_t stencil);
	FrameBufferRT* BeginRendering(ID3D12GraphicsCommandList *inCommandList=nullptr, bool manageBarriers = true);
	void EndRendering(ID3D12GraphicsCommandList* inCommandList = nullptr, bool manageBarriers = true);
};
