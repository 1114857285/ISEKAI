/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "GpuResourceManager.h"

#include <d3d12.h>
#include <string>

struct DescriptorAllocation {
	ID3D12DescriptorHeap* heap = nullptr;
	GpuResourceHandle heapHandle = {};
	D3D12_DESCRIPTOR_HEAP_TYPE type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	D3D12_DESCRIPTOR_HEAP_FLAGS flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	UINT baseIndex = 0;
	UINT descriptorCount = 0;
	UINT descriptorSize = 0;
	UINT frameIndex = 0;
	UINT64 retireFenceValue = 0;
	GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned;
	std::string tag;

	bool IsValid() const {
		return heap != nullptr && descriptorCount > 0;
	}

	bool IsShaderVisible() const {
		return (flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) != 0;
	}

	D3D12_CPU_DESCRIPTOR_HANDLE CpuHandle(UINT offset = 0) const {
		D3D12_CPU_DESCRIPTOR_HANDLE handle = {};
		if (heap) {
			handle = heap->GetCPUDescriptorHandleForHeapStart();
			handle.ptr += static_cast<SIZE_T>(baseIndex + offset) * descriptorSize;
		}
		return handle;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE GpuHandle(UINT offset = 0) const {
		D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
		if (heap && IsShaderVisible()) {
			handle = heap->GetGPUDescriptorHandleForHeapStart();
			handle.ptr += static_cast<UINT64>(baseIndex + offset) * descriptorSize;
		}
		return handle;
	}
};

struct DescriptorAllocatorStats {
	unsigned long long allocations = 0;
	unsigned long long releases = 0;
	unsigned long long descriptors = 0;
};

class DescriptorAllocator {
public:
	// Borrowed heap, exclusive to this allocation until the command slot retires.
	static ID3D12DescriptorHeap* AllocateTransientShaderHeap(UINT descriptorCount);
	static void BeginTransientRecording(unsigned int slot);
	static void ReleaseTransientHeaps();

	static DescriptorAllocation AllocateCpu(UINT descriptorCount,
		D3D12_DESCRIPTOR_HEAP_TYPE type,
		GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned,
		const char* tag = "DescriptorAllocator.Cpu",
		const wchar_t* debugName = L"CPU Descriptor Allocation");

	static DescriptorAllocation AllocateShaderVisible(UINT descriptorCount,
		D3D12_DESCRIPTOR_HEAP_TYPE type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind owner = GpuResourceOwnerKind::FeatureOwned,
		const char* tag = "DescriptorAllocator.ShaderVisible",
		const wchar_t* debugName = L"Shader Visible Descriptor Allocation");

	static void Release(DescriptorAllocation& allocation, const char* reason = "DescriptorAllocator.Release");
	static void EndFrameRetire(UINT frameIndex, UINT64 completedFenceValue);
	static void LogSummary(const char* context, bool forceLog = false);
	static DescriptorAllocatorStats GetStats();
};
