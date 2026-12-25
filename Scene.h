/*
Interview Review Notes / 面接レビュー注釈
JP: ゲームシーン統合層です。描画、入力、物理、AI Runtime、Editor デモを一つの実行ループに接続します。
EN: Scene orchestration layer. It connects rendering, input, physics, AI Runtime, and editor demos in the runtime loop.
Focus: scene orchestration and AI/editor integration.
*/

#pragma once
#include <cstddef>
#include <Windows.h>

struct SceneLongRunStats {
	size_t renderSubmissions = 0;
	size_t gltfSubmissions = 0;
	size_t staticPbrSubmissions = 0;
	size_t staticWorldInstances = 0;
	size_t staticWorldBatches = 0;
	size_t staticWorldChunks = 0;
	size_t gltfRuntimeEntries = 0;
	size_t ecsAliveEntities = 0;
	size_t ecsRenderables = 0;
	size_t ecsStressAgents = 0;
	size_t ecsAnimationPlayers = 0;
	size_t ecsAnimationStates = 0;
	size_t ecsCharacterIk = 0;
	size_t pendingPhysicsEvents = 0;
};

void InitScene(int inWidth, int inHeight);
void SceneSetMainWindow(HWND hwnd);
void ResizeScene(int inWidth, int inHeight);
void SceneAccumulateRawMouseDelta(long deltaX, long deltaY);
void SceneAccumulateMouseWheelDelta(short wheelDelta);
void SceneResetRawMouseInput();
void SceneQueueTestWorldKeyPress(unsigned int virtualKey);
void TraceGameLoopDiagnosticPhase(const char* phase);
bool IsSceneFramePipeliningEnabled();
void RenderOneFrame(float inDeltaTime);
void SceneNotifyPresented(bool presented);
SceneLongRunStats GetSceneLongRunStats();
void CleanUpScene();
