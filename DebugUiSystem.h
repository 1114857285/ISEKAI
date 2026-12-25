/*
Interview Review Notes / 面接レビュー注釈
JP: 人間向けデバッグ UI と AI デモ HUD の層です。表示は観測用で、AI の安全境界とは分離します。
EN: Human debug UI and AI demo HUD layer. Display is for observation and remains separated from AI safety boundaries.
Focus: debug UI and AI demo HUD.
*/

#pragma once

#include "DebugUiTypes.h"

#include <Windows.h>
#include <d3d12.h>
#include <cstdint>
#include <string>
#include <vector>

bool InitializeDebugUiSystem(HWND hwnd);
bool DebugUiHandleWin32Message(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void DebugUiBeginFrame();
void DebugUiRenderFrame(ID3D12GraphicsCommandList* commandList, const DebugUiFrameData& data);
void DebugUiShutdownAfterGpuIdle();
bool DebugUiIsEnabled();
bool DebugUiHasRenderOutput();
bool DebugUiIsVisible();
bool DebugUiWantsCaptureInput();
void DebugUiSetVisible(bool visible);
void DebugUiToggleVisible();
void DebugUiSuppressAllOverlaysForFrames(int frameCount);
void DebugUiSetEditorModeEnabled(bool enabled);
DebugEditorViewportInputState DebugUiGetEditorViewportInputState();
bool DebugUiIsEditorViewportBlockedByUi();
bool DebugUiConsumePrimitiveSpawnRequest(PrimitiveMeshKind* outKind);
bool DebugUiConsumeEditorPrimitiveCreateRequest(DebugEditorPrimitiveCreateRequest* outRequest);
bool DebugUiConsumeEditorEntityUpdateRequest(DebugEditorEntityUpdateRequest* outRequest);
bool DebugUiConsumeEditorEditCommandRequest(DebugEditorEditCommandRequest* outRequest);
bool DebugUiConsumeEditorLevelCommandRequest(DebugEditorLevelCommandRequest* outRequest);
DebugTerrainBrushSettings DebugUiGetTerrainBrushSettings();
bool DebugUiConsumeTerrainCommandRequest(DebugTerrainCommandRequest* outRequest);
bool DebugUiIsEditorModeEnabled();
bool DebugUiConsumeCombatTrainingResetRequest();
bool DebugUiConsumeCombatDataReloadRequest();
bool DebugUiConsumeArenaRosterRequest(DebugArenaRosterRequest* outRequest);
void DebugUiSetArenaRosterStatus(const char* status);
bool DebugUiConsumePlayerKillRequest();
bool DebugUiConsumePlayerRespawnRequest();
bool DebugUiConsumePlayerCombatArtSlotRequest(DebugPlayerCombatArtSlotRequest* outRequest);
bool DebugUiConsumeVfxTestRequest(DebugVfxTestRequest* outRequest);
void DebugUiQueueVfxGraphTest(const std::string& graphPath);
EcsCombatFeedbackSettings DebugUiGetCombatFeedbackSettings();
bool DebugUiConsumeRenderDebugRequest();
bool DebugUiConsumeRenderDebugUnfreezeRequest();
uint32_t DebugUiGetEditorSelectedEntityId();
size_t DebugUiGetEditorSelectedEntityCount();
std::vector<uint32_t> DebugUiGetEditorSelectedEntityIds();
void DebugUiSetEditorSelectedEntityId(uint32_t entityId);
void DebugUiSetEditorSelectedEntityIds(const std::vector<uint32_t>& entityIds, uint32_t primaryEntityId = 0);
void DebugUiToggleEditorSelectedEntityId(uint32_t entityId);
void DebugUiSetEditorSelectionMarquee(bool active, const DirectX::XMFLOAT2& start, const DirectX::XMFLOAT2& end);
DebugEditorGizmoSettings DebugUiGetEditorGizmoSettings();
DebugEditorObjCompoundColliderPreviewSettings DebugUiGetEditorObjCompoundColliderPreviewSettings();
const char* DebugEditorPrefabIdFor(DebugEditorActorType actorType, PrimitiveMeshKind kind);
bool DebugEditorResolvePrefabId(const std::string& prefabId, DebugEditorActorType* outActorType, PrimitiveMeshKind* outKind);
bool DebugEditorResolvePrefabModelPath(const std::string& prefabId, std::string* outModelPath);
void DebugUiRequestEditorPrefabReload();
bool DebugUiConsumePhysicsImpulseRequest(float* outStrength);
bool DebugUiGetPhysicsForceState(float* outStrength);
