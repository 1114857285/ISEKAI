/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "FrameResources.h"

#include "DescriptorAllocator.h"
#include "RuntimeEnvironment.h"
#include "UploadManager.h"

#include <cstdio>
#include <vector>

namespace {
	struct FrameResourceSlot {
		UINT frameIndex = 0;
		UINT64 beginCompletedFence = 0;
		UINT64 endSignalFence = 0;
		UINT64 beginCount = 0;
	};

	std::vector<FrameResourceSlot> gFrameResourceSlots;
	UINT gActiveFrameResourceIndex = 0;

	bool ShouldLogFrameResources(bool forceLog) {
		return forceLog || GetEnvironmentFlag(L"DX12_GPU_LIFETIME_LOG", false);
	}
}

void FrameResources::Initialize(unsigned int frameCount) {
	gFrameResourceSlots.clear();
	gFrameResourceSlots.resize(frameCount > 0 ? frameCount : 1);
	for (UINT i = 0; i < gFrameResourceSlots.size(); ++i) {
		gFrameResourceSlots[i].frameIndex = i;
	}
	gActiveFrameResourceIndex = 0;
}

void FrameResources::BeginFrame(unsigned int frameIndex, unsigned long long completedFenceValue) {
	if (gFrameResourceSlots.empty()) {
		Initialize(1);
	}
	gActiveFrameResourceIndex = frameIndex % static_cast<UINT>(gFrameResourceSlots.size());
	FrameResourceSlot& slot = gFrameResourceSlots[gActiveFrameResourceIndex];
	slot.frameIndex = frameIndex;
	slot.beginCompletedFence = completedFenceValue;
	++slot.beginCount;
	DescriptorAllocator::EndFrameRetire(frameIndex, completedFenceValue);
	UploadManager::EndFrameRetire(completedFenceValue, slot.endSignalFence);
}

void FrameResources::EndFrame(unsigned int frameIndex, unsigned long long signalFenceValue) {
	if (frameIndex >= gFrameResourceSlots.size()) {
		return;
	}
	gFrameResourceSlots[frameIndex].endSignalFence = signalFenceValue;
}

void FrameResources::LogSummary(const char* context, bool forceLog) {
	if (!ShouldLogFrameResources(forceLog)) {
		return;
	}
	UINT64 totalBegins = 0;
	for (const FrameResourceSlot& slot : gFrameResourceSlots) {
		totalBegins += slot.beginCount;
	}
	printf("[D3D12][FrameResources] summary context=%s slots=%zu active=%u totalBegins=%llu\n",
		context ? context : "<null>",
		gFrameResourceSlots.size(),
		gActiveFrameResourceIndex,
		static_cast<unsigned long long>(totalBegins));
}

FrameResourcesStats FrameResources::GetStats() {
	FrameResourcesStats stats = {};
	stats.slots = gFrameResourceSlots.size();
	stats.activeFrameIndex = gActiveFrameResourceIndex;
	for (const FrameResourceSlot& slot : gFrameResourceSlots) {
		stats.totalBegins += slot.beginCount;
	}
	if (!gFrameResourceSlots.empty() && gActiveFrameResourceIndex < gFrameResourceSlots.size()) {
		const FrameResourceSlot& active = gFrameResourceSlots[gActiveFrameResourceIndex];
		stats.activeBeginCompletedFence = active.beginCompletedFence;
		stats.activeEndSignalFence = active.endSignalFence;
	}
	return stats;
}

void FrameResources::Shutdown() {
	LogSummary("FrameResources.Shutdown", false);
	gFrameResourceSlots.clear();
	gActiveFrameResourceIndex = 0;
}
