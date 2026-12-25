/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <d3d12.h>
#include <cstddef>

struct FrameUploadAllocation {
	ID3D12Resource* resource = nullptr;
	UINT64 offset = 0;
	std::byte* cpuAddress = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS gpuAddress = 0;

	explicit operator bool() const { return resource != nullptr; }
};

class UploadManager {
public:
	// A slice is writable once and remains valid until its recording slot retires.
	static FrameUploadAllocation AllocateTransient(UINT64 byteSize, UINT64 alignment);
	static D3D12_GPU_VIRTUAL_ADDRESS UploadTransientConstants(const void* data, UINT64 byteSize);
	// The command allocator owner calls these after the slot fence or at device shutdown.
	static void BeginTransientRecording(unsigned int slot);
	static void ReleaseTransientUploads();

	static ID3D12Resource* UploadBuffer(ID3D12GraphicsCommandList* commandList,
		const void* data,
		UINT64 byteSize,
		D3D12_RESOURCE_STATES finalResourceState,
		const char* tag = "UploadManager.UploadBuffer");

	static void RetireUploadResource(ID3D12Resource* uploadResource,
		UINT64 byteSize,
		const char* tag = "UploadManager.UploadTemp");

	static void EndFrameRetire(UINT64 completedFenceValue = 0, UINT64 currentFenceValue = 0);
	static void LogSummary(const char* context, bool forceLog = false);
	static size_t GetRetiredUploadCount();
	static unsigned long long GetUploadedByteCount();
};
