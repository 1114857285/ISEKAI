/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <d3d12.h>
#include <string>
#include <vector>

enum class AiVfxReadbackStatus {
	Invalid,
	PendingGpu,
	ReadyForCpu,
	Consumed,
	Failed
};

// JP: readback request はサイズ・format・row pitch を固定化します。AI 用 feature
//     extraction では full-res 同期 readback を避け、低解像度/ROI のみに制限します。
// EN: Readback requests freeze size, format, and row pitch. AI feature extraction
//     avoids full-resolution synchronous readback and stays bounded.
struct AiVfxReadbackRequest {
	uint64_t requestId = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitchBytes = 0;
	uint32_t bytesPerPixel = 4;
	DXGI_FORMAT sourceFormat = DXGI_FORMAT_UNKNOWN;
	std::wstring debugName;
};

// JP: fence value と byte size を ticket として残し、CPU Map が GPU 完了前に
//     走らないことを確認します。
// EN: The ticket records fence value and byte size so CPU Map can be checked
//     against completed GPU work.
struct AiVfxReadbackTicket {
	uint64_t requestId = 0;
	uint64_t fenceValue = 0;
	uint64_t byteSize = 0;
	AiVfxReadbackStatus status = AiVfxReadbackStatus::Invalid;
};

struct AiVfxReadbackEntry {
	AiVfxReadbackRequest request;
	AiVfxReadbackTicket ticket;
	ID3D12Resource* readbackResource = nullptr;
	bool queueOwnsResource = false;
	std::string failureCode;
};

struct AiVfxReadbackQueueStats {
	size_t totalEntries = 0;
	size_t pendingGpu = 0;
	size_t readyForCpu = 0;
	size_t consumed = 0;
	size_t failed = 0;
	uint64_t highestFenceValue = 0;
};

class AiVfxReadbackQueue {
public:
	static constexpr uint32_t kMaxCaptureWidth = 960;
	static constexpr uint32_t kMaxCaptureHeight = 540;
	static constexpr uint32_t kDefaultBytesPerPixel = 4;

	static bool IsCaptureSizeAllowed(uint32_t width, uint32_t height);
	static uint32_t AlignRowPitch(uint32_t width, uint32_t bytesPerPixel = kDefaultBytesPerPixel);
	static uint64_t ComputeReadbackBufferSize(uint32_t rowPitchBytes, uint32_t height);
	static D3D12_HEAP_PROPERTIES MakeReadbackHeapProperties();
	static D3D12_RESOURCE_DESC MakeReadbackBufferDesc(uint64_t byteSize);

	void ResetTracking();
	bool EnqueuePending(const AiVfxReadbackRequest& request,
		ID3D12Resource* readbackResource,
		uint64_t fenceValue,
		uint64_t byteSize,
		bool queueOwnsResource);
	size_t RetireCompleted(uint64_t completedFenceValue);
	bool MarkConsumed(uint64_t requestId);
	bool MarkFailed(uint64_t requestId, const char* failureCode);
	const AiVfxReadbackEntry* Find(uint64_t requestId) const;
	AiVfxReadbackQueueStats GetStats() const;

private:
	AiVfxReadbackEntry* FindMutable(uint64_t requestId);
	std::vector<AiVfxReadbackEntry> mEntries;
};
