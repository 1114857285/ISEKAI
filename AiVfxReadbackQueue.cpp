/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#include "AiVfxReadbackQueue.h"

#include <algorithm>
#include <limits>

namespace {
bool MulWillOverflowUint64(uint64_t lhs, uint64_t rhs) {
	return lhs != 0 && rhs > (std::numeric_limits<uint64_t>::max() / lhs);
}
}

bool AiVfxReadbackQueue::IsCaptureSizeAllowed(uint32_t width, uint32_t height) {
	return width > 0 && height > 0 && width <= kMaxCaptureWidth && height <= kMaxCaptureHeight;
}

uint32_t AiVfxReadbackQueue::AlignRowPitch(uint32_t width, uint32_t bytesPerPixel) {
	if (width == 0 || bytesPerPixel == 0) {
		return 0;
	}
	const uint64_t rawPitch = static_cast<uint64_t>(width) * static_cast<uint64_t>(bytesPerPixel);
	const uint64_t alignment = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
	const uint64_t alignedPitch = (rawPitch + alignment - 1) & ~(alignment - 1);
	if (alignedPitch > std::numeric_limits<uint32_t>::max()) {
		return 0;
	}
	return static_cast<uint32_t>(alignedPitch);
}

uint64_t AiVfxReadbackQueue::ComputeReadbackBufferSize(uint32_t rowPitchBytes, uint32_t height) {
	if (rowPitchBytes == 0 || height == 0) {
		return 0;
	}
	if (MulWillOverflowUint64(rowPitchBytes, height)) {
		return 0;
	}
	return static_cast<uint64_t>(rowPitchBytes) * static_cast<uint64_t>(height);
}

D3D12_HEAP_PROPERTIES AiVfxReadbackQueue::MakeReadbackHeapProperties() {
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = D3D12_HEAP_TYPE_READBACK;
	heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	heap.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;
	return heap;
}

D3D12_RESOURCE_DESC AiVfxReadbackQueue::MakeReadbackBufferDesc(uint64_t byteSize) {
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Alignment = 0;
	desc.Width = byteSize;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;
	return desc;
}

void AiVfxReadbackQueue::ResetTracking() {
	mEntries.clear();
}

bool AiVfxReadbackQueue::EnqueuePending(const AiVfxReadbackRequest& request,
	ID3D12Resource* readbackResource,
	uint64_t fenceValue,
	uint64_t byteSize,
	bool queueOwnsResource) {
	if (request.requestId == 0 || !readbackResource || fenceValue == 0) {
		return false;
	}
	if (!IsCaptureSizeAllowed(request.width, request.height)) {
		return false;
	}
	const uint32_t effectivePitch = request.rowPitchBytes != 0
		? request.rowPitchBytes
		: AlignRowPitch(request.width, request.bytesPerPixel);
	const uint64_t requiredSize = ComputeReadbackBufferSize(effectivePitch, request.height);
	if (requiredSize == 0 || byteSize < requiredSize || Find(request.requestId)) {
		return false;
	}

	AiVfxReadbackEntry entry;
	entry.request = request;
	entry.request.rowPitchBytes = effectivePitch;
	entry.ticket.requestId = request.requestId;
	entry.ticket.fenceValue = fenceValue;
	entry.ticket.byteSize = byteSize;
	entry.ticket.status = AiVfxReadbackStatus::PendingGpu;
	entry.readbackResource = readbackResource;
	entry.queueOwnsResource = queueOwnsResource;
	mEntries.push_back(entry);
	return true;
}

size_t AiVfxReadbackQueue::RetireCompleted(uint64_t completedFenceValue) {
	size_t retired = 0;
	for (AiVfxReadbackEntry& entry : mEntries) {
		if (entry.ticket.status == AiVfxReadbackStatus::PendingGpu &&
			entry.ticket.fenceValue <= completedFenceValue) {
			entry.ticket.status = AiVfxReadbackStatus::ReadyForCpu;
			++retired;
		}
	}
	return retired;
}

bool AiVfxReadbackQueue::MarkConsumed(uint64_t requestId) {
	AiVfxReadbackEntry* entry = FindMutable(requestId);
	if (!entry || entry->ticket.status != AiVfxReadbackStatus::ReadyForCpu) {
		return false;
	}
	entry->ticket.status = AiVfxReadbackStatus::Consumed;
	return true;
}

bool AiVfxReadbackQueue::MarkFailed(uint64_t requestId, const char* failureCode) {
	AiVfxReadbackEntry* entry = FindMutable(requestId);
	if (!entry || entry->ticket.status == AiVfxReadbackStatus::Consumed) {
		return false;
	}
	entry->ticket.status = AiVfxReadbackStatus::Failed;
	entry->failureCode = failureCode ? failureCode : "ai_vfx_readback_failed";
	return true;
}

const AiVfxReadbackEntry* AiVfxReadbackQueue::Find(uint64_t requestId) const {
	const auto it = std::find_if(mEntries.begin(), mEntries.end(), [requestId](const AiVfxReadbackEntry& entry) {
		return entry.ticket.requestId == requestId;
	});
	return it != mEntries.end() ? &(*it) : nullptr;
}

AiVfxReadbackQueueStats AiVfxReadbackQueue::GetStats() const {
	AiVfxReadbackQueueStats stats;
	stats.totalEntries = mEntries.size();
	for (const AiVfxReadbackEntry& entry : mEntries) {
		stats.highestFenceValue = std::max(stats.highestFenceValue, entry.ticket.fenceValue);
		switch (entry.ticket.status) {
		case AiVfxReadbackStatus::PendingGpu:
			++stats.pendingGpu;
			break;
		case AiVfxReadbackStatus::ReadyForCpu:
			++stats.readyForCpu;
			break;
		case AiVfxReadbackStatus::Consumed:
			++stats.consumed;
			break;
		case AiVfxReadbackStatus::Failed:
			++stats.failed;
			break;
		case AiVfxReadbackStatus::Invalid:
		default:
			break;
		}
	}
	return stats;
}

AiVfxReadbackEntry* AiVfxReadbackQueue::FindMutable(uint64_t requestId) {
	auto it = std::find_if(mEntries.begin(), mEntries.end(), [requestId](const AiVfxReadbackEntry& entry) {
		return entry.ticket.requestId == requestId;
	});
	return it != mEntries.end() ? &(*it) : nullptr;
}
