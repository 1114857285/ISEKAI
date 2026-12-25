/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once

#include <windows.h>
#include <wincodec.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <D3Dcompiler.h>
#include <DirectXMath.h>
#include <cstddef>
#include <stdio.h>
#include <string>
#include "GpuResourceManager.h"
class GPUProgram {
public:
	ID3DBlob* mVertexShaderData;
	ID3DBlob* mFragmentShaderData;
	ID3DBlob* mComputeShaderData;
	D3D12_SHADER_BYTECODE mVertexShader;
	D3D12_SHADER_BYTECODE mFragmentShader;
	D3D12_SHADER_BYTECODE mComputeShader;
	std::wstring mVertexShaderPath;
	std::wstring mPixelShaderPath;
	std::wstring mComputeShaderPath;
	GPUProgram();
	~GPUProgram();
	static GPUProgram* GetGPUProgram(LPCWSTR inVSPath, LPCWSTR inFSPath);
	static GPUProgram* GetVertexOnlyGPUProgram(LPCWSTR inVSPath);
	static GPUProgram* GetComputeProgram(LPCWSTR inCSPath);
	static void CleanUp();
};
struct ConstantBuffer {
	ID3D12DescriptorHeap* mID3D12DescriptorHeap;
	ID3D12Resource* mID3D12Resource;
};
struct Texture {
	ID3D12DescriptorHeap* mDescriptorHeap;
	ID3D12Resource* mResource;
	D3D12_CPU_DESCRIPTOR_HANDLE mRTV;
	DXGI_FORMAT mFormat;
};
struct FrameBufferRT {
	Texture mColorBuffer;
	Texture mDSBuffer;
	Texture mIndirectBuffer = {};
	UINT mColorTargetCount = 1;
};
// PSO compatibility is the complete ordered RTV layout and the actual DSV
// view format, not the typeless depth resource format.
struct ForwardRenderTargetLayout {
	UINT count = 0;
	DXGI_FORMAT formats[8] = {};
	DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
	bool operator==(const ForwardRenderTargetLayout& other) const {
		if (count != other.count || depthFormat != other.depthFormat) return false;
		for (UINT i = 0; i < 8; ++i) if (formats[i] != other.formats[i]) return false;
		return true;
	}
	bool operator!=(const ForwardRenderTargetLayout& other) const { return !(*this == other); }
	static ForwardRenderTargetLayout Make(DXGI_FORMAT color, DXGI_FORMAT depth, DXGI_FORMAT indirect = DXGI_FORMAT_UNKNOWN) {
		ForwardRenderTargetLayout layout = {};
		layout.count = indirect == DXGI_FORMAT_UNKNOWN ? 1 : 2;
		layout.formats[0] = color;
		layout.formats[1] = indirect;
		layout.depthFormat = depth;
		return layout;
	}
	void ApplyTo(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const {
		desc.NumRenderTargets = count;
		for (UINT i = 0; i < 8; ++i) desc.RTVFormats[i] = formats[i];
		desc.DSVFormat = depthFormat;
	}
};
struct PipelineStateObject {
	ID3D12PipelineState* mPSO;
	ID3D12DescriptorHeap * mDescriptorHeap;
	PipelineStateObject();
};
enum class StandardVertexLayout {
	StaticPNT,
	StaticPNTTangent,
	SkinnedPNTTangentBone,
	UI
};
enum class StandardPsoPreset {
	UIUnlit,
	MeshUnlit,
	MeshBlinnPhong,
	MeshPbrIbl,
	SkinnedUnlit,
	SkinnedBlinnPhong,
	SkinnedPbrIbl
};
struct StandardShaderSet {
	LPCWSTR mVertexShaderPath;
	LPCWSTR mPixelShaderPath;
	StandardVertexLayout mVertexLayout;
	D3D12_PRIMITIVE_TOPOLOGY_TYPE mTopologyType;
	bool mEnableDepthTest;
	bool mEnableDepthWrite;
	bool mEnableAlphaBlend;
	D3D12_CULL_MODE mCullMode;
	bool mFrontCounterClockwise;
};
struct StandardPsoDesc {
	StandardVertexLayout mVertexLayout;
	D3D12_PRIMITIVE_TOPOLOGY_TYPE mTopologyType;
	bool mEnableDepthTest;
	bool mEnableDepthWrite;
	bool mEnableAlphaBlend;
	DXGI_FORMAT mColorRTFormat;
	DXGI_FORMAT mDepthFormat;
	D3D12_CULL_MODE mCullMode;
	bool mFrontCounterClockwise;
	DXGI_FORMAT mIndirectRTFormat = DXGI_FORMAT_UNKNOWN;
};
struct ImageData;
enum class D3D12Presentation { Default, UncappedWindowed };
// frameGeneration: load DLSS-G/Reflex/PCL and create the factory, command
// queue and swap chain through Streamline proxies (manual hooking) so DLSS
// Frame Generation can intercept Present. AI_NAV_DLSS_FRAME_GENERATION.
bool InitializeDirect3D12(HWND inHWND, int inWidth, int inHeight,
                         D3D12Presentation presentation = D3D12Presentation::Default, bool rasterOnly = false,
                         bool frameGeneration = false);
bool ResizeDirect3D12BackBuffers(int inWidth, int inHeight);
ID3D12Device* GetDirect3DDevice();
ID3D12CommandQueue* GetDirect3DCommandQueue();
int GetDefaultFrameBufferCount();
DXGI_FORMAT GetBackBufferFormat();
DXGI_FORMAT GetDepthStencilFormat();
int GetD3D12ViewportWidth();
int GetD3D12ViewportHeight();
bool IsDirect3DDeviceRemoved();
struct D3D12FrameConnectionStats {
	unsigned int frameIndex = 0;
	unsigned long long completedFenceValue = 0;
	unsigned long long currentFenceValue = 0;
	size_t deferredReleaseCount = 0;
	bool deviceRemoved = false;
};
D3D12FrameConnectionStats GetD3D12FrameConnectionStats();
void ReleaseD3D12ObjectAfterGpuIdle(IUnknown* object, const char* tag = nullptr);
void FlushDeferredD3D12Releases(bool forceRelease = false);
size_t GetDeferredD3D12ReleaseCount();
void LogD3D12LifetimeSummary(const char* context);
template<typename T>
void DeferredReleaseAndNull(T*& object, const char* tag = nullptr) {
	if (!object) {
		return;
	}
	ReleaseD3D12ObjectAfterGpuIdle(object, tag);
	object = nullptr;
}
enum class D3D12FrameWaitPolicy {
	PreviousSubmission,
	ReuseFrameSlot,
};
// ReuseFrameSlot requires the caller to have admitted all mutable resources for overlap.
void WaitForPreviousFrame(D3D12FrameWaitPolicy policy = D3D12FrameWaitPolicy::PreviousSubmission);
// Waits for a fence already signaled on the direct queue. Safe during recording.
bool WaitForD3D12SubmittedFence(UINT64 targetFence);
void WaitForGpuIdle();
ID3D12Resource* GetCurrentBackBufferResource();
FrameBufferRT* BeginRenderFrame(ID3D12GraphicsCommandList* inCmdList, bool manageBarriers = true);
void EndRenderFrame(ID3D12GraphicsCommandList* inCmdList, bool manageBarriers = true);
bool Direct3DSwapBuffers();
void CleanUpDirect3D12();
ID3D12GraphicsCommandList* GetCommandList(ID3D12PipelineState* inPSO=nullptr);
void EndCommandList(int inDeltaFenceValue = 1);
// Includes the auxiliary slot used for startup and resize; returns -1 outside recording.
int GetD3D12RecordingCommandSlot();
unsigned int GetD3D12CommandSlotCount();
// A recording is provisional until its exact serial was queued and signaled.
UINT64 GetD3D12CommandRecordingSerial();
UINT64 GetD3D12LastSuccessfulCommandSubmissionSerial();
// Carries the exact completed DIRECT fence for this physical main slot and
// recording, or zero for an unproven, stale, or incomplete submission.
UINT64 GetD3D12CompletedMainSubmissionFenceForSlot(int slot, UINT64 serial) noexcept;
// Main DIRECT list only. When DX12_GPU_PASS_TIMING is off these are inert.
bool BeginD3D12GpuPassGraph(ID3D12GraphicsCommandList* commandList) noexcept;
void EndD3D12GpuPassGraph(ID3D12GraphicsCommandList* commandList) noexcept;
bool BeginD3D12GpuPassTiming(ID3D12GraphicsCommandList* commandList, UINT passIndex, const char* name) noexcept;
void EndD3D12GpuPassTiming(ID3D12GraphicsCommandList* commandList) noexcept;
bool BeginD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept;
void EndD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept;
void CullD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept;
struct RHICommandList {
	ID3D12GraphicsCommandList* mCommandList;
	RHICommandList();
	~RHICommandList();
	RHICommandList(const RHICommandList&) = delete;
	RHICommandList& operator=(const RHICommandList&) = delete;
	ID3D12GraphicsCommandList* operator->() {
		return mCommandList;
	}
};
ID3D12Resource* GenBufferObject(ID3D12GraphicsCommandList* inCommandList, const void* inData, int inDataLen, D3D12_RESOURCE_STATES inFinalResourceState);
ID3D12DescriptorHeap* CreateDescriptorHeap(int inDescriptorCount,
	D3D12_DESCRIPTOR_HEAP_TYPE inD3D12_DESCRIPTOR_HEAP_TYPE = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
	GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned,
	const char* tag = nullptr,
	const wchar_t* debugName = nullptr);
ID3D12Resource* GenConstantBuffer(int inDataLen = 65536,
	GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned,
	const char* tag = nullptr,
	const wchar_t* debugName = nullptr);
void UpdateConstantBuffer(ID3D12Resource* inGPUConstantBuffer, void* inData, int inDataLen);
bool GetStandardShaderSet(StandardPsoPreset inPreset, StandardShaderSet& outShaderSet);
ID3D12PipelineState* GenStandardPipelineStateObject(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, const StandardPsoDesc& inDesc);
ID3D12PipelineState* GenPipelineStateObject(ID3D12RootSignature* inRootSignature,GPUProgram*inGPUProgram,D3D12_PRIMITIVE_TOPOLOGY_TYPE inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
	bool inEnableDepthTest = true, bool inEnableDepthWrite = true, DXGI_FORMAT inColorRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_CULL_MODE inCullMode = D3D12_CULL_MODE_BACK, bool inFrontCounterClockwise = true, bool inEnableAlphaBlend = false, DXGI_FORMAT inIndirectRTFormat = DXGI_FORMAT_UNKNOWN, DXGI_FORMAT inDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT);
ID3D12PipelineState* GenPipelineStateObject2(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, D3D12_PRIMITIVE_TOPOLOGY_TYPE inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
	bool inEnableDepthTest = true, bool inEnableDepthWrite = true, DXGI_FORMAT inColorRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_CULL_MODE inCullMode = D3D12_CULL_MODE_BACK, bool inFrontCounterClockwise = true, bool inEnableAlphaBlend = false, DXGI_FORMAT inIndirectRTFormat = DXGI_FORMAT_UNKNOWN, DXGI_FORMAT inDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT);
ID3D12PipelineState* GenPipelineStateObject3(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, D3D12_PRIMITIVE_TOPOLOGY_TYPE inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
	bool inEnableDepthTest = true, bool inEnableDepthWrite = true, DXGI_FORMAT inColorRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_CULL_MODE inCullMode = D3D12_CULL_MODE_BACK, bool inFrontCounterClockwise = true, bool inEnableAlphaBlend = false, DXGI_FORMAT inIndirectRTFormat = DXGI_FORMAT_UNKNOWN, DXGI_FORMAT inDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT);
ID3D12PipelineState* GenComputePipelineStateObject(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram);
ID3D12Resource* CreateTexture2D(ID3D12GraphicsCommandList* inCommandList, LPCTSTR inFilePath, DXGI_FORMAT& inFormat);
enum class TextureMipGenerationMode {
	None,
	Linear,
	SrgbColor,
	NormalMap
};
ID3D12Resource* CreateTexture2DFromImageData(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat);
ID3D12Resource* CreateTexture2DFromImageDataWithGpuMips(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat, TextureMipGenerationMode mipMode);
ID3D12Resource* CreateTexture2DFromImageDataWithMips(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat, TextureMipGenerationMode mipMode);
ID3D12Resource* CreateTexture2DFromMemory(ID3D12GraphicsCommandList* inCommandList, const void* inData, int inDataLen, DXGI_FORMAT& inFormat);
ID3D12Resource* CreateTextureCube(ID3D12GraphicsCommandList* inCommandList, LPCTSTR* inFilePath);
ID3D12Resource* LoadHDRITextureFromFile(ID3D12GraphicsCommandList* inCommandList, const char* inFilePath, DXGI_FORMAT inFormat);
void ShutdownTextureUploadComputeResources();
D3D12_HEAP_PROPERTIES InitD3D12HeapProperties(D3D12_HEAP_TYPE inD3D12_HEAP_TYPE);
D3D12_BLEND_DESC InitDefaultBlendDesc();
D3D12_RESOURCE_BARRIER InitResourceBarrier(ID3D12Resource* pResource,D3D12_RESOURCE_STATES stateBefore,D3D12_RESOURCE_STATES stateAfter);
