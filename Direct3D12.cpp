/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include "Direct3D12.h"
#include "DlssRuntime.h"
#include "DebugRuntimeSettings.h"
#include "GpuResourceManager.h"
#include "UploadManager.h"
#include "DescriptorAllocator.h"
#include "FrameResources.h"
#include "IsekaiMapGpuFrameTiming.h"
#include "IsekaiRenderGraphGpuTiming.h"
#include "RenderGraph.h"
#include "RuntimeEnvironment.h"
#include "Utils.h"
#include "Material.h"
#include "GltfRasterCookedPixel.h"
#include "PrimitiveRasterCookedPixel.h"
#include "TerrainRasterCookedPixel.h"
#include <d3d11shader.h>
#include <dxgi1_5.h>
#include "CrownTestBuild.h"
#include "CrownShader.h"
#include <algorithm>
#include <chrono>
#include <unordered_map>

void ShutdownSkinnedMeshComputeResources();

static IsekaiRenderGraphGpuTiming sRenderGraphGpuTiming;

static void WriteCompletedMapGpuFrames() {
	auto& timer=IsekaiMapGpuFrameTiming::DirectQueueSampler();
	IsekaiMapGpuFrameTiming::Sample sample{};
	while(timer.TryReadCompleted(sample)) {
		printf("[IsekaiMapGpuFrame] frame=%llu visitBegin=%llu visitEnd=%llu fence=%llu tickBegin=%llu tickEnd=%llu frequencyHz=%llu gpuMs=%.6f\n",
			static_cast<unsigned long long>(sample.frameId),static_cast<unsigned long long>(sample.beginVisitId),
			static_cast<unsigned long long>(sample.endVisitId),static_cast<unsigned long long>(sample.submissionFence),
			static_cast<unsigned long long>(sample.beginTicks),static_cast<unsigned long long>(sample.endTicks),
			static_cast<unsigned long long>(sample.frequencyHz),sample.milliseconds);
	}
}

#ifndef DX12_D3D12_ROOT_LOG
#define DX12_D3D12_ROOT_LOG 0
#endif

#ifndef DX12_SHADER_COMPILE_LOG
#define DX12_SHADER_COMPILE_LOG 0
#endif

#ifndef DX12_SHADER_REFLECTION_LOG
#define DX12_SHADER_REFLECTION_LOG 0
#endif

static ID3D12Device* sD3DDevice = nullptr;
// Streamline proxy of sD3DDevice, used only to create the hooked command
// queue for DLSS Frame Generation (AI_NAV_DLSS_FRAME_GENERATION).
static ID3D12Device* sStreamlineDeviceProxy = nullptr;
static int sCurrentFrameIndex=-1;
static constexpr int kDefaultFrameBufferCount = 2;
static constexpr int kMaxFrameBufferCount = 3;
static int sFrameBufferCount = kDefaultFrameBufferCount;
static int sViewportWidth=0, sViewportHeight=0;
static ID3D12Resource* sRenderTargets[kMaxFrameBufferCount];
static DXGI_FORMAT sColorRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM, sDSRTFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
static IDXGISwapChain3* sSwapChain = nullptr;
static UINT sSwapChainFlags = 0;
static ID3D12CommandQueue* sCommandQueue = nullptr;
static int sRTVDescriptorSize = 0;
static ID3D12DescriptorHeap* sRTVDescriptorHeap = nullptr;
static ID3D12DescriptorHeap* sDSDescriptorHeap;
static ID3D12Resource* sDepthStencilBuffer;
struct DirectCommandSlot {
	ID3D12CommandAllocator* allocator = nullptr;
	ID3D12GraphicsCommandList* commandList = nullptr;
	UINT64 submittedFence = 0;
	UINT64 submittedSerial = 0;
};
static DirectCommandSlot sCommandSlots[kMaxFrameBufferCount + 1];
static int AuxiliaryCommandSlot() noexcept { return sFrameBufferCount; }
static int sPreparedFrameSlot = -1;
static int sRecordingCommandSlot = -1;
static ID3D12Fence* sFence;
static HANDLE sFenceEvent;
static UINT64 sFenceValue; // Last successful direct-queue signal.
static bool sUnfencedSubmission = false;
static bool sFrameWaitFailed = false;
static bool sCommandListFailed = false;
static bool TryWaitForGpuIdle();
static UINT64 sCommandRecordingSerial = 0;
static UINT64 sActiveCommandRecordingSerial = 0;
static UINT64 sLastSuccessfulCommandSubmissionSerial = 0;
static IDXGIAdapter3* sMapTimingMemoryAdapter = nullptr;
static ULONGLONG sMapTimingNextMemorySampleMs = 0;
static UINT64 sMapTimingPresentedFence = 0;
static UINT64 sMapTimingMemorySampledFence = 0;
static bool sDeviceRemoved = false;
static HRESULT sDeviceRemovedReason = S_OK;
static UINT gRTV_DescriptorSize = 0;
static UINT gDSV_DescriptorSize = 0;
static UINT gCBV_SRV_UAV_DescriptorSize = 0;
static UINT gSAMPLER_DescriptorSize = 0;

static void LogMapTimingVideoMemory() {
	if (!sMapTimingMemoryAdapter || sMapTimingPresentedFence == sMapTimingMemorySampledFence) return;
	const auto now = GetTickCount64();
	if (now < sMapTimingNextMemorySampleMs) return;
	sMapTimingNextMemorySampleMs = now + 500;
	sMapTimingMemorySampledFence = sMapTimingPresentedFence;
	const auto fence = static_cast<unsigned long long>(sMapTimingMemorySampledFence);
	DXGI_QUERY_VIDEO_MEMORY_INFO info{};
	const HRESULT hr = sMapTimingMemoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
	if (FAILED(hr)) {
		printf("[IsekaiMapGpuMemory] fence=%llu node=0 segment=local hr=0x%08lX\n", fence, static_cast<unsigned long>(hr));
		return;
	}
	printf("[IsekaiMapGpuMemory] fence=%llu node=0 segment=local usageBytes=%llu budgetBytes=%llu\n", fence,
		static_cast<unsigned long long>(info.CurrentUsage), static_cast<unsigned long long>(info.Budget));
}

// Release audit rule:
// - CPU/tooling COM objects such as shader blobs, DRED queries, debug settings,
//   reflection interfaces, and serialization error blobs may use immediate
//   Release because command lists never reference them.
// - GPU objects on pre-submit failure paths may use immediate Release only
//   before a copy/barrier/draw/descriptor bind has been recorded.
// - GPU objects that may be referenced by submitted or soon-to-be-submitted
//   command lists must go through ReleaseD3D12ObjectAfterGpuIdle.

static bool IsDeviceRemovedHRESULT(HRESULT hr) {
	return hr == DXGI_ERROR_DEVICE_REMOVED ||
		hr == DXGI_ERROR_DEVICE_RESET ||
		hr == DXGI_ERROR_DEVICE_HUNG;
}

static void ImmediateReleaseD3D12ObjectAfterIdle(IUnknown*& object) {
	if (!object) {
		return;
	}
	UnregisterGpuResource(object);
	object->Release();
	object = nullptr;
}

static void ReleaseDirectCommandSlots() {
	for (auto& slot : sCommandSlots) {
		IUnknown* commandList = slot.commandList;
		IUnknown* allocator = slot.allocator;
		ImmediateReleaseD3D12ObjectAfterIdle(commandList);
		ImmediateReleaseD3D12ObjectAfterIdle(allocator);
		slot = {};
	}
	sPreparedFrameSlot = sRecordingCommandSlot = -1;
	sActiveCommandRecordingSerial = 0;
	sLastSuccessfulCommandSubmissionSerial = 0;
	sUnfencedSubmission = false;
	sFrameWaitFailed = false;
	sCommandListFailed = false;
}

static bool CreateSwapChainBackBufferViews() {
	if (!sD3DDevice || !sSwapChain || !sRTVDescriptorHeap) {
		return false;
	}
	D3D12_CPU_DESCRIPTOR_HANDLE rtvBaseHandle = sRTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	for (int i = 0; i < sFrameBufferCount; i++) {
		HRESULT hr = sSwapChain->GetBuffer(i, IID_PPV_ARGS(&sRenderTargets[i]));
		if (FAILED(hr)) {
			return false;
		}
		wchar_t renderTargetName[64] = {};
		swprintf_s(renderTargetName, L"SwapChainBackBuffer%d", i);
		sRenderTargets[i]->SetName(renderTargetName);
		RegisterGpuResource(sRenderTargets[i],
			GpuResourceCategory::SwapChainBuffer,
			GpuResourceOwnerKind::Global,
			static_cast<UINT64>(sViewportWidth) * static_cast<UINT64>(sViewportHeight) * 4,
			"SwapChainBackBuffer",
			renderTargetName);
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = {};
		rtvHandle.ptr = rtvBaseHandle.ptr + static_cast<SIZE_T>(i) * sRTVDescriptorSize;
		sD3DDevice->CreateRenderTargetView(sRenderTargets[i], nullptr, rtvHandle);
	}
	return true;
}

static bool CreateMainDepthStencilBuffer() {
	if (!sD3DDevice || !sDSDescriptorHeap || sViewportWidth <= 0 || sViewportHeight <= 0) {
		return false;
	}
	D3D12_DEPTH_STENCIL_VIEW_DESC depthStencilDesc = {};
	depthStencilDesc.Format = sDSRTFormat;
	depthStencilDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	depthStencilDesc.Flags = D3D12_DSV_FLAG_NONE;

	D3D12_CLEAR_VALUE depthOptimizedClearValue = {};
	depthOptimizedClearValue.Format = sDSRTFormat;
	depthOptimizedClearValue.DepthStencil.Depth = 1.0f;
	depthOptimizedClearValue.DepthStencil.Stencil = 0;

	D3D12_HEAP_PROPERTIES d3dHeapProperties = {};
	d3dHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
	d3dHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	d3dHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	d3dHeapProperties.CreationNodeMask = 1;
	d3dHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC d3dResourceDesc = {};
	d3dResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	d3dResourceDesc.Alignment = 0;
	d3dResourceDesc.Width = static_cast<UINT64>(sViewportWidth);
	d3dResourceDesc.Height = static_cast<UINT>(sViewportHeight);
	d3dResourceDesc.DepthOrArraySize = 1;
	d3dResourceDesc.MipLevels = 0;
	d3dResourceDesc.Format = sDSRTFormat;
	d3dResourceDesc.SampleDesc.Count = 1;
	d3dResourceDesc.SampleDesc.Quality = 0;
	d3dResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	d3dResourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	const HRESULT hr = sD3DDevice->CreateCommittedResource(
		&d3dHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&d3dResourceDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&depthOptimizedClearValue,
		IID_PPV_ARGS(&sDepthStencilBuffer));
	if (FAILED(hr) || !sDepthStencilBuffer) {
		return false;
	}
	sDepthStencilBuffer->SetName(L"MainDepthStencil");
	RegisterGpuResource(sDepthStencilBuffer,
		GpuResourceCategory::DepthStencil,
		GpuResourceOwnerKind::Global,
		static_cast<UINT64>(sViewportWidth) * static_cast<UINT64>(sViewportHeight) * 4,
		"MainDepthStencil",
		L"MainDepthStencil");
	sD3DDevice->CreateDepthStencilView(sDepthStencilBuffer, &depthStencilDesc, sDSDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
	return true;
}

static const char* GetHRESULTName(HRESULT hr) {
	switch (hr) {
	case S_OK:
		return "S_OK";
	case DXGI_ERROR_DEVICE_REMOVED:
		return "DXGI_ERROR_DEVICE_REMOVED";
	case DXGI_ERROR_DEVICE_RESET:
		return "DXGI_ERROR_DEVICE_RESET";
	case DXGI_ERROR_DEVICE_HUNG:
		return "DXGI_ERROR_DEVICE_HUNG";
	case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
		return "DXGI_ERROR_DRIVER_INTERNAL_ERROR";
	default:
		return "UNKNOWN";
	}
}

static const char* GetBreadcrumbOpName(D3D12_AUTO_BREADCRUMB_OP op) {
	switch (op) {
	case D3D12_AUTO_BREADCRUMB_OP_SETMARKER:
		return "SETMARKER";
	case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED:
		return "DRAWINSTANCED";
	case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED:
		return "DRAWINDEXEDINSTANCED";
	case D3D12_AUTO_BREADCRUMB_OP_DISPATCH:
		return "DISPATCH";
	case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION:
		return "COPYBUFFERREGION";
	case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION:
		return "COPYTEXTUREREGION";
	case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW:
		return "CLEARRENDERTARGETVIEW";
	case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW:
		return "CLEARDEPTHSTENCILVIEW";
	case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER:
		return "RESOURCEBARRIER";
	case D3D12_AUTO_BREADCRUMB_OP_PRESENT:
		return "PRESENT";
	case D3D12_AUTO_BREADCRUMB_OP_BEGINSUBMISSION:
		return "BEGINSUBMISSION";
	case D3D12_AUTO_BREADCRUMB_OP_ENDSUBMISSION:
		return "ENDSUBMISSION";
	default:
		return "UNKNOWN";
	}
}

static void LogDredBreadcrumbContexts(const D3D12_AUTO_BREADCRUMB_NODE1* node, UINT lastBreadcrumb) {
	if (!node || !node->pBreadcrumbContexts || node->BreadcrumbContextsCount == 0) {
		return;
	}
	bool found = false;
	UINT bestContextIndex = 0;
	const wchar_t* bestContext = nullptr;
	for (UINT i = 0; i < node->BreadcrumbContextsCount; ++i) {
		const D3D12_DRED_BREADCRUMB_CONTEXT& context = node->pBreadcrumbContexts[i];
		if (context.BreadcrumbIndex <= lastBreadcrumb && (!found || context.BreadcrumbIndex >= bestContextIndex)) {
			found = true;
			bestContextIndex = context.BreadcrumbIndex;
			bestContext = context.pContextString;
		}
	}
	if (bestContext) {
		wprintf(L"[D3D12][DRED] Last marker near breadcrumb %u: %ls\n", bestContextIndex, bestContext);
	}
}

static void LogDredAllocationList(const char* label, const D3D12_DRED_ALLOCATION_NODE1* node) {
	int count = 0;
	while (node && count < 6) {
		wprintf(L"[D3D12][DRED] %S[%d]: type=%u name='%ls'\n",
			label,
			count,
			static_cast<unsigned int>(node->AllocationType),
			node->ObjectNameW ? node->ObjectNameW : L"<unnamed>");
		node = node->pNext;
		++count;
	}
}

static void LogDredAfterDeviceRemoved() {
	if (!sD3DDevice) {
		return;
	}
	ID3D12DeviceRemovedExtendedData1* dred = nullptr;
	if (FAILED(sD3DDevice->QueryInterface(IID_PPV_ARGS(&dred))) || !dred) {
		printf("[D3D12][DRED] ID3D12DeviceRemovedExtendedData1 is not available on this system.\n");
		return;
	}

	D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs = {};
	if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput1(&breadcrumbs))) {
		const D3D12_AUTO_BREADCRUMB_NODE1* node = breadcrumbs.pHeadAutoBreadcrumbNode;
		int nodeIndex = 0;
		while (node && nodeIndex < 8) {
			const UINT lastBreadcrumb = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
			// 做完的和还没开始的都不是卡住的那一步。
			if (lastBreadcrumb == 0 || lastBreadcrumb >= node->BreadcrumbCount) {
				node = node->pNext;
				continue;
			}
			D3D12_AUTO_BREADCRUMB_OP lastOp = D3D12_AUTO_BREADCRUMB_OP_SETMARKER;
			if (node->pCommandHistory && node->BreadcrumbCount > 0) {
				const UINT opIndex = lastBreadcrumb < node->BreadcrumbCount ? lastBreadcrumb : node->BreadcrumbCount - 1;
				lastOp = node->pCommandHistory[opIndex];
			}
			wprintf(L"[D3D12][DRED] Breadcrumb[%d]: queue='%ls' list='%ls' last=%u/%u op=%S(%u)\n",
				nodeIndex,
				node->pCommandQueueDebugNameW ? node->pCommandQueueDebugNameW : L"<unnamed>",
				node->pCommandListDebugNameW ? node->pCommandListDebugNameW : L"<unnamed>",
				lastBreadcrumb,
				node->BreadcrumbCount,
				GetBreadcrumbOpName(lastOp),
				static_cast<unsigned int>(lastOp));
			LogDredBreadcrumbContexts(node, lastBreadcrumb);
			node = node->pNext;
			++nodeIndex;
		}
	}

	D3D12_DRED_PAGE_FAULT_OUTPUT1 pageFault = {};
	if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&pageFault)) && pageFault.PageFaultVA != 0) {
		printf("[D3D12][DRED] PageFaultVA=0x%llX\n", static_cast<unsigned long long>(pageFault.PageFaultVA));
		LogDredAllocationList("ExistingAllocation", pageFault.pHeadExistingAllocationNode);
		LogDredAllocationList("RecentFreedAllocation", pageFault.pHeadRecentFreedAllocationNode);
	}
	dred->Release();
}

static void MarkDeviceRemoved(HRESULT hr, const char* context) {
	if (sDeviceRemoved) {
		return;
	}
	sDeviceRemoved = true;
	sDeviceRemovedReason = hr;
	if (sD3DDevice) {
		const HRESULT deviceReason = sD3DDevice->GetDeviceRemovedReason();
		if (FAILED(deviceReason)) {
			sDeviceRemovedReason = deviceReason;
		}
	}
	printf("[D3D12] Device removed/reset: context=%s hr=0x%08X(%s) removedReason=0x%08X(%s). Rendering is stopped to avoid per-frame Map spam.\n",
		context ? context : "unknown",
		static_cast<unsigned int>(hr),
		GetHRESULTName(hr),
		static_cast<unsigned int>(sDeviceRemovedReason),
		GetHRESULTName(sDeviceRemovedReason));
	LogDredAfterDeviceRemoved();
	LogLastRenderGraphDebugDump("DeviceRemoved", true);
	LogGpuConstantBufferAudit("DeviceRemoved", true);
	LogGpuDescriptorHeapAudit("DeviceRemoved", true);
	LogGpuResourceManagerDetails("DeviceRemoved", 24, true);
}

static ID3D12RootSignature* BuildStandardMaterialRootSignature(bool virtualGeometry, bool meshShader=false,bool amplifyMesh=false) {
	D3D12_DESCRIPTOR_RANGE  fsSRVDescriptorRanges[16];
	for (int i = 0; i < 16; i++) {
		fsSRVDescriptorRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		fsSRVDescriptorRanges[i].RegisterSpace = 0;
		fsSRVDescriptorRanges[i].BaseShaderRegister = i;
		fsSRVDescriptorRanges[i].NumDescriptors = 1;
		fsSRVDescriptorRanges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
	}
	D3D12_ROOT_DESCRIPTOR_TABLE fsSRVDescriptorTable = {};
	fsSRVDescriptorTable.NumDescriptorRanges = _countof(fsSRVDescriptorRanges);
	fsSRVDescriptorTable.pDescriptorRanges = fsSRVDescriptorRanges;

	D3D12_ROOT_PARAMETER rootParameters[8] = {};
	for (int i = 0; i < 3; i++) {
		rootParameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[i].Descriptor.RegisterSpace = 0;
		rootParameters[i].Descriptor.ShaderRegister = i;
	}
	rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[3].Descriptor.RegisterSpace = 0;
	rootParameters[3].Descriptor.ShaderRegister = 3;

	rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[4].DescriptorTable = fsSRVDescriptorTable;
	rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	rootParameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	rootParameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[5].Descriptor.RegisterSpace = 0;
	rootParameters[5].Descriptor.ShaderRegister = 16;

	rootParameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	rootParameters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[6].Descriptor.RegisterSpace = 0;
	rootParameters[6].Descriptor.ShaderRegister = 17;
	if (virtualGeometry) {
		// IVG preserves the texture table and all existing PBR CBV slots;
		// this variant is never used for palette instancing or inlined DXR.
		rootParameters[5].Descriptor.ShaderRegister = 18;
		rootParameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		rootParameters[6].Constants = {8,0,2};
		if (meshShader) {
			for (UINT index : {0u,1u,2u,5u,6u}) rootParameters[index].ShaderVisibility=D3D12_SHADER_VISIBILITY_MESH;
			rootParameters[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
			rootParameters[6].Descriptor={19,0};
			if (amplifyMesh) {
				rootParameters[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL; // actual PBR pixel CBV is b3
				rootParameters[5].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL; // IVG page memory: AS and MS
				rootParameters[6].ShaderVisibility=D3D12_SHADER_VISIBILITY_AMPLIFICATION; // AS consumes the cut
			}
		}
	}
	// Optional publisher inline fixture PS. Raster shaders never read slot 7.
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 rayOptions{};
	D3D12_FEATURE_DATA_SHADER_MODEL rayModel{D3D_SHADER_MODEL_6_5};
	const bool fixtureDxrRoot = SUCCEEDED(GetDirect3DDevice()->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,
		&rayOptions, sizeof(rayOptions))) && rayOptions.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 &&
		SUCCEEDED(GetDirect3DDevice()->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &rayModel, sizeof(rayModel))) &&
		rayModel.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
	rootParameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	rootParameters[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[7].Descriptor.ShaderRegister = 31;

	const UINT textureAnisotropy = static_cast<UINT>((std::max)(1, (std::min)(16, GetEnvironmentInt(L"DX12_TEXTURE_ANISOTROPY", 8))));
	D3D12_STATIC_SAMPLER_DESC linearSamplerDescs[3] = {};
	linearSamplerDescs[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	linearSamplerDescs[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	linearSamplerDescs[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	linearSamplerDescs[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	linearSamplerDescs[0].MipLODBias = 0;
	linearSamplerDescs[0].MaxAnisotropy = 0;
	linearSamplerDescs[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	linearSamplerDescs[0].BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
	linearSamplerDescs[0].MinLOD = 0.0f;
	linearSamplerDescs[0].MaxLOD = D3D12_FLOAT32_MAX;
	linearSamplerDescs[0].RegisterSpace = 0;
	linearSamplerDescs[0].ShaderRegister = 0;
	linearSamplerDescs[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	linearSamplerDescs[1].Filter = textureAnisotropy > 1 ? D3D12_FILTER_ANISOTROPIC : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	linearSamplerDescs[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	linearSamplerDescs[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	linearSamplerDescs[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	linearSamplerDescs[1].MipLODBias = 0;
	linearSamplerDescs[1].MaxAnisotropy = textureAnisotropy > 1 ? textureAnisotropy : 0;
	linearSamplerDescs[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	linearSamplerDescs[1].BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
	linearSamplerDescs[1].MinLOD = 0.0f;
	linearSamplerDescs[1].MaxLOD = D3D12_FLOAT32_MAX;
	linearSamplerDescs[1].RegisterSpace = 0;
	linearSamplerDescs[1].ShaderRegister = 1;
	linearSamplerDescs[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	linearSamplerDescs[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	linearSamplerDescs[2].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	linearSamplerDescs[2].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	linearSamplerDescs[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	linearSamplerDescs[2].MipLODBias = 0;
	linearSamplerDescs[2].MaxAnisotropy = 0;
	linearSamplerDescs[2].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	linearSamplerDescs[2].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	linearSamplerDescs[2].MinLOD = 0.0f;
	linearSamplerDescs[2].MaxLOD = D3D12_FLOAT32_MAX;
	linearSamplerDescs[2].RegisterSpace = 0;
	linearSamplerDescs[2].ShaderRegister = 2;
	linearSamplerDescs[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc = {};
	rootSignatureDesc.NumParameters = fixtureDxrRoot && !virtualGeometry ? 8 : 7;
	rootSignatureDesc.pParameters = rootParameters;
	rootSignatureDesc.NumStaticSamplers = _countof(linearSamplerDescs);
	rootSignatureDesc.pStaticSamplers = linearSamplerDescs;
	rootSignatureDesc.Flags = meshShader?D3D12_ROOT_SIGNATURE_FLAG_NONE:D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	ID3DBlob* signature = nullptr;
	ID3DBlob* error = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
	if (FAILED(hr))
	{
		if (error) {
			printf("[D3D12] RootSignature serialize failed: 0x%08X %s\n",
				static_cast<unsigned int>(hr),
				static_cast<const char*>(error->GetBufferPointer()));
			error->Release();
		}
		return nullptr;
	}
	if (error) {
		error->Release();
	}
	ID3D12RootSignature* d3d12RootSignature = nullptr;
	hr = GetDirect3DDevice()->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&d3d12RootSignature));
	signature->Release();
	if (FAILED(hr))
	{
		printf("[D3D12] RootSignature create failed: 0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	if (DX12_D3D12_ROOT_LOG && !virtualGeometry) {
		printf("[D3D12] RootSignature standard=%p layout root0=VS:b0 root1=VS:b1 root2=VS:b2 root3=PS:b3 root4=PS:t0-t15 root5=VS:t16 root6=VS:t17 samplers=s0/s1/s2(shadow)\n",
			d3d12RootSignature);
	}
	return d3d12RootSignature;
}
ID3D12RootSignature* InitializeRootSignature() { return BuildStandardMaterialRootSignature(false); }
ID3D12RootSignature* InitializeIvgMaterialRootSignature(bool meshShader,bool amplifyMesh) { return BuildStandardMaterialRootSignature(true,meshShader,amplifyMesh); }
static std::unordered_map<std::wstring, GPUProgram*> sCachedGPUProgram;
GPUProgram::GPUProgram() {
	mVertexShaderData = nullptr;
	mFragmentShaderData = nullptr;
	mComputeShaderData = nullptr;
	mVertexShader = {};
	mFragmentShader = {};
	mComputeShader = {};
}
GPUProgram::~GPUProgram() {
	if (mVertexShaderData != nullptr) {
		mVertexShaderData->Release();
		mVertexShaderData = nullptr;
	}
	if (mFragmentShaderData != nullptr) {
		mFragmentShaderData->Release();
		mFragmentShaderData = nullptr;
	}
	if (mComputeShaderData != nullptr) {
		mComputeShaderData->Release();
		mComputeShaderData = nullptr;
	}
}

namespace {
bool ReadShaderProbeMarker(LPCWSTR path) {
	HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	char buffer[4096] = {};
	DWORD bytesRead = 0;
	const BOOL ok = ReadFile(file, buffer, static_cast<DWORD>(sizeof(buffer) - 1), &bytesRead, nullptr);
	CloseHandle(file);
	if (!ok || bytesRead == 0) {
		return false;
	}
	buffer[bytesRead] = '\0';
	return strstr(buffer, "DX12_GLTF_SHADER_SKIN_PROBE") != nullptr;
}

void LogShaderCompileRequest(LPCWSTR stage, LPCWSTR path) {
	if (!DX12_SHADER_COMPILE_LOG) {
		return;
	}
	wchar_t cwd[MAX_PATH] = {};
	wchar_t fullPath[MAX_PATH] = {};
	GetCurrentDirectoryW(_countof(cwd), cwd);
	GetFullPathNameW(path, _countof(fullPath), fullPath, nullptr);
	WIN32_FILE_ATTRIBUTE_DATA fileData = {};
	const BOOL hasFile = GetFileAttributesExW(fullPath, GetFileExInfoStandard, &fileData);
	const ULONGLONG fileSize = hasFile
		? (static_cast<ULONGLONG>(fileData.nFileSizeHigh) << 32) | fileData.nFileSizeLow
		: 0;
	wprintf(L"[GPUProgram] Compile %ls='%ls' full='%ls' cwd='%ls' exists=%d bytes=%llu probeMarker=%d\n",
		stage,
		path,
		fullPath,
		cwd,
		hasFile ? 1 : 0,
		fileSize,
		ReadShaderProbeMarker(fullPath) ? 1 : 0);
}

const char* ShaderInputTypeName(D3D_SHADER_INPUT_TYPE type) {
	switch (type) {
	case D3D_SIT_CBUFFER: return "cbuffer";
	case D3D_SIT_TBUFFER: return "tbuffer";
	case D3D_SIT_TEXTURE: return "texture";
	case D3D_SIT_SAMPLER: return "sampler";
	case D3D_SIT_UAV_RWTYPED: return "uav_rwtyped";
	case D3D_SIT_STRUCTURED: return "structured";
	case D3D_SIT_UAV_RWSTRUCTURED: return "uav_rwstructured";
	case D3D_SIT_BYTEADDRESS: return "byteaddress";
	case D3D_SIT_UAV_RWBYTEADDRESS: return "uav_rwbyteaddress";
	default: return "other";
	}
}

void LogSkinnedShaderReflection(LPCWSTR stage, LPCWSTR path, ID3DBlob* shaderBlob) {
	if (!DX12_SHADER_REFLECTION_LOG) {
		return;
	}
	if (!shaderBlob || !path || wcsstr(path, L"skinned_pbr_vs.hlsl") == nullptr) {
		return;
	}
	ID3D11ShaderReflection* reflection = nullptr;
	HRESULT hr = D3DReflect(
		shaderBlob->GetBufferPointer(),
		shaderBlob->GetBufferSize(),
		__uuidof(ID3D11ShaderReflection),
		reinterpret_cast<void**>(&reflection));
	if (FAILED(hr) || !reflection) {
		printf("[GPUProgram] Reflection %ls failed: 0x%08X\n", stage, static_cast<unsigned int>(hr));
		return;
	}
	D3D11_SHADER_DESC shaderDesc = {};
	reflection->GetDesc(&shaderDesc);
	wprintf(L"[GPUProgram] Reflection %ls='%ls' constantBuffers=%u boundResources=%u inputParams=%u\n",
		stage,
		path,
		shaderDesc.ConstantBuffers,
		shaderDesc.BoundResources,
		shaderDesc.InputParameters);
	for (UINT i = 0; i < shaderDesc.BoundResources; ++i) {
		D3D11_SHADER_INPUT_BIND_DESC bindDesc = {};
		if (SUCCEEDED(reflection->GetResourceBindingDesc(i, &bindDesc))) {
			printf("[GPUProgram]   Bind[%u] name='%s' type=%s bindPoint=%u bindCount=%u flags=0x%X\n",
				i,
				bindDesc.Name ? bindDesc.Name : "",
				ShaderInputTypeName(bindDesc.Type),
				bindDesc.BindPoint,
				bindDesc.BindCount,
				bindDesc.uFlags);
		}
	}
	for (UINT i = 0; i < shaderDesc.ConstantBuffers; ++i) {
		ID3D11ShaderReflectionConstantBuffer* constantBuffer = reflection->GetConstantBufferByIndex(i);
		D3D11_SHADER_BUFFER_DESC bufferDesc = {};
		if (constantBuffer && SUCCEEDED(constantBuffer->GetDesc(&bufferDesc))) {
			printf("[GPUProgram]   CBuffer[%u] name='%s' size=%u variables=%u type=%u\n",
				i,
				bufferDesc.Name ? bufferDesc.Name : "",
				bufferDesc.Size,
				bufferDesc.Variables,
				bufferDesc.Type);
		}
	}
	reflection->Release();
}

}

GPUProgram* GPUProgram::GetGPUProgram(LPCWSTR inVSPath, LPCWSTR inFSPath) {
	std::wstring gpuProgramName = inVSPath;
	gpuProgramName += inFSPath;
	auto iter = sCachedGPUProgram.find(gpuProgramName);
	if (iter != sCachedGPUProgram.end()) {
		return iter->second;
	}
	GPUProgram* gpuProgram = new GPUProgram();
	gpuProgram->mVertexShaderPath = inVSPath;
	gpuProgram->mPixelShaderPath = inFSPath;
	ID3DBlob* errorBuff=nullptr;
	using ProfileClock=std::chrono::steady_clock;
	const bool gltfRaster=GltfRasterCookedPixel::MatchesRasterPair(inVSPath,inFSPath);
	const bool primitiveRaster=wcscmp(inFSPath,PrimitiveRasterCookedPixel::Source)==0 &&
		(wcscmp(inVSPath,L"Res/primitive_vs.hlsl")==0 || wcscmp(inVSPath,L"Res/primitive_instanced_vs.hlsl")==0);
	const bool terrainRaster=TerrainRasterCookedPixel::MatchesRasterPair(inVSPath,inFSPath);
	const bool startupRasterProfile=(gltfRaster || primitiveRaster || terrainRaster) && GetEnvironmentFlag(L"DX12_STARTUP_PROFILE",false);
	const char* rasterLabel=gltfRaster ? "glTF" : primitiveRaster ? "primitive" : "terrain";
	const auto vertexStarted=startupRasterProfile ? ProfileClock::now() : ProfileClock::time_point{};
	LogShaderCompileRequest(L"VS", inVSPath);
	HRESULT hr = CrownShader::Compile(inVSPath,
		nullptr,
		"main",
		"vs_5_0",
		D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,
		&gpuProgram->mVertexShaderData,
		&errorBuff);
	const auto vertexFinished=startupRasterProfile ? ProfileClock::now() : ProfileClock::time_point{};
	if (FAILED(hr))
	{
		printf("D3DCompileFromFile vs_5_0 failed %s\n",errorBuff ? static_cast<const char*>(errorBuff->GetBufferPointer()) : "(no diagnostics)");
		if (errorBuff) errorBuff->Release();
		delete gpuProgram;
		return nullptr;
	}
	if (errorBuff) { errorBuff->Release(); errorBuff=nullptr; }
	gpuProgram->mVertexShader.BytecodeLength = gpuProgram->mVertexShaderData->GetBufferSize();
	gpuProgram->mVertexShader.pShaderBytecode = gpuProgram->mVertexShaderData->GetBufferPointer();
	LogSkinnedShaderReflection(L"VS", inVSPath, gpuProgram->mVertexShaderData);

	const auto pixelStarted=startupRasterProfile ? ProfileClock::now() : ProfileClock::time_point{};
	bool cooked=false;
#if defined(NDEBUG)
	// Only the declared forward raster routes use build artifacts. The
	// authored DXR variant and other programs keep their existing source paths.
	if (gltfRaster) cooked=GltfRasterCookedPixel::ReadBesideExecutable(&gpuProgram->mFragmentShaderData);
	if (primitiveRaster) cooked=PrimitiveRasterCookedPixel::ReadBesideExecutable(&gpuProgram->mFragmentShaderData);
	if (terrainRaster) cooked=TerrainRasterCookedPixel::ReadBesideExecutable(inFSPath,&gpuProgram->mFragmentShaderData);
#endif
	if (!cooked) {
		LogShaderCompileRequest(L"PS", inFSPath);
		if (startupRasterProfile) {
			printf("[Startup] begin: %s raster PS compile %ls\n",rasterLabel,inFSPath);
			fflush(stdout);
		}
		errorBuff=nullptr;
		hr = CrownShader::Compile(inFSPath,
			nullptr,
			"main",
			"ps_5_0",
			D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,
			&gpuProgram->mFragmentShaderData,
			&errorBuff);
	} else hr=S_OK;
	if (startupRasterProfile) {
		const auto ms=[](auto interval) { return std::chrono::duration<double,std::milli>(interval).count(); };
		printf("[Startup] %s raster shader source=%s vsMs=%.3f psMs=%.3f status=0x%08X vertex=%ls pixel=%ls\n",
			rasterLabel,cooked ? "release_fxc" : "runtime_hlsl",ms(vertexFinished-vertexStarted),ms(ProfileClock::now()-pixelStarted),
			static_cast<unsigned>(hr),inVSPath,inFSPath);
		fflush(stdout);
	}
	if (FAILED(hr))
	{
		printf("D3DCompileFromFile ps_5_0 failed %s\n",errorBuff ? static_cast<const char*>(errorBuff->GetBufferPointer()) : "(no diagnostics)");
		if (errorBuff) errorBuff->Release();
		delete gpuProgram;
		return nullptr;
	}
	if (errorBuff) errorBuff->Release();
	gpuProgram->mFragmentShader.BytecodeLength = gpuProgram->mFragmentShaderData->GetBufferSize();
	gpuProgram->mFragmentShader.pShaderBytecode = gpuProgram->mFragmentShaderData->GetBufferPointer();
	sCachedGPUProgram[gpuProgramName] = gpuProgram;
	return gpuProgram;
}

GPUProgram* GPUProgram::GetVertexOnlyGPUProgram(LPCWSTR inVSPath) {
	std::wstring gpuProgramName = inVSPath;
	gpuProgramName += L"|vertex-only";
	auto iter = sCachedGPUProgram.find(gpuProgramName);
	if (iter != sCachedGPUProgram.end()) {
		return iter->second;
	}
	GPUProgram* gpuProgram = new GPUProgram();
	gpuProgram->mVertexShaderPath = inVSPath;
	gpuProgram->mPixelShaderPath = L"";
	ID3DBlob* errorBuff = nullptr;
	LogShaderCompileRequest(L"VS", inVSPath);
	HRESULT hr = CrownShader::Compile(inVSPath,
		nullptr,
		"main",
		"vs_5_0",
		D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,
		&gpuProgram->mVertexShaderData,
		&errorBuff);
	if (FAILED(hr)) {
		if (errorBuff) {
			printf("D3DCompileFromFile vertex-only vs_5_0 failed %s\n", static_cast<char*>(errorBuff->GetBufferPointer()));
			errorBuff->Release();
		}
		delete gpuProgram;
		return nullptr;
	}
	gpuProgram->mVertexShader.BytecodeLength = gpuProgram->mVertexShaderData->GetBufferSize();
	gpuProgram->mVertexShader.pShaderBytecode = gpuProgram->mVertexShaderData->GetBufferPointer();
	LogSkinnedShaderReflection(L"VS", inVSPath, gpuProgram->mVertexShaderData);
	sCachedGPUProgram[gpuProgramName] = gpuProgram;
	return gpuProgram;
}

GPUProgram* GPUProgram::GetComputeProgram(LPCWSTR inCSPath) {
	std::wstring gpuProgramName = inCSPath;
	gpuProgramName += L"|compute";
	auto iter = sCachedGPUProgram.find(gpuProgramName);
	if (iter != sCachedGPUProgram.end()) {
		return iter->second;
	}
	GPUProgram* gpuProgram = new GPUProgram();
	gpuProgram->mComputeShaderPath = inCSPath;
	ID3DBlob* errorBuff = nullptr;
	LogShaderCompileRequest(L"CS", inCSPath);
	const HRESULT hr = CrownShader::Compile(inCSPath,
		nullptr,
		"main",
		"cs_5_0",
		D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,
		&gpuProgram->mComputeShaderData,
		&errorBuff);
	if (FAILED(hr)) {
		if (errorBuff) {
			printf("D3DCompileFromFile cs_5_0 failed %s\n", static_cast<char*>(errorBuff->GetBufferPointer()));
			errorBuff->Release();
		}
		delete gpuProgram;
		return nullptr;
	}
	gpuProgram->mComputeShader.BytecodeLength = gpuProgram->mComputeShaderData->GetBufferSize();
	gpuProgram->mComputeShader.pShaderBytecode = gpuProgram->mComputeShaderData->GetBufferPointer();
	sCachedGPUProgram[gpuProgramName] = gpuProgram;
	return gpuProgram;
}

void GPUProgram::CleanUp() {
	for (auto iter = sCachedGPUProgram.begin(); iter != sCachedGPUProgram.end(); iter++) {
		delete iter->second;
	}
	sCachedGPUProgram.clear();
}
PipelineStateObject::PipelineStateObject() {
	mPSO = nullptr;
	mDescriptorHeap = nullptr;
}
namespace {
const D3D12_INPUT_ELEMENT_DESC kStaticMeshInputLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 4, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
};

const D3D12_INPUT_ELEMENT_DESC kStaticMeshWithTangentInputLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 4, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, sizeof(float) * 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
};

const D3D12_INPUT_ELEMENT_DESC kSkinnedMeshInputLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "BONE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "WEIGHTS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
};

const D3D12_INPUT_ELEMENT_DESC kUIInputLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
};

D3D12_INPUT_LAYOUT_DESC MakeInputLayoutDesc(const D3D12_INPUT_ELEMENT_DESC* elements, UINT elementCount) {
	D3D12_INPUT_LAYOUT_DESC desc = {};
	desc.pInputElementDescs = elements;
	desc.NumElements = elementCount;
	return desc;
}

D3D12_INPUT_LAYOUT_DESC GetStandardInputLayout(StandardVertexLayout layout) {
	switch (layout) {
	case StandardVertexLayout::StaticPNT:
		return MakeInputLayoutDesc(kStaticMeshInputLayout, _countof(kStaticMeshInputLayout));
	case StandardVertexLayout::StaticPNTTangent:
		return MakeInputLayoutDesc(kStaticMeshWithTangentInputLayout, _countof(kStaticMeshWithTangentInputLayout));
	case StandardVertexLayout::SkinnedPNTTangentBone:
		return MakeInputLayoutDesc(kSkinnedMeshInputLayout, _countof(kSkinnedMeshInputLayout));
	case StandardVertexLayout::UI:
		return MakeInputLayoutDesc(kUIInputLayout, _countof(kUIInputLayout));
	default:
		return MakeInputLayoutDesc(kStaticMeshInputLayout, _countof(kStaticMeshInputLayout));
	}
}

D3D12_RASTERIZER_DESC MakeStandardRasterizerDesc(D3D12_CULL_MODE cullMode, bool frontCounterClockwise) {
	D3D12_RASTERIZER_DESC desc = {};
	desc.FillMode = D3D12_FILL_MODE_SOLID;
	desc.CullMode = cullMode;
	desc.FrontCounterClockwise = frontCounterClockwise;
	desc.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
	desc.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	desc.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
	desc.DepthClipEnable = TRUE;
	desc.MultisampleEnable = FALSE;
	desc.AntialiasedLineEnable = FALSE;
	desc.ForcedSampleCount = 0;
	desc.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
	return desc;
}

D3D12_DEPTH_STENCIL_DESC MakeStandardDepthStencilDesc(bool enableDepthTest, bool enableDepthWrite) {
	D3D12_DEPTH_STENCIL_DESC desc = {};
	desc.DepthEnable = enableDepthTest;
	desc.DepthWriteMask = enableDepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	desc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	desc.StencilEnable = FALSE;
	return desc;
}

D3D12_BLEND_DESC MakeStandardBlendDesc(bool enableAlphaBlend) {
	if (!enableAlphaBlend) {
		return InitDefaultBlendDesc();
	}

	D3D12_BLEND_DESC desc = InitDefaultBlendDesc();
	D3D12_RENDER_TARGET_BLEND_DESC& rt = desc.RenderTarget[0];
	rt.BlendEnable = TRUE;
	rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
	rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
	rt.BlendOp = D3D12_BLEND_OP_ADD;
	rt.SrcBlendAlpha = D3D12_BLEND_ONE;
	rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
	rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	return desc;
}

D3D12_GRAPHICS_PIPELINE_STATE_DESC MakeStandardGraphicsPsoDesc(
	ID3D12RootSignature* rootSignature,
	GPUProgram* gpuProgram,
	D3D12_INPUT_LAYOUT_DESC inputLayout,
	D3D12_PRIMITIVE_TOPOLOGY_TYPE primitiveTopologyType,
	bool enableDepthTest,
	bool enableDepthWrite,
	bool enableAlphaBlend,
	DXGI_FORMAT colorRTFormat,
	DXGI_FORMAT depthFormat,
	D3D12_CULL_MODE cullMode,
	bool frontCounterClockwise,
	DXGI_FORMAT indirectRTFormat = DXGI_FORMAT_UNKNOWN) {
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.InputLayout = inputLayout;
	desc.pRootSignature = rootSignature;
	desc.VS = gpuProgram->mVertexShader;
	desc.PS = gpuProgram->mFragmentShader;
	desc.PrimitiveTopologyType = primitiveTopologyType;
	ForwardRenderTargetLayout::Make(colorRTFormat, depthFormat, indirectRTFormat).ApplyTo(desc);
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState = MakeStandardRasterizerDesc(cullMode, frontCounterClockwise);
	desc.DepthStencilState = MakeStandardDepthStencilDesc(enableDepthTest, enableDepthWrite);
	desc.BlendState = MakeStandardBlendDesc(enableAlphaBlend);
	return desc;
}

ID3D12PipelineState* CreateStandardGraphicsPso(const char* label, D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
	ID3D12PipelineState* pipelineState = nullptr;
	using ProfileClock=std::chrono::steady_clock;
	const bool trackStartup=GetEnvironmentFlag(L"DX12_STARTUP_PROFILE",false);
	const auto started=trackStartup ? ProfileClock::now() : ProfileClock::time_point{};
	HRESULT hr = GetDirect3DDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipelineState));
	if (trackStartup) {
		const auto ms=std::chrono::duration<double,std::milli>(ProfileClock::now()-started).count();
		if (ms>=25.0) {
			printf("[Startup] graphics PSO label=%s ms=%.3f status=0x%08X vsBytes=%zu psBytes=%zu\n",
				label ? label : "unnamed",ms,static_cast<unsigned>(hr),desc.VS.BytecodeLength,desc.PS.BytecodeLength);
			fflush(stdout);
		}
	}
	if (FAILED(hr)) {
		printf("[%s] CreateGraphicsPipelineState failed: 0x%08X root=%p vs=%p ps=%p layout=%u rt=%d dsv=%d\n",
			label,
			static_cast<unsigned int>(hr),
			desc.pRootSignature,
			desc.VS.pShaderBytecode,
			desc.PS.pShaderBytecode,
			desc.InputLayout.NumElements,
			desc.RTVFormats[0],
			desc.DSVFormat);
		return nullptr;
	}
	RegisterGpuResource(pipelineState,
		GpuResourceCategory::PipelineState,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		label,
		L"PipelineState");
	return pipelineState;
}

ID3D12PipelineState* CreateStandardGraphicsPso(
	const char* label,
	ID3D12RootSignature* rootSignature,
	GPUProgram* gpuProgram,
	D3D12_INPUT_LAYOUT_DESC inputLayout,
	D3D12_PRIMITIVE_TOPOLOGY_TYPE primitiveTopologyType,
	bool enableDepthTest,
	bool enableDepthWrite,
	DXGI_FORMAT colorRTFormat,
	D3D12_CULL_MODE cullMode,
	bool frontCounterClockwise,
	bool enableAlphaBlend = false,
	DXGI_FORMAT indirectRTFormat = DXGI_FORMAT_UNKNOWN,
	DXGI_FORMAT depthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT) {
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = MakeStandardGraphicsPsoDesc(
		rootSignature,
		gpuProgram,
		inputLayout,
		primitiveTopologyType,
		enableDepthTest,
		enableDepthWrite,
		enableAlphaBlend,
		colorRTFormat,
		depthFormat,
		cullMode,
		frontCounterClockwise,
		indirectRTFormat);
	return CreateStandardGraphicsPso(label, desc);
}
}
struct D3DHardwareMemoryInfo {
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT mLayout;
	UINT64 mRowSizedInBytes;
	UINT mRowCount;
};
ID3D12Resource* GenBufferObject(ID3D12GraphicsCommandList* inCommandList, const void* inData, int inDataLen, D3D12_RESOURCE_STATES inFinalResourceState) {
	ID3D12Resource* bufferObject = nullptr;
	D3D12_HEAP_PROPERTIES d3d12_heap_properties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	D3D12_RESOURCE_DESC d3d12ResourceDesc = {
		D3D12_RESOURCE_DIMENSION_BUFFER, 0, static_cast<UINT64>(inDataLen), 1, 1, 1,
		DXGI_FORMAT_UNKNOWN, 1, 0, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE
	};
	GetDirect3DDevice()->CreateCommittedResource(
		&d3d12_heap_properties,
		D3D12_HEAP_FLAG_NONE,
		&d3d12ResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&bufferObject));
	if (bufferObject == nullptr) {
		return nullptr;
	}
	D3D12_RESOURCE_DESC Desc = bufferObject->GetDesc();
	UINT64 memorySizeUsed = 0;
	D3DHardwareMemoryInfo hardwareMemoryInfo = { 0 };
	
	GetDirect3DDevice()->GetCopyableFootprints(&Desc, 0, 1, 0, &hardwareMemoryInfo.mLayout, &hardwareMemoryInfo.mRowCount, &hardwareMemoryInfo.mRowSizedInBytes, &memorySizeUsed);

	ID3D12Resource* tempbufferObject = nullptr;
	D3D12_HEAP_PROPERTIES d3d12_heap_properties1 = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	GetDirect3DDevice()->CreateCommittedResource(
		&d3d12_heap_properties1,
		D3D12_HEAP_FLAG_NONE,
		&d3d12ResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempbufferObject));
	if (!tempbufferObject) {
		bufferObject->Release();
		return nullptr;
	}
	tempbufferObject->SetName(L"Temp Vertex Buffer");

	BYTE* pData;
	HRESULT hr = tempbufferObject->Map(0, NULL, reinterpret_cast<void**>(&pData));
	if (FAILED(hr) || !pData) {
		tempbufferObject->Release();
		bufferObject->Release();
		return nullptr;
	}
	BYTE* pDstAGPVBO = reinterpret_cast<BYTE*>(pData + hardwareMemoryInfo.mLayout.Offset);
	const BYTE* pSrcCPUVertexData = reinterpret_cast<const BYTE*>(inData);
	for (UINT y = 0; y < hardwareMemoryInfo.mRowCount; ++y) {
		memcpy(pDstAGPVBO + hardwareMemoryInfo.mLayout.Footprint.RowPitch * y, pSrcCPUVertexData + hardwareMemoryInfo.mRowSizedInBytes * y, hardwareMemoryInfo.mRowSizedInBytes);
	}
	tempbufferObject->Unmap(0, NULL);

	if (tempbufferObject != nullptr) {
		inCommandList->CopyBufferRegion(bufferObject, 0, tempbufferObject, hardwareMemoryInfo.mLayout.Offset, hardwareMemoryInfo.mLayout.Footprint.Width);
		D3D12_RESOURCE_BARRIER barrier = InitResourceBarrier(bufferObject, D3D12_RESOURCE_STATE_COPY_DEST, inFinalResourceState);
		inCommandList->ResourceBarrier(1, &barrier);
		RegisterGpuResource(bufferObject,
			GpuResourceCategory::Buffer,
			GpuResourceOwnerKind::FeatureOwned,
			static_cast<UINT64>(inDataLen),
			"Buffer.GenBufferObject",
			L"Buffer");
		RegisterGpuResource(tempbufferObject,
			GpuResourceCategory::UploadBuffer,
			GpuResourceOwnerKind::Temporary,
			memorySizeUsed,
			"UploadTempBuffer.GenBufferObject",
			L"Temp Vertex Buffer");
		UploadManager::RetireUploadResource(tempbufferObject, memorySizeUsed, "UploadTempBuffer.GenBufferObject");
	}
	return bufferObject;
}
ID3D12Resource* CreateTextureObject(DXGI_FORMAT inFormat,int inWidth,int inHeight,int inArraySize,int inMipmapLevelCount=1) {
	ID3D12Resource* texture = nullptr;
	D3D12_RESOURCE_DESC imageResourceDesc = {};
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0;
	imageResourceDesc.Width = inWidth;
	imageResourceDesc.Height = inHeight;
	imageResourceDesc.DepthOrArraySize = inArraySize;
	imageResourceDesc.MipLevels = inMipmapLevelCount;
	imageResourceDesc.Format = inFormat;
	imageResourceDesc.SampleDesc.Count = 1;
	imageResourceDesc.SampleDesc.Quality = 0;
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	D3D12_HEAP_PROPERTIES textureHeapProperties = {};
	textureHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
	textureHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	textureHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	textureHeapProperties.CreationNodeMask = 1;
	textureHeapProperties.VisibleNodeMask = 1;

	HRESULT hr = sD3DDevice->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&imageResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,//因为这里是临时内存的拷贝目标
		nullptr,
		IID_PPV_ARGS(&texture));
	if (FAILED(hr)) {
		return nullptr;
	}
	return texture;
}
D3D12_HEAP_PROPERTIES InitD3D12HeapProperties(D3D12_HEAP_TYPE inD3D12_HEAP_TYPE) {
	D3D12_HEAP_PROPERTIES d3d12HeapProperties = {
		inD3D12_HEAP_TYPE,D3D12_CPU_PAGE_PROPERTY_UNKNOWN,D3D12_MEMORY_POOL_UNKNOWN,1,1
	};
	return d3d12HeapProperties;
}
D3D12_BLEND_DESC InitDefaultBlendDesc() {
	D3D12_BLEND_DESC d3d12BlendDesc = { 0 };
	d3d12BlendDesc.AlphaToCoverageEnable = FALSE;
	d3d12BlendDesc.IndependentBlendEnable = FALSE;
	const D3D12_RENDER_TARGET_BLEND_DESC defaultRenderTargetBlendDesc = {
		FALSE,FALSE,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
		D3D12_LOGIC_OP_NOOP,
		D3D12_COLOR_WRITE_ENABLE_ALL,
	};
	for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
		d3d12BlendDesc.RenderTarget[i] = defaultRenderTargetBlendDesc;
	return d3d12BlendDesc;
}
D3D12_RESOURCE_BARRIER InitResourceBarrier(ID3D12Resource* pResource, D3D12_RESOURCE_STATES stateBefore, D3D12_RESOURCE_STATES stateAfter) {
	D3D12_RESOURCE_BARRIER d3dResourceBarrier;
	ZeroMemory(&d3dResourceBarrier, sizeof(d3dResourceBarrier));
	d3dResourceBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	d3dResourceBarrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	d3dResourceBarrier.Transition.pResource = pResource;
	d3dResourceBarrier.Transition.StateBefore = stateBefore;
	d3dResourceBarrier.Transition.StateAfter = stateAfter;
	d3dResourceBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	return d3dResourceBarrier;
}
ID3D12Resource* LoadHDRITextureFromFile(ID3D12GraphicsCommandList* inCommandList, const char* inFilePath, DXGI_FORMAT inFormat) {
	int image_width, image_height, channel_count;
	float* pixelData = stbi_loadf(inFilePath, &image_width, &image_height, &channel_count, 3);
	if (!inCommandList || !pixelData || image_width <= 0 || image_height <= 0) {
		printf("[Texture] Failed to load HDRI texture: %s\n", inFilePath ? inFilePath : "<null>");
		if (pixelData) {
			stbi_image_free(pixelData);
		}
		return nullptr;
	}

	D3D12_RESOURCE_DESC imageResourceDesc = { };
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0; // may be 0, 4KB, 64KB, or 4MB. 0 will let runtime decide between 64KB and 4MB (4MB for multi-sampled textures)
	imageResourceDesc.Width = image_width; // width of the texture
	imageResourceDesc.Height = image_height; // height of the texture
	imageResourceDesc.DepthOrArraySize = 1; // if 3d image, depth of 3d image. Otherwise an array of 1D or 2D textures (we only have one image, so we set 1)
	imageResourceDesc.MipLevels = 1; // Number of mipmaps. We are not generating mipmaps for this texture, so we have only one level
	imageResourceDesc.Format = inFormat; // This is the dxgi format of the image (format of the pixels)
	imageResourceDesc.SampleDesc.Count = 1; // This is the number of samples per pixel, we just want 1 sample
	imageResourceDesc.SampleDesc.Quality = 0; // The quality level of the samples. Higher is better quality, but worse performance
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; // The arrangement of the pixels. Setting to unknown lets the driver choose the most efficient one
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE; // no flags

	ID3D12Resource* texture = nullptr;
	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties, // a default heap
		D3D12_HEAP_FLAG_NONE, // no flags
		&imageResourceDesc, // the description of our texture
		D3D12_RESOURCE_STATE_COPY_DEST, // We will copy the texture from the upload heap to here, so we start it out in a copy dest state
		nullptr, // used for render targets and depth/stencil buffers
		IID_PPV_ARGS(&texture));
	if (FAILED(hr)) {
		stbi_image_free(pixelData);
		return nullptr;
	}
	texture->SetName(L"Texture2D");

	UINT64 textureUploadBufferSize;
	GetDirect3DDevice()->GetCopyableFootprints(&imageResourceDesc, 0, 1, 0, nullptr, nullptr, nullptr, &textureUploadBufferSize);
	ID3D12Resource* tempBuffer;
	D3D12_HEAP_PROPERTIES tempHeapProperties = {};
	tempHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempHeapProperties.CreationNodeMask = 1;
	tempHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Alignment = 0;
	tempResourceDesc.Width = textureUploadBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	hr = GetDirect3DDevice()->CreateCommittedResource(
		&tempHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (FAILED(hr) || !tempBuffer) {
		texture->Release();
		stbi_image_free(pixelData);
		return nullptr;
	}
	tempBuffer->SetName(L"Temp Texture Buffer");

	UINT64 memorySizeUsed = 0;
	D3DHardwareMemoryInfo textureMemoryInfo = { 0 };
	D3D12_RESOURCE_DESC Desc = texture->GetDesc();
	GetDirect3DDevice()->GetCopyableFootprints(&Desc, 0, 1, 0, &textureMemoryInfo.mLayout, &textureMemoryInfo.mRowCount, &textureMemoryInfo.mRowSizedInBytes, &memorySizeUsed);

	BYTE* tempBufferData;
	hr = tempBuffer->Map(0, NULL, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		tempBuffer->Release();
		texture->Release();
		stbi_image_free(pixelData);
		return nullptr;
	}
	BYTE* pDstAGPBuffer = reinterpret_cast<BYTE*>(tempBufferData + textureMemoryInfo.mLayout.Offset);
	for (UINT y = 0; y < textureMemoryInfo.mRowCount; ++y) {
		memcpy(pDstAGPBuffer + textureMemoryInfo.mLayout.Footprint.RowPitch * y, ((unsigned char*)pixelData) + textureMemoryInfo.mRowSizedInBytes * y, textureMemoryInfo.mRowSizedInBytes);
	}
	tempBuffer->Unmap(0, NULL);

	if (tempBuffer != nullptr) {
		D3D12_TEXTURE_COPY_LOCATION dst = {};
		dst.pResource = texture;
		dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		dst.SubresourceIndex = 0;
		D3D12_TEXTURE_COPY_LOCATION src = {};
		src.pResource = tempBuffer;
		src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		src.PlacedFootprint = textureMemoryInfo.mLayout;
		inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	}

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = texture;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	inCommandList->ResourceBarrier(1, &barrier);
	RegisterGpuResource(texture,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::Unknown,
		memorySizeUsed,
		"Texture.LoadHDRITextureFromFile",
		L"Texture2D");
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.LoadHDRITextureFromFile",
		L"Temp Texture Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.LoadHDRITextureFromFile");
	inFormat = imageResourceDesc.Format;
	stbi_image_free(pixelData);
	return texture;
}
ID3D12Resource* CreateTexture2D(ID3D12GraphicsCommandList* inCommandList, LPCTSTR inFilePath, DXGI_FORMAT& inFormat) {
	ImageData* imageData = LoadImageDataFromFile(inFilePath);
	if (!inCommandList || !imageData || !imageData->mPixelData || imageData->mImageWidth <= 0 || imageData->mImageHeight <= 0) {
		wprintf(L"[Texture] Failed to load texture: %ls\n", inFilePath ? inFilePath : L"<null>");
		if (imageData) {
			free(imageData->mPixelData);
			delete imageData;
		}
		return nullptr;
	}
	D3D12_RESOURCE_DESC imageResourceDesc = { };
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0; // may be 0, 4KB, 64KB, or 4MB. 0 will let runtime decide between 64KB and 4MB (4MB for multi-sampled textures)
	imageResourceDesc.Width = imageData->mImageWidth; // width of the texture
	imageResourceDesc.Height = imageData->mImageHeight; // height of the texture
	imageResourceDesc.DepthOrArraySize = 1; // if 3d image, depth of 3d image. Otherwise an array of 1D or 2D textures (we only have one image, so we set 1)
	imageResourceDesc.MipLevels = 1; // Number of mipmaps. We are not generating mipmaps for this texture, so we have only one level
	imageResourceDesc.Format = imageData->mDXGI_FORMAT; // This is the dxgi format of the image (format of the pixels)
	imageResourceDesc.SampleDesc.Count = 1; // This is the number of samples per pixel, we just want 1 sample
	imageResourceDesc.SampleDesc.Quality = 0; // The quality level of the samples. Higher is better quality, but worse performance
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; // The arrangement of the pixels. Setting to unknown lets the driver choose the most efficient one
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE; // no flags

	ID3D12Resource* texture = nullptr;
	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties, // a default heap
		D3D12_HEAP_FLAG_NONE, // no flags
		&imageResourceDesc, // the description of our texture
		D3D12_RESOURCE_STATE_COPY_DEST, // We will copy the texture from the upload heap to here, so we start it out in a copy dest state
		nullptr, // used for render targets and depth/stencil buffers
		IID_PPV_ARGS(&texture));
	if (FAILED(hr)) {
		free(imageData->mPixelData);
		delete imageData;
		return nullptr;
	}
	texture->SetName(L"Texture Buffer");

	UINT64 textureUploadBufferSize;
	GetDirect3DDevice()->GetCopyableFootprints(&imageResourceDesc, 0, 1, 0, nullptr, nullptr, nullptr, &textureUploadBufferSize);
	ID3D12Resource* tempBuffer;
	D3D12_HEAP_PROPERTIES tempHeapProperties = {};
	tempHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempHeapProperties.CreationNodeMask = 1;
	tempHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Alignment = 0;
	tempResourceDesc.Width = textureUploadBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	hr = GetDirect3DDevice()->CreateCommittedResource(
		&tempHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (FAILED(hr) || !tempBuffer) {
		texture->Release();
		free(imageData->mPixelData);
		delete imageData;
		return nullptr;
	}
	tempBuffer->SetName(L"Temp Texture Buffer");

	UINT64 memorySizeUsed = 0;
	D3DHardwareMemoryInfo textureMemoryInfo = { 0 };
	D3D12_RESOURCE_DESC Desc = texture->GetDesc();
	GetDirect3DDevice()->GetCopyableFootprints(&Desc, 0, 1, 0, &textureMemoryInfo.mLayout, &textureMemoryInfo.mRowCount, &textureMemoryInfo.mRowSizedInBytes, &memorySizeUsed);

	BYTE* tempBufferData;
	hr = tempBuffer->Map(0, NULL, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		// Release category: pre-submit failure. No copy/barrier was recorded.
		tempBuffer->Release();
		texture->Release();
		free(imageData->mPixelData);
		delete imageData;
		return nullptr;
	}
	BYTE* pDstAGPBuffer = reinterpret_cast<BYTE*>(tempBufferData + textureMemoryInfo.mLayout.Offset);
	for (UINT y = 0; y < textureMemoryInfo.mRowCount; ++y) {
		memcpy(pDstAGPBuffer + textureMemoryInfo.mLayout.Footprint.RowPitch * y, imageData->mPixelData + textureMemoryInfo.mRowSizedInBytes * y, textureMemoryInfo.mRowSizedInBytes);
	}
	tempBuffer->Unmap(0, NULL);

	if (tempBuffer != nullptr) {
		D3D12_TEXTURE_COPY_LOCATION dst = {};
		dst.pResource = texture;
		dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		dst.SubresourceIndex = 0;
		D3D12_TEXTURE_COPY_LOCATION src = {};
		src.pResource = tempBuffer;
		src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		src.PlacedFootprint = textureMemoryInfo.mLayout;
		inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	}

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = texture;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	inCommandList->ResourceBarrier(1, &barrier);
	RegisterGpuResource(texture,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::FeatureOwned,
		memorySizeUsed,
		"Texture.CreateTexture2D",
		L"Texture Buffer");
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.CreateTexture2D",
		L"Temp Texture Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.CreateTexture2D");
	inFormat = imageResourceDesc.Format;
	free(imageData->mPixelData);
	delete imageData;
	return texture;
}
ID3D12Resource* CreateIntermediateBuffer(UINT64 inBufferSize) {
	ID3D12Resource* tempBuffer = nullptr;
	D3D12_HEAP_PROPERTIES tempBufferHeapProperties = {};
	tempBufferHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempBufferHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempBufferHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempBufferHeapProperties.CreationNodeMask = 1;
	tempBufferHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Alignment = 0;
	tempResourceDesc.Width = inBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	GetDirect3DDevice()->CreateCommittedResource(
		&tempBufferHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (tempBuffer) {
		tempBuffer->SetName(L"Temp Buffer");
	}
	return tempBuffer;
}
inline void MemcpySubresource(
	_In_ const D3D12_MEMCPY_DEST* pDest,
	_In_ const D3D12_SUBRESOURCE_DATA* pSrc,
	SIZE_T RowSizeInBytes,
	UINT NumRows,
	UINT NumSlices)
{
	for (UINT z = 0; z < NumSlices; ++z)
	{
		BYTE* pDestSlice = reinterpret_cast<BYTE*>(pDest->pData) + pDest->SlicePitch * z;
		const BYTE* pSrcSlice = reinterpret_cast<const BYTE*>(pSrc->pData) + pSrc->SlicePitch * z;
		for (UINT y = 0; y < NumRows; ++y)
		{
			memcpy(pDestSlice + pDest->RowPitch * y,
				pSrcSlice + pSrc->RowPitch * y,
				RowSizeInBytes);
		}
	}
}
ID3D12Resource* CreateTextureCube(ID3D12GraphicsCommandList* inCommandList, LPCTSTR* inFilePath) {
	ImageData* imageData = LoadImageDataFromFile(inFilePath[0]);
	if (!inCommandList || !imageData || !imageData->mPixelData) {
		if (imageData) {
			free(imageData->mPixelData);
			delete imageData;
		}
		return nullptr;
	}
	const UINT num2DSubresources = 6;
	ID3D12Resource* textureCube = CreateTextureObject(imageData->mDXGI_FORMAT, imageData->mImageWidth, imageData->mImageHeight, num2DSubresources,1);
	if (!textureCube) {
		free(imageData->mPixelData);
		delete imageData;
		return nullptr;
	}
	textureCube->SetName(L"Texture Cube");
	D3D12_RESOURCE_DESC textureCubeDesc = textureCube->GetDesc();

	UINT64 tempMemorySize = static_cast<UINT64>(sizeof(D3D12_PLACED_SUBRESOURCE_FOOTPRINT) + sizeof(UINT) + sizeof(UINT64)) * num2DSubresources;
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT* pLayouts = reinterpret_cast<D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(new unsigned char[tempMemorySize]);
	UINT* pNumRows = reinterpret_cast<UINT*>(pLayouts + num2DSubresources);
	UINT64* pRowSizesInBytes = reinterpret_cast<UINT64*>(pNumRows + num2DSubresources);
	UINT64 textureUploadBufferSize;
	sD3DDevice->GetCopyableFootprints(&textureCubeDesc, 0, num2DSubresources, 0, pLayouts, pNumRows, pRowSizesInBytes, &textureUploadBufferSize);

	ID3D12Resource* tempBuffer = CreateIntermediateBuffer(textureUploadBufferSize);
	if (!tempBuffer) {
		delete[]((unsigned char*)pLayouts);
		free(imageData->mPixelData);
		delete imageData;
		textureCube->Release();
		return nullptr;
	}
	BYTE* tempBufferData;
	HRESULT hr = tempBuffer->Map(0, NULL, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		tempBuffer->Release();
		delete[]((unsigned char*)pLayouts);
		free(imageData->mPixelData);
		delete imageData;
		textureCube->Release();
		return nullptr;
	}
	{
		D3D12_SUBRESOURCE_DATA srcData = {};
		srcData.pData = (const void*)imageData->mPixelData;
		srcData.RowPitch = static_cast<UINT>(textureCubeDesc.Width * 4);
		srcData.SlicePitch = static_cast<UINT>(textureCubeDesc.Width * textureCubeDesc.Height * 4);
		D3D12_MEMCPY_DEST DestData = { tempBufferData + pLayouts[0].Offset, pLayouts[0].Footprint.RowPitch, pLayouts[0].Footprint.RowPitch * pNumRows[0] };
		MemcpySubresource(&DestData, &srcData, (SIZE_T)pRowSizesInBytes[0], pNumRows[0], pLayouts[0].Footprint.Depth);
		free(imageData->mPixelData);
		delete imageData;
		imageData = nullptr;
	}
	{
		for (UINT i = 1; i < num2DSubresources; ++i)
		{
			ImageData* faceImageData = LoadImageDataFromFile(inFilePath[i]);
			if (!faceImageData || !faceImageData->mPixelData) {
				if (faceImageData) {
					free(faceImageData->mPixelData);
					delete faceImageData;
				}
				tempBuffer->Unmap(0, NULL);
				tempBuffer->Release();
				delete[]((unsigned char*)pLayouts);
				textureCube->Release();
				return nullptr;
			}
			D3D12_SUBRESOURCE_DATA srcData = {};
			srcData.pData = (const void*)faceImageData->mPixelData;
			srcData.RowPitch = static_cast<UINT>(textureCubeDesc.Width*4);
			srcData.SlicePitch = static_cast<UINT>(textureCubeDesc.Width * textureCubeDesc.Height * 4);
			D3D12_MEMCPY_DEST DestData = { tempBufferData + pLayouts[i].Offset, pLayouts[i].Footprint.RowPitch, pLayouts[i].Footprint.RowPitch * pNumRows[i] };
			MemcpySubresource(&DestData, &srcData, (SIZE_T)pRowSizesInBytes[i], pNumRows[i], pLayouts[i].Footprint.Depth);
			free(faceImageData->mPixelData);
			delete faceImageData;
		}
	}
	tempBuffer->Unmap(0, NULL);
	if (tempBuffer != nullptr) {
		for (UINT i = 0; i < num2DSubresources; ++i)
		{
			D3D12_TEXTURE_COPY_LOCATION dst = {};
			dst.pResource = textureCube;
			dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			dst.SubresourceIndex = i;

			D3D12_TEXTURE_COPY_LOCATION src = {};
			src.pResource = tempBuffer;
			src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			src.PlacedFootprint = pLayouts[i];

			inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
		}
	}

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = textureCube;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	inCommandList->ResourceBarrier(1, &barrier);
	RegisterGpuResource(textureCube,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::Unknown,
		0,
		"TextureCube.CreateTextureCube",
		L"Texture Cube");
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.CreateTextureCube",
		L"Temp Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.CreateTextureCube");
	//inFormat = imageResourceDesc.Format;
	delete[]((unsigned char*)pLayouts);
	return textureCube;
}
bool InitializeDirect3D12(HWND inHWND, int inWidth, int inHeight, D3D12Presentation presentation, bool rasterOnly,
	bool frameGeneration) {
	const int requestedFrameBuffers=GetEnvironmentInt(L"DX12_ISEKAI_REVIEW_MAIN_FRAME_BUFFERS",0);
	const bool reviewFrameBuffers=requestedFrameBuffers!=0&&
		GetEnvironmentFlag(L"DX12_FRAME_PIPELINING",false)&&
		GetEnvironmentFlag(L"DX12_ISEKAI_MISTBANK_STREET_COMPARISON",false)&&
		GetEnvironmentFlag(L"DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY",false)&&
		!GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true);
	sFrameBufferCount=kDefaultFrameBufferCount;
	if (reviewFrameBuffers) {
		if (requestedFrameBuffers<kDefaultFrameBufferCount||requestedFrameBuffers>kMaxFrameBufferCount) return false;
		sFrameBufferCount=requestedFrameBuffers;
	}
	const bool streamlineInitialized = DlssRuntime::Initialize(frameGeneration, rasterOnly);
	const bool streamlineHooks = streamlineInitialized && DlssRuntime::PresentationHooks();
	CrownShader::Boot(" streamline");
	sDeviceRemoved = false;
	sDeviceRemovedReason = S_OK;
	sViewportWidth = inWidth;
	sViewportHeight = inHeight;
	HRESULT hr;
	UINT dxgiFactoryFlags = 0;
#ifndef _DEBUG
	// 测试版排错用：DX12_CROWN_DEBUG_LAYER=1 时打开调试层
	if (Crown::TestBuild() && GetEnvironmentFlag(L"DX12_CROWN_DEBUG_LAYER", false)) {
		Microsoft::WRL::ComPtr<ID3D12Debug> layer;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)))) layer->EnableDebugLayer();
	}
	// 测试版默认留下显卡最后在做什么的记录，卡死后能查到是哪一步。测速时不开，免得量到记录本身。
	if (Crown::TestBuild() && GetEnvironmentFlag(L"DX12_DRED", GetEnvironmentInt(L"DX12_CROWN_BENCH", 0) == 0)) {
		Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> trail;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&trail)))) {
			trail->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			trail->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			trail->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			printf("[D3D12] DRED on\n");
		}
	}
#endif
#ifdef _DEBUG
	// 检查调试层是否可用
	{
		const bool enableDebugLayer = GetEnvironmentFlag(L"DX12_D3D12_DEBUG_LAYER", true);
		if (enableDebugLayer) {
			ID3D12Debug* debugController = nullptr;
			if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
				debugController->EnableDebugLayer();
				dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
				debugController->Release();
			}
		}
		else {
			printf("[D3D12] Debug layer disabled by DX12_D3D12_DEBUG_LAYER=0 for performance testing.\n");
		}
		const bool enableDred = GetEnvironmentFlag(L"DX12_DRED", true);
		if (enableDred) {
			ID3D12DeviceRemovedExtendedDataSettings1* dredSettings = nullptr;
			if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dredSettings)))) {
				dredSettings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
				dredSettings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
				dredSettings->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
				dredSettings->Release();
			}
		}
		else {
			printf("[D3D12] DRED disabled by DX12_DRED=0 for performance testing.\n");
		}
	}
#endif
	IDXGIFactory4* dxgiFactory;
	hr = CreateDXGIFactory2(dxgiFactoryFlags,IID_PPV_ARGS(&dxgiFactory));
	if (FAILED(hr)) {
		return false;
	}
	// Manual hooking: swap chains created from the upgraded factory are
	// Streamline proxies, so DLSS-G sees Present / ResizeBuffers.
	if (streamlineHooks && !DlssRuntime::UpgradeInterface(reinterpret_cast<IUnknown**>(&dxgiFactory)))
		printf("[DLSS.Streamline] factory upgrade failed; frame generation unavailable\n");
	IDXGIAdapter1* adapter;
	int adapterIndex = 0;
	bool adapterFound = false;
	while (dxgiFactory->EnumAdapters1(adapterIndex, &adapter) != DXGI_ERROR_NOT_FOUND) {
		DXGI_ADAPTER_DESC1 desc;
		adapter->GetDesc1(&desc);
		if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
			continue;
		}
		hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device), nullptr);
		if (SUCCEEDED(hr)) {
			adapterFound = true;
			break;
		}
		adapterIndex++;
	}
	if (!adapterFound) {
		return false;
	}
	hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&sD3DDevice));
	if (FAILED(hr)) {
		return false;
	}
	CrownShader::Boot(" d3d12");
	if (streamlineInitialized) DlssRuntime::AttachDevice(sD3DDevice);
	CrownShader::Boot(" dlss");
	D3D12_COMMAND_QUEUE_DESC cqDesc = {};
	if (streamlineHooks) {
		// Manual hooking also requires ID3D12Device::CreateCommandQueue to go
		// through the proxy. The engine keeps using the native device.
		ID3D12Device* proxy = sD3DDevice;
		proxy->AddRef();
		if (DlssRuntime::UpgradeInterface(reinterpret_cast<IUnknown**>(&proxy))) sStreamlineDeviceProxy = proxy;
		else proxy->Release();
	}
	hr = (sStreamlineDeviceProxy ? sStreamlineDeviceProxy : sD3DDevice)->CreateCommandQueue(&cqDesc, IID_PPV_ARGS(&sCommandQueue));
	if (FAILED(hr)) {
		return false;
	}
	sCommandQueue->SetName(L"MainGraphicsQueue");
	DXGI_MODE_DESC backBufferDesc = {};
	backBufferDesc.Width = inWidth;
	backBufferDesc.Height = inHeight;
	backBufferDesc.Format = sColorRTFormat;
	DXGI_SAMPLE_DESC sampleDesc = {};
	sampleDesc.Count = 1;

	DXGI_SWAP_CHAIN_DESC swapChainDesc = {};
	swapChainDesc.BufferCount = sFrameBufferCount;
	swapChainDesc.BufferDesc = backBufferDesc;
	swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	swapChainDesc.OutputWindow = inHWND;
	swapChainDesc.SampleDesc = sampleDesc;
	swapChainDesc.Windowed = true;
	sSwapChainFlags = 0;
	if (presentation == D3D12Presentation::UncappedWindowed) {
		IDXGIFactory5* factory5 = nullptr;
		if (SUCCEEDED(dxgiFactory->QueryInterface(IID_PPV_ARGS(&factory5)))) {
			BOOL allow = FALSE;
			if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))) && allow)
				swapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
			factory5->Release();
		}
	}

	IDXGISwapChain* tempSwapChain=nullptr;
	hr=dxgiFactory->CreateSwapChain(sCommandQueue,&swapChainDesc,&tempSwapChain);
	if (FAILED(hr) && swapChainDesc.Flags && !IsDeviceRemovedHRESULT(hr)) {
		printf("[DXGI] Low-latency swap chain unavailable (0x%08X). Retrying default flip.\n", unsigned(hr));
		swapChainDesc.Flags = 0;
		hr=dxgiFactory->CreateSwapChain(sCommandQueue,&swapChainDesc,&tempSwapChain);
	}
	if (FAILED(hr)||!tempSwapChain) return false;
	sSwapChainFlags = swapChainDesc.Flags;
	if (presentation == D3D12Presentation::UncappedWindowed)
		printf("[DXGI] syncInterval=0 windowedTearing=%u\n", unsigned(sSwapChainFlags!=0));
	hr=tempSwapChain->QueryInterface(IID_PPV_ARGS(&sSwapChain));
	tempSwapChain->Release();
	if (FAILED(hr)||!sSwapChain) return false;
	if (reviewFrameBuffers) {
		DXGI_SWAP_CHAIN_DESC actual{};
		if (FAILED(sSwapChain->GetDesc(&actual))||actual.BufferCount!=static_cast<UINT>(sFrameBufferCount)) return false;
		printf("[MainFrameBuffers] configured=%u\n",actual.BufferCount);
	}

	sCurrentFrameIndex = sSwapChain->GetCurrentBackBufferIndex();

	D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
	rtvHeapDesc.NumDescriptors = sFrameBufferCount;
	rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	hr = sD3DDevice->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&sRTVDescriptorHeap));
	if (FAILED(hr)) {
		return false;
	}
	GpuDescriptorHeapDesc swapChainRtvHeapGpuDesc = {};
	swapChainRtvHeapGpuDesc.type = rtvHeapDesc.Type;
	swapChainRtvHeapGpuDesc.descriptorCount = rtvHeapDesc.NumDescriptors;
	swapChainRtvHeapGpuDesc.flags = rtvHeapDesc.Flags;
	swapChainRtvHeapGpuDesc.owner = GpuResourceOwnerKind::Global;
	swapChainRtvHeapGpuDesc.tag = "SwapChainRTVHeap";
	swapChainRtvHeapGpuDesc.debugName = L"SwapChainRTVHeap";
	RegisterDescriptorHeap(sRTVDescriptorHeap, swapChainRtvHeapGpuDesc);
	D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = {};
	dsvHeapDesc.NumDescriptors = 1;
	dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	hr = sD3DDevice->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&sDSDescriptorHeap));
	if (SUCCEEDED(hr)) {
		GpuDescriptorHeapDesc mainDsvHeapGpuDesc = {};
		mainDsvHeapGpuDesc.type = dsvHeapDesc.Type;
		mainDsvHeapGpuDesc.descriptorCount = dsvHeapDesc.NumDescriptors;
		mainDsvHeapGpuDesc.flags = dsvHeapDesc.Flags;
		mainDsvHeapGpuDesc.owner = GpuResourceOwnerKind::Global;
		mainDsvHeapGpuDesc.tag = "MainDSVHeap";
		mainDsvHeapGpuDesc.debugName = L"MainDSVHeap";
		RegisterDescriptorHeap(sDSDescriptorHeap, mainDsvHeapGpuDesc);
	}

	sRTVDescriptorSize = sD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	D3D12_CPU_DESCRIPTOR_HANDLE rtvBaseHandle=sRTVDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	for (int i = 0; i < sFrameBufferCount; i++) {
		hr = sSwapChain->GetBuffer(i, IID_PPV_ARGS(&sRenderTargets[i]));
		if (FAILED(hr)) {
			return false;
		}
		wchar_t renderTargetName[64] = {};
		swprintf_s(renderTargetName, L"SwapChainBackBuffer%d", i);
		sRenderTargets[i]->SetName(renderTargetName);
		RegisterGpuResource(sRenderTargets[i],
			GpuResourceCategory::SwapChainBuffer,
			GpuResourceOwnerKind::Global,
			0,
			"SwapChainBackBuffer",
			renderTargetName);
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle;
		rtvHandle.ptr = rtvBaseHandle.ptr + i * sRTVDescriptorSize;
		sD3DDevice->CreateRenderTargetView(sRenderTargets[i], nullptr, rtvHandle);
	}
	D3D12_DEPTH_STENCIL_VIEW_DESC depthStencilDesc = {};
	depthStencilDesc.Format = sDSRTFormat;
	depthStencilDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	depthStencilDesc.Flags = D3D12_DSV_FLAG_NONE;

	D3D12_CLEAR_VALUE depthOptimizedClearValue = {};
	depthOptimizedClearValue.Format = sDSRTFormat;
	depthOptimizedClearValue.DepthStencil.Depth = 1.0f;
	depthOptimizedClearValue.DepthStencil.Stencil = 0;

	D3D12_HEAP_PROPERTIES d3dHeapProperties = {};
	d3dHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
	d3dHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	d3dHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	d3dHeapProperties.CreationNodeMask = 1;
	d3dHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC d3dResourceDesc = {};
	d3dResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	d3dResourceDesc.Alignment = 0;
	d3dResourceDesc.Width = inWidth;
	d3dResourceDesc.Height = inHeight;
	d3dResourceDesc.DepthOrArraySize = 1;
	d3dResourceDesc.MipLevels = 0;
	d3dResourceDesc.Format = sDSRTFormat;
	d3dResourceDesc.SampleDesc.Count = 1;
	d3dResourceDesc.SampleDesc.Quality = 0;
	d3dResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	d3dResourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	sD3DDevice->CreateCommittedResource(
		&d3dHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&d3dResourceDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&depthOptimizedClearValue,
		IID_PPV_ARGS(&sDepthStencilBuffer)
	);
	RegisterGpuResource(sDepthStencilBuffer,
		GpuResourceCategory::DepthStencil,
		GpuResourceOwnerKind::Global,
		static_cast<UINT64>(inWidth) * static_cast<UINT64>(inHeight) * 4,
		"MainDepthStencil",
		L"MainDepthStencil");
	sD3DDevice->CreateDepthStencilView(sDepthStencilBuffer, &depthStencilDesc, sDSDescriptorHeap->GetCPUDescriptorHandleForHeapStart());

	for (int i = 0; i <= AuxiliaryCommandSlot(); ++i) {
		auto& slot = sCommandSlots[i];
		hr = sD3DDevice->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator));
		if (FAILED(hr)) { ReleaseDirectCommandSlots(); return false; }
		const std::wstring slotName = i == AuxiliaryCommandSlot() ? L"Auxiliary" : L"Frame " + std::to_wstring(i);
		slot.allocator->SetName((slotName + L" command allocator").c_str());
		hr = sD3DDevice->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator, nullptr, IID_PPV_ARGS(&slot.commandList));
		if (FAILED(hr)) { ReleaseDirectCommandSlots(); return false; }
		slot.commandList->SetName((slotName + L" command list").c_str());
		hr = slot.commandList->Close();
		if (FAILED(hr)) { ReleaseDirectCommandSlots(); return false; }
	}

	hr = sD3DDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&sFence));
	if (FAILED(hr)) {
		return false;
	}
	sFence->SetName(L"MainFrameFence");
	if (GetEnvironmentFlag(L"DX12_ISEKAI_MAP_GPU_TIMESTAMPS",false)) {
		auto& timer=IsekaiMapGpuFrameTiming::DirectQueueSampler();
		if(!timer.Initialize(sD3DDevice,sCommandQueue,sFence,true))
			fprintf(stderr,"[IsekaiMapGpuFrame] query initialization failed hr=0x%08lX\n",static_cast<unsigned long>(timer.Status()));
	}
	if (GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING", false)) {
		const auto stride = static_cast<UINT>((std::clamp)(GetEnvironmentInt(L"DX12_GPU_PASS_TIMING_STRIDE", 1), 1, 1024));
		sRenderGraphGpuTiming.Initialize(sD3DDevice, sCommandQueue, sFence, stride,
			GetEnvironmentFlag(L"DX12_ISEKAI_TERRAIN_PIPELINE_STATS", false));
	}
	sFenceValue = 0;
	sFenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	if (sFenceEvent == nullptr) {
		return false;
	}
	gRTV_DescriptorSize = sD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	gDSV_DescriptorSize = sD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	gCBV_SRV_UAV_DescriptorSize = sD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	gSAMPLER_DescriptorSize = sD3DDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
	Material::mRootSignature = InitializeRootSignature();
	FrameResources::Initialize(sFrameBufferCount);
	if (GetEnvironmentFlag(L"DX12_ISEKAI_MAP_GPU_TIMESTAMPS", false)) {
		// Use the adapter that actually created this device, never a second enumeration.
		if (sD3DDevice->GetNodeCount() == 1) {
			const HRESULT memoryHr = adapter->QueryInterface(IID_PPV_ARGS(&sMapTimingMemoryAdapter));
			if (FAILED(memoryHr))
				printf("[IsekaiMapGpuMemory] unavailable=adapter_interface hr=0x%08lX\n", static_cast<unsigned long>(memoryHr));
		} else {
			printf("[IsekaiMapGpuMemory] unavailable=multiple_nodes\n");
		}
		sMapTimingNextMemorySampleMs = 0;
		sMapTimingPresentedFence = sMapTimingMemorySampledFence = 0;
	}
	return true;
}

bool ResizeDirect3D12BackBuffers(int inWidth, int inHeight) {
	if (sDeviceRemoved || !sD3DDevice || !sSwapChain) {
		return false;
	}
	const int newWidth = (std::max)(1, inWidth);
	const int newHeight = (std::max)(1, inHeight);
	if (newWidth == sViewportWidth && newHeight == sViewportHeight) {
		return true;
	}
	// DLSS-G must be off across ResizeBuffers. The caller turns it back on
	// from its own per-frame request (AI_NAV_DLSS_FRAME_GENERATION).
	DlssRuntime::EnableFrameGeneration(false);
	if (!TryWaitForGpuIdle()) return false;
	FlushDeferredD3D12Releases(true);
	for (int i = 0; i < sFrameBufferCount; ++i) {
		IUnknown* object = sRenderTargets[i];
		ImmediateReleaseD3D12ObjectAfterIdle(object);
		sRenderTargets[i] = nullptr;
	}
	{
		IUnknown* object = sDepthStencilBuffer;
		ImmediateReleaseD3D12ObjectAfterIdle(object);
		sDepthStencilBuffer = nullptr;
	}
	const HRESULT resizeHr = sSwapChain->ResizeBuffers(
		sFrameBufferCount,
		static_cast<UINT>(newWidth),
		static_cast<UINT>(newHeight),
		sColorRTFormat,
		sSwapChainFlags);
	if (FAILED(resizeHr)) {
		if (IsDeviceRemovedHRESULT(resizeHr)) {
			MarkDeviceRemoved(resizeHr, "SwapChain.ResizeBuffers");
		}
		else {
			printf("[D3D12] ResizeBuffers failed hr=0x%08X size=%dx%d\n",
				static_cast<unsigned int>(resizeHr),
				newWidth,
				newHeight);
		}
		return false;
	}
	sViewportWidth = newWidth;
	sViewportHeight = newHeight;
	sCurrentFrameIndex = sSwapChain->GetCurrentBackBufferIndex();
	if (!CreateSwapChainBackBufferViews() || !CreateMainDepthStencilBuffer()) {
		printf("[D3D12] Resize recreate backbuffer/depth resources failed size=%dx%d\n", newWidth, newHeight);
		return false;
	}
	printf("[D3D12] Resized swapchain/backbuffer to %dx%d.\n", newWidth, newHeight);
	return true;
}

ID3D12Device* GetDirect3DDevice() {
	return sD3DDevice;
}
ID3D12CommandQueue* GetDirect3DCommandQueue() {
	return sCommandQueue;
}
int GetDefaultFrameBufferCount() {
	return sFrameBufferCount;
}
DXGI_FORMAT GetBackBufferFormat() {
	return sColorRTFormat;
}
DXGI_FORMAT GetDepthStencilFormat() {
	return sDSRTFormat;
}
int GetD3D12ViewportWidth() {
	return sViewportWidth;
}
int GetD3D12ViewportHeight() {
	return sViewportHeight;
}
bool IsDirect3DDeviceRemoved() {
	return sDeviceRemoved;
}
D3D12FrameConnectionStats GetD3D12FrameConnectionStats() {
	D3D12FrameConnectionStats stats = {};
	stats.frameIndex = sCurrentFrameIndex >= 0 ? static_cast<unsigned int>(sCurrentFrameIndex) : 0;
	stats.completedFenceValue = sFence ? sFence->GetCompletedValue() : 0;
	stats.currentFenceValue = sFenceValue;
	stats.deferredReleaseCount = GetDeferredD3D12ReleaseCount();
	stats.deviceRemoved = sDeviceRemoved;
	return stats;
}
void ReleaseD3D12ObjectAfterGpuIdle(IUnknown* object, const char* tag) {
	if (!object) {
		return;
	}
	RetireGpuObjectAfterFence(object, sFenceValue + 1, tag);
}
void FlushDeferredD3D12Releases(bool forceRelease) {
	const UINT64 completedFence = (forceRelease || !sFence) ? UINT64_MAX : sFence->GetCompletedValue();
	FlushRetiredGpuObjects(completedFence, forceRelease);
}
size_t GetDeferredD3D12ReleaseCount() {
	return GetRetiredGpuObjectCount();
}
void LogD3D12LifetimeSummary(const char* context) {
	const UINT64 completedFence = sFence ? sFence->GetCompletedValue() : 0;
	LogGpuResourceManagerSummary(context, completedFence, sFenceValue);
}
static bool WaitForDirectFence(UINT64 targetFence, const char* context, UINT64* completedAtReturn = nullptr) {
	if (sDeviceRemoved || !sFence || !sFenceEvent || targetFence > sFenceValue) {
		return false;
	}
	UINT64 completedFence = sFence->GetCompletedValue();
	if (completedFence != UINT64_MAX && completedFence < targetFence) {
		const HRESULT eventHr = sFence->SetEventOnCompletion(targetFence, sFenceEvent);
		if (FAILED(eventHr)) {
			if (IsDeviceRemovedHRESULT(eventHr)) MarkDeviceRemoved(eventHr, context);
			printf("[D3D12] %s SetEventOnCompletion failed hr=0x%08X\n", context, static_cast<unsigned>(eventHr));
			return false;
		}
		const DWORD waitResult = WaitForSingleObject(sFenceEvent, INFINITE);
		if (waitResult != WAIT_OBJECT_0) return false;
		completedFence = sFence->GetCompletedValue();
	}
	if (completedFence == UINT64_MAX) {
		MarkDeviceRemoved(DXGI_ERROR_DEVICE_REMOVED, context);
		return false;
	}
	if (completedAtReturn) *completedAtReturn = completedFence;
	return completedFence >= targetFence;
}

bool WaitForD3D12SubmittedFence(UINT64 targetFence) {
	return !sUnfencedSubmission && WaitForDirectFence(targetFence, "WaitForD3D12SubmittedFence");
}

void WaitForPreviousFrame(D3D12FrameWaitPolicy policy) {
	sPreparedFrameSlot = -1;
	if (sDeviceRemoved || sUnfencedSubmission || sCommandListFailed || !sFence || !sFenceEvent ||
		!sSwapChain || !sDepthStencilBuffer || sRecordingCommandSlot >= 0) {
		sFrameWaitFailed = true;
		return;
	}
	const UINT frameIndex = sSwapChain->GetCurrentBackBufferIndex();
	if (frameIndex >= static_cast<UINT>(sFrameBufferCount) || !sRenderTargets[frameIndex]) {
		sFrameWaitFailed = true;
		return;
	}
	const UINT64 targetFenceBeforeWait = policy == D3D12FrameWaitPolicy::ReuseFrameSlot
		? (std::max)(sCommandSlots[frameIndex].submittedFence, sCommandSlots[AuxiliaryCommandSlot()].submittedFence)
		: sFenceValue;
	static LARGE_INTEGER sFrameConnectionFrequency = {};
	static LARGE_INTEGER sFrameConnectionIntervalStart = {};
	static double sFrameConnectionWaitSumMs = 0.0;
	static unsigned int sFrameConnectionSamples = 0;
	if (sFrameConnectionFrequency.QuadPart == 0) {
		QueryPerformanceFrequency(&sFrameConnectionFrequency);
		QueryPerformanceCounter(&sFrameConnectionIntervalStart);
	}
	static const bool traceFrameWait = GetEnvironmentFlag(L"DX12_FRAME_PIPELINING_TRACE", false);
	LARGE_INTEGER waitBegin = {};
	if (traceFrameWait || DebugSetting_PerfRenderBreakdown()) {
		QueryPerformanceCounter(&waitBegin);
	}
	const UINT64 completedBeforeWait = sFence->GetCompletedValue();
	UINT64 completedAfterWait = 0;
	if (!WaitForDirectFence(targetFenceBeforeWait, "WaitForPreviousFrame", &completedAfterWait)) {
		sFrameWaitFailed = true;
		return;
	}
	sFrameWaitFailed = false;
	LARGE_INTEGER traceWaitEnd = {};
	if (traceFrameWait) QueryPerformanceCounter(&traceWaitEnd);
	if (DebugSetting_PerfRenderBreakdown() && waitBegin.QuadPart != 0 && sFrameConnectionFrequency.QuadPart != 0) {
		LARGE_INTEGER waitEnd = {};
		QueryPerformanceCounter(&waitEnd);
		const double waitMs = static_cast<double>(waitEnd.QuadPart - waitBegin.QuadPart) * 1000.0 / static_cast<double>(sFrameConnectionFrequency.QuadPart);
		sFrameConnectionWaitSumMs += waitMs;
		++sFrameConnectionSamples;
		const double intervalMs = static_cast<double>(DebugSetting_PerfIntervalSeconds()) * 1000.0;
		const double wallMs = static_cast<double>(waitEnd.QuadPart - sFrameConnectionIntervalStart.QuadPart) * 1000.0 / static_cast<double>(sFrameConnectionFrequency.QuadPart);
		if (wallMs >= intervalMs && sFrameConnectionSamples > 0) {
			printf("[PerfRender] frameConnection avgWaitMs=%.3f samples=%u completedBefore=%llu targetBefore=%llu completedAfter=%llu currentFrame=%u\n",
				sFrameConnectionWaitSumMs / static_cast<double>(sFrameConnectionSamples),
				sFrameConnectionSamples,
				static_cast<unsigned long long>(completedBeforeWait),
				static_cast<unsigned long long>(targetFenceBeforeWait),
				static_cast<unsigned long long>(completedAfterWait),
				frameIndex);
			sFrameConnectionWaitSumMs = 0.0;
			sFrameConnectionSamples = 0;
			sFrameConnectionIntervalStart = waitEnd;
		}
	}
	FlushDeferredD3D12Releases(false);
	WriteCompletedMapGpuFrames();
	sRenderGraphGpuTiming.Drain();
	LogD3D12LifetimeSummary("WaitForPreviousFrame");
	sCurrentFrameIndex = static_cast<int>(frameIndex);
	sPreparedFrameSlot = sCurrentFrameIndex;
	FrameResources::BeginFrame(frameIndex, completedAfterWait);
	if (traceFrameWait) {
		UINT64 priorNormalSubmit = 0;
		for (int index = 0; index < sFrameBufferCount; ++index) {
			priorNormalSubmit = (std::max)(priorNormalSubmit, sCommandSlots[index].submittedFence);
		}
		const double blockedMs = completedBeforeWait < targetFenceBeforeWait && sFrameConnectionFrequency.QuadPart > 0
			? static_cast<double>(traceWaitEnd.QuadPart - waitBegin.QuadPart) * 1000.0 /
				static_cast<double>(sFrameConnectionFrequency.QuadPart)
			: 0.0;
		printf("[FramePipelineWait] frame=%llu policy=%s slot=%u priorSubmit=%llu target=%llu completedBefore=%llu completedAfter=%llu blockedMs=%.4f\n",
			static_cast<unsigned long long>(FrameResources::GetStats().totalBegins),
			policy == D3D12FrameWaitPolicy::ReuseFrameSlot ? "slot" : "serial", frameIndex,
			static_cast<unsigned long long>(priorNormalSubmit), static_cast<unsigned long long>(targetFenceBeforeWait),
			static_cast<unsigned long long>(completedBeforeWait), static_cast<unsigned long long>(completedAfterWait), blockedMs);
	}
}
static bool TryWaitForGpuIdle() {
	if (sDeviceRemoved || !sCommandQueue || !sFence || !sFenceEvent || sRecordingCommandSlot >= 0) {
		return false;
	}
	sPreparedFrameSlot = -1;
	const UINT64 fenceToWaitFor = sFenceValue + 1;
	const HRESULT signalHr = sCommandQueue->Signal(sFence, fenceToWaitFor);
	if (FAILED(signalHr)) {
		if (IsDeviceRemovedHRESULT(signalHr)) {
			MarkDeviceRemoved(signalHr, "WaitForGpuIdle.Signal");
		}
		printf("[D3D12] Idle Signal failed hr=0x%08X\n", static_cast<unsigned>(signalHr));
		return false;
	}
	sFenceValue = fenceToWaitFor;
	if (!WaitForDirectFence(fenceToWaitFor, "WaitForGpuIdle")) return false;
	sUnfencedSubmission = false;
	FlushDeferredD3D12Releases(false);
	LogD3D12LifetimeSummary("WaitForGpuIdle");
	if (sSwapChain) {
		sCurrentFrameIndex = sSwapChain->GetCurrentBackBufferIndex();
	}
	return true;
}
void WaitForGpuIdle() {
	(void)TryWaitForGpuIdle();
}
ID3D12Resource* GetCurrentBackBufferResource() {
	if (sCurrentFrameIndex < 0 || sCurrentFrameIndex >= sFrameBufferCount) {
		return nullptr;
	}
	return sRenderTargets[sCurrentFrameIndex];
}
FrameBufferRT* BeginRenderFrame(ID3D12GraphicsCommandList* inCommandList, bool manageBarriers) {
	if (manageBarriers) {
		D3D12_RESOURCE_BARRIER barrier0 = InitResourceBarrier(sRenderTargets[sCurrentFrameIndex], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
		inCommandList->ResourceBarrier(1, &barrier0);
	}
	FrameBufferRT* frameBuffer = new FrameBufferRT;
	frameBuffer->mColorBuffer.mDescriptorHeap = sRTVDescriptorHeap;
	frameBuffer->mColorBuffer.mRTV.ptr = frameBuffer->mColorBuffer.mDescriptorHeap->GetCPUDescriptorHandleForHeapStart().ptr + sCurrentFrameIndex * GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	frameBuffer->mColorBuffer.mFormat = sColorRTFormat;
	frameBuffer->mDSBuffer.mDescriptorHeap = sDSDescriptorHeap;
	frameBuffer->mDSBuffer.mRTV = frameBuffer->mDSBuffer.mDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	frameBuffer->mDSBuffer.mFormat = sDSRTFormat;
	inCommandList->OMSetRenderTargets(1, &frameBuffer->mColorBuffer.mRTV, FALSE, &frameBuffer->mDSBuffer.mRTV);
	D3D12_VIEWPORT viewport = { 0.0f,0.0f,float(sViewportWidth),float(sViewportHeight),0.0f,1.0f };
	D3D12_RECT scissorRect = { 0,0,sViewportWidth,sViewportHeight };
	inCommandList->RSSetViewports(1, &viewport);
	inCommandList->RSSetScissorRects(1, &scissorRect);
	const float clearColor[] = { 0.1f, 0.4f, 0.6f, 1.0f };
	inCommandList->ClearRenderTargetView(frameBuffer->mColorBuffer.mRTV, clearColor, 0, nullptr);
	inCommandList->ClearDepthStencilView(frameBuffer->mDSBuffer.mRTV, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
	return frameBuffer;
}
void EndRenderFrame(ID3D12GraphicsCommandList* inCmdList, bool manageBarriers) {
	if (manageBarriers) {
		D3D12_RESOURCE_BARRIER frameEndBerrier = InitResourceBarrier(sRenderTargets[sCurrentFrameIndex], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
		inCmdList->ResourceBarrier(1, &frameEndBerrier);
	}
}
bool Direct3DSwapBuffers() {
	if (sDeviceRemoved || sUnfencedSubmission || sFrameWaitFailed || sCommandListFailed ||
		!sSwapChain || !GetCurrentBackBufferResource()) {
		return false;
	}
	UINT presentFlags = 0;
	if (sSwapChainFlags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) {
		BOOL exclusive = FALSE;
		if (SUCCEEDED(sSwapChain->GetFullscreenState(&exclusive, nullptr)) && !exclusive)
			presentFlags = DXGI_PRESENT_ALLOW_TEARING;
	}
	DlssRuntime::SetMarker(DlssRuntime::Marker::PresentStart);
	const HRESULT hr = sSwapChain->Present(0, presentFlags);
	DlssRuntime::SetMarker(DlssRuntime::Marker::PresentEnd);
	if (FAILED(hr) && IsDeviceRemovedHRESULT(hr)) {
		MarkDeviceRemoved(hr, "Present");
	}
	if (hr == S_OK) LogMapTimingVideoMemory();
	return hr == S_OK;
}
void CleanUpDirect3D12() {
	if (sMapTimingMemoryAdapter) {
		sMapTimingMemoryAdapter->Release();
		sMapTimingMemoryAdapter = nullptr;
	}
	const bool directQueueIdle = TryWaitForGpuIdle();
	auto& mapTimer=IsekaiMapGpuFrameTiming::DirectQueueSampler();
	WriteCompletedMapGpuFrames();
	sRenderGraphGpuTiming.Finish(directQueueIdle, sDeviceRemoved);
	if(GetEnvironmentFlag(L"DX12_ISEKAI_MAP_GPU_TIMESTAMPS",false)) {
		const auto counters=mapTimer.Counters();
		const bool completed = sDeviceRemoved || directQueueIdle;
		printf("[IsekaiMapGpuFrameEnd] recorded=%llu submitted=%llu collected=%llu ringFull=%llu cancelled=%llu unfenced=%llu invalid=%llu completed=%u\n",
			static_cast<unsigned long long>(counters.recorded),static_cast<unsigned long long>(counters.submitted),
			static_cast<unsigned long long>(counters.collected),static_cast<unsigned long long>(counters.ringFull),
			static_cast<unsigned long long>(counters.cancelledBeforeExecute),static_cast<unsigned long long>(counters.unfenced),
			static_cast<unsigned long long>(counters.invalid),completed?1u:0u);
		if(completed) mapTimer.ShutdownAfterQueueIdle();
	}
	ShutdownSkinnedMeshComputeResources();
	ShutdownTextureUploadComputeResources();
	const bool mayRelease = directQueueIdle || sDeviceRemoved || !sCommandQueue;
	FlushDeferredD3D12Releases(mayRelease);
	if (mayRelease) {
		DlssRuntime::Shutdown();
		UploadManager::ReleaseTransientUploads();
		DescriptorAllocator::ReleaseTransientHeaps();
		ReleaseDirectCommandSlots();
	} else {
		printf("[D3D12] Cleanup could not confirm queue idle; retaining command storage.\n");
	}
	LogD3D12LifetimeSummary("CleanUpDirect3D12");
	UploadManager::LogSummary("CleanUpDirect3D12", false);
	DescriptorAllocator::LogSummary("CleanUpDirect3D12", false);
	FrameResources::LogSummary("CleanUpDirect3D12", false);
	LogGpuResourceManagerOwnershipAudit("CleanUpDirect3D12", false);
	LogGpuConstantBufferAudit("CleanUpDirect3D12", false);
	LogGpuDescriptorHeapAudit("CleanUpDirect3D12", false);
	LogGpuResourceManagerDetails("CleanUpDirect3D12", 16, false);
	if (mayRelease && sFenceEvent) {
		CloseHandle(sFenceEvent);
		sFenceEvent = nullptr;
	}
	FrameResources::Shutdown();
}
ID3D12GraphicsCommandList* GetCommandList(ID3D12PipelineState* inPSO) {
	if (sDeviceRemoved || sUnfencedSubmission || sFrameWaitFailed || sCommandListFailed || sRecordingCommandSlot >= 0) {
		return nullptr;
	}
	const int slotIndex = sPreparedFrameSlot >= 0 ? sPreparedFrameSlot : AuxiliaryCommandSlot();
	sPreparedFrameSlot = -1;
	auto& slot = sCommandSlots[slotIndex];
	// Auxiliary recordings can replace shared scene resources. Drain the full
	// queue before a startup/resize list writes through those existing paths.
	const UINT64 targetFence = slotIndex == AuxiliaryCommandSlot() ? sFenceValue : slot.submittedFence;
	if (!slot.allocator || !slot.commandList || !WaitForD3D12SubmittedFence(targetFence)) {
		sFrameWaitFailed = true;
		return nullptr;
	}
	HRESULT hr = slot.allocator->Reset();
	if (FAILED(hr)) {
		sFrameWaitFailed = true;
		if (IsDeviceRemovedHRESULT(hr)) {
			MarkDeviceRemoved(hr, "CommandAllocator.Reset");
		}
		return nullptr;
	}
	hr = slot.commandList->Reset(slot.allocator, inPSO);
	if (FAILED(hr)) {
		sFrameWaitFailed = true;
		if (IsDeviceRemovedHRESULT(hr)) {
			MarkDeviceRemoved(hr, "CommandList.Reset");
		}
		return nullptr;
	}
	sRecordingCommandSlot = slotIndex;
	sActiveCommandRecordingSerial = ++sCommandRecordingSerial;
	UploadManager::BeginTransientRecording(static_cast<unsigned int>(slotIndex));
	DescriptorAllocator::BeginTransientRecording(static_cast<unsigned int>(slotIndex));
	return slot.commandList;
}
void EndCommandList(int inDeltaFenceValue) {
	if (sRecordingCommandSlot < 0) return;
	const int slotIndex = sRecordingCommandSlot;
	auto& slot = sCommandSlots[slotIndex];
	const UINT64 recordingSerial = sActiveCommandRecordingSerial;
	sRecordingCommandSlot = -1;
	sActiveCommandRecordingSerial = 0;
	auto* commandList = slot.commandList;
	auto& timer = IsekaiMapGpuFrameTiming::DirectQueueSampler();
	if (sDeviceRemoved || !commandList || !sCommandQueue || !sFence) {
		timer.OnNotExecuted(commandList);
		sRenderGraphGpuTiming.OnNotExecuted(commandList);
		return;
	}
	static const bool traceLegionCpu = GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_CPU_STAGES", false);
	const bool measureSubmit = traceLegionCpu && timer.IsActive() && slotIndex != AuxiliaryCommandSlot();
	const auto submitStart = measureSubmit ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
	sRenderGraphGpuTiming.Resolve(commandList);
	const HRESULT closeHr = commandList->Close();
	if (FAILED(closeHr)) {
		timer.OnNotExecuted(commandList);
		sRenderGraphGpuTiming.OnNotExecuted(commandList);
		sCommandListFailed = true;
		if (IsDeviceRemovedHRESULT(closeHr)) MarkDeviceRemoved(closeHr, "CommandList.Close");
		return;
	}
	ID3D12CommandList* lists[] = { commandList };
	sCommandQueue->ExecuteCommandLists(_countof(lists), lists);
	const UINT64 submissionFence = sFenceValue + static_cast<UINT64>((std::max)(1, inDeltaFenceValue));
	const HRESULT signalHr = sCommandQueue->Signal(sFence, submissionFence);
	if (FAILED(signalHr)) {
		sUnfencedSubmission = true;
		timer.OnSignalFailedAfterExecute(commandList, signalHr);
		sRenderGraphGpuTiming.OnUnfenced(commandList, signalHr);
		if (IsDeviceRemovedHRESULT(signalHr)) MarkDeviceRemoved(signalHr, "EndCommandList.Signal");
		printf("[D3D12] EndCommandList Signal failed hr=0x%08X\n", static_cast<unsigned>(signalHr));
		return;
	}
	if (measureSubmit) {
		const double submitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitStart).count();
		printf("[LegionQueueSubmit] fence=%llu queueSubmitMs=%.5f\n",
			static_cast<unsigned long long>(submissionFence), submitMs);
	}
	sFenceValue = submissionFence;
	slot.submittedFence = submissionFence;
	slot.submittedSerial = recordingSerial;
	sLastSuccessfulCommandSubmissionSerial = recordingSerial;
	// Match the rendered frame, not subsequent auxiliary recordings or idle waits.
	if (sMapTimingMemoryAdapter && slotIndex != AuxiliaryCommandSlot()) sMapTimingPresentedFence = submissionFence;
	timer.OnSubmitted(commandList, submissionFence);
	sRenderGraphGpuTiming.OnSubmitted(commandList, submissionFence);
	if (slotIndex != AuxiliaryCommandSlot()) {
		FrameResources::EndFrame(static_cast<unsigned int>(slotIndex), submissionFence);
	}
}
int GetD3D12RecordingCommandSlot() {
	return sRecordingCommandSlot;
}
unsigned int GetD3D12CommandSlotCount() {
	return static_cast<unsigned int>(AuxiliaryCommandSlot()+1);
}
UINT64 GetD3D12CommandRecordingSerial() {
	return sActiveCommandRecordingSerial;
}
UINT64 GetD3D12LastSuccessfulCommandSubmissionSerial() {
	return sDeviceRemoved ? 0 : sLastSuccessfulCommandSubmissionSerial;
}
UINT64 GetD3D12CompletedMainSubmissionFenceForSlot(int slot, UINT64 serial) noexcept {
	if (slot < 0 || slot >= AuxiliaryCommandSlot() || !serial || !sFence ||
		sDeviceRemoved || sUnfencedSubmission || sFrameWaitFailed || sCommandListFailed) return 0;
	const auto& submission = sCommandSlots[slot];
	if (submission.submittedSerial != serial || !submission.submittedFence) return 0;
	// Do not confuse a removed device's UINT64_MAX sentinel with completion.
	const UINT64 completed = sFence->GetCompletedValue();
	return completed != UINT64_MAX && completed >= submission.submittedFence ? submission.submittedFence : 0;
}
bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList* commandList) noexcept {
	return commandList && !sDeviceRemoved && sRecordingCommandSlot >= 0 && sRecordingCommandSlot < AuxiliaryCommandSlot() &&
		commandList == sCommandSlots[sRecordingCommandSlot].commandList;
}
bool BeginD3D12GpuPassGraph(ID3D12GraphicsCommandList* commandList) noexcept {
	return !sDeviceRemoved && sRecordingCommandSlot >= 0 && commandList == sCommandSlots[sRecordingCommandSlot].commandList &&
		sRenderGraphGpuTiming.BeginGraph(commandList, sActiveCommandRecordingSerial);
}
void EndD3D12GpuPassGraph(ID3D12GraphicsCommandList* commandList) noexcept {
	sRenderGraphGpuTiming.EndGraph(commandList);
}
bool BeginD3D12GpuPassTiming(ID3D12GraphicsCommandList* commandList, UINT passIndex, const char* name) noexcept {
	return sRenderGraphGpuTiming.BeginPass(commandList, passIndex, name);
}
void EndD3D12GpuPassTiming(ID3D12GraphicsCommandList* commandList) noexcept {
	sRenderGraphGpuTiming.EndPass(commandList);
}
bool BeginD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept {
	return sRenderGraphGpuTiming.BeginAssetView(commandList,view);
}
void EndD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept {
	sRenderGraphGpuTiming.EndAssetView(commandList,view);
}
void CullD3D12GpuAssetView(ID3D12GraphicsCommandList* commandList, UINT view) noexcept {
	sRenderGraphGpuTiming.CullAssetView(commandList,view);
}
RHICommandList::RHICommandList() {
	mCommandList = GetCommandList();
}
RHICommandList::~RHICommandList() {
	if (mCommandList) EndCommandList();
}
ID3D12DescriptorHeap* CreateDescriptorHeap(int inDescriptorCount,
	D3D12_DESCRIPTOR_HEAP_TYPE inD3D12_DESCRIPTOR_HEAP_TYPE,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	ID3D12DescriptorHeap* d3d12DescriptorHeap = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.NumDescriptors = inDescriptorCount;
	descriptorHeapDesc.Flags = (inD3D12_DESCRIPTOR_HEAP_TYPE==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || inD3D12_DESCRIPTOR_HEAP_TYPE==D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER)?
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE ;
	descriptorHeapDesc.Type = inD3D12_DESCRIPTOR_HEAP_TYPE;
	GetDirect3DDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&d3d12DescriptorHeap));
	if (d3d12DescriptorHeap) {
		GpuDescriptorHeapDesc heapGpuDesc = {};
		heapGpuDesc.type = descriptorHeapDesc.Type;
		heapGpuDesc.descriptorCount = descriptorHeapDesc.NumDescriptors;
		heapGpuDesc.flags = descriptorHeapDesc.Flags;
		heapGpuDesc.owner = owner;
		heapGpuDesc.tag = tag ? tag : "DescriptorHeap.CreateDescriptorHeap";
		heapGpuDesc.debugName = debugName ? debugName : L"DescriptorHeap";
		RegisterDescriptorHeap(d3d12DescriptorHeap, heapGpuDesc);
	}
	return d3d12DescriptorHeap;
}
ID3D12DescriptorHeap* CreateStandardVertexCBVDescriptorHeap() {
	ID3D12DescriptorHeap* d3d12DescriptorHeap = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.NumDescriptors = 3;
	descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	GetDirect3DDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&d3d12DescriptorHeap));
	if (d3d12DescriptorHeap) {
		GpuDescriptorHeapDesc heapGpuDesc = {};
		heapGpuDesc.type = descriptorHeapDesc.Type;
		heapGpuDesc.descriptorCount = descriptorHeapDesc.NumDescriptors;
		heapGpuDesc.flags = descriptorHeapDesc.Flags;
		heapGpuDesc.owner = GpuResourceOwnerKind::FeatureOwned;
		heapGpuDesc.tag = "DescriptorHeap.StandardVertexCBV";
		heapGpuDesc.debugName = L"Standard Vertex CBV Heap";
		RegisterDescriptorHeap(d3d12DescriptorHeap, heapGpuDesc);
	}
	return d3d12DescriptorHeap;
}
ID3D12DescriptorHeap* CreateStandardPixelCBVDescriptorHeap() {
	ID3D12DescriptorHeap* d3d12DescriptorHeap = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.NumDescriptors = 1;
	descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	HRESULT result=GetDirect3DDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&d3d12DescriptorHeap));
	if (result != S_OK) {
		printf("CreateStandardPixelCBVDescriptorHeap failed!\n");
	}
	if (d3d12DescriptorHeap) {
		GpuDescriptorHeapDesc heapGpuDesc = {};
		heapGpuDesc.type = descriptorHeapDesc.Type;
		heapGpuDesc.descriptorCount = descriptorHeapDesc.NumDescriptors;
		heapGpuDesc.flags = descriptorHeapDesc.Flags;
		heapGpuDesc.owner = GpuResourceOwnerKind::FeatureOwned;
		heapGpuDesc.tag = "DescriptorHeap.StandardPixelCBV";
		heapGpuDesc.debugName = L"Standard Pixel CBV Heap";
		RegisterDescriptorHeap(d3d12DescriptorHeap, heapGpuDesc);
	}
	return d3d12DescriptorHeap;
}
ID3D12DescriptorHeap* CreateStandardPixelSRVDescriptorHeap() {
	ID3D12DescriptorHeap* d3d12DescriptorHeap = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.NumDescriptors = 16;
	descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	GetDirect3DDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&d3d12DescriptorHeap));
	if (d3d12DescriptorHeap) {
		GpuDescriptorHeapDesc heapGpuDesc = {};
		heapGpuDesc.type = descriptorHeapDesc.Type;
		heapGpuDesc.descriptorCount = descriptorHeapDesc.NumDescriptors;
		heapGpuDesc.flags = descriptorHeapDesc.Flags;
		heapGpuDesc.owner = GpuResourceOwnerKind::FeatureOwned;
		heapGpuDesc.tag = "DescriptorHeap.StandardPixelSRV";
		heapGpuDesc.debugName = L"Standard Pixel SRV Heap";
		RegisterDescriptorHeap(d3d12DescriptorHeap, heapGpuDesc);
	}
	return d3d12DescriptorHeap;
}
ID3D12Resource* GenConstantBuffer(int inDataLen, GpuResourceOwnerKind owner, const char* tag, const wchar_t* debugName) {
	if (sDeviceRemoved || inDataLen <= 0) {
		return nullptr;
	}
	ID3D12Resource* d3d12Resource = nullptr;

	D3D12_HEAP_PROPERTIES d3d12_HEAP_PROPERTIES = {};
	d3d12_HEAP_PROPERTIES.Type = D3D12_HEAP_TYPE_UPLOAD;
	d3d12_HEAP_PROPERTIES.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	d3d12_HEAP_PROPERTIES.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	d3d12_HEAP_PROPERTIES.CreationNodeMask = 1;
	d3d12_HEAP_PROPERTIES.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC d3d12_RESOURCE_DESC;
	d3d12_RESOURCE_DESC.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	d3d12_RESOURCE_DESC.Alignment = 0;
	d3d12_RESOURCE_DESC.Width = inDataLen;
	d3d12_RESOURCE_DESC.Height = 1;
	d3d12_RESOURCE_DESC.DepthOrArraySize = 1;
	d3d12_RESOURCE_DESC.MipLevels = 1;
	d3d12_RESOURCE_DESC.Format = DXGI_FORMAT_UNKNOWN;
	d3d12_RESOURCE_DESC.SampleDesc.Count = 1;
	d3d12_RESOURCE_DESC.SampleDesc.Quality = 0;
	d3d12_RESOURCE_DESC.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	d3d12_RESOURCE_DESC.Flags = D3D12_RESOURCE_FLAG_NONE;

	const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&d3d12_HEAP_PROPERTIES, // this heap will be used to upload the constant buffer data
		D3D12_HEAP_FLAG_NONE, // no flags
		&d3d12_RESOURCE_DESC, // size of the resource heap. Must be a multiple of 64KB for single-textures and constant buffers
		D3D12_RESOURCE_STATE_GENERIC_READ, // will be data that is read from so we keep it in the generic read state
		nullptr, // we do not have use an optimized clear value for constant buffers
		IID_PPV_ARGS(&d3d12Resource));
	if (FAILED(hr) || !d3d12Resource) {
		if (IsDeviceRemovedHRESULT(hr)) {
			MarkDeviceRemoved(hr, "GenConstantBuffer.CreateCommittedResource");
		} else {
			printf("[D3D12] Warning: constant buffer CreateCommittedResource failed hr=0x%08X bytes=%d\n",
				static_cast<unsigned int>(hr), inDataLen);
		}
		return nullptr;
	}
	const char* resourceTag = tag ? tag : "ConstantBuffer.GenConstantBuffer";
	const wchar_t* resourceDebugName = debugName ? debugName : L"Constant Buffer";
	d3d12Resource->SetName(resourceDebugName);
	RegisterGpuResource(d3d12Resource,
		GpuResourceCategory::ConstantBuffer,
		owner,
		static_cast<UINT64>(inDataLen),
		resourceTag,
		resourceDebugName);

	//D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {};
	//cbvDesc.BufferLocation = d3d12Resource->GetGPUVirtualAddress();
	//cbvDesc.SizeInBytes = (sizeof(ConstantBuffer) + 255) & ~255;    // CB size is required to be 256-byte aligned.
	//
	//D3D12_CPU_DESCRIPTOR_HANDLE dstDescriptorPtr = inDescriptorStartPtr;
	//dstDescriptorPtr.ptr += inDescriptorIndex * gCBV_SRV_UAV_DescriptorSize;
	//GetDirect3DDevice()->CreateConstantBufferView(&cbvDesc, dstDescriptorPtr);

	return d3d12Resource;
}
void UpdateConstantBuffer(ID3D12Resource*inGPUConstantBuffer, void* inData, int inDataLen) {
	if (sDeviceRemoved || !inGPUConstantBuffer || !inData || inDataLen <= 0) {
		return;
	}
	D3D12_RANGE d3d12Range = { 0 };
	d3d12Range.Begin = 0;
	d3d12Range.End = 0;
	UINT8* pData = nullptr;
	const HRESULT hr = inGPUConstantBuffer->Map(0, &d3d12Range, reinterpret_cast<void**>(&pData));
	if (FAILED(hr) || !pData) {
		if (IsDeviceRemovedHRESULT(hr)) {
			MarkDeviceRemoved(hr, "UpdateConstantBuffer.Map");
		} else {
			static int sConstantBufferMapWarningCount = 0;
			if (sConstantBufferMapWarningCount < 8) {
				printf("[D3D12] Warning: constant buffer Map failed hr=0x%08X resource=%p bytes=%d\n",
					static_cast<unsigned int>(hr),
					inGPUConstantBuffer,
					inDataLen);
				++sConstantBufferMapWarningCount;
			}
		}
		return;
	}
	memcpy(pData, inData, inDataLen);
	inGPUConstantBuffer->Unmap(0, NULL);
}
static StandardShaderSet MakeStandardShaderSet(
	LPCWSTR vertexShaderPath,
	LPCWSTR pixelShaderPath,
	StandardVertexLayout vertexLayout,
	D3D12_PRIMITIVE_TOPOLOGY_TYPE topologyType,
	bool enableDepthTest,
	bool enableDepthWrite,
	bool enableAlphaBlend,
	D3D12_CULL_MODE cullMode,
	bool frontCounterClockwise) {
	StandardShaderSet shaderSet = {};
	shaderSet.mVertexShaderPath = vertexShaderPath;
	shaderSet.mPixelShaderPath = pixelShaderPath;
	shaderSet.mVertexLayout = vertexLayout;
	shaderSet.mTopologyType = topologyType;
	shaderSet.mEnableDepthTest = enableDepthTest;
	shaderSet.mEnableDepthWrite = enableDepthWrite;
	shaderSet.mEnableAlphaBlend = enableAlphaBlend;
	shaderSet.mCullMode = cullMode;
	shaderSet.mFrontCounterClockwise = frontCounterClockwise;
	return shaderSet;
}
bool GetStandardShaderSet(StandardPsoPreset inPreset, StandardShaderSet& outShaderSet) {
	switch (inPreset) {
	case StandardPsoPreset::UIUnlit:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_ui_vs.hlsl", L"Res/standard_ui_unlit_ps.hlsl",
			StandardVertexLayout::UI, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			false, false, true, D3D12_CULL_MODE_NONE, false);
		return true;
	case StandardPsoPreset::MeshUnlit:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_static_pnt_vs.hlsl", L"Res/standard_mesh_unlit_ps.hlsl",
			StandardVertexLayout::StaticPNT, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, true);
		return true;
	case StandardPsoPreset::MeshBlinnPhong:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_static_pnt_vs.hlsl", L"Res/standard_mesh_blinn_phong_ps.hlsl",
			StandardVertexLayout::StaticPNT, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, true);
		return true;
	case StandardPsoPreset::MeshPbrIbl:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_static_vs.hlsl", L"Res/standard_mesh_pbr_ibl_ps.hlsl",
			StandardVertexLayout::StaticPNTTangent, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, true);
		return true;
	case StandardPsoPreset::SkinnedUnlit:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_skinned_vs.hlsl", L"Res/standard_mesh_unlit_ps.hlsl",
			StandardVertexLayout::SkinnedPNTTangentBone, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, false); 
		return true;
	case StandardPsoPreset::SkinnedBlinnPhong:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_skinned_vs.hlsl", L"Res/standard_mesh_blinn_phong_ps.hlsl",
			StandardVertexLayout::SkinnedPNTTangentBone, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, false);
		return true;
	case StandardPsoPreset::SkinnedPbrIbl:
		outShaderSet = MakeStandardShaderSet(L"Res/standard_skinned_vs.hlsl", L"Res/standard_mesh_pbr_ibl_ps.hlsl",
			StandardVertexLayout::SkinnedPNTTangentBone, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
			true, true, false, D3D12_CULL_MODE_BACK, false);
		return true;
	default:
		return false;
	} 
}
ID3D12PipelineState* GenStandardPipelineStateObject(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, const StandardPsoDesc& inDesc) {
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = MakeStandardGraphicsPsoDesc(
		inRootSignature,
		inGPUProgram,
		GetStandardInputLayout(inDesc.mVertexLayout),
		inDesc.mTopologyType,
		inDesc.mEnableDepthTest,
		inDesc.mEnableDepthWrite,
		inDesc.mEnableAlphaBlend,
		inDesc.mColorRTFormat,
		inDesc.mDepthFormat,
		inDesc.mCullMode,
		inDesc.mFrontCounterClockwise,
		inDesc.mIndirectRTFormat);
	return CreateStandardGraphicsPso("GenStandardPipelineStateObject", desc);
}
ID3D12PipelineState* GenIvgPbrPipeline(ID3D12RootSignature* root,GPUProgram* program,const StandardPsoDesc& pso) {
	auto desc=MakeStandardGraphicsPsoDesc(root,program,{},pso.mTopologyType,pso.mEnableDepthTest,
		pso.mEnableDepthWrite,pso.mEnableAlphaBlend,pso.mColorRTFormat,pso.mDepthFormat,pso.mCullMode,
		pso.mFrontCounterClockwise,pso.mIndirectRTFormat);
	return CreateStandardGraphicsPso("GenIvgPbrPipeline",desc);
}

// The fixed-function state comes from the existing raster permutations. This
// stream only replaces the IA+VS stages; mesh and pixel bytecode must be DXIL.
template<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Kind, class T>
struct alignas(void*) IvgMeshSubobject { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type=Kind; T value; };

ID3D12PipelineState* CreateIvgMeshPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,D3D12_SHADER_BYTECODE mesh,D3D12_SHADER_BYTECODE amplify) {
	Microsoft::WRL::ComPtr<ID3D12Device2> device;
	auto* base=GetDirect3DDevice();
	if (!base||!mesh.BytecodeLength||FAILED(base->QueryInterface(IID_PPV_ARGS(&device)))) return nullptr;
	struct MeshPipelineStream {
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE,ID3D12RootSignature*> root;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS,D3D12_SHADER_BYTECODE> as;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS,D3D12_SHADER_BYTECODE> ms;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS,D3D12_SHADER_BYTECODE> ps;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND,D3D12_BLEND_DESC> blend;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK,UINT> mask;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER,D3D12_RASTERIZER_DESC> raster;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL,D3D12_DEPTH_STENCIL_DESC> depth;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY,D3D12_PRIMITIVE_TOPOLOGY_TYPE> topology;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS,D3D12_RT_FORMAT_ARRAY> colorFormats;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT,DXGI_FORMAT> depthFormat;
		IvgMeshSubobject<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC,DXGI_SAMPLE_DESC> sample;
	} stream{};
	stream.root.value=desc.pRootSignature;stream.as.value=amplify;stream.ms.value=mesh;stream.ps.value=desc.PS;
	stream.blend.value=desc.BlendState;stream.mask.value=desc.SampleMask;
	stream.raster.value=desc.RasterizerState;stream.depth.value=desc.DepthStencilState;
	stream.topology.value=desc.PrimitiveTopologyType;
	stream.colorFormats.value.NumRenderTargets=desc.NumRenderTargets;
	std::copy_n(desc.RTVFormats,desc.NumRenderTargets,stream.colorFormats.value.RTFormats);
	stream.depthFormat.value=desc.DSVFormat;stream.sample.value=desc.SampleDesc;
	const D3D12_PIPELINE_STATE_STREAM_DESC state{sizeof(stream),&stream};
	ID3D12PipelineState* pipeline=nullptr;
	const auto hr=device->CreatePipelineState(&state,IID_PPV_ARGS(&pipeline));
	if (FAILED(hr)) { std::printf("[IVG] mesh PSO failed hr=0x%08X rt=%u\n",static_cast<unsigned>(hr),desc.NumRenderTargets);return nullptr; }
	RegisterGpuResource(pipeline,GpuResourceCategory::PipelineState,GpuResourceOwnerKind::FeatureOwned,0,"IVG.MeshPSO");
	return pipeline;
}

// Any other mesh shader pipeline, from the same description as a vertex shader one.
ID3D12PipelineState* GenMeshPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,D3D12_SHADER_BYTECODE mesh) {
	return CreateIvgMeshPipeline(desc,mesh,{});
}
ID3D12PipelineState* GenIvgMeshPbrPipeline(ID3D12RootSignature* root,D3D12_SHADER_BYTECODE mesh,D3D12_SHADER_BYTECODE pixel,
	D3D12_SHADER_BYTECODE amplify,const StandardPsoDesc& pso) {
	GPUProgram program;
	program.mFragmentShader=pixel;
	auto desc=MakeStandardGraphicsPsoDesc(root,&program,{},pso.mTopologyType,pso.mEnableDepthTest,
		pso.mEnableDepthWrite,pso.mEnableAlphaBlend,pso.mColorRTFormat,pso.mDepthFormat,pso.mCullMode,
		pso.mFrontCounterClockwise,pso.mIndirectRTFormat);
	if (!pixel.pShaderBytecode && !pixel.BytecodeLength && pso.mColorRTFormat==DXGI_FORMAT_UNKNOWN &&
		pso.mIndirectRTFormat==DXGI_FORMAT_UNKNOWN) {
		// Same forward raster state and mesh code, but no pixel program or color targets.
		desc.NumRenderTargets=0;
		std::fill_n(desc.RTVFormats,_countof(desc.RTVFormats),DXGI_FORMAT_UNKNOWN);
	}
	return CreateIvgMeshPipeline(desc,mesh,amplify);
}
ID3D12PipelineState* GenPipelineStateObject(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, D3D12_PRIMITIVE_TOPOLOGY_TYPE inD3D12_PRIMITIVE_TOPOLOGY_TYPE, 
	bool inEnableDepthTest, bool inEnableDepthWrite, DXGI_FORMAT inColorRTFormat, D3D12_CULL_MODE inCullMode, bool inFrontCounterClockwise, bool inEnableAlphaBlend, DXGI_FORMAT inIndirectRTFormat, DXGI_FORMAT inDepthFormat) {
	return CreateStandardGraphicsPso("GenPipelineStateObject",
		inRootSignature,
		inGPUProgram,
		MakeInputLayoutDesc(kStaticMeshInputLayout, _countof(kStaticMeshInputLayout)),
		inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
		inEnableDepthTest,
		inEnableDepthWrite,
		inColorRTFormat,
		inCullMode,
		inFrontCounterClockwise,
		inEnableAlphaBlend, inIndirectRTFormat, inDepthFormat);
}
ID3D12PipelineState* GenPipelineStateObject2(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, D3D12_PRIMITIVE_TOPOLOGY_TYPE inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
	bool inEnableDepthTest, bool inEnableDepthWrite, DXGI_FORMAT inColorRTFormat, D3D12_CULL_MODE inCullMode, bool inFrontCounterClockwise, bool inEnableAlphaBlend, DXGI_FORMAT inIndirectRTFormat, DXGI_FORMAT inDepthFormat) {
	return CreateStandardGraphicsPso("GenPipelineStateObject2",
		inRootSignature,
		inGPUProgram,
		MakeInputLayoutDesc(kStaticMeshWithTangentInputLayout, _countof(kStaticMeshWithTangentInputLayout)),
		inD3D12_PRIMITIVE_TOPOLOGY_TYPE,
		inEnableDepthTest,
		inEnableDepthWrite,
		inColorRTFormat,
		inCullMode,
		inFrontCounterClockwise,
		inEnableAlphaBlend, inIndirectRTFormat, inDepthFormat);
}



ID3D12PipelineState* GenPipelineStateObject3(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram, D3D12_PRIMITIVE_TOPOLOGY_TYPE inType, bool inDepthTest, bool inDepthWrite,
	DXGI_FORMAT inRTFormat, D3D12_CULL_MODE inCull, bool inFrontCCW, bool inEnableAlphaBlend, DXGI_FORMAT inIndirectRTFormat, DXGI_FORMAT inDepthFormat) {
	return CreateStandardGraphicsPso("GenPipelineStateObject3",
		inRootSignature,
		inGPUProgram,
		MakeInputLayoutDesc(kSkinnedMeshInputLayout, _countof(kSkinnedMeshInputLayout)),
		inType,
		inDepthTest,
		inDepthWrite,
		inRTFormat,
		inCull,
		inFrontCCW,
		inEnableAlphaBlend, inIndirectRTFormat, inDepthFormat);
}

ID3D12PipelineState* GenComputePipelineStateObject(ID3D12RootSignature* inRootSignature, GPUProgram* inGPUProgram) {
	if (!inRootSignature || !inGPUProgram || !inGPUProgram->mComputeShader.pShaderBytecode || inGPUProgram->mComputeShader.BytecodeLength == 0) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = inRootSignature;
	desc.CS = inGPUProgram->mComputeShader;
	ID3D12PipelineState* pso = nullptr;
	const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso));
	if (FAILED(hr)) {
		printf("CreateComputePipelineState failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(pso,
		GpuResourceCategory::PipelineState,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"ComputePipelineState",
		0);
	return pso;
}
