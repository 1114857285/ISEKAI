/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <windows.h>
#include <d3d12.h>
#include <cstddef>
#include <string>
#include <vector>

enum class GpuResourceCategory {
	Unknown,
	Buffer,
	UploadBuffer,
	Texture,
	RenderTarget,
	DepthStencil,
	ConstantBuffer,
	DescriptorHeap,
	PipelineState,
	SwapChainBuffer,
	GlobalObject
};

enum class GpuResourceOwnerKind {
	Unknown,
	Borrowed,
	SceneOwned,
	FeatureOwned,
	Temporary,
	Global
};

struct GpuResourceHandle {
	UINT64 id = 0;
	IUnknown* object = nullptr;

	bool IsValid() const {
		return id != 0 && object != nullptr;
	}
};

struct GpuResourceRecord {
	GpuResourceHandle handle = {};
	GpuResourceCategory category = GpuResourceCategory::Unknown;
	GpuResourceOwnerKind owner = GpuResourceOwnerKind::Unknown;
	UINT64 byteSize = 0;
	std::string tag;
	std::wstring debugName;
	bool retiring = false;
	UINT64 retireFenceValue = 0;
	std::string retireTag;
	bool hasDescriptorHeapDesc = false;
	D3D12_DESCRIPTOR_HEAP_TYPE descriptorHeapType = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	UINT descriptorCount = 0;
	D3D12_DESCRIPTOR_HEAP_FLAGS descriptorFlags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
};

struct GpuDescriptorHeapDesc {
	D3D12_DESCRIPTOR_HEAP_TYPE type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	UINT descriptorCount = 0;
	D3D12_DESCRIPTOR_HEAP_FLAGS flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned;
	const char* tag = nullptr;
	const wchar_t* debugName = nullptr;
};

GpuResourceHandle RegisterGpuResource(IUnknown* object,
	GpuResourceCategory category,
	GpuResourceOwnerKind owner,
	UINT64 byteSize = 0,
	const char* tag = nullptr,
	const wchar_t* debugName = nullptr);
GpuResourceHandle RegisterDescriptorHeap(ID3D12DescriptorHeap* heap, const GpuDescriptorHeapDesc& desc);
void UnregisterGpuResource(IUnknown* object);
GpuResourceHandle FindGpuResourceHandle(IUnknown* object);
bool TryGetGpuResourceRecord(GpuResourceHandle handle, GpuResourceRecord& outRecord);
bool TryGetGpuResourceRecord(IUnknown* object, GpuResourceRecord& outRecord);
std::vector<GpuResourceRecord> SnapshotGpuResourceRegistry();
void RetireGpuObjectAfterFence(IUnknown* object, UINT64 fenceValue, const char* tag = nullptr);
void FlushRetiredGpuObjects(UINT64 completedFenceValue, bool forceRelease = false);
size_t GetRetiredGpuObjectCount();
void LogGpuResourceManagerSummary(const char* context, UINT64 completedFenceValue, UINT64 currentFenceValue);
void LogGpuResourceManagerDetails(const char* context, size_t maxRows = 16, bool forceLog = false);
void LogGpuResourceManagerOwnershipAudit(const char* context, bool forceLog = false);
void LogGpuDescriptorHeapAudit(const char* context, bool forceLog = false);
void LogGpuConstantBufferAudit(const char* context, bool forceLog = false);
