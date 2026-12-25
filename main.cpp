/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include"utils.h"
#include "DebugRuntimeSettings.h"
#include "DebugUiSystem.h"
#include "DescriptorAllocator.h"
#include "Direct3D12.h"
#include "FrameResources.h"
#if defined(_M_X64) && defined(NDEBUG)
#include "GY31/Opening.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#endif
#include "RuntimeEnvironment.h"
#include "Scene.h"
#include "CrownGame.h"
#include "UploadManager.h"
#ifdef ISEKAI_GY31_ARENA
#include "GY31/TrialCover.h"
#endif
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <vector>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
#pragma comment(lib,"winmm.lib")

LPCTSTR sWindowClassName = L"Direct3D12RenderWindow";
LPCTSTR sWindowTitle = L"Direct3D 12 Render Window";

struct FramePerfStats {
	LARGE_INTEGER frequency = {};
	LARGE_INTEGER lastFrameEnd = {};
	LARGE_INTEGER intervalStart = {};
	double intervalSeconds = 0.0;
	double intervalFrameMsSum = 0.0;
	double intervalWaitMsSum = 0.0;
	double intervalRenderMsSum = 0.0;
	double intervalPresentMsSum = 0.0;
	double intervalFrameCapMsSum = 0.0;
	double intervalMinFrameMs = 1000000.0;
	double intervalMaxFrameMs = 0.0;
	double lastFrameMs = 0.0;
	double lastWaitMs = 0.0;
	double lastRenderMs = 0.0;
	double lastPresentMs = 0.0;
	double lastFrameCapMs = 0.0;
	uint32_t intervalFrames = 0;
	uint64_t totalFrames = 0;
	bool initialized = false;

	void Init() {
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&lastFrameEnd);
		intervalStart = lastFrameEnd;
		initialized = frequency.QuadPart != 0;
	}

	double SecondsBetween(const LARGE_INTEGER& begin, const LARGE_INTEGER& end) const {
		if (!initialized) {
			return 0.0;
		}
		return static_cast<double>(end.QuadPart - begin.QuadPart) / static_cast<double>(frequency.QuadPart);
	}

	double MillisecondsBetween(const LARGE_INTEGER& begin, const LARGE_INTEGER& end) const {
		return SecondsBetween(begin, end) * 1000.0;
	}

	void BeginFrame(LARGE_INTEGER& outFrameStart) {
		QueryPerformanceCounter(&outFrameStart);
	}

	bool EndFrame(HWND hwnd, bool updateTitle, bool logSummary, bool logEveryFrame, bool logBreakdown, double logIntervalSeconds, const LARGE_INTEGER& frameEnd, double waitMs, double renderMs, double presentMs, double frameCapMs) {
		lastWaitMs = waitMs;
		lastRenderMs = renderMs;
		lastPresentMs = presentMs;
		lastFrameCapMs = frameCapMs;
		lastFrameMs = MillisecondsBetween(lastFrameEnd, frameEnd);
		lastFrameEnd = frameEnd;
		++intervalFrames;
		++totalFrames;
		intervalFrameMsSum += lastFrameMs;
		intervalWaitMsSum += lastWaitMs;
		intervalRenderMsSum += lastRenderMs;
		intervalPresentMsSum += lastPresentMs;
		intervalFrameCapMsSum += lastFrameCapMs;
		if (lastFrameMs < intervalMinFrameMs) {
			intervalMinFrameMs = lastFrameMs;
		}
		if (lastFrameMs > intervalMaxFrameMs) {
			intervalMaxFrameMs = lastFrameMs;
		}
		intervalSeconds = SecondsBetween(intervalStart, frameEnd);
		if (logEveryFrame) {
			printf("[Perf] frame=%llu frameMs=%.3f\n",
				static_cast<unsigned long long>(totalFrames),
				lastFrameMs);
		}
		if (intervalSeconds < logIntervalSeconds || intervalFrames == 0) {
			return false;
		}
		const double fps = static_cast<double>(intervalFrames) / intervalSeconds;
		const double avgFrameMs = intervalFrameMsSum / static_cast<double>(intervalFrames);
		if (updateTitle && hwnd) {
			wchar_t title[256] = {};
			std::swprintf(title, _countof(title),
				L"Direct3D12 PBR | FPS %.1f | Frame %.2f ms | Avg %.2f ms | Min %.2f | Max %.2f | Frames %llu",
				fps,
				lastFrameMs,
				avgFrameMs,
				intervalMinFrameMs,
				intervalMaxFrameMs,
				static_cast<unsigned long long>(totalFrames));
			SetWindowTextW(hwnd, title);
		}
		if (logSummary) {
			printf("[Perf] fps=%.2f frameMs(last/avg/min/max)=%.3f/%.3f/%.3f/%.3f frames=%u total=%llu\n",
				fps,
				lastFrameMs,
				avgFrameMs,
				intervalMinFrameMs,
				intervalMaxFrameMs,
				intervalFrames,
				static_cast<unsigned long long>(totalFrames));
			if (logBreakdown) {
				const double avgWaitMs = intervalWaitMsSum / static_cast<double>(intervalFrames);
				const double avgRenderMs = intervalRenderMsSum / static_cast<double>(intervalFrames);
				const double avgPresentMs = intervalPresentMsSum / static_cast<double>(intervalFrames);
				const double avgFrameCapMs = intervalFrameCapMsSum / static_cast<double>(intervalFrames);
				printf("[Perf] breakdownMs(last/avg) wait=%.3f/%.3f render=%.3f/%.3f present=%.3f/%.3f cap=%.3f/%.3f other=%.3f\n",
					lastWaitMs,
					avgWaitMs,
					lastRenderMs,
					avgRenderMs,
					lastPresentMs,
					avgPresentMs,
					lastFrameCapMs,
					avgFrameCapMs,
					avgFrameMs - avgWaitMs - avgRenderMs - avgPresentMs - avgFrameCapMs);
			}
		}
		intervalStart = frameEnd;
		intervalSeconds = 0.0;
		intervalFrameMsSum = 0.0;
		intervalWaitMsSum = 0.0;
		intervalRenderMsSum = 0.0;
		intervalPresentMsSum = 0.0;
		intervalFrameCapMsSum = 0.0;
		intervalMinFrameMs = 1000000.0;
		intervalMaxFrameMs = 0.0;
		intervalFrames = 0;
		return true;
	}
};

struct MessagePumpStats {
	double totalMs = 0.0;
	double maxPeekMs = 0.0;
	double maxDispatchMs = 0.0;
	uint32_t peekCalls = 0;
	uint32_t messageCount = 0;
	bool budgetExceeded = false;
	bool hasMoreMessages = false;
};

static double ApplyFrameCapDelay(const FramePerfStats& perfStats,
	const LARGE_INTEGER& frameStart,
	const LARGE_INTEGER& afterPresent,
	LARGE_INTEGER& outFrameEnd) {
	outFrameEnd = afterPresent;
	const float frameCapFps = DebugSetting_FrameCapFps();
	if (frameCapFps <= 0.001f) {
		return 0.0;
	}
	const double targetFrameMs = 1000.0 / static_cast<double>(frameCapFps);
	const double elapsedFrameMs = perfStats.MillisecondsBetween(frameStart, afterPresent);
	const double remainingMs = targetFrameMs - elapsedFrameMs;
	if (remainingMs <= 0.0) {
		return 0.0;
	}
	const DWORD sleepMs = static_cast<DWORD>(remainingMs);
	if (sleepMs > 0) {
		Sleep(sleepMs);
	}
	QueryPerformanceCounter(&outFrameEnd);
	return perfStats.MillisecondsBetween(afterPresent, outFrameEnd);
}

struct LongRunResourceSnapshot {
	size_t gpuLiveResources = 0;
	size_t gpuRetiringResources = 0;
	size_t gpuRetiredQueue = 0;
	unsigned long long gpuLiveBytes = 0;
	unsigned long long gpuRetiringBytes = 0;
	D3D12FrameConnectionStats d3d12 = {};
	DescriptorAllocatorStats descriptors = {};
	FrameResourcesStats frameResources = {};
	size_t uploadRetired = 0;
	unsigned long long uploadBytes = 0;
	SceneLongRunStats scene = {};
};

static LongRunResourceSnapshot CaptureLongRunResourceSnapshot() {
	LongRunResourceSnapshot snapshot = {};
	std::vector<GpuResourceRecord> gpuRecords = SnapshotGpuResourceRegistry();
	snapshot.gpuLiveResources = gpuRecords.size();
	for (const GpuResourceRecord& record : gpuRecords) {
		snapshot.gpuLiveBytes += record.byteSize;
		if (record.retiring) {
			++snapshot.gpuRetiringResources;
			snapshot.gpuRetiringBytes += record.byteSize;
		}
	}
	snapshot.gpuRetiredQueue = GetRetiredGpuObjectCount();
	snapshot.d3d12 = GetD3D12FrameConnectionStats();
	snapshot.descriptors = DescriptorAllocator::GetStats();
	snapshot.frameResources = FrameResources::GetStats();
	snapshot.uploadRetired = UploadManager::GetRetiredUploadCount();
	snapshot.uploadBytes = UploadManager::GetUploadedByteCount();
	snapshot.scene = GetSceneLongRunStats();
	return snapshot;
}

struct LongRunDiagLogger {
	LARGE_INTEGER frequency = {};
	LARGE_INTEGER intervalStart = {};
	double frameMsSum = 0.0;
	double waitMsSum = 0.0;
	double renderMsSum = 0.0;
	double presentMsSum = 0.0;
	double frameCapMsSum = 0.0;
	double otherMsSum = 0.0;
	double preFrameGapMsSum = 0.0;
	double messagePumpMsSum = 0.0;
	double maxFrameMs = 0.0;
	double maxWaitMs = 0.0;
	double maxRenderMs = 0.0;
	double maxPresentMs = 0.0;
	double maxFrameCapMs = 0.0;
	double maxOtherMs = 0.0;
	double maxPreFrameGapMs = 0.0;
	double maxMessagePumpMs = 0.0;
	double maxMessagePeekMs = 0.0;
	double maxMessageDispatchMs = 0.0;
	double rollingFrameMs = 0.0;
	double secondsSinceLastStutterLog = 1000000.0;
	uint64_t messagePeekCountSum = 0;
	uint64_t messageCountSum = 0;
	uint32_t maxMessagePeekCalls = 0;
	uint32_t maxMessageCount = 0;
	uint32_t messageBudgetExceededFrames = 0;
	uint32_t messageBacklogFrames = 0;
	uint64_t intervalFrames = 0;
	uint64_t framesSeen = 0;
	bool initialized = false;

	void Init() {
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&intervalStart);
		initialized = frequency.QuadPart != 0;
	}

	double SecondsSinceInterval(const LARGE_INTEGER& now) const {
		if (!initialized || frequency.QuadPart == 0) {
			return 0.0;
		}
		return static_cast<double>(now.QuadPart - intervalStart.QuadPart) / static_cast<double>(frequency.QuadPart);
	}

	void ResetInterval(const LARGE_INTEGER& now) {
		intervalStart = now;
		frameMsSum = 0.0;
		waitMsSum = 0.0;
		renderMsSum = 0.0;
		presentMsSum = 0.0;
		frameCapMsSum = 0.0;
		otherMsSum = 0.0;
		preFrameGapMsSum = 0.0;
		messagePumpMsSum = 0.0;
		maxFrameMs = 0.0;
		maxWaitMs = 0.0;
		maxRenderMs = 0.0;
		maxPresentMs = 0.0;
		maxFrameCapMs = 0.0;
		maxOtherMs = 0.0;
		maxPreFrameGapMs = 0.0;
		maxMessagePumpMs = 0.0;
		maxMessagePeekMs = 0.0;
		maxMessageDispatchMs = 0.0;
		messagePeekCountSum = 0;
		messageCountSum = 0;
		maxMessagePeekCalls = 0;
		maxMessageCount = 0;
		messageBudgetExceededFrames = 0;
		messageBacklogFrames = 0;
		intervalFrames = 0;
	}

	static const char* ClassifyDominantPhase(double waitMs,
		double renderMs,
		double presentMs,
		double otherMs,
		double messagePumpMs) {
		const double messageDominanceMs = 4.0;
		if (messagePumpMs >= messageDominanceMs &&
			messagePumpMs >= waitMs &&
			messagePumpMs >= renderMs &&
			messagePumpMs >= presentMs) {
			return "message-pump";
		}
		const char* phase = "other";
		double maxMs = otherMs;
		if (waitMs > maxMs) {
			phase = "wait";
			maxMs = waitMs;
		}
		if (renderMs > maxMs) {
			phase = "render";
			maxMs = renderMs;
		}
		if (presentMs > maxMs) {
			phase = "present";
		}
		return phase;
	}

	void PrintSnapshot(const char* tag,
		const char* reason,
		uint64_t totalFrames,
		double elapsedSeconds,
		double lastFrameMs,
		double lastWaitMs,
		double lastRenderMs,
		double lastPresentMs,
		double lastFrameCapMs,
		double lastOtherMs,
		double lastPreFrameGapMs,
		double lastMessagePumpMs,
		uint32_t lastMessageCount,
		uint32_t lastMessagePeekCalls,
		double lastMaxMessagePeekMs,
		double lastMaxMessageDispatchMs,
		bool includeResourceSnapshot) const {
		const double safeFrameCount = intervalFrames > 0 ? static_cast<double>(intervalFrames) : 1.0;
		const double fps = elapsedSeconds > 0.000001 ? static_cast<double>(intervalFrames) / elapsedSeconds : 0.0;
		const double avgMessageCount = messageCountSum / safeFrameCount;
		const double avgMessagePeekCalls = messagePeekCountSum / safeFrameCount;
		const char* dominantPhase = ClassifyDominantPhase(lastWaitMs, lastRenderMs, lastPresentMs, lastOtherMs, lastMessagePumpMs);
		printf("[%s] reason=%s dominant=%s totalFrames=%llu intervalFrames=%llu fps=%.2f frameMs(last/avg/max)=%.3f/%.3f/%.3f wait=%.3f/%.3f/%.3f render=%.3f/%.3f/%.3f present=%.3f/%.3f/%.3f cap=%.3f/%.3f/%.3f other=%.3f/%.3f/%.3f preFrameGap=%.3f/%.3f/%.3f messagePump=%.3f/%.3f/%.3f messageCount=%u/%.1f/%u peekCalls=%u/%.1f/%u peekMax=%.3f/%.3f dispatchMax=%.3f/%.3f msgBudget=%u msgBacklog=%u\n",
			tag,
			reason ? reason : "periodic",
			dominantPhase,
			static_cast<unsigned long long>(totalFrames),
			static_cast<unsigned long long>(intervalFrames),
			fps,
			lastFrameMs,
			frameMsSum / safeFrameCount,
			maxFrameMs,
			lastWaitMs,
			waitMsSum / safeFrameCount,
			maxWaitMs,
			lastRenderMs,
			renderMsSum / safeFrameCount,
			maxRenderMs,
			lastPresentMs,
			presentMsSum / safeFrameCount,
			maxPresentMs,
			lastFrameCapMs,
			frameCapMsSum / safeFrameCount,
			maxFrameCapMs,
			lastOtherMs,
			otherMsSum / safeFrameCount,
			maxOtherMs,
			lastPreFrameGapMs,
			preFrameGapMsSum / safeFrameCount,
			maxPreFrameGapMs,
			lastMessagePumpMs,
			messagePumpMsSum / safeFrameCount,
			maxMessagePumpMs,
			lastMessageCount,
			avgMessageCount,
			maxMessageCount,
			lastMessagePeekCalls,
			avgMessagePeekCalls,
			maxMessagePeekCalls,
			lastMaxMessagePeekMs,
			maxMessagePeekMs,
			lastMaxMessageDispatchMs,
			maxMessageDispatchMs,
			messageBudgetExceededFrames,
			messageBacklogFrames);
		if (!includeResourceSnapshot) {
			return;
		}
		const LongRunResourceSnapshot snapshot = CaptureLongRunResourceSnapshot();
		printf("[%s] gpu live=%zu retiring=%zu retiredQueue=%zu liveMB=%.3f retiringMB=%.3f fence(completed/current)=%llu/%llu frameIndex=%u frameResources(slots=%zu active=%u begins=%llu activeFence=%llu/%llu)\n",
			tag,
			snapshot.gpuLiveResources,
			snapshot.gpuRetiringResources,
			snapshot.gpuRetiredQueue,
			static_cast<double>(snapshot.gpuLiveBytes) / (1024.0 * 1024.0),
			static_cast<double>(snapshot.gpuRetiringBytes) / (1024.0 * 1024.0),
			static_cast<unsigned long long>(snapshot.d3d12.completedFenceValue),
			static_cast<unsigned long long>(snapshot.d3d12.currentFenceValue),
			snapshot.d3d12.frameIndex,
			snapshot.frameResources.slots,
			snapshot.frameResources.activeFrameIndex,
			static_cast<unsigned long long>(snapshot.frameResources.totalBegins),
			static_cast<unsigned long long>(snapshot.frameResources.activeBeginCompletedFence),
			static_cast<unsigned long long>(snapshot.frameResources.activeEndSignalFence));
		printf("[%s] descriptors alloc=%llu release=%llu descriptors=%llu uploads retired=%zu uploadedMB=%.3f scene submissions=%zu gltfSubmissions=%zu staticSubmissions=%zu gltfRuntime=%zu ecs(alive=%zu renderables=%zu stress=%zu anim=%zu states=%zu ik=%zu physicsEvents=%zu)\n",
			tag,
			static_cast<unsigned long long>(snapshot.descriptors.allocations),
			static_cast<unsigned long long>(snapshot.descriptors.releases),
			static_cast<unsigned long long>(snapshot.descriptors.descriptors),
			snapshot.uploadRetired,
			static_cast<double>(snapshot.uploadBytes) / (1024.0 * 1024.0),
			snapshot.scene.renderSubmissions,
			snapshot.scene.gltfSubmissions,
			snapshot.scene.staticPbrSubmissions,
			snapshot.scene.gltfRuntimeEntries,
			snapshot.scene.ecsAliveEntities,
			snapshot.scene.ecsRenderables,
			snapshot.scene.ecsStressAgents,
			snapshot.scene.ecsAnimationPlayers,
			snapshot.scene.ecsAnimationStates,
			snapshot.scene.ecsCharacterIk,
			snapshot.scene.pendingPhysicsEvents);
	}

	void EndFrame(uint64_t totalFrames,
		const LARGE_INTEGER& frameEnd,
		double frameMs,
		double waitMs,
		double renderMs,
		double presentMs,
		double frameCapMs,
		double preFrameGapMs,
		const MessagePumpStats& messagePump) {
		const bool stutterLogEnabled = DebugSetting_StutterLog();
		const bool longRunDiagEnabled = DebugSetting_LongRunDiag();
		if (!stutterLogEnabled && !longRunDiagEnabled) {
			return;
		}
		if (!initialized) {
			Init();
		}
		const double otherMs = (std::max)(0.0, frameMs - waitMs - renderMs - presentMs - frameCapMs);
		++framesSeen;
		++intervalFrames;
		frameMsSum += frameMs;
		waitMsSum += waitMs;
		renderMsSum += renderMs;
		presentMsSum += presentMs;
		frameCapMsSum += frameCapMs;
		otherMsSum += otherMs;
		preFrameGapMsSum += preFrameGapMs;
		messagePumpMsSum += messagePump.totalMs;
		messagePeekCountSum += messagePump.peekCalls;
		messageCountSum += messagePump.messageCount;
		maxFrameMs = (std::max)(maxFrameMs, frameMs);
		maxWaitMs = (std::max)(maxWaitMs, waitMs);
		maxRenderMs = (std::max)(maxRenderMs, renderMs);
		maxPresentMs = (std::max)(maxPresentMs, presentMs);
		maxFrameCapMs = (std::max)(maxFrameCapMs, frameCapMs);
		maxOtherMs = (std::max)(maxOtherMs, otherMs);
		maxPreFrameGapMs = (std::max)(maxPreFrameGapMs, preFrameGapMs);
		maxMessagePumpMs = (std::max)(maxMessagePumpMs, messagePump.totalMs);
		maxMessagePeekMs = (std::max)(maxMessagePeekMs, messagePump.maxPeekMs);
		maxMessageDispatchMs = (std::max)(maxMessageDispatchMs, messagePump.maxDispatchMs);
		maxMessagePeekCalls = (std::max)(maxMessagePeekCalls, messagePump.peekCalls);
		maxMessageCount = (std::max)(maxMessageCount, messagePump.messageCount);
		if (messagePump.budgetExceeded) {
			++messageBudgetExceededFrames;
		}
		if (messagePump.hasMoreMessages) {
			++messageBacklogFrames;
		}
		if (rollingFrameMs <= 0.0001) {
			rollingFrameMs = frameMs;
		}
		else {
			const double smoothing = 0.02;
			rollingFrameMs = rollingFrameMs * (1.0 - smoothing) + frameMs * smoothing;
		}
		secondsSinceLastStutterLog += frameMs / 1000.0;

		const double elapsedSeconds = SecondsSinceInterval(frameEnd);
		const double absoluteThresholdMs = static_cast<double>(DebugSetting_StutterFrameThresholdMs());
		const double relativeThresholdMs = (std::max)(absoluteThresholdMs, rollingFrameMs * 2.75 + 8.0);
		const bool warmedUp = framesSeen > 120;
		const bool absoluteStutter = frameMs >= absoluteThresholdMs;
		const bool relativeStutter = warmedUp && frameMs >= relativeThresholdMs;
		bool stutterLogged = false;
		if (stutterLogEnabled &&
			(absoluteStutter || relativeStutter) &&
			secondsSinceLastStutterLog >= static_cast<double>(DebugSetting_StutterCooldownSeconds())) {
			const char* reason = absoluteStutter ? "absolute-frame-time" : "relative-frame-drop";
			PrintSnapshot("Stutter][ERROR",
				reason,
				totalFrames,
				elapsedSeconds,
				frameMs,
				waitMs,
				renderMs,
				presentMs,
				frameCapMs,
				otherMs,
				preFrameGapMs,
				messagePump.totalMs,
				messagePump.messageCount,
				messagePump.peekCalls,
				messagePump.maxPeekMs,
				messagePump.maxDispatchMs,
				DebugSetting_StutterVerboseSnapshot());
			secondsSinceLastStutterLog = 0.0;
			ResetInterval(frameEnd);
			stutterLogged = true;
		}
		if (!stutterLogged && longRunDiagEnabled && elapsedSeconds >= static_cast<double>(DebugSetting_LongRunDiagIntervalSeconds())) {
			PrintSnapshot("LongRun",
				"periodic",
				totalFrames,
				elapsedSeconds,
				frameMs,
				waitMs,
				renderMs,
				presentMs,
				frameCapMs,
				otherMs,
				preFrameGapMs,
				messagePump.totalMs,
				messagePump.messageCount,
				messagePump.peekCalls,
				messagePump.maxPeekMs,
				messagePump.maxDispatchMs,
				DebugSetting_LongRunVerboseSnapshot());
			ResetInterval(frameEnd);
		}
	}
};

static void RegisterGameplayRawMouseInput(HWND hwnd) {
	RAWINPUTDEVICE rawMouse = {};
	rawMouse.usUsagePage = 0x01;
	rawMouse.usUsage = 0x02;
	rawMouse.dwFlags = 0;
	rawMouse.hwndTarget = hwnd;
	if (!RegisterRawInputDevices(&rawMouse, 1, sizeof(rawMouse))) {
		printf("[Input] RegisterRawInputDevices(mouse) failed: %lu. Gameplay camera will fall back to cursor deltas.\n", GetLastError());
	}
	else {
		printf("[Input] Raw mouse input active for gameplay camera look.\n");
	}
}

static void DispatchRawMouseInput(LPARAM lParam) {
	UINT dataSize = 0;
	if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &dataSize, sizeof(RAWINPUTHEADER)) != 0 || dataSize == 0) {
		return;
	}
	std::vector<BYTE> data(dataSize);
	if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, data.data(), &dataSize, sizeof(RAWINPUTHEADER)) != dataSize) {
		return;
	}
	const RAWINPUT* rawInput = reinterpret_cast<const RAWINPUT*>(data.data());
	if (rawInput->header.dwType != RIM_TYPEMOUSE) {
		return;
	}
	const RAWMOUSE& mouse = rawInput->data.mouse;
	if ((mouse.usFlags & MOUSE_MOVE_ABSOLUTE) != 0) {
		return;
	}
	if (mouse.lLastX != 0 || mouse.lLastY != 0) {
		SceneAccumulateRawMouseDelta(mouse.lLastX, mouse.lLastY);
	}
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	if (IsekaiArenaAutomationInputOnly()) {
		if (msg==WM_MOUSEACTIVATE) return MA_NOACTIVATEANDEAT;
		if (msg==WM_INPUT) {
			NoteIsekaiArenaIgnoredWindowInput();
			return DefWindowProc(hwnd,msg,wParam,lParam); // Raw Input still requires Win32 cleanup.
		}
		if ((msg>=WM_KEYFIRST && msg<=WM_KEYLAST) ||
			(msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST) || msg==WM_APPCOMMAND) {
			NoteIsekaiArenaIgnoredWindowInput();
			return 0;
		}
		// Keep explicit WM_CLOSE teardown, resize and focus notifications usable.
	}
	if (msg == WM_INPUT) {
		DispatchRawMouseInput(lParam);
	}
	if (msg == WM_MOUSEWHEEL) {
		SceneAccumulateMouseWheelDelta(GET_WHEEL_DELTA_WPARAM(wParam));
	}
	if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && wParam == FALSE)) {
		SceneResetRawMouseInput();
	}
	if (DebugUiHandleWin32Message(hwnd, msg, wParam, lParam)) {
		return TRUE;
	}
	if (msg == WM_KEYDOWN && (lParam & (1LL << 30)) == 0) {
		SceneQueueTestWorldKeyPress(static_cast<unsigned int>(wParam));
	}
	switch (msg) {
	case WM_ACTIVATEAPP:
		if (wParam == FALSE) {
			SceneResetRawMouseInput();
		}
		break;
	case WM_KILLFOCUS:
		SceneResetRawMouseInput();
		break;
	case WM_SIZE:
		if (wParam != SIZE_MINIMIZED) {
			const int width = (std::max)(1, static_cast<int>(LOWORD(lParam)));
			const int height = (std::max)(1, static_cast<int>(HIWORD(lParam)));
			const bool sizeChanged = width != GetD3D12ViewportWidth() || height != GetD3D12ViewportHeight();
			if (sizeChanged && ResizeDirect3D12BackBuffers(width, height)) {
				ResizeScene(width, height);
			}
		}
		break;
	case WM_CLOSE:
		PostQuitMessage(0);
		break;
	}
	return DefWindowProc(hwnd, msg, wParam, lParam);
}
#if defined(ISEKAI_GREENFALL_REVIEW_BUILD) && defined(_M_X64)
// Non-interactive diagnostics for the isolated review build only. Never
// consume the exception or restart the game; the observer must fail closed.
static LONG WINAPI WriteGreenfallReviewCrash(EXCEPTION_POINTERS* info) {
	if (!info || !info->ExceptionRecord || !info->ContextRecord ||
		info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
	const HANDLE stream = GetStdHandle(STD_ERROR_HANDLE);
	if (!stream || stream == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
	CONTEXT frame = *info->ContextRecord;
	ULONG_PTR low = 0, high = 0;
	GetCurrentThreadStackLimits(&low, &high);
	for (unsigned int i = 0; i < 14 && frame.Rip && frame.Rsp >= low && frame.Rsp <= high - sizeof(DWORD64); ++i) {
		MEMORY_BASIC_INFORMATION memory{};
		if (!VirtualQuery(reinterpret_cast<const void*>(frame.Rip), &memory, sizeof(memory))) break;
		const auto module = reinterpret_cast<ULONG64>(memory.AllocationBase);
		wchar_t path[MAX_PATH]{};
		GetModuleFileNameW(reinterpret_cast<HMODULE>(memory.AllocationBase), path, MAX_PATH);
		char line[1024]{};
		const int length = sprintf_s(line, "[ReviewCrash] av=0x%llX frame=%u pc=0x%llX rva=0x%llX module=%ls\n",
			static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[1]), i,
			static_cast<unsigned long long>(frame.Rip), static_cast<unsigned long long>(frame.Rip - module), path);
		if (length > 0) { DWORD written = 0; WriteFile(stream, line, static_cast<DWORD>(length), &written, nullptr); }
		DWORD64 imageBase = 0, establisherFrame = 0;
		if (auto* entry = RtlLookupFunctionEntry(frame.Rip, &imageBase, nullptr)) {
			PVOID handlerData = nullptr;
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, frame.Rip, entry, &frame, &handlerData, &establisherFrame, nullptr);
		} else {
			frame.Rip = *reinterpret_cast<const DWORD64*>(frame.Rsp);
			frame.Rsp += sizeof(DWORD64);
		}
	}
	return EXCEPTION_CONTINUE_SEARCH;
}
#endif

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd) {
#if defined(ISEKAI_GREENFALL_REVIEW_BUILD) && defined(_M_X64)
	SetUnhandledExceptionFilter(WriteGreenfallReviewCrash);
#endif
	// DPI awareness must be established before the first HWND. Per-monitor V2
	// keeps the physical-monitor borderless client and UI pixel measurements in
	// the same coordinate space on high-DPI displays.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	// Test build (Tools\Start-CrownCity.ps1 -Test): the console output goes to a
	// log file the developer can read after the session, one line at a time.
	if (const char* logPath = std::getenv("DX12_STDOUT_FILE"); logPath && *logPath) {
		FILE* redirected = nullptr;
		if (freopen_s(&redirected, logPath, "w", stdout) == 0) setvbuf(stdout, nullptr, _IOLBF, 4096);
	}
#if defined(_M_X64) && defined(NDEBUG)
	// Only the interactive launcher requests the prologue. Capture workers,
	// map tools and the direct simulation executable retain their entrances.
	const char* opening = lpCmdLine ? lpCmdLine + std::strspn(lpCmdLine, " \t") : "";
	constexpr size_t flagLength = sizeof("--opening") - 1;
	if (std::strncmp(opening, "--opening", flagLength) == 0 &&
	    opening[flagLength + std::strspn(opening + flagLength, " \t")] == '\0') {
		if (isekai::dawn::Run() == isekai::dawn::Exit::Quit) return 0;
	}
#endif
#if defined(_M_X64) && defined(NDEBUG)
	constexpr size_t cityArg = sizeof("--crown-city")-1;
	const bool city = std::strncmp(opening,"--crown-city",cityArg)==0 &&
		opening[cityArg+std::strspn(opening+cityArg," \t")]=='\0';
#else
	const bool city = false;
#endif
	WNDCLASSEX wndClassEx;
	wndClassEx.cbSize = sizeof(WNDCLASSEX);
	wndClassEx.style = CS_HREDRAW | CS_VREDRAW;
	wndClassEx.lpfnWndProc = city ? CrownCity::Window : WindowProc;
	wndClassEx.cbClsExtra = NULL;
	wndClassEx.cbWndExtra = NULL;
	wndClassEx.hInstance = hInstance;
	wndClassEx.hIcon = LoadIcon(NULL, IDI_APPLICATION);
	wndClassEx.hIconSm = LoadIcon(NULL, IDI_APPLICATION);
	wndClassEx.hCursor = LoadCursor(NULL, IDC_ARROW);
	wndClassEx.hbrBackground = NULL;
	wndClassEx.lpszMenuName = NULL;
	wndClassEx.lpszClassName = sWindowClassName;
	if (!RegisterClassEx(&wndClassEx)) {
		MessageBox(NULL, L"Error registering class", L"Error", MB_OK | MB_ICONERROR);
		return NULL;
	}
	const bool hasExplicitWidth = !GetEnvironmentPath(L"DX12_WINDOW_WIDTH").empty();
	const bool hasExplicitHeight = !GetEnvironmentPath(L"DX12_WINDOW_HEIGHT").empty();
	const bool borderlessFullscreen = GetEnvironmentFlag(
		L"DX12_BORDERLESS_FULLSCREEN",
		!hasExplicitWidth && !hasExplicitHeight);
	int initialWindowWidth = (std::max)(320, (std::min)(7680, GetEnvironmentInt(L"DX12_WINDOW_WIDTH", 1280)));
	int initialWindowHeight = (std::max)(240, (std::min)(4320, GetEnvironmentInt(L"DX12_WINDOW_HEIGHT", 720)));
	DWORD windowStyle = WS_OVERLAPPEDWINDOW;
	int windowX = CW_USEDEFAULT;
	int windowY = CW_USEDEFAULT;
	RECT rect = { 0, 0, initialWindowWidth, initialWindowHeight };
	if (borderlessFullscreen) {
		POINT primaryPoint = { 0, 0 };
		const HMONITOR monitor = MonitorFromPoint(primaryPoint, MONITOR_DEFAULTTOPRIMARY);
		MONITORINFO monitorInfo = {};
		monitorInfo.cbSize = sizeof(monitorInfo);
		if (monitor && GetMonitorInfo(monitor, &monitorInfo)) {
			windowStyle = WS_POPUP;
			windowX = monitorInfo.rcMonitor.left;
			windowY = monitorInfo.rcMonitor.top;
			initialWindowWidth = monitorInfo.rcMonitor.right - monitorInfo.rcMonitor.left;
			initialWindowHeight = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;
			rect = monitorInfo.rcMonitor;
		}
	}
	else {
		AdjustWindowRect(&rect, windowStyle, FALSE);
	}
	const bool noActivate = !city && (IsekaiArenaAutomationInputOnly() ||
		GetEnvironmentFlag(L"DX12_AI_ANIMATION_TEST", false));
	HWND hwnd = CreateWindowEx(noActivate ? WS_EX_NOACTIVATE : 0,
		sWindowClassName,
		sWindowTitle,
		windowStyle,
		windowX, windowY,
		rect.right - rect.left, rect.bottom - rect.top,
		NULL,
		NULL,
		hInstance,
		NULL);

	if (!hwnd) {
		MessageBox(NULL, L"Error creating window", L"Error", MB_OK | MB_ICONERROR);
		return NULL;
	}
	ShowWindow(hwnd, noActivate ? SW_SHOWNOACTIVATE : nShowCmd);
	UpdateWindow(hwnd);
#ifdef ISEKAI_GY31_ARENA
	isekai::trial::cover(hwnd,true);
#endif
	RECT clientRect = {};
	if (GetClientRect(hwnd, &clientRect)) {
		initialWindowWidth = (std::max)(1L, clientRect.right - clientRect.left);
		initialWindowHeight = (std::max)(1L, clientRect.bottom - clientRect.top);
	}
	std::printf("[Window] mode=%s client=%dx%d dpi=per-monitor-v2.\n",
		borderlessFullscreen ? "borderless-fullscreen" : "windowed",
		initialWindowWidth,
		initialWindowHeight);
	RegisterGameplayRawMouseInput(hwnd);
	if (city) return CrownCity::Run(hwnd,initialWindowWidth,initialWindowHeight);
	SceneSetMainWindow(hwnd);
	const bool startupProfile = GetEnvironmentFlag(L"DX12_STARTUP_PROFILE", false);
	const auto markStartup = [startupProfile](const char* label) {
		if (!startupProfile) return;
		std::printf("[Startup] begin: %s\n", label);
		std::fflush(stdout);
	};
	markStartup("InitializeDirect3D12");
	InitializeDirect3D12(hwnd, initialWindowWidth, initialWindowHeight);
	markStartup("InitializeDebugUiSystem");
	InitializeDebugUiSystem(hwnd);
	markStartup("InitScene");
	InitScene(initialWindowWidth, initialWindowHeight);
	markStartup("Enter frame loop");

	FramePerfStats perfStats;
	perfStats.Init();
	LongRunDiagLogger longRunDiag;
	longRunDiag.Init();
	InitializeDebugRuntimeSettingsFromEnvironment();
	if (DebugSetting_PerfLogEveryFrame()) {
		std::printf("[PerfMainThread] tid=%lu logicalProcessors=%lu\n", GetCurrentThreadId(), GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
	}
	const bool highResolutionTimerRequested = DebugSetting_FrameCapFps() > 0.001f;
	if (highResolutionTimerRequested) {
		timeBeginPeriod(1);
	}
	printf("[Perf] Frame timing active: profile=%d profileLog=%d title=%d log=%d everyFrame=%d breakdown=%d interval=%.3f sec frameCap=%.1f fps stutterLog=%d longRunDiag=%d stutterMs=%.1f cooldown=%.1f snapshot=%d longRunSnapshot=%d msgBudgetMs=%.2f msgMax=%d. Stress knobs: DX12_ECS_SPAWN_GLTF_COPIES, DX12_ECS_CLOSURE_DEMO.\n",
		DebugSetting_ProfileMode() ? 1 : 0,
		DebugSetting_ProfileConsoleLog() ? 1 : 0,
		DebugSetting_PerfTitle() ? 1 : 0,
		DebugSetting_PerfFrameLog() ? 1 : 0,
		DebugSetting_PerfLogEveryFrame() ? 1 : 0,
		DebugSetting_PerfFrameBreakdown() ? 1 : 0,
		DebugSetting_PerfIntervalSeconds(),
		DebugSetting_FrameCapFps(),
		DebugSetting_StutterLog() ? 1 : 0,
		DebugSetting_LongRunDiag() ? 1 : 0,
		DebugSetting_StutterFrameThresholdMs(),
		DebugSetting_StutterCooldownSeconds(),
		DebugSetting_StutterVerboseSnapshot() ? 1 : 0,
		DebugSetting_LongRunVerboseSnapshot() ? 1 : 0,
		DebugSetting_MessagePumpBudgetMs(),
		DebugSetting_MessagePumpMaxMessages());

	MSG msg;
	int applicationExitCode = 0;
	const DWORD testStartTime = timeGetTime();
	LARGE_INTEGER lastGameTime = {};
	QueryPerformanceCounter(&lastGameTime);
	const float testExitSeconds = GetEnvironmentFloat(L"DX12_TEST_EXIT_SECONDS", 0.0f);
	const bool traceReviewPresent=GetEnvironmentInt(L"DX12_ISEKAI_REVIEW_MAIN_FRAME_BUFFERS",0)!=0&&
		GetEnvironmentFlag(L"DX12_FRAME_PIPELINING",false)&&
		GetEnvironmentFlag(L"DX12_ISEKAI_MISTBANK_STREET_COMPARISON",false)&&
		GetEnvironmentFlag(L"DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY",false)&&
		!GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true);
	const bool traceLegionPresent=GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_CPU_STAGES",false)&&
		GetEnvironmentFlag(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_AUTO_START",false)&&
		GetEnvironmentInt(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_PARTICIPANTS_PER_SIDE",0)==1000&&
		!GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true)&&!GetEnvironmentFlag(L"DX12_AI_BRIDGE",true);
	bool loggedDeviceRemovedPause = false;
	bool testExitRequested = false;
	while (true) {
		if (!testExitRequested && testExitSeconds > 0.0f) {
			const DWORD now = timeGetTime();
			const float elapsedSeconds = static_cast<float>(now - testStartTime) / 1000.0f;
			if (elapsedSeconds >= testExitSeconds) {
				printf("[D3D12] Test exit requested after %.3f seconds by DX12_TEST_EXIT_SECONDS=%.3f.\n",
					elapsedSeconds,
					testExitSeconds);
				PostQuitMessage(0);
				testExitRequested = true;
			}
		}
		ZeroMemory(&msg, sizeof(MSG));
		MessagePumpStats messagePump = {};
		LARGE_INTEGER messagePumpStart = {};
		LARGE_INTEGER messagePumpEnd = {};
		QueryPerformanceCounter(&messagePumpStart);
		bool quitRequested = false;
		const double messagePumpBudgetMs = static_cast<double>(DebugSetting_MessagePumpBudgetMs());
		const uint32_t messagePumpMaxMessages = static_cast<uint32_t>(DebugSetting_MessagePumpMaxMessages());
		for (;;) {
			LARGE_INTEGER peekStart = {};
			LARGE_INTEGER peekEnd = {};
			QueryPerformanceCounter(&peekStart);
			const BOOL hasMessage = PeekMessage(&msg, NULL, NULL, NULL, PM_REMOVE);
			QueryPerformanceCounter(&peekEnd);
			++messagePump.peekCalls;
			messagePump.maxPeekMs = (std::max)(messagePump.maxPeekMs, perfStats.MillisecondsBetween(peekStart, peekEnd));
			if (!hasMessage) {
				break;
			}
			if (msg.message == WM_QUIT)
			{
				applicationExitCode = static_cast<int>(msg.wParam);
				quitRequested = true;
				break;
			}
			TranslateMessage(&msg);
			LARGE_INTEGER dispatchStart = {};
			LARGE_INTEGER dispatchEnd = {};
			QueryPerformanceCounter(&dispatchStart);
			DispatchMessage(&msg);
			QueryPerformanceCounter(&dispatchEnd);
			++messagePump.messageCount;
			messagePump.maxDispatchMs = (std::max)(messagePump.maxDispatchMs, perfStats.MillisecondsBetween(dispatchStart, dispatchEnd));
			const double elapsedMessagePumpMs = perfStats.MillisecondsBetween(messagePumpStart, dispatchEnd);
			if ((messagePumpBudgetMs > 0.0 && elapsedMessagePumpMs >= messagePumpBudgetMs) ||
				(messagePumpMaxMessages > 0 && messagePump.messageCount >= messagePumpMaxMessages)) {
				messagePump.budgetExceeded = true;
				break;
			}
		}
		QueryPerformanceCounter(&messagePumpEnd);
		messagePump.totalMs = perfStats.MillisecondsBetween(messagePumpStart, messagePumpEnd);
		messagePump.hasMoreMessages = messagePump.budgetExceeded;
		if (quitRequested) {
			break;
		}
		if (IsDirect3DDeviceRemoved()) {
			if (!loggedDeviceRemovedPause) {
				printf("[D3D12] Render loop paused because the D3D12 device was removed. Close the window after copying the DRED log.\n");
				loggedDeviceRemovedPause = true;
			}
			Sleep(100);
			continue;
		}
		LARGE_INTEGER currentGameTime = {};
		QueryPerformanceCounter(&currentGameTime);
		const double rawDeltaTimeInSecond = perfStats.SecondsBetween(lastGameTime, currentGameTime);
		lastGameTime = currentGameTime;
		// Release builds can run fast enough that timeGetTime() quantizes animation dt into 0/1ms jumps.
		const float deltaTimeInSecond = static_cast<float>((std::max)(0.0, (std::min)(rawDeltaTimeInSecond, 0.25)));
		LARGE_INTEGER frameStart = {};
		LARGE_INTEGER afterWait = {};
		LARGE_INTEGER afterRender = {};
		LARGE_INTEGER afterPresent = {};
		perfStats.BeginFrame(frameStart);
		const double preFrameGapMs = perfStats.MillisecondsBetween(perfStats.lastFrameEnd, frameStart);
		TraceGameLoopDiagnosticPhase("Main.beforeFenceWait");
		WaitForPreviousFrame(IsSceneFramePipeliningEnabled()
			? D3D12FrameWaitPolicy::ReuseFrameSlot
			: D3D12FrameWaitPolicy::PreviousSubmission);
		TraceGameLoopDiagnosticPhase("Main.afterFenceWait");
		QueryPerformanceCounter(&afterWait);
		if (IsDirect3DDeviceRemoved()) {
			continue;
		}
		RenderOneFrame(deltaTimeInSecond);
		QueryPerformanceCounter(&afterRender);
		TraceGameLoopDiagnosticPhase("Main.beforePresent");
		LARGE_INTEGER presentCallBegin{},presentCallEnd{};
		if (traceReviewPresent) QueryPerformanceCounter(&presentCallBegin);
		const bool presented=Direct3DSwapBuffers();
		if (traceReviewPresent) QueryPerformanceCounter(&presentCallEnd);
		SceneNotifyPresented(presented);
		TraceGameLoopDiagnosticPhase("Main.afterPresent");
		QueryPerformanceCounter(&afterPresent);
		LARGE_INTEGER frameEnd = {};
		const double frameCapMs = ApplyFrameCapDelay(perfStats, frameStart, afterPresent, frameEnd);
		const double waitMs = perfStats.MillisecondsBetween(frameStart, afterWait);
		const double renderMs = perfStats.MillisecondsBetween(afterWait, afterRender);
		const double presentMs = perfStats.MillisecondsBetween(afterRender, afterPresent);
		perfStats.EndFrame(hwnd,
			DebugSetting_PerfTitle(),
			DebugSetting_PerfFrameLog(),
			DebugSetting_PerfLogEveryFrame(),
			DebugSetting_PerfFrameBreakdown(),
			static_cast<double>(DebugSetting_PerfIntervalSeconds()),
			frameEnd,
			waitMs,
			renderMs,
			presentMs,
			frameCapMs);
		if (traceReviewPresent) {
			printf("[MainFrameBufferPresent] frame=%llu presentMs=%.6f presented=%d\n",
				static_cast<unsigned long long>(perfStats.totalFrames),
				perfStats.MillisecondsBetween(presentCallBegin,presentCallEnd),presented?1:0);
		}
		if (traceLegionPresent) {
			printf("[LegionPresent] frame=%llu qpc=%lld waitMs=%.6f renderMs=%.6f presentMs=%.6f capMs=%.6f presented=%u\n",
				static_cast<unsigned long long>(perfStats.totalFrames),afterPresent.QuadPart,waitMs,renderMs,presentMs,frameCapMs,presented?1u:0u);
		}
		longRunDiag.EndFrame(perfStats.totalFrames,
			frameEnd,
			perfStats.lastFrameMs,
			waitMs,
			renderMs,
			presentMs,
			frameCapMs,
			preFrameGapMs,
			messagePump);
	}
	CleanUpScene();
	DebugUiShutdownAfterGpuIdle();
	CleanUpDirect3D12();
	if (highResolutionTimerRequested) {
		timeEndPeriod(1);
	}
	return applicationExitCode;
}
