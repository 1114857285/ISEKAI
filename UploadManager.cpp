/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "UploadManager.h"

#include "Direct3D12.h"
#include "GpuResourceManager.h"
#include "RuntimeEnvironment.h"

#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {
	UINT64 gUploadManagerRetiredCount = 0;
	UINT64 gUploadManagerUploadedBytes = 0;

	struct UploadPage {
		ID3D12Resource* resource = nullptr;
		std::byte* mapped = nullptr;
		UINT64 capacity = 0;
		UINT64 used = 0;
	};

	constexpr UINT64 kUploadPageBytes = 256 * 1024;
	std::vector<std::vector<UploadPage>> gTransientUploadSlots;

	UploadPage CreateUploadPage(UINT64 capacity) {
		const D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = capacity;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource* resource = nullptr;
		if (FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
			&desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource)))) {
			return {};
		}
		void* mapped = nullptr;
		const D3D12_RANGE noReads = { 0, 0 };
		if (FAILED(resource->Map(0, &noReads, &mapped)) || !mapped) {
			resource->Release();
			return {};
		}
		RegisterGpuResource(resource, GpuResourceCategory::UploadBuffer, GpuResourceOwnerKind::Temporary,
			capacity, "UploadManager.TransientPage", L"Frame Transient Upload Page");
		return { resource, static_cast<std::byte*>(mapped), capacity, 0 };
	}

	bool ShouldLogUploadManager(bool forceLog) {
		return forceLog || GetEnvironmentFlag(L"DX12_GPU_LIFETIME_LOG", false);
	}
}

void UploadManager::BeginTransientRecording(unsigned int slot) {
	if (gTransientUploadSlots.size() <= slot) {
		gTransientUploadSlots.resize(GetD3D12CommandSlotCount());
	}
	for (auto& page : gTransientUploadSlots[slot]) {
		page.used = 0;
	}
}

FrameUploadAllocation UploadManager::AllocateTransient(UINT64 byteSize, UINT64 alignment) {
	const int slot = GetD3D12RecordingCommandSlot();
	if (slot < 0 || static_cast<size_t>(slot) >= gTransientUploadSlots.size() ||
		byteSize == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0 ||
		alignment > D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT ||
		byteSize > (std::numeric_limits<size_t>::max)() - kUploadPageBytes ||
		!GetDirect3DDevice() || IsDirect3DDeviceRemoved()) {
		return {};
	}

	auto& pages = gTransientUploadSlots[slot];
	for (auto& page : pages) {
		const UINT64 offset = (page.used + alignment - 1) & ~(alignment - 1);
		if (offset <= page.capacity && byteSize <= page.capacity - offset) {
			page.used = offset + byteSize;
			return { page.resource, offset, page.mapped + offset, page.resource->GetGPUVirtualAddress() + offset };
		}
	}
	const UINT64 requested = (byteSize + kUploadPageBytes - 1) & ~(kUploadPageBytes - 1);
	auto page = CreateUploadPage(requested);
	if (!page.resource) {
		return {};
	}
	page.used = byteSize;
	pages.push_back(page);
	return { page.resource, 0, page.mapped, page.resource->GetGPUVirtualAddress() };
}

D3D12_GPU_VIRTUAL_ADDRESS UploadManager::UploadTransientConstants(const void* data, UINT64 byteSize) {
	if (!data) {
		return 0;
	}
	const auto allocation = AllocateTransient(byteSize, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
	if (!allocation) {
		return 0;
	}
	memcpy(allocation.cpuAddress, data, static_cast<size_t>(byteSize));
	return allocation.gpuAddress;
}

void UploadManager::ReleaseTransientUploads() {
	for (auto& pages : gTransientUploadSlots) {
		for (auto& page : pages) {
			page.resource->Unmap(0, nullptr);
			UnregisterGpuResource(page.resource);
			page.resource->Release();
		}
	}
	gTransientUploadSlots.clear();
}

ID3D12Resource* UploadManager::UploadBuffer(ID3D12GraphicsCommandList* commandList,
	const void* data,
	UINT64 byteSize,
	D3D12_RESOURCE_STATES finalResourceState,
	const char* tag) {
	if (!commandList || !data || byteSize == 0 || IsDirect3DDeviceRemoved()) {
		return nullptr;
	}

	ID3D12Resource* bufferObject = nullptr;
	D3D12_HEAP_PROPERTIES defaultHeap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	D3D12_RESOURCE_DESC bufferDesc = {};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = byteSize;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(&defaultHeap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&bufferObject));
	if (FAILED(hr) || !bufferObject) {
		return nullptr;
	}

	ID3D12Resource* uploadObject = nullptr;
	D3D12_HEAP_PROPERTIES uploadHeap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	hr = GetDirect3DDevice()->CreateCommittedResource(&uploadHeap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&uploadObject));
	if (FAILED(hr) || !uploadObject) {
		// Pre-submit failure path: upload resource was never referenced by GPU.
		if (bufferObject) {
			bufferObject->Release();
		}
		return nullptr;
	}

	void* mappedData = nullptr;
	if (SUCCEEDED(uploadObject->Map(0, nullptr, &mappedData)) && mappedData) {
		memcpy(mappedData, data, static_cast<size_t>(byteSize));
		uploadObject->Unmap(0, nullptr);
	}
	commandList->CopyBufferRegion(bufferObject, 0, uploadObject, 0, byteSize);
	D3D12_RESOURCE_BARRIER barrier = InitResourceBarrier(bufferObject,
		D3D12_RESOURCE_STATE_COPY_DEST,
		finalResourceState);
	commandList->ResourceBarrier(1, &barrier);

	RegisterGpuResource(bufferObject,
		GpuResourceCategory::Buffer,
		GpuResourceOwnerKind::FeatureOwned,
		byteSize,
		tag ? tag : "UploadManager.UploadBuffer",
		L"UploadManager Default Buffer");
	RegisterGpuResource(uploadObject,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		byteSize,
		"UploadManager.UploadTempBuffer",
		L"UploadManager Temp Buffer");
	RetireUploadResource(uploadObject, byteSize, "UploadManager.UploadTempBuffer");
	gUploadManagerUploadedBytes += byteSize;
	return bufferObject;
}

void UploadManager::RetireUploadResource(ID3D12Resource* uploadResource, UINT64 byteSize, const char* tag) {
	if (!uploadResource) {
		return;
	}
	GpuResourceHandle handle = FindGpuResourceHandle(uploadResource);
	if (!handle.IsValid()) {
		RegisterGpuResource(uploadResource,
			GpuResourceCategory::UploadBuffer,
			GpuResourceOwnerKind::Temporary,
			byteSize,
			tag ? tag : "UploadManager.UploadTemp",
			L"UploadManager Temp Upload Resource");
	}
	ReleaseD3D12ObjectAfterGpuIdle(uploadResource, tag ? tag : "UploadManager.UploadTemp");
	++gUploadManagerRetiredCount;
}

void UploadManager::EndFrameRetire(UINT64 completedFenceValue, UINT64 currentFenceValue) {
	if (!ShouldLogUploadManager(false)) {
		return;
	}
	printf("[D3D12][UploadManager] frameRetire completed=%llu current=%llu retiredUploads=%llu uploadedMB=%.3f\n",
		static_cast<unsigned long long>(completedFenceValue),
		static_cast<unsigned long long>(currentFenceValue),
		static_cast<unsigned long long>(gUploadManagerRetiredCount),
		static_cast<double>(gUploadManagerUploadedBytes) / (1024.0 * 1024.0));
}

void UploadManager::LogSummary(const char* context, bool forceLog) {
	if (!ShouldLogUploadManager(forceLog)) {
		return;
	}
	printf("[D3D12][UploadManager] summary context=%s retiredUploads=%llu uploadedMB=%.3f\n",
		context ? context : "<null>",
		static_cast<unsigned long long>(gUploadManagerRetiredCount),
		static_cast<double>(gUploadManagerUploadedBytes) / (1024.0 * 1024.0));
}

size_t UploadManager::GetRetiredUploadCount() {
	return static_cast<size_t>(gUploadManagerRetiredCount);
}

unsigned long long UploadManager::GetUploadedByteCount() {
	return static_cast<unsigned long long>(gUploadManagerUploadedBytes);
}
