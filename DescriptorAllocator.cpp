/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "DescriptorAllocator.h"

#include "Direct3D12.h"
#include "RuntimeEnvironment.h"

#include <cstdio>
#include <vector>

namespace {
	UINT64 gDescriptorAllocatorAllocationCount = 0;
	UINT64 gDescriptorAllocatorReleaseCount = 0;
	UINT64 gDescriptorAllocatorDescriptorCount = 0;

	struct TransientDescriptorHeap {
		ID3D12DescriptorHeap* heap = nullptr;
		UINT capacity = 0;
		bool allocated = false;
	};
	std::vector<std::vector<TransientDescriptorHeap>> gTransientDescriptorSlots;

	bool ShouldLogDescriptorAllocator(bool forceLog) {
		return forceLog || GetEnvironmentFlag(L"DX12_GPU_LIFETIME_LOG", false);
	}

	DescriptorAllocation AllocateDescriptorHeap(UINT descriptorCount,
		D3D12_DESCRIPTOR_HEAP_TYPE type,
		D3D12_DESCRIPTOR_HEAP_FLAGS flags,
		GpuResourceOwnerKind owner,
		const char* tag,
		const wchar_t* debugName) {
		DescriptorAllocation allocation = {};
		if (descriptorCount == 0 || IsDirect3DDeviceRemoved()) {
			return allocation;
		}

		D3D12_DESCRIPTOR_HEAP_DESC desc = {};
		desc.NumDescriptors = descriptorCount;
		desc.Type = type;
		desc.Flags = flags;
		ID3D12DescriptorHeap* heap = nullptr;
		HRESULT hr = GetDirect3DDevice()->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap));
		if (FAILED(hr) || !heap) {
			return allocation;
		}

		GpuDescriptorHeapDesc gpuDesc = {};
		gpuDesc.type = type;
		gpuDesc.descriptorCount = descriptorCount;
		gpuDesc.flags = flags;
		gpuDesc.owner = owner;
		gpuDesc.tag = tag ? tag : "DescriptorAllocator";
		gpuDesc.debugName = debugName ? debugName : L"Descriptor Allocation";

		allocation.heap = heap;
		allocation.heapHandle = RegisterDescriptorHeap(heap, gpuDesc);
		allocation.type = type;
		allocation.flags = flags;
		allocation.baseIndex = 0;
		allocation.descriptorCount = descriptorCount;
		allocation.descriptorSize = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(type);
		allocation.owner = owner;
		allocation.tag = gpuDesc.tag;

		++gDescriptorAllocatorAllocationCount;
		gDescriptorAllocatorDescriptorCount += descriptorCount;
		return allocation;
	}
}

void DescriptorAllocator::BeginTransientRecording(unsigned int slot) {
	if (gTransientDescriptorSlots.size() <= slot) {
		gTransientDescriptorSlots.resize(GetD3D12CommandSlotCount());
	}
	for (auto& entry : gTransientDescriptorSlots[slot]) {
		entry.allocated = false;
	}
}

ID3D12DescriptorHeap* DescriptorAllocator::AllocateTransientShaderHeap(UINT descriptorCount) {
	const int slot = GetD3D12RecordingCommandSlot();
	if (slot < 0 || static_cast<size_t>(slot) >= gTransientDescriptorSlots.size() ||
		descriptorCount == 0 || !GetDirect3DDevice() || IsDirect3DDeviceRemoved()) {
		return nullptr;
	}
	auto& heaps = gTransientDescriptorSlots[slot];
	for (auto& entry : heaps) {
		if (!entry.allocated && entry.capacity == descriptorCount) {
			entry.allocated = true;
			return entry.heap;
		}
	}
	const auto allocation = AllocateShaderVisible(descriptorCount, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::Temporary, "DescriptorAllocator.TransientTable", L"Frame Transient Descriptor Table");
	if (allocation.IsValid()) {
		heaps.push_back({ allocation.heap, descriptorCount, true });
	}
	return allocation.heap;
}

void DescriptorAllocator::ReleaseTransientHeaps() {
	for (auto& heaps : gTransientDescriptorSlots) {
		for (auto& entry : heaps) {
			UnregisterGpuResource(entry.heap);
			entry.heap->Release();
			++gDescriptorAllocatorReleaseCount;
		}
	}
	gTransientDescriptorSlots.clear();
}

DescriptorAllocation DescriptorAllocator::AllocateCpu(UINT descriptorCount,
	D3D12_DESCRIPTOR_HEAP_TYPE type,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	return AllocateDescriptorHeap(descriptorCount,
		type,
		D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
		owner,
		tag ? tag : "DescriptorAllocator.Cpu",
		debugName ? debugName : L"CPU Descriptor Allocation");
}

DescriptorAllocation DescriptorAllocator::AllocateShaderVisible(UINT descriptorCount,
	D3D12_DESCRIPTOR_HEAP_TYPE type,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	D3D12_DESCRIPTOR_HEAP_FLAGS flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	if (type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER) {
		flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	}
	return AllocateDescriptorHeap(descriptorCount,
		type,
		flags,
		owner,
		tag ? tag : "DescriptorAllocator.ShaderVisible",
		debugName ? debugName : L"Shader Visible Descriptor Allocation");
}

void DescriptorAllocator::Release(DescriptorAllocation& allocation, const char* reason) {
	if (!allocation.heap) {
		allocation = {};
		return;
	}
	ReleaseD3D12ObjectAfterGpuIdle(allocation.heap, reason ? reason : "DescriptorAllocator.Release");
	allocation.heap = nullptr;
	allocation.heapHandle = {};
	allocation.descriptorCount = 0;
	allocation.descriptorSize = 0;
	++gDescriptorAllocatorReleaseCount;
}

void DescriptorAllocator::EndFrameRetire(UINT frameIndex, UINT64 completedFenceValue) {
	if (!ShouldLogDescriptorAllocator(false)) {
		return;
	}
	printf("[D3D12][DescriptorAllocator] frameRetire frame=%u completed=%llu allocations=%llu releases=%llu descriptors=%llu\n",
		frameIndex,
		static_cast<unsigned long long>(completedFenceValue),
		static_cast<unsigned long long>(gDescriptorAllocatorAllocationCount),
		static_cast<unsigned long long>(gDescriptorAllocatorReleaseCount),
		static_cast<unsigned long long>(gDescriptorAllocatorDescriptorCount));
}

void DescriptorAllocator::LogSummary(const char* context, bool forceLog) {
	if (!ShouldLogDescriptorAllocator(forceLog)) {
		return;
	}
	printf("[D3D12][DescriptorAllocator] summary context=%s allocations=%llu releases=%llu descriptors=%llu\n",
		context ? context : "<null>",
		static_cast<unsigned long long>(gDescriptorAllocatorAllocationCount),
		static_cast<unsigned long long>(gDescriptorAllocatorReleaseCount),
		static_cast<unsigned long long>(gDescriptorAllocatorDescriptorCount));
}

DescriptorAllocatorStats DescriptorAllocator::GetStats() {
	DescriptorAllocatorStats stats = {};
	stats.allocations = gDescriptorAllocatorAllocationCount;
	stats.releases = gDescriptorAllocatorReleaseCount;
	stats.descriptors = gDescriptorAllocatorDescriptorCount;
	return stats;
}
