/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <cstdint>
#include <cstddef>

struct FrameResourcesStats {
	size_t slots = 0;
	unsigned int activeFrameIndex = 0;
	unsigned long long totalBegins = 0;
	unsigned long long activeBeginCompletedFence = 0;
	unsigned long long activeEndSignalFence = 0;
};

class FrameResources {
public:
	static void Initialize(unsigned int frameCount);
	static void BeginFrame(unsigned int frameIndex, unsigned long long completedFenceValue);
	static void EndFrame(unsigned int frameIndex, unsigned long long signalFenceValue);
	static void LogSummary(const char* context, bool forceLog = false);
	static FrameResourcesStats GetStats();
	static void Shutdown();
};
