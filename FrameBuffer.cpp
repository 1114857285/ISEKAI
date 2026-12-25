/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "FrameBuffer.h"
#include "GpuResourceManager.h"

FrameBuffer::FrameBuffer(GpuResourceOwnerKind owner) {
	mRTVDescriptorHeap = nullptr;
	mDSVDescriptorHeap = nullptr;
	mCSRVDescriptorHeap = nullptr;
	mDSRVDescriptorHeap = nullptr;
	mColorBuffer = nullptr;
	mDSBuffer = nullptr;
	mRTVDescriptorHeapHandle = {};
	mDSVDescriptorHeapHandle = {};
	mCSRVDescriptorHeapHandle = {};
	mDSRVDescriptorHeapHandle = {};
	mColorBufferHandle = {};
	mDSBufferHandle = {};
	mFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	mWidth = 0;
	mHeight = 0;
	mOwner = owner;
	mRTVDescriptorHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, mOwner, "FrameBufferRTVHeap", L"FrameBuffer RTV Heap");
	mDSVDescriptorHeap = CreateDescriptorHeap(2, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, mOwner, "FrameBufferDSVHeap", L"FrameBuffer DSV Heap");
	mCSRVDescriptorHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, mOwner, "FrameBufferColorSRVHeap", L"FrameBuffer Color SRV Heap");
	mDSRVDescriptorHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, mOwner, "FrameBufferDepthSRVHeap", L"FrameBuffer Depth SRV Heap");
	mRTVDescriptorHeapHandle = FindGpuResourceHandle(mRTVDescriptorHeap);
	mDSVDescriptorHeapHandle = FindGpuResourceHandle(mDSVDescriptorHeap);
	mCSRVDescriptorHeapHandle = FindGpuResourceHandle(mCSRVDescriptorHeap);
	mDSRVDescriptorHeapHandle = FindGpuResourceHandle(mDSRVDescriptorHeap);
}
void FrameBuffer::Shutdown() {
	ReleaseOwnedGpuResources("FrameBuffer.Shutdown");
	mWidth = 0;
	mHeight = 0;
}
void FrameBuffer::ReleaseOwnedGpuResources(const char* reason) {
	DeferredReleaseAndNull(mIndirectBuffer, "FrameBufferIndirect");
	mIndirectBufferHandle = {};
	mIndirectFormat = DXGI_FORMAT_UNKNOWN;
	DeferredReleaseAndNull(mIndirectRTVDescriptorHeap, "FrameBufferIndirectRTVHeap");
	DeferredReleaseAndNull(mIndirectSRVDescriptorHeap, "FrameBufferIndirectSRVHeap");
	DeferredReleaseAndNull(mColorBuffer, reason ? reason : "FrameBufferColor");
	mColorBufferHandle = {};
	DeferredReleaseAndNull(mDSBuffer, reason ? reason : "FrameBufferDepth");
	mDSBufferHandle = {};
	DeferredReleaseAndNull(mRTVDescriptorHeap, "FrameBufferRTVHeap");
	mRTVDescriptorHeapHandle = {};
	DeferredReleaseAndNull(mDSVDescriptorHeap, "FrameBufferDSVHeap");
	mDSVDescriptorHeapHandle = {};
	DeferredReleaseAndNull(mCSRVDescriptorHeap, "FrameBufferColorSRVHeap");
	mCSRVDescriptorHeapHandle = {};
	DeferredReleaseAndNull(mDSRVDescriptorHeap, "FrameBufferDepthSRVHeap");
	mDSRVDescriptorHeapHandle = {};
}
GpuResourceHandle FrameBuffer::GetColorBufferHandle() const {
	return mColorBufferHandle;
}
GpuResourceHandle FrameBuffer::GetDepthBufferHandle() const {
	return mDSBufferHandle;
}
void FrameBuffer::SetSize(uint32_t width, uint32_t height) {
	mWidth = width;
	mHeight = height;
}
void FrameBuffer::AttachColorBuffer(DXGI_FORMAT inFormat /* = DXGI_FORMAT_R32G32B32A32_FLOAT */) {
	DeferredReleaseAndNull(mColorBuffer, "FrameBufferColor.Replace");
	mColorBufferHandle = {};
	mFormat = inFormat;

	D3D12_RESOURCE_DESC texDesc;
	ZeroMemory(&texDesc, sizeof(D3D12_RESOURCE_DESC));
	texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	texDesc.Alignment = 0;
	texDesc.Width = mWidth;
	texDesc.Height = mHeight;
	texDesc.DepthOrArraySize = 1;
	texDesc.MipLevels = 1;
	texDesc.Format = mFormat;
	texDesc.SampleDesc.Count = 1;
	texDesc.SampleDesc.Quality = 0;
	texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

	D3D12_CLEAR_VALUE optClear;
	optClear.Format = mFormat;
	optClear.Color[0] = 0.0f;
	optClear.Color[1] = 0.0f;
	optClear.Color[2] = 0.0f;
	optClear.Color[3] = 0.0f;

	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&texDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		&optClear,
		IID_PPV_ARGS(&mColorBuffer));
	if (mColorBuffer) {
		mColorBuffer->SetName(L"FrameBuffer Color");
		mColorBufferHandle = RegisterGpuResource(mColorBuffer,
			GpuResourceCategory::RenderTarget,
			mOwner,
			0,
			"FrameBufferColor",
			L"FrameBuffer Color");
	}

	//RTV
	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	rtvDesc.Format = mFormat;
	rtvDesc.Texture2D.MipSlice = 0;
	rtvDesc.Texture2D.PlaneSlice = 0;

	GetDirect3DDevice()->CreateRenderTargetView(mColorBuffer, &rtvDesc, mRTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
	
	//SRV
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = mFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.TextureCube.MostDetailedMip = 0;
	srvDesc.TextureCube.MipLevels = 1;
	srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;

	GetDirect3DDevice()->CreateShaderResourceView(mColorBuffer, &srvDesc, mCSRVDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
}
void FrameBuffer::AttachDepthBuffer() {
	DeferredReleaseAndNull(mDSBuffer, "FrameBufferDepth.Replace");
	mDSBufferHandle = {};
	D3D12_RESOURCE_DESC texDesc;
	ZeroMemory(&texDesc, sizeof(D3D12_RESOURCE_DESC));
	texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	texDesc.Alignment = 0;
	texDesc.Width = mWidth;
	texDesc.Height = mHeight;
	texDesc.DepthOrArraySize = 1;
	texDesc.MipLevels = 1;
	texDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
	texDesc.SampleDesc.Count = 1;
	texDesc.SampleDesc.Quality = 0;
	texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

	D3D12_CLEAR_VALUE optClear;
	optClear.Format = DepthViewFormat;
	optClear.DepthStencil.Depth = 1.0f;
	optClear.DepthStencil.Stencil = 0;

	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&texDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		&optClear,
		IID_PPV_ARGS(&mDSBuffer));
	if (mDSBuffer) {
		mDSBuffer->SetName(L"FrameBuffer Depth");
		mDSBufferHandle = RegisterGpuResource(mDSBuffer,
			GpuResourceCategory::DepthStencil,
			mOwner,
			0,
			"FrameBufferDepth",
			L"FrameBuffer Depth");
	}

	//DS SRV
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MostDetailedMip = 0;
	srvDesc.Texture2D.MipLevels = 1;
	srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
	srvDesc.Texture2D.PlaneSlice = 0;
	GetDirect3DDevice()->CreateShaderResourceView(mDSBuffer, &srvDesc, mDSRVDescriptorHeap->GetCPUDescriptorHandleForHeapStart());

	//DS RTV
	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc;
	dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	dsvDesc.Format = DepthViewFormat;
	dsvDesc.Texture2D.MipSlice = 0;
	GetDirect3DDevice()->CreateDepthStencilView(mDSBuffer, &dsvDesc, mDSVDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
	dsvDesc.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL;
	GetDirect3DDevice()->CreateDepthStencilView(mDSBuffer, &dsvDesc, GetDepthReadOnlyDsv());
}
D3D12_CPU_DESCRIPTOR_HANDLE FrameBuffer::GetDepthReadOnlyDsv() const {
	D3D12_CPU_DESCRIPTOR_HANDLE handle = {};
	if (!mDSBuffer || !mDSVDescriptorHeap || !GetDirect3DDevice()) return handle;
	handle = mDSVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	return handle;
}
D3D12_CPU_DESCRIPTOR_HANDLE FrameBuffer::GetIndirectRtv() const {
	return mIndirectBuffer && mIndirectRTVDescriptorHeap ? mIndirectRTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart() : D3D12_CPU_DESCRIPTOR_HANDLE{};
}
bool FrameBuffer::AttachIndirectBuffer(DXGI_FORMAT inFormat) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || mWidth <= 0 || mHeight <= 0 || inFormat == DXGI_FORMAT_UNKNOWN) return false;
	D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { inFormat };
	if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
		(support.Support1 & (D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_SHADER_LOAD)) !=
		(D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_SHADER_LOAD)) {
		printf("[FrameBuffer] indirect format %d lacks render-target/shader-load support\n", inFormat);
		return false;
	}
	DeferredReleaseAndNull(mIndirectBuffer, "FrameBufferIndirect.Replace");
	mIndirectBufferHandle = {};
	mIndirectFormat = DXGI_FORMAT_UNKNOWN;
	if (!mIndirectRTVDescriptorHeap) mIndirectRTVDescriptorHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, mOwner, "FrameBufferIndirectRTVHeap", L"FrameBuffer Indirect RTV Heap");
	if (!mIndirectSRVDescriptorHeap) mIndirectSRVDescriptorHeap = CreateDescriptorHeap(1, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, mOwner, "FrameBufferIndirectSRVHeap", L"FrameBuffer Indirect SRV Heap");
	if (!mIndirectRTVDescriptorHeap || !mIndirectSRVDescriptorHeap) return false;
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = mWidth;
	desc.Height = mHeight;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = inFormat;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_CLEAR_VALUE clear = {};
	clear.Format = inFormat;
	const D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, &clear, IID_PPV_ARGS(&mIndirectBuffer));
	if (FAILED(hr) || !mIndirectBuffer) {
		printf("[FrameBuffer] actual indirect resource allocation failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return false;
	}
	mIndirectFormat = inFormat;
	mIndirectBuffer->SetName(L"FrameBuffer Actual Diffuse Indirect");
	mIndirectBufferHandle = RegisterGpuResource(mIndirectBuffer, GpuResourceCategory::RenderTarget, mOwner, 0, "FrameBufferActualIndirect", L"FrameBuffer Actual Diffuse Indirect");
	D3D12_RENDER_TARGET_VIEW_DESC rtv = {};
	rtv.Format = inFormat;
	rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	device->CreateRenderTargetView(mIndirectBuffer, &rtv, GetIndirectRtv());
	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Format = inFormat;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(mIndirectBuffer, &srv, mIndirectSRVDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
	return true;
}
void FrameBuffer::Finish() {

}
void FrameBuffer::SetClearColor(int inIndex, float inR, float inG, float inB, float inA) {

}
void FrameBuffer::SetClearDepthStencil(float depth, uint32_t stencil) {

}
FrameBufferRT* FrameBuffer::BeginRendering(ID3D12GraphicsCommandList* inCommandList/* =nullptr */, bool manageBarriers) {
	if (!inCommandList || !mColorBuffer || !mDSBuffer || !mRTVDescriptorHeap || !mDSVDescriptorHeap) return nullptr;
	if (manageBarriers) {
		D3D12_RESOURCE_BARRIER berrierCRT = InitResourceBarrier(mColorBuffer, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_RENDER_TARGET);
		inCommandList->ResourceBarrier(1, &berrierCRT);
		D3D12_RESOURCE_BARRIER berrierDSRT = InitResourceBarrier(mDSBuffer, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_DEPTH_WRITE);
		inCommandList->ResourceBarrier(1, &berrierDSRT);
		if (mIndirectBuffer) {
			D3D12_RESOURCE_BARRIER indirectBarrier = InitResourceBarrier(mIndirectBuffer, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_RENDER_TARGET);
			inCommandList->ResourceBarrier(1, &indirectBarrier);
		}
	}
	FrameBufferRT* frameBufferRT = new FrameBufferRT;
	frameBufferRT->mColorBuffer.mDescriptorHeap = mRTVDescriptorHeap;
	frameBufferRT->mColorBuffer.mFormat = mFormat;
	frameBufferRT->mColorBuffer.mResource = mColorBuffer;
	frameBufferRT->mColorBuffer.mRTV = mRTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	frameBufferRT->mDSBuffer.mDescriptorHeap = mDSVDescriptorHeap;
	frameBufferRT->mDSBuffer.mFormat = DepthViewFormat;
	frameBufferRT->mDSBuffer.mResource = mDSBuffer;
	frameBufferRT->mDSBuffer.mRTV = mDSVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	frameBufferRT->mIndirectBuffer = { mIndirectRTVDescriptorHeap, mIndirectBuffer, GetIndirectRtv(), GetIndirectFormat() };
	frameBufferRT->mColorTargetCount = mIndirectBuffer ? 2 : 1;
	const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[] = { frameBufferRT->mColorBuffer.mRTV, frameBufferRT->mIndirectBuffer.mRTV };
	inCommandList->OMSetRenderTargets(frameBufferRT->mColorTargetCount, rtvs, FALSE, &frameBufferRT->mDSBuffer.mRTV);
	D3D12_VIEWPORT viewport = { 0.0f,0.0f,float(mWidth),float(mHeight),0.0f,1.0f };
	D3D12_RECT scissorRect = { 0,0,mWidth,mHeight };
	inCommandList->RSSetViewports(1, &viewport);
	inCommandList->RSSetScissorRects(1, &scissorRect);
	const float hdrClearColor[] = { 0.0f, 0.0f, 0.0f, 0.0f };
	inCommandList->ClearRenderTargetView(frameBufferRT->mColorBuffer.mRTV, hdrClearColor, 0, nullptr);
	if (mIndirectBuffer) inCommandList->ClearRenderTargetView(frameBufferRT->mIndirectBuffer.mRTV, hdrClearColor, 0, nullptr);
	inCommandList->ClearDepthStencilView(frameBufferRT->mDSBuffer.mRTV, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
	return frameBufferRT;
}
void FrameBuffer::EndRendering(ID3D12GraphicsCommandList* inCommandList /* = nullptr */, bool manageBarriers) {
	if (!inCommandList) return;
	if (manageBarriers) {
		D3D12_RESOURCE_BARRIER berrierCRT = InitResourceBarrier(mColorBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_GENERIC_READ);
		inCommandList->ResourceBarrier(1, &berrierCRT);
		D3D12_RESOURCE_BARRIER berrierDSRT = InitResourceBarrier(mDSBuffer, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_GENERIC_READ);
		inCommandList->ResourceBarrier(1, &berrierDSRT);
		if (mIndirectBuffer) {
			D3D12_RESOURCE_BARRIER indirectBarrier = InitResourceBarrier(mIndirectBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_GENERIC_READ);
			inCommandList->ResourceBarrier(1, &indirectBarrier);
		}
	}
}
