/*
Interview Review Notes / 面接レビュー注釈
JP: 人間向けデバッグ UI と AI デモ HUD の層です。表示は観測用で、AI の安全境界とは分離します。
EN: Human debug UI and AI demo HUD layer. Display is for observation and remains separated from AI safety boundaries.
Focus: debug UI and AI demo HUD.
AI_NAV: AI_NAV_DEBUG_UI AI_NAV_IMGUI AI_NAV_CUBERIG_PANEL AI_NAV_EDITOR_UI
*/

#include "DebugUiTypes.h"
#include "DebugUiSystem.h"
#include "GameplayCloth.h"

#include "DebugRuntimeSettings.h"
#include "CubeRigLibraryCatalog.h"
#include "Direct3D12.h"
#include "GpuResourceManager.h"
#include "IsekaiSandboxRuntime.h"
#include "RuntimeEnvironment.h"
#include "ThirdParty/imgui/imgui.h"
#include "ThirdParty/imgui/imgui_impl_dx12.h"
#include "ThirdParty/imgui/imgui_impl_win32.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
	enum class DebugUiPage {
		Overview,
		Editor,
		Gameplay,
		Arena,
		SceneTools,
		AnimationIk,
		Renderer,
		Ecs,
		Physics,
		SceneQuery,
		Resources,
		Settings,
		Input
	};

	struct DebugUiTexturePreview {
		std::string path;
		ID3D12Resource* texture = nullptr;
		D3D12_CPU_DESCRIPTOR_HANDLE cpu = {};
		D3D12_GPU_DESCRIPTOR_HANDLE gpu = {};
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		bool requested = false;
		bool ready = false;
		bool failed = false;
	};

	struct DebugVfxPreviewHistoryItem {
		std::string graphPath;
		std::string label;
		std::string source;
		uint64_t serial = 0;
	};

	struct DebugUiState {
		bool enabled = false;
		bool initialized = false;
		bool fpsOverlay = false;
		bool visible = true;
		bool showDemo = false;
		HWND hwnd = nullptr;
		bool loggedDescriptorOverflow = false;
		DebugUiPage selectedPage = DebugUiPage::Overview;
		ID3D12DescriptorHeap* srvHeap = nullptr;
		UINT descriptorSize = 0;
		UINT descriptorCount = 0;
		std::vector<bool> descriptorUsed;
		D3D12_CPU_DESCRIPTOR_HANDLE cpuBase = {};
		D3D12_GPU_DESCRIPTOR_HANDLE gpuBase = {};
		bool primitiveSpawnRequested = false;
		PrimitiveMeshKind primitiveSpawnKind = PrimitiveMeshKind::Cube;
		bool physicsImpulseRequested = false;
		float physicsImpulseStrength = 8.0f;
		bool physicsForceActive = false;
		float physicsForceStrength = 35.0f;
		bool editorMode = false;
		bool editorWindowVisible = false;
		bool editorPaletteVisible = false;
		bool editorInspectorVisible = true;
		bool editorOutlinerVisible = false;
		bool editorLegacyPanelVisible = false;
		bool editorLevelBrowserVisible = false;
		bool editorValidationVisible = false;
		bool editorAssetBrowserVisible = false;
		std::vector<std::string> editorLevelFiles;
		uint32_t editorInspectorNameEntityId = 0;
		char editorInspectorName[128] = {};
		char editorOutlinerSearch[64] = {};
		char editorModelSearch[96] = {};
		bool editorOutlinerGroupByType = false;
		bool editorOutlinerShowCodeActors = true;
		std::string editorPrefabId = "primitive.cube";
		std::string editorModelPath;
		DebugEditorActorType editorActorType = DebugEditorActorType::Primitive;
		PrimitiveMeshKind editorKind = PrimitiveMeshKind::Cube;
		DirectX::XMFLOAT3 editorPosition = { 0.0f, 0.5f, 3.0f };
		DirectX::XMFLOAT3 editorScale = { 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT4 editorColor = { 0.72f, 0.78f, 0.82f, 1.0f };
		float editorRoughness = 0.75f;
		float editorMetallic = 0.0f;
		std::string editorBaseColorTexturePath;
		std::string editorNormalTexturePath;
		std::string editorRoughnessTexturePath;
		std::string editorMetallicTexturePath;
		std::string editorAoTexturePath;
		std::string editorEmissiveTexturePath;
		float editorTextureTiling = 1.0f;
		PhysicsColliderRole editorRole = PhysicsColliderRole::Wall;
		PhysicsMaterialId editorMaterial = PhysicsMaterialId::StaticWorld;
		DirectX::XMFLOAT3 editorOpenOffset = { 0.0f, 1.8f, 0.0f };
		DirectX::XMFLOAT3 editorDestination = { 0.0f, 0.0f, 6.0f };
		DirectX::XMFLOAT3 editorPingPongAxis = { 1.0f, 0.0f, 0.0f };
		float editorPingPongAmplitude = 2.0f;
		float editorPingPongSpeed = 0.75f;
		DirectX::XMFLOAT3 editorLightColor = { 1.0f, 0.72f, 0.42f };
		float editorLightRadius = 8.0f;
		float editorLightIntensity = 24.0f;
		bool editorLightEnabled = true;
		bool editorLightCastShadows = false;
		bool editorAddCollider = true;
		EcsColliderShape editorColliderShape = EcsColliderShape::Box;
		bool editorDynamicBody = false;
		bool editorTrigger = false;
		bool editorCreateRequested = false;
		DebugEditorPrimitiveCreateRequest editorCreateRequest = {};
		uint32_t editorSelectedEntityId = 0;
		std::vector<uint32_t> editorSelectedEntityIds;
		std::vector<uint32_t> editorOutlinerExpandEntityIds;
		DebugEditorGizmoSettings editorGizmo = {};
		DebugEditorObjCompoundColliderPreviewSettings editorObjCompoundColliderPreview = {};
		bool editorSelectionMarqueeActive = false;
		DirectX::XMFLOAT2 editorSelectionMarqueeStart = { 0.0f, 0.0f };
		DirectX::XMFLOAT2 editorSelectionMarqueeEnd = { 0.0f, 0.0f };
		bool editorEntityUpdateRequested = false;
		DebugEditorEntityUpdateRequest editorEntityUpdateRequest = {};
		bool editorEditCommandRequested = false;
		DebugEditorEditCommandRequest editorEditCommandRequest = {};
		bool editorLevelCommandRequested = false;
		DebugEditorLevelCommandRequest editorLevelCommandRequest = {};
		char editorLevelName[64] = "Level_A";
		DebugTerrainBrushSettings terrainBrush = {};
		bool terrainCommandRequested = false;
		DebugTerrainCommandRequest terrainCommandRequest = {};
		EcsCombatFeedbackSettings combatFeedbackSettings = {};
		bool combatTrainingResetRequested = false;
		bool combatDataReloadRequested = false;
		std::array<int, kDebugArenaRosterArchetypeCount> arenaAllyCounts = { 2, 1, 1, 1, 1, 1 };
		std::array<int, kDebugArenaRosterArchetypeCount> arenaEnemyCounts = { 2, 1, 1, 1, 1, 1 };
		DebugArenaBattleMode arenaBattleMode = DebugArenaBattleMode::Encounter;
		bool arenaRosterRequested = false;
		DebugArenaRosterRequest arenaRosterRequest = {};
		std::string arenaRosterStatus;
		float combatHitboxEditorFps = 30.0f;
		bool combatHitboxEditorConfirmSave = false;
		std::string combatHitboxEditorStatus;
		std::string combatHitboxEditorSnippet;
		bool playerKillRequested = false;
		bool playerRespawnRequested = false;
		bool playerCombatArtSlotRequested = false;
		DebugPlayerCombatArtSlotRequest playerCombatArtSlotRequest = {};
		bool renderDebugRequested = false;
		bool renderDebugUnfreezeRequested = false;
		int suppressAllOverlaysFrames = 0;
		bool vfxTestRequested = false;
		DebugVfxTestRequest vfxTestRequest = {};
		bool vfxImportSummaryValid = false;
		VfxImportDirectorySummary vfxImportSummary = {};
		std::string selectedImportedVfxGraphPath;
		bool editableVfxValid = false;
		bool editableVfxDirty = false;
		std::string editableVfxGraphPath;
		std::string editableVfxDraftPath;
		std::string editableVfxStatus;
		VfxSystemDesc editableVfxGraph = {};
		VfxSystemDesc editableVfxOriginalGraph = {};
		VfxImportReport editableVfxReport = {};
		VfxImportReport editableVfxOriginalReport = {};
		std::vector<VfxSystemDesc> editableVfxUndoStack;
		std::vector<VfxSystemDesc> editableVfxRedoStack;
		char editableVfxCopyPath[260] = {};
		bool vfxPreviewMode = false;
		bool vfxPreviewSavedSettingsValid = false;
		DebugRuntimeSettings vfxPreviewSavedSettings = {};
		std::vector<DebugVfxPreviewHistoryItem> vfxPreviewHistory;
		int vfxPreviewHistorySelected = -1;
		bool vfxPreviewAutoReplay = false;
		bool vfxPreviewAutoReplayPaused = false;
		float vfxPreviewAutoReplayIntervalSeconds = 1.35f;
		float vfxPreviewAutoReplayAccumulator = 0.0f;
		float vfxPreviewAutoReplayHoldSeconds = 0.0f;
		uint64_t vfxPreviewHistorySerial = 0;
		bool lastFrameMouseOverControl = false;
		bool lastFrameKeyboardFocus = false;
		std::vector<DebugUiTexturePreview> texturePreviews;
	};

	DebugUiState gDebugUi;

	const char* PhysicsEventTypeName(EcsPhysicsEvent::Type type);
	const char* PhysicsColliderRoleName(PhysicsColliderRole role);
	bool GetDebugUiClientToRenderTargetScale(float& outScaleX, float& outScaleY);

	const char* DebugTerrainBrushModeName(DebugTerrainBrushMode mode) {
		switch (mode) {
		case DebugTerrainBrushMode::Raise: return "Raise";
		case DebugTerrainBrushMode::Lower: return "Lower";
		case DebugTerrainBrushMode::Smooth: return "Smooth";
		case DebugTerrainBrushMode::Flatten: return "Flatten";
		case DebugTerrainBrushMode::Paint: return "Paint";
		case DebugTerrainBrushMode::Foliage: return "Foliage";
		default: return "Unknown";
		}
	}

	const char* DebugTerrainBrushFalloffName(DebugTerrainBrushFalloff falloff) {
		switch (falloff) {
		case DebugTerrainBrushFalloff::Soft: return "Soft";
		case DebugTerrainBrushFalloff::Hard: return "Hard";
		default: return "Unknown";
		}
	}

	const char* EcsColliderShapeName(EcsColliderShape shape) {
		switch (shape) {
		case EcsColliderShape::Box: return "Box";
		case EcsColliderShape::Sphere: return "Sphere";
		case EcsColliderShape::Capsule: return "Capsule";
		case EcsColliderShape::Mesh: return "Mesh";
		case EcsColliderShape::None:
		default: return "None";
		}
	}

	void DebugUiAllocSrvDescriptor(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* outCpu, D3D12_GPU_DESCRIPTOR_HANDLE* outGpu) {
		DebugUiState* state = info ? static_cast<DebugUiState*>(info->UserData) : nullptr;
		if (!state || !outCpu || !outGpu) {
			return;
		}
		for (UINT i = 0; i < state->descriptorCount; ++i) {
			if (state->descriptorUsed[i]) {
				continue;
			}
			state->descriptorUsed[i] = true;
			outCpu->ptr = state->cpuBase.ptr + static_cast<SIZE_T>(i) * state->descriptorSize;
			outGpu->ptr = state->gpuBase.ptr + static_cast<UINT64>(i) * state->descriptorSize;
			return;
		}
		if (!state->loggedDescriptorOverflow) {
			printf("[DebugUI] ImGui SRV descriptor heap exhausted. Increase DX12_IMGUI_DESCRIPTOR_COUNT.\n");
			state->loggedDescriptorOverflow = true;
		}
		outCpu->ptr = 0;
		outGpu->ptr = 0;
	}

	void DebugUiFreeSrvDescriptor(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
		DebugUiState* state = info ? static_cast<DebugUiState*>(info->UserData) : nullptr;
		if (!state || state->descriptorSize == 0 || cpu.ptr < state->cpuBase.ptr) {
			return;
		}
		const UINT index = static_cast<UINT>((cpu.ptr - state->cpuBase.ptr) / state->descriptorSize);
		if (index < state->descriptorCount) {
			state->descriptorUsed[index] = false;
		}
	}

	void ApplyDebugUiStyle() {
		ImGuiStyle& style = ImGui::GetStyle();
		style.WindowRounding = 6.0f;
		style.FrameRounding = 4.0f;
		style.GrabRounding = 4.0f;
		style.WindowBorderSize = 1.0f;
		style.FrameBorderSize = 0.0f;
		ImVec4* colors = style.Colors;
		colors[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.07f, 0.08f, 0.88f);
		colors[ImGuiCol_TitleBg] = ImVec4(0.12f, 0.14f, 0.16f, 1.0f);
		colors[ImGuiCol_TitleBgActive] = ImVec4(0.18f, 0.24f, 0.26f, 1.0f);
		colors[ImGuiCol_Button] = ImVec4(0.20f, 0.32f, 0.34f, 1.0f);
		colors[ImGuiCol_ButtonHovered] = ImVec4(0.27f, 0.43f, 0.45f, 1.0f);
		colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.52f, 0.55f, 1.0f);
		colors[ImGuiCol_Header] = ImVec4(0.17f, 0.29f, 0.31f, 1.0f);
		colors[ImGuiCol_HeaderHovered] = ImVec4(0.23f, 0.39f, 0.42f, 1.0f);
		colors[ImGuiCol_HeaderActive] = ImVec4(0.20f, 0.48f, 0.52f, 1.0f);
	}

	void DrawPerformancePanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const float frameMs = data.deltaTime > 0.0f ? data.deltaTime * 1000.0f : 0.0f;
		const float fps = data.deltaTime > 0.0f ? 1.0f / data.deltaTime : 0.0f;
		ImGui::Text("Frame %.3f ms | %.1f FPS", frameMs, fps);
		ImGui::Text("Submissions %zu | glTF runtimes %zu", data.renderSubmissionCount, data.gltfRuntimeEntryCount);
		const PrimitiveRendererStats& primitiveStats = data.primitiveStats;
		ImGui::Text("Primitive visible %zu/%zu | draws %zu | instanced %zu items | instance %.1f KB",
			primitiveStats.visibleSubmissions,
			primitiveStats.submissions,
			primitiveStats.drawCalls,
			primitiveStats.instancedItems,
			static_cast<float>(primitiveStats.instanceBufferBytes) / 1024.0f);
		if (!data.battlefieldVisualMode.empty()) {
			ImGui::Text("BattlefieldVisual %s | visible soldiers %u/%u | frustum culled %u | parts %u | instances %u",
				data.battlefieldVisualMode.c_str(),
				data.battlefieldSoldierCount,
				data.battlefieldFrustumTestedSoldierCount,
				data.battlefieldFrustumCulledSoldierCount,
				data.battlefieldVisualPartCount,
				data.battlefieldInstanceCount);
			ImGui::Text("BattlefieldVisual build %.3f ms | upload %.3f ms | main draws %u | shadow draws %u | legacy child %u | render submissions %u",
				data.battlefieldVisualBuildMs,
				data.battlefieldInstanceUploadMs,
				data.battlefieldVisualDrawCallsMain,
				data.battlefieldVisualDrawCallsShadow,
				data.battlefieldLegacyVisualChildCount,
				data.battlefieldRenderSceneSubmissionCount);
			ImGui::Text("BattlefieldTactic tactics %u | squads %u | backline %u",
				data.battlefieldTacticCount,
				data.battlefieldSquadCount,
				data.battlefieldBacklineCount);
			ImGui::Text("Arrow visuals flying %u | embedded FIFO %u/5000",
				data.projectileFlyingArrowCount,
				data.projectileEmbeddedArrowCount);
			if (!data.battlefieldSquads.empty()) {
				uint32_t armyAlive[2] = {};
				uint32_t armyDead[2] = {};
				for (const EcsBattlefieldSquadRuntime& squad : data.battlefieldSquads) {
					if (squad.armyId < 2u) {
						armyAlive[squad.armyId] += squad.aliveCount;
						armyDead[squad.armyId] += squad.deadCount;
					}
				}
				ImGui::Text("Battlefield armies A0 %u alive/%u dead | A1 %u alive/%u dead",
					armyAlive[0], armyDead[0], armyAlive[1], armyDead[1]);
				if (ImGui::TreeNode("Battlefield squad pressure")) {
					auto stateName = [](EcsBattlefieldSquadState state) -> const char* {
						switch (state) {
						case EcsBattlefieldSquadState::Advancing: return "Advancing";
						case EcsBattlefieldSquadState::Engaged: return "Engaged";
						case EcsBattlefieldSquadState::Pressing: return "Pressing";
						case EcsBattlefieldSquadState::UnderPressure: return "UnderPressure";
						case EcsBattlefieldSquadState::BacklineThreatened: return "BacklineThreatened";
						case EcsBattlefieldSquadState::Wavering: return "Wavering";
						case EcsBattlefieldSquadState::FallingBack: return "FallingBack";
						case EcsBattlefieldSquadState::Rallying: return "Rallying";
						default: return "Unknown";
						}
					};
					for (const EcsBattlefieldSquadRuntime& squad : data.battlefieldSquads) {
						ImGui::Text("A%u S%02u %-18s alive %u dead %u wounded %u medics %u eliteMedics %u | morale %.2f->%.2f cohesion %.2f casualties %.2f pressure %.2f contact %u nearby %u backThreat %u medicThreat %u",
							squad.armyId,
							squad.squadId,
							stateName(squad.state),
							squad.aliveCount,
							squad.deadCount,
							squad.woundedCount,
							squad.aliveSupportCount,
							squad.aliveEliteSupportCount,
							squad.morale,
							squad.moraleTarget,
							squad.formationCohesion,
							squad.casualtyRatio,
							squad.pressureScore,
							squad.contactCount,
							squad.nearbyEnemyCount,
							squad.backlineThreatCount,
							squad.medicThreatCount);
					}
					ImGui::TreePop();
				}
			}
		}
		if (data.renderGraphBarrierBatchingEnabled) {
			ImGui::Text("RenderGraph passes %zu | resources %zu | barriers %zu -> batches %zu",
				data.renderGraphPassCount,
				data.renderGraphResourceCount,
				data.renderGraphBarrierCount,
				data.renderGraphBarrierBatchCount);
		}
		else {
			ImGui::Text("RenderGraph passes %zu | resources %zu | barriers %zu | batching off",
				data.renderGraphPassCount,
				data.renderGraphResourceCount,
				data.renderGraphBarrierCount);
		}
		ImGui::Text("StateCache %s | PrimitiveInstancing %s | PaletteInstancing %s",
			data.renderStateCacheEnabled ? "on" : "off",
			settings.primitiveInstancing ? "on" : "off",
			data.paletteInstancingEnabled ? "on" : "off");
		ImGui::Separator();
		ImGui::Checkbox("Profile mode", &settings.profileMode);
		ImGui::SameLine();
		ImGui::Checkbox("Console pass log", &settings.profileConsoleLog);
		ImGui::SameLine();
		ImGui::Checkbox("Deep render breakdown", &settings.perfRenderBreakdown);
		ImGui::SliderFloat("Profile interval seconds", &settings.perfIntervalSeconds, 0.1f, 10.0f, "%.1f");
		settings.perfIntervalSeconds = (std::max)(0.1f, (std::min)(settings.perfIntervalSeconds, 60.0f));
		ImGui::TextDisabled("Profile mode samples RenderGraph/pass timings for ImGui without spamming the console. Console pass log opt-in prints [PerfPass].");
		if (!data.scenePerfValid) {
			ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "Waiting for first profile interval...");
			return;
		}
		ImGui::Text("Graph %.3f ms | pass sum %.3f ms | overhead %.3f ms | frames %u",
			data.scenePerfGraphMs,
			data.scenePerfPassSumMs,
			data.scenePerfGraphOverheadMs,
			data.scenePerfSampleFrames);
		std::vector<DebugPerfPassEntry> sorted = data.scenePerfPasses;
		std::sort(sorted.begin(), sorted.end(),
			[](const DebugPerfPassEntry& a, const DebugPerfPassEntry& b) {
				return a.averageMs > b.averageMs;
			});
		if (ImGui::BeginTable("PerfPassTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			ImGui::TableSetupColumn("Pass");
			ImGui::TableSetupColumn("Avg ms");
			ImGui::TableSetupColumn("Budget %");
			ImGui::TableHeadersRow();
			for (const DebugPerfPassEntry& entry : sorted) {
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(entry.name.c_str());
				ImGui::TableSetColumnIndex(1);
				ImGui::Text("%.3f", entry.averageMs);
				ImGui::TableSetColumnIndex(2);
				ImGui::Text("%.1f%%", entry.budgetPercent);
			}
			ImGui::EndTable();
		}
	}

	void DrawStartupOnlyFlag(const char* label, const wchar_t* envName, bool defaultValue) {
		ImGui::BulletText("%s: %s (restart required)",
			label,
			GetEnvironmentFlag(envName, defaultValue) ? "on" : "off");
	}

	void DrawStartupOnlyNote(const char* label, const char* note) {
		ImGui::BulletText("%s: %s", label, note);
	}

	const char* AnimationStateName(int state) {
		switch (static_cast<EcsAnimationState>(state)) {
		case EcsAnimationState::Idle:
			return "Idle";
		case EcsAnimationState::Walk:
			return "Walk";
		case EcsAnimationState::Run:
			return "Run";
		case EcsAnimationState::Jump:
			return "Jump";
		case EcsAnimationState::Fall:
			return "Fall";
		case EcsAnimationState::Land:
			return "Land";
		case EcsAnimationState::Interact:
			return "Interact";
		case EcsAnimationState::Custom:
			return "Custom";
		default:
			return "Unknown";
		}
	}

	void ResetManualIkOffsets(DebugRuntimeSettings& settings) {
		std::fill_n(settings.ikManualHeadOffset, 3, 0.0f);
		std::fill_n(settings.ikManualChestOffset, 3, 0.0f);
		std::fill_n(settings.ikManualHipsOffset, 3, 0.0f);
		std::fill_n(settings.ikManualLeftArmOffset, 3, 0.0f);
		std::fill_n(settings.ikManualRightArmOffset, 3, 0.0f);
		std::fill_n(settings.ikManualLeftLegOffset, 3, 0.0f);
		std::fill_n(settings.ikManualRightLegOffset, 3, 0.0f);
	}

	void ApplyManualIkDemoPose(DebugRuntimeSettings& settings) {
		settings.ikEnabled = true;
		settings.ikManualManipulator = true;
		settings.ikManualAffectsAllGltf = true;
		settings.ikManualStrength = 1.0f;
		ResetManualIkOffsets(settings);
		settings.ikManualHeadOffset[0] = 0.20f;
		settings.ikManualHeadOffset[1] = 0.10f;
		settings.ikManualLeftArmOffset[0] = -0.35f;
		settings.ikManualLeftArmOffset[1] = 0.25f;
		settings.ikManualRightArmOffset[0] = 0.35f;
		settings.ikManualRightArmOffset[1] = 0.25f;
		settings.ikManualLeftLegOffset[0] = -0.12f;
		settings.ikManualLeftLegOffset[2] = 0.18f;
		settings.ikManualRightLegOffset[0] = 0.12f;
		settings.ikManualRightLegOffset[2] = -0.18f;
	}

	void DrawManualIkOffsetSlider(const char* label, float* values) {
		ImGui::DragFloat3(label, values, 0.01f, -3.0f, 3.0f, "%.2f");
	}

	void DrawDebugSettingsPanel() {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		ImGui::TextWrapped("Runtime-safe toggles are controlled here. Device creation, model loading, and demo scene selection stay startup-only for stability.");
		ImGui::Separator();
		ImGui::Text("Runtime toggles");
		ImGui::Checkbox("Render state cache", &settings.renderStateCache);
		ImGui::Checkbox("Profile mode", &settings.profileMode);
		ImGui::SameLine();
		ImGui::Checkbox("Profile console log", &settings.profileConsoleLog);
		ImGui::Checkbox("Window title FPS", &settings.perfTitle);
		ImGui::Checkbox("Frame timing log", &settings.perfFrameLog);
		ImGui::Checkbox("Frame timing every frame", &settings.perfLogEveryFrame);
		ImGui::Checkbox("Frame wait/render/present breakdown", &settings.perfFrameBreakdown);
		ImGui::SliderFloat("Perf log interval seconds", &settings.perfIntervalSeconds, 0.1f, 10.0f, "%.1f");
		settings.perfIntervalSeconds = (std::max)(0.1f, (std::min)(settings.perfIntervalSeconds, 60.0f));
		ImGui::SliderFloat("Frame cap FPS (0 = uncapped)", &settings.frameCapFps, 0.0f, 300.0f, "%.0f");
		settings.frameCapFps = (std::max)(0.0f, (std::min)(settings.frameCapFps, 1000.0f));
		ImGui::Checkbox("Perf render breakdown", &settings.perfRenderBreakdown);
		ImGui::Checkbox("Perf pass log", &settings.perfPassLog);
		ImGui::Checkbox("ECS log", &settings.ecsLog);
		ImGui::Checkbox("glTF batch audit", &settings.gltfBatchAudit);
		ImGui::Checkbox("glTF palette instancing", &settings.gltfPaletteInstancing);
		ImGui::Checkbox("glTF palette instancing log", &settings.gltfPaletteInstancingLog);
		ImGui::Checkbox("glTF alpha palette instancing (experimental)", &settings.gltfPaletteInstancedAlpha);
		ImGui::Checkbox("glTF alpha LOD", &settings.gltfAlphaLod);
		ImGui::SameLine();
		ImGui::DragFloat("Alpha LOD distance", &settings.gltfAlphaLodDistance, 0.5f, 0.0f, 1000.0f, "%.1f");
		settings.gltfAlphaLodDistance = (std::max)(0.0f, (std::min)(settings.gltfAlphaLodDistance, 1000.0f));
		ImGui::Checkbox("glTF shadow palette cache", &settings.gltfShadowPaletteCache);
		ImGui::Checkbox("glTF material bind cache", &settings.gltfMaterialBindCache);
		ImGui::Separator();
		ImGui::Text("Animation");
		ImGui::Checkbox("Track smoothed delta (speed-safe)", &settings.animationDeltaSmoothing);
		ImGui::TextWrapped("Playback speed uses real clamped delta. Pose cache FPS only controls sampling granularity.");
		ImGui::SliderFloat("Pose cache FPS", &settings.animationPoseCacheFps, 0.0f, 120.0f, "%.0f");
		ImGui::SliderFloat("Max animation delta", &settings.animationMaxDeltaSeconds, 0.001f, 0.200f, "%.3f");
		ImGui::SliderFloat("Delta damping", &settings.animationDeltaDamping, 0.0f, 60.0f, "%.1f");
		settings.animationPoseCacheFps = (std::max)(0.0f, (std::min)(settings.animationPoseCacheFps, 240.0f));
		settings.animationMaxDeltaSeconds = (std::max)(0.001f, (std::min)(settings.animationMaxDeltaSeconds, 0.5f));
		settings.animationDeltaDamping = (std::max)(0.0f, (std::min)(settings.animationDeltaDamping, 120.0f));
		ImGui::Checkbox("Animation state log", &settings.animationStateLog);
		ImGui::Separator();
		ImGui::Text("IK");
		ImGui::Checkbox("IK runtime", &settings.ikEnabled);
		ImGui::Checkbox("IK log", &settings.ikLog);
		if (ImGui::Checkbox("Manual visible IK manipulator", &settings.ikManualManipulator) && settings.ikManualManipulator) {
			settings.ikEnabled = true;
		}
		ImGui::Checkbox("Manual IK affects all glTF", &settings.ikManualAffectsAllGltf);
		ImGui::SliderFloat("Manual IK strength", &settings.ikManualStrength, 0.0f, 4.0f, "%.2f");
		settings.ikManualStrength = (std::max)(0.0f, (std::min)(settings.ikManualStrength, 8.0f));
		if (ImGui::Button("Stable 60Hz animation")) {
			settings.animationDeltaSmoothing = false;
			settings.animationPoseCacheFps = 60.0f;
			settings.animationMaxDeltaSeconds = 0.05f;
			settings.animationDeltaDamping = 18.0f;
		}
		ImGui::SameLine();
		if (ImGui::Button("Raw animation sampling")) {
			settings.animationDeltaSmoothing = false;
			settings.animationPoseCacheFps = 0.0f;
		}
		ImGui::SameLine();
		if (ImGui::Button("Quiet logs")) {
			settings.perfRenderBreakdown = false;
			settings.perfFrameLog = false;
			settings.perfLogEveryFrame = false;
			settings.perfFrameBreakdown = false;
			settings.perfPassLog = false;
			settings.ecsLog = false;
			settings.gltfBatchAudit = false;
			settings.gltfPaletteInstancingLog = false;
			settings.animationStateLog = false;
			settings.ikLog = false;
		}
		ImGui::Separator();
		ImGui::Checkbox("Show startup-only settings", &settings.showStartupOnlySettings);
		if (settings.showStartupOnlySettings) {
			DrawStartupOnlyFlag("ImGui system (DX12_IMGUI)", L"DX12_IMGUI", false);
			DrawStartupOnlyFlag("ImGui initial visibility", L"DX12_IMGUI_VISIBLE", true);
			DrawStartupOnlyFlag("Gameplay demo", L"DX12_GAMEPLAY_DEMO", false);
			DrawStartupOnlyFlag("ECS stress test", L"DX12_ECS_STRESS_TEST", false);
			DrawStartupOnlyFlag("D3D12 debug layer", L"DX12_D3D12_DEBUG_LAYER", true);
			DrawStartupOnlyFlag("DRED", L"DX12_DRED", true);
			DrawStartupOnlyNote("Model paths", "DX12_RENDER_MODEL / DX12_GLTF_MODEL require reload");
			DrawStartupOnlyNote("Stress composition", "target/count/model weights require scene respawn");
		}
	}

	const char* RagdollPoseProfileName(int profile) {
		switch (profile) {
		case 1:
			return "ForwardFall";
		case 2:
			return "BackFall";
		case 3:
			return "LeftFall";
		case 4:
			return "RightFall";
		case 5:
			return "HeavyLaunch";
		case 6:
			return "Collapse";
		case 0:
		default:
			return "Auto";
		}
	}

	void DrawEcsPanel(const DebugUiFrameData& data) {
		const EcsWorldStats& stats = data.ecsStats;
		ImGui::Text("Entities %zu | transforms %zu | renderables %zu", stats.aliveEntities, stats.transforms, stats.renderables);
		ImGui::Text("cameras %zu | rigidBodies %zu | colliders %zu", stats.cameras, stats.rigidBodies, stats.colliders);
		ImGui::Text("characters %zu | interactables %zu | queries %zu | abilities %zu",
			stats.physicsCharacters,
			stats.interactables,
			stats.interactionQueries,
			stats.abilities);
		ImGui::Text("ragdolls %zu | active %zu | settled %zu | advanced %zu",
			stats.ragdolls,
			stats.activeRagdolls,
			stats.settledRagdolls,
			stats.advancedRagdolls);
		DebugRuntimeSettings& runtimeSettings = GetDebugRuntimeSettings();
		const char* ragdollProfileItems[] = {
			"Auto",
			"ForwardFall",
			"BackFall",
			"LeftFall",
			"RightFall",
			"HeavyLaunch",
			"Collapse"
		};
		runtimeSettings.ragdollPoseProfile = (std::max)(0, (std::min)(runtimeSettings.ragdollPoseProfile, static_cast<int>(_countof(ragdollProfileItems)) - 1));
		ImGui::SetNextItemWidth(180.0f);
		ImGui::Combo("Ragdoll pose profile", &runtimeSettings.ragdollPoseProfile, ragdollProfileItems, static_cast<int>(_countof(ragdollProfileItems)));
		ImGui::SameLine();
		ImGui::Checkbox("PhysicsAsset preview", &runtimeSettings.ragdollDrawAssetPreview);
		if (stats.activeRagdolls > 0) {
			ImGui::Text("first ragdoll profile %s | settle %.2f | impact %.2f",
				RagdollPoseProfileName(stats.firstActiveRagdollProfile),
				stats.firstActiveRagdollSettle,
				stats.firstActiveRagdollImpact);
		}
		ImGui::TextDisabled("ragdoll asset preview bodies %zu | constraints %zu",
			stats.ragdollAssetBodyCount,
			stats.ragdollAssetConstraintCount);
		ImGui::Text("pingPongMotions %zu | stressAgents %zu | pendingPhysicsEvents %zu",
			stats.pingPongMotions,
			stats.stressAgents,
			stats.pendingPhysicsEvents);
		ImGui::Text("animation players %zu | states %zu | IK rigs %zu | character IK %zu",
			stats.animationPlayers,
			stats.animationStates,
			stats.ikRigs,
			stats.characterIk);
		ImGui::Text("animation clip sets %zu", stats.animationClipSets);
		if (ImGui::TreeNode("Last scheduler profile")) {
			for (const EcsSystemProfileEntry& entry : data.ecsProfiles) {
				ImGui::Text("%s / %s: %.3f ms",
					EcsSystemPhaseName(entry.phase),
					entry.name ? entry.name : "<unnamed>",
					entry.lastMilliseconds);
			}
			ImGui::TreePop();
		}
	}

	void DrawAnimationIkPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		auto& inspect=CubeRigLibrary::Preview();
		if (ImGui::CollapsingHeader("CubeRig / Animation asset library",ImGuiTreeNodeFlags_DefaultOpen)) {
			const auto& entries=CubeRigLibrary::Catalog();
			static ImGuiTextFilter filter;
			filter.Draw("Filter by pack or motion");
			ImGui::Text("%zu motions | local character / visual only",entries.size());
			if (ImGui::BeginChild("CubeRigAssetList",ImVec2(0,135),true)) {
				for (size_t i=0;i<entries.size();++i) {
					if (!filter.PassFilter(entries[i].id.c_str())) continue;
					if (ImGui::Selectable(entries[i].id.c_str(),inspect.selection==static_cast<int>(i))) {
						inspect.selection=static_cast<int>(i); inspect.seconds=0; inspect.playing=true; inspect.error.clear();
					}
				}
			}
			ImGui::EndChild();
			if (inspect.selection>=0 && static_cast<size_t>(inspect.selection)<entries.size()) {
				const auto& e=entries[inspect.selection];
				ImGui::TextUnformatted(e.id.c_str());
				if (ImGui::SliderFloat("Source time",&inspect.seconds,0,e.duration,"%.3f s")) inspect.playing=false;
				if (ImGui::Button(inspect.playing?"Pause":"Play")) {
					if (!inspect.playing&&inspect.seconds>=e.duration) inspect.seconds=0;
					inspect.playing=!inspect.playing;
				}
				ImGui::SameLine(); if (ImGui::Button("Return to gameplay pose")) inspect={};
				if (inspect.playing) {
					inspect.seconds+=ImGui::GetIO().DeltaTime;
					if (inspect.seconds>=e.duration) {
						inspect.seconds=e.looping?std::fmod(inspect.seconds,e.duration):e.duration;
						inspect.playing=e.looping;
					}
				}
			}
			if (!inspect.error.empty()) ImGui::TextWrapped("%s",inspect.error.c_str());
		} else inspect={};
		ImGui::Text("IK runtime: %s", data.ikRuntimeEnabled ? "enabled" : "disabled");
		ImGui::Checkbox("IK runtime##AnimationPanel", &settings.ikEnabled);
		const char* forceStateItems[] = {
			"None",
			"Idle",
			"Walk",
			"Run",
			"Jump",
			"Fall",
			"Land",
			"Interact",
			"Custom"
		};
		int forceStateIndex = settings.animationForceState + 1;
		if (forceStateIndex < 0 || forceStateIndex >= static_cast<int>(_countof(forceStateItems))) {
			forceStateIndex = 0;
		}
		if (ImGui::Combo("Force state##AnimationPanel", &forceStateIndex, forceStateItems, static_cast<int>(_countof(forceStateItems)))) {
			settings.animationForceState = forceStateIndex - 1;
		}
		const int clipCount = data.animationRuntimeClipCount;
		auto wideEnvToText = [](const wchar_t* name) {
			const std::wstring value = GetEnvironmentPath(name);
			if (value.empty()) {
				return std::string("<unset>");
			}
			std::string text;
			text.reserve(value.size());
			for (wchar_t ch : value) {
				text.push_back(ch >= 32 && ch < 127 ? static_cast<char>(ch) : '?');
			}
			return text;
		};
		ImGui::SeparatorText("Animation Clip Test Bench");
		ImGui::TextDisabled("Primary model: %s", data.animationPrimaryModelPath.empty() ? "<not initialized>" : data.animationPrimaryModelPath.c_str());
		const std::string animationDir = wideEnvToText(L"DX12_PLAYER_GLTF_ANIMATION_DIR");
		ImGui::TextDisabled("Animation dir: %s", animationDir == "<unset>" ? "<default Res/Model/Gltf/characters>" : animationDir.c_str());
		ImGui::TextDisabled("Animation file: %s", wideEnvToText(L"DX12_PLAYER_GLTF_ANIMATION").c_str());
		ImGui::TextDisabled("Fallback file: %s", wideEnvToText(L"DX12_GLTF_ANIMATION").c_str());
		if (clipCount > 0) {
			int forceClipIndex = settings.animationForceClip + 1;
			if (forceClipIndex < 0 || forceClipIndex > clipCount) {
				forceClipIndex = 0;
			}
			std::string preview = forceClipIndex == 0
				? std::string("Auto / State Machine")
				: (std::string("#") + std::to_string(forceClipIndex - 1) + " " +
					(forceClipIndex - 1 < static_cast<int>(data.animationRuntimeClipNames.size())
						? data.animationRuntimeClipNames[forceClipIndex - 1]
						: std::string("Clip")));
			if (ImGui::BeginCombo("Force clip##AnimationPanel", preview.c_str())) {
				if (ImGui::Selectable("Auto / State Machine", forceClipIndex == 0)) {
					settings.animationForceClip = -1;
					settings.animationResetTime = true;
				}
				for (int clipIndex = 0; clipIndex < clipCount; ++clipIndex) {
					const std::string label = std::string("#") + std::to_string(clipIndex) + " " +
						(clipIndex < static_cast<int>(data.animationRuntimeClipNames.size())
							? data.animationRuntimeClipNames[clipIndex]
							: std::string("Clip"));
					if (ImGui::Selectable(label.c_str(), settings.animationForceClip == clipIndex)) {
						settings.animationForceClip = clipIndex;
						settings.animationResetTime = true;
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if (ImGui::Button("Reset time##AnimationPanel")) {
				settings.animationResetTime = true;
			}
			if (ImGui::Button("Prev clip##AnimationPanel")) {
				settings.animationForceClip = settings.animationForceClip <= 0 ? clipCount - 1 : settings.animationForceClip - 1;
				settings.animationResetTime = true;
				settings.animationPause = false;
			}
			ImGui::SameLine();
			if (ImGui::Button("Next clip##AnimationPanel")) {
				settings.animationForceClip = settings.animationForceClip < 0 ? 0 : (settings.animationForceClip + 1) % clipCount;
				settings.animationResetTime = true;
				settings.animationPause = false;
			}
			ImGui::SameLine();
			if (ImGui::Button(settings.animationPause ? "Play##AnimationPanel" : "Pause##AnimationPanel")) {
				settings.animationPause = !settings.animationPause;
			}
			ImGui::SameLine();
			if (ImGui::Button("Auto state##AnimationPanel")) {
				settings.animationForceClip = -1;
				settings.animationResetTime = true;
				settings.animationPause = false;
			}
			ImGui::TextDisabled("Clip Test Bench: click a clip below to bypass the state machine and test imported GLB animation directly.");
			const float clipListHeight = (std::min)(180.0f, 28.0f + static_cast<float>(clipCount) * ImGui::GetFrameHeightWithSpacing());
			if (ImGui::BeginChild("ClipTestBench##AnimationPanel", ImVec2(0.0f, clipListHeight), true)) {
				for (int clipIndex = 0; clipIndex < clipCount; ++clipIndex) {
					ImGui::PushID(clipIndex);
					const bool selected = settings.animationForceClip == clipIndex;
					const std::string clipName = clipIndex < static_cast<int>(data.animationRuntimeClipNames.size())
						? data.animationRuntimeClipNames[clipIndex]
						: std::string("Clip");
					const std::string label = (selected ? std::string("> #") : std::string("  #")) +
						std::to_string(clipIndex) + " " + clipName;
					if (ImGui::Selectable(label.c_str(), selected)) {
						settings.animationForceClip = clipIndex;
						settings.animationResetTime = true;
						settings.animationPause = false;
					}
					if (ImGui::IsItemHovered()) {
						ImGui::SetTooltip("Force runtime clip #%d and reset time. Use this to validate animation-only GLB imports.", clipIndex);
					}
					ImGui::PopID();
				}
			}
			ImGui::EndChild();
			ImGui::TextDisabled("Runtime clips: %d. Force clip is for testing imported clips and bypasses state clip binding only.", clipCount);
		}
		else {
			ImGui::TextDisabled("Runtime clips: 0 means no animation clip was appended to the current Primary model.");
			ImGui::TextDisabled("Put animation-only GLB/GLTF files in the characters folder, or set DX12_PLAYER_GLTF_ANIMATION_DIR.");
			ImGui::TextDisabled("If env paths above are correct, check console for '[Cgltf] External animation clip skipped/failed'.");
			if (ImGui::BeginChild("ClipTestBenchEmpty##AnimationPanel", ImVec2(0.0f, 56.0f), true)) {
				ImGui::TextDisabled("No imported runtime clips yet.");
				ImGui::TextDisabled("Rebuild/restart is required after changing startup environment variables.");
			}
			ImGui::EndChild();
		}
		ImGui::Separator();
		ImGui::Text("Character material / hair");
		ImGui::Checkbox("Hair secondary motion##AnimationPanel", &settings.gltfHairSecondaryMotion);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(96.0f);
		ImGui::DragFloat("Strength##HairSecondary", &settings.gltfHairSecondaryStrength, 0.002f, 0.0f, 0.25f, "%.3f");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(96.0f);
		ImGui::DragFloat("Frequency##HairSecondary", &settings.gltfHairSecondaryFrequency, 0.05f, 0.0f, 12.0f, "%.2f");
		settings.gltfHairSecondaryStrength = (std::max)(0.0f, (std::min)(settings.gltfHairSecondaryStrength, 0.25f));
		settings.gltfHairSecondaryFrequency = (std::max)(0.0f, (std::min)(settings.gltfHairSecondaryFrequency, 12.0f));
		ImGui::Checkbox("Outfit cloth secondary##AnimationPanel", &settings.gltfClothSecondaryMotion);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(96.0f);
		ImGui::DragFloat("Strength##OutfitClothSecondary", &settings.gltfClothSecondaryStrength, 0.002f, 0.0f, 0.30f, "%.3f");
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("Velocity##OutfitClothSecondary", &settings.gltfClothSecondaryVelocityInfluence, 0.05f, 0.0f, 8.0f, "%.2f");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("Sway##OutfitClothSecondary", &settings.gltfClothSecondarySwayInfluence, 0.05f, 0.0f, 8.0f, "%.2f");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat("Max angle##OutfitClothSecondary", &settings.gltfClothSecondaryMaxAngle, 0.01f, 0.0f, 1.0f, "%.2f");
		settings.gltfClothSecondaryStrength = (std::max)(0.0f, (std::min)(settings.gltfClothSecondaryStrength, 0.30f));
		settings.gltfClothSecondaryVelocityInfluence = (std::max)(0.0f, (std::min)(settings.gltfClothSecondaryVelocityInfluence, 8.0f));
		settings.gltfClothSecondarySwayInfluence = (std::max)(0.0f, (std::min)(settings.gltfClothSecondarySwayInfluence, 8.0f));
		settings.gltfClothSecondaryMaxAngle = (std::max)(0.0f, (std::min)(settings.gltfClothSecondaryMaxAngle, 1.0f));
		ImGui::TextDisabled("Character high profile is startup-time: hair anisotropy/scatter + skin wrap/SSS use DX12_GLTF_HAIR_* / DX12_GLTF_SKIN_*.");
		if (data.animationStateValid) {
			ImGui::Text("State: %s -> %s | target %s",
				AnimationStateName(data.animationPreviousState),
				AnimationStateName(data.animationState),
				AnimationStateName(data.animationTargetState));
			ImGui::Text("Clip: previous %d '%s' -> current %d '%s'",
				data.animationPreviousClipIndex,
				data.animationPreviousClipHint.empty() ? "<fallback>" : data.animationPreviousClipHint.c_str(),
				data.animationClipIndex,
				data.animationCurrentClipHint.empty() ? "<fallback>" : data.animationCurrentClipHint.c_str());
			ImGui::Text("stateTime %.3f | normalized %.3f | playbackSpeed %.3f",
				data.animationStateTime,
				data.animationNormalizedTime,
				data.animationPlaybackSpeed);
			ImGui::Text("blend %.2f | transition %.3f / %.3f | previousTime %.3f",
				data.animationBlendWeight,
				data.animationTransitionElapsed,
				data.animationTransitionDuration,
				data.animationPreviousStateTime);
			ImGui::SeparatorText("Root Motion");
			ImGui::Checkbox("Root motion##AnimationPanel", &settings.rootMotion);
			ImGui::SameLine();
			ImGui::Checkbox("Remove from pose##RootMotion", &settings.rootMotionRemoveFromPose);
			ImGui::SameLine();
			ImGui::Checkbox("Lock Y##RootMotion", &settings.rootMotionLockY);
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Scale##RootMotion", &settings.rootMotionScale, 0.01f, 0.0f, 8.0f, "%.2f");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(140.0f);
			ImGui::DragFloat("Min distance##RootMotion", &settings.rootMotionMinDistance, 0.0001f, 0.0f, 1.0f, "%.5f");
			settings.rootMotionScale = (std::max)(0.0f, (std::min)(settings.rootMotionScale, 8.0f));
			settings.rootMotionMinDistance = (std::max)(0.0f, (std::min)(settings.rootMotionMinDistance, 1.0f));
			ImGui::Text("Runtime: %s | remove pose %s | clip %d | t %.3f | dist %.4f",
				data.animationRootMotionActive ? "active" : "idle",
				data.animationRootMotionRemoveFromPose ? "yes" : "no",
				data.animationRootMotionClip,
				data.animationRootMotionTime,
				data.animationRootMotionDistance);
			ImGui::Text("Transition debug: switched %s | transition %s | expected remove %s | guard %s",
				data.animationStateChangedThisFrame ? "yes" : "no",
				data.animationTransitionActive ? "yes" : "no",
				data.animationRootMotionPoseExpected ? "yes" : "no",
				data.animationRootMotionTransitionGuard ? "yes" : "no");
			ImGui::Text("Root motion sources: current %s w %.2f | previous %s w %.2f",
				data.animationRootMotionCurrentSource ? "yes" : "no",
				data.animationRootMotionCurrentWeight,
				data.animationRootMotionPreviousSource ? "yes" : "no",
				data.animationRootMotionPreviousWeight);
			if (data.animationRootMotionPoseExpected && !data.animationRootMotionRemoveFromPose) {
				ImGui::TextColored(ImVec4(1.0f, 0.32f, 0.18f, 1.0f),
					"Root motion warning: transition expects pose removal but renderer flag is off.");
			}
			ImGui::Text("Delta local (%.4f, %.4f, %.4f) | world (%.4f, %.4f, %.4f)",
				data.animationRootMotionDeltaLocal.x,
				data.animationRootMotionDeltaLocal.y,
				data.animationRootMotionDeltaLocal.z,
				data.animationRootMotionDeltaWorld.x,
				data.animationRootMotionDeltaWorld.y,
				data.animationRootMotionDeltaWorld.z);
		}
		else {
			ImGui::Text("State: unavailable");
		}
		ImGui::Text("Player IK component: %s", data.playerIkComponent ? "yes" : "no");
		if (data.playerIkComponent) {
			ImGui::Text("Foot IK %s | LookAt IK %s | blocks palette %s",
				data.playerFootIkEnabled ? "on" : "off",
				data.playerLookAtIkEnabled ? "on" : "off",
				data.playerIkBlocksSharedPalette ? "yes" : "no");
			ImGui::Text("Weights: foot %.2f | look %.2f",
				data.playerFootIkWeight,
				data.playerLookAtIkWeight);
		}
		ImGui::Separator();
		ImGui::Text("Manual IK Manipulator");
		if (ImGui::Checkbox("Enable visible manual offsets", &settings.ikManualManipulator) && settings.ikManualManipulator) {
			settings.ikEnabled = true;
		}
		ImGui::SameLine();
		if (ImGui::Button("Demo pose")) {
			ApplyManualIkDemoPose(settings);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset offsets")) {
			ResetManualIkOffsets(settings);
		}
		ImGui::Checkbox("Affect all visible glTF", &settings.ikManualAffectsAllGltf);
		ImGui::SliderFloat("Strength##ManualIK", &settings.ikManualStrength, 0.0f, 4.0f, "%.2f");
		settings.ikManualStrength = (std::max)(0.0f, (std::min)(settings.ikManualStrength, 8.0f));
		DrawManualIkOffsetSlider("Head offset", settings.ikManualHeadOffset);
		DrawManualIkOffsetSlider("Chest offset", settings.ikManualChestOffset);
		DrawManualIkOffsetSlider("Hips offset", settings.ikManualHipsOffset);
		DrawManualIkOffsetSlider("Left arm offset", settings.ikManualLeftArmOffset);
		DrawManualIkOffsetSlider("Right arm offset", settings.ikManualRightArmOffset);
		DrawManualIkOffsetSlider("Left leg offset", settings.ikManualLeftLegOffset);
		DrawManualIkOffsetSlider("Right leg offset", settings.ikManualRightLegOffset);
		ImGui::TextWrapped("These controls directly perturb matching bone palette rows before upload, so they show a visible IK-style pose override even before physics raycasts are ready.");
	}

	void DrawPhysicsPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const PhysicsWorldStats& stats = data.physicsStats;

		if (ImGui::CollapsingHeader("Backend / Body Roles", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Text("Backend %s | characters %zu | bodies %zu | static boxes %zu",
				stats.backendName ? stats.backendName : "<none>",
				stats.characters,
				stats.bodies,
				stats.staticBoxes);
			ImGui::Text("Backend status: real=%s fallback=%s | %s",
				stats.realBackend ? "yes" : "no",
				stats.fallbackActive ? "yes" : "no",
				stats.backendStatus ? stats.backendStatus : "<none>");
			ImGui::Text("fixed %.1f Hz | substeps %u | dropped %.4fs",
				stats.fixedHz,
				stats.lastSubsteps,
				stats.droppedAccumulatedTime);
			ImGui::Text("render interpolation %s | alpha %.3f",
				data.physicsRenderInterpolationEnabled ? "on" : "off",
				data.physicsRenderInterpolationAlpha);
			ImGui::Text("roles ground=%zu wall=%zu trigger=%zu character=%zu kinematic=%zu dynamicPlaceholder=%zu",
				stats.groundBodies,
				stats.wallBodies,
				stats.triggerBodies,
				stats.characterCapsules,
				stats.kinematicBodies,
				stats.dynamicPlaceholderBodies);
			ImGui::Text("dynamic active=%zu sleeping=%zu",
				stats.dynamicActiveBodies,
				stats.dynamicSleepingBodies);
			if (ImGui::TreeNode("Collision layers / materials")) {
				for (size_t i = 0; i < stats.collisionLayerBodyCounts.size(); ++i) {
					const size_t count = stats.collisionLayerBodyCounts[i];
					if (count == 0) {
						continue;
					}
					ImGui::Text("layer %-16s bodies=%zu",
						PhysicsCollisionLayerName(static_cast<PhysicsCollisionLayer>(i)),
						count);
				}
				for (size_t i = 0; i < stats.materialBodyCounts.size(); ++i) {
					const size_t count = stats.materialBodyCounts[i];
					if (count == 0) {
						continue;
					}
					ImGui::Text("material %-14s bodies=%zu",
						PhysicsMaterialName(static_cast<PhysicsMaterialId>(i)),
						count);
				}
				ImGui::TreePop();
			}
			ImGui::TextWrapped("Support rule: Ground bodies drive step-up and ground snap. Kinematic/Wall tops may provide a provisional vertical contact so the capsule does not bounce, but they will not pull the character onto edges like true Ground.");
		}

		if (ImGui::CollapsingHeader("Character Controller", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Text("steps %llu | moves %llu | contacts %llu",
				static_cast<unsigned long long>(stats.simulationSteps),
				static_cast<unsigned long long>(stats.characterMoves),
				static_cast<unsigned long long>(stats.characterContacts));
			ImGui::Text("CharacterVirtual %s | count %zu | ground %s | maxHits %s",
				stats.characterVirtualActive ? "active" : "inactive",
				stats.characterVirtualCount,
				stats.characterGroundState ? stats.characterGroundState : "None",
				stats.maxHitsExceeded ? "yes" : "no");
			ImGui::Text("ground owner %llu | ground velocity (%.2f, %.2f, %.2f)",
				static_cast<unsigned long long>(stats.groundOwnerKey),
				stats.groundVelocity.x,
				stats.groundVelocity.y,
				stats.groundVelocity.z);
			ImGui::Text("grounded %s | last collision %s | contacts this frame %u",
				stats.lastCharacterGrounded ? "yes" : "no",
				stats.lastCollisionRole ? stats.lastCollisionRole : "None",
				stats.lastFrameContacts);
			ImGui::Text("y %.3f | groundY %.3f | vy %.3f",
				stats.lastCharacterY,
				stats.lastCharacterGroundY,
				stats.lastCharacterVelocityY);
			ImGui::Text("stepHeight %.3f | steppedUp %s | skin %.3f",
				stats.lastCharacterStepHeight,
				stats.lastCharacterSteppedUp ? "yes" : "no",
				stats.lastSweepSkinWidth);
		}

		if (ImGui::CollapsingHeader("Scene Queries / Sweep", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Text("terrain submitted=%s | bodies=%zu | samples=%u | spacing %.3f",
				stats.terrainSubmitted ? "yes" : "no",
				stats.terrainBodies,
				stats.terrainSampleCount,
				stats.terrainSpacing);
			ImGui::Text("queries ray=%llu overlap=%llu sweep=%llu hits=%llu | lastFrameHits %u",
				static_cast<unsigned long long>(stats.raycastQueries),
				static_cast<unsigned long long>(stats.overlapQueries),
				static_cast<unsigned long long>(stats.sweepQueries),
				static_cast<unsigned long long>(stats.sceneQueryHits),
				stats.lastFrameQueryHits);
			ImGui::Text("sweep hits=%llu | penetration resolves=%llu",
				static_cast<unsigned long long>(stats.sweepHits),
				static_cast<unsigned long long>(stats.penetrationResolves));
			ImGui::Text("last role=%s | dist %.3f | startPen=%s",
				stats.lastSweepRole ? stats.lastSweepRole : "None",
				stats.lastSweepDistance,
				stats.lastSweepStartPenetrating ? "yes" : "no");
			ImGui::Text("last normal (%.2f, %.2f, %.2f)",
				stats.lastSweepNormal.x,
				stats.lastSweepNormal.y,
				stats.lastSweepNormal.z);
		}

		if (ImGui::CollapsingHeader("Forces / Impulses", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Text("impulse requests=%llu applied=%llu misses=%llu",
				static_cast<unsigned long long>(stats.impulseRequests),
				static_cast<unsigned long long>(stats.impulseApplied),
				static_cast<unsigned long long>(stats.impulseMisses));
			ImGui::Text("last owner=%llu status=%s impulse=(%.2f, %.2f, %.2f)",
				static_cast<unsigned long long>(stats.lastImpulseOwnerKey),
				stats.lastImpulseStatus ? stats.lastImpulseStatus : "None",
				stats.lastImpulse.x,
				stats.lastImpulse.y,
				stats.lastImpulse.z);
			ImGui::SetNextItemWidth(140.0f);
			ImGui::DragFloat("Impulse strength", &gDebugUi.physicsImpulseStrength, 0.25f, 0.0f, 80.0f, "%.1f");
			if (ImGui::Button("Kick nearest dynamic body")) {
				gDebugUi.physicsImpulseRequested = true;
			}
			ImGui::SameLine();
			ImGui::TextDisabled("Uses player/camera forward and PhysicsWorld::ApplyImpulse.");
			if (gDebugUi.physicsImpulseRequested) {
				ImGui::TextDisabled("Queued impulse %.1f", gDebugUi.physicsImpulseStrength);
			}
			ImGui::Separator();
			ImGui::Text("force requests=%llu applied=%llu misses=%llu",
				static_cast<unsigned long long>(stats.forceRequests),
				static_cast<unsigned long long>(stats.forceApplied),
				static_cast<unsigned long long>(stats.forceMisses));
			ImGui::Text("last owner=%llu status=%s force=(%.2f, %.2f, %.2f)",
				static_cast<unsigned long long>(stats.lastForceOwnerKey),
				stats.lastForceStatus ? stats.lastForceStatus : "None",
				stats.lastForce.x,
				stats.lastForce.y,
				stats.lastForce.z);
			ImGui::SetNextItemWidth(140.0f);
			ImGui::DragFloat("Force strength", &gDebugUi.physicsForceStrength, 0.5f, 0.0f, 400.0f, "%.1f");
			ImGui::Checkbox("Hold force on nearest dynamic body", &gDebugUi.physicsForceActive);
			ImGui::TextDisabled("Continuous force uses PhysicsWorld::ApplyForce each frame while enabled.");
		}

		if (ImGui::CollapsingHeader("Events", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Text("ECS physics events this frame %zu | contact B/E %zu/%zu | trigger E/S/X %zu/%zu/%zu",
				data.ecsStats.pendingPhysicsEvents,
				data.ecsStats.contactBeginEvents,
				data.ecsStats.contactEndEvents,
				data.ecsStats.triggerEnterEvents,
				data.ecsStats.triggerStayEvents,
				data.ecsStats.triggerExitEvents);
			if (data.physicsEventHistory.empty()) {
				ImGui::TextDisabled("No physics events yet. Walk into a trigger volume to populate this list.");
			}
			else {
				ImGui::TextDisabled("Newest first");
				const size_t maxRows = data.physicsEventHistory.size();
				for (size_t i = 0; i < maxRows; ++i) {
					const EcsPhysicsEvent& event = data.physicsEventHistory[maxRows - i - 1];
					ImGui::Text("#%llu %-12s a=%u b=%u p=(%.2f, %.2f, %.2f) n=(%.1f, %.1f, %.1f) label=%s",
						static_cast<unsigned long long>(event.sequence),
						PhysicsEventTypeName(event.type),
						event.a.id,
						event.b.id,
						event.point.x,
						event.point.y,
						event.point.z,
						event.normal.x,
						event.normal.y,
						event.normal.z,
						event.label.empty() ? "<none>" : event.label.c_str());
				}
			}
		}

		if (ImGui::CollapsingHeader("Runtime Controls", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::Checkbox("Physics DebugDraw category", &settings.debugDrawPhysics);
			ImGui::Checkbox("Physics test zoo", &settings.physicsTestZoo);
			ImGui::SameLine();
			ImGui::TextDisabled("runtime toggle affects next level spawn");
			ImGui::Checkbox("Fixed step", &settings.physicsFixedStep);
			ImGui::SameLine();
			ImGui::Checkbox("Render interpolation", &settings.physicsRenderInterpolation);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragFloat("Hz", &settings.physicsFixedHz, 1.0f, 10.0f, 240.0f, "%.0f");
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragInt("Max substeps", &settings.physicsMaxSubsteps, 1.0f, 1, 16);
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Max accumulated", &settings.physicsMaxAccumulatedSeconds, 0.01f, 0.02f, 2.0f, "%.2f");
			ImGui::Checkbox("CharacterVirtual", &settings.physicsCharacterVirtual);
			ImGui::SameLine();
			ImGui::Checkbox("Inner body", &settings.physicsCharacterInnerBody);
			ImGui::SetNextItemWidth(110.0f);
			ImGui::DragFloat("Max slope deg", &settings.playerMaxSlopeDeg, 1.0f, 0.0f, 89.0f, "%.0f");
			ImGui::SetNextItemWidth(110.0f);
			ImGui::DragFloat("Push strength", &settings.playerPushStrength, 10.0f, 0.0f, 5000.0f, "%.0f");
			const char* backendItems[] = {
				"KinematicFallback",
				"JoltStub (unlinked fallback)",
				"Jolt (real backend if compiled, otherwise fallback)"
			};
			int backendIndex = static_cast<int>(settings.physicsBackend);
			if (ImGui::Combo("Physics backend", &backendIndex, backendItems, static_cast<int>(_countof(backendItems)))) {
				if (backendIndex < 0) {
					backendIndex = 0;
				}
				if (backendIndex >= static_cast<int>(_countof(backendItems))) {
					backendIndex = static_cast<int>(_countof(backendItems)) - 1;
				}
				settings.physicsBackend = static_cast<PhysicsBackendPreference>(backendIndex);
				settings.physicsJoltStub = settings.physicsBackend != PhysicsBackendPreference::KinematicFallback;
			}
			ImGui::TextDisabled("Backend changes apply next frame. Real Jolt auto-enables when ThirdParty/JoltPhysics/Jolt/Jolt.h is vendored and source-compiled.");
			ImGui::Checkbox("Physics debug log", &settings.physicsDebugLog);
			ImGui::TextWrapped("Fallback backend consumes explicit body/shape/role descriptions. Trigger bodies never block movement.");
		}
	}

	const char* GameplayEventTypeName(EcsGameplayEvent::Type type) {
		switch (type) {
		case EcsGameplayEvent::Type::InteractionRequested:
			return "Requested";
		case EcsGameplayEvent::Type::InteractionPerformed:
			return "Performed";
		case EcsGameplayEvent::Type::InteractionBlocked:
			return "Blocked";
		case EcsGameplayEvent::Type::CombatActionStarted:
			return "Action";
		case EcsGameplayEvent::Type::CombatHit:
			return "Hit";
		case EcsGameplayEvent::Type::CombatDamage:
			return "Damage";
		case EcsGameplayEvent::Type::CombatDamageIgnored:
			return "DamageIgnored";
		case EcsGameplayEvent::Type::CombatDeath:
			return "Death";
		case EcsGameplayEvent::Type::EncounterStarted:
			return "EncounterStart";
		case EcsGameplayEvent::Type::EncounterCompleted:
			return "EncounterClear";
		case EcsGameplayEvent::Type::LevelObjectiveChanged:
			return "Objective";
		case EcsGameplayEvent::Type::LevelCompleted:
			return "LevelClear";
		case EcsGameplayEvent::Type::PlayerDefeated:
			return "Defeated";
		case EcsGameplayEvent::Type::PlayerRespawned:
			return "Respawn";
		default:
			return "Unknown";
		}
	}

	const char* CombatActionUiName(EcsCombatActionId action) {
		switch (action) {
		case EcsCombatActionId::Light1: return "Light1";
		case EcsCombatActionId::Light2: return "Light2";
		case EcsCombatActionId::Light3: return "Light3";
		case EcsCombatActionId::Light4: return "Light4";
		case EcsCombatActionId::Heavy: return "Heavy";
		case EcsCombatActionId::Dodge: return "Dodge";
		case EcsCombatActionId::EnemyAttack: return "EnemyAttack";
		case EcsCombatActionId::EnemySweep: return "EnemySweep";
		case EcsCombatActionId::EnemyPunch: return "EnemyPunch";
		case EcsCombatActionId::EnemyJumpAttack: return "EnemyJumpAttack";
		case EcsCombatActionId::EnemyShoot: return "EnemyShoot";
		case EcsCombatActionId::HitReact: return "HitReact";
		case EcsCombatActionId::Dead: return "Dead";
		default: return "None";
		}
	}

	std::string TrimCombatLine(const std::string& text) {
		size_t begin = 0;
		while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) {
			++begin;
		}
		size_t end = text.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
			--end;
		}
		return text.substr(begin, end - begin);
	}

	std::string CombatFirstToken(const std::string& line) {
		std::istringstream input(TrimCombatLine(line));
		std::string token;
		input >> token;
		return token;
	}

	float ClampCombatEditorFloat(float value, float fallback, float minValue, float maxValue) {
		if (!std::isfinite(value)) {
			return fallback;
		}
		return (std::max)(minValue, (std::min)(value, maxValue));
	}

	int CombatSecondsToFrame(float seconds, float fps) {
		fps = ClampCombatEditorFloat(fps, 30.0f, 1.0f, 240.0f);
		return (std::max)(0, static_cast<int>(std::round(seconds * fps)));
	}

	float CombatFrameToSeconds(int frame, float fps) {
		fps = ClampCombatEditorFloat(fps, 30.0f, 1.0f, 240.0f);
		return static_cast<float>((std::max)(0, frame)) / fps;
	}

	float ClampCombat01(float value) {
		return ClampCombatEditorFloat(value, 0.0f, 0.0f, 1.0f);
	}

	bool IsCombatEditorActionLive(const DebugUiFrameData& data, const DebugRuntimeSettings& runtime) {
		return data.combatAction == runtime.combatHitboxOverrideAction &&
			data.combatAction != static_cast<int>(EcsCombatActionId::None) &&
			data.combatActionDuration > 0.0f;
	}

	float CombatEditorTimelineDuration(const DebugUiFrameData& data, const DebugRuntimeSettings& runtime) {
		float duration = IsCombatEditorActionLive(data, runtime) ? data.combatActionDuration : 0.0f;
		duration = (std::max)(duration, runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive);
		duration = (std::max)(duration, runtime.combatHitboxOverrideCancelEnd);
		duration = (std::max)(duration, runtime.combatHitboxOverrideCommittedMoveEnd);
		const int keyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
		for (int key = 0; key < keyCount; ++key) {
			duration = (std::max)(duration, runtime.combatCollisionPoseKeyTime[key]);
		}
		return ClampCombatEditorFloat(duration + 0.001f, 1.0f, 0.10f, 10.0f);
	}

	float CombatEditorCurrentTime(const DebugUiFrameData& data, const DebugRuntimeSettings& runtime) {
		if (!IsCombatEditorActionLive(data, runtime)) {
			return -1.0f;
		}
		return ClampCombatEditorFloat(data.combatActionTime, 0.0f, 0.0f, (std::max)(0.001f, data.combatActionDuration));
	}

	void DrawCombatEditorTimingTimeline(const DebugUiFrameData& data, const DebugRuntimeSettings& runtime, float fps) {
		const float duration = CombatEditorTimelineDuration(data, runtime);
		const float currentTime = CombatEditorCurrentTime(data, runtime);
		const int totalFrames = CombatSecondsToFrame(duration, fps);
		const int currentFrame = currentTime >= 0.0f ? CombatSecondsToFrame(currentTime, fps) : -1;
		const bool hitActive = currentTime >= runtime.combatHitboxOverrideStartup &&
			currentTime <= runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive &&
			currentTime >= 0.0f;

		if (currentFrame >= 0) {
			ImGui::Text("Visual timing: %.3fs / %d frames | current frame %d", duration, totalFrames, currentFrame);
		}
		else {
			ImGui::Text("Visual timing: %.3fs / %d frames", duration, totalFrames);
		}
		if (hitActive) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.18f, 1.0f), "ACTIVE HITBOX");
		}

		const float width = (std::max)(360.0f, ImGui::GetContentRegionAvail().x);
		const float height = 86.0f;
		const ImVec2 topLeft = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##CombatTimingTimeline", ImVec2(width, height));
		ImDrawList* draw = ImGui::GetWindowDrawList();

		const float barY = topLeft.y + 22.0f;
		const float barH = 20.0f;
		const float textY = barY + barH + 6.0f;
		const auto timeToX = [&](float seconds) {
			return topLeft.x + ClampCombat01(seconds / duration) * width;
		};

		draw->AddRectFilled(ImVec2(topLeft.x, topLeft.y), ImVec2(topLeft.x + width, topLeft.y + height), IM_COL32(18, 22, 26, 180), 4.0f);
		draw->AddRect(ImVec2(topLeft.x, barY), ImVec2(topLeft.x + width, barY + barH), IM_COL32(120, 130, 140, 190));

		const float startupEnd = (std::min)(duration, (std::max)(0.0f, runtime.combatHitboxOverrideStartup));
		const float activeEnd = (std::min)(duration, startupEnd + (std::max)(0.0f, runtime.combatHitboxOverrideActive));
		const float cancelStart = (std::min)(duration, (std::max)(0.0f, runtime.combatHitboxOverrideCancelStart));
		const float cancelEnd = (std::min)(duration, (std::max)(cancelStart, runtime.combatHitboxOverrideCancelEnd));
		const float moveEnd = (std::min)(duration, (std::max)(0.0f, runtime.combatHitboxOverrideCommittedMoveEnd));

		draw->AddRectFilled(ImVec2(timeToX(0.0f), barY), ImVec2(timeToX(startupEnd), barY + barH), IM_COL32(76, 84, 96, 210));
		draw->AddRectFilled(ImVec2(timeToX(startupEnd), barY), ImVec2(timeToX(activeEnd), barY + barH), IM_COL32(225, 72, 42, 230));
		draw->AddRectFilled(ImVec2(timeToX(activeEnd), barY), ImVec2(timeToX(duration), barY + barH), IM_COL32(48, 58, 72, 210));
		draw->AddRectFilled(ImVec2(timeToX(cancelStart), barY - 7.0f), ImVec2(timeToX(cancelEnd), barY - 2.0f), IM_COL32(70, 220, 140, 230));
		if (moveEnd > 0.0f) {
			draw->AddRectFilled(ImVec2(timeToX(0.0f), barY + barH + 3.0f), ImVec2(timeToX(moveEnd), barY + barH + 7.0f), IM_COL32(120, 145, 255, 220));
		}

		const int tickCount = (std::max)(4, (std::min)(totalFrames / 5, 12));
		for (int tick = 0; tick <= tickCount; ++tick) {
			const float t = duration * static_cast<float>(tick) / static_cast<float>((std::max)(1, tickCount));
			const float x = timeToX(t);
			draw->AddLine(ImVec2(x, barY - 10.0f), ImVec2(x, barY + barH + 12.0f), IM_COL32(180, 190, 200, tick == 0 || tick == tickCount ? 180 : 70));
		}

		const int keyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
		for (int key = 0; key < keyCount; ++key) {
			const float x = timeToX(runtime.combatCollisionPoseKeyTime[key]);
			draw->AddCircleFilled(ImVec2(x, barY + barH + 15.0f), 4.0f, IM_COL32(210, 120, 255, 230));
		}
		if (currentTime >= 0.0f) {
			const float x = timeToX(currentTime);
			draw->AddLine(ImVec2(x, topLeft.y + 4.0f), ImVec2(x, topLeft.y + height - 4.0f), IM_COL32(255, 235, 90, 255), 2.0f);
		}

		draw->AddText(ImVec2(topLeft.x + 8.0f, textY), IM_COL32(190, 198, 210, 255), "startup");
		draw->AddText(ImVec2(timeToX(startupEnd) + 6.0f, textY), IM_COL32(255, 172, 140, 255), "active");
		draw->AddText(ImVec2(timeToX(activeEnd) + 6.0f, textY), IM_COL32(180, 190, 205, 255), "recovery");
		draw->AddText(ImVec2(timeToX(cancelStart), topLeft.y + 3.0f), IM_COL32(120, 255, 180, 255), "cancel");
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + height - 18.0f), IM_COL32(150, 165, 255, 255), "blue=move  purple=collision pose keys  yellow=current");
	}

	void DrawCombatEditorHitboxPreview(const DebugRuntimeSettings& runtime, const DebugUiFrameData& data) {
		ImGui::TextDisabled("Top-down local preview: red = attack hitbox, cyan = own capsule/body, +Z = forward.");
		const float width = (std::max)(360.0f, ImGui::GetContentRegionAvail().x);
		const float height = 220.0f;
		const ImVec2 topLeft = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##CombatHitboxPreview", ImVec2(width, height));
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(topLeft, ImVec2(topLeft.x + width, topLeft.y + height), IM_COL32(12, 18, 22, 190), 5.0f);

		const float hitMinX = runtime.combatHitboxOverrideCenter[0] - runtime.combatHitboxOverrideHalfExtents[0];
		const float hitMaxX = runtime.combatHitboxOverrideCenter[0] + runtime.combatHitboxOverrideHalfExtents[0];
		const float hitMinZ = runtime.combatHitboxOverrideCenter[2] - runtime.combatHitboxOverrideHalfExtents[2];
		const float hitMaxZ = runtime.combatHitboxOverrideCenter[2] + runtime.combatHitboxOverrideHalfExtents[2];
		const float worldExtent = (std::max)(2.2f, (std::max)(
			(std::max)(std::fabs(hitMinX), std::fabs(hitMaxX)) + 0.35f,
			(std::max)(std::fabs(hitMinZ), std::fabs(hitMaxZ)) + 0.35f));
		const float scale = (std::min)(width * 0.78f, height * 0.86f) / (worldExtent * 2.0f);
		const ImVec2 origin(topLeft.x + width * 0.50f, topLeft.y + height * 0.58f);
		const auto toScreen = [&](float x, float z) {
			return ImVec2(origin.x + x * scale, origin.y - z * scale);
		};

		for (int line = -4; line <= 4; ++line) {
			const float p = static_cast<float>(line) * 0.5f;
			const ImVec2 a = toScreen(p, -worldExtent);
			const ImVec2 b = toScreen(p, worldExtent);
			const ImVec2 c = toScreen(-worldExtent, p);
			const ImVec2 d = toScreen(worldExtent, p);
			draw->AddLine(a, b, IM_COL32(78, 98, 110, line == 0 ? 120 : 45));
			draw->AddLine(c, d, IM_COL32(78, 98, 110, line == 0 ? 120 : 45));
		}

		const float bodyHalfX = 0.36f;
		const float bodyHalfZ = 0.45f;
		draw->AddRectFilled(toScreen(-bodyHalfX, bodyHalfZ), toScreen(bodyHalfX, -bodyHalfZ), IM_COL32(44, 180, 220, 80), 12.0f);
		draw->AddRect(toScreen(-bodyHalfX, bodyHalfZ), toScreen(bodyHalfX, -bodyHalfZ), IM_COL32(80, 230, 255, 230), 12.0f, 0, 2.0f);
		draw->AddLine(origin, toScreen(0.0f, 1.25f), IM_COL32(80, 230, 255, 255), 2.0f);
		draw->AddTriangleFilled(toScreen(0.0f, 1.42f), toScreen(-0.10f, 1.18f), toScreen(0.10f, 1.18f), IM_COL32(80, 230, 255, 255));

		draw->AddRectFilled(toScreen(hitMinX, hitMaxZ), toScreen(hitMaxX, hitMinZ), IM_COL32(245, 72, 38, 74), 3.0f);
		draw->AddRect(toScreen(hitMinX, hitMaxZ), toScreen(hitMaxX, hitMinZ), IM_COL32(255, 92, 50, 245), 3.0f, 0, 2.0f);
		draw->AddCircleFilled(toScreen(runtime.combatHitboxOverrideCenter[0], runtime.combatHitboxOverrideCenter[2]), 4.0f, IM_COL32(255, 210, 120, 255));

		const float sideX = topLeft.x + width - 112.0f;
		const float sideTop = topLeft.y + 24.0f;
		const float sideBottom = topLeft.y + height - 24.0f;
		draw->AddLine(ImVec2(sideX, sideTop), ImVec2(sideX, sideBottom), IM_COL32(110, 130, 150, 180), 2.0f);
		const float yMin = -0.25f;
		const float yMax = 2.1f;
		const auto yToScreen = [&](float y) {
			const float alpha = ClampCombat01((y - yMin) / (yMax - yMin));
			return sideBottom - alpha * (sideBottom - sideTop);
		};
		const float hitBottom = runtime.combatHitboxOverrideCenter[1] - runtime.combatHitboxOverrideHalfExtents[1];
		const float hitTop = runtime.combatHitboxOverrideCenter[1] + runtime.combatHitboxOverrideHalfExtents[1];
		draw->AddRectFilled(ImVec2(sideX - 28.0f, yToScreen(hitTop)), ImVec2(sideX + 28.0f, yToScreen(hitBottom)), IM_COL32(245, 72, 38, 86), 3.0f);
		draw->AddRect(ImVec2(sideX - 28.0f, yToScreen(hitTop)), ImVec2(sideX + 28.0f, yToScreen(hitBottom)), IM_COL32(255, 92, 50, 230), 3.0f);
		draw->AddText(ImVec2(sideX - 48.0f, sideTop - 18.0f), IM_COL32(190, 210, 220, 255), "Y height");

		char label[160] = {};
		std::snprintf(label, sizeof(label), "center(%.2f %.2f %.2f) half(%.2f %.2f %.2f)",
			runtime.combatHitboxOverrideCenter[0], runtime.combatHitboxOverrideCenter[1], runtime.combatHitboxOverrideCenter[2],
			runtime.combatHitboxOverrideHalfExtents[0], runtime.combatHitboxOverrideHalfExtents[1], runtime.combatHitboxOverrideHalfExtents[2]);
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + height - 20.0f), IM_COL32(210, 220, 230, 255), label);
		std::snprintf(label, sizeof(label), "runtime capsule x%.2f yOff %.2f meshY %.2f",
			data.combatCollisionCapsuleHeightScale,
			data.combatCollisionCapsuleCenterYOffset,
			data.combatCollisionMeshYOffset);
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + 8.0f), IM_COL32(150, 220, 255, 255), label);
	}

	void DrawCombatEditorCollisionPoseCurve(const DebugUiFrameData& data, const DebugRuntimeSettings& runtime, float fps) {
		const float duration = CombatEditorTimelineDuration(data, runtime);
		const float currentTime = CombatEditorCurrentTime(data, runtime);
		const float width = (std::max)(360.0f, ImGui::GetContentRegionAvail().x);
		const float height = 150.0f;
		const ImVec2 topLeft = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##CombatCollisionPoseCurve", ImVec2(width, height));
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(topLeft, ImVec2(topLeft.x + width, topLeft.y + height), IM_COL32(14, 16, 20, 180), 5.0f);

		const float graphLeft = topLeft.x + 48.0f;
		const float graphRight = topLeft.x + width - 16.0f;
		const float graphTop = topLeft.y + 18.0f;
		const float graphBottom = topLeft.y + height - 28.0f;
		const auto xAt = [&](float time) {
			return graphLeft + ClampCombat01(time / duration) * (graphRight - graphLeft);
		};
		const auto yNorm = [&](float alpha) {
			return graphBottom - ClampCombat01(alpha) * (graphBottom - graphTop);
		};
		const auto yHeight = [&](float value) { return yNorm((value - 0.35f) / (1.25f - 0.35f)); };
		const auto yOffset = [&](float value) { return yNorm((value + 0.75f) / 1.50f); };

		draw->AddRect(ImVec2(graphLeft, graphTop), ImVec2(graphRight, graphBottom), IM_COL32(105, 118, 132, 150));
		draw->AddLine(ImVec2(graphLeft, yOffset(0.0f)), ImVec2(graphRight, yOffset(0.0f)), IM_COL32(160, 165, 170, 90));

		const int keyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
		for (int key = 1; key < keyCount; ++key) {
			const int prev = key - 1;
			draw->AddLine(ImVec2(xAt(runtime.combatCollisionPoseKeyTime[prev]), yHeight(runtime.combatCollisionPoseHeightScale[prev])),
				ImVec2(xAt(runtime.combatCollisionPoseKeyTime[key]), yHeight(runtime.combatCollisionPoseHeightScale[key])),
				IM_COL32(86, 210, 255, 235), 2.0f);
			draw->AddLine(ImVec2(xAt(runtime.combatCollisionPoseKeyTime[prev]), yOffset(runtime.combatCollisionPoseCenterYOffset[prev])),
				ImVec2(xAt(runtime.combatCollisionPoseKeyTime[key]), yOffset(runtime.combatCollisionPoseCenterYOffset[key])),
				IM_COL32(120, 255, 160, 235), 2.0f);
			draw->AddLine(ImVec2(xAt(runtime.combatCollisionPoseKeyTime[prev]), yOffset(runtime.combatCollisionPoseMeshYOffset[prev])),
				ImVec2(xAt(runtime.combatCollisionPoseKeyTime[key]), yOffset(runtime.combatCollisionPoseMeshYOffset[key])),
				IM_COL32(255, 190, 88, 235), 2.0f);
		}
		for (int key = 0; key < keyCount; ++key) {
			const float x = xAt(runtime.combatCollisionPoseKeyTime[key]);
			draw->AddCircleFilled(ImVec2(x, yHeight(runtime.combatCollisionPoseHeightScale[key])), 3.5f, IM_COL32(86, 210, 255, 255));
			draw->AddCircleFilled(ImVec2(x, yOffset(runtime.combatCollisionPoseCenterYOffset[key])), 3.5f, IM_COL32(120, 255, 160, 255));
			draw->AddCircleFilled(ImVec2(x, yOffset(runtime.combatCollisionPoseMeshYOffset[key])), 3.5f, IM_COL32(255, 190, 88, 255));
		}
		if (currentTime >= 0.0f) {
			const float x = xAt(currentTime);
			draw->AddLine(ImVec2(x, graphTop), ImVec2(x, graphBottom), IM_COL32(255, 235, 90, 255), 2.0f);
			char currentText[64] = {};
			std::snprintf(currentText, sizeof(currentText), "f%d", CombatSecondsToFrame(currentTime, fps));
			draw->AddText(ImVec2(x + 4.0f, graphTop + 4.0f), IM_COL32(255, 235, 90, 255), currentText);
		}
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + 8.0f), IM_COL32(86, 210, 255, 255), "height");
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + 28.0f), IM_COL32(120, 255, 160, 255), "capsuleY");
		draw->AddText(ImVec2(topLeft.x + 8.0f, topLeft.y + 48.0f), IM_COL32(255, 190, 88, 255), "meshY");
		draw->AddText(ImVec2(graphLeft, topLeft.y + height - 21.0f), IM_COL32(185, 195, 205, 255), "collision pose curve keys (capsule physics only when DX12_COMBAT_COLLISION_POSE_PHYSICS=1)");
	}

	std::string FormatCombatFloat(float value, int decimals = 3) {
		char buffer[64] = {};
		const int clampedDecimals = (std::max)(0, (std::min)(decimals, 5));
		std::snprintf(buffer, sizeof(buffer), "%.*f", clampedDecimals, value);
		return std::string(buffer);
	}

	std::string FormatCombatVectorLine(const char* key, const float values[3]) {
		std::ostringstream output;
		output << key << ' '
			<< FormatCombatFloat(values[0], 3) << ' '
			<< FormatCombatFloat(values[1], 3) << ' '
			<< FormatCombatFloat(values[2], 3);
		return output.str();
	}

	std::string FormatCombatFloatLine(const char* key, float value) {
		std::ostringstream output;
		output << key << ' ' << FormatCombatFloat(value, 3);
		return output.str();
	}

	bool FindCombatActionBlock(const std::vector<std::string>& lines, const char* actionName, size_t& outStart, size_t& outEnd) {
		if (!actionName || actionName[0] == '\0') {
			return false;
		}
		bool insideAction = false;
		size_t start = 0;
		for (size_t i = 0; i < lines.size(); ++i) {
			std::istringstream input(TrimCombatLine(lines[i]));
			std::string token;
			input >> token;
			if (token == "action") {
				std::string name;
				input >> name;
				insideAction = name == actionName;
				start = i;
				continue;
			}
			if (insideAction && token == "end") {
				outStart = start;
				outEnd = i;
				return true;
			}
		}
		return false;
	}

	std::vector<std::string> BuildCombatActionReplacementLines(const DebugRuntimeSettings& runtime) {
		std::vector<std::string> replacement;
		replacement.push_back(FormatCombatFloatLine("startup", (std::max)(0.0f, runtime.combatHitboxOverrideStartup)));
		replacement.push_back(FormatCombatFloatLine("active", (std::max)(0.0f, runtime.combatHitboxOverrideActive)));
		replacement.push_back(FormatCombatFloatLine("cancelStart", (std::max)(0.0f, runtime.combatHitboxOverrideCancelStart)));
		replacement.push_back(FormatCombatFloatLine("cancelEnd", (std::max)(runtime.combatHitboxOverrideCancelStart, runtime.combatHitboxOverrideCancelEnd)));
		replacement.push_back(FormatCombatFloatLine("committedMoveDistance", (std::max)(0.0f, runtime.combatHitboxOverrideCommittedMoveDistance)));
		replacement.push_back(FormatCombatFloatLine("committedMoveEnd", (std::max)(0.0f, runtime.combatHitboxOverrideCommittedMoveEnd)));
		replacement.push_back(FormatCombatVectorLine("hitboxCenter", runtime.combatHitboxOverrideCenter));
		replacement.push_back(FormatCombatVectorLine("hitboxHalfExtents", runtime.combatHitboxOverrideHalfExtents));
		const int keyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
		for (int i = 0; i < keyCount; ++i) {
			std::ostringstream keyLine;
			keyLine << "collisionPoseKey "
				<< FormatCombatFloat((std::max)(0.0f, runtime.combatCollisionPoseKeyTime[i]), 3) << ' '
				<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseHeightScale[i], 1.0f, 0.35f, 1.25f), 3) << ' '
				<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseCenterYOffset[i], 0.0f, -0.50f, 0.50f), 3) << ' '
				<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseMeshYOffset[i], 0.0f, -0.75f, 0.75f), 3);
			replacement.push_back(keyLine.str());
		}
		return replacement;
	}

	std::string BuildCombatActionPatchSnippet(const DebugRuntimeSettings& runtime, float fps) {
		const char* actionName = CombatActionUiName(static_cast<EcsCombatActionId>(runtime.combatHitboxOverrideAction));
		const int hitStartFrame = CombatSecondsToFrame(runtime.combatHitboxOverrideStartup, fps);
		const int hitEndFrame = CombatSecondsToFrame(runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive, fps);
		const int cancelStartFrame = CombatSecondsToFrame(runtime.combatHitboxOverrideCancelStart, fps);
		const int cancelEndFrame = CombatSecondsToFrame(runtime.combatHitboxOverrideCancelEnd, fps);
		std::ostringstream output;
		output << "# Paste into action " << actionName << " in Res/Gameplay/CombatActions.txt\n";
		output << "# Authoring FPS " << FormatCombatFloat(fps, 1)
			<< " | hit frames " << hitStartFrame << "-" << hitEndFrame
			<< " | cancel frames " << cancelStartFrame << "-" << cancelEndFrame << "\n";
		const std::vector<std::string> lines = BuildCombatActionReplacementLines(runtime);
		for (const std::string& line : lines) {
			output << line << "\n";
		}
		return output.str();
	}

	bool SaveCombatActionOverrideToFile(const DebugRuntimeSettings& runtime, std::string& status) {
		const char* actionName = CombatActionUiName(static_cast<EcsCombatActionId>(runtime.combatHitboxOverrideAction));
		if (std::strcmp(actionName, "None") == 0) {
			status = "Save skipped: selected action is None.";
			return false;
		}

		const std::filesystem::path path = std::filesystem::path("Res") / "Gameplay" / "CombatActions.txt";
		std::ifstream input(path);
		if (!input) {
			status = "Save failed: cannot open Res/Gameplay/CombatActions.txt.";
			return false;
		}

		std::vector<std::string> lines;
		std::string line;
		while (std::getline(input, line)) {
			if (!line.empty() && line.back() == '\r') {
				line.pop_back();
			}
			lines.push_back(line);
		}

		size_t blockStart = 0;
		size_t blockEnd = 0;
		if (!FindCombatActionBlock(lines, actionName, blockStart, blockEnd)) {
			status = "Save failed: action block not found: ";
			status += actionName;
			return false;
		}

		bool wroteStartup = false;
		bool wroteActive = false;
		bool wroteCancelStart = false;
		bool wroteCancelEnd = false;
		bool wroteMoveDistance = false;
		bool wroteMoveEnd = false;
		bool wroteCenter = false;
		bool wroteHalfExtents = false;
		std::vector<std::string> rewritten;
		rewritten.reserve(lines.size() + 8);

		for (size_t i = 0; i < lines.size(); ++i) {
			if (i <= blockStart || i > blockEnd) {
				rewritten.push_back(lines[i]);
				continue;
			}
			if (i == blockEnd) {
				if (!wroteStartup) rewritten.push_back(FormatCombatFloatLine("startup", runtime.combatHitboxOverrideStartup));
				if (!wroteActive) rewritten.push_back(FormatCombatFloatLine("active", runtime.combatHitboxOverrideActive));
				if (!wroteCancelStart) rewritten.push_back(FormatCombatFloatLine("cancelStart", runtime.combatHitboxOverrideCancelStart));
				if (!wroteCancelEnd) rewritten.push_back(FormatCombatFloatLine("cancelEnd", runtime.combatHitboxOverrideCancelEnd));
				if (!wroteMoveDistance) rewritten.push_back(FormatCombatFloatLine("committedMoveDistance", runtime.combatHitboxOverrideCommittedMoveDistance));
				if (!wroteMoveEnd) rewritten.push_back(FormatCombatFloatLine("committedMoveEnd", runtime.combatHitboxOverrideCommittedMoveEnd));
				if (!wroteCenter) rewritten.push_back(FormatCombatVectorLine("hitboxCenter", runtime.combatHitboxOverrideCenter));
				if (!wroteHalfExtents) rewritten.push_back(FormatCombatVectorLine("hitboxHalfExtents", runtime.combatHitboxOverrideHalfExtents));
				const int keyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
				for (int key = 0; key < keyCount; ++key) {
					std::ostringstream keyLine;
					keyLine << "collisionPoseKey "
						<< FormatCombatFloat((std::max)(0.0f, runtime.combatCollisionPoseKeyTime[key]), 3) << ' '
						<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseHeightScale[key], 1.0f, 0.35f, 1.25f), 3) << ' '
						<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseCenterYOffset[key], 0.0f, -0.50f, 0.50f), 3) << ' '
						<< FormatCombatFloat(ClampCombatEditorFloat(runtime.combatCollisionPoseMeshYOffset[key], 0.0f, -0.75f, 0.75f), 3);
					rewritten.push_back(keyLine.str());
				}
				rewritten.push_back(lines[i]);
				continue;
			}

			const std::string token = CombatFirstToken(lines[i]);
			if (token == "startup") {
				rewritten.push_back(FormatCombatFloatLine("startup", runtime.combatHitboxOverrideStartup));
				wroteStartup = true;
				continue;
			}
			if (token == "active") {
				rewritten.push_back(FormatCombatFloatLine("active", runtime.combatHitboxOverrideActive));
				wroteActive = true;
				continue;
			}
			if (token == "cancelStart") {
				rewritten.push_back(FormatCombatFloatLine("cancelStart", runtime.combatHitboxOverrideCancelStart));
				wroteCancelStart = true;
				continue;
			}
			if (token == "cancelEnd") {
				rewritten.push_back(FormatCombatFloatLine("cancelEnd", runtime.combatHitboxOverrideCancelEnd));
				wroteCancelEnd = true;
				continue;
			}
			if (token == "committedMoveDistance") {
				rewritten.push_back(FormatCombatFloatLine("committedMoveDistance", runtime.combatHitboxOverrideCommittedMoveDistance));
				wroteMoveDistance = true;
				continue;
			}
			if (token == "committedMoveEnd") {
				rewritten.push_back(FormatCombatFloatLine("committedMoveEnd", runtime.combatHitboxOverrideCommittedMoveEnd));
				wroteMoveEnd = true;
				continue;
			}
			if (token == "hitboxCenter") {
				rewritten.push_back(FormatCombatVectorLine("hitboxCenter", runtime.combatHitboxOverrideCenter));
				wroteCenter = true;
				continue;
			}
			if (token == "hitboxHalfExtents") {
				rewritten.push_back(FormatCombatVectorLine("hitboxHalfExtents", runtime.combatHitboxOverrideHalfExtents));
				wroteHalfExtents = true;
				continue;
			}
			if (token == "collisionPoseKey") {
				continue;
			}
			rewritten.push_back(lines[i]);
		}

		const std::filesystem::path backupPath = path.string() + ".bak";
		const std::filesystem::path tempPath = path.string() + ".tmp";
		std::error_code ec;
		std::filesystem::copy_file(path, backupPath, std::filesystem::copy_options::overwrite_existing, ec);
		if (ec) {
			status = "Save failed: backup copy failed: ";
			status += ec.message();
			return false;
		}

		{
			std::ofstream output(tempPath, std::ios::trunc);
			if (!output) {
				status = "Save failed: cannot write temporary CombatActions file.";
				return false;
			}
			for (const std::string& rewrittenLine : rewritten) {
				output << rewrittenLine << '\n';
			}
		}

		ec.clear();
		std::filesystem::copy_file(tempPath, path, std::filesystem::copy_options::overwrite_existing, ec);
		if (ec) {
			status = "Save failed: overwrite failed: ";
			status += ec.message();
			return false;
		}
		ec.clear();
		std::filesystem::remove(tempPath, ec);

		status = "Saved action ";
		status += actionName;
		status += " to CombatActions.txt. Backup: CombatActions.txt.bak";
		if (ec) {
			status += " Temp cleanup warning: ";
			status += ec.message();
		}
		return true;
	}

	const char* CombatPresentationEventUiName(EcsCombatPresentationEventKind kind) {
		switch (kind) {
		case EcsCombatPresentationEventKind::Hit:
			return "Hit";
		case EcsCombatPresentationEventKind::HeavyHit:
			return "HeavyHit";
		case EcsCombatPresentationEventKind::Death:
			return "Death";
		case EcsCombatPresentationEventKind::Dodge:
			return "Dodge";
		case EcsCombatPresentationEventKind::LockOn:
			return "LockOn";
		case EcsCombatPresentationEventKind::StaminaEmpty:
			return "StaminaEmpty";
		case EcsCombatPresentationEventKind::EnemyTelegraph:
			return "EnemyTelegraph";
		case EcsCombatPresentationEventKind::EncounterStart:
			return "EncounterStart";
		case EcsCombatPresentationEventKind::EncounterClear:
			return "EncounterClear";
		case EcsCombatPresentationEventKind::ProjectileTrail:
			return "ProjectileTrail";
		case EcsCombatPresentationEventKind::ProjectileImpact:
			return "ProjectileImpact";
		case EcsCombatPresentationEventKind::ShieldContact:
			return "ShieldContact";
		default:
			return "Unknown";
		}
	}

	const char* EncounterStateUiName(int state) {
		switch (static_cast<EcsEncounterState>(state)) {
		case EcsEncounterState::Dormant: return "Dormant";
		case EcsEncounterState::Active: return "Active";
		case EcsEncounterState::Cleared: return "Cleared";
		case EcsEncounterState::Failed: return "Failed";
		default: return "Unknown";
		}
	}

	const char* LevelFlowStateUiName(EcsLevelFlowState state) {
		switch (state) {
		case EcsLevelFlowState::Playing: return "Playing";
		case EcsLevelFlowState::PlayerDefeated: return "PlayerDefeated";
		case EcsLevelFlowState::Respawning: return "Respawning";
		case EcsLevelFlowState::Completed: return "Completed";
		default: return "Unknown";
		}
	}

	const char* LevelObjectiveUiName(EcsLevelObjectiveKind objective) {
		switch (objective) {
		case EcsLevelObjectiveKind::EnterArena: return "EnterArena";
		case EcsLevelObjectiveKind::ClearEncounter: return "ClearEncounter";
		case EcsLevelObjectiveKind::ReachExit: return "ReachExit";
		case EcsLevelObjectiveKind::Completed: return "Completed";
		default: return "Unknown";
		}
	}

	const char* CombatPhaseUiName(int phase) {
		switch (phase) {
		case 1: return "Startup";
		case 2: return "Active";
		case 3: return "Recovery";
		default: return "None";
		}
	}

	const char* EnemyAiStateUiName(int state) {
		switch (static_cast<EcsSimpleEnemyAiState>(state)) {
		case EcsSimpleEnemyAiState::Idle: return "Idle";
		case EcsSimpleEnemyAiState::Patrol: return "Patrol";
		case EcsSimpleEnemyAiState::Chase: return "Chase";
		case EcsSimpleEnemyAiState::Windup: return "Windup";
		case EcsSimpleEnemyAiState::Attack: return "Attack";
		case EcsSimpleEnemyAiState::Recovery: return "Recovery";
		case EcsSimpleEnemyAiState::HitStun: return "HitStun";
		case EcsSimpleEnemyAiState::Dead: return "Dead";
		default: return "Idle";
		}
	}

	const char* PhysicsEventTypeName(EcsPhysicsEvent::Type type) {
		switch (type) {
		case EcsPhysicsEvent::Type::ContactBegin:
			return "ContactBegin";
		case EcsPhysicsEvent::Type::ContactEnd:
			return "ContactEnd";
		case EcsPhysicsEvent::Type::TriggerEnter:
			return "TriggerEnter";
		case EcsPhysicsEvent::Type::TriggerStay:
			return "TriggerStay";
		case EcsPhysicsEvent::Type::TriggerExit:
			return "TriggerExit";
		default:
			return "Unknown";
		}
	}

	const char* PhysicsColliderRoleName(PhysicsColliderRole role) {
		switch (role) {
		case PhysicsColliderRole::Ground:
			return "Ground";
		case PhysicsColliderRole::Wall:
			return "Wall";
		case PhysicsColliderRole::Trigger:
			return "Trigger";
		case PhysicsColliderRole::Character:
			return "Character";
		case PhysicsColliderRole::Kinematic:
			return "Kinematic";
		case PhysicsColliderRole::DynamicPlaceholder:
			return "DynamicPlaceholder";
		default:
			return "Unknown";
		}
	}

	const char* SceneQuerySourceName(EcsSceneQueryDebugSource source) {
		switch (source) {
		case EcsSceneQueryDebugSource::Interaction:
			return "Interaction";
		case EcsSceneQueryDebugSource::Camera:
			return "Camera";
		case EcsSceneQueryDebugSource::IkFoot:
			return "IK Foot";
		case EcsSceneQueryDebugSource::Trigger:
			return "Trigger";
		case EcsSceneQueryDebugSource::Character:
			return "Character";
		default:
			return "Unknown";
		}
	}

	void DrawSceneQueryPanel(const DebugUiFrameData& data) {
		const PhysicsWorldStats& physics = data.physicsStats;
		const EcsWorldStats& ecs = data.ecsStats;
		ImGui::Text("PhysicsWorld queries: ray=%llu overlap=%llu sweep=%llu hits=%llu",
			static_cast<unsigned long long>(physics.raycastQueries),
			static_cast<unsigned long long>(physics.overlapQueries),
			static_cast<unsigned long long>(physics.sweepQueries),
			static_cast<unsigned long long>(physics.sceneQueryHits));
		ImGui::Text("ECS query debug: records=%zu blocked=%zu | interaction=%zu camera=%zu ikFoot=%zu trigger=%zu character=%zu",
			ecs.sceneQueryDebugRecords,
			ecs.sceneQueryBlocked,
			ecs.sceneQueryInteraction,
			ecs.sceneQueryCamera,
			ecs.sceneQueryIkFoot,
			ecs.sceneQueryTrigger,
			ecs.sceneQueryCharacter);
		ImGui::TextWrapped("These records show which gameplay systems already go through PhysicsWorld. DebugDraw uses the same records for ray/overlap visualization.");
		ImGui::Separator();
		if (data.sceneQueryDebugRecords.empty()) {
			ImGui::TextDisabled("No query records this frame. Enable gameplay demo and DebugDraw categories, then move/interact/camera around.");
			return;
		}
		ImGui::TextDisabled("Newest first");
		for (size_t i = 0; i < data.sceneQueryDebugRecords.size(); ++i) {
			const EcsSceneQueryDebugRecord& record = data.sceneQueryDebugRecords[data.sceneQueryDebugRecords.size() - i - 1];
			ImGui::Text("%-11s %-18s owner=%u hit=%d blocked=%d role=%s dist=%.2f/%.2f target=%llu",
				SceneQuerySourceName(record.source),
				record.label ? record.label : "",
				record.ownerEntity,
				record.hit ? 1 : 0,
				record.blocked ? 1 : 0,
				record.hit ? PhysicsColliderRoleName(record.hitRole) : "None",
				record.hitDistance,
				record.maxDistance,
				static_cast<unsigned long long>(record.hitOwnerKey));
			if (record.hit) {
				ImGui::TextDisabled("    p=(%.2f, %.2f, %.2f) n=(%.2f, %.2f, %.2f)",
					record.hitPosition.x,
					record.hitPosition.y,
					record.hitPosition.z,
					record.hitNormal.x,
					record.hitNormal.y,
					record.hitNormal.z);
			}
		}
	}

	const char* GameplayEventKindName(EcsInteractableKind kind) {
		switch (kind) {
		case EcsInteractableKind::Pickup:
			return "Pickup";
		case EcsInteractableKind::ToggleVisibility:
			return "ToggleVisibility";
		case EcsInteractableKind::SpawnPrefab:
			return "SpawnPrefab";
		case EcsInteractableKind::ToggleDoor:
			return "ToggleDoor";
		case EcsInteractableKind::Portal:
			return "Portal";
		default:
			return "Unknown";
		}
	}

	const char* GimmickKindUiName(EcsGimmickDebugKind kind) {
		switch (kind) {
		case EcsGimmickDebugKind::Interactable:
			return "Interactable";
		case EcsGimmickDebugKind::Door:
			return "Door";
		case EcsGimmickDebugKind::Portal:
			return "Portal";
		case EcsGimmickDebugKind::Trigger:
			return "Trigger";
		default:
			return "Unknown";
		}
	}

	const char* HuntTargetStateUiName(int state) {
		switch (static_cast<EcsHuntTargetState>(state)) {
		case EcsHuntTargetState::Dormant:
			return "Dormant";
		case EcsHuntTargetState::Patrol:
			return "Patrol";
		case EcsHuntTargetState::Alert:
			return "Alert";
		case EcsHuntTargetState::Chase:
			return "Chase";
		case EcsHuntTargetState::Return:
			return "Return";
		default:
			return "Unknown";
		}
	}

	const char* RouteProgressionStateUiName(EcsRouteProgressionState state) {
		switch (state) {
		case EcsRouteProgressionState::Dormant:
			return "Dormant";
		case EcsRouteProgressionState::ActivateRestPoint:
			return "ActivateRestPoint";
		case EcsRouteProgressionState::Explore:
			return "Explore";
		case EcsRouteProgressionState::UnlockShortcut:
			return "UnlockShortcut";
		case EcsRouteProgressionState::ClaimRelic:
			return "ClaimRelic";
		case EcsRouteProgressionState::DefeatElite:
			return "DefeatElite";
		case EcsRouteProgressionState::OpenSeal:
			return "OpenSeal";
		case EcsRouteProgressionState::ReturnToRest:
			return "ReturnToRest";
		case EcsRouteProgressionState::Completed:
			return "Completed";
		default:
			return "Unknown";
		}
	}

	void DrawDebugFpsOverlay() {
		if (!gDebugUi.fpsOverlay) {
			return;
		}
		const ImGuiIO& io = ImGui::GetIO();
		if (!std::isfinite(io.Framerate) || io.Framerate <= 0.0f) {
			return;
		}
		// Engine diagnostic draw: independent from player-facing GameUiSystem. It is
		// input-transparent and scales from the physical client height so 2K
		// fullscreen remains readable instead of looking like a tiny HUD label.
		const float displayScale = (std::max)(
			1.0f,
			(std::min)(1.50f, io.DisplaySize.y / 900.0f));
		const float fontSize = 18.0f * displayScale;
		const ImVec2 position = { 14.0f * displayScale, 10.0f * displayScale };
		char label[32] = {};
		std::snprintf(label, sizeof(label), "FPS %.0f", io.Framerate);
		ImDrawList* drawList = ImGui::GetForegroundDrawList();
		const ImVec2 shadowPosition = { position.x + 2.0f, position.y + 2.0f };
		drawList->AddText(
			ImGui::GetFont(), fontSize, shadowPosition, IM_COL32(0, 0, 0, 220), label);
		drawList->AddText(
			ImGui::GetFont(), fontSize, position, IM_COL32(255, 255, 255, 255), label);
	}

	void RecordVfxPreviewHistory(const std::string& graphPath, const char* source);

	void QueueVfxTest(DebugVfxTestKind kind) {
		gDebugUi.vfxTestRequested = true;
		gDebugUi.vfxTestRequest = {};
		gDebugUi.vfxTestRequest.valid = true;
		gDebugUi.vfxTestRequest.kind = kind;
	}

	void QueueVfxGraphTest(const std::string& graphPath) {
		if (graphPath.empty()) {
			return;
		}
		gDebugUi.vfxTestRequested = true;
		gDebugUi.vfxTestRequest = {};
		gDebugUi.vfxTestRequest.valid = true;
		gDebugUi.vfxTestRequest.kind = DebugVfxTestKind::None;
		gDebugUi.vfxTestRequest.graphPath = graphPath;
		RecordVfxPreviewHistory(graphPath, "queued");
	}

	void RecordVfxPreviewHistory(const std::string& graphPath, const char* source) {
		if (graphPath.empty()) {
			return;
		}
		for (int i = 0; i < static_cast<int>(gDebugUi.vfxPreviewHistory.size()); ++i) {
			if (gDebugUi.vfxPreviewHistory[static_cast<size_t>(i)].graphPath == graphPath) {
				if (source && std::strcmp(source, "queued") != 0) {
					gDebugUi.vfxPreviewHistory[static_cast<size_t>(i)].source = source;
				}
				gDebugUi.vfxPreviewHistorySelected = i;
				if (gDebugUi.vfxPreviewMode && !gDebugUi.vfxPreviewAutoReplayPaused) {
					gDebugUi.vfxPreviewAutoReplay = true;
					gDebugUi.vfxPreviewAutoReplayAccumulator = gDebugUi.vfxPreviewAutoReplayIntervalSeconds;
				}
				return;
			}
		}
		DebugVfxPreviewHistoryItem item = {};
		item.graphPath = graphPath;
		item.label = std::filesystem::path(graphPath).filename().string();
		item.source = source ? source : "preview";
		item.serial = ++gDebugUi.vfxPreviewHistorySerial;
		gDebugUi.vfxPreviewHistory.push_back(item);
		if (gDebugUi.vfxPreviewHistory.size() > 48) {
			gDebugUi.vfxPreviewHistory.erase(gDebugUi.vfxPreviewHistory.begin());
		}
		gDebugUi.vfxPreviewHistorySelected = static_cast<int>(gDebugUi.vfxPreviewHistory.size()) - 1;
		if (gDebugUi.vfxPreviewMode && !gDebugUi.vfxPreviewAutoReplayPaused) {
			gDebugUi.vfxPreviewAutoReplay = true;
			gDebugUi.vfxPreviewAutoReplayAccumulator = gDebugUi.vfxPreviewAutoReplayIntervalSeconds;
		}
	}

	void QueueVfxGraphTestWithHistory(const std::string& graphPath, const char* source) {
		QueueVfxGraphTest(graphPath);
		RecordVfxPreviewHistory(graphPath, source);
	}

	void TickVfxPreviewAutoReplay(float deltaSeconds) {
		if (!gDebugUi.vfxPreviewMode ||
			!gDebugUi.vfxPreviewAutoReplay ||
			gDebugUi.vfxPreviewAutoReplayPaused) {
			gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
			return;
		}
		if (gDebugUi.vfxPreviewHistory.empty()) {
			const std::string seedPath = gDebugUi.editableVfxValid
				? gDebugUi.editableVfxGraphPath
				: gDebugUi.selectedImportedVfxGraphPath;
			if (!seedPath.empty()) {
				QueueVfxGraphTestWithHistory(seedPath, "auto_seed");
			}
			gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
			return;
		}
		if (gDebugUi.vfxPreviewHistorySelected < 0 ||
			gDebugUi.vfxPreviewHistorySelected >= static_cast<int>(gDebugUi.vfxPreviewHistory.size())) {
			gDebugUi.vfxPreviewHistorySelected = static_cast<int>(gDebugUi.vfxPreviewHistory.size()) - 1;
		}
		gDebugUi.vfxPreviewAutoReplayIntervalSeconds =
			(std::max)(0.35f, (std::min)(gDebugUi.vfxPreviewAutoReplayIntervalSeconds, 8.0f));
		if (gDebugUi.vfxPreviewAutoReplayHoldSeconds > 0.0f) {
			gDebugUi.vfxPreviewAutoReplayHoldSeconds =
				(std::max)(0.0f, gDebugUi.vfxPreviewAutoReplayHoldSeconds - (std::max)(0.0f, deltaSeconds));
			gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
			return;
		}
		gDebugUi.vfxPreviewAutoReplayAccumulator += (std::max)(0.0f, deltaSeconds);
		if (gDebugUi.vfxPreviewAutoReplayAccumulator < gDebugUi.vfxPreviewAutoReplayIntervalSeconds ||
			gDebugUi.vfxTestRequested) {
			return;
		}
		gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
		const DebugVfxPreviewHistoryItem& item =
			gDebugUi.vfxPreviewHistory[static_cast<size_t>(gDebugUi.vfxPreviewHistorySelected)];
		QueueVfxGraphTestWithHistory(item.graphPath, "auto_replay");
		gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
	}

	std::vector<std::string> DiscoverDxVfxFiles(const char* directory) {
		std::vector<std::string> files;
		std::error_code ec;
		if (!directory || !std::filesystem::exists(directory, ec)) {
			return files;
		}
		for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(directory, ec)) {
			if (ec) {
				break;
			}
			if (!entry.is_regular_file(ec)) {
				continue;
			}
			if (entry.path().extension() == ".dxvfx") {
				files.push_back(entry.path().generic_string());
			}
		}
		std::sort(files.begin(), files.end());
		return files;
	}

	std::vector<std::string> DiscoverEditableDxVfxFiles() {
		std::vector<std::string> files = DiscoverDxVfxFiles("Res/Effects");
		files.erase(std::remove_if(files.begin(), files.end(), [](const std::string& path) {
			return path.find("/_Drafts/") != std::string::npos ||
				path.find("\\_Drafts\\") != std::string::npos;
		}), files.end());
		return files;
	}

	const char* ShortFileName(const std::string& path) {
		const size_t slash = path.find_last_of("/\\");
		return slash == std::string::npos ? path.c_str() : path.c_str() + slash + 1;
	}

	std::string ReplaceExtensionGeneric(const std::string& path, const char* suffix, const char* extension) {
		std::filesystem::path fsPath(path);
		const std::string stem = fsPath.stem().string();
		const std::string nextName = stem + (suffix ? suffix : "") + (extension ? extension : fsPath.extension().string());
		fsPath.replace_filename(nextName);
		return fsPath.generic_string();
	}

	std::string DefaultEditableVfxDraftPath(const std::string& sourcePath) {
		std::filesystem::path source(sourcePath);
		std::filesystem::path draftDirectory = std::filesystem::path("Res") / "Effects" / "_Drafts";
		std::string fileName = source.stem().string();
		if (fileName.empty()) {
			fileName = "untitled";
		}
		fileName += ".draft.dxvfx";
		return (draftDirectory / fileName).generic_string();
	}

	std::string MakeUniquePath(std::string desiredPath) {
		if (desiredPath.empty()) {
			return desiredPath;
		}
		std::filesystem::path path(desiredPath);
		std::error_code ec;
		if (!std::filesystem::exists(path, ec)) {
			return path.generic_string();
		}
		const std::filesystem::path parent = path.parent_path();
		const std::string stem = path.stem().string();
		const std::string extension = path.extension().string();
		for (int i = 2; i < 1000; ++i) {
			std::filesystem::path candidate = parent / (stem + "_" + std::to_string(i) + extension);
			if (!std::filesystem::exists(candidate, ec)) {
				return candidate.generic_string();
			}
		}
		return path.generic_string();
	}

	std::string DefaultEditableVfxCopyPath(const std::string& sourcePath) {
		return MakeUniquePath(ReplaceExtensionGeneric(sourcePath, "_copy", ".dxvfx"));
	}

	template <size_t N>
	void CopyStringToBuffer(char (&buffer)[N], const std::string& text) {
		static_assert(N > 0, "buffer must have storage");
		std::snprintf(buffer, N, "%s", text.c_str());
	}

	bool EnsureParentDirectoryForFile(const std::string& path, std::string& outError) {
		std::error_code ec;
		const std::filesystem::path fsPath(path);
		const std::filesystem::path parent = fsPath.parent_path();
		if (!parent.empty()) {
			std::filesystem::create_directories(parent, ec);
			if (ec) {
				outError = ec.message();
				return false;
			}
		}
		return true;
	}

	std::string VfxModuleFlagsSummary(uint32_t flags) {
		if (flags == VfxEmitterModule_None) {
			return "none";
		}
		std::string text;
		const auto append = [&](uint32_t flag, const char* name) {
			if ((flags & flag) == 0) {
				return;
			}
			if (!text.empty()) {
				text += ", ";
			}
			text += name;
		};
		append(VfxEmitterModule_CurlNoise, "CurlNoise");
		append(VfxEmitterModule_Vortex, "Vortex");
		append(VfxEmitterModule_DynamicMaterial, "DynamicMaterial");
		append(VfxEmitterModule_Orbit, "Orbit");
		return text.empty() ? "unknown" : text;
	}

	bool LoadEditableVfxGraph(const std::string& graphPath) {
		gDebugUi.editableVfxStatus.clear();
		gDebugUi.editableVfxValid = false;
		gDebugUi.editableVfxDirty = false;
		gDebugUi.editableVfxGraph = {};
		gDebugUi.editableVfxOriginalGraph = {};
		gDebugUi.editableVfxReport = {};
		gDebugUi.editableVfxOriginalReport = {};
		gDebugUi.editableVfxGraphPath = graphPath;
		gDebugUi.editableVfxDraftPath.clear();
		gDebugUi.editableVfxUndoStack.clear();
		gDebugUi.editableVfxRedoStack.clear();
		gDebugUi.editableVfxCopyPath[0] = '\0';
		if (graphPath.empty()) {
			gDebugUi.editableVfxStatus = "No dxvfx graph selected.";
			return false;
		}
		if (!LoadVfxSystemFromDxVfx(graphPath.c_str(), gDebugUi.editableVfxGraph, &gDebugUi.editableVfxReport)) {
			gDebugUi.editableVfxStatus = "Load failed: ";
			if (!gDebugUi.editableVfxReport.errors.empty()) {
				gDebugUi.editableVfxStatus += gDebugUi.editableVfxReport.errors.front();
			}
			else {
				gDebugUi.editableVfxStatus += "unknown parser error";
			}
			return false;
		}
		gDebugUi.editableVfxOriginalGraph = gDebugUi.editableVfxGraph;
		gDebugUi.editableVfxOriginalReport = gDebugUi.editableVfxReport;
		gDebugUi.editableVfxDraftPath = DefaultEditableVfxDraftPath(graphPath);
		CopyStringToBuffer(gDebugUi.editableVfxCopyPath, DefaultEditableVfxCopyPath(graphPath));
		gDebugUi.editableVfxValid = true;
		gDebugUi.editableVfxStatus = "Loaded editable graph. Edits are draft-only until you confirm overwrite.";
		return true;
	}

	void CommitEditableVfxChange(const VfxSystemDesc& before) {
		if (!gDebugUi.editableVfxValid) {
			return;
		}
		gDebugUi.editableVfxUndoStack.push_back(before);
		if (gDebugUi.editableVfxUndoStack.size() > 64) {
			gDebugUi.editableVfxUndoStack.erase(gDebugUi.editableVfxUndoStack.begin());
		}
		gDebugUi.editableVfxRedoStack.clear();
		gDebugUi.editableVfxDirty = true;
	}

	bool UndoEditableVfxChange() {
		if (!gDebugUi.editableVfxValid || gDebugUi.editableVfxUndoStack.empty()) {
			return false;
		}
		gDebugUi.editableVfxRedoStack.push_back(gDebugUi.editableVfxGraph);
		gDebugUi.editableVfxGraph = gDebugUi.editableVfxUndoStack.back();
		gDebugUi.editableVfxUndoStack.pop_back();
		gDebugUi.editableVfxDirty = true;
		gDebugUi.editableVfxStatus = "Undo applied to draft.";
		return true;
	}

	bool RedoEditableVfxChange() {
		if (!gDebugUi.editableVfxValid || gDebugUi.editableVfxRedoStack.empty()) {
			return false;
		}
		gDebugUi.editableVfxUndoStack.push_back(gDebugUi.editableVfxGraph);
		gDebugUi.editableVfxGraph = gDebugUi.editableVfxRedoStack.back();
		gDebugUi.editableVfxRedoStack.pop_back();
		gDebugUi.editableVfxDirty = true;
		gDebugUi.editableVfxStatus = "Redo applied to draft.";
		return true;
	}

	bool RevertEditableVfxToOriginal() {
		if (!gDebugUi.editableVfxValid) {
			return false;
		}
		gDebugUi.editableVfxUndoStack.push_back(gDebugUi.editableVfxGraph);
		gDebugUi.editableVfxRedoStack.clear();
		gDebugUi.editableVfxGraph = gDebugUi.editableVfxOriginalGraph;
		gDebugUi.editableVfxDirty = false;
		gDebugUi.editableVfxStatus = "Draft reverted to the loaded original graph.";
		return true;
	}

	bool SaveEditableVfxDraft() {
		if (!gDebugUi.editableVfxValid || gDebugUi.editableVfxDraftPath.empty()) {
			gDebugUi.editableVfxStatus = "Draft save skipped: no editable graph is loaded.";
			return false;
		}
		std::string directoryError;
		if (!EnsureParentDirectoryForFile(gDebugUi.editableVfxDraftPath, directoryError)) {
			gDebugUi.editableVfxStatus = "Draft save failed: ";
			gDebugUi.editableVfxStatus += directoryError;
			return false;
		}
		VfxImportReport report = {};
		if (!WriteVfxSystemToDxVfx(gDebugUi.editableVfxDraftPath.c_str(), gDebugUi.editableVfxGraph, &report)) {
			gDebugUi.editableVfxStatus = "Draft save failed: ";
			if (!report.errors.empty()) {
				gDebugUi.editableVfxStatus += report.errors.front();
			}
			else {
				gDebugUi.editableVfxStatus += "unable to write dxvfx";
			}
			return false;
		}
		gDebugUi.editableVfxReport = report;
		gDebugUi.editableVfxStatus = "Draft saved: ";
		gDebugUi.editableVfxStatus += gDebugUi.editableVfxDraftPath;
		return true;
	}

	bool OverwriteEditableVfxOriginalFromDraft() {
		if (!gDebugUi.editableVfxValid || gDebugUi.editableVfxGraphPath.empty()) {
			gDebugUi.editableVfxStatus = "Overwrite skipped: no source graph is loaded.";
			return false;
		}
		if (!SaveEditableVfxDraft()) {
			return false;
		}
		std::error_code ec;
		std::filesystem::copy_file(
			std::filesystem::path(gDebugUi.editableVfxDraftPath),
			std::filesystem::path(gDebugUi.editableVfxGraphPath),
			std::filesystem::copy_options::overwrite_existing,
			ec);
		if (ec) {
			gDebugUi.editableVfxStatus = "Overwrite failed: ";
			gDebugUi.editableVfxStatus += ec.message();
			return false;
		}
		gDebugUi.editableVfxOriginalGraph = gDebugUi.editableVfxGraph;
		gDebugUi.editableVfxOriginalReport = gDebugUi.editableVfxReport;
		gDebugUi.editableVfxDirty = false;
		gDebugUi.editableVfxStatus = "Original overwritten after confirmation.";
		return true;
	}

	bool CopyEditableVfxOriginalAsNew(const std::string& destinationPath) {
		if (!gDebugUi.editableVfxValid || gDebugUi.editableVfxGraphPath.empty() || destinationPath.empty()) {
			gDebugUi.editableVfxStatus = "Copy skipped: source or destination is empty.";
			return false;
		}
		std::string directoryError;
		if (!EnsureParentDirectoryForFile(destinationPath, directoryError)) {
			gDebugUi.editableVfxStatus = "Copy failed: ";
			gDebugUi.editableVfxStatus += directoryError;
			return false;
		}
		std::error_code ec;
		if (std::filesystem::exists(std::filesystem::path(destinationPath), ec)) {
			gDebugUi.editableVfxStatus = "Copy skipped: destination already exists.";
			return false;
		}
		std::filesystem::copy_file(
			std::filesystem::path(gDebugUi.editableVfxGraphPath),
			std::filesystem::path(destinationPath),
			std::filesystem::copy_options::none,
			ec);
		if (ec) {
			gDebugUi.editableVfxStatus = "Copy failed: ";
			gDebugUi.editableVfxStatus += ec.message();
			return false;
		}
		LoadEditableVfxGraph(destinationPath);
		gDebugUi.editableVfxStatus = "Copied original and loaded the new graph.";
		return true;
	}

	bool SaveEditableVfxDraftAsNew(const std::string& destinationPath) {
		if (!gDebugUi.editableVfxValid || destinationPath.empty()) {
			gDebugUi.editableVfxStatus = "Save-as skipped: no editable graph or destination.";
			return false;
		}
		std::string directoryError;
		if (!EnsureParentDirectoryForFile(destinationPath, directoryError)) {
			gDebugUi.editableVfxStatus = "Save-as failed: ";
			gDebugUi.editableVfxStatus += directoryError;
			return false;
		}
		std::error_code ec;
		if (std::filesystem::exists(std::filesystem::path(destinationPath), ec)) {
			gDebugUi.editableVfxStatus = "Save-as skipped: destination already exists.";
			return false;
		}
		VfxImportReport report = {};
		if (!WriteVfxSystemToDxVfx(destinationPath.c_str(), gDebugUi.editableVfxGraph, &report)) {
			gDebugUi.editableVfxStatus = "Save-as failed: ";
			gDebugUi.editableVfxStatus += report.errors.empty() ? "unable to write dxvfx" : report.errors.front();
			return false;
		}
		LoadEditableVfxGraph(destinationPath);
		gDebugUi.editableVfxStatus = "Saved current draft as a new graph and loaded it.";
		return true;
	}

	void ApplyVfxPreviewMode(bool enabled) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		if (enabled == gDebugUi.vfxPreviewMode) {
			return;
		}
		if (enabled) {
			gDebugUi.vfxPreviewSavedSettings = settings;
			gDebugUi.vfxPreviewSavedSettingsValid = true;
			gDebugUi.vfxPreviewMode = true;
			gDebugUi.vfxPreviewAutoReplay = true;
			gDebugUi.vfxPreviewAutoReplayPaused = false;
			gDebugUi.vfxPreviewAutoReplayAccumulator = gDebugUi.vfxPreviewAutoReplayIntervalSeconds;
			gDebugUi.vfxPreviewAutoReplayHoldSeconds = 0.0f;
			settings.effectsEnabled = true;
			settings.effectsDebug = false;
			settings.routeGuideVfx = false;
			settings.gameplayHud = false;
			settings.debugDrawEnabled = false;
			settings.debugDrawGrid = false;
			settings.debugDrawCollision = false;
			settings.debugDrawTriggers = false;
			settings.debugDrawInteraction = false;
			settings.debugDrawCamera = false;
			settings.debugDrawIk = false;
			settings.debugDrawGameplay = false;
			settings.debugDrawPhysics = false;
			settings.debugDrawAnimation = false;
			settings.shadowViewer = false;
			return;
		}
		gDebugUi.vfxPreviewMode = false;
		gDebugUi.vfxPreviewAutoReplay = false;
		gDebugUi.vfxPreviewAutoReplayPaused = false;
		gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
		gDebugUi.vfxPreviewAutoReplayHoldSeconds = 0.0f;
		if (gDebugUi.vfxPreviewSavedSettingsValid) {
			settings = gDebugUi.vfxPreviewSavedSettings;
		}
		gDebugUi.vfxPreviewSavedSettingsValid = false;
	}

	bool DrawVfxFloatInput(const char* label, float& value, float step, float minimum, float maximum, const char* format) {
		const float before = value;
		bool changed = ImGui::InputFloat(label, &value, step, step * 10.0f, format);
		if (changed) {
			if (std::isfinite(minimum) || std::isfinite(maximum)) {
				value = (std::max)(minimum, (std::min)(value, maximum));
			}
			if (!std::isfinite(value)) {
				value = before;
			}
		}
		return changed && value != before;
	}

	bool DrawVfxIntInput(const char* label, int& value, int step, int minimum, int maximum) {
		const int before = value;
		bool changed = ImGui::InputInt(label, &value, step, step * 10);
		if (changed) {
			value = (std::max)(minimum, (std::min)(value, maximum));
		}
		return changed && value != before;
	}

	bool DrawVfxFloat3Input(const char* label, DirectX::XMFLOAT3& value, float minimum, float maximum) {
		float values[3] = { value.x, value.y, value.z };
		const DirectX::XMFLOAT3 before = value;
		bool changed = ImGui::InputFloat3(label, values, "%.3f");
		if (changed) {
			value.x = (std::max)(minimum, (std::min)(values[0], maximum));
			value.y = (std::max)(minimum, (std::min)(values[1], maximum));
			value.z = (std::max)(minimum, (std::min)(values[2], maximum));
		}
		return changed && (value.x != before.x || value.y != before.y || value.z != before.z);
	}

	bool DrawVfxFloatRangeInput(const char* label, float& minValue, float& maxValue, float minimum, float maximum) {
		float values[2] = { minValue, maxValue };
		const float beforeMin = minValue;
		const float beforeMax = maxValue;
		bool changed = ImGui::InputFloat2(label, values, "%.3f");
		if (changed) {
			minValue = (std::max)(minimum, (std::min)(values[0], maximum));
			maxValue = (std::max)(minimum, (std::min)(values[1], maximum));
			if (maxValue < minValue) {
				maxValue = minValue;
			}
		}
		return changed && (minValue != beforeMin || maxValue != beforeMax);
	}

	bool DrawVfxShapeCombo(const char* label, VfxParticleShape& value) {
		bool changed = false;
		if (ImGui::BeginCombo(label, VfxParticleShapeName(value))) {
			const VfxParticleShape values[] = {
				VfxParticleShape::SoftDisc,
				VfxParticleShape::Spark,
				VfxParticleShape::Smoke,
				VfxParticleShape::Ring,
				VfxParticleShape::Slash,
				VfxParticleShape::TextureAtlas,
				VfxParticleShape::Ribbon,
				VfxParticleShape::MeshProxy
			};
			for (const VfxParticleShape candidate : values) {
				const bool selected = value == candidate;
				if (ImGui::Selectable(VfxParticleShapeName(candidate), selected)) {
					value = candidate;
					changed = true;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawVfxBlendCombo(const char* label, VfxBlendMode& value) {
		bool changed = false;
		if (ImGui::BeginCombo(label, VfxBlendModeName(value))) {
			const VfxBlendMode values[] = {
				VfxBlendMode::Additive,
				VfxBlendMode::Alpha,
				VfxBlendMode::Premultiplied
			};
			for (const VfxBlendMode candidate : values) {
				const bool selected = value == candidate;
				if (ImGui::Selectable(VfxBlendModeName(candidate), selected)) {
					value = candidate;
					changed = true;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawVfxFacingCombo(const char* label, VfxFacingMode& value) {
		bool changed = false;
		if (ImGui::BeginCombo(label, VfxFacingModeName(value))) {
			const VfxFacingMode values[] = {
				VfxFacingMode::CameraBillboard,
				VfxFacingMode::WorldPlane
			};
			for (const VfxFacingMode candidate : values) {
				const bool selected = value == candidate;
				if (ImGui::Selectable(VfxFacingModeName(candidate), selected)) {
					value = candidate;
					changed = true;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawVfxSortCombo(const char* label, VfxSortMode& value) {
		bool changed = false;
		if (ImGui::BeginCombo(label, VfxSortModeName(value))) {
			const VfxSortMode values[] = {
				VfxSortMode::None,
				VfxSortMode::DepthBackToFront,
				VfxSortMode::AgeAscending,
				VfxSortMode::AgeDescending
			};
			for (const VfxSortMode candidate : values) {
				const bool selected = value == candidate;
				if (ImGui::Selectable(VfxSortModeName(candidate), selected)) {
					value = candidate;
					changed = true;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawVfxEmitterEditor(VfxEmitterDesc& emitter, int index) {
		bool changed = false;
		ImGui::PushID(index);
		std::string label = emitter.name.empty() ? ("Emitter " + std::to_string(index)) : emitter.name;
		if (!emitter.renderEnabled) { label += " [not drawn]"; }
		if (ImGui::TreeNode(label.c_str())) {
			if (!emitter.renderEnabled) {
				ImGui::TextDisabled("%s", emitter.sourceRenderer.empty() ? "Rendering disabled for this layer." :
					"Source layer retained; no verified local renderer/material binding.");
				if (!emitter.material.name.empty()) { ImGui::TextWrapped("Source material: %s", emitter.material.name.c_str()); }
			}
			ImGui::TextDisabled("Renderer: %s | Facing: %s | Blend: %s | Sort: %s",
				VfxParticleShapeName(emitter.shape),
				VfxFacingModeName(emitter.facingMode),
				VfxBlendModeName(emitter.material.blendMode),
				VfxSortModeName(emitter.sortMode));
			changed |= DrawVfxShapeCombo("Shape", emitter.shape);
			changed |= DrawVfxFacingCombo("Facing", emitter.facingMode);
			changed |= DrawVfxBlendCombo("Blend", emitter.material.blendMode);
			changed |= DrawVfxSortCombo("Sort", emitter.sortMode);
			changed |= DrawVfxIntInput("Burst Count", emitter.burstCount, 1, 0, 4096);
			changed |= DrawVfxFloatInput("Spawn Rate", emitter.spawnRate, 1.0f, 0.0f, 2000.0f, "%.2f");
			changed |= DrawVfxFloatInput("Duration", emitter.duration, 0.01f, 0.01f, 30.0f, "%.3f");
			changed |= DrawVfxFloatRangeInput("Lifetime Min / Max", emitter.lifetimeMin, emitter.lifetimeMax, 0.01f, 30.0f);
			changed |= DrawVfxFloatRangeInput("Velocity Min / Max", emitter.velocityMin, emitter.velocityMax, 0.0f, 120.0f);
			changed |= DrawVfxFloatInput("Velocity Cone Deg", emitter.velocityConeDeg, 1.0f, 0.0f, 180.0f, "%.1f");
			changed |= DrawVfxFloatInput("Gravity", emitter.gravity, 0.05f, -40.0f, 40.0f, "%.3f");
			changed |= DrawVfxFloatInput("Drag", emitter.drag, 0.05f, 0.0f, 80.0f, "%.3f");
			changed |= DrawVfxFloatInput("Start Size", emitter.startSize, 0.01f, 0.001f, 20.0f, "%.3f");
			changed |= DrawVfxFloatInput("End Size", emitter.endSize, 0.01f, 0.0f, 20.0f, "%.3f");
			changed |= DrawVfxFloatInput("Aspect Ratio", emitter.aspectRatio, 0.05f, 0.05f, 20.0f, "%.3f");
			changed |= DrawVfxFloatInput("Angular Velocity", emitter.angularVelocity, 10.0f, -1440.0f, 1440.0f, "%.1f");
			if (ImGui::TreeNode("Material / Texture")) {
				ImGui::TextDisabled("Texture: %s", emitter.material.texturePath.empty() ? "<none>" : emitter.material.texturePath.c_str());
				ImGui::TextDisabled("Noise: %s", emitter.material.noiseTexturePath.empty() ? "<none>" : emitter.material.noiseTexturePath.c_str());
				ImGui::TextDisabled("Normal: %s", emitter.material.normalTexturePath.empty() ? "<none>" : emitter.material.normalTexturePath.c_str());
				ImGui::TextDisabled("Flow: %s", emitter.material.flowTexturePath.empty() ? "<none>" : emitter.material.flowTexturePath.c_str());
				changed |= DrawVfxFloatInput("Emissive", emitter.material.emissive, 0.1f, 0.0f, 80.0f, "%.2f");
				changed |= DrawVfxFloatInput("Bloom Scale", emitter.material.bloomScale, 0.1f, 0.0f, 40.0f, "%.2f");
				changed |= DrawVfxFloatInput("Softness", emitter.material.softness, 0.02f, 0.0f, 8.0f, "%.3f");
				changed |= DrawVfxFloatInput("Depth Fade", emitter.material.depthFade, 0.02f, 0.0f, 10.0f, "%.3f");
				changed |= DrawVfxFloatInput("Noise Scale", emitter.material.noiseScale, 0.1f, 0.0f, 80.0f, "%.2f");
				changed |= DrawVfxFloatInput("Dissolve", emitter.material.dissolveStrength, 0.02f, 0.0f, 1.0f, "%.3f");
				changed |= DrawVfxFloatInput("Distortion", emitter.material.distortionStrength, 0.02f, 0.0f, 2.0f, "%.3f");
				changed |= DrawVfxIntInput("Atlas Columns", emitter.material.atlasColumns, 1, 1, 16);
				changed |= DrawVfxIntInput("Atlas Rows", emitter.material.atlasRows, 1, 1, 16);
				changed |= DrawVfxIntInput("Atlas Frame Count", emitter.atlasFrameCount, 1, 1, 256);
				changed |= DrawVfxFloatInput("Flipbook FPS", emitter.flipbookFps, 1.0f, 0.0f, 120.0f, "%.1f");
				changed |= ImGui::Checkbox("Flipbook Random Start", &emitter.flipbookRandomStart);
				changed |= ImGui::Checkbox("Two Sided", &emitter.material.twoSided);
				ImGui::TreePop();
			}
			if (ImGui::TreeNode("Ribbon / Beam")) {
				changed |= DrawVfxIntInput("Ribbon Segments", emitter.ribbonSegments, 1, 1, 128);
				changed |= DrawVfxFloatInput("Ribbon Length", emitter.ribbonLength, 0.05f, 0.0f, 40.0f, "%.3f");
				changed |= DrawVfxFloatInput("Ribbon Taper", emitter.ribbonTaper, 0.02f, 0.0f, 1.0f, "%.3f");
				changed |= DrawVfxFloatInput("Ribbon Arc", emitter.ribbonArc, 0.02f, -10.0f, 10.0f, "%.3f");
				changed |= DrawVfxFloatInput("Ribbon Noise", emitter.ribbonNoise, 0.02f, 0.0f, 20.0f, "%.3f");
				changed |= DrawVfxFloatInput("Ribbon UV Scale", emitter.ribbonUvScale, 0.02f, 0.01f, 20.0f, "%.3f");
				changed |= ImGui::Checkbox("Beam Mode", &emitter.beamMode);
				changed |= DrawVfxFloatInput("Beam Length", emitter.beamLength, 0.05f, 0.0f, 60.0f, "%.3f");
				changed |= DrawVfxFloatInput("Beam Tangent Strength", emitter.beamTangentStrength, 0.02f, 0.0f, 20.0f, "%.3f");
				changed |= DrawVfxFloatInput("Beam Endpoint Jitter", emitter.beamEndpointJitter, 0.02f, 0.0f, 10.0f, "%.3f");
				ImGui::TreePop();
			}
			if (ImGui::TreeNode("Niagara-style Modules")) {
				bool curl = (emitter.moduleFlags & VfxEmitterModule_CurlNoise) != 0;
				bool vortex = (emitter.moduleFlags & VfxEmitterModule_Vortex) != 0;
				bool dynamicMaterial = (emitter.moduleFlags & VfxEmitterModule_DynamicMaterial) != 0;
				bool orbit = (emitter.moduleFlags & VfxEmitterModule_Orbit) != 0;
				if (ImGui::Checkbox("Curl Noise", &curl)) { changed = true; }
				if (ImGui::Checkbox("Vortex", &vortex)) { changed = true; }
				if (ImGui::Checkbox("Dynamic Material", &dynamicMaterial)) { changed = true; }
				if (ImGui::Checkbox("Orbit", &orbit)) { changed = true; }
				uint32_t flags = VfxEmitterModule_None;
				flags |= curl ? VfxEmitterModule_CurlNoise : 0;
				flags |= vortex ? VfxEmitterModule_Vortex : 0;
				flags |= dynamicMaterial ? VfxEmitterModule_DynamicMaterial : 0;
				flags |= orbit ? VfxEmitterModule_Orbit : 0;
				emitter.moduleFlags = flags;
				changed |= DrawVfxFloatInput("Curl Strength", emitter.curlNoiseStrength, 0.02f, 0.0f, 40.0f, "%.3f");
				changed |= DrawVfxFloatInput("Curl Frequency", emitter.curlNoiseFrequency, 0.02f, 0.0f, 80.0f, "%.3f");
				changed |= DrawVfxFloatInput("Vortex Strength", emitter.vortexStrength, 0.02f, -40.0f, 40.0f, "%.3f");
				changed |= DrawVfxFloatInput("Vortex Radius", emitter.vortexRadius, 0.02f, 0.01f, 40.0f, "%.3f");
				changed |= DrawVfxFloatInput("Orbit Strength", emitter.orbitStrength, 0.02f, -40.0f, 40.0f, "%.3f");
				changed |= DrawVfxFloatInput("Dynamic Material Scale", emitter.dynamicMaterialScale, 0.02f, 0.0f, 20.0f, "%.3f");
				ImGui::TreePop();
			}
			if (ImGui::TreeNode("Placement")) {
				changed |= DrawVfxFloat3Input("Local Offset", emitter.localOffset, -20.0f, 20.0f);
				changed |= DrawVfxFloat3Input("Local Jitter", emitter.localJitter, 0.0f, 20.0f);
				ImGui::TreePop();
			}
			if (index < static_cast<int>(gDebugUi.editableVfxOriginalGraph.emitters.size()) && ImGui::TreeNode("Original Compare")) {
				const VfxEmitterDesc& original = gDebugUi.editableVfxOriginalGraph.emitters[static_cast<size_t>(index)];
				ImGui::TextDisabled("Original: shape=%s burst=%d spawn=%.2f life=%.2f..%.2f size=%.3f..%.3f emissive=%.2f bloom=%.2f",
					VfxParticleShapeName(original.shape),
					original.burstCount,
					original.spawnRate,
					original.lifetimeMin,
					original.lifetimeMax,
					original.startSize,
					original.endSize,
					original.material.emissive,
					original.material.bloomScale);
				ImGui::Text("Current : shape=%s burst=%d spawn=%.2f life=%.2f..%.2f size=%.3f..%.3f emissive=%.2f bloom=%.2f",
					VfxParticleShapeName(emitter.shape),
					emitter.burstCount,
					emitter.spawnRate,
					emitter.lifetimeMin,
					emitter.lifetimeMax,
					emitter.startSize,
					emitter.endSize,
					emitter.material.emissive,
					emitter.material.bloomScale);
				ImGui::TreePop();
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
		return changed;
	}

	void DrawAiVfxPreviewHistoryPanel() {
		ImGui::SeparatorText("AI / Preview Playback History");
		ImGui::TextDisabled("Uses the existing VFX preview queue. No source overwrite, no extra external playback system.");
		const bool idleReplayActive = gDebugUi.vfxPreviewMode &&
			gDebugUi.vfxPreviewAutoReplay &&
			!gDebugUi.vfxPreviewAutoReplayPaused;
		if (ImGui::RadioButton("Idle Auto Replay", idleReplayActive)) {
			gDebugUi.vfxPreviewAutoReplay = true;
			gDebugUi.vfxPreviewAutoReplayPaused = false;
			gDebugUi.vfxPreviewAutoReplayAccumulator = gDebugUi.vfxPreviewAutoReplayIntervalSeconds;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Manual Pause", !idleReplayActive)) {
			gDebugUi.vfxPreviewAutoReplay = false;
			gDebugUi.vfxPreviewAutoReplayPaused = true;
			gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f);
		ImGui::DragFloat("Replay Interval", &gDebugUi.vfxPreviewAutoReplayIntervalSeconds, 0.05f, 0.35f, 8.0f, "%.2fs");
		gDebugUi.vfxPreviewAutoReplayIntervalSeconds =
			(std::max)(0.35f, (std::min)(gDebugUi.vfxPreviewAutoReplayIntervalSeconds, 8.0f));
		if (idleReplayActive) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(0.30f, 0.95f, 0.52f, 1.0f), "Idle loop active");
		}
		else if (gDebugUi.vfxPreviewAutoReplayPaused) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.74f, 0.18f, 1.0f), "Manual pause");
		}
		if (gDebugUi.vfxPreviewHistory.empty()) {
			ImGui::TextDisabled("No preview versions yet. In VFX Preview Mode, the current editable/selected graph will seed the idle loop.");
			return;
		}
		if (gDebugUi.vfxPreviewHistorySelected < 0 ||
			gDebugUi.vfxPreviewHistorySelected >= static_cast<int>(gDebugUi.vfxPreviewHistory.size())) {
			gDebugUi.vfxPreviewHistorySelected = static_cast<int>(gDebugUi.vfxPreviewHistory.size()) - 1;
		}
		const DebugVfxPreviewHistoryItem& selected =
			gDebugUi.vfxPreviewHistory[static_cast<size_t>(gDebugUi.vfxPreviewHistorySelected)];
		ImGui::Text("Selected: #%llu %s",
			static_cast<unsigned long long>(selected.serial),
			selected.label.c_str());
		ImGui::TextDisabled("%s", selected.graphPath.c_str());
		if (ImGui::Button("Play Selected Now")) {
			QueueVfxGraphTestWithHistory(selected.graphPath, "manual_history_replay");
		}
		ImGui::SameLine();
		if (ImGui::Button("Load Selected To Editor")) {
			gDebugUi.selectedImportedVfxGraphPath = selected.graphPath;
			LoadEditableVfxGraph(selected.graphPath);
			gDebugUi.editableVfxStatus = "Loaded selected preview version into the realtime editor.";
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear History")) {
			gDebugUi.vfxPreviewHistory.clear();
			gDebugUi.vfxPreviewHistorySelected = -1;
			gDebugUi.vfxPreviewAutoReplayAccumulator = 0.0f;
			return;
		}
		ImGui::BeginChild("AiVfxPreviewHistoryList", ImVec2(0.0f, 132.0f), true);
		for (int i = 0; i < static_cast<int>(gDebugUi.vfxPreviewHistory.size()); ++i) {
			const DebugVfxPreviewHistoryItem& item = gDebugUi.vfxPreviewHistory[static_cast<size_t>(i)];
			ImGui::PushID(i);
			const bool isSelected = i == gDebugUi.vfxPreviewHistorySelected;
			std::ostringstream label;
			label << "#" << item.serial << " " << item.label << " [" << item.source << "]";
			if (ImGui::Selectable(label.str().c_str(), isSelected)) {
				gDebugUi.vfxPreviewHistorySelected = i;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				gDebugUi.vfxPreviewHistorySelected = i;
				gDebugUi.selectedImportedVfxGraphPath = item.graphPath;
				LoadEditableVfxGraph(item.graphPath);
				gDebugUi.editableVfxStatus = "Loaded selected preview version into the realtime editor.";
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", item.graphPath.c_str());
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
	}

	void DrawEditableVfxPanel() {
		bool previewMode = gDebugUi.vfxPreviewMode;
		if (ImGui::Checkbox("VFX Preview Mode", &previewMode)) {
			ApplyVfxPreviewMode(previewMode);
		}
		ImGui::SameLine();
		ImGui::TextDisabled("Isolated preview preset: hides DebugDraw/HUD noise while tuning effects.");
		if (gDebugUi.vfxPreviewMode) {
			ImGui::TextDisabled("Preview mode active. Turn it off to restore the previous debug/UI runtime settings.");
		}
		if (ImGui::Button("Load Selected To Editor")) {
			LoadEditableVfxGraph(gDebugUi.selectedImportedVfxGraphPath);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reload Editable")) {
			LoadEditableVfxGraph(gDebugUi.editableVfxGraphPath.empty() ? gDebugUi.selectedImportedVfxGraphPath : gDebugUi.editableVfxGraphPath);
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(!gDebugUi.editableVfxValid || gDebugUi.editableVfxUndoStack.empty());
		if (ImGui::Button("Undo")) {
			UndoEditableVfxChange();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!gDebugUi.editableVfxValid || gDebugUi.editableVfxRedoStack.empty());
		if (ImGui::Button("Redo")) {
			RedoEditableVfxChange();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!gDebugUi.editableVfxValid || !gDebugUi.editableVfxDirty);
		if (ImGui::Button("Revert Draft")) {
			RevertEditableVfxToOriginal();
		}
		ImGui::EndDisabled();
		if (!gDebugUi.editableVfxStatus.empty()) {
			ImGui::TextDisabled("%s", gDebugUi.editableVfxStatus.c_str());
		}
		DrawAiVfxPreviewHistoryPanel();
		if (!gDebugUi.editableVfxValid) {
			ImGui::TextDisabled("Load a .dxvfx graph first. Editing is draft-backed; source files are not overwritten until confirmed.");
			return;
		}
		ImGui::Text("Source: %s%s",
			gDebugUi.editableVfxGraphPath.c_str(),
			gDebugUi.editableVfxDirty ? " *dirty" : "");
		ImGui::TextDisabled("Draft: %s", gDebugUi.editableVfxDraftPath.c_str());
		ImGui::TextDisabled("Undo=%zu Redo=%zu", gDebugUi.editableVfxUndoStack.size(), gDebugUi.editableVfxRedoStack.size());
		if (ImGui::Button("Play Original")) {
			QueueVfxGraphTestWithHistory(gDebugUi.editableVfxGraphPath, "original");
		}
		ImGui::SameLine();
		if (ImGui::Button("Play Draft")) {
			std::error_code ec;
			if (std::filesystem::exists(std::filesystem::path(gDebugUi.editableVfxDraftPath), ec)) {
				QueueVfxGraphTestWithHistory(gDebugUi.editableVfxDraftPath, "draft");
			}
			else {
				gDebugUi.editableVfxStatus = "No draft file yet. Click Save Draft or Save Draft + Play first.";
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Draft")) {
			SaveEditableVfxDraft();
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Draft + Play")) {
			if (SaveEditableVfxDraft()) {
				QueueVfxGraphTestWithHistory(gDebugUi.editableVfxDraftPath, "saved_draft");
			}
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(!gDebugUi.editableVfxDirty);
		if (ImGui::Button("Overwrite Original...")) {
			ImGui::OpenPopup("ConfirmOverwriteVfxOriginal");
		}
		ImGui::EndDisabled();
		if (ImGui::BeginPopupModal("ConfirmOverwriteVfxOriginal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::TextWrapped("Overwrite the original .dxvfx file with the current draft?");
			ImGui::TextDisabled("%s", gDebugUi.editableVfxGraphPath.c_str());
			ImGui::Separator();
			if (ImGui::Button("Confirm Overwrite", ImVec2(160.0f, 0.0f))) {
				OverwriteEditableVfxOriginalFromDraft();
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		ImGui::SetNextItemWidth(520.0f);
		ImGui::InputText("Copy / Save-As Path", gDebugUi.editableVfxCopyPath, sizeof(gDebugUi.editableVfxCopyPath));
		if (ImGui::Button("Copy Original As New")) {
			CopyEditableVfxOriginalAsNew(gDebugUi.editableVfxCopyPath);
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Current Draft As New")) {
			SaveEditableVfxDraftAsNew(gDebugUi.editableVfxCopyPath);
		}
		ImGui::SeparatorText("Original vs Current");
		ImGui::TextDisabled("Duration %.3f -> %.3f | Emitters %zu -> %zu",
			gDebugUi.editableVfxOriginalGraph.duration,
			gDebugUi.editableVfxGraph.duration,
			gDebugUi.editableVfxOriginalGraph.emitters.size(),
			gDebugUi.editableVfxGraph.emitters.size());
		bool changed = false;
		VfxSystemDesc graphBefore = gDebugUi.editableVfxGraph;
		changed |= DrawVfxFloatInput("System Duration", gDebugUi.editableVfxGraph.duration, 0.05f, 0.01f, 60.0f, "%.3f");
		ImGui::TextDisabled("Emitters: %zu | imported report: %s",
			gDebugUi.editableVfxGraph.emitters.size(),
			gDebugUi.editableVfxReport.Summary().c_str());
		ImGui::BeginChild("EditableVfxEmitterEditor", ImVec2(0.0f, 360.0f), true);
		for (int i = 0; i < static_cast<int>(gDebugUi.editableVfxGraph.emitters.size()); ++i) {
			changed |= DrawVfxEmitterEditor(gDebugUi.editableVfxGraph.emitters[static_cast<size_t>(i)], i);
		}
		ImGui::EndChild();
		if (changed) {
			CommitEditableVfxChange(graphBefore);
		}
		if (gDebugUi.vfxPreviewMode && (changed || ImGui::IsAnyItemActive())) {
			gDebugUi.vfxPreviewAutoReplayHoldSeconds =
				(std::max)(gDebugUi.vfxPreviewAutoReplayHoldSeconds, 0.75f);
		}
	}

	struct DebugVfxGraphSummary {
		bool valid = false;
		std::string path;
		std::string name;
		std::string summary;
		size_t emitterCount = 0;
		size_t textureCount = 0;
		size_t materialLayerCount = 0;
		size_t dynamicCurveCount = 0;
		size_t ribbonCount = 0;
		size_t beamCount = 0;
		size_t meshProxyCount = 0;
		size_t flipbookCount = 0;
		size_t continuousCount = 0;
		size_t sortedEmitterCount = 0;
		size_t customSortEmitterCount = 0;
		int runtimeReadinessScore = 0;
		uint32_t moduleFlags = VfxEmitterModule_None;
		std::vector<std::string> emitterRows;
		std::vector<std::string> runtimeCapabilityRows;
		std::vector<std::string> warnings;
		std::vector<std::string> errors;
	};

	DebugVfxGraphSummary BuildDebugVfxGraphSummary(const std::string& graphPath) {
		DebugVfxGraphSummary result = {};
		result.path = graphPath;
		VfxSystemDesc graph = {};
		VfxImportReport report = {};
		if (!LoadVfxSystemFromDxVfx(graphPath.c_str(), graph, &report)) {
			result.errors = report.errors;
			if (result.errors.empty()) {
				result.errors.push_back("Unable to load dxvfx graph.");
			}
			return result;
		}
		result.valid = true;
		result.name = graph.name;
		result.summary = report.Summary();
		result.emitterCount = graph.emitters.size();
		result.textureCount = report.textureRefCount;
		for (const VfxEmitterDesc& emitter : graph.emitters) {
			result.moduleFlags |= emitter.moduleFlags;
			result.ribbonCount += (emitter.shape == VfxParticleShape::Ribbon || emitter.ribbonSegments > 1) ? 1u : 0u;
			result.beamCount += (emitter.beamMode || emitter.beamLength > 0.0f) ? 1u : 0u;
			result.meshProxyCount += emitter.shape == VfxParticleShape::MeshProxy ? 1u : 0u;
			result.flipbookCount += (emitter.shape == VfxParticleShape::TextureAtlas || emitter.atlasFrameCount > 1) ? 1u : 0u;
			result.continuousCount += emitter.spawnRate > 0.01f ? 1u : 0u;
			result.sortedEmitterCount += emitter.sortMode != VfxSortMode::None ? 1u : 0u;
			result.customSortEmitterCount += (emitter.sortMode == VfxSortMode::AgeAscending || emitter.sortMode == VfxSortMode::AgeDescending) ? 1u : 0u;
			const size_t emitterCurveCount =
				(emitter.colorOverLife.Empty() ? 0u : 1u) +
				(emitter.sizeOverLife.Empty() ? 0u : 1u) +
				(emitter.emissiveOverLife.Empty() ? 0u : 1u) +
				(emitter.dissolveOverLife.Empty() ? 0u : 1u) +
				(emitter.distortionOverLife.Empty() ? 0u : 1u) +
				(emitter.uvScrollOverLife.Empty() ? 0u : 1u);
			result.dynamicCurveCount += emitterCurveCount;
			const bool hasMaterialLayer =
				!emitter.material.noiseTexturePath.empty() ||
				!emitter.material.normalTexturePath.empty() ||
				!emitter.material.flowTexturePath.empty() ||
				emitter.material.dissolveStrength > 0.0f ||
				emitter.material.distortionStrength > 0.0f ||
				emitter.material.materialFlags != 0 ||
				!emitter.colorOverLife.Empty() ||
				!emitter.sizeOverLife.Empty() ||
				!emitter.emissiveOverLife.Empty() ||
				!emitter.dissolveOverLife.Empty() ||
				!emitter.distortionOverLife.Empty() ||
				!emitter.uvScrollOverLife.Empty();
			result.materialLayerCount += hasMaterialLayer ? 1u : 0u;
			std::ostringstream row;
			row << emitter.name
				<< " | " << VfxParticleShapeName(emitter.shape)
				<< " burst=" << emitter.burstCount
				<< " rate=" << emitter.spawnRate
				<< " life=" << emitter.lifetimeMin << "-" << emitter.lifetimeMax
				<< " sort=" << VfxSortModeName(emitter.sortMode)
				<< " modules=" << VfxModuleFlagsSummary(emitter.moduleFlags);
			if (!emitter.material.texturePath.empty()) {
				row << " tex=" << ShortFileName(emitter.material.texturePath);
			}
			if (!emitter.material.noiseTexturePath.empty()) {
				row << " noise=" << ShortFileName(emitter.material.noiseTexturePath);
			}
			if (!emitter.material.normalTexturePath.empty()) {
				row << " normal=" << ShortFileName(emitter.material.normalTexturePath);
			}
			if (!emitter.material.flowTexturePath.empty()) {
				row << " flow=" << ShortFileName(emitter.material.flowTexturePath);
			}
			if (emitter.shape == VfxParticleShape::TextureAtlas || emitter.atlasFrameCount > 1) {
				row << " subuv=" << emitter.material.atlasColumns << "x" << emitter.material.atlasRows
					<< " frames=" << emitter.atlasFrameCount
					<< " fps=" << emitter.flipbookFps;
			}
			if (emitter.shape == VfxParticleShape::MeshProxy) {
				row << " mesh=" << (emitter.meshPath.empty() ? "<proxy>" : ShortFileName(emitter.meshPath))
					<< " scale=" << emitter.meshScale
					<< " spin=" << emitter.meshSpin;
			}
			if (hasMaterialLayer) {
				row << " layers=";
				row << (!emitter.material.noiseTexturePath.empty() ? "N" : "-");
				row << (!emitter.material.normalTexturePath.empty() ? "B" : "-");
				row << (!emitter.material.flowTexturePath.empty() ? "F" : "-");
				row << (emitter.material.dissolveStrength > 0.0f ? "D" : "-");
				row << (emitter.material.distortionStrength > 0.0f ? "X" : "-");
				row << (!emitter.colorOverLife.Empty() ? "c" : "-");
				row << (!emitter.sizeOverLife.Empty() ? "s" : "-");
				row << (!emitter.emissiveOverLife.Empty() ? "e" : "-");
				row << (!emitter.dissolveOverLife.Empty() ? "d" : "-");
				row << (!emitter.distortionOverLife.Empty() ? "x" : "-");
				row << (!emitter.uvScrollOverLife.Empty() ? "u" : "-");
			}
			if (emitter.beamMode || emitter.beamLength > 0.0f) {
				row << " beamLen=" << emitter.beamLength
					<< " jitter=" << emitter.beamEndpointJitter;
			}
			result.emitterRows.push_back(row.str());
			if (emitter.shape == VfxParticleShape::MeshProxy && emitter.meshPath.empty()) {
				result.warnings.push_back(emitter.name + ": MeshProxy has no meshPath; using built-in shard shape.");
			}
			else if (emitter.shape == VfxParticleShape::MeshProxy) {
				result.warnings.push_back(emitter.name + ": meshPath is preserved; renderer uses built-in mesh proxy until full GLB mesh-particle draw is connected.");
			}
			if (emitter.shape == VfxParticleShape::TextureAtlas && emitter.atlasFrameCount <= 1 && emitter.flipbookFps <= 0.0f) {
				result.warnings.push_back(emitter.name + ": TextureAtlas has no SubUV/flipbook motion.");
			}
			if (emitter.moduleFlags == VfxEmitterModule_None &&
				(emitter.shape == VfxParticleShape::Smoke || emitter.shape == VfxParticleShape::MeshProxy)) {
				result.warnings.push_back(emitter.name + ": no runtime module; smoke/aura may look too static.");
			}
		}
		int score = 35;
		score += result.textureCount > 0 ? 10 : 0;
		score += result.materialLayerCount > 0 ? 15 : 0;
		score += result.dynamicCurveCount > 0 ? 15 : 0;
		score += result.flipbookCount > 0 ? 10 : 0;
		score += (result.ribbonCount + result.beamCount + result.meshProxyCount) > 0 ? 10 : 0;
		score += result.moduleFlags != VfxEmitterModule_None ? 10 : 0;
		score += result.continuousCount > 0 ? 5 : 0;
		score += result.customSortEmitterCount > 0 ? 5 : 0;
		score -= static_cast<int>(result.warnings.size()) * 5;
		result.runtimeReadinessScore = (std::max)(0, (std::min)(100, score));
		{
			const size_t nonSpriteLike = (std::min)(result.emitterCount, result.ribbonCount + result.meshProxyCount);
			const size_t spriteLike = result.emitterCount - nonSpriteLike;
			std::ostringstream row;
			row << "Sprite-like emitters: " << spriteLike
				<< " | flipbook=" << result.flipbookCount
				<< " | status=" << (result.flipbookCount > 0 ? "SubUV capable" : "static sprites only");
			result.runtimeCapabilityRows.push_back(row.str());
		}
		{
			std::ostringstream row;
			row << "Ribbon / beam emitters: " << result.ribbonCount
				<< " / " << result.beamCount
				<< " | status=" << (result.beamCount > 0 ? "endpoint beam approximation" : "ribbon strip approximation");
			result.runtimeCapabilityRows.push_back(row.str());
		}
		{
			std::ostringstream row;
			row << "Mesh proxy emitters: " << result.meshProxyCount
				<< " | status=" << (result.meshProxyCount > 0 ? "built-in proxy, not source GLB mesh yet" : "none");
			result.runtimeCapabilityRows.push_back(row.str());
		}
		{
			std::ostringstream row;
			row << "Dynamic material curves: " << result.dynamicCurveCount
				<< " | status=" << (result.dynamicCurveCount > 0 ? "emissive/dissolve/distortion/uv-scroll active" : "no runtime curves");
			result.runtimeCapabilityRows.push_back(row.str());
		}
		{
			std::ostringstream row;
			row << "Continuous emitters: " << result.continuousCount
				<< " | modules=" << VfxModuleFlagsSummary(result.moduleFlags);
			result.runtimeCapabilityRows.push_back(row.str());
		}
		{
			std::ostringstream row;
			row << "Transparent sorting: " << result.sortedEmitterCount
				<< " | custom NormalizedAge=" << result.customSortEmitterCount
				<< " | status=" << (result.customSortEmitterCount > 0 ? "Niagara custom sort approximated" : "depth/back-to-front or stable order");
			result.runtimeCapabilityRows.push_back(row.str());
		}
		return result;
	}

	void DrawGameplayPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		ImGui::Text("Gameplay demo: %s", data.gameplayDemoEnabled ? "enabled" : "disabled");
		ImGui::Text("Stress test: %s", data.stressTestEnabled ? "enabled" : "disabled");
		ImGui::Text("Player: %s", data.gameplayPlayerAlive ? "alive" : "none");
		if (ImGui::Button("Kill Player")) {
			gDebugUi.playerKillRequested = true;
		}
		ImGui::SameLine();
		if (ImGui::Button("Respawn Player")) {
			gDebugUi.playerRespawnRequested = true;
		}
		ImGui::Checkbox("Gameplay HUD overlay", &settings.gameplayHud);
		ImGui::SameLine();
		ImGui::Checkbox("Route guide VFX", &settings.routeGuideVfx);
		ImGui::SameLine();
		ImGui::Checkbox("CubeRigV1 test panel", &settings.cubeRigV1GameplayPanel);
		ImGui::Checkbox("Effects pipeline", &settings.effectsEnabled);
		ImGui::SameLine();
		ImGui::Checkbox("Effects debug", &settings.effectsDebug);
		ImGui::SeparatorText("D18.1 Living World");
		ImGui::Text("Visible=%d Initialized=%d Time=%.2f",
			data.isekaiLivingWorldVisible ? 1 : 0,
			data.isekaiLivingWorldInitialized ? 1 : 0,
			data.isekaiLivingWorldWorldTime);
		ImGui::Text("Actors %u | Zones %u | POI %u | Facts %u | Pending events %u | Summaries %u | Perception checks %u",
			data.isekaiLivingWorldLivingActorCount,
			data.isekaiLivingWorldZoneCount,
			data.isekaiLivingWorldPoiCount,
			data.isekaiLivingWorldWorldFactCount,
			data.isekaiLivingWorldPendingEventCount,
			data.isekaiLivingWorldSummaryCount,
			data.isekaiLivingWorldPerceptionChecksPerFrame);
		ImGui::Text("D18.1D content counts: townNpcCount %u | roadTravelerCount %u | wildCreatureCount %u",
			data.isekaiLivingWorldTownNpcCount,
			data.isekaiLivingWorldRoadTravelerCount,
			data.isekaiLivingWorldWildCreatureCount);
		ImGui::Text("D18.1J route %s | threat %.2f | actor %u | camp poi %u",
			data.isekaiLivingWorldRouteSafetyState.c_str(),
			data.isekaiLivingWorldRoadThreatLevel,
			data.isekaiLivingWorldActiveThreatActorId,
			data.isekaiLivingWorldActiveCampThreatPoiId);
		ImGui::Text("NPC reactions: caravan waiting %u | traveler fleeing %u | guard alert %u investigating %u",
			data.isekaiLivingWorldCaravanWaitingCount,
			data.isekaiLivingWorldTravelerFleeingCount,
			data.isekaiLivingWorldGuardAlertCount,
			data.isekaiLivingWorldGuardInvestigatingCount);
		ImGui::Text("Reaction HUD visible=%d ready=%d | summary=%s",
			data.isekaiLivingWorldReactionHudVisible ? 1 : 0,
			data.isekaiLivingWorldReactionHudReady ? 1 : 0,
			data.isekaiLivingWorldSummaryTitle.c_str());
		for (const std::string& line : data.isekaiLivingWorldNpcReactionLines) {
			ImGui::BulletText("%s", line.c_str());
		}
		if (!data.isekaiLivingWorldFactsLine.empty() || !data.isekaiLivingWorldReactionsLine.empty()) {
			ImGui::TextDisabled("%s", data.isekaiLivingWorldFactsLine.c_str());
			ImGui::TextDisabled("%s", data.isekaiLivingWorldReactionsLine.c_str());
		}
		ImGui::SeparatorText("D18.1I Player Known Intel");
		ImGui::Text("Active %u | Expired %u | Resolved %u | Hostile %u | Route %u | Camp %u",
			data.isekaiOverworldActiveIntelCount,
			data.isekaiOverworldExpiredIntelCount,
			data.isekaiOverworldResolvedIntelCount,
			data.isekaiOverworldHostileIntelCount,
			data.isekaiOverworldRouteIntelCount,
			data.isekaiOverworldCampRumorIntelCount);
		ImGui::Text("Last source: %s", data.isekaiOverworldLastIntelSource.c_str());
		if (!data.isekaiOverworldLastIntelText.empty()) {
			ImGui::TextWrapped("Last intel: %s", data.isekaiOverworldLastIntelText.c_str());
		}
		if (!data.isekaiOverworldLastIntelStatusChange.empty()) {
			ImGui::TextDisabled("Last change: %s", data.isekaiOverworldLastIntelStatusChange.c_str());
		}
		if (ImGui::TreeNode("Overworld Intel Records")) {
			for (const DebugUiOverworldIntelEntry& intel : data.isekaiOverworldIntelRecords) {
				ImGui::PushID(static_cast<int>(intel.intelId));
				ImGui::BulletText("#%u %s | %s | %s | source actor %u | party %u poi %u zone %s | count %d | confidence %.2f | observations %u",
					intel.intelId,
					intel.type.c_str(),
					intel.source.c_str(),
					intel.status.c_str(),
					intel.sourceActorId,
					intel.targetPartyId,
					intel.targetPoiId,
					intel.zoneId.c_str(),
					intel.estimatedCount,
					intel.confidence,
					intel.observationCount);
				ImGui::TextDisabled("  approx %.1f %.1f %.1f radius %.1f | created %.2f updated %.2f expires %.2f",
					intel.approximatePosition.x,
					intel.approximatePosition.y,
					intel.approximatePosition.z,
					intel.approximateRadius,
					intel.createdTime,
					intel.lastUpdatedTime,
					intel.expireTime);
				ImGui::Indent();
				ImGui::TextWrapped("%s", intel.displayText.c_str());
				ImGui::Unindent();
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		ImGui::SeparatorText("D18.1K Town Rumor / Greenfall Reaction");
		ImGui::Text("Rumors %u | Active %u | Stale %u | Resolved %u | Expired %u | Mood %s",
			data.isekaiTownRumorCount,
			data.isekaiActiveTownRumorCount,
			data.isekaiStaleTownRumorCount,
			data.isekaiResolvedTownRumorCount,
			data.isekaiExpiredTownRumorCount,
			data.isekaiGreenfallTownMood.c_str());
		ImGui::Text("Last rumor: %s", data.isekaiLastRumorGenerated.c_str());
		if (!data.isekaiLastRumorSource.empty()) {
			ImGui::TextDisabled("Source: %s", data.isekaiLastRumorSource.c_str());
		}
		ImGui::Text("Duplicate suppressed %u | NPC candidates %u | shown %u",
			data.isekaiDuplicateRumorSuppressedCount,
			data.isekaiNpcReactionCandidateCount,
			data.isekaiNpcReactionShownCount);
		if (ImGui::TreeNode("Town Rumor Records")) {
			for (const DebugUiTownRumorEntry& rumor : data.isekaiTownRumorRecords) {
				ImGui::PushID(static_cast<int>(rumor.rumorId));
				ImGui::BulletText("#%u %s | %s | intel %u fact %u:%s event %llu party %u zone %u/%s poi %u/%s confidence %.2f spread %.1f heard %u",
					rumor.rumorId,
					rumor.type.c_str(),
					rumor.status.c_str(),
					rumor.sourceIntelId,
					rumor.sourceFactId,
					rumor.sourceFact.c_str(),
					static_cast<unsigned long long>(rumor.sourceEventId),
					rumor.sourcePartyId,
					rumor.zoneId,
					rumor.zoneKey.c_str(),
					rumor.poiId,
					rumor.poiKey.c_str(),
					rumor.confidence,
					rumor.spreadScore,
					rumor.heardCount);
				ImGui::TextDisabled("  created %.2f updated %.2f stale %.2f expire %.2f resolved %.2f",
					rumor.createdTime,
					rumor.lastUpdatedTime,
					rumor.staleTime,
					rumor.expireTime,
					rumor.resolvedTime);
				ImGui::TextDisabled("  heardFrom: %s | age: %s | tone: %s",
					rumor.heardFrom.c_str(),
					rumor.ageLabel.c_str(),
					rumor.emotionalTone.c_str());
				ImGui::TextWrapped("  %s", rumor.shortText.c_str());
				if (!rumor.publicLine.empty()) {
					ImGui::TextWrapped("  public: %s", rumor.publicLine.c_str());
				}
				if (!rumor.debugReason.empty()) {
					ImGui::TextDisabled("  debug: %s", rumor.debugReason.c_str());
				}
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("NPC Reaction Projection")) {
			for (const DebugUiTownNpcReactionEntry& reaction : data.isekaiTownNpcReactionProjection) {
				ImGui::BulletText("actor %u %s | candidates %u | style %s | source rumor %u fact %u:%s | spread %.1f | last %.2f cooldown %.2f",
					reaction.actorId,
					reaction.actorType.c_str(),
					reaction.availableReactionCount,
					reaction.reactionStyle.c_str(),
					reaction.sourceRumorId,
					reaction.sourceFactId,
					reaction.sourceFact.c_str(),
					reaction.sourceSpreadScore,
					reaction.lastReactionTime,
					reaction.reactionCooldown);
				if (!reaction.sourceHeardFrom.empty() || !reaction.sourceAgeLabel.empty() || !reaction.sourceEmotionalTone.empty()) {
					ImGui::TextDisabled("  source: %s | age: %s | tone: %s",
						reaction.sourceHeardFrom.c_str(),
						reaction.sourceAgeLabel.c_str(),
						reaction.sourceEmotionalTone.c_str());
				}
				if (!reaction.sourcePublicLine.empty()) {
					ImGui::TextWrapped("  source public: %s", reaction.sourcePublicLine.c_str());
				}
				ImGui::TextWrapped("  %s", reaction.selectedReactionText.c_str());
			}
			ImGui::TreePop();
		}
		ImGui::SeparatorText("D18.1L Tavern / Adventurer Guild Life Projection");
		ImGui::Text("Tavern NPC %u | Guild NPC %u | Tavern candidates %u | Guild reports %u | projections %u",
			data.isekaiTavernNpcCount,
			data.isekaiGuildNpcCount,
			data.isekaiTavernEligibleRumorCount,
			data.isekaiGuildEligibleReportCount,
			data.isekaiRumorPresentationProjectionCount);
		ImGui::Text("Shown: tavern %u | guild %u | active tavern rumor %u | active guild report %u",
			data.isekaiTavernConversationShownCount,
			data.isekaiGuildReportShownCount,
			data.isekaiActiveTavernRumorId,
			data.isekaiActiveGuildReportRumorId);
		ImGui::TextDisabled("Last speakers: tavern %s | guild %s",
			data.isekaiLastTavernSpeakerType.c_str(),
			data.isekaiLastGuildSpeakerType.c_str());
		auto drawPresentationList =
			[](const char* title, const std::vector<DebugUiTownLifePresentationEntry>& entries) {
			if (!ImGui::TreeNode(title)) {
				return;
			}
			for (const DebugUiTownLifePresentationEntry& entry : entries) {
				ImGui::BulletText("sourceRumor %u | %s | %s | speaker %s/%s | status %s | conf %.2f | priority %.1f | eligible %s",
					entry.sourceRumorId,
					entry.context.c_str(),
					entry.presentationStyle.c_str(),
					entry.speakerType.c_str(),
					entry.speakerRole.c_str(),
					entry.rumorStatus.c_str(),
					entry.confidence,
					entry.displayPriority,
					entry.isEligible ? "yes" : "no");
				ImGui::TextWrapped("  short: %s", entry.shortLine.c_str());
				ImGui::TextWrapped("  full: %s", entry.fullLine.c_str());
				if (!entry.debugReason.empty()) {
					ImGui::TextDisabled("  debug: %s", entry.debugReason.c_str());
				}
			}
			ImGui::TreePop();
		};
		drawPresentationList("Town Rumor Presentations", data.isekaiTownLifePresentations);
		drawPresentationList("Tavern Rumor Projection", data.isekaiTavernRumorProjection);
		drawPresentationList("Guild Report Projection", data.isekaiGuildReportProjection);
		if (ImGui::TreeNode("Facility NPC States")) {
			for (const DebugUiTownLifeFacilityNpcEntry& npc : data.isekaiTownLifeFacilityNpcStates) {
				ImGui::BulletText("actor %u | %s/%s | anchor %s | state %s | interact %s | selectedRumor %u | last %.2f",
					npc.actorId,
					npc.facility.c_str(),
					npc.role.c_str(),
					npc.currentAnchorId.c_str(),
					npc.lifeState.c_str(),
					npc.interactionAvailable ? "yes" : "no",
					npc.selectedRumorId,
					npc.lastInteractionTime);
			}
			ImGui::TreePop();
		}
		ImGui::SeparatorText("D18.1J++ Regional Overworld Parties");
		ImGui::Text("Regions %u | Nodes %u | Routes %u | Greenfall node %u | MajorTown node %u",
			data.isekaiRegionalOverworldRegionCount,
			data.isekaiRegionalOverworldNodeCount,
			data.isekaiRegionalOverworldRouteCount,
			data.isekaiRegionalOverworldGreenfallNodeId,
			data.isekaiRegionalOverworldMajorTownNodeId);
		ImGui::Text("Parties: trader %u | traveler %u | caravan %u | adventurer %u | guard %u | hostile %u | reinf %u",
			data.isekaiRegionalActiveTradePartyCount,
			data.isekaiRegionalActiveTravelerPartyCount,
			data.isekaiRegionalActiveMerchantCaravanCount,
			data.isekaiRegionalActiveAdventurerPartyCount,
			data.isekaiRegionalActiveGuardPatrolCount,
			data.isekaiRegionalActiveHostilePartyCount,
			data.isekaiRegionalActiveReinforcementCount);
		ImGui::Text("Contacts %u | AutoResolve %u | Perception checks %u | Reinforcement req/success/return %u/%u/%u",
			data.isekaiRegionalPartyContactCount,
			data.isekaiRegionalAutoResolveCount,
			data.isekaiRegionalPartyPerceptionChecksPerFrame,
			data.isekaiRegionalGuardReinforcementRequestCount,
			data.isekaiRegionalGuardReinforcementSuccessCount,
			data.isekaiRegionalGuardReinforcementReturnCount);
		if (data.isekaiGuildCompanyChartered) {
			ImGui::SeparatorText("Adventurer Guild Company");
			ImGui::Text("%s | %s rank | %s%s | members %d wounded %d | fatigue %d | renown %d",
				data.isekaiGuildCompanyName.c_str(), data.isekaiGuildCompanyRank.c_str(),
				data.isekaiGuildCompanyState.c_str(), data.isekaiGuildCompanyPlayerLed ? " | PLAYER-LED" : "",
				data.isekaiGuildCompanyMembers,
				data.isekaiGuildCompanyWounded, data.isekaiGuildCompanyFatigue,
				data.isekaiGuildCompanyRenown);
			ImGui::TextDisabled("%s", data.isekaiGuildCompanyComposition.c_str());
			ImGui::TextWrapped("Roster: %s", data.isekaiGuildCompanyRoster.c_str());
			ImGui::TextDisabled("%s", data.isekaiGuildCompanyPreparation.c_str());
			ImGui::TextDisabled("%s", data.isekaiGuildCompanyHomecomingLine.c_str());
			ImGui::TextDisabled("%s", data.isekaiGuildCompanyLegacyRequestLine.c_str());
			if (!data.isekaiGuildCompanyRelationshipLine.empty()) {
				ImGui::TextWrapped("Relationships: %s", data.isekaiGuildCompanyRelationshipLine.c_str());
			}
			if (data.isekaiGuildCompanyHomecomingActive) {
				ImGui::TextColored(ImVec4(0.80f, 0.72f, 0.38f, 1.0f), "Named homecoming quest active");
			}
			if (data.isekaiGuildCompanyLegacyRequestActive) {
				ImGui::TextColored(ImVec4(0.90f, 0.58f, 0.28f, 1.0f), "Relationship legacy request active");
			}
			ImGui::Text("Camp activities %d | personal request %s",
				data.isekaiGuildCompanyCampActivityCount,
				data.isekaiGuildCompanyCampEventPending ? "PENDING" : "none");
			if (!data.isekaiGuildCompanyLastCampEvent.empty()) {
				ImGui::TextWrapped("Camp: %s", data.isekaiGuildCompanyLastCampEvent.c_str());
			}
			if (data.isekaiGuildCompanyActive || data.isekaiGuildCompanyReadyToReport) {
				ImGui::Text("Expedition: %s | risk %d%% | estimated success %d%%",
					data.isekaiGuildCompanyExpedition.c_str(), data.isekaiGuildCompanyRiskPercent,
					data.isekaiGuildCompanySuccessChancePercent);
			}
			if (!data.isekaiGuildCompanyOutcome.empty()) {
				ImGui::TextWrapped("Outcome: %s", data.isekaiGuildCompanyOutcome.c_str());
			}
		}
		if (!data.isekaiSunglassCompactState.empty()) {
			ImGui::SeparatorText("Sunglass Compact");
			ImGui::Text("%s%s%s", data.isekaiSunglassCompactState.c_str(),
				data.isekaiSunglassCompactReadyToReport ? " | REPORT READY" : "",
				data.isekaiSunglassCompactEventPending ? " | MEMBER PETITION" : "");
			ImGui::TextDisabled("%s", data.isekaiSunglassCompactProgress.c_str());
			ImGui::Text("Council %d | caravan %d | Red Scorpion hostility %d",
				data.isekaiSunglassCouncilStanding, data.isekaiSunglassCaravanStanding,
				data.isekaiSunglassRedScorpionHostility);
			if (!data.isekaiSunglassCompactFaction.empty()) {
				ImGui::TextWrapped("Faction: %s", data.isekaiSunglassCompactFaction.c_str());
			}
			if (!data.isekaiSunglassCompactPressure.empty()) {
				ImGui::TextWrapped("Pressure: %s", data.isekaiSunglassCompactPressure.c_str());
			}
			if (!data.isekaiSunglassCompactOutcome.empty()) {
				ImGui::TextWrapped("Last outcome: %s", data.isekaiSunglassCompactOutcome.c_str());
			}
		}
		if (!data.isekaiDuskwoodRegionalServiceLine.empty() || !data.isekaiFrostmereRegionalServiceLine.empty() ||
			!data.isekaiSunglassRegionalServiceLine.empty()) {
			ImGui::SeparatorText("Regional Services and Crises");
			if (!data.isekaiDuskwoodRegionalServiceLine.empty()) {
				ImGui::TextWrapped("Duskwood: %s", data.isekaiDuskwoodRegionalServiceLine.c_str());
			}
			if (!data.isekaiFrostmereRegionalServiceLine.empty()) {
				ImGui::TextWrapped("Frostmere: %s", data.isekaiFrostmereRegionalServiceLine.c_str());
			}
			if (!data.isekaiSunglassRegionalServiceLine.empty()) {
				ImGui::TextWrapped("Sunglass: %s", data.isekaiSunglassRegionalServiceLine.c_str());
			}
		}
		if (ImGui::TreeNode("Regional Nodes")) {
			for (const DebugUiRegionalOverworldNodeEntry& node : data.isekaiRegionalOverworldNodes) {
				ImGui::BulletText("#%u %s | %s | parties %u | flow D/A %u/%u | danger %.2f | supply/security/jobs %.2f/%.2f/%.2f | visitors %u | pos %.1f %.1f %.1f r %.1f",
					node.nodeId,
					node.name.c_str(),
					node.type.c_str(),
					node.activePartiesInside,
					node.departedToday,
					node.arrivedToday,
					node.dangerLevelNearby,
					node.supplyLevel,
					node.securityLevel,
					node.questPressure,
					node.visitorCount,
					node.position.x,
					node.position.y,
					node.position.z,
					node.radius);
				ImGui::TextDisabled("  Region %u %s", node.regionId, node.regionName.c_str());
				if (!node.lastVisitSummary.empty()) {
					ImGui::TextDisabled("  Last visitor: %s | %s", node.lastVisitor.c_str(), node.lastVisitSummary.c_str());
				}
				if (!node.lastReportSummary.empty()) {
					ImGui::TextDisabled("  Reports %u | source party %u %s | %s",
						node.reportCount,
						node.lastReportPartyId,
						node.lastReportLeader.c_str(),
						node.lastReportSummary.c_str());
				}
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Regional Routes")) {
			for (const DebugUiRegionalOverworldRouteEntry& route : data.isekaiRegionalOverworldRoutes) {
				ImGui::BulletText("#%u %s | %u -> %u | %s danger %.2f | parties %u | guard %.2f | waypoints %u",
					route.routeId,
					route.name.c_str(),
					route.fromNodeId,
					route.toNodeId,
					route.safetyState.c_str(),
					route.dangerLevel,
					route.activePartiesOnRoute,
					route.guardCoverage,
					route.waypointCount);
				ImGui::TextDisabled("  Region %u %s", route.regionId, route.regionName.c_str());
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Regional Parties")) {
			for (const DebugUiRegionalOverworldPartyEntry& party : data.isekaiRegionalOverworldParties) {
				ImGui::BulletText("#%u %s | %s | %s | %s | %s | size %d wounded %d power %.1f sense %.1f",
					party.partyId,
					party.name.c_str(),
					party.type.c_str(),
					party.role.c_str(),
					party.relationToPlayer.c_str(),
					party.intent.c_str(),
					party.memberCount,
					party.woundedCount,
					party.partyPower,
					party.perceptionRadius);
				ImGui::TextDisabled("  leader %s | origin %s | %s | %s | remembers player %s | trust %d | completed %u",
					party.leaderName.c_str(),
					party.originLabel.c_str(),
					party.temperament.c_str(),
					party.condition.c_str(),
					party.recognizesPlayer ? "yes" : "no",
					party.relationshipTrust,
					party.completedPlayerContracts);
				if (party.hiredByPlayer) {
					ImGui::TextDisabled("  escort contract active | %.1fs remaining | paid %d gold",
						party.escortSecondsRemaining,
						party.escortPricePaid);
				}
				ImGui::TextDisabled("  state %s | route %u progress %.2f | home %u targetNode %u safe %u targetParty %u threat %u reinf %d source %u | pos %.1f %.1f %.1f",
					party.stateLabel.c_str(),
					party.currentRouteId,
					party.routeProgress,
					party.homeNodeId,
					party.targetNodeId,
					party.safeNodeId,
					party.targetPartyId,
					party.threatPartyId,
					party.isReinforcement ? 1 : 0,
					party.reinforcementSourceTownId,
					party.position.x,
					party.position.y,
					party.position.z);
				ImGui::TextDisabled("  Region %u %s", party.regionId, party.regionName.c_str());
				if (!party.lastContactEvent.empty()) {
					ImGui::TextWrapped("  last contact: %s", party.lastContactEvent.c_str());
				}
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Regional Simulation Budget")) {
			for (const DebugUiRegionalOverworldRegionEntry& region : data.isekaiRegionalOverworldRegions) {
				ImGui::BulletText("#%u %s | %s / %s | %s | parties %u (hostile %u/civilian %u) | supply %.2f security %.2f danger %.2f jobs %.2f | tick %s/%u every %.2fs",
					region.regionId,
					region.name.c_str(),
					region.majorFactionName.c_str(),
					region.localAuthorityName.c_str(),
					region.simulationTier.c_str(),
					region.activePartyCount,
					region.activeHostilePartyCount,
					region.activeCivilianPartyCount,
					region.supplyLevel,
					region.securityLevel,
					region.dangerLevel,
					region.questPressure,
					region.simulationTick ? "yes" : "no",
					region.simulationTickCount,
					region.nextThinkInterval);
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Regional Contacts")) {
			for (const DebugUiRegionalOverworldContactEntry& contact : data.isekaiRegionalOverworldContacts) {
				ImGui::BulletText("#%u %s | party %u vs %u | power %.1f / %.1f | t %.2f",
					contact.contactId,
					contact.type.c_str(),
					contact.partyA,
					contact.partyB,
					contact.partyAPower,
					contact.partyBPower,
					contact.timestamp);
				ImGui::TextWrapped("  %s", contact.result.c_str());
			}
			ImGui::TreePop();
		}
		if (ImGui::Button("Reset Living World")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::Reset });
		}
		ImGui::SameLine();
		if (ImGui::Button("Init Greenfall")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::InitializeGreenfallPrototype, InvalidWorldFactId, 0, "debug_ui" });
		}
		ImGui::SameLine();
		if (ImGui::Button("Emit CampCleared")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::EmitCampClearedDebugEvent });
		}
		if (ImGui::Button("Emit ResourceCollected")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::EmitResourceCollectedDebugEvent });
		}
		ImGui::SameLine();
		if (ImGui::Button("Emit Traveler Attack")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::EmitTravelerAttackedDebugEvent });
		}
		if (ImGui::Button("Set clearedGoblinCamp01 = 1")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::SetFactClearedGoblinCamp01, LivingWorldFacts::ClearedGoblinCamp01(), 1, "debug_ui" });
		}
		ImGui::SameLine();
		if (ImGui::Button("Set collectedGlowMushroom = 1")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::SetFactCollectedGlowMushroom, LivingWorldFacts::CollectedGlowMushroom(), 1, "debug_ui" });
		}
		if (ImGui::Button("Set visitedOldRuinsEntrance = 1")) {
			QueueIsekaiSandboxLivingWorldDebugCommand({ LivingWorldDebugCommandType::SetFactVisitedOldRuinsEntrance, LivingWorldFacts::VisitedOldRuinsEntrance(), 1, "debug_ui" });
		}
		if (ImGui::TreeNode("Recent World Events")) {
			for (const WorldEventDebugEntry& event : data.isekaiLivingWorldRecentEvents) {
				ImGui::BulletText("%s | actor %u target %u poi %u zone %u | t=%.2f | %s",
					event.typeName.c_str(),
					event.actorId,
					event.targetActorId,
					event.poiId,
					event.zoneId,
					event.timestamp,
					event.debugLabel.c_str());
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("World Facts")) {
			for (const WorldFactDebugEntry& fact : data.isekaiLivingWorldWorldFacts) {
				ImGui::BulletText("%s = %d | %s | source %s",
					fact.key.c_str(),
					fact.value,
					fact.debugName.c_str(),
					fact.source.c_str());
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Living Actors")) {
			for (const LivingActorDebugEntry& actor : data.isekaiLivingWorldActors) {
				ImGui::BulletText("#%u %s | %s | state %s / %s | mask 0x%08X | zone %u | target %u | pos %.1f %.1f %.1f | dst %.1f %.1f %.1f | next %.2f | yaw %.2f | hp %.1f alive %d",
					actor.actorId,
					actor.debugName.c_str(),
					actor.typeName.c_str(),
					actor.stateName.c_str(),
					actor.responseStateName.c_str(),
					actor.behaviorMask,
					actor.currentZoneId,
					actor.currentTargetActorId,
					actor.position.x,
					actor.position.y,
					actor.position.z,
					actor.destination.x,
					actor.destination.y,
					actor.destination.z,
					actor.nextThinkTime,
					actor.facingYawRadians,
					actor.hp,
					actor.alive ? 1 : 0);
				if (!actor.routeSafetyDecision.empty() || !actor.lastWorldEventEmitted.empty()) {
					ImGui::TextDisabled("  decision: %s | last event: %s | last threat: %u",
						actor.routeSafetyDecision.c_str(),
						actor.lastWorldEventEmitted.c_str(),
						actor.lastThreatActorId);
				}
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Zones / POI")) {
			for (const ActivityZoneDebugEntry& zone : data.isekaiLivingWorldZones) {
				ImGui::BulletText("Zone #%u %s | %s | danger %.2f | route %s | threat actor %u camp poi %u | poi %u",
					zone.zoneId,
					zone.debugName.c_str(),
					zone.typeName.c_str(),
					zone.dangerLevel,
					zone.routeSafetyStateName.c_str(),
					zone.activeThreatActorId,
					zone.activeCampThreatPoiId,
					zone.linkedPoiId);
			}
			for (const LivingPoiDebugEntry& poi : data.isekaiLivingWorldPois) {
				ImGui::BulletText("POI #%u %s | %s | zone %u | danger %.2f",
					poi.poiId,
					poi.debugName.c_str(),
					poi.typeName.c_str(),
					poi.zoneId,
					poi.dangerLevel);
			}
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Event Summaries")) {
			for (const OverworldEventSummaryDebugEntry& summary : data.isekaiLivingWorldSummaries) {
				ImGui::BulletText("%s | %s", summary.title.c_str(), summary.description.c_str());
				for (const std::string& fact : summary.factsChanged) {
					ImGui::TextDisabled("  fact: %s", fact.c_str());
				}
				for (const std::string& reaction : summary.reactionsUnlocked) {
					ImGui::TextDisabled("  reaction: %s", reaction.c_str());
				}
			}
			ImGui::TreePop();
		}
		if (settings.effectsEnabled) {
			ImGui::Checkbox("Route guide effects", &settings.effectsRouteGuide);
			ImGui::SameLine();
			ImGui::Checkbox("Hit sparks", &settings.effectsHitSparks);
			ImGui::SameLine();
			ImGui::Checkbox("Attack trails", &settings.effectsAttackTrails);
			ImGui::SameLine();
			ImGui::Checkbox("Dodge dust", &settings.effectsDodgeDust);
			ImGui::Checkbox("Lock-on marker", &settings.effectsLockOnMarker);
			ImGui::SameLine();
			ImGui::Checkbox("Enemy telegraph", &settings.effectsEnemyTelegraph);
			ImGui::SameLine();
			ImGui::Checkbox("Encounter pulse", &settings.effectsEncounterPulse);
			ImGui::Checkbox("Full-fidelity VFX (no peak smoothing / alpha thinning)", &settings.effectsFullFidelity);
			ImGui::TextDisabled(settings.effectsFullFidelity
				? "Presentation profile: authored bursts stay in-frame; all visible alpha particles are drawn."
				: "Battlefield budget profile: large bursts are deferred and low-priority alpha fill is thinned.");
			ImGui::SliderInt("Max effect particles", &settings.effectsMaxParticles, 128, 131072);
			settings.effectsMaxParticles = (std::max)(128, (std::min)(settings.effectsMaxParticles, 131072));
			ImGui::DragFloat("HDR/Bloom boost", &settings.effectsHdrBoost, 0.05f, 0.25f, 12.0f, "%.2f");
			settings.effectsHdrBoost = (std::max)(0.25f, (std::min)(settings.effectsHdrBoost, 12.0f));
			ImGui::DragFloat("Particle count scale", &settings.effectsCountScale, 0.05f, 1.0f, 12.0f, "%.2f");
			settings.effectsCountScale = (std::max)(1.0f, (std::min)(settings.effectsCountScale, 12.0f));
			ImGui::DragFloat("Combat particle size scale", &settings.effectsParticleSizeScale, 0.05f, 1.0f, 6.0f, "%.2f");
			settings.effectsParticleSizeScale = (std::max)(1.0f, (std::min)(settings.effectsParticleSizeScale, 6.0f));
			ImGui::DragFloat("Alpha visibility boost", &settings.effectsAlphaBoost, 0.02f, 0.25f, 6.0f, "%.2f");
			settings.effectsAlphaBoost = (std::max)(0.25f, (std::min)(settings.effectsAlphaBoost, 6.0f));
			ImGui::Checkbox("Soft particles (depth fade)", &settings.effectsSoftParticles);
			ImGui::SameLine();
			ImGui::Checkbox("GBuffer contact lighting", &settings.effectsGBufferLighting);
			if (settings.effectsGBufferLighting) {
				ImGui::DragFloat("GBuffer contact strength", &settings.effectsGBufferLightingStrength, 0.02f, 0.0f, 2.0f, "%.2f");
				settings.effectsGBufferLightingStrength = (std::max)(0.0f, (std::min)(settings.effectsGBufferLightingStrength, 2.0f));
			}
			ImGui::Text("Effects: submitted=%zu spawned=%zu deferred=%zu culled=%zu offscreen event=%zu graph=%zu module=%zu events=%zu lights=%zu/%zu gpuPool=%d indirect=%d poolBuffers=%.1f KB",
				data.effectsStats.activeParticles,
				data.effectsStats.spawnedParticles,
				data.effectsStats.deferredParticles,
				data.effectsStats.culledParticles,
				data.effectsStats.offscreenEventSkips,
				data.effectsStats.offscreenGraphEmitterSkips,
				data.effectsStats.offscreenModuleSkips,
				data.effectsStats.queuedEvents,
				data.effectsStats.activeLights,
				data.effectsStats.spawnedLights,
				data.effectsStats.gpuDriven ? 1 : 0,
				data.effectsStats.gpuIndirect ? 1 : 0,
				static_cast<float>(data.effectsStats.vertexBufferBytes) / 1024.0f);
			if (settings.effectsDebug) {
				ImGui::TextDisabled("hit=%zu dodge=%zu route=%zu trail=%zu lock=%zu warn=%zu encounter=%zu vertices=%zu grew=%d",
					data.effectsStats.hitSparks,
					data.effectsStats.dodgeDust,
					data.effectsStats.routeGuidePulses,
					data.effectsStats.attackTrails,
					data.effectsStats.lockOnMarkers,
					data.effectsStats.enemyTelegraphs,
					data.effectsStats.encounterPulses,
					data.effectsStats.vertexCount,
					data.effectsStats.bufferGrew ? 1 : 0);
				ImGui::TextDisabled("presets loaded=%zu missing=%zu shockwaves=%zu smoke=%zu slash=%zu",
					data.effectsStats.presetFilesLoaded,
					data.effectsStats.presetFilesMissing,
					data.effectsStats.shockwaves,
					data.effectsStats.smokePuffs,
					data.effectsStats.slashBursts);
				ImGui::TextDisabled("graphs loaded=%zu missing=%zu emitterSpawns=%zu active=%zu continuous=%zu ribbonStrips=%zu",
					data.effectsStats.graphFilesLoaded,
					data.effectsStats.graphFilesMissing,
					data.effectsStats.graphEmitterSpawns,
					data.effectsStats.activeGraphInstances,
					data.effectsStats.graphContinuousSpawns,
					data.effectsStats.ribbonStripSegments);
				ImGui::TextDisabled("blend additive=%zu alpha=%zu blood=%zu heal=%zu checkpoint=%zu",
					data.effectsStats.additiveParticles,
					data.effectsStats.alphaParticles,
					data.effectsStats.bloodSprays,
					data.effectsStats.healBursts,
					data.effectsStats.checkpointFogs);
			}
			ImGui::SeparatorText("D17 Battlefield Compute");
			const BattlefieldComputeDebugState& battleCompute = data.battlefieldCompute;
			ImGui::Text("battleComputeEnabled=%d initialized=%d status=%s",
				battleCompute.battleComputeEnabled ? 1 : 0,
				battleCompute.initialized ? 1 : 0,
				battleCompute.status ? battleCompute.status : "<null>");
			ImGui::Text("uploadedSoldierCount=%u outputCount=%u dispatchGroupCount=%u",
				battleCompute.uploadedSoldierCount,
				battleCompute.battleComputeOutputCount,
				battleCompute.dispatchGroupCount);
			ImGui::Text("gpuBroadphase=%d grid=%u buckets x %u entries uploadRingBusy=%u/3",
				battleCompute.spatialGridBroadphase ? 1 : 0,
				battleCompute.gridBucketCount,
				battleCompute.gridBucketCapacity,
				battleCompute.uploadRingBusySlots);
			ImGui::Text("readbackPendingSlots=%u completedReadbackFrame=%u latencyFrames=%u",
				battleCompute.readbackPendingSlots,
				battleCompute.completedReadbackFrame,
				battleCompute.gpuReadbackLatencyFrames);
			ImGui::Text("firstOutput soldierId=%u alive=%u hp=%.1f",
				battleCompute.firstOutputSoldierId,
				battleCompute.firstOutputAlive,
				battleCompute.firstOutputHp);
			ImGui::Text("nearestHostile id=%u candidates=%u distSq=%.2f",
				battleCompute.firstOutputNearestHostileId,
				battleCompute.firstOutputCandidateCount,
				battleCompute.firstOutputNearestHostileDistanceSq);
			ImGui::TextDisabled("targetCache entries=%u candidates=%u frame=%u hits=%u misses=%u",
				battleCompute.targetCacheEntryCount,
				battleCompute.targetCacheCandidateCount,
				battleCompute.targetCacheFrame,
				battleCompute.targetCacheQueryHits,
				battleCompute.targetCacheQueryMisses);
			ImGui::TextDisabled("submittedFence=%llu completedFence=%llu slot=%u",
				static_cast<unsigned long long>(battleCompute.submittedFence),
				static_cast<unsigned long long>(battleCompute.completedFence),
				battleCompute.readbackSlotIndex);
			if (battleCompute.shaderCompileFailed ||
				battleCompute.psoCreateFailed ||
				battleCompute.descriptorInvalid) {
				ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.24f, 1.0f),
					"shaderCompileFailed=%d psoCreateFailed=%d descriptorInvalid=%d",
					battleCompute.shaderCompileFailed ? 1 : 0,
					battleCompute.psoCreateFailed ? 1 : 0,
					battleCompute.descriptorInvalid ? 1 : 0);
			}
			ImGui::SeparatorText("VFX Test Bench");
			ImGui::TextDisabled("Buttons spawn data-driven effects beside the gameplay player/selected actor.");
			if (ImGui::Button("Slash Trail")) {
				QueueVfxTest(DebugVfxTestKind::AttackSwing);
			}
			ImGui::SameLine();
			if (ImGui::Button("Hit Spark")) {
				QueueVfxTest(DebugVfxTestKind::HitImpact);
			}
			ImGui::SameLine();
			if (ImGui::Button("Heavy Hit")) {
				QueueVfxTest(DebugVfxTestKind::HeavyHitImpact);
			}
			ImGui::SameLine();
			if (ImGui::Button("Slam Impact")) {
				QueueVfxTest(DebugVfxTestKind::AttackSlamFinisher);
			}
			ImGui::SameLine();
			if (ImGui::Button("Death Burst")) {
				QueueVfxTest(DebugVfxTestKind::DeathBurst);
			}
			if (ImGui::Button("Dodge Dust")) {
				QueueVfxTest(DebugVfxTestKind::DodgeDust);
			}
			ImGui::SameLine();
			if (ImGui::Button("Route Pulse")) {
				QueueVfxTest(DebugVfxTestKind::RouteGuidePulse);
			}
			ImGui::SameLine();
			if (ImGui::Button("Lock Ring")) {
				QueueVfxTest(DebugVfxTestKind::LockOnMarker);
			}
			ImGui::SameLine();
			if (ImGui::Button("Interact Glow")) {
				QueueVfxTest(DebugVfxTestKind::InteractHighlight);
			}
			if (ImGui::Button("Enemy Telegraph")) {
				QueueVfxTest(DebugVfxTestKind::EnemyTelegraph);
			}
			ImGui::SameLine();
			if (ImGui::Button("Blood Spray")) {
				QueueVfxTest(DebugVfxTestKind::BloodSpray);
			}
			ImGui::SameLine();
			if (ImGui::Button("Heal Flask")) {
				QueueVfxTest(DebugVfxTestKind::HealBurst);
			}
			ImGui::SameLine();
			if (ImGui::Button("Checkpoint Fog")) {
				QueueVfxTest(DebugVfxTestKind::CheckpointFog);
			}
			if (ImGui::Button("Encounter Pulse")) {
				QueueVfxTest(DebugVfxTestKind::EncounterPulse);
			}
			ImGui::SameLine();
			if (ImGui::Button("Hand Flame Volt")) {
				QueueVfxTest(DebugVfxTestKind::HandFlameLightning);
			}
			ImGui::SameLine();
			if (ImGui::Button("Preview All")) {
				QueueVfxTest(DebugVfxTestKind::FullBurst);
			}
			if (ImGui::Button("Slash Pack Fire")) {
				QueueVfxTest(DebugVfxTestKind::SlashPackFire);
			}
			ImGui::SameLine();
			if (ImGui::Button("Slash Pack Electric")) {
				QueueVfxTest(DebugVfxTestKind::SlashPackElectric);
			}
			ImGui::SameLine();
			if (ImGui::Button("Slash Pack Mystic")) {
				QueueVfxTest(DebugVfxTestKind::SlashPackMystic);
			}
			if (ImGui::Button("Arrow Trail")) {
				QueueVfxTest(DebugVfxTestKind::ArrowTrail);
			}
			ImGui::SameLine();
			if (ImGui::Button("Arrow Impact")) {
				QueueVfxTest(DebugVfxTestKind::ArrowImpact);
			}
			ImGui::SeparatorText("Editable VFX Graphs");
			ImGui::TextDisabled("Gameplay and imported .dxvfx files under Res/Effects. Select one to inspect, play, copy, or load into the realtime editor.");
			const std::vector<std::string> editableVfxEffects = DiscoverEditableDxVfxFiles();
			if (editableVfxEffects.empty()) {
				ImGui::TextDisabled("No .dxvfx files found under Res/Effects.");
			}
			else {
				if (gDebugUi.selectedImportedVfxGraphPath.empty()) {
					gDebugUi.selectedImportedVfxGraphPath = editableVfxEffects.front();
				}
				if (std::find(editableVfxEffects.begin(), editableVfxEffects.end(), gDebugUi.selectedImportedVfxGraphPath) == editableVfxEffects.end()) {
					gDebugUi.selectedImportedVfxGraphPath = editableVfxEffects.front();
				}
				if (ImGui::BeginTable("EditableVfxGraphTable", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable)) {
					ImGui::TableSetupColumn("Effects", ImGuiTableColumnFlags_WidthFixed, 260.0f);
					ImGui::TableSetupColumn("Runtime QA / Editor");
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::BeginChild("EditableVfxGraphList", ImVec2(0.0f, 260.0f), true);
					for (const std::string& graphPath : editableVfxEffects) {
						ImGui::PushID(graphPath.c_str());
						const bool selected = graphPath == gDebugUi.selectedImportedVfxGraphPath;
						if (ImGui::Selectable(ShortFileName(graphPath), selected)) {
							gDebugUi.selectedImportedVfxGraphPath = graphPath;
						}
						ImGui::PopID();
					}
					ImGui::EndChild();
					ImGui::TableNextColumn();
					const DebugVfxGraphSummary graphSummary = BuildDebugVfxGraphSummary(gDebugUi.selectedImportedVfxGraphPath);
					ImGui::BeginChild("EditableVfxGraphDetails", ImVec2(0.0f, 260.0f), true);
					ImGui::Text("Selected: %s", ShortFileName(gDebugUi.selectedImportedVfxGraphPath));
					ImGui::SameLine();
					if (ImGui::Button("Play Selected")) {
						QueueVfxGraphTest(gDebugUi.selectedImportedVfxGraphPath);
					}
					ImGui::SameLine();
					if (ImGui::Button("Edit Selected")) {
						LoadEditableVfxGraph(gDebugUi.selectedImportedVfxGraphPath);
					}
					ImGui::SameLine();
					if (ImGui::Button("Copy Path")) {
						ImGui::SetClipboardText(gDebugUi.selectedImportedVfxGraphPath.c_str());
					}
					if (!graphSummary.valid) {
						for (const std::string& error : graphSummary.errors) {
							ImGui::TextDisabled("error: %s", error.c_str());
						}
					}
					else {
						ImGui::TextDisabled("name=%s | emitters=%zu textures=%zu materialLayers=%zu continuous=%zu ribbon=%zu meshProxy=%zu",
							graphSummary.name.c_str(),
							graphSummary.emitterCount,
							graphSummary.textureCount,
							graphSummary.materialLayerCount,
							graphSummary.continuousCount,
							graphSummary.ribbonCount,
							graphSummary.meshProxyCount);
						ImGui::TextDisabled("runtime QA: score=%d/100 dynCurves=%zu flipbook=%zu beam=%zu customSort=%zu downgrades=%zu",
							graphSummary.runtimeReadinessScore,
							graphSummary.dynamicCurveCount,
							graphSummary.flipbookCount,
							graphSummary.beamCount,
							graphSummary.customSortEmitterCount,
							graphSummary.warnings.size());
						ImGui::TextDisabled("modules: %s", VfxModuleFlagsSummary(graphSummary.moduleFlags).c_str());
						ImGui::TextDisabled("%s", graphSummary.summary.c_str());
						if (ImGui::TreeNode("Emitter Details")) {
							for (const std::string& row : graphSummary.emitterRows) {
								ImGui::BulletText("%s", row.c_str());
							}
							ImGui::TreePop();
						}
						if (!graphSummary.runtimeCapabilityRows.empty() && ImGui::TreeNode("Runtime Capability")) {
							for (const std::string& row : graphSummary.runtimeCapabilityRows) {
								ImGui::BulletText("%s", row.c_str());
							}
							ImGui::TreePop();
						}
						if (!graphSummary.warnings.empty() && ImGui::TreeNode("Warnings / Downgrades")) {
							for (const std::string& warning : graphSummary.warnings) {
								ImGui::BulletText("%s", warning.c_str());
							}
							ImGui::TreePop();
						}
					}
					ImGui::EndChild();
					ImGui::EndTable();
				}
				ImGui::SeparatorText("Realtime VFX Editor");
				DrawEditableVfxPanel();
			}
			ImGui::SeparatorText("Niagara / T3D Import");
			ImGui::TextWrapped("Drop Unreal-exported .t3d text files into Res/Effects/T3D. The slash sample pack can also be scanned from Res/Effects/slash/niagara.");
			if (ImGui::Button("Scan + Import T3D")) {
				gDebugUi.vfxImportSummary = ImportVfxSystemsFromT3DDirectory("Res/Effects/T3D", "Res/Effects/Imported", true);
				gDebugUi.vfxImportSummaryValid = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Scan Only")) {
				gDebugUi.vfxImportSummary = ImportVfxSystemsFromT3DDirectory("Res/Effects/T3D", nullptr, false);
				gDebugUi.vfxImportSummaryValid = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Import Slash Pack T3D")) {
				gDebugUi.vfxImportSummary = ImportVfxSystemsFromT3DDirectory("Res/Effects/slash/niagara", "Res/Effects/Imported/Slash", true);
				gDebugUi.vfxImportSummaryValid = true;
			}
			if (gDebugUi.vfxImportSummaryValid) {
				ImGui::Text("T3D files: scanned=%zu imported=%zu",
					gDebugUi.vfxImportSummary.filesScanned,
					gDebugUi.vfxImportSummary.filesImported);
				for (const VfxImportReport& report : gDebugUi.vfxImportSummary.reports) {
					ImGui::BulletText("%s | %s", report.sourcePath.c_str(), report.Summary().c_str());
					if (report.jsonSidecarUsed) {
						ImGui::TextDisabled("  json: %s", report.jsonSidecarPath.c_str());
					}
					if (!report.materialRefs.empty()) {
						ImGui::TextDisabled("  materials: %zu first=%s", report.materialRefs.size(), report.materialRefs.front().c_str());
					}
					if (!report.textureRefs.empty()) {
						ImGui::TextDisabled("  textures: %zu first=%s", report.textureRefs.size(), report.textureRefs.front().c_str());
					}
					if (!report.rendererHints.empty()) {
						ImGui::TextDisabled("  renderers: %zu first=%s", report.rendererHints.size(), report.rendererHints.front().c_str());
					}
					if (!report.moduleHints.empty()) {
						ImGui::TextDisabled("  modules: %zu first=%s", report.moduleHints.size(), report.moduleHints.front().c_str());
					}
					if (!report.staticMeshRefs.empty()) {
						ImGui::TextDisabled("  mesh refs: %zu first=%s", report.staticMeshRefs.size(), report.staticMeshRefs.front().c_str());
					}
					if (!report.materialLayerSummaries.empty()) {
						if (ImGui::TreeNode(("  material layers##" + report.sourcePath).c_str())) {
							for (const std::string& row : report.materialLayerSummaries) {
								ImGui::BulletText("%s", row.c_str());
							}
							ImGui::TreePop();
						}
					}
					if (!report.textureAuditSummaries.empty()) {
						if (ImGui::TreeNode(("  texture audit##" + report.sourcePath).c_str())) {
							for (const std::string& row : report.textureAuditSummaries) {
								ImGui::BulletText("%s", row.c_str());
							}
							ImGui::TreePop();
						}
					}
					if (!report.runtimeCoverageSummaries.empty()) {
						if (ImGui::TreeNode(("  runtime coverage##" + report.sourcePath).c_str())) {
							for (const std::string& row : report.runtimeCoverageSummaries) {
								ImGui::BulletText("%s", row.c_str());
							}
							ImGui::TreePop();
						}
					}
					for (const std::string& warning : report.warnings) {
						ImGui::TextDisabled("  warn: %s", warning.c_str());
					}
					for (const std::string& error : report.errors) {
						ImGui::TextDisabled("  error: %s", error.c_str());
					}
				}
			}
		}
		ImGui::Checkbox("World-space interaction prompt overlay", &settings.gameplayPromptOverlay);
		ImGui::SameLine();
		ImGui::TextDisabled("(default off while diagnosing stutter)");
		ImGui::Text("Level pieces: doors=%zu portals=%zu triggers=%zu active=%zu overlaps=%zu",
			data.gameplayDoorCount,
			data.gameplayPortalCount,
			data.gameplayTriggerCount,
			data.gameplayActiveTriggerCount,
			data.ecsStats.activeTriggerOverlaps);
		if (!data.gameplayGimmicks.empty()) {
			ImGui::SeparatorText("Gimmick Graph");
			ImGui::TextDisabled("Authoring view: trigger/interactable -> target -> state -> player prompt.");
			if (ImGui::BeginTable("GameplayGimmickGraphTable", 6, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0.0f, 180.0f))) {
				ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 92.0f);
				ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 64.0f);
				ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthFixed, 74.0f);
				ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthStretch, 0.70f);
				ImGui::TableSetupColumn("Prompt", ImGuiTableColumnFlags_WidthStretch, 0.80f);
				ImGui::TableSetupColumn("Hint", ImGuiTableColumnFlags_WidthStretch, 1.30f);
				ImGui::TableHeadersRow();
				for (const EcsGimmickDebugInfo& gimmick : data.gameplayGimmicks) {
					const ImVec4 stateColor = !gimmick.enabled || gimmick.consumed
						? ImVec4(0.70f, 0.70f, 0.70f, 1.0f)
						: (gimmick.active ? ImVec4(0.42f, 1.0f, 0.62f, 1.0f) : ImVec4(1.0f, 0.78f, 0.28f, 1.0f));
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					ImGui::Text("%s", GimmickKindUiName(gimmick.kind));
					if (!gimmick.gameplayTag.empty()) {
						ImGui::TextDisabled("%s", gimmick.gameplayTag.c_str());
					}
					ImGui::TableSetColumnIndex(1);
					ImGui::Text("#%u", gimmick.entityId);
					if (!gimmick.label.empty()) {
						ImGui::TextDisabled("%s", gimmick.label.c_str());
					}
					ImGui::TableSetColumnIndex(2);
					if (gimmick.targetEntityId != 0) {
						ImGui::TextColored(gimmick.linkedTargetAlive ? ImVec4(0.65f, 0.90f, 1.0f, 1.0f) : ImVec4(1.0f, 0.35f, 0.28f, 1.0f),
							"#%u", gimmick.targetEntityId);
					}
					else {
						ImGui::TextDisabled("-");
					}
					ImGui::TableSetColumnIndex(3);
					ImGui::TextColored(stateColor, "%s", gimmick.state.empty() ? "<unknown>" : gimmick.state.c_str());
					ImGui::TableSetColumnIndex(4);
					ImGui::TextWrapped("%s", gimmick.prompt.empty() ? gimmick.action.c_str() : gimmick.prompt.c_str());
					ImGui::TableSetColumnIndex(5);
					ImGui::TextWrapped("%s", gimmick.hint.empty() ? "<no hint>" : gimmick.hint.c_str());
				}
				ImGui::EndTable();
			}
		}
		if (data.huntCampCount || data.huntRestPointCount || data.huntTargetCount || data.huntMonsterTerritoryCount ||
			data.huntTrackMarkerCount || data.huntResourceNodeCount || data.huntLandmarkCount || data.huntShortcutCount) {
			ImGui::SeparatorText("World / Hunt");
			ImGui::Text("Camp %zu | Rest %zu | Target %zu | Territory %zu",
				data.huntCampCount,
				data.huntRestPointCount,
				data.huntTargetCount,
				data.huntMonsterTerritoryCount);
			ImGui::Text("Tracks %zu | Resources %zu | Landmarks %zu | Shortcuts %zu",
				data.huntTrackMarkerCount,
				data.huntResourceNodeCount,
				data.huntLandmarkCount,
				data.huntShortcutCount);
			ImGui::Text("Primary target: %s",
				data.huntPrimaryTargetLabel.empty() ? "<none>" : data.huntPrimaryTargetLabel.c_str());
			if (data.huntRuntimeActive) {
				ImGui::Text("Runtime: target #%u state %s player %.1fm territory %.1fm",
					data.huntRuntimeTargetEntityId,
					HuntTargetStateUiName(data.huntRuntimeState),
					data.huntRuntimeTargetPlayerDistance,
					data.huntRuntimeTargetTerritoryDistance);
				ImGui::Text("Tracks discovered %u/%u | nearest #%u %.1fm | territory #%u",
					data.huntRuntimeDiscoveredTracks,
					data.huntRuntimeTotalTracks,
					data.huntRuntimeNearestTrackEntityId,
					data.huntRuntimeNearestTrackDistance,
					data.huntRuntimeTerritoryEntityId);
			}
			else {
				ImGui::TextDisabled("Runtime: no active hunt target yet");
			}
			if (data.huntNearestCampEntityId != 0) {
				ImGui::Text("Nearest camp/rest: #%u %.1fm",
					data.huntNearestCampEntityId,
					data.huntNearestCampDistance);
			}
			else {
				ImGui::TextDisabled("Nearest camp/rest: none");
			}
		}
		if (data.levelFlow.active) {
			ImGui::SeparatorText("Level Flow");
			ImGui::Text("Level: %s | state %s | objective %d %s",
				data.levelFlow.levelName.empty() ? "<unnamed>" : data.levelFlow.levelName.c_str(),
				LevelFlowStateUiName(data.levelFlow.state),
				data.levelFlow.objectiveIndex,
				LevelObjectiveUiName(data.levelFlow.objective));
			ImGui::Text("Objective: %s",
				data.levelFlow.objectiveLabel.empty() ? "<none>" : data.levelFlow.objectiveLabel.c_str());
			ImGui::Text("Refs player=%u encounter=%u door=%u portal=%u | doorOpen=%d portalUnlocked=%d timer=%.2f",
				data.levelFlow.playerEntityId,
				data.levelFlow.encounterEntityId,
				data.levelFlow.doorEntityId,
				data.levelFlow.portalEntityId,
				data.levelFlow.doorOpened ? 1 : 0,
				data.levelFlow.portalUnlocked ? 1 : 0,
				data.levelFlow.stateTimer);
		}
		if (data.routeProgression.active) {
			ImGui::SeparatorText("Ruin Trial Route");
			ImGui::Text("Route: %s | state %s | objective %d | respawn=%d",
				data.routeProgression.routeName.empty() ? "<unnamed>" : data.routeProgression.routeName.c_str(),
				RouteProgressionStateUiName(data.routeProgression.state),
				data.routeProgression.objectiveIndex,
				data.routeProgression.respawning ? 1 : 0);
			ImGui::Text("Objective: %s",
				data.routeProgression.objectiveLabel.empty() ? "<none>" : data.routeProgression.objectiveLabel.c_str());
			ImGui::Text("Flags rest=%d shortcut=%d relic=%d elite=%d seal=%d completed=%d",
				data.routeProgression.restPointActivated ? 1 : 0,
				data.routeProgression.shortcutUnlocked ? 1 : 0,
				data.routeProgression.hasRelic ? 1 : 0,
				data.routeProgression.eliteDefeated ? 1 : 0,
				data.routeProgression.sealOpened ? 1 : 0,
				data.routeProgression.completed ? 1 : 0);
			ImGui::Text("Refs player=%u rest=%u shortcut=%u seal=%u relic=%u elite=%u exit=%u",
				data.routeProgression.playerEntityId,
				data.routeProgression.restPointEntityId,
				data.routeProgression.shortcutEntityId,
				data.routeProgression.sealEntityId,
				data.routeProgression.relicEntityId,
				data.routeProgression.eliteEntityId,
				data.routeProgression.exitEntityId);
			ImGui::Text("Nodes rest=%zu shortcut=%zu seal=%zu relic=%zu echo=%zu elite=%zu exit=%zu",
				data.routeProgression.restPointCount,
				data.routeProgression.shortcutCount,
				data.routeProgression.sealGateCount,
				data.routeProgression.relicCount,
				data.routeProgression.echoCount,
				data.routeProgression.eliteGuardCount,
				data.routeProgression.exitCount);
		}
		ImGui::Text("Gameplay events this frame %zu | interact R/P/B %zu/%zu/%zu",
			data.ecsStats.pendingGameplayEvents,
			data.ecsStats.interactionRequestedEvents,
			data.ecsStats.interactionPerformedEvents,
			data.ecsStats.interactionBlockedEvents);
		ImGui::Text("Encounters %zu | active %zu | cleared %zu | events start/clear %zu/%zu",
			data.ecsStats.encounters,
			data.ecsStats.activeEncounters,
			data.ecsStats.clearedEncounters,
			data.ecsStats.encounterStartedEvents,
			data.ecsStats.encounterCompletedEvents);
		ImGui::Text("LevelFlow %zu | active %zu | completed %zu | events objective/complete/defeat/respawn %zu/%zu/%zu/%zu",
			data.ecsStats.levelFlows,
			data.ecsStats.activeLevelFlows,
			data.ecsStats.completedLevelFlows,
			data.ecsStats.levelObjectiveEvents,
			data.ecsStats.levelCompletedEvents,
			data.ecsStats.playerDefeatedEvents,
			data.ecsStats.playerRespawnedEvents);
		ImGui::Text("RouteProgression %zu | active %zu | completed %zu | nodes %zu rest/shortcut/seal/relic/echo/elite %zu/%zu/%zu/%zu/%zu/%zu",
			data.ecsStats.routeProgressions,
			data.ecsStats.activeRouteProgressions,
			data.ecsStats.completedRouteProgressions,
			data.ecsStats.routeNodes,
			data.ecsStats.routeRestPoints,
			data.ecsStats.routeShortcuts,
			data.ecsStats.routeSealGates,
			data.ecsStats.routeRelics,
			data.ecsStats.routeEchoes,
			data.ecsStats.routeEliteGuards);
		if (data.ecsStats.encounters > 0) {
			ImGui::Text("First encounter: %s | enemies %zu / %zu",
				EncounterStateUiName(data.ecsStats.firstEncounterState),
				data.ecsStats.firstEncounterActiveEnemies,
				data.ecsStats.firstEncounterTotalEnemies);
		}
		if (data.gameplayPlayerAlive) {
			ImGui::Text("Player entity %u", data.gameplayPlayerEntityId);
		}
		if (data.gameplayFocusValid) {
			ImGui::Text("Focus: entity %u | %s | %.2fm",
				data.gameplayFocusedEntityId,
				data.gameplayFocusedKind.empty() ? "Unknown" : data.gameplayFocusedKind.c_str(),
				data.gameplayFocusedDistance);
			if (!data.gameplayFocusedLabel.empty()) {
				ImGui::Text("Label: %s", data.gameplayFocusedLabel.c_str());
			}
			if (!data.gameplayFocusedPrompt.empty()) {
				ImGui::Text("Prompt: %s", data.gameplayFocusedPrompt.c_str());
			}
			if (!data.gameplayFocusedState.empty()) {
				ImGui::Text("State: %s", data.gameplayFocusedState.c_str());
			}
			if (!data.gameplayFocusedHint.empty()) {
				ImGui::TextWrapped("Hint: %s", data.gameplayFocusedHint.c_str());
			}
		}
		else {
			ImGui::Text("Focus: none");
		}
		ImGui::Text("Interact cooldown %.2fs | uses %u",
			data.gameplayAbilityCooldownRemaining,
			data.gameplayAbilityUses);
		if (data.combatValid) {
			ImGui::SeparatorText("Combat Souls-like v2");
			ImGui::Text("Player HP %.1f / %.1f | action %s %.2f / %.2f",
				data.combatHealth,
				data.combatMaxHealth,
				CombatActionUiName(static_cast<EcsCombatActionId>(data.combatAction)),
				data.combatActionTime,
				data.combatActionDuration);
			ImGui::Text("Stamina %.1f / %.1f | regen delay %.2fs",
				data.combatStamina,
				data.combatMaxStamina,
				data.combatStaminaRegenDelay);
			if (data.playerCombatArts.valid && ImGui::CollapsingHeader("Isekai Combat Art Loadout", ImGuiTreeNodeFlags_DefaultOpen)) {
				static const EcsPlayerCombatArtId artOptions[] = {
					EcsPlayerCombatArtId::None,
					EcsPlayerCombatArtId::RiftstepSlash,
					EcsPlayerCombatArtId::KingsCleave,
					EcsPlayerCombatArtId::StarwheelCyclone,
					EcsPlayerCombatArtId::HeavenfallBreaker,
					EcsPlayerCombatArtId::AfterimageReversal
				};
				ImGui::TextWrapped("Equip four elite melee arts here. Close the debug UI, then cast with J / K / L / ; (: on some keyboards). Buttons do not cast skills.");
				for (size_t slotIndex = 0; slotIndex < kEcsPlayerCombatArtSlotCount; ++slotIndex) {
					ImGui::PushID(static_cast<int>(slotIndex));
					EcsPlayerCombatArtId equipped = data.playerCombatArts.slots[slotIndex];
					int selectedOption = 0;
					for (int optionIndex = 0; optionIndex < IM_ARRAYSIZE(artOptions); ++optionIndex) {
						if (artOptions[optionIndex] == equipped) {
							selectedOption = optionIndex;
							break;
						}
					}
					char slotLabel[48] = {};
					std::snprintf(slotLabel, sizeof(slotLabel), "Slot %s", EcsPlayerCombatArtKeyName(slotIndex));
					if (ImGui::BeginCombo(slotLabel, EcsPlayerCombatArtName(equipped))) {
						for (int optionIndex = 0; optionIndex < IM_ARRAYSIZE(artOptions); ++optionIndex) {
							const EcsPlayerCombatArtId option = artOptions[optionIndex];
							if (ImGui::Selectable(EcsPlayerCombatArtName(option), optionIndex == selectedOption)) {
								gDebugUi.playerCombatArtSlotRequested = true;
								gDebugUi.playerCombatArtSlotRequest.valid = true;
								gDebugUi.playerCombatArtSlotRequest.slotIndex = slotIndex;
								gDebugUi.playerCombatArtSlotRequest.art = option;
							}
							if (optionIndex == selectedOption) {
								ImGui::SetItemDefaultFocus();
							}
						}
						ImGui::EndCombo();
					}
					if (equipped != EcsPlayerCombatArtId::None) {
						const size_t artIndex = static_cast<size_t>(equipped);
						const float cooldown = artIndex < data.playerCombatArts.cooldownRemaining.size()
							? data.playerCombatArts.cooldownRemaining[artIndex]
							: 0.0f;
						const float cooldownDuration = EcsPlayerCombatArtCooldownSeconds(equipped);
						const bool active = data.playerCombatArts.active == equipped;
						const bool queued = data.playerCombatArts.queued == equipped;
						ImGui::TextDisabled("%s", EcsPlayerCombatArtDescription(equipped));
						ImGui::Text("Cost %.0f | cooldown %.1fs | %s",
							EcsPlayerCombatArtStaminaCost(equipped),
							cooldownDuration,
							active ? "ACTIVE" : queued ? "BUFFERED" : cooldown > 0.0f ? "COOLDOWN" : "READY");
						if (cooldown > 0.0f && cooldownDuration > 0.001f) {
							char cooldownText[32] = {};
							std::snprintf(cooldownText, sizeof(cooldownText), "%.1fs", cooldown);
							ImGui::ProgressBar(1.0f - cooldown / cooldownDuration, ImVec2(150.0f, 0.0f), cooldownText);
						}
					}
					ImGui::Separator();
					ImGui::PopID();
				}
			}
			ImGui::Text("Phase %s | startup %.2f active %.2f recovery %.2f | cancel %.2f-%.2f",
				CombatPhaseUiName(data.combatPhase),
				data.combatActionStartup,
				data.combatActionActive,
				data.combatActionRecovery,
				data.combatActionCancelStart,
				data.combatActionCancelEnd);
			ImGui::Text("Active hitbox %.3fs | committed move %.2fm | i-frame %.2f-%.2f",
				data.combatActiveHitboxRemaining,
				data.combatCommittedMoveRemaining,
				data.combatIFrameStart,
				data.combatIFrameEnd);
			ImGui::Text("Input buffer L/H/D %.2f / %.2f / %.2f | queued %s",
				data.combatLightBufferRemaining,
				data.combatHeavyBufferRemaining,
				data.combatDodgeBufferRemaining,
				CombatActionUiName(static_cast<EcsCombatActionId>(data.combatQueuedAction)));
			ImGui::Text("HitStun %.2f | iFrame %.2f | enemies %zu | active hitboxes %zu",
				data.combatHitStun,
				data.combatInvulnerable,
				data.combatEnemyCount,
				data.combatActiveHitboxes);
			ImGui::Text("Enemy AI first %s | dist %.2fm | cooldown %.2fs",
				EnemyAiStateUiName(data.combatFirstEnemyAiState),
				data.combatFirstEnemyDistance,
				data.combatFirstEnemyCooldown);
			ImGui::Text("Enemy states I/P/C/W/A/R/H/D %zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu",
				data.combatEnemyAiIdle,
				data.combatEnemyAiPatrol,
				data.combatEnemyAiChase,
				data.combatEnemyAiWindup,
				data.combatEnemyAiAttack,
				data.combatEnemyAiRecovery,
				data.combatEnemyAiHitStun,
				data.combatEnemyAiDead);
			ImGui::Text("Last damage %.1f | hit flash %.2f | death timer %.2f",
				data.combatLastDamage,
				data.combatHitFlash,
				data.combatDeathTimer);
			if (data.combatLockOnActive) {
				ImGui::Text("Lock-on target #%u | %.2fm | HP %.1f / %.1f",
					data.combatLockOnTargetEntityId,
					data.combatLockOnDistance,
					data.combatLockOnHealth,
					data.combatLockOnMaxHealth);
			}
			else {
				ImGui::TextDisabled("Lock-on: none (Ctrl)");
			}
			ImGui::Text("Lock candidates %zu | switch cooldown %.2f",
				data.combatLockOnCandidateCount,
				data.combatLockOnSwitchCooldown);
			ImGui::Text("Combat events hit/damage/death %zu/%zu/%zu",
				data.ecsStats.combatHitEvents,
				data.ecsStats.combatDamageEvents,
				data.ecsStats.combatDeathEvents);
			ImGui::Text("Feedback events %zu | markers %zu | active presentation %zu | shake %.2fs amp %.3f | last %.1f -> #%u",
				data.combatFeedbackStats.processedEvents,
				data.combatFeedbackStats.activeDamageNumbers,
				data.combatFeedbackStats.activePresentationEvents,
				data.combatFeedbackStats.cameraShakeRemaining,
				data.combatFeedbackStats.cameraShakeAmplitude,
				data.combatFeedbackStats.lastDamage,
				data.combatFeedbackStats.lastDamageTarget);
			ImGui::Text("Presentation total %zu | hit/death/dodge/lock/stamina %zu/%zu/%zu/%zu/%zu",
				data.combatFeedbackStats.processedPresentationEvents,
				data.combatFeedbackStats.hitPresentationEvents,
				data.combatFeedbackStats.deathPresentationEvents,
				data.combatFeedbackStats.dodgePresentationEvents,
				data.combatFeedbackStats.lockOnPresentationEvents,
				data.combatFeedbackStats.staminaEmptyPresentationEvents);
			if (ImGui::CollapsingHeader("Combat Feedback Tuning")) {
				EcsCombatFeedbackSettings& feedback = gDebugUi.combatFeedbackSettings;
				ImGui::Checkbox("Enable feedback", &feedback.enabled);
				ImGui::Checkbox("Hit-stop", &feedback.hitStopEnabled);
				ImGui::SameLine();
				ImGui::Checkbox("Camera shake", &feedback.cameraShakeEnabled);
				ImGui::Checkbox("Damage markers", &feedback.damageNumbersEnabled);
				ImGui::SameLine();
				ImGui::Checkbox("Death marker", &feedback.deathMarkerEnabled);
				ImGui::SliderFloat("Light hit-stop", &feedback.lightHitStopSeconds, 0.0f, 0.160f, "%.3fs");
				ImGui::SliderFloat("Heavy hit-stop", &feedback.heavyHitStopSeconds, 0.0f, 0.220f, "%.3fs");
				ImGui::SliderFloat("Death hit-stop", &feedback.deathHitStopSeconds, 0.0f, 0.300f, "%.3fs");
				ImGui::SliderFloat("Shake strength", &feedback.cameraShakeStrength, 0.0f, 0.180f, "%.3f");
				ImGui::SliderFloat("Shake duration", &feedback.cameraShakeDuration, 0.0f, 0.500f, "%.3fs");
				ImGui::SliderFloat("Marker lifetime", &feedback.damageNumberLifetime, 0.10f, 2.00f, "%.2fs");
				ImGui::SliderFloat("Marker rise speed", &feedback.damageNumberRiseSpeed, 0.0f, 3.0f, "%.2f");
			}
			if (ImGui::CollapsingHeader("Attack Hitbox Frame Editor")) {
				DebugRuntimeSettings& runtime = GetDebugRuntimeSettings();
				const char* actionNames[] = { "Light1", "Light2", "Light3", "Light4", "Heavy", "EnemyAttack", "EnemySweep", "EnemyPunch", "EnemyJumpAttack", "EnemyShoot" };
				const int actionIds[] = {
					static_cast<int>(EcsCombatActionId::Light1),
					static_cast<int>(EcsCombatActionId::Light2),
					static_cast<int>(EcsCombatActionId::Light3),
					static_cast<int>(EcsCombatActionId::Light4),
					static_cast<int>(EcsCombatActionId::Heavy),
					static_cast<int>(EcsCombatActionId::EnemyAttack),
					static_cast<int>(EcsCombatActionId::EnemySweep),
					static_cast<int>(EcsCombatActionId::EnemyPunch),
					static_cast<int>(EcsCombatActionId::EnemyJumpAttack),
					static_cast<int>(EcsCombatActionId::EnemyShoot)
				};
				int selectedAction = 0;
				for (int i = 0; i < IM_ARRAYSIZE(actionIds); ++i) {
					if (runtime.combatHitboxOverrideAction == actionIds[i]) {
						selectedAction = i;
						break;
					}
				}
				ImGui::Checkbox("Override selected action timing", &runtime.combatHitboxOverride);
				if (ImGui::Combo("Action", &selectedAction, actionNames, IM_ARRAYSIZE(actionNames))) {
					runtime.combatHitboxOverrideAction = actionIds[selectedAction];
					gDebugUi.combatHitboxEditorConfirmSave = false;
				}
				ImGui::InputFloat("Authoring FPS", &gDebugUi.combatHitboxEditorFps, 1.0f, 5.0f, "%.1f");
				gDebugUi.combatHitboxEditorFps = ClampCombatEditorFloat(gDebugUi.combatHitboxEditorFps, 30.0f, 1.0f, 240.0f);

				DrawCombatEditorTimingTimeline(data, runtime, gDebugUi.combatHitboxEditorFps);
				const bool selectedActionIsLive = IsCombatEditorActionLive(data, runtime);
				const float currentActionTime = CombatEditorCurrentTime(data, runtime);
				ImGui::BeginDisabled(!selectedActionIsLive);
				if (ImGui::Button("Snap hit start = current frame")) {
					const float oldHitEnd = runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive;
					runtime.combatHitboxOverrideStartup = currentActionTime;
					runtime.combatHitboxOverrideActive = (std::max)(0.0f, oldHitEnd - runtime.combatHitboxOverrideStartup);
				}
				ImGui::SameLine();
				if (ImGui::Button("Snap hit end = current frame")) {
					runtime.combatHitboxOverrideActive = (std::max)(0.0f, currentActionTime - runtime.combatHitboxOverrideStartup);
				}
				ImGui::SameLine();
				if (ImGui::Button("Snap cancel start")) {
					runtime.combatHitboxOverrideCancelStart = currentActionTime;
					runtime.combatHitboxOverrideCancelEnd = (std::max)(runtime.combatHitboxOverrideCancelStart, runtime.combatHitboxOverrideCancelEnd);
				}
				ImGui::SameLine();
				if (ImGui::Button("Snap cancel end")) {
					runtime.combatHitboxOverrideCancelEnd = (std::max)(runtime.combatHitboxOverrideCancelStart, currentActionTime);
				}
				ImGui::EndDisabled();
				if (!selectedActionIsLive) {
					ImGui::TextDisabled("Play the selected action, then use Snap buttons to align hit/cancel frames to the animation.");
				}
				DrawCombatEditorHitboxPreview(runtime, data);

				int hitboxFrames[2] = {
					CombatSecondsToFrame(runtime.combatHitboxOverrideStartup, gDebugUi.combatHitboxEditorFps),
					CombatSecondsToFrame(runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive, gDebugUi.combatHitboxEditorFps)
				};
				if (ImGui::InputInt2("Hitbox frames start/end", hitboxFrames)) {
					hitboxFrames[0] = (std::max)(0, hitboxFrames[0]);
					hitboxFrames[1] = (std::max)(hitboxFrames[0], hitboxFrames[1]);
					runtime.combatHitboxOverrideStartup = CombatFrameToSeconds(hitboxFrames[0], gDebugUi.combatHitboxEditorFps);
					runtime.combatHitboxOverrideActive = CombatFrameToSeconds(hitboxFrames[1] - hitboxFrames[0], gDebugUi.combatHitboxEditorFps);
				}
				int cancelFrames[2] = {
					CombatSecondsToFrame(runtime.combatHitboxOverrideCancelStart, gDebugUi.combatHitboxEditorFps),
					CombatSecondsToFrame(runtime.combatHitboxOverrideCancelEnd, gDebugUi.combatHitboxEditorFps)
				};
				if (ImGui::InputInt2("Cancel frames start/end", cancelFrames)) {
					cancelFrames[0] = (std::max)(0, cancelFrames[0]);
					cancelFrames[1] = (std::max)(cancelFrames[0], cancelFrames[1]);
					runtime.combatHitboxOverrideCancelStart = CombatFrameToSeconds(cancelFrames[0], gDebugUi.combatHitboxEditorFps);
					runtime.combatHitboxOverrideCancelEnd = CombatFrameToSeconds(cancelFrames[1], gDebugUi.combatHitboxEditorFps);
				}
				ImGui::TextDisabled("Hitbox %.3fs -> %.3fs | cancel %.3fs -> %.3fs",
					runtime.combatHitboxOverrideStartup,
					runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive,
					runtime.combatHitboxOverrideCancelStart,
					runtime.combatHitboxOverrideCancelEnd);
				ImGui::InputFloat("Hitbox start", &runtime.combatHitboxOverrideStartup, 0.005f, 0.050f, "%.3fs");
				ImGui::InputFloat("Hitbox duration", &runtime.combatHitboxOverrideActive, 0.005f, 0.050f, "%.3fs");
				ImGui::InputFloat("Combo cancel start", &runtime.combatHitboxOverrideCancelStart, 0.005f, 0.050f, "%.3fs");
				ImGui::InputFloat("Combo cancel end", &runtime.combatHitboxOverrideCancelEnd, 0.005f, 0.050f, "%.3fs");
				ImGui::InputFloat3("Hitbox center", runtime.combatHitboxOverrideCenter, "%.3f");
				ImGui::InputFloat3("Hitbox half extents", runtime.combatHitboxOverrideHalfExtents, "%.3f");
				ImGui::InputFloat("Committed move", &runtime.combatHitboxOverrideCommittedMoveDistance, 0.02f, 0.10f, "%.3fm");
				ImGui::InputFloat("Committed move end", &runtime.combatHitboxOverrideCommittedMoveEnd, 0.005f, 0.050f, "%.3fs");
				runtime.combatHitboxOverrideStartup = ClampCombatEditorFloat(runtime.combatHitboxOverrideStartup, 0.0f, 0.0f, 5.0f);
				runtime.combatHitboxOverrideActive = ClampCombatEditorFloat(runtime.combatHitboxOverrideActive, 0.0f, 0.0f, 5.0f);
				runtime.combatHitboxOverrideCancelStart = ClampCombatEditorFloat(runtime.combatHitboxOverrideCancelStart, 0.0f, 0.0f, 5.0f);
				runtime.combatHitboxOverrideCancelEnd = ClampCombatEditorFloat(runtime.combatHitboxOverrideCancelEnd, runtime.combatHitboxOverrideCancelStart, runtime.combatHitboxOverrideCancelStart, 5.0f);
				runtime.combatHitboxOverrideCommittedMoveDistance = ClampCombatEditorFloat(runtime.combatHitboxOverrideCommittedMoveDistance, 0.0f, 0.0f, 5.0f);
				runtime.combatHitboxOverrideCommittedMoveEnd = ClampCombatEditorFloat(runtime.combatHitboxOverrideCommittedMoveEnd, 0.0f, 0.0f, 5.0f);
				for (int axis = 0; axis < 3; ++axis) {
					runtime.combatHitboxOverrideCenter[axis] = ClampCombatEditorFloat(runtime.combatHitboxOverrideCenter[axis], 0.0f, -5.0f, 5.0f);
					runtime.combatHitboxOverrideHalfExtents[axis] = ClampCombatEditorFloat(runtime.combatHitboxOverrideHalfExtents[axis], 0.0f, 0.0f, 5.0f);
				}
				ImGui::SeparatorText("Collision pose curve");
				ImGui::Checkbox("Override action collision pose", &runtime.combatCollisionPoseOverride);
				runtime.combatCollisionPoseOverrideAction = runtime.combatHitboxOverrideAction;
				ImGui::Text("Runtime pose: height x%.2f | capsule Y %.3f | mesh Y %.3f | effective H %.2f",
					data.combatCollisionCapsuleHeightScale,
					data.combatCollisionCapsuleCenterYOffset,
					data.combatCollisionMeshYOffset,
					data.combatCollisionEffectiveCapsuleHeight);
				ImGui::TextWrapped("Mesh Y offset is applied by default. Capsule height/center are authored here but only affect physics when DX12_COMBAT_COLLISION_POSE_PHYSICS=1, because changing a Jolt CharacterVirtual shape every frame is expensive unless we opt into stance testing.");
				DrawCombatEditorCollisionPoseCurve(data, runtime, gDebugUi.combatHitboxEditorFps);
				ImGui::DragInt("Pose key count", &runtime.combatCollisionPoseOverrideKeyCount, 0.05f, 1, 4);
				runtime.combatCollisionPoseOverrideKeyCount = (std::max)(1, (std::min)(runtime.combatCollisionPoseOverrideKeyCount, 4));
				for (int key = 0; key < runtime.combatCollisionPoseOverrideKeyCount; ++key) {
					ImGui::PushID(key);
					int poseFrame = CombatSecondsToFrame(runtime.combatCollisionPoseKeyTime[key], gDebugUi.combatHitboxEditorFps);
					if (ImGui::InputInt("Frame", &poseFrame)) {
						runtime.combatCollisionPoseKeyTime[key] = CombatFrameToSeconds(poseFrame, gDebugUi.combatHitboxEditorFps);
					}
					ImGui::InputFloat("Time", &runtime.combatCollisionPoseKeyTime[key], 0.005f, 0.050f, "%.3fs");
					ImGui::InputFloat("Capsule height scale", &runtime.combatCollisionPoseHeightScale[key], 0.005f, 0.050f, "%.3f");
					ImGui::InputFloat("Capsule center Y", &runtime.combatCollisionPoseCenterYOffset[key], 0.002f, 0.020f, "%.3f");
					ImGui::InputFloat("Mesh visual Y", &runtime.combatCollisionPoseMeshYOffset[key], 0.002f, 0.020f, "%.3f");
					runtime.combatCollisionPoseKeyTime[key] = ClampCombatEditorFloat(runtime.combatCollisionPoseKeyTime[key], 0.0f, 0.0f, 10.0f);
					runtime.combatCollisionPoseHeightScale[key] = ClampCombatEditorFloat(runtime.combatCollisionPoseHeightScale[key], 1.0f, 0.35f, 1.25f);
					runtime.combatCollisionPoseCenterYOffset[key] = ClampCombatEditorFloat(runtime.combatCollisionPoseCenterYOffset[key], 0.0f, -0.50f, 0.50f);
					runtime.combatCollisionPoseMeshYOffset[key] = ClampCombatEditorFloat(runtime.combatCollisionPoseMeshYOffset[key], 0.0f, -0.75f, 0.75f);
					ImGui::Separator();
					ImGui::PopID();
				}
				if (ImGui::Button("Auto fill pose keys from timing")) {
					const float duration = CombatEditorTimelineDuration(data, runtime);
					const float middle = runtime.combatHitboxOverrideStartup + runtime.combatHitboxOverrideActive * 0.5f;
					runtime.combatCollisionPoseOverride = true;
					runtime.combatCollisionPoseOverrideAction = runtime.combatHitboxOverrideAction;
					runtime.combatCollisionPoseOverrideKeyCount = 4;
					runtime.combatCollisionPoseKeyTime[0] = 0.0f;
					runtime.combatCollisionPoseKeyTime[1] = (std::max)(0.0f, runtime.combatHitboxOverrideStartup);
					runtime.combatCollisionPoseKeyTime[2] = (std::max)(runtime.combatCollisionPoseKeyTime[1], middle);
					runtime.combatCollisionPoseKeyTime[3] = duration;
					runtime.combatCollisionPoseHeightScale[0] = 1.0f;
					runtime.combatCollisionPoseHeightScale[1] = 0.94f;
					runtime.combatCollisionPoseHeightScale[2] = 0.96f;
					runtime.combatCollisionPoseHeightScale[3] = 1.0f;
					runtime.combatCollisionPoseCenterYOffset[0] = 0.0f;
					runtime.combatCollisionPoseCenterYOffset[1] = 0.0f;
					runtime.combatCollisionPoseCenterYOffset[2] = 0.0f;
					runtime.combatCollisionPoseCenterYOffset[3] = 0.0f;
					runtime.combatCollisionPoseMeshYOffset[0] = 0.0f;
					runtime.combatCollisionPoseMeshYOffset[1] = -0.035f;
					runtime.combatCollisionPoseMeshYOffset[2] = -0.020f;
					runtime.combatCollisionPoseMeshYOffset[3] = 0.0f;
				}
				if (ImGui::Button("Copy current action timing")) {
					runtime.combatHitboxOverride = data.combatAction != static_cast<int>(EcsCombatActionId::None);
					runtime.combatHitboxOverrideAction = data.combatAction;
					runtime.combatHitboxOverrideStartup = data.combatActionStartup;
					runtime.combatHitboxOverrideActive = data.combatActionActive;
					runtime.combatHitboxOverrideCancelStart = data.combatActionCancelStart;
					runtime.combatHitboxOverrideCancelEnd = data.combatActionCancelEnd;
					runtime.combatHitboxOverrideCommittedMoveDistance = data.combatCommittedMoveRemaining;
				}
				ImGui::SameLine();
				if (ImGui::Button("Copy Data Patch")) {
					gDebugUi.combatHitboxEditorSnippet = BuildCombatActionPatchSnippet(runtime, gDebugUi.combatHitboxEditorFps);
					ImGui::SetClipboardText(gDebugUi.combatHitboxEditorSnippet.c_str());
					gDebugUi.combatHitboxEditorStatus = "Copied CombatActions patch to clipboard.";
				}
				ImGui::SameLine();
				if (ImGui::Button("Save Selected Action")) {
					gDebugUi.combatHitboxEditorConfirmSave = true;
					gDebugUi.combatHitboxEditorStatus = "Confirm to overwrite only the selected action block. A .bak file will be written first.";
				}
				if (gDebugUi.combatHitboxEditorConfirmSave) {
					ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.22f, 1.0f), "Confirm overwrite selected action in CombatActions.txt?");
					if (ImGui::Button("Confirm Save + Reload")) {
						if (SaveCombatActionOverrideToFile(runtime, gDebugUi.combatHitboxEditorStatus)) {
							gDebugUi.combatDataReloadRequested = true;
						}
						gDebugUi.combatHitboxEditorConfirmSave = false;
					}
					ImGui::SameLine();
					if (ImGui::Button("Cancel Save")) {
						gDebugUi.combatHitboxEditorConfirmSave = false;
						gDebugUi.combatHitboxEditorStatus = "Save canceled.";
					}
				}
				if (!gDebugUi.combatHitboxEditorStatus.empty()) {
					ImGui::TextWrapped("%s", gDebugUi.combatHitboxEditorStatus.c_str());
				}
				ImGui::TextDisabled("Runtime preview + safe save. This edits only the selected action block and keeps CombatActions.txt.bak.");
			}
			if (ImGui::Button("Reset Combat Training")) {
				gDebugUi.combatTrainingResetRequested = true;
			}
			ImGui::SameLine();
			ImGui::TextDisabled("Restores HP, hurtboxes, AI, actions, and lock-on state.");
			if (ImGui::Button("Reload Combat Data")) {
				gDebugUi.combatDataReloadRequested = true;
			}
			ImGui::SameLine();
			ImGui::TextDisabled("Reloads Res/Gameplay/CombatActions.txt.");
		}
		ImGui::Separator();
		if (ImGui::CollapsingHeader("Recent Gameplay Events", ImGuiTreeNodeFlags_DefaultOpen)) {
			if (data.gameplayEventHistory.empty()) {
				ImGui::TextDisabled("No gameplay events yet. Press E on a focused interactable.");
			}
			else {
				const size_t maxRows = data.gameplayEventHistory.size();
				for (size_t i = 0; i < maxRows; ++i) {
					const EcsGameplayEvent& event = data.gameplayEventHistory[maxRows - i - 1];
					const bool encounterEvent = event.type == EcsGameplayEvent::Type::EncounterStarted ||
						event.type == EcsGameplayEvent::Type::EncounterCompleted;
					const bool levelFlowEvent = event.type == EcsGameplayEvent::Type::LevelObjectiveChanged ||
						event.type == EcsGameplayEvent::Type::LevelCompleted ||
						event.type == EcsGameplayEvent::Type::PlayerDefeated ||
						event.type == EcsGameplayEvent::Type::PlayerRespawned;
					const char* eventDetail = event.combatAction != EcsCombatActionId::None
						? CombatActionUiName(event.combatAction)
						: (levelFlowEvent ? "LevelFlow" : (encounterEvent ? "Encounter" : GameplayEventKindName(event.interactableKind)));
					ImGui::Text("#%llu %-9s %-16s actor=%u target=%u label=%s",
						static_cast<unsigned long long>(event.sequence),
						GameplayEventTypeName(event.type),
						eventDetail,
						event.actor.id,
						event.target.id,
						event.label.empty() ? "<none>" : event.label.c_str());
				}
			}
		}
		if (ImGui::CollapsingHeader("Recent Combat Presentation", ImGuiTreeNodeFlags_DefaultOpen)) {
			if (data.combatPresentationHistory.empty()) {
				ImGui::TextDisabled("No combat presentation events yet. Attack, dodge, lock-on, or exhaust stamina.");
			}
			else {
				const size_t maxRows = data.combatPresentationHistory.size();
				for (size_t i = 0; i < maxRows; ++i) {
					const EcsCombatPresentationEvent& event = data.combatPresentationHistory[maxRows - i - 1];
					ImGui::Text("#%llu %-12s actor=%u target=%u value=%.1f label=%s",
						static_cast<unsigned long long>(event.sequence),
						CombatPresentationEventUiName(event.kind),
						event.actor.id,
						event.target.id,
						event.value,
						event.label.empty() ? "<none>" : event.label.c_str());
				}
			}
		}
		ImGui::Separator();
		ImGui::Text("Controls");
		ImGui::BulletText("F1: toggle debug UI");
		ImGui::BulletText("F2: toggle editor mode");
		ImGui::BulletText("Tab: toggle debug camera");
		ImGui::BulletText("WASD: move player/debug camera");
		ImGui::BulletText("[ / ]: lower / raise debug camera");
		ImGui::BulletText("Arrow keys: look/yaw debug camera");
		ImGui::BulletText("Shift: sprint/fast camera");
		ImGui::BulletText("Space: gameplay jump");
		ImGui::BulletText("E: focus/activate interactable");
		ImGui::BulletText("LMB/RMB/Q: light attack / heavy attack / dodge");
		ImGui::BulletText("Souls-like stamina: attacks, dodge, and sprint consume stamina");
		ImGui::BulletText("Ctrl: lock-on nearest enemy, Ctrl+WASD: dash test");
		ImGui::BulletText("Z/X: switch lock-on target");
	}

	void DrawArenaPanel(const DebugUiFrameData&) {
		static constexpr const char* kLabels[kDebugArenaRosterArchetypeCount] = {
			"Goblin", "Bandit", "Slime", "Guard", "Ranger", "Arcanist"
		};
		static constexpr const char* kRoles[kDebugArenaRosterArchetypeCount] = {
			"Skirmisher", "Melee", "Leap / melee", "Front line", "Ranged", "Ranged / burst"
		};
		ImGui::TextUnformatted("Combat Node Roster");
		ImGui::TextWrapped("Choose both sides, launch a temporary in-world combat node, then close this panel with F1 to watch the fight.");
		ImGui::TextDisabled("Counts are per archetype (0-12). This tool does not alter campaign progress.");
		static constexpr const char* kBattleModeItems[] = {
			"Encounter - individual decisions",
			"Legion - squads and formation pressure",
			"Siege - reserved interface"
		};
		int battleModeIndex = static_cast<int>(gDebugUi.arenaBattleMode);
		if (ImGui::Combo("Battle mode", &battleModeIndex, kBattleModeItems, IM_ARRAYSIZE(kBattleModeItems))) {
			battleModeIndex = (std::max)(0, (std::min)(static_cast<int>(DebugArenaBattleMode::Siege), battleModeIndex));
			gDebugUi.arenaBattleMode = static_cast<DebugArenaBattleMode>(battleModeIndex);
		}
		switch (gDebugUi.arenaBattleMode) {
		case DebugArenaBattleMode::Encounter:
			ImGui::TextDisabled("Each fighter chooses a nearby hostile, closes distance, repositions, and uses its own skill cadence.");
			break;
		case DebugArenaBattleMode::Legion:
			ImGui::TextDisabled("Fighters keep squad slots, front/back roles, pressure, morale, and coordinated target priorities.");
			break;
		case DebugArenaBattleMode::Siege:
			ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.22f, 1.0f), "Siege mode is reserved for future gate, wall, assault, and defense rules.");
			break;
		default:
			break;
		}
		ImGui::Separator();
		if (ImGui::BeginTable("ArenaRosterTable", 4,
			ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			ImGui::TableSetupColumn("Unit");
			ImGui::TableSetupColumn("Ally", ImGuiTableColumnFlags_WidthFixed, 150.0f);
			ImGui::TableSetupColumn("Enemy", ImGuiTableColumnFlags_WidthFixed, 150.0f);
			ImGui::TableSetupColumn("Combat role");
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < kDebugArenaRosterArchetypeCount; ++i) {
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(kLabels[i]);
				ImGui::TableSetColumnIndex(1);
				if (ImGui::SmallButton("-##ally")) {
					gDebugUi.arenaAllyCounts[i] = (std::max)(0, gDebugUi.arenaAllyCounts[i] - 1);
				}
				ImGui::SameLine();
				ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "%d", gDebugUi.arenaAllyCounts[i]);
				ImGui::SameLine();
				if (ImGui::SmallButton("+##ally")) {
					gDebugUi.arenaAllyCounts[i] = (std::min)(12, gDebugUi.arenaAllyCounts[i] + 1);
				}
				ImGui::TableSetColumnIndex(2);
				if (ImGui::SmallButton("-##enemy")) {
					gDebugUi.arenaEnemyCounts[i] = (std::max)(0, gDebugUi.arenaEnemyCounts[i] - 1);
				}
				ImGui::SameLine();
				ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.32f, 1.0f), "%d", gDebugUi.arenaEnemyCounts[i]);
				ImGui::SameLine();
				if (ImGui::SmallButton("+##enemy")) {
					gDebugUi.arenaEnemyCounts[i] = (std::min)(12, gDebugUi.arenaEnemyCounts[i] + 1);
				}
				ImGui::TableSetColumnIndex(3);
				ImGui::TextUnformatted(kRoles[i]);
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		int allyTotal = 0;
		int enemyTotal = 0;
		for (size_t i = 0; i < kDebugArenaRosterArchetypeCount; ++i) {
			allyTotal += gDebugUi.arenaAllyCounts[i];
			enemyTotal += gDebugUi.arenaEnemyCounts[i];
		}
		ImGui::Spacing();
		ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "ALLY %d", allyTotal);
		ImGui::SameLine();
		ImGui::TextUnformatted("  vs  ");
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.32f, 1.0f), "ENEMY %d", enemyTotal);
		const bool siegeReserved = gDebugUi.arenaBattleMode == DebugArenaBattleMode::Siege;
		const bool canLaunch = allyTotal > 0 && enemyTotal > 0 && !siegeReserved;
		ImGui::BeginDisabled(!canLaunch);
		if (ImGui::Button("Launch Combat Node", ImVec2(190.0f, 0.0f))) {
			gDebugUi.arenaRosterRequest.valid = true;
			gDebugUi.arenaRosterRequest.clearOnly = false;
			gDebugUi.arenaRosterRequest.mode = gDebugUi.arenaBattleMode;
			gDebugUi.arenaRosterRequest.allyCounts = gDebugUi.arenaAllyCounts;
			gDebugUi.arenaRosterRequest.enemyCounts = gDebugUi.arenaEnemyCounts;
			gDebugUi.arenaRosterRequested = true;
			gDebugUi.arenaRosterStatus = "Submitting roster...";
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Clear Combat Node", ImVec2(170.0f, 0.0f))) {
			gDebugUi.arenaRosterRequest = {};
			gDebugUi.arenaRosterRequest.valid = true;
			gDebugUi.arenaRosterRequest.clearOnly = true;
			gDebugUi.arenaRosterRequested = true;
			gDebugUi.arenaRosterStatus = "Clearing arena...";
		}
		if (siegeReserved) {
			ImGui::TextDisabled("Siege is an interface placeholder; select Encounter or Legion to launch.");
		}
		else if (!canLaunch) {
			ImGui::TextDisabled("Add at least one ally and one enemy to launch.");
		}
		if (!gDebugUi.arenaRosterStatus.empty()) {
			ImGui::TextWrapped("%s", gDebugUi.arenaRosterStatus.c_str());
		}
	}

	const char* DebugDrawCategoryName(DebugDrawCategory category) {
		switch (category) {
		case DebugDrawCategory::Collision: return "Collision";
		case DebugDrawCategory::Trigger: return "Triggers";
		case DebugDrawCategory::Interaction: return "Interaction";
		case DebugDrawCategory::Gameplay: return "Gameplay";
		case DebugDrawCategory::Camera: return "Camera";
		case DebugDrawCategory::Animation: return "Animation";
		case DebugDrawCategory::IK: return "IK";
		case DebugDrawCategory::Grid: return "Grid";
		case DebugDrawCategory::Physics: return "Physics";
		case DebugDrawCategory::SpatialSemantics: return "Spatial Semantics";
		default: return "Unknown";
		}
	}

	void DrawDebugDrawCategoryToggle(const char* label, bool* value) {
		ImGui::Checkbox(label, value);
	}

	void DrawDebugDrawPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const DebugDrawStats& stats = data.debugDrawStats;
		ImGui::Text("DebugDraw: %s", stats.enabled ? "enabled" : "disabled");
		ImGui::Text("Commands %zu | lines %zu | vertices %zu | buffer %.1f KB",
			stats.commandCount,
			stats.lineCount,
			stats.vertexCount,
			static_cast<float>(stats.vertexBufferBytes) / 1024.0f);
		ImGui::Text("Mask 0x%08X | grew %d | overflow %d",
			stats.categoryMask,
			stats.bufferGrew ? 1 : 0,
			stats.overflowed ? 1 : 0);
		ImGui::Separator();
		ImGui::Text("Runtime toggles");
		ImGui::Checkbox("Enable DebugDraw", &settings.debugDrawEnabled);
		ImGui::Checkbox("Depth test", &settings.debugDrawDepth);
		ImGui::SameLine();
		ImGui::Checkbox("XRay helpers", &settings.debugDrawXRay);
		ImGui::TextDisabled("Selected only is reserved for the future editor selection layer.");
		ImGui::Separator();
		ImGui::Text("Categories");
		DrawDebugDrawCategoryToggle("Collision", &settings.debugDrawCollision);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("Triggers", &settings.debugDrawTriggers);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("Interaction", &settings.debugDrawInteraction);
		DrawDebugDrawCategoryToggle("Gameplay", &settings.debugDrawGameplay);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("Camera", &settings.debugDrawCamera);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("IK", &settings.debugDrawIk);
		DrawDebugDrawCategoryToggle("Grid", &settings.debugDrawGrid);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("Physics", &settings.debugDrawPhysics);
		ImGui::SameLine();
		DrawDebugDrawCategoryToggle("Animation", &settings.debugDrawAnimation);
		DrawDebugDrawCategoryToggle("Spatial Semantics", &settings.debugDrawSpatialSemantics);
		ImGui::Separator();
		if (ImGui::Button("Gameplay visual preset")) {
			settings.debugDrawEnabled = true;
			settings.debugDrawDepth = true;
			settings.debugDrawXRay = true;
			settings.debugDrawGrid = true;
			settings.debugDrawCollision = true;
			settings.debugDrawTriggers = true;
			settings.debugDrawInteraction = true;
			settings.debugDrawCamera = true;
			settings.debugDrawIk = true;
			settings.debugDrawGameplay = true;
			settings.debugDrawPhysics = true;
			settings.debugDrawAnimation = false;
		}
		ImGui::SameLine();
		if (ImGui::Button("Collision only")) {
			settings.debugDrawEnabled = true;
			settings.debugDrawGrid = false;
			settings.debugDrawCollision = true;
			settings.debugDrawTriggers = false;
			settings.debugDrawInteraction = false;
			settings.debugDrawCamera = false;
			settings.debugDrawIk = false;
			settings.debugDrawGameplay = false;
			settings.debugDrawPhysics = true;
			settings.debugDrawAnimation = false;
		}
		ImGui::SameLine();
		if (ImGui::Button("Hide all")) {
			settings.debugDrawEnabled = false;
		}
		ImGui::Spacing();
		if (ImGui::TreeNode("Active category bits")) {
			for (int i = 0; i < static_cast<int>(DebugDrawCategory::Count); ++i) {
				const DebugDrawCategory category = static_cast<DebugDrawCategory>(i);
				ImGui::BulletText("%s: %s",
					DebugDrawCategoryName(category),
					(stats.categoryMask & DebugDrawSettings::CategoryBit(category)) ? "on" : "off");
			}
			ImGui::TreePop();
		}
		ImGui::TextWrapped("This pass is separate from PBR/glTF and draws after postprocess, before ImGui. Wire primitives are temporary development visuals, not saved level geometry.");
	}

	const char* PrimitiveMeshKindName(PrimitiveMeshKind kind) {
		switch (kind) {
		case PrimitiveMeshKind::Cube: return "Cube";
		case PrimitiveMeshKind::Sphere: return "Sphere";
		case PrimitiveMeshKind::Capsule: return "Capsule";
		case PrimitiveMeshKind::Cylinder: return "Cylinder";
		case PrimitiveMeshKind::Cone: return "Cone";
		case PrimitiveMeshKind::Plane: return "Plane";
		case PrimitiveMeshKind::Grid: return "Grid";
		case PrimitiveMeshKind::Wedge: return "Wedge";
		case PrimitiveMeshKind::Pyramid: return "Pyramid";
		case PrimitiveMeshKind::Octahedron: return "Octahedron";
		default: return "Unknown";
		}
	}

	const char* DebugEditorActorTypeName(DebugEditorActorType type) {
		switch (type) {
		case DebugEditorActorType::Primitive: return "Primitive";
		case DebugEditorActorType::PlayerStart: return "Player Start";
		case DebugEditorActorType::Door: return "Door";
		case DebugEditorActorType::Portal: return "Portal";
		case DebugEditorActorType::Trigger: return "Trigger";
		case DebugEditorActorType::Switch: return "Switch";
		case DebugEditorActorType::MovingPlatform: return "Moving Platform";
		case DebugEditorActorType::DynamicProp: return "Dynamic Prop";
		case DebugEditorActorType::GltfGirl: return "Girl Display";
		case DebugEditorActorType::GltfMordred: return "Mordred Display";
		case DebugEditorActorType::ModelProp: return "Model Prop";
		case DebugEditorActorType::Checkpoint: return "Checkpoint";
		case DebugEditorActorType::EncounterVolume: return "Encounter Volume";
		case DebugEditorActorType::ObjectiveTrigger: return "Objective Trigger";
		case DebugEditorActorType::LevelExit: return "Level Exit";
		case DebugEditorActorType::EnemySpawn: return "Enemy Spawn";
		case DebugEditorActorType::Camp: return "Camp";
		case DebugEditorActorType::RestPoint: return "Rest Point";
		case DebugEditorActorType::HuntTarget: return "Hunt Target";
		case DebugEditorActorType::MonsterTerritory: return "Monster Territory";
		case DebugEditorActorType::TrackMarker: return "Track Marker";
		case DebugEditorActorType::ResourceNode: return "Resource Node";
		case DebugEditorActorType::Landmark: return "Landmark";
		case DebugEditorActorType::Shortcut: return "Shortcut";
		case DebugEditorActorType::ShortcutGate: return "Shortcut Gate";
		case DebugEditorActorType::SealGate: return "Seal Gate";
		case DebugEditorActorType::Relic: return "Relic";
		case DebugEditorActorType::Echo: return "Echo";
		case DebugEditorActorType::EliteGuard: return "Elite Guard";
		case DebugEditorActorType::RouteExit: return "Route Exit";
		case DebugEditorActorType::PointLight: return "Point Light";
		default: return "Unknown";
		}
	}

	const char* DebugEditorPrefabCategoryName(DebugEditorPrefabCategory category) {
		switch (category) {
		case DebugEditorPrefabCategory::Primitive: return "Primitive";
		case DebugEditorPrefabCategory::Physics: return "Physics";
		case DebugEditorPrefabCategory::Gameplay: return "Gameplay";
		case DebugEditorPrefabCategory::Character: return "Character";
		case DebugEditorPrefabCategory::Model: return "Models";
		case DebugEditorPrefabCategory::Lighting: return "Lighting";
		case DebugEditorPrefabCategory::Display: return "Display";
		default: return "Unknown";
		}
	}

	struct DebugEditorActorTemplateDesc {
		std::string prefabId = "primitive.cube";
		std::string displayName = "Cube";
		std::string description;
		DebugEditorPrefabCategory category = DebugEditorPrefabCategory::Primitive;
		DebugEditorActorType actorType = DebugEditorActorType::Primitive;
		PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
		DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
		PhysicsColliderRole role = PhysicsColliderRole::Wall;
		PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
		DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
		DirectX::XMFLOAT3 destinationOffset = { 0.0f, 0.0f, 6.0f };
		DirectX::XMFLOAT3 pingPongAxis = { 1.0f, 0.0f, 0.0f };
		float pingPongAmplitude = 2.0f;
		float pingPongSpeed = 0.75f;
		bool addCollider = true;
		bool dynamicBody = false;
		bool trigger = false;
		std::string modelPath;
		bool fromFile = false;
		EcsColliderShape colliderShape = EcsColliderShape::None;
		float roughness = 0.75f;
		float metallic = 0.0f;
		std::string baseColorTexturePath;
		std::string normalTexturePath;
		std::string roughnessTexturePath;
		std::string metallicTexturePath;
		std::string aoTexturePath;
		std::string emissiveTexturePath;
		float textureTiling = 1.0f;
	};

	EcsColliderShape DefaultColliderShapeForPrimitiveKind(PrimitiveMeshKind kind) {
		switch (kind) {
		case PrimitiveMeshKind::Sphere:
			return EcsColliderShape::Sphere;
		case PrimitiveMeshKind::Capsule:
			return EcsColliderShape::Capsule;
		case PrimitiveMeshKind::Cube:
		case PrimitiveMeshKind::Cylinder:
		case PrimitiveMeshKind::Cone:
		case PrimitiveMeshKind::Wedge:
		case PrimitiveMeshKind::Pyramid:
		case PrimitiveMeshKind::Octahedron:
		case PrimitiveMeshKind::Plane:
		case PrimitiveMeshKind::Grid:
		default:
			return EcsColliderShape::Box;
		}
	}

	const DebugEditorActorTemplateDesc kDebugEditorActorTemplates[] = {
		{ "primitive.cube", "Cube", "Static cube building block.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Cube, { 1.0f, 1.0f, 1.0f }, { 0.72f, 0.78f, 0.82f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.sphere", "Sphere", "Static sphere marker or prop.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Sphere, { 1.0f, 1.0f, 1.0f }, { 0.25f, 0.85f, 0.42f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.capsule", "Capsule", "Static capsule blocker.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Capsule, { 1.0f, 1.5f, 1.0f }, { 0.95f, 0.78f, 0.32f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.cylinder", "Cylinder", "Static cylinder blocker.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Cylinder, { 1.0f, 1.5f, 1.0f }, { 0.35f, 0.72f, 0.95f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.cone", "Cone", "Static cone marker.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Cone, { 1.0f, 1.0f, 1.0f }, { 0.95f, 0.45f, 0.22f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.wedge", "Wedge", "Triangular prism for blades, rims, braces and roof pieces.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Wedge, { 1.0f, 1.0f, 1.0f }, { 0.92f, 0.58f, 0.24f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.pyramid", "Pyramid", "Four-sided point for tips, caps and low-poly roofs.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Pyramid, { 1.0f, 1.0f, 1.0f }, { 0.82f, 0.40f, 0.72f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.octahedron", "Octahedron", "Faceted crystal, gem, ornament or magical core.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Octahedron, { 1.0f, 1.0f, 1.0f }, { 0.36f, 0.92f, 0.94f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "primitive.plane", "Plane", "Flat ground/platform primitive.", DebugEditorPrefabCategory::Primitive, DebugEditorActorType::Primitive, PrimitiveMeshKind::Plane, { 4.0f, 1.0f, 4.0f }, { 0.35f, 0.45f, 0.48f, 1.0f }, PhysicsColliderRole::Ground, PhysicsMaterialId::StaticWorld },
		{ "physics.dynamic_box", "Dynamic Box", "Pushable dynamic rigid body box.", DebugEditorPrefabCategory::Physics, DebugEditorActorType::DynamicProp, PrimitiveMeshKind::Cube, { 0.75f, 0.75f, 0.75f }, { 0.85f, 0.62f, 0.38f, 1.0f }, PhysicsColliderRole::DynamicPlaceholder, PhysicsMaterialId::LightProp, {}, {}, {}, 0.0f, 0.0f, true, true, false },
		{ "physics.dynamic_sphere", "Dynamic Sphere", "Pushable dynamic sphere.", DebugEditorPrefabCategory::Physics, DebugEditorActorType::DynamicProp, PrimitiveMeshKind::Sphere, { 0.75f, 0.75f, 0.75f }, { 0.50f, 0.62f, 0.95f, 1.0f }, PhysicsColliderRole::DynamicPlaceholder, PhysicsMaterialId::LightProp, {}, {}, {}, 0.0f, 0.0f, true, true, false },
		{ "physics.dynamic_capsule", "Dynamic Capsule", "Pushable dynamic capsule.", DebugEditorPrefabCategory::Physics, DebugEditorActorType::DynamicProp, PrimitiveMeshKind::Capsule, { 0.7f, 1.35f, 0.7f }, { 0.80f, 0.58f, 0.92f, 1.0f }, PhysicsColliderRole::DynamicPlaceholder, PhysicsMaterialId::LightProp, {}, {}, {}, 0.0f, 0.0f, true, true, false },
		{ "gameplay.player_start", "Player Start", "Move the gameplay player here when loaded.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::PlayerStart, PrimitiveMeshKind::Capsule, { 0.45f, 1.0f, 0.45f }, { 0.18f, 0.65f, 1.0f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "gameplay.checkpoint", "Checkpoint", "Respawn checkpoint for the level flow.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Checkpoint, PrimitiveMeshKind::Capsule, { 0.55f, 1.10f, 0.55f }, { 0.15f, 0.95f, 0.55f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "gameplay.encounter_volume", "Encounter Volume", "Starts and tracks the current combat encounter.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::EncounterVolume, PrimitiveMeshKind::Cube, { 7.0f, 1.20f, 7.0f }, { 0.95f, 0.28f, 0.18f, 0.55f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.enemy_spawn", "Enemy Spawn", "Spawns a combat enemy when a saved runtime level is loaded.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::EnemySpawn, PrimitiveMeshKind::Capsule, { 0.65f, 1.25f, 0.65f }, { 0.95f, 0.18f, 0.16f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.camp", "Camp", "Open-field safe preparation and respawn anchor.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Camp, PrimitiveMeshKind::Cylinder, { 1.35f, 0.18f, 1.35f }, { 0.18f, 0.85f, 0.95f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.rest_point", "Rest Point", "Small checkpoint/rest marker inside the open field.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::RestPoint, PrimitiveMeshKind::Capsule, { 0.65f, 1.10f, 0.65f }, { 0.15f, 0.95f, 0.55f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.target", "Hunt Target", "Primary monster/objective anchor for open-field hunt flow.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::HuntTarget, PrimitiveMeshKind::Capsule, { 0.85f, 1.65f, 0.85f }, { 1.0f, 0.22f, 0.12f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.territory", "Monster Territory", "Large roaming area used to leash/patrol hunt targets.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::MonsterTerritory, PrimitiveMeshKind::Cube, { 12.0f, 1.0f, 12.0f }, { 1.0f, 0.45f, 0.10f, 0.36f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "hunt.track", "Track Marker", "Trail clue that can guide the player toward the target.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::TrackMarker, PrimitiveMeshKind::Sphere, { 0.45f, 0.45f, 0.45f }, { 1.0f, 0.86f, 0.20f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.resource", "Resource Node", "Gatherable field resource placeholder.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::ResourceNode, PrimitiveMeshKind::Sphere, { 0.65f, 0.65f, 0.65f }, { 0.35f, 0.95f, 0.30f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.landmark", "Landmark", "Navigation landmark / map marker for large terrain.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Landmark, PrimitiveMeshKind::Cylinder, { 0.75f, 2.10f, 0.75f }, { 0.55f, 0.72f, 1.0f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "hunt.shortcut", "Shortcut", "Route connector or unlockable path marker.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Shortcut, PrimitiveMeshKind::Cube, { 1.35f, 1.30f, 0.28f }, { 0.95f, 0.72f, 0.22f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "route.shortcut_gate", "Shortcut Gate", "Unlockable return path gate for compact route loops.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::ShortcutGate, PrimitiveMeshKind::Cube, { 1.80f, 1.45f, 0.32f }, { 0.95f, 0.65f, 0.18f, 1.0f }, PhysicsColliderRole::Kinematic, PhysicsMaterialId::MovingPlatform, { 0.0f, 1.65f, 0.0f }, {}, {}, 0.0f, 0.0f, true, false, false },
		{ "route.seal_gate", "Seal Gate", "Objective gate opened by relic or elite defeat.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::SealGate, PrimitiveMeshKind::Cube, { 2.40f, 1.90f, 0.36f }, { 0.42f, 0.50f, 0.62f, 1.0f }, PhysicsColliderRole::Kinematic, PhysicsMaterialId::MovingPlatform, { 0.0f, 2.05f, 0.0f }, {}, {}, 0.0f, 0.0f, true, false, false },
		{ "route.relic", "Relic", "Objective pickup that unlocks route state.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Relic, PrimitiveMeshKind::Sphere, { 0.45f, 0.45f, 0.45f }, { 0.95f, 0.78f, 0.22f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "route.echo", "Echo", "One-shot route hint / environmental story node.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Echo, PrimitiveMeshKind::Sphere, { 0.42f, 0.42f, 0.42f }, { 0.52f, 0.72f, 1.0f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "route.elite_guard", "Elite Guard", "Route milestone enemy marker.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::EliteGuard, PrimitiveMeshKind::Capsule, { 0.85f, 1.65f, 0.85f }, { 0.95f, 0.28f, 0.18f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "route.exit", "Route Exit", "Completion marker beyond a seal.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::RouteExit, PrimitiveMeshKind::Cylinder, { 1.10f, 0.20f, 1.10f }, { 0.18f, 0.80f, 0.95f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.objective_trigger", "Objective Trigger", "Non-blocking trigger for future objective scripting.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::ObjectiveTrigger, PrimitiveMeshKind::Cube, { 2.0f, 0.45f, 2.0f }, { 0.95f, 0.85f, 0.20f, 0.65f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.level_exit", "Level Exit", "Exit marker used by the level flow completion objective.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::LevelExit, PrimitiveMeshKind::Cylinder, { 1.10f, 0.22f, 1.10f }, { 0.15f, 0.95f, 0.95f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, { 0.0f, 0.0f, 6.0f }, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.door", "Door", "Interactable kinematic door.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Door, PrimitiveMeshKind::Cube, { 1.35f, 1.90f, 0.25f }, { 0.72f, 0.74f, 0.70f, 1.0f }, PhysicsColliderRole::Kinematic, PhysicsMaterialId::MovingPlatform },
		{ "gameplay.portal", "Portal", "Interactable portal trigger.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Portal, PrimitiveMeshKind::Cylinder, { 0.95f, 0.16f, 0.95f }, { 0.15f, 0.78f, 0.95f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, { 0.0f, 0.0f, 6.0f }, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.trigger", "Trigger Volume", "Non-blocking gameplay trigger volume.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Trigger, PrimitiveMeshKind::Cube, { 2.0f, 0.35f, 2.0f }, { 0.95f, 0.80f, 0.20f, 0.85f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, true, false, true },
		{ "gameplay.switch", "Switch", "Interactable placeholder switch.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::Switch, PrimitiveMeshKind::Cube, { 0.75f, 0.45f, 0.75f }, { 0.30f, 0.58f, 0.95f, 1.0f }, PhysicsColliderRole::Wall, PhysicsMaterialId::StaticWorld },
		{ "gameplay.moving_platform", "Moving Platform", "Kinematic platform with ping-pong motion.", DebugEditorPrefabCategory::Gameplay, DebugEditorActorType::MovingPlatform, PrimitiveMeshKind::Cube, { 2.6f, 0.28f, 1.6f }, { 0.40f, 0.80f, 0.62f, 1.0f }, PhysicsColliderRole::Ground, PhysicsMaterialId::MovingPlatform, {}, {}, { 1.0f, 0.0f, 0.0f }, 2.0f, 0.75f, true, false, false },
		{ "display.girl", "Girl Display", "Animated glTF girl display actor.", DebugEditorPrefabCategory::Character, DebugEditorActorType::GltfGirl, PrimitiveMeshKind::Capsule, { 1.0f, 1.0f, 1.0f }, { 0.30f, 0.90f, 1.0f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "display.mordred", "Mordred Display", "Animated glTF Mordred display actor.", DebugEditorPrefabCategory::Display, DebugEditorActorType::GltfMordred, PrimitiveMeshKind::Capsule, { 1.0f, 1.0f, 1.0f }, { 0.55f, 0.85f, 1.0f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false },
		{ "lighting.point", "Point Light", "Local punctual light saved with the level and submitted to the shared PBR light list.", DebugEditorPrefabCategory::Lighting, DebugEditorActorType::PointLight, PrimitiveMeshKind::Sphere, { 0.28f, 0.28f, 0.28f }, { 1.0f, 0.72f, 0.42f, 1.0f }, PhysicsColliderRole::Trigger, PhysicsMaterialId::Default, {}, {}, {}, 0.0f, 0.0f, false, false, false }
	};

	std::vector<DebugEditorActorTemplateDesc> gEditorPrefabFileTemplates;
	bool gEditorPrefabFileTemplatesLoaded = false;
	std::vector<DebugEditorActorTemplateDesc> gEditorModelFileTemplates;
	bool gEditorModelFileTemplatesLoaded = false;

	DebugEditorActorType ClampDebugEditorActorTypeForUi(int value) {
		if (value < 0 || value >= static_cast<int>(DebugEditorActorType::Count)) {
			return DebugEditorActorType::Primitive;
		}
		return static_cast<DebugEditorActorType>(value);
	}

	PrimitiveMeshKind ClampPrimitiveMeshKindForUi(int value) {
		if (value < 0 || value > static_cast<int>(PrimitiveMeshKind::Octahedron)) {
			return PrimitiveMeshKind::Cube;
		}
		return static_cast<PrimitiveMeshKind>(value);
	}

	PhysicsColliderRole ClampPhysicsColliderRoleForUi(int value) {
		if (value < 0 || value > static_cast<int>(PhysicsColliderRole::DynamicPlaceholder)) {
			return PhysicsColliderRole::Wall;
		}
		return static_cast<PhysicsColliderRole>(value);
	}

	PhysicsMaterialId ClampPhysicsMaterialIdForUi(int value) {
		if (value < 0 || value >= static_cast<int>(PhysicsMaterialId::Count)) {
			return PhysicsMaterialId::Default;
		}
		return static_cast<PhysicsMaterialId>(value);
	}

	EcsColliderShape ClampEcsColliderShapeForUi(int value) {
		if (value < static_cast<int>(EcsColliderShape::None) ||
			value > static_cast<int>(EcsColliderShape::Capsule)) {
			return EcsColliderShape::None;
		}
		return static_cast<EcsColliderShape>(value);
	}

	struct DebugEditorRenderMaterialPresetDesc {
		const char* name = "Default PBR";
		const char* description = "";
		DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
		float roughness = 0.75f;
		float metallic = 0.0f;
	};

	const DebugEditorRenderMaterialPresetDesc kDebugEditorRenderMaterialPresets[] = {
		{ "Default PBR", "Neutral matte material for greybox and generic props.", { 0.72f, 0.78f, 0.82f, 1.0f }, 0.75f, 0.0f },
		{ "Painted Plastic", "Satin non-metal surface for gameplay props.", { 0.78f, 0.42f, 0.28f, 1.0f }, 0.52f, 0.0f },
		{ "Rubber", "Dark high-roughness non-metal material.", { 0.045f, 0.050f, 0.055f, 1.0f }, 0.88f, 0.0f },
		{ "Stone", "Cool rough non-metal material for rocks and ruins.", { 0.48f, 0.50f, 0.47f, 1.0f }, 0.82f, 0.0f },
		{ "Wood", "Warm rough non-metal placeholder for crates and planks.", { 0.58f, 0.38f, 0.20f, 1.0f }, 0.68f, 0.0f },
		{ "Brushed Steel", "Low-color metallic preset.", { 0.70f, 0.72f, 0.72f, 1.0f }, 0.34f, 1.0f },
		{ "Copper", "Warm metallic preset for pipes and decorative props.", { 0.95f, 0.55f, 0.28f, 1.0f }, 0.38f, 1.0f }
	};

	struct DebugEditorTexturePresetDesc {
		const char* name = "White / None";
		const char* path = "";
	};

	struct DebugEditorTextureSetPresetDesc {
		const char* name = "White / None";
		const char* baseColor = "";
		const char* normal = "";
		const char* roughness = "";
		const char* metallic = "";
		const char* ao = "";
		const char* emissive = "";
		float roughnessScalar = 0.75f;
		float metallicScalar = 0.0f;
		DirectX::XMFLOAT4 tint = { 1.0f, 1.0f, 1.0f, 1.0f };
	};

	const DebugEditorTexturePresetDesc kDebugEditorBaseColorTexturePresets[] = {
		{ "White / None", "" },
		{ "Grass Ground", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Color.png" },
		{ "Rock Face", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Color.png" },
		{ "Sand Ground", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_Color.png" },
		{ "Stone Road", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Color.png" },
		{ "Forest Roots", "Res/Terrain/Textures/ForestRootsGround01_ALBEDO_1K.png" },
		{ "Foliage Sheet", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Color.jpg" }
	};

	const DebugEditorTexturePresetDesc kDebugEditorNormalTexturePresets[] = {
		{ "Flat / None", "" },
		{ "Grass Ground", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_NormalDX.png" },
		{ "Rock Face", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_NormalDX.png" },
		{ "Sand Ground", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_NormalDX.png" },
		{ "Stone Road", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_NormalDX.png" },
		{ "Forest Roots", "Res/Terrain/Textures/ForestRootsGround01_NORMAL_DX_1K.png" },
		{ "Foliage Sheet", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_NormalDX.jpg" }
	};

	const DebugEditorTexturePresetDesc kDebugEditorRoughnessTexturePresets[] = {
		{ "Scalar / None", "" },
		{ "Grass Ground", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Roughness.png" },
		{ "Rock Face", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Roughness.png" },
		{ "Sand Ground", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_Roughness.png" },
		{ "Stone Road", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Roughness.png" },
		{ "Foliage Sheet", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Roughness.jpg" }
	};

	const DebugEditorTexturePresetDesc kDebugEditorMetallicTexturePresets[] = {
		{ "Scalar / None", "" },
		{ "Forest Roots", "Res/Terrain/Textures/ForestRootsGround01_METALLIC_1K.png" }
	};

	const DebugEditorTexturePresetDesc kDebugEditorAoTexturePresets[] = {
		{ "White / None", "" },
		{ "Forest Roots", "Res/Terrain/Textures/ForestRootsGround01_AO_1K.png" }
	};

	const DebugEditorTexturePresetDesc kDebugEditorEmissiveTexturePresets[] = {
		{ "Black / None", "" }
	};

	const DebugEditorTextureSetPresetDesc kDebugEditorTextureSetPresets[] = {
		{ "White / None", "", "", "", "", "", "", 0.75f, 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
		{ "Grass Ground", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Color.png", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_NormalDX.png", "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Roughness.png", "", "", "", 0.82f, 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
		{ "Rock Face", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Color.png", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_NormalDX.png", "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Roughness.png", "", "", "", 0.86f, 0.0f, { 0.96f, 0.96f, 0.96f, 1.0f } },
		{ "Sand Ground", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_Color.png", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_NormalDX.png", "Res/Terrain/Textures/sand_1K-PNG/Ground054_1K-PNG_Roughness.png", "", "", "", 0.78f, 0.0f, { 1.0f, 0.96f, 0.88f, 1.0f } },
		{ "Stone Road", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Color.png", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_NormalDX.png", "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Roughness.png", "", "", "", 0.84f, 0.0f, { 0.96f, 0.96f, 0.96f, 1.0f } },
		{ "Forest Roots", "Res/Terrain/Textures/ForestRootsGround01_ALBEDO_1K.png", "Res/Terrain/Textures/ForestRootsGround01_NORMAL_DX_1K.png", "", "Res/Terrain/Textures/ForestRootsGround01_METALLIC_1K.png", "Res/Terrain/Textures/ForestRootsGround01_AO_1K.png", "", 0.80f, 0.0f, { 0.98f, 0.98f, 0.98f, 1.0f } },
		{ "Foliage Sheet", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Color.jpg", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_NormalDX.jpg", "Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Roughness.jpg", "", "", "", 0.76f, 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } }
	};

	std::string NormalizeUiTexturePath(std::string path) {
		for (char& ch : path) {
			if (ch == '\\') {
				ch = '/';
			}
		}
		while (path.size() >= 2 && path[0] == '.' && (path[1] == '/' || path[1] == '\\')) {
			path.erase(path.begin(), path.begin() + 2);
		}
		if (path == "<none>" || path == "none" || path == "None") {
			path.clear();
		}
		return path;
	}

	const char* FileNameFromPath(const std::string& path) {
		const size_t slash = path.find_last_of("/\\");
		return slash == std::string::npos ? path.c_str() : path.c_str() + slash + 1;
	}

	bool AllocateDebugUiPersistentDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE& outCpu, D3D12_GPU_DESCRIPTOR_HANDLE& outGpu) {
		outCpu = {};
		outGpu = {};
		if (!gDebugUi.srvHeap || gDebugUi.descriptorSize == 0) {
			return false;
		}
		for (UINT i = 0; i < gDebugUi.descriptorCount; ++i) {
			if (gDebugUi.descriptorUsed[i]) {
				continue;
			}
			gDebugUi.descriptorUsed[i] = true;
			outCpu.ptr = gDebugUi.cpuBase.ptr + static_cast<SIZE_T>(i) * gDebugUi.descriptorSize;
			outGpu.ptr = gDebugUi.gpuBase.ptr + static_cast<UINT64>(i) * gDebugUi.descriptorSize;
			return true;
		}
		if (!gDebugUi.loggedDescriptorOverflow) {
			printf("[DebugUI] Texture preview descriptors exhausted. Increase DX12_IMGUI_DESCRIPTOR_COUNT.\n");
			gDebugUi.loggedDescriptorOverflow = true;
		}
		return false;
	}

	void WriteDebugUiTextureSrv(ID3D12Resource* texture, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		if (!texture || handle.ptr == 0) {
			return;
		}
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = format == DXGI_FORMAT_UNKNOWN ? texture->GetDesc().Format : format;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = texture->GetDesc().MipLevels;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	DebugUiTexturePreview* FindOrCreateTexturePreview(const std::string& rawPath) {
		const std::string path = NormalizeUiTexturePath(rawPath);
		if (path.empty()) {
			return nullptr;
		}
		for (DebugUiTexturePreview& preview : gDebugUi.texturePreviews) {
			if (_stricmp(preview.path.c_str(), path.c_str()) == 0) {
				preview.requested = true;
				return &preview;
			}
		}
		DebugUiTexturePreview preview = {};
		preview.path = path;
		preview.requested = true;
		gDebugUi.texturePreviews.push_back(preview);
		return &gDebugUi.texturePreviews.back();
	}

	void DrawTexturePreviewThumbnail(const std::string& path, const ImVec2& size = ImVec2(42.0f, 42.0f)) {
		DebugUiTexturePreview* preview = FindOrCreateTexturePreview(path);
		if (!preview) {
			ImGui::Dummy(size);
			return;
		}
		if (preview->ready && preview->gpu.ptr != 0) {
			ImGui::Image(static_cast<ImTextureID>(preview->gpu.ptr), size);
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", preview->path.c_str());
			}
			return;
		}
		ImGui::Button(preview->failed ? "!" : "...", size);
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", preview->failed ? "Preview load failed" : preview->path.c_str());
		}
	}

	void ProcessDebugUiTexturePreviewUploads(ID3D12GraphicsCommandList* commandList) {
		if (!commandList) {
			return;
		}
		int uploadsThisFrame = 0;
		for (DebugUiTexturePreview& preview : gDebugUi.texturePreviews) {
			if (!preview.requested || preview.ready || preview.failed) {
				continue;
			}
			if (uploadsThisFrame >= 2) {
				break;
			}
			if (!AllocateDebugUiPersistentDescriptor(preview.cpu, preview.gpu)) {
				preview.failed = true;
				continue;
			}
			const std::wstring widePath(preview.path.begin(), preview.path.end());
			preview.texture = CreateTexture2D(commandList, widePath.c_str(), preview.format);
			if (!preview.texture) {
				preview.failed = true;
				continue;
			}
			WriteDebugUiTextureSrv(preview.texture, preview.format, preview.cpu);
			preview.ready = true;
			++uploadsThisFrame;
		}
	}

	bool DrawTextureSlotCombo(const char* label, std::string& texturePath, const DebugEditorTexturePresetDesc* presets, size_t presetCount) {
		texturePath = NormalizeUiTexturePath(texturePath);
		const char* preview = texturePath.empty() ? "White / None" : FileNameFromPath(texturePath);
		bool changed = false;
		ImGui::PushID(label);
		if (ImGui::BeginCombo(label, preview)) {
			for (size_t i = 0; i < presetCount; ++i) {
				const DebugEditorTexturePresetDesc& preset = presets[i];
				const std::string presetPath = NormalizeUiTexturePath(preset.path ? preset.path : "");
				const bool selected = texturePath == presetPath;
				if (ImGui::Selectable(preset.name, selected)) {
					texturePath = presetPath;
					changed = true;
				}
				if (ImGui::IsItemHovered() && !presetPath.empty()) {
					ImGui::SetTooltip("%s", presetPath.c_str());
				}
			}
			ImGui::EndCombo();
		}
		if (!texturePath.empty()) {
			ImGui::SameLine();
			if (ImGui::SmallButton("Clear")) {
				texturePath.clear();
				changed = true;
			}
		}
		if (!texturePath.empty()) {
			DrawTexturePreviewThumbnail(texturePath);
			ImGui::SameLine();
			ImGui::TextDisabled("%s", texturePath.c_str());
		}
		ImGui::PopID();
		return changed;
	}

	bool DrawBaseColorTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorBaseColorTexturePresets, _countof(kDebugEditorBaseColorTexturePresets));
	}

	bool DrawNormalTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorNormalTexturePresets, _countof(kDebugEditorNormalTexturePresets));
	}

	bool DrawRoughnessTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorRoughnessTexturePresets, _countof(kDebugEditorRoughnessTexturePresets));
	}

	bool DrawMetallicTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorMetallicTexturePresets, _countof(kDebugEditorMetallicTexturePresets));
	}

	bool DrawAoTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorAoTexturePresets, _countof(kDebugEditorAoTexturePresets));
	}

	bool DrawEmissiveTextureCombo(const char* label, std::string& texturePath) {
		return DrawTextureSlotCombo(label, texturePath, kDebugEditorEmissiveTexturePresets, _countof(kDebugEditorEmissiveTexturePresets));
	}

	bool DrawTextureSetPresetCombo(
		const char* label,
		DirectX::XMFLOAT4& color,
		float& roughness,
		float& metallic,
		std::string& baseColor,
		std::string& normal,
		std::string& roughnessTexture,
		std::string& metallicTexture,
		std::string& ao,
		std::string& emissive) {
		bool changed = false;
		if (ImGui::BeginCombo(label, "Apply material texture set")) {
			for (const DebugEditorTextureSetPresetDesc& preset : kDebugEditorTextureSetPresets) {
				if (ImGui::Selectable(preset.name, false)) {
					color = preset.tint;
					roughness = preset.roughnessScalar;
					metallic = preset.metallicScalar;
					baseColor = NormalizeUiTexturePath(preset.baseColor ? preset.baseColor : "");
					normal = NormalizeUiTexturePath(preset.normal ? preset.normal : "");
					roughnessTexture = NormalizeUiTexturePath(preset.roughness ? preset.roughness : "");
					metallicTexture = NormalizeUiTexturePath(preset.metallic ? preset.metallic : "");
					ao = NormalizeUiTexturePath(preset.ao ? preset.ao : "");
					emissive = NormalizeUiTexturePath(preset.emissive ? preset.emissive : "");
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawPbrTextureSetEditor(
		const char* id,
		DirectX::XMFLOAT4& color,
		float& roughness,
		float& metallic,
		std::string& baseColor,
		std::string& normal,
		std::string& roughnessTexture,
		std::string& metallicTexture,
		std::string& ao,
		std::string& emissive) {
		ImGui::PushID(id);
		bool changed = false;
		changed |= DrawTextureSetPresetCombo("PBR Texture Set", color, roughness, metallic,
			baseColor, normal, roughnessTexture, metallicTexture, ao, emissive);
		changed |= DrawBaseColorTextureCombo("Base Color", baseColor);
		changed |= DrawNormalTextureCombo("Normal", normal);
		changed |= DrawRoughnessTextureCombo("Roughness", roughnessTexture);
		changed |= DrawMetallicTextureCombo("Metallic", metallicTexture);
		changed |= DrawAoTextureCombo("AO", ao);
		changed |= DrawEmissiveTextureCombo("Emissive", emissive);
		ImGui::TextDisabled("Empty slots use engine defaults. OBJ map_Kd remains available unless Base Color is overridden.");
		ImGui::PopID();
		return changed;
	}

	float ClampUiTextureTiling(float tiling) {
		if (!std::isfinite(tiling)) {
			return 1.0f;
		}
		return (std::max)(0.05f, (std::min)(64.0f, tiling));
	}

	void ApplyRenderMaterialPreset(const DebugEditorRenderMaterialPresetDesc& preset, DirectX::XMFLOAT4& color, float& roughness, float& metallic, bool applyColor) {
		if (applyColor) {
			color = preset.color;
		}
		roughness = preset.roughness;
		metallic = preset.metallic;
	}

	bool DrawRenderMaterialPresetCombo(const char* label, DirectX::XMFLOAT4& color, float& roughness, float& metallic, bool applyColor = true) {
		const char* preview = "Custom";
		for (const DebugEditorRenderMaterialPresetDesc& preset : kDebugEditorRenderMaterialPresets) {
			if (std::fabs(roughness - preset.roughness) < 0.015f &&
				std::fabs(metallic - preset.metallic) < 0.015f) {
				preview = preset.name;
				break;
			}
		}
		bool changed = false;
		if (ImGui::BeginCombo(label, preview)) {
			for (const DebugEditorRenderMaterialPresetDesc& preset : kDebugEditorRenderMaterialPresets) {
				const bool selected = std::strcmp(preview, preset.name) == 0;
				if (ImGui::Selectable(preset.name, selected)) {
					ApplyRenderMaterialPreset(preset, color, roughness, metallic, applyColor);
					changed = true;
				}
				if (ImGui::IsItemHovered() && preset.description && preset.description[0] != '\0') {
					ImGui::SetTooltip("%s", preset.description);
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	DebugEditorPrefabCategory InferPrefabCategory(const std::string& prefabId, DebugEditorActorType actorType) {
		if (prefabId.find("model.") == 0 || actorType == DebugEditorActorType::ModelProp) {
			return DebugEditorPrefabCategory::Model;
		}
		if (prefabId.find("physics.") == 0 || actorType == DebugEditorActorType::DynamicProp) {
			return DebugEditorPrefabCategory::Physics;
		}
		if (prefabId.find("gameplay.") == 0 ||
			prefabId.find("route.") == 0 ||
			actorType == DebugEditorActorType::PlayerStart ||
			actorType == DebugEditorActorType::Door ||
			actorType == DebugEditorActorType::Portal ||
			actorType == DebugEditorActorType::Trigger ||
			actorType == DebugEditorActorType::Switch ||
			actorType == DebugEditorActorType::MovingPlatform ||
			actorType == DebugEditorActorType::Checkpoint ||
			actorType == DebugEditorActorType::EncounterVolume ||
			actorType == DebugEditorActorType::ObjectiveTrigger ||
			actorType == DebugEditorActorType::LevelExit ||
			actorType == DebugEditorActorType::EnemySpawn ||
			actorType == DebugEditorActorType::Camp ||
			actorType == DebugEditorActorType::RestPoint ||
			actorType == DebugEditorActorType::HuntTarget ||
			actorType == DebugEditorActorType::MonsterTerritory ||
			actorType == DebugEditorActorType::TrackMarker ||
			actorType == DebugEditorActorType::ResourceNode ||
			actorType == DebugEditorActorType::Landmark ||
			actorType == DebugEditorActorType::Shortcut ||
			actorType == DebugEditorActorType::ShortcutGate ||
			actorType == DebugEditorActorType::SealGate ||
			actorType == DebugEditorActorType::Relic ||
			actorType == DebugEditorActorType::Echo ||
			actorType == DebugEditorActorType::EliteGuard ||
			actorType == DebugEditorActorType::RouteExit) {
			return DebugEditorPrefabCategory::Gameplay;
		}
		if (actorType == DebugEditorActorType::GltfGirl) {
			return DebugEditorPrefabCategory::Character;
		}
		if (actorType == DebugEditorActorType::GltfMordred) {
			return DebugEditorPrefabCategory::Display;
		}
		return DebugEditorPrefabCategory::Primitive;
	}

	void NormalizeEditorPhysicsAuthoring(PhysicsColliderRole& role, bool& trigger, bool& dynamicBody);

	std::string DisplayNameFromPrefabId(const std::string& prefabId) {
		std::string name = prefabId;
		const size_t dot = name.find_last_of('.');
		if (dot != std::string::npos && dot + 1 < name.size()) {
			name = name.substr(dot + 1);
		}
		bool capitalizeNext = true;
		for (char& ch : name) {
			if (ch == '_' || ch == '-') {
				ch = ' ';
				capitalizeNext = true;
				continue;
			}
			if (capitalizeNext) {
				ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
				capitalizeNext = false;
			}
		}
		return name;
	}

	std::string FileStemFromPath(const std::string& path) {
		size_t begin = path.find_last_of("\\/");
		begin = begin == std::string::npos ? 0 : begin + 1;
		size_t end = path.find_last_of('.');
		if (end == std::string::npos || end <= begin) {
			end = path.size();
		}
		return path.substr(begin, end - begin);
	}

	bool StringStartsWithNoCase(const std::string& text, const char* prefix) {
		if (!prefix) {
			return true;
		}
		const size_t prefixLength = std::strlen(prefix);
		if (text.size() < prefixLength) {
			return false;
		}
		for (size_t i = 0; i < prefixLength; ++i) {
			const char lhs = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
			const char rhs = static_cast<char>(std::tolower(static_cast<unsigned char>(prefix[i])));
			if (lhs != rhs) {
				return false;
			}
		}
		return true;
	}

	bool StringContainsNoCase(const std::string& text, const char* token) {
		if (!token || token[0] == '\0') {
			return true;
		}
		std::string loweredText = text;
		std::string loweredToken = token;
		for (char& ch : loweredText) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		for (char& ch : loweredToken) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return loweredText.find(loweredToken) != std::string::npos;
	}

	std::string SanitizePrefabToken(std::string value) {
		if (value.empty()) {
			value = "model";
		}
		for (char& ch : value) {
			const unsigned char uch = static_cast<unsigned char>(ch);
			if (std::isalnum(uch)) {
				ch = static_cast<char>(std::tolower(uch));
			}
			else {
				ch = '_';
			}
		}
		return value;
	}

	bool HasModelFileExtension(const char* fileName) {
		if (!fileName) {
			return false;
		}
		const std::string name = fileName;
		const size_t dot = name.find_last_of('.');
		if (dot == std::string::npos) {
			return false;
		}
		std::string extension = name.substr(dot);
		for (char& ch : extension) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return extension == ".glb" || extension == ".gltf" || extension == ".obj";
	}

	std::string LowerFileExtensionFromPath(const std::string& path) {
		const size_t dot = path.find_last_of('.');
		if (dot == std::string::npos) {
			return {};
		}
		std::string extension = path.substr(dot);
		for (char& ch : extension) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return extension;
	}

	DebugEditorModelAssetKind ModelAssetKindFromPath(const std::string& path) {
		const std::string extension = LowerFileExtensionFromPath(path);
		if (extension == ".obj") {
			return DebugEditorModelAssetKind::Obj;
		}
		if (extension == ".glb" || extension == ".gltf") {
			return DebugEditorModelAssetKind::Gltf;
		}
		return DebugEditorModelAssetKind::Unknown;
	}

	const char* DebugEditorModelAssetKindName(DebugEditorModelAssetKind kind) {
		switch (kind) {
		case DebugEditorModelAssetKind::Gltf: return "glTF";
		case DebugEditorModelAssetKind::Obj: return "OBJ";
		case DebugEditorModelAssetKind::Unknown:
		default:
			return "Model";
		}
	}

	const char* PrimitiveLightingModelUiName(PrimitiveLightingModel value) {
		switch (value) {
		case PrimitiveLightingModel::Unlit: return "Unlit";
		case PrimitiveLightingModel::LegacyLit: return "LegacyLit";
		case PrimitiveLightingModel::PbrIbl: return "PBR+IBL";
		default: return "Unknown";
		}
	}

	const char* PrimitiveShaderVariantUiName(PrimitiveShaderVariant value) {
		switch (value) {
		case PrimitiveShaderVariant::Default: return "Default";
		case PrimitiveShaderVariant::PbrIbl: return "PBR+IBL";
		case PrimitiveShaderVariant::Unlit: return "Unlit";
		default: return "Unknown";
		}
	}

	void DrawSmallColorSwatch(const DirectX::XMFLOAT4& color, const char* label) {
		const ImVec4 swatch(color.x, color.y, color.z, color.w);
		ImGui::ColorButton(label, swatch, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(18.0f, 18.0f));
	}

	void DrawModelAssetRuntimeSummary(const DebugEditorModelAssetInfo* info, const std::string& fallbackPath) {
		if (!info) {
			ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.24f, 1.0f), "Runtime asset: not loaded or not referenced yet");
			ImGui::TextWrapped("Path: %s", fallbackPath.empty() ? "<unknown>" : fallbackPath.c_str());
			ImGui::TextDisabled("If this should be visible, check modelPath, OBJ syntax, material file paths, and DX12_PRIMITIVE_RENDERER.");
			return;
		}
		ImGui::Text("Runtime asset: %s | %s",
			info->runtimeLoaded ? "loaded" : "missing",
			DebugEditorModelAssetKindName(info->kind));
		ImGui::Text("Instances %zu | vertices %zu | indices %zu",
			info->instanceCount,
			info->vertexCount,
			info->indexCount);
		if (info->kind == DebugEditorModelAssetKind::Obj) {
			ImGui::Text("Optimized collision parts: %zu", info->collisionPartCount);
		}
		ImGui::TextWrapped("Path: %s", info->modelPath.empty() ? fallbackPath.c_str() : info->modelPath.c_str());
		if (info->kind == DebugEditorModelAssetKind::Obj) {
			ImGui::Text("OBJ material:");
			ImGui::SameLine();
			DrawSmallColorSwatch(info->baseColor, "##ObjKdSwatch");
			ImGui::SameLine();
			ImGui::TextDisabled("Kd %s | map_Kd %s",
				info->materialColor ? "yes" : "no",
				info->diffuseTexture ? "yes" : "no");
			ImGui::TextDisabled("PBR maps: N %s | R %s | M %s | AO %s | E %s",
				info->normalTexture ? "yes" : "no",
				info->roughnessTexture ? "yes" : "no",
				info->metallicTexture ? "yes" : "no",
				info->aoTexture ? "yes" : "no",
				info->emissiveTexture ? "yes" : "no");
			if (info->diffuseTexture) {
				ImGui::TextWrapped("Base-color texture: %s", info->diffuseTexturePath.empty() ? "<unknown>" : info->diffuseTexturePath.c_str());
			}
			else {
				ImGui::TextDisabled("No map_Kd texture. Renderer uses white base texture multiplied by Tint Color / Kd.");
			}
		}
		else if (info->kind == DebugEditorModelAssetKind::Gltf) {
			ImGui::TextDisabled("glTF/glb keeps source material and renderer path. Per-instance color override is intentionally disabled for now.");
		}
	}

	const DebugEditorModelAssetInfo* FindRuntimeModelAssetInfo(const DebugUiFrameData& data, const std::string& modelPath) {
		for (const DebugEditorModelAssetInfo& info : data.editorModelAssets) {
			if (_stricmp(info.modelPath.c_str(), modelPath.c_str()) == 0) {
				return &info;
			}
		}
		return nullptr;
	}

	bool LoadEditorPrefabFile(const std::string& path, DebugEditorActorTemplateDesc& outDesc) {
		std::ifstream in(path);
		if (!in.is_open()) {
			return false;
		}
		DebugEditorActorTemplateDesc desc = {};
		desc.fromFile = true;
		std::string token;
		while (in >> token) {
			if (token == "DX12_PREFAB") {
				int version = 1;
				in >> version;
			}
			else if (token == "prefabId") {
				in >> desc.prefabId;
			}
			else if (token == "displayName") {
				in >> desc.displayName;
			}
			else if (token == "description") {
				std::getline(in, desc.description);
				if (!desc.description.empty() && desc.description[0] == ' ') {
					desc.description.erase(desc.description.begin());
				}
			}
			else if (token == "actorType") {
				int value = 0;
				in >> value;
				desc.actorType = ClampDebugEditorActorTypeForUi(value);
			}
			else if (token == "kind") {
				int value = 0;
				in >> value;
				desc.kind = ClampPrimitiveMeshKindForUi(value);
			}
			else if (token == "scale") {
				in >> desc.scale.x >> desc.scale.y >> desc.scale.z;
			}
			else if (token == "color") {
				in >> desc.color.x >> desc.color.y >> desc.color.z >> desc.color.w;
			}
			else if (token == "roughness") {
				in >> desc.roughness;
			}
			else if (token == "metallic") {
				in >> desc.metallic;
			}
			else if (token == "baseColorTexturePath") {
				in >> desc.baseColorTexturePath;
				desc.baseColorTexturePath = NormalizeUiTexturePath(desc.baseColorTexturePath);
			}
			else if (token == "normalTexturePath") {
				in >> desc.normalTexturePath;
				desc.normalTexturePath = NormalizeUiTexturePath(desc.normalTexturePath);
			}
			else if (token == "roughnessTexturePath") {
				in >> desc.roughnessTexturePath;
				desc.roughnessTexturePath = NormalizeUiTexturePath(desc.roughnessTexturePath);
			}
			else if (token == "metallicTexturePath") {
				in >> desc.metallicTexturePath;
				desc.metallicTexturePath = NormalizeUiTexturePath(desc.metallicTexturePath);
			}
			else if (token == "aoTexturePath") {
				in >> desc.aoTexturePath;
				desc.aoTexturePath = NormalizeUiTexturePath(desc.aoTexturePath);
			}
			else if (token == "emissiveTexturePath") {
				in >> desc.emissiveTexturePath;
				desc.emissiveTexturePath = NormalizeUiTexturePath(desc.emissiveTexturePath);
			}
			else if (token == "textureTiling") {
				in >> desc.textureTiling;
				desc.textureTiling = ClampUiTextureTiling(desc.textureTiling);
			}
			else if (token == "collider") {
				int value = 1;
				in >> value;
				desc.addCollider = value != 0;
			}
			else if (token == "colliderShape") {
				int value = static_cast<int>(EcsColliderShape::None);
				in >> value;
				desc.colliderShape = ClampEcsColliderShapeForUi(value);
			}
			else if (token == "role") {
				int value = static_cast<int>(PhysicsColliderRole::Wall);
				in >> value;
				desc.role = ClampPhysicsColliderRoleForUi(value);
			}
			else if (token == "material") {
				int value = static_cast<int>(PhysicsMaterialId::Default);
				in >> value;
				desc.materialId = ClampPhysicsMaterialIdForUi(value);
			}
			else if (token == "trigger") {
				int value = 0;
				in >> value;
				desc.trigger = value != 0;
			}
			else if (token == "dynamic") {
				int value = 0;
				in >> value;
				desc.dynamicBody = value != 0;
			}
			else if (token == "modelPath") {
				in >> desc.modelPath;
			}
			else if (token == "openOffset") {
				in >> desc.openOffset.x >> desc.openOffset.y >> desc.openOffset.z;
			}
			else if (token == "destination") {
				in >> desc.destinationOffset.x >> desc.destinationOffset.y >> desc.destinationOffset.z;
			}
			else if (token == "pingPongAxis") {
				in >> desc.pingPongAxis.x >> desc.pingPongAxis.y >> desc.pingPongAxis.z;
			}
			else if (token == "pingPong") {
				in >> desc.pingPongAmplitude >> desc.pingPongSpeed;
			}
			else if (token == "end") {
				break;
			}
		}
		if (desc.prefabId.empty()) {
			return false;
		}
		if (desc.displayName.empty()) {
			desc.displayName = DisplayNameFromPrefabId(desc.prefabId);
		}
		if (desc.description.empty()) {
			desc.description = "Loaded from Res/Prefabs.";
		}
		desc.category = InferPrefabCategory(desc.prefabId, desc.actorType);
		NormalizeEditorPhysicsAuthoring(desc.role, desc.trigger, desc.dynamicBody);
		outDesc = desc;
		return true;
	}

	void LoadEditorPrefabFileTemplates(bool forceReload = false) {
		if (gEditorPrefabFileTemplatesLoaded && !forceReload) {
			return;
		}
		gEditorPrefabFileTemplatesLoaded = true;
		gEditorPrefabFileTemplates.clear();
		WIN32_FIND_DATAA findData = {};
		HANDLE findHandle = FindFirstFileA("Res\\Prefabs\\*.dxprefab", &findData);
		if (findHandle == INVALID_HANDLE_VALUE) {
			return;
		}
		do {
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				continue;
			}
			const std::string path = std::string("Res\\Prefabs\\") + findData.cFileName;
			DebugEditorActorTemplateDesc desc = {};
			if (LoadEditorPrefabFile(path, desc)) {
				auto existing = std::find_if(gEditorPrefabFileTemplates.begin(), gEditorPrefabFileTemplates.end(),
					[&](const DebugEditorActorTemplateDesc& candidate) { return candidate.prefabId == desc.prefabId; });
				if (existing != gEditorPrefabFileTemplates.end()) {
					*existing = desc;
				}
				else {
					gEditorPrefabFileTemplates.push_back(desc);
				}
			}
		} while (FindNextFileA(findHandle, &findData));
		FindClose(findHandle);
		std::sort(gEditorPrefabFileTemplates.begin(), gEditorPrefabFileTemplates.end(),
			[](const DebugEditorActorTemplateDesc& a, const DebugEditorActorTemplateDesc& b) {
				if (a.category != b.category) {
					return static_cast<int>(a.category) < static_cast<int>(b.category);
				}
				return a.prefabId < b.prefabId;
			});
	}

	void AddEditorModelFileTemplate(const std::string& path) {
		std::string normalizedPath = path;
		std::replace(normalizedPath.begin(), normalizedPath.end(), '\\', '/');
		const std::string stem = FileStemFromPath(normalizedPath);
		const bool isObj = HasModelFileExtension(path.c_str()) &&
			path.size() >= 4 &&
			_stricmp(path.c_str() + path.size() - 4, ".obj") == 0;
		std::string prefabToken = normalizedPath;
		const std::string modelRoot = "Res/Model/";
		if (prefabToken.size() >= modelRoot.size() &&
			_strnicmp(prefabToken.c_str(), modelRoot.c_str(), modelRoot.size()) == 0) {
			prefabToken = prefabToken.substr(modelRoot.size());
		}
		DebugEditorActorTemplateDesc desc = {};
		desc.prefabId = "model." + SanitizePrefabToken(prefabToken);
		desc.modelPath = normalizedPath;
		desc.displayName = stem.empty() ? "Model" : stem;
		desc.description = isObj
			? "OBJ static model from Res/Model. Instances share one uploaded mesh asset."
			: "glTF model file from Res/Model/Gltf. Instances share one loaded mesh/material asset.";
		desc.category = DebugEditorPrefabCategory::Model;
		desc.actorType = DebugEditorActorType::ModelProp;
		desc.kind = PrimitiveMeshKind::Capsule;
		desc.scale = { 1.0f, 1.0f, 1.0f };
		desc.color = { 1.0f, 1.0f, 1.0f, 1.0f };
		desc.role = PhysicsColliderRole::Wall;
		desc.materialId = PhysicsMaterialId::StaticWorld;
		desc.addCollider = false;
		desc.dynamicBody = false;
		desc.trigger = false;
		desc.fromFile = true;
		desc.colliderShape = EcsColliderShape::Box;
		auto existing = std::find_if(gEditorModelFileTemplates.begin(), gEditorModelFileTemplates.end(),
			[&](const DebugEditorActorTemplateDesc& candidate) {
				return candidate.prefabId == desc.prefabId || candidate.modelPath == desc.modelPath;
			});
		if (existing != gEditorModelFileTemplates.end()) {
			*existing = desc;
		}
		else {
			gEditorModelFileTemplates.push_back(desc);
		}
	}

	void ScanEditorModelFilePattern(const char* pattern) {
		WIN32_FIND_DATAA findData = {};
		HANDLE findHandle = FindFirstFileA(pattern, &findData);
		if (findHandle == INVALID_HANDLE_VALUE) {
			return;
		}
		do {
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
				!HasModelFileExtension(findData.cFileName)) {
				continue;
			}
			AddEditorModelFileTemplate(std::string("Res/Model/Gltf/") + findData.cFileName);
		} while (FindNextFileA(findHandle, &findData));
		FindClose(findHandle);
	}

	bool IsLikelyExternalAnimationModelFile(const std::string& path) {
		const std::string stem = FileStemFromPath(path);
		return StringStartsWithNoCase(stem, "AS_") ||
			StringStartsWithNoCase(stem, "A_") ||
			StringStartsWithNoCase(stem, "Anim_") ||
			StringStartsWithNoCase(stem, "Animation_") ||
			StringContainsNoCase(stem, "_Anim") ||
			StringContainsNoCase(stem, "Animation");
	}

	void ScanEditorGltfModelDirectoryRecursive(const std::string& directory, int depth = 0) {
		if (depth > 10) {
			return;
		}
		std::string pattern = directory;
		if (!pattern.empty() && pattern.back() != '\\' && pattern.back() != '/') {
			pattern += "\\";
		}
		pattern += "*";
		WIN32_FIND_DATAA findData = {};
		HANDLE findHandle = FindFirstFileA(pattern.c_str(), &findData);
		if (findHandle == INVALID_HANDLE_VALUE) {
			return;
		}
		do {
			const char* name = findData.cFileName;
			if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
				continue;
			}
			std::string path = directory;
			if (!path.empty() && path.back() != '\\' && path.back() != '/') {
				path += "\\";
			}
			path += name;
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				ScanEditorGltfModelDirectoryRecursive(path, depth + 1);
				continue;
			}
			const size_t length = path.size();
			const bool glb = length >= 4 && _stricmp(path.c_str() + length - 4, ".glb") == 0;
			const bool gltf = length >= 5 && _stricmp(path.c_str() + length - 5, ".gltf") == 0;
			if ((glb || gltf) && !IsLikelyExternalAnimationModelFile(path)) {
				AddEditorModelFileTemplate(path);
			}
		} while (FindNextFileA(findHandle, &findData));
		FindClose(findHandle);
	}

	void ScanEditorObjModelDirectoryRecursive(const std::string& directory, int depth = 0) {
		if (depth > 10) {
			return;
		}
		std::string pattern = directory;
		if (!pattern.empty() && pattern.back() != '\\' && pattern.back() != '/') {
			pattern += "\\";
		}
		pattern += "*";
		WIN32_FIND_DATAA findData = {};
		HANDLE findHandle = FindFirstFileA(pattern.c_str(), &findData);
		if (findHandle == INVALID_HANDLE_VALUE) {
			return;
		}
		do {
			const char* name = findData.cFileName;
			if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
				continue;
			}
			std::string path = directory;
			if (!path.empty() && path.back() != '\\' && path.back() != '/') {
				path += "\\";
			}
			path += name;
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				ScanEditorObjModelDirectoryRecursive(path, depth + 1);
				continue;
			}
			const size_t length = path.size();
			if (length >= 4 && _stricmp(path.c_str() + length - 4, ".obj") == 0) {
				AddEditorModelFileTemplate(path);
			}
		} while (FindNextFileA(findHandle, &findData));
		FindClose(findHandle);
	}

	void LoadEditorModelFileTemplates(bool forceReload = false) {
		if (gEditorModelFileTemplatesLoaded && !forceReload) {
			return;
		}
		gEditorModelFileTemplatesLoaded = true;
		gEditorModelFileTemplates.clear();
		ScanEditorModelFilePattern("Res\\Model\\Gltf\\*.glb");
		ScanEditorModelFilePattern("Res\\Model\\Gltf\\*.gltf");
		ScanEditorGltfModelDirectoryRecursive("Res\\Model\\Gltf");
		ScanEditorObjModelDirectoryRecursive("Res\\Model");
		std::sort(gEditorModelFileTemplates.begin(), gEditorModelFileTemplates.end(),
			[](const DebugEditorActorTemplateDesc& a, const DebugEditorActorTemplateDesc& b) {
				return a.prefabId < b.prefabId;
			});
	}

	bool IsPrefabIdLoadedFromFile(const std::string& prefabId) {
		LoadEditorPrefabFileTemplates();
		LoadEditorModelFileTemplates();
		if (std::any_of(gEditorModelFileTemplates.begin(), gEditorModelFileTemplates.end(),
			[&](const DebugEditorActorTemplateDesc& desc) { return desc.prefabId == prefabId; })) {
			return true;
		}
		return std::any_of(gEditorPrefabFileTemplates.begin(), gEditorPrefabFileTemplates.end(),
			[&](const DebugEditorActorTemplateDesc& desc) { return desc.prefabId == prefabId; });
	}

	const DebugEditorActorTemplateDesc* FindEditorActorTemplateById(const std::string& prefabId) {
		LoadEditorPrefabFileTemplates();
		LoadEditorModelFileTemplates();
		for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
			if (prefabId == desc.prefabId) {
				return &desc;
			}
		}
		for (const DebugEditorActorTemplateDesc& desc : gEditorPrefabFileTemplates) {
			if (prefabId == desc.prefabId) {
				return &desc;
			}
		}
		for (const DebugEditorActorTemplateDesc& desc : kDebugEditorActorTemplates) {
			if (prefabId == desc.prefabId) {
				return &desc;
			}
		}
		return nullptr;
	}

	const DebugEditorActorTemplateDesc* FindEditorActorTemplateFor(DebugEditorActorType actorType, PrimitiveMeshKind kind) {
		const DebugEditorActorTemplateDesc* fallback = nullptr;
		LoadEditorPrefabFileTemplates();
		LoadEditorModelFileTemplates();
		for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
			if (desc.actorType != actorType) {
				continue;
			}
			if (!fallback) {
				fallback = &desc;
			}
			if (desc.kind == kind) {
				return &desc;
			}
		}
		for (const DebugEditorActorTemplateDesc& desc : gEditorPrefabFileTemplates) {
			if (desc.actorType != actorType) {
				continue;
			}
			if (!fallback) {
				fallback = &desc;
			}
			if (desc.kind == kind) {
				return &desc;
			}
		}
		for (const DebugEditorActorTemplateDesc& desc : kDebugEditorActorTemplates) {
			if (desc.actorType != actorType) {
				continue;
			}
			if (!fallback) {
				fallback = &desc;
			}
			if (desc.kind == kind) {
				return &desc;
			}
		}
		return fallback;
	}

	void ApplyEditorActorTemplate(const DebugEditorActorTemplateDesc& desc) {
		gDebugUi.editorPrefabId = desc.prefabId;
		gDebugUi.editorModelPath = desc.modelPath;
		gDebugUi.editorActorType = desc.actorType;
		gDebugUi.editorKind = desc.kind;
		gDebugUi.editorScale = desc.scale;
		gDebugUi.editorColor = desc.color;
		gDebugUi.editorRoughness = (std::max)(0.0f, (std::min)(1.0f, desc.roughness));
		gDebugUi.editorMetallic = (std::max)(0.0f, (std::min)(1.0f, desc.metallic));
		gDebugUi.editorBaseColorTexturePath = NormalizeUiTexturePath(desc.baseColorTexturePath);
		gDebugUi.editorNormalTexturePath = NormalizeUiTexturePath(desc.normalTexturePath);
		gDebugUi.editorRoughnessTexturePath = NormalizeUiTexturePath(desc.roughnessTexturePath);
		gDebugUi.editorMetallicTexturePath = NormalizeUiTexturePath(desc.metallicTexturePath);
		gDebugUi.editorAoTexturePath = NormalizeUiTexturePath(desc.aoTexturePath);
		gDebugUi.editorEmissiveTexturePath = NormalizeUiTexturePath(desc.emissiveTexturePath);
		if (desc.actorType == DebugEditorActorType::ModelProp) {
			gDebugUi.editorColor = { 1.0f, 1.0f, 1.0f, 1.0f };
			gDebugUi.editorBaseColorTexturePath.clear();
			gDebugUi.editorNormalTexturePath.clear();
			gDebugUi.editorRoughnessTexturePath.clear();
			gDebugUi.editorMetallicTexturePath.clear();
			gDebugUi.editorAoTexturePath.clear();
			gDebugUi.editorEmissiveTexturePath.clear();
		}
		gDebugUi.editorTextureTiling = ClampUiTextureTiling(desc.textureTiling);
		gDebugUi.editorRole = desc.role;
		gDebugUi.editorMaterial = desc.materialId;
		gDebugUi.editorAddCollider = desc.addCollider;
		gDebugUi.editorColliderShape = desc.colliderShape == EcsColliderShape::None
			? DefaultColliderShapeForPrimitiveKind(desc.kind)
			: desc.colliderShape;
		gDebugUi.editorDynamicBody = desc.dynamicBody;
		gDebugUi.editorTrigger = desc.trigger;
		gDebugUi.editorOpenOffset = desc.openOffset;
		gDebugUi.editorDestination = {
			gDebugUi.editorPosition.x + desc.destinationOffset.x,
			gDebugUi.editorPosition.y + desc.destinationOffset.y,
			gDebugUi.editorPosition.z + desc.destinationOffset.z
		};
		gDebugUi.editorPingPongAxis = desc.pingPongAxis;
		gDebugUi.editorPingPongAmplitude = desc.pingPongAmplitude;
		gDebugUi.editorPingPongSpeed = desc.pingPongSpeed;
	}

	void ApplyEditorActorDefaults(DebugEditorActorType type) {
		if (const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateFor(type, PrimitiveMeshKind::Cube)) {
			ApplyEditorActorTemplate(*desc);
		}
	}

	void RequestPrimitiveSpawn(PrimitiveMeshKind kind) {
		gDebugUi.primitiveSpawnRequested = true;
		gDebugUi.primitiveSpawnKind = kind;
	}

	void DrawPrimitivePaletteButton(PrimitiveMeshKind kind) {
		const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateFor(DebugEditorActorType::Primitive, kind);
		const bool selected = desc && gDebugUi.editorPrefabId == desc->prefabId;
		if (ImGui::Selectable(PrimitiveMeshKindName(kind), selected) && desc) {
			ApplyEditorActorTemplate(*desc);
		}
	}

	void DrawActorPaletteButton(DebugEditorActorType type) {
		const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateFor(type, PrimitiveMeshKind::Cube);
		const bool selected = desc && gDebugUi.editorPrefabId == desc->prefabId;
		if (ImGui::Selectable(DebugEditorActorTypeName(type), selected) && desc) {
			ApplyEditorActorTemplate(*desc);
		}
	}

	void DrawEditorActorTemplateButton(const DebugEditorActorTemplateDesc& desc, const DebugUiFrameData* data = nullptr) {
		ImGui::PushID(desc.prefabId.c_str());
		const bool selected = gDebugUi.editorPrefabId == desc.prefabId;
		const bool isModel = desc.actorType == DebugEditorActorType::ModelProp && !desc.modelPath.empty();
		const DebugEditorModelAssetInfo* runtimeInfo = (isModel && data) ? FindRuntimeModelAssetInfo(*data, desc.modelPath) : nullptr;
		const DebugEditorModelAssetKind modelKind = isModel ? ModelAssetKindFromPath(desc.modelPath) : DebugEditorModelAssetKind::Unknown;
		std::string label;
		if (isModel) {
			label = std::string("[") + DebugEditorModelAssetKindName(modelKind) + "] " + desc.displayName;
			if (!runtimeInfo || !runtimeInfo->runtimeLoaded) {
				label += " !";
			}
			label += "##" + desc.prefabId;
		}
		else {
			label = desc.fromFile ? (desc.displayName + " *") : desc.displayName;
		}
		if (ImGui::Selectable(label.c_str(), selected)) {
			ApplyEditorActorTemplate(desc);
		}
		if (ImGui::IsItemHovered() && (!desc.description.empty() || isModel)) {
			if (isModel) {
				const char* loadState = runtimeInfo && runtimeInfo->runtimeLoaded ? "runtime loaded" : "not loaded by runtime";
				ImGui::SetTooltip("%s\n%s\nPath: %s\nStatus: %s\nVertices: %zu  Indices: %zu  Instances: %zu%s",
					desc.prefabId.c_str(),
					desc.description.c_str(),
					desc.modelPath.c_str(),
					loadState,
					runtimeInfo ? runtimeInfo->vertexCount : 0,
					runtimeInfo ? runtimeInfo->indexCount : 0,
					runtimeInfo ? runtimeInfo->instanceCount : 0,
					runtimeInfo && runtimeInfo->diffuseTexture ? "\nOBJ material: map_Kd texture detected" :
					(runtimeInfo && runtimeInfo->materialColor ? "\nOBJ material: Kd base color detected" : ""));
			}
			else {
				ImGui::SetTooltip("%s\n%s%s",
					desc.prefabId.c_str(),
					desc.description.c_str(),
					desc.fromFile ? (desc.actorType == DebugEditorActorType::ModelProp ? "\nSource: Res/Model" : "\nSource: Res/Prefabs/*.dxprefab") : "");
			}
		}
		ImGui::PopID();
	}

	bool TextContainsCaseInsensitive(const std::string& haystack, const char* rawNeedle) {
		if (!rawNeedle || rawNeedle[0] == '\0') {
			return true;
		}
		std::string lowerHaystack = haystack;
		std::string lowerNeedle = rawNeedle;
		for (char& ch : lowerHaystack) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		for (char& ch : lowerNeedle) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return lowerHaystack.find(lowerNeedle) != std::string::npos;
	}

	bool EditorModelTemplateMatchesFilter(const DebugEditorActorTemplateDesc& desc) {
		if (gDebugUi.editorModelSearch[0] == '\0') {
			return true;
		}
		return TextContainsCaseInsensitive(desc.displayName, gDebugUi.editorModelSearch) ||
			TextContainsCaseInsensitive(desc.modelPath, gDebugUi.editorModelSearch) ||
			TextContainsCaseInsensitive(desc.prefabId, gDebugUi.editorModelSearch);
	}

	std::string EditorModelFolderLabel(const std::string& path) {
		const std::string root = "Res/Model/";
		std::string value = path;
		std::replace(value.begin(), value.end(), '\\', '/');
		if (value.size() >= root.size() && _strnicmp(value.c_str(), root.c_str(), root.size()) == 0) {
			value = value.substr(root.size());
		}
		const size_t slash = value.find_last_of('/');
		if (slash == std::string::npos) {
			return "<root>";
		}
		return value.substr(0, slash);
	}

	void DrawEditorActorTemplateCategory(DebugEditorPrefabCategory category, const DebugUiFrameData* data = nullptr) {
		ImGui::TextDisabled("%s", DebugEditorPrefabCategoryName(category));
		LoadEditorPrefabFileTemplates();
		LoadEditorModelFileTemplates();
		if (category == DebugEditorPrefabCategory::Model) {
			if (gEditorModelFileTemplates.empty()) {
				ImGui::TextWrapped("No model files found. glTF/glb are scanned from Res/Model/Gltf; OBJ is scanned recursively from Res/Model.");
			}
			size_t loadedCount = 0;
			size_t objCount = 0;
			size_t gltfCount = 0;
			size_t vertexCount = 0;
			size_t indexCount = 0;
			if (data) {
				for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
					const DebugEditorModelAssetKind kind = ModelAssetKindFromPath(desc.modelPath);
					if (kind == DebugEditorModelAssetKind::Obj) ++objCount;
					if (kind == DebugEditorModelAssetKind::Gltf) ++gltfCount;
					if (const DebugEditorModelAssetInfo* info = FindRuntimeModelAssetInfo(*data, desc.modelPath)) {
						if (info->runtimeLoaded) {
							++loadedCount;
						}
						vertexCount += info->vertexCount;
						indexCount += info->indexCount;
					}
				}
				ImGui::TextDisabled("runtime loaded %zu/%zu | glTF %zu | OBJ %zu | OBJ vertices %zu | indices %zu",
					loadedCount,
					gEditorModelFileTemplates.size(),
					gltfCount,
					objCount,
					vertexCount,
					indexCount);
			}
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##EditorModelSearch", "Search model name/path...", gDebugUi.editorModelSearch, sizeof(gDebugUi.editorModelSearch));
			static bool sGroupModelsByFolder = true;
			ImGui::Checkbox("Group by folder", &sGroupModelsByFolder);
			ImGui::Separator();
			std::string currentFolder;
			for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
				if (!EditorModelTemplateMatchesFilter(desc)) {
					continue;
				}
				if (sGroupModelsByFolder) {
					const std::string folder = EditorModelFolderLabel(desc.modelPath);
					if (folder != currentFolder) {
						currentFolder = folder;
						ImGui::Separator();
						ImGui::TextDisabled("%s", currentFolder.c_str());
					}
				}
				DrawEditorActorTemplateButton(desc, data);
			}
			return;
		}
		for (const DebugEditorActorTemplateDesc& desc : gEditorPrefabFileTemplates) {
			if (desc.category == category) {
				DrawEditorActorTemplateButton(desc, data);
			}
		}
		for (const DebugEditorActorTemplateDesc& desc : kDebugEditorActorTemplates) {
			if (desc.category == category && !IsPrefabIdLoadedFromFile(desc.prefabId)) {
				DrawEditorActorTemplateButton(desc, data);
			}
		}
	}

	bool DrawPhysicsMaterialComboValue(const char* label, PhysicsMaterialId* materialId) {
		if (!materialId) {
			return false;
		}
		bool changed = false;
		int selected = static_cast<int>(*materialId);
		const char* currentName = PhysicsMaterialName(*materialId);
		if (ImGui::BeginCombo(label, currentName ? currentName : "Unknown")) {
			for (int i = 0; i < static_cast<int>(PhysicsMaterialId::Count); ++i) {
				const PhysicsMaterialId material = static_cast<PhysicsMaterialId>(i);
				const bool isSelected = selected == i;
				if (ImGui::Selectable(PhysicsMaterialName(material), isSelected)) {
					*materialId = material;
					selected = i;
					changed = true;
				}
				if (isSelected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	void DrawPhysicsMaterialCombo() {
		DrawPhysicsMaterialComboValue("Material preset", &gDebugUi.editorMaterial);
	}

	bool DrawColliderShapeComboValue(const char* label, EcsColliderShape* shape) {
		if (!shape) {
			return false;
		}
		bool changed = false;
		const EcsColliderShape options[] = {
			EcsColliderShape::Box,
			EcsColliderShape::Sphere,
			EcsColliderShape::Capsule
		};
		if (ImGui::BeginCombo(label, EcsColliderShapeName(*shape))) {
			for (EcsColliderShape option : options) {
				const bool selected = *shape == option;
				if (ImGui::Selectable(EcsColliderShapeName(option), selected)) {
					*shape = option;
					changed = true;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	bool DrawPhysicsRoleComboValue(const char* label, PhysicsColliderRole* roleValue) {
		if (!roleValue) {
			return false;
		}
		bool changed = false;
		int selected = static_cast<int>(*roleValue);
		if (ImGui::BeginCombo(label, PhysicsColliderRoleName(*roleValue))) {
			const PhysicsColliderRole roles[] = {
				PhysicsColliderRole::Ground,
				PhysicsColliderRole::Wall,
				PhysicsColliderRole::Trigger,
				PhysicsColliderRole::Kinematic,
				PhysicsColliderRole::DynamicPlaceholder
			};
			for (PhysicsColliderRole role : roles) {
				const int roleIndex = static_cast<int>(role);
				const bool isSelected = selected == roleIndex;
				if (ImGui::Selectable(PhysicsColliderRoleName(role), isSelected)) {
					*roleValue = role;
					selected = roleIndex;
					changed = true;
				}
				if (isSelected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}

	void DrawPhysicsRoleCombo() {
		if (DrawPhysicsRoleComboValue("Physics role", &gDebugUi.editorRole)) {
			gDebugUi.editorTrigger = gDebugUi.editorRole == PhysicsColliderRole::Trigger;
			gDebugUi.editorDynamicBody = gDebugUi.editorRole == PhysicsColliderRole::DynamicPlaceholder;
		}
	}

	void NormalizeEditorPhysicsAuthoring(PhysicsColliderRole& role, bool& trigger, bool& dynamicBody) {
		if (trigger) {
			role = PhysicsColliderRole::Trigger;
			dynamicBody = false;
			return;
		}
		if (dynamicBody) {
			role = PhysicsColliderRole::DynamicPlaceholder;
			return;
		}
		if (role == PhysicsColliderRole::Trigger ||
			role == PhysicsColliderRole::DynamicPlaceholder) {
			role = PhysicsColliderRole::Wall;
		}
	}

	void QueueEditorPrimitiveCreate() {
		gDebugUi.editorScale.x = (std::max)(0.01f, std::fabs(gDebugUi.editorScale.x));
		gDebugUi.editorScale.y = (std::max)(0.01f, std::fabs(gDebugUi.editorScale.y));
		gDebugUi.editorScale.z = (std::max)(0.01f, std::fabs(gDebugUi.editorScale.z));
		gDebugUi.editorRoughness = (std::max)(0.02f, (std::min)(1.0f, gDebugUi.editorRoughness));
		gDebugUi.editorMetallic = (std::max)(0.0f, (std::min)(1.0f, gDebugUi.editorMetallic));
		gDebugUi.editorBaseColorTexturePath = NormalizeUiTexturePath(gDebugUi.editorBaseColorTexturePath);
		gDebugUi.editorNormalTexturePath = NormalizeUiTexturePath(gDebugUi.editorNormalTexturePath);
		gDebugUi.editorRoughnessTexturePath = NormalizeUiTexturePath(gDebugUi.editorRoughnessTexturePath);
		gDebugUi.editorMetallicTexturePath = NormalizeUiTexturePath(gDebugUi.editorMetallicTexturePath);
		gDebugUi.editorAoTexturePath = NormalizeUiTexturePath(gDebugUi.editorAoTexturePath);
		gDebugUi.editorEmissiveTexturePath = NormalizeUiTexturePath(gDebugUi.editorEmissiveTexturePath);
		gDebugUi.editorTextureTiling = ClampUiTextureTiling(gDebugUi.editorTextureTiling);
		NormalizeEditorPhysicsAuthoring(gDebugUi.editorRole, gDebugUi.editorTrigger, gDebugUi.editorDynamicBody);
		DebugEditorPrimitiveCreateRequest request = {};
		request.valid = true;
		request.prefabId = gDebugUi.editorPrefabId.empty()
			? DebugEditorPrefabIdFor(gDebugUi.editorActorType, gDebugUi.editorKind)
			: gDebugUi.editorPrefabId;
		request.modelPath = gDebugUi.editorModelPath;
		request.actorType = gDebugUi.editorActorType;
		request.kind = gDebugUi.editorKind;
		request.position = gDebugUi.editorPosition;
		request.scale = gDebugUi.editorScale;
		request.color = gDebugUi.editorColor;
		request.roughness = gDebugUi.editorRoughness;
		request.metallic = gDebugUi.editorMetallic;
		request.baseColorTexturePath = gDebugUi.editorBaseColorTexturePath;
		request.normalTexturePath = gDebugUi.editorNormalTexturePath;
		request.roughnessTexturePath = gDebugUi.editorRoughnessTexturePath;
		request.metallicTexturePath = gDebugUi.editorMetallicTexturePath;
		request.aoTexturePath = gDebugUi.editorAoTexturePath;
		request.emissiveTexturePath = gDebugUi.editorEmissiveTexturePath;
		if (request.actorType == DebugEditorActorType::ModelProp &&
			ModelAssetKindFromPath(request.modelPath) == DebugEditorModelAssetKind::Obj) {
			request.color = { 1.0f, 1.0f, 1.0f, 1.0f };
			request.baseColorTexturePath.clear();
			request.normalTexturePath.clear();
			request.roughnessTexturePath.clear();
			request.metallicTexturePath.clear();
			request.aoTexturePath.clear();
			request.emissiveTexturePath.clear();
		}
		request.textureTiling = gDebugUi.editorTextureTiling;
		request.lightingModel = PrimitiveLightingModel::PbrIbl;
		request.shaderVariant = PrimitiveShaderVariant::PbrIbl;
		request.role = gDebugUi.editorRole;
		request.materialId = gDebugUi.editorMaterial;
		request.openOffset = gDebugUi.editorOpenOffset;
		request.destination = gDebugUi.editorDestination;
		request.pingPongAxis = gDebugUi.editorPingPongAxis;
		request.pingPongAmplitude = gDebugUi.editorPingPongAmplitude;
		request.pingPongSpeed = gDebugUi.editorPingPongSpeed;
		request.lightColor = gDebugUi.editorLightColor;
		request.lightRadius = (std::max)(0.1f, gDebugUi.editorLightRadius);
		request.lightIntensity = (std::max)(0.0f, gDebugUi.editorLightIntensity);
		request.lightEnabled = gDebugUi.editorLightEnabled;
		request.lightCastShadows = gDebugUi.editorLightCastShadows;
		request.addCollider = gDebugUi.editorAddCollider;
		request.colliderShape = gDebugUi.editorColliderShape;
		request.dynamicBody = gDebugUi.editorDynamicBody;
		request.trigger = gDebugUi.editorTrigger;
		gDebugUi.editorCreateRequest = request;
		gDebugUi.editorCreateRequested = true;
	}

	const DebugEditorEntityInfo* FindEditorEntity(const DebugUiFrameData& data, uint32_t entityId) {
		if (entityId == 0) {
			return nullptr;
		}
		for (const DebugEditorEntityInfo& entity : data.editorEntities) {
			if (entity.entityId == entityId) {
				return &entity;
			}
		}
		return nullptr;
	}

	bool IsEditorEntityInSelection(uint32_t entityId) {
		return std::find(gDebugUi.editorSelectedEntityIds.begin(),
			gDebugUi.editorSelectedEntityIds.end(),
			entityId) != gDebugUi.editorSelectedEntityIds.end();
	}

	void SetEditorSelectionSingle(uint32_t entityId) {
		gDebugUi.editorSelectedEntityId = entityId;
		gDebugUi.editorSelectedEntityIds.clear();
		if (entityId != 0) {
			gDebugUi.editorSelectedEntityIds.push_back(entityId);
		}
	}

	void SetEditorSelectionList(const std::vector<uint32_t>& entityIds, uint32_t primaryEntityId) {
		gDebugUi.editorSelectedEntityIds.clear();
		for (uint32_t entityId : entityIds) {
			if (entityId == 0 || IsEditorEntityInSelection(entityId)) {
				continue;
			}
			gDebugUi.editorSelectedEntityIds.push_back(entityId);
		}
		if (primaryEntityId != 0 && IsEditorEntityInSelection(primaryEntityId)) {
			gDebugUi.editorSelectedEntityId = primaryEntityId;
		}
		else {
			gDebugUi.editorSelectedEntityId = gDebugUi.editorSelectedEntityIds.empty()
				? 0
				: gDebugUi.editorSelectedEntityIds.back();
		}
	}

	void ToggleEditorSelection(uint32_t entityId) {
		if (entityId == 0) {
			return;
		}
		auto found = std::find(gDebugUi.editorSelectedEntityIds.begin(),
			gDebugUi.editorSelectedEntityIds.end(),
			entityId);
		if (found != gDebugUi.editorSelectedEntityIds.end()) {
			gDebugUi.editorSelectedEntityIds.erase(found);
			if (gDebugUi.editorSelectedEntityId == entityId) {
				gDebugUi.editorSelectedEntityId = gDebugUi.editorSelectedEntityIds.empty()
					? 0
					: gDebugUi.editorSelectedEntityIds.back();
			}
			return;
		}
		gDebugUi.editorSelectedEntityIds.push_back(entityId);
		gDebugUi.editorSelectedEntityId = entityId;
	}

	void SyncEditorSelectionWithData(const DebugUiFrameData& data) {
		gDebugUi.editorSelectedEntityIds.erase(
			std::remove_if(gDebugUi.editorSelectedEntityIds.begin(),
				gDebugUi.editorSelectedEntityIds.end(),
				[&](uint32_t entityId) { return FindEditorEntity(data, entityId) == nullptr; }),
			gDebugUi.editorSelectedEntityIds.end());
		if (gDebugUi.editorSelectedEntityId != 0 && !FindEditorEntity(data, gDebugUi.editorSelectedEntityId)) {
			gDebugUi.editorSelectedEntityId = gDebugUi.editorSelectedEntityIds.empty()
				? 0
				: gDebugUi.editorSelectedEntityIds.back();
		}
		if (gDebugUi.editorSelectedEntityId != 0 && !IsEditorEntityInSelection(gDebugUi.editorSelectedEntityId)) {
			gDebugUi.editorSelectedEntityIds.push_back(gDebugUi.editorSelectedEntityId);
		}
		if (gDebugUi.editorSelectedEntityId == 0 && !gDebugUi.editorSelectedEntityIds.empty()) {
			gDebugUi.editorSelectedEntityId = gDebugUi.editorSelectedEntityIds.back();
		}
	}

	std::vector<uint32_t> CurrentEditorSelectionTargets() {
		if (!gDebugUi.editorSelectedEntityIds.empty()) {
			return gDebugUi.editorSelectedEntityIds;
		}
		if (gDebugUi.editorSelectedEntityId != 0) {
			return { gDebugUi.editorSelectedEntityId };
		}
		return {};
	}

	void ExpandEditorOutlinerToEntity(const DebugUiFrameData& data, uint32_t entityId) {
		if (entityId == 0) {
			return;
		}
		uint32_t cursor = entityId;
		for (int guard = 0; guard < 64 && cursor != 0; ++guard) {
			const DebugEditorEntityInfo* entity = FindEditorEntity(data, cursor);
			if (!entity) {
				break;
			}
			if (std::find(gDebugUi.editorOutlinerExpandEntityIds.begin(),
				gDebugUi.editorOutlinerExpandEntityIds.end(),
				cursor) == gDebugUi.editorOutlinerExpandEntityIds.end()) {
				gDebugUi.editorOutlinerExpandEntityIds.push_back(cursor);
			}
			cursor = entity->parentEntityId;
		}
		gDebugUi.editorOutlinerVisible = true;
	}

	bool ConsumeEditorOutlinerExpandRequest(uint32_t entityId) {
		auto it = std::find(gDebugUi.editorOutlinerExpandEntityIds.begin(),
			gDebugUi.editorOutlinerExpandEntityIds.end(),
			entityId);
		if (it == gDebugUi.editorOutlinerExpandEntityIds.end()) {
			return false;
		}
		gDebugUi.editorOutlinerExpandEntityIds.erase(it);
		return true;
	}

	void QueueEditorEntityUpdate(const DebugEditorEntityInfo& entity,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& rotationEulerRadians,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		bool visible,
		bool mergeUndo = false) {
		DebugEditorEntityUpdateRequest request = {};
		request.valid = true;
		request.entityId = entity.entityId;
		request.modelPath = entity.modelPath;
		request.position = position;
		request.mergeUndo = mergeUndo;
		request.actorType = entity.actorType;
		request.kind = entity.kind;
		request.rotationEulerRadians = rotationEulerRadians;
		request.scale = {
			(std::max)(0.01f, std::fabs(scale.x)),
			(std::max)(0.01f, std::fabs(scale.y)),
			(std::max)(0.01f, std::fabs(scale.z))
		};
		request.color = color;
		request.roughness = entity.roughness;
		request.metallic = entity.metallic;
		request.baseColorTexturePath = NormalizeUiTexturePath(entity.baseColorTexturePath);
		request.normalTexturePath = NormalizeUiTexturePath(entity.normalTexturePath);
		request.roughnessTexturePath = NormalizeUiTexturePath(entity.roughnessTexturePath);
		request.metallicTexturePath = NormalizeUiTexturePath(entity.metallicTexturePath);
		request.aoTexturePath = NormalizeUiTexturePath(entity.aoTexturePath);
		request.emissiveTexturePath = NormalizeUiTexturePath(entity.emissiveTexturePath);
		request.textureTiling = ClampUiTextureTiling(entity.textureTiling);
		request.lightingModel = entity.lightingModel;
		request.shaderVariant = entity.shaderVariant;
		request.visible = visible;
		request.name = entity.name;
		request.openOffset = entity.openOffset;
		request.destination = entity.destination;
		request.pingPongAxis = entity.pingPongAxis;
		request.pingPongAmplitude = entity.pingPongAmplitude;
		request.pingPongSpeed = entity.pingPongSpeed;
		request.lightColor = entity.lightColor;
		request.lightRadius = entity.lightRadius;
		request.lightIntensity = entity.lightIntensity;
		request.lightEnabled = entity.lightEnabled;
		request.lightCastShadows = entity.lightCastShadows;
		request.hasCollider = entity.hasCollider;
		request.colliderShape = entity.colliderShape;
		request.role = entity.role;
		request.materialId = entity.materialId;
		request.trigger = entity.trigger;
		request.dynamicBody = entity.dynamicBody;
		request.locked = entity.locked;
		gDebugUi.editorEntityUpdateRequest = request;
		gDebugUi.editorEntityUpdateRequested = true;
	}

	void QueueEditorEditCommand(DebugEditorEditCommandKind kind) {
		DebugEditorEditCommandRequest request = {};
		request.valid = kind != DebugEditorEditCommandKind::None;
		request.kind = kind;
		request.targetEntityIds = CurrentEditorSelectionTargets();
		gDebugUi.editorEditCommandRequest = request;
		gDebugUi.editorEditCommandRequested = request.valid;
	}

	void QueueEditorParentCommand(DebugEditorEditCommandKind kind, uint32_t childEntityId, uint32_t parentEntityId) {
		DebugEditorEditCommandRequest request = {};
		request.valid = kind != DebugEditorEditCommandKind::None && childEntityId != 0;
		request.kind = kind;
		request.targetEntityIds = { childEntityId };
		request.parentEntityId = parentEntityId;
		gDebugUi.editorEditCommandRequest = request;
		gDebugUi.editorEditCommandRequested = request.valid;
	}

	void DrawEditorSelectionMarqueeOverlay() {
		if (!gDebugUi.editorSelectionMarqueeActive) {
			return;
		}
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		GetDebugUiClientToRenderTargetScale(scaleX, scaleY);
		const ImVec2 a(
			gDebugUi.editorSelectionMarqueeStart.x / (std::max)(0.0001f, scaleX),
			gDebugUi.editorSelectionMarqueeStart.y / (std::max)(0.0001f, scaleY));
		const ImVec2 b(
			gDebugUi.editorSelectionMarqueeEnd.x / (std::max)(0.0001f, scaleX),
			gDebugUi.editorSelectionMarqueeEnd.y / (std::max)(0.0001f, scaleY));
		const ImVec2 minPoint((std::min)(a.x, b.x), (std::min)(a.y, b.y));
		const ImVec2 maxPoint((std::max)(a.x, b.x), (std::max)(a.y, b.y));
		ImDrawList* drawList = ImGui::GetForegroundDrawList();
		drawList->AddRectFilled(minPoint, maxPoint, IM_COL32(58, 180, 220, 36));
		drawList->AddRect(minPoint, maxPoint, IM_COL32(86, 220, 255, 220), 0.0f, 0, 1.5f);
	}

	const char* DebugEditorDiagnosticSeverityName(DebugEditorDiagnosticSeverity severity) {
		switch (severity) {
		case DebugEditorDiagnosticSeverity::Error: return "Error";
		case DebugEditorDiagnosticSeverity::Warning: return "Warn";
		case DebugEditorDiagnosticSeverity::Info:
		default:
			return "Info";
		}
	}

	ImVec4 DebugEditorDiagnosticSeverityColor(DebugEditorDiagnosticSeverity severity) {
		switch (severity) {
		case DebugEditorDiagnosticSeverity::Error: return ImVec4(1.0f, 0.24f, 0.18f, 1.0f);
		case DebugEditorDiagnosticSeverity::Warning: return ImVec4(1.0f, 0.78f, 0.24f, 1.0f);
		case DebugEditorDiagnosticSeverity::Info:
		default:
			return ImVec4(0.55f, 0.82f, 1.0f, 1.0f);
		}
	}

	bool DrawEditorDiagnosticSelectable(const DebugUiFrameData& data, const DebugEditorDiagnosticInfo& diagnostic, int index) {
		ImGui::PushID(index);
		ImGui::TextColored(DebugEditorDiagnosticSeverityColor(diagnostic.severity), "[%s]",
			DebugEditorDiagnosticSeverityName(diagnostic.severity));
		ImGui::SameLine();
		const std::string label = diagnostic.title + (diagnostic.entityId != 0 ? "##diag" : "##globaldiag");
		const bool clicked = ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
		const bool hovered = ImGui::IsItemHovered();
		if (!diagnostic.detail.empty()) {
			ImGui::TextWrapped("    %s", diagnostic.detail.c_str());
		}
		if (clicked && diagnostic.entityId != 0) {
			SetEditorSelectionSingle(diagnostic.entityId);
			ExpandEditorOutlinerToEntity(data, diagnostic.entityId);
			QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
		}
		if (hovered && diagnostic.entityId != 0) {
			ImGui::SetTooltip("Click to select and frame entity #%u", diagnostic.entityId);
		}
		ImGui::PopID();
		return clicked;
	}

	void DrawEditorDiagnosticsForEntity(const DebugUiFrameData& data, uint32_t entityId) {
		size_t count = 0;
		for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
			if (diagnostic.entityId == entityId) {
				++count;
			}
		}
		if (count == 0) {
			ImGui::TextDisabled("Diagnostics: no issues for this actor.");
			return;
		}
		if (ImGui::CollapsingHeader("Diagnostics", ImGuiTreeNodeFlags_DefaultOpen)) {
			int index = 0;
			for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
				if (diagnostic.entityId != entityId) {
					++index;
					continue;
				}
				DrawEditorDiagnosticSelectable(data, diagnostic, index);
				++index;
			}
		}
	}

	// JP: AI が Editor を操作する時は、人間用の大きな workspace を閉じます。
	//     画面作品のデモでは UI が成果物を隠さないことも品質です。
	// EN: When AI operates the editor, large human workspaces are closed. For a
	//     visual demo, not hiding the result behind UI is part of the product quality.
	void CloseEditorFloatingPanels() {
		gDebugUi.editorPaletteVisible = false;
		gDebugUi.editorInspectorVisible = false;
		gDebugUi.editorOutlinerVisible = false;
		gDebugUi.editorLegacyPanelVisible = false;
		gDebugUi.editorLevelBrowserVisible = false;
		gDebugUi.editorAssetBrowserVisible = false;
	}

	// JP: 人間が Editor を開く場合と AI Bridge が静かに Editor を使う場合を分離します。
	//     Tab/free camera 観測や録画時に AI 操作が人間 UI に邪魔されないためです。
	// EN: Human editor entry and silent AI Bridge editor entry are separated so
	//     recording, Tab/free-camera observation, and AI commands do not fight.
	void SetEditorModeEnabledInternal(bool enabled, bool openWorkspace) {
		if (gDebugUi.editorMode == enabled) {
			if (enabled && openWorkspace) {
				gDebugUi.visible = true;
				gDebugUi.editorWindowVisible = true;
				gDebugUi.selectedPage = DebugUiPage::Editor;
			}
			else if (enabled && !openWorkspace) {
				gDebugUi.editorWindowVisible = false;
				CloseEditorFloatingPanels();
			}
			return;
		}
		gDebugUi.editorMode = enabled;
		gDebugUi.editorWindowVisible = enabled && openWorkspace;
		if (enabled) {
			if (openWorkspace) {
				gDebugUi.visible = true;
				gDebugUi.selectedPage = DebugUiPage::Editor;
				gDebugUi.editorPaletteVisible = false;
				gDebugUi.editorInspectorVisible = true;
				gDebugUi.editorOutlinerVisible = false;
				gDebugUi.editorLegacyPanelVisible = false;
				gDebugUi.editorLevelBrowserVisible = false;
				gDebugUi.editorAssetBrowserVisible = false;
			}
			else {
				CloseEditorFloatingPanels();
			}
		}
		else {
			CloseEditorFloatingPanels();
		}
	}

	void SetEditorModeEnabled(bool enabled) {
		SetEditorModeEnabledInternal(enabled, true);
	}

	void ToggleEditorMode() {
		SetEditorModeEnabled(!gDebugUi.editorMode);
	}

	const char* EditorGizmoModeName(DebugEditorGizmoMode mode) {
		switch (mode) {
		case DebugEditorGizmoMode::Rotate:
			return "Rotate";
		case DebugEditorGizmoMode::Scale:
			return "Scale";
		case DebugEditorGizmoMode::Move:
		default:
			return "Move";
		}
	}

	const char* EditorGizmoSpaceName(DebugEditorGizmoSpace space) {
		return space == DebugEditorGizmoSpace::Local ? "Local" : "World";
	}

	const char* EditorGizmoPivotName(DebugEditorGizmoPivot pivot) {
		return pivot == DebugEditorGizmoPivot::Center ? "Center" : "Primary";
	}

	void SetEditorGizmoMode(DebugEditorGizmoMode mode) {
		gDebugUi.editorGizmo.mode = mode;
	}

	void ProcessEditorShortcuts() {
		if (!DebugUiIsEnabled()) {
			return;
		}
		ImGuiIO& io = ImGui::GetIO();
		if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
			ToggleEditorMode();
		}
		if (!gDebugUi.editorMode || io.WantTextInput || ImGui::IsAnyItemActive()) {
			return;
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Move);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Rotate);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_T, false)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Scale);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Delete);
		}
		const bool ctrlDown = io.KeyCtrl;
		const bool shiftDown = io.KeyShift;
		if (!ctrlDown) {
			return;
		}
		if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Copy);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Paste);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
			QueueEditorEditCommand(shiftDown ? DebugEditorEditCommandKind::Redo : DebugEditorEditCommandKind::Undo);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Redo);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_D, false)) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Duplicate);
		}
	}

	void QueueEditorLevelCommand(DebugEditorLevelCommandKind kind) {
		DebugEditorLevelCommandRequest request = {};
		request.valid = kind != DebugEditorLevelCommandKind::None;
		request.kind = kind;
		request.levelName = gDebugUi.editorLevelName;
		gDebugUi.editorLevelCommandRequest = request;
		gDebugUi.editorLevelCommandRequested = request.valid;
	}

	std::string EditorLevelNameFromFileName(const char* fileName) {
		std::string name = fileName ? fileName : "";
		const std::string suffix = ".dxlevel";
		if (name.size() > suffix.size() &&
			name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
			name.resize(name.size() - suffix.size());
		}
		return name;
	}

	void RefreshEditorLevelFileList() {
		gDebugUi.editorLevelFiles.clear();
		WIN32_FIND_DATAA findData = {};
		HANDLE findHandle = FindFirstFileA("Res\\Levels\\*.dxlevel", &findData);
		if (findHandle == INVALID_HANDLE_VALUE) {
			return;
		}
		do {
			if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
				const std::string levelName = EditorLevelNameFromFileName(findData.cFileName);
				if (!levelName.empty()) {
					gDebugUi.editorLevelFiles.push_back(levelName);
				}
			}
		} while (FindNextFileA(findHandle, &findData));
		FindClose(findHandle);
		std::sort(gDebugUi.editorLevelFiles.begin(), gDebugUi.editorLevelFiles.end());
		gDebugUi.editorLevelFiles.erase(
			std::unique(gDebugUi.editorLevelFiles.begin(), gDebugUi.editorLevelFiles.end()),
			gDebugUi.editorLevelFiles.end());
	}

	void SelectEditorLevelName(const std::string& levelName) {
		std::snprintf(gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName), "%s", levelName.c_str());
	}

	void DrawEditorLevelToolbar() {
		ImGui::Text("Level Document");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(150.0f);
		ImGui::InputText("##EditorLevelName", gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName));
		ImGui::SameLine();
		if (ImGui::Button("New")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::NewLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Save")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SaveLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Load")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::LoadLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Levels")) {
			gDebugUi.editorLevelBrowserVisible = !gDebugUi.editorLevelBrowserVisible;
			if (gDebugUi.editorLevelBrowserVisible) {
				RefreshEditorLevelFileList();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Level A")) {
			std::snprintf(gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName), "Level_A");
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SwitchLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Level B")) {
			std::snprintf(gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName), "Level_B");
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SwitchLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Level C")) {
			std::snprintf(gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName), "Level_C");
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SwitchLevel);
		}
		ImGui::TextDisabled("Files are saved as Res/Levels/<name>.dxlevel. Actor v2 serializes editor-created gameplay/primitive/glTF actors.");
		ImGui::Separator();
	}

	void DrawEditorEditToolbar(const DebugUiFrameData& data) {
		ImGui::Text("Transform Tool");
		ImGui::SameLine();
		if (ImGui::RadioButton("Move (Q)", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Move)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Move);
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Rotate (R)", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Rotate)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Rotate);
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Scale (T)", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Scale)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Scale);
		}
		ImGui::TextDisabled("Active tool: %s | %s | %s",
			EditorGizmoModeName(gDebugUi.editorGizmo.mode),
			EditorGizmoSpaceName(gDebugUi.editorGizmo.space),
			EditorGizmoPivotName(gDebugUi.editorGizmo.pivot));
		ImGui::SameLine();
		if (ImGui::RadioButton("World", gDebugUi.editorGizmo.space == DebugEditorGizmoSpace::World)) {
			gDebugUi.editorGizmo.space = DebugEditorGizmoSpace::World;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Local", gDebugUi.editorGizmo.space == DebugEditorGizmoSpace::Local)) {
			gDebugUi.editorGizmo.space = DebugEditorGizmoSpace::Local;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Pivot", gDebugUi.editorGizmo.pivot == DebugEditorGizmoPivot::Primary)) {
			gDebugUi.editorGizmo.pivot = DebugEditorGizmoPivot::Primary;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Center", gDebugUi.editorGizmo.pivot == DebugEditorGizmoPivot::Center)) {
			gDebugUi.editorGizmo.pivot = DebugEditorGizmoPivot::Center;
		}
		ImGui::Separator();
		ImGui::Text("Snapping");
		ImGui::SameLine();
		ImGui::Checkbox("Pos", &gDebugUi.editorGizmo.positionSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(72.0f);
		ImGui::DragFloat("##PosSnap", &gDebugUi.editorGizmo.positionSnapSize, 0.05f, 0.01f, 100.0f, "%.2f");
		ImGui::SameLine();
		ImGui::Checkbox("Rot", &gDebugUi.editorGizmo.rotationSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(72.0f);
		ImGui::DragFloat("##RotSnap", &gDebugUi.editorGizmo.rotationSnapDegrees, 0.5f, 0.1f, 180.0f, "%.1f");
		ImGui::SameLine();
		ImGui::Checkbox("Scale", &gDebugUi.editorGizmo.scaleSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(72.0f);
		ImGui::DragFloat("##ScaleSnap", &gDebugUi.editorGizmo.scaleSnapStep, 0.01f, 0.01f, 10.0f, "%.2f");
		gDebugUi.editorGizmo.positionSnapSize = (std::max)(0.01f, gDebugUi.editorGizmo.positionSnapSize);
		gDebugUi.editorGizmo.rotationSnapDegrees = (std::max)(0.1f, gDebugUi.editorGizmo.rotationSnapDegrees);
		gDebugUi.editorGizmo.scaleSnapStep = (std::max)(0.01f, gDebugUi.editorGizmo.scaleSnapStep);
		ImGui::Separator();
		const DebugEditorEntityInfo* selectedEntity = FindEditorEntity(data, gDebugUi.editorSelectedEntityId);
		const bool hasSelection = selectedEntity != nullptr;
		if (!hasSelection) {
			ImGui::BeginDisabled();
		}
		if (ImGui::Button("Copy")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Copy);
		}
		ImGui::SameLine();
		if (ImGui::Button("Duplicate")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Duplicate);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Delete);
		}
		ImGui::SameLine();
		if (ImGui::Button("Frame")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
		}
		ImGui::SameLine();
		if (ImGui::Button("Drop Ground")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::DropToGround);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset R/S")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::ResetTransform);
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Prefab")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::SaveSelectionAsPrefab);
		}
		ImGui::SameLine();
		const bool canMakeParent = data.editorSelectedEntityCount >= 2 && selectedEntity && selectedEntity->editorOwned;
		if (!canMakeParent) {
			ImGui::BeginDisabled();
		}
		if (ImGui::Button("Parent")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::MakeParent);
		}
		if (!canMakeParent) {
			ImGui::EndDisabled();
		}
		ImGui::SameLine();
		if (ImGui::Button("Unparent")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::ClearParent);
		}
		ImGui::SameLine();
		if (ImGui::Button(selectedEntity && selectedEntity->locked ? "Unlock" : "Lock")) {
			if (selectedEntity) {
				DebugEditorEntityInfo updated = *selectedEntity;
				updated.locked = !updated.locked;
				QueueEditorEntityUpdate(updated, updated.position, updated.rotationEulerRadians, updated.scale, updated.color, updated.visible);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button(selectedEntity && !selectedEntity->visible ? "Show" : "Hide")) {
			if (selectedEntity) {
				DebugEditorEntityInfo updated = *selectedEntity;
				QueueEditorEntityUpdate(updated, updated.position, updated.rotationEulerRadians, updated.scale, updated.color, !updated.visible);
			}
		}
		if (!hasSelection) {
			ImGui::EndDisabled();
		}
		ImGui::SameLine();
		if (ImGui::Button("Paste")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Paste);
		}
		ImGui::SameLine();
		if (ImGui::Button("Undo")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Undo);
		}
		ImGui::SameLine();
		if (ImGui::Button("Redo")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Redo);
		}
		ImGui::TextDisabled("Shortcuts: F2 edit | F frame | Q/R/T tools | Delete delete | Ctrl+C/V/D copy/paste/duplicate | Ctrl+Z undo | Ctrl+Y or Ctrl+Shift+Z redo.");
		ImGui::TextDisabled("Hierarchy: multi-select children, keep the intended parent as primary selection, then press Parent. Unparent preserves world transform approximately.");
		ImGui::TextDisabled("Undo/redo snapshots cover editor actor create/delete/paste/load and inspector edits.");
		ImGui::Separator();
	}

	void DrawSelectedEditorEntityInspector(const DebugUiFrameData& data, const DebugEditorEntityInfo& entity) {
		ImGui::Text("Selected Entity");
		ImGui::Separator();
		ImGui::Text("Entity #%u", entity.entityId);
		ImGui::TextDisabled("%s | %s | %s",
			entity.name.empty() ? "<unnamed>" : entity.name.c_str(),
			DebugEditorActorTypeName(entity.actorType),
			entity.hasPrimitive ? PrimitiveMeshKindName(entity.kind) : (entity.hasStaticModel ? "Static Model" : (entity.hasGltf ? "glTF" : "Actor")));
		ImGui::TextDisabled("Prefab: %s", entity.prefabId.empty() ? DebugEditorPrefabIdFor(entity.actorType, entity.kind) : entity.prefabId.c_str());
		if (!entity.modelPath.empty()) {
			ImGui::TextWrapped("Model: %s", entity.modelPath.c_str());
		}
		if (gDebugUi.editorInspectorNameEntityId != entity.entityId) {
			gDebugUi.editorInspectorNameEntityId = entity.entityId;
			std::snprintf(gDebugUi.editorInspectorName, sizeof(gDebugUi.editorInspectorName), "%s",
				entity.name.empty() ? DebugEditorActorTypeName(entity.actorType) : entity.name.c_str());
		}
		bool nameChanged = ImGui::InputText("Name", gDebugUi.editorInspectorName, sizeof(gDebugUi.editorInspectorName), ImGuiInputTextFlags_EnterReturnsTrue);
		nameChanged = nameChanged || ImGui::IsItemDeactivatedAfterEdit();
		if (nameChanged && gDebugUi.editorInspectorName[0] == '\0') {
			std::snprintf(gDebugUi.editorInspectorName, sizeof(gDebugUi.editorInspectorName), "%s", DebugEditorActorTypeName(entity.actorType));
		}
		if (nameChanged &&
			std::strncmp(gDebugUi.editorInspectorName, "Editor.", 7) != 0) {
			const std::string storedName = "Editor." + std::string(gDebugUi.editorInspectorName);
			std::snprintf(gDebugUi.editorInspectorName, sizeof(gDebugUi.editorInspectorName), "%s", storedName.c_str());
		}
		DrawEditorDiagnosticsForEntity(data, entity.entityId);
		DirectX::XMFLOAT3 position = entity.position;
		DirectX::XMFLOAT3 rotationDegrees = {
			entity.rotationEulerRadians.x * 57.2957795f,
			entity.rotationEulerRadians.y * 57.2957795f,
			entity.rotationEulerRadians.z * 57.2957795f
		};
		DirectX::XMFLOAT3 scale = entity.scale;
		DirectX::XMFLOAT4 color = entity.color;
		float roughness = entity.roughness;
		float metallic = entity.metallic;
		std::string baseColorTexturePath = NormalizeUiTexturePath(entity.baseColorTexturePath);
		std::string normalTexturePath = NormalizeUiTexturePath(entity.normalTexturePath);
		std::string roughnessTexturePath = NormalizeUiTexturePath(entity.roughnessTexturePath);
		std::string metallicTexturePath = NormalizeUiTexturePath(entity.metallicTexturePath);
		std::string aoTexturePath = NormalizeUiTexturePath(entity.aoTexturePath);
		std::string emissiveTexturePath = NormalizeUiTexturePath(entity.emissiveTexturePath);
		float textureTiling = ClampUiTextureTiling(entity.textureTiling);
		DirectX::XMFLOAT3 openOffset = entity.openOffset;
		DirectX::XMFLOAT3 destination = entity.destination;
		DirectX::XMFLOAT3 pingPongAxis = entity.pingPongAxis;
		float pingPongAmplitude = entity.pingPongAmplitude;
		float pingPongSpeed = entity.pingPongSpeed;
		DirectX::XMFLOAT3 lightColor = entity.lightColor;
		float lightRadius = entity.lightRadius;
		float lightIntensity = entity.lightIntensity;
		bool lightEnabled = entity.lightEnabled;
		bool lightCastShadows = entity.lightCastShadows;
		bool hasCollider = entity.hasCollider;
		EcsColliderShape colliderShape = entity.colliderShape == EcsColliderShape::None ? EcsColliderShape::Box : entity.colliderShape;
		PhysicsColliderRole role = entity.role;
		PhysicsMaterialId materialId = entity.materialId;
		bool trigger = entity.trigger;
		bool dynamicBody = entity.dynamicBody;
		bool visible = entity.visible;
		bool locked = entity.locked;
		bool hidden = !entity.visible;
		bool changed = false;
		if (nameChanged) {
			changed = true;
		}
		if (ImGui::CollapsingHeader("Actor Component", ImGuiTreeNodeFlags_DefaultOpen)) {
			changed |= ImGui::Checkbox("Locked", &locked);
			ImGui::SameLine();
			changed |= ImGui::Checkbox("Hidden", &hidden);
			visible = !hidden;
			ImGui::TextDisabled("Actor type: %s | Prefab: %s",
				DebugEditorActorTypeName(entity.actorType),
				entity.prefabId.empty() ? DebugEditorPrefabIdFor(entity.actorType, entity.kind) : entity.prefabId.c_str());
		}
		if (locked) {
			ImGui::TextDisabled("Locked actors stay selectable in Outliner but cannot be dragged from the viewport.");
			ImGui::BeginDisabled();
		}
		if (ImGui::CollapsingHeader("Hierarchy Component", entity.parentEntityId != 0 || entity.childCount > 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
			const std::string parentLabel = entity.parentEntityId != 0 ? ("#" + std::to_string(entity.parentEntityId)) : "<none>";
			ImGui::Text("Parent: %s", parentLabel.c_str());
			ImGui::Text("Children: %zu", entity.childCount);
			ImGui::TextDisabled("Use Outliner multi-select + Parent/Unparent to edit hierarchy.");
		}
		if (ImGui::CollapsingHeader("Transform Component", ImGuiTreeNodeFlags_DefaultOpen)) {
			changed |= ImGui::DragFloat3("Position", &position.x, 0.05f, -100.0f, 100.0f, "%.2f");
			changed |= ImGui::DragFloat3("Rotation deg", &rotationDegrees.x, 0.25f, -360.0f, 360.0f, "%.1f");
			changed |= ImGui::DragFloat3("Scale", &scale.x, 0.05f, 0.01f, 100.0f, "%.2f");
		}
		const char* renderHeader = entity.hasPrimitive
			? "Primitive Render Component"
			: (entity.hasStaticModel ? "Static Model Render Component" : "glTF Display Component");
		if (ImGui::CollapsingHeader(renderHeader, ImGuiTreeNodeFlags_DefaultOpen)) {
			if (entity.hasPrimitive) {
				ImGui::TextDisabled("Primitive: %s", PrimitiveMeshKindName(entity.kind));
				ImGui::TextDisabled("Lighting: %s | Shader: %s",
					PrimitiveLightingModelUiName(entity.lightingModel),
					PrimitiveShaderVariantUiName(entity.shaderVariant));
				changed |= DrawRenderMaterialPresetCombo("Render preset", color, roughness, metallic);
				changed |= ImGui::ColorEdit4("Color", &color.x);
				changed |= ImGui::SliderFloat("Roughness", &roughness, 0.02f, 1.0f, "%.2f");
				changed |= ImGui::SliderFloat("Metallic", &metallic, 0.0f, 1.0f, "%.2f");
				changed |= DrawPbrTextureSetEditor("PrimitiveTextureSet", color, roughness, metallic,
					baseColorTexturePath, normalTexturePath, roughnessTexturePath,
					metallicTexturePath, aoTexturePath, emissiveTexturePath);
				changed |= ImGui::DragFloat("Texture Tiling", &textureTiling, 0.05f, 0.05f, 64.0f, "%.2f");
				ImGui::TextDisabled("Texture set is saved per actor; mesh buffers stay shared.");
			}
			else if (entity.hasStaticModel) {
				const DebugEditorModelAssetInfo* modelInfo = FindRuntimeModelAssetInfo(data, entity.modelPath);
				DrawModelAssetRuntimeSummary(modelInfo, entity.modelPath);
				ImGui::TextDisabled("Lighting: %s | Shader: %s",
					PrimitiveLightingModelUiName(entity.lightingModel),
					PrimitiveShaderVariantUiName(entity.shaderVariant));
				changed |= DrawRenderMaterialPresetCombo("Render preset", color, roughness, metallic);
				changed |= ImGui::ColorEdit4("Tint Color", &color.x);
				changed |= ImGui::SliderFloat("Roughness", &roughness, 0.02f, 1.0f, "%.2f");
				changed |= ImGui::SliderFloat("Metallic", &metallic, 0.0f, 1.0f, "%.2f");
				changed |= DrawPbrTextureSetEditor("StaticModelTextureSet", color, roughness, metallic,
					baseColorTexturePath, normalTexturePath, roughnessTexturePath,
					metallicTexturePath, aoTexturePath, emissiveTexturePath);
				if (ImGui::Button("Use Source OBJ Material")) {
					color = { 1.0f, 1.0f, 1.0f, 1.0f };
					baseColorTexturePath.clear();
					normalTexturePath.clear();
					roughnessTexturePath.clear();
					metallicTexturePath.clear();
					aoTexturePath.clear();
					emissiveTexturePath.clear();
					textureTiling = 1.0f;
					changed = true;
				}
				changed |= ImGui::DragFloat("Texture Tiling", &textureTiling, 0.05f, 0.05f, 64.0f, "%.2f");
				ImGui::TextDisabled("Source OBJ materials use atlas UVs and keep tiling at 1.0 unless you assign explicit override textures.");
			}
			else {
				ImGui::TextDisabled("glTF/model actor uses source material; color editing is disabled for now.");
				ImGui::TextWrapped("Source: %s", entity.modelPath.empty() ? "<unknown>" : entity.modelPath.c_str());
			}
		}
		bool hasGameplayComponent = false;
		if (entity.actorType == DebugEditorActorType::Door) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Door Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				changed |= ImGui::DragFloat3("Open Offset", &openOffset.x, 0.05f, -20.0f, 20.0f, "%.2f");
				ImGui::TextDisabled("Door keeps its kinematic body and interactable toggle behavior.");
			}
		}
		if (entity.actorType == DebugEditorActorType::Portal || entity.actorType == DebugEditorActorType::LevelExit) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Portal Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				changed |= ImGui::DragFloat3("Destination", &destination.x, 0.05f, -100.0f, 100.0f, "%.2f");
				ImGui::TextDisabled(entity.actorType == DebugEditorActorType::LevelExit
					? "Level Exit is also used by LevelFlow as the completion marker."
					: "Portal interaction teleports the player to this world position.");
			}
		}
		if (entity.actorType == DebugEditorActorType::MovingPlatform) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Moving Platform Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				changed |= ImGui::DragFloat3("Motion Axis", &pingPongAxis.x, 0.01f, -1.0f, 1.0f, "%.2f");
				changed |= ImGui::DragFloat("Motion Amplitude", &pingPongAmplitude, 0.05f, 0.0f, 20.0f, "%.2f");
				changed |= ImGui::DragFloat("Motion Speed", &pingPongSpeed, 0.05f, 0.0f, 10.0f, "%.2f");
				ImGui::TextDisabled("Ping-pong motion is paused in edit mode and resumes in play/simulation.");
			}
		}
		if (entity.actorType == DebugEditorActorType::PointLight) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Point Light Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				changed |= ImGui::Checkbox("Enabled##PointLight", &lightEnabled);
				changed |= ImGui::ColorEdit3("Light Color", &lightColor.x);
				changed |= ImGui::DragFloat("Radius", &lightRadius, 0.05f, 0.1f, 100.0f, "%.2f");
				changed |= ImGui::DragFloat("Intensity", &lightIntensity, 0.25f, 0.0f, 500.0f, "%.1f");
				changed |= ImGui::Checkbox("Cast Shadows (reserved)", &lightCastShadows);
				ImGui::TextDisabled("Point lights are saved in .dxlevel and submitted into the shared PBR point-light array. Shadow casting is reserved for a later per-light shadow phase.");
			}
		}
		if (entity.actorType == DebugEditorActorType::Trigger ||
			entity.actorType == DebugEditorActorType::EncounterVolume ||
			entity.actorType == DebugEditorActorType::ObjectiveTrigger) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Trigger Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				ImGui::TextDisabled(entity.actorType == DebugEditorActorType::EncounterVolume
					? "Encounter Volume starts combat flow and counts enemies inside its radius."
					: "Trigger authoring is currently expressed through Collider role + Trigger sensor.");
			}
		}
		if (entity.actorType == DebugEditorActorType::Switch ||
			entity.actorType == DebugEditorActorType::PlayerStart ||
			entity.actorType == DebugEditorActorType::Checkpoint ||
			entity.actorType == DebugEditorActorType::EnemySpawn ||
			entity.actorType == DebugEditorActorType::Camp ||
			entity.actorType == DebugEditorActorType::RestPoint ||
			entity.actorType == DebugEditorActorType::HuntTarget ||
			entity.actorType == DebugEditorActorType::MonsterTerritory ||
			entity.actorType == DebugEditorActorType::TrackMarker ||
			entity.actorType == DebugEditorActorType::ResourceNode ||
			entity.actorType == DebugEditorActorType::Landmark ||
			entity.actorType == DebugEditorActorType::Shortcut) {
			hasGameplayComponent = true;
			if (ImGui::CollapsingHeader("Gameplay Marker Component", ImGuiTreeNodeFlags_DefaultOpen)) {
				const char* markerText = "Switch behavior is a placeholder interactable for later gameplay scripting.";
				if (entity.actorType == DebugEditorActorType::PlayerStart) markerText = "Loading the level moves the gameplay player to this marker.";
				else if (entity.actorType == DebugEditorActorType::Checkpoint) markerText = "LevelFlow respawns the player here; falls back to PlayerStart if missing.";
				else if (entity.actorType == DebugEditorActorType::EnemySpawn) markerText = "Runtime level load spawns a Grunt enemy at this marker.";
				else if (entity.actorType == DebugEditorActorType::Camp) markerText = "Open-field safe hub / respawn anchor. Hunt v1 reports nearest camp here.";
				else if (entity.actorType == DebugEditorActorType::RestPoint) markerText = "Small open-field checkpoint. Later phases can rest, save, or refill here.";
				else if (entity.actorType == DebugEditorActorType::HuntTarget) markerText = "Primary hunt objective anchor. Pair with a territory and enemy spawns.";
				else if (entity.actorType == DebugEditorActorType::MonsterTerritory) markerText = "Large roaming/leash volume. Scale controls the territory footprint.";
				else if (entity.actorType == DebugEditorActorType::TrackMarker) markerText = "Trail clue marker for exploration guidance.";
				else if (entity.actorType == DebugEditorActorType::ResourceNode) markerText = "Gatherable resource placeholder for field preparation loops.";
				else if (entity.actorType == DebugEditorActorType::Landmark) markerText = "Navigation landmark / map marker for large terrain.";
				else if (entity.actorType == DebugEditorActorType::Shortcut) markerText = "Route connector or future unlockable shortcut marker.";
				ImGui::TextDisabled("%s", markerText);
			}
		}
		if (!hasGameplayComponent && ImGui::CollapsingHeader("Gameplay Components")) {
			ImGui::TextDisabled("No gameplay authoring fields for this actor type yet.");
		}
		if (entity.hasStaticModel && !entity.compoundColliderParts.empty() &&
			ImGui::CollapsingHeader("OBJ Multi Collider / Parts", ImGuiTreeNodeFlags_DefaultOpen)) {
			DebugEditorObjCompoundColliderPreviewSettings& preview = gDebugUi.editorObjCompoundColliderPreview;
			if (preview.highlightIndex >= static_cast<int>(entity.compoundColliderParts.size())) {
				preview.highlightIndex = -1;
			}
			ImGui::Text("Runtime compound boxes: %zu", entity.compoundColliderParts.size());
			ImGui::Checkbox("Scene preview##ObjCompoundPreview", &preview.enabled);
			ImGui::SameLine();
			ImGui::Checkbox("XRay##ObjCompoundPreview", &preview.xray);
			int highlight = preview.highlightIndex;
			if (ImGui::InputInt("Highlight part (-1 all)", &highlight)) {
				const int maxIndex = static_cast<int>(entity.compoundColliderParts.size()) - 1;
				preview.highlightIndex = (std::max)(-1, (std::min)(highlight, maxIndex));
			}
			ImGui::TextDisabled("Generated when an OBJ ModelProp is created with Add collider + Box/None. Recreate the actor after changing collider env settings.");
			if (ImGui::BeginTable("ObjCompoundColliderParts", 5, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0.0f, 170.0f))) {
				ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 34.0f);
				ImGui::TableSetupColumn("Name");
				ImGui::TableSetupColumn("Center");
				ImGui::TableSetupColumn("Half");
				ImGui::TableSetupColumn("Entity", ImGuiTableColumnFlags_WidthFixed, 58.0f);
				ImGui::TableHeadersRow();
				for (size_t partIndex = 0; partIndex < entity.compoundColliderParts.size(); ++partIndex) {
					const DebugEditorCompoundColliderPartInfo& part = entity.compoundColliderParts[partIndex];
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					char partLabel[32] = {};
					std::snprintf(partLabel, sizeof(partLabel), "%zu", partIndex);
					if (ImGui::Selectable(partLabel, preview.highlightIndex == static_cast<int>(partIndex), ImGuiSelectableFlags_SpanAllColumns)) {
						preview.highlightIndex = static_cast<int>(partIndex);
						preview.enabled = true;
					}
					ImGui::TableSetColumnIndex(1);
					ImGui::TextUnformatted(part.name.empty() ? "<part>" : part.name.c_str());
					ImGui::TableSetColumnIndex(2);
					ImGui::Text("%.2f %.2f %.2f", part.center.x, part.center.y, part.center.z);
					ImGui::TableSetColumnIndex(3);
					ImGui::Text("%.2f %.2f %.2f", part.halfExtents.x, part.halfExtents.y, part.halfExtents.z);
					ImGui::TableSetColumnIndex(4);
					ImGui::Text("#%u", part.entityId);
				}
				ImGui::EndTable();
			}
		}
		if (ImGui::CollapsingHeader("Collider Component", ImGuiTreeNodeFlags_DefaultOpen)) {
			changed |= ImGui::Checkbox("Collider enabled", &hasCollider);
			if (!hasCollider) {
				ImGui::TextDisabled("Disabled collider means this actor is visual-only for physics/debug draw.");
			}
			else {
				changed |= DrawColliderShapeComboValue("Collider shape", &colliderShape);
				changed |= DrawPhysicsRoleComboValue("Collider role", &role);
				changed |= DrawPhysicsMaterialComboValue("Material preset", &materialId);
				changed |= ImGui::Checkbox("Trigger sensor", &trigger);
				ImGui::TextDisabled("Shape is saved into .dxlevel. Model props auto-fit the selected shape from model bounds.");
			}
		}
		if (ImGui::CollapsingHeader("RigidBody Component", dynamicBody ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
			changed |= ImGui::Checkbox("Dynamic rigid body", &dynamicBody);
			ImGui::TextDisabled(dynamicBody
				? "Dynamic body is simulated by physics during play/simulation."
				: "Static/kinematic actors are authored through collider role and gameplay components.");
		}
		NormalizeEditorPhysicsAuthoring(role, trigger, dynamicBody);
		if (locked) {
			ImGui::EndDisabled();
		}
		if (changed) {
			DirectX::XMFLOAT3 rotationRadians = {
				rotationDegrees.x * 0.0174532925f,
				rotationDegrees.y * 0.0174532925f,
				rotationDegrees.z * 0.0174532925f
			};
			DebugEditorEntityInfo updated = entity;
			updated.name = gDebugUi.editorInspectorName;
			updated.modelPath = entity.modelPath;
			updated.roughness = (std::max)(0.02f, (std::min)(1.0f, roughness));
			updated.metallic = (std::max)(0.0f, (std::min)(1.0f, metallic));
			updated.baseColorTexturePath = NormalizeUiTexturePath(baseColorTexturePath);
			updated.normalTexturePath = NormalizeUiTexturePath(normalTexturePath);
			updated.roughnessTexturePath = NormalizeUiTexturePath(roughnessTexturePath);
			updated.metallicTexturePath = NormalizeUiTexturePath(metallicTexturePath);
			updated.aoTexturePath = NormalizeUiTexturePath(aoTexturePath);
			updated.emissiveTexturePath = NormalizeUiTexturePath(emissiveTexturePath);
			updated.textureTiling = ClampUiTextureTiling(textureTiling);
			updated.lightingModel = entity.lightingModel;
			updated.shaderVariant = entity.shaderVariant;
			updated.openOffset = openOffset;
			updated.destination = destination;
			updated.pingPongAxis = pingPongAxis;
			updated.pingPongAmplitude = pingPongAmplitude;
			updated.pingPongSpeed = pingPongSpeed;
			updated.lightColor = lightColor;
			updated.lightRadius = (std::max)(0.1f, lightRadius);
			updated.lightIntensity = (std::max)(0.0f, lightIntensity);
			updated.lightEnabled = lightEnabled;
			updated.lightCastShadows = lightCastShadows;
			updated.hasCollider = hasCollider;
			updated.colliderShape = colliderShape;
			updated.role = role;
			updated.materialId = materialId;
			updated.trigger = trigger;
			updated.dynamicBody = dynamicBody;
			updated.locked = locked;
			QueueEditorEntityUpdate(updated, position, rotationRadians, scale, color, visible, ImGui::IsAnyItemActive());
		}
		ImGui::TextDisabled("Collider: %s | Role: %s | Material: %s",
			entity.hasCollider ? "yes" : "no",
			PhysicsColliderRoleName(entity.role),
			PhysicsMaterialName(entity.materialId));
		if (entity.dynamicBody) {
			ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "Dynamic body: transform edits may be overwritten by physics while simulating.");
		}
		if (ImGui::Button("Copy To Create Form")) {
			gDebugUi.editorPrefabId = entity.prefabId.empty() ? DebugEditorPrefabIdFor(entity.actorType, entity.kind) : entity.prefabId;
			gDebugUi.editorModelPath = entity.modelPath;
			gDebugUi.editorActorType = entity.actorType;
			gDebugUi.editorKind = entity.kind;
			gDebugUi.editorPosition = entity.position;
			gDebugUi.editorScale = entity.scale;
			gDebugUi.editorColor = entity.color;
			gDebugUi.editorRoughness = entity.roughness;
			gDebugUi.editorMetallic = entity.metallic;
			gDebugUi.editorBaseColorTexturePath = NormalizeUiTexturePath(entity.baseColorTexturePath);
			gDebugUi.editorNormalTexturePath = NormalizeUiTexturePath(entity.normalTexturePath);
			gDebugUi.editorRoughnessTexturePath = NormalizeUiTexturePath(entity.roughnessTexturePath);
			gDebugUi.editorMetallicTexturePath = NormalizeUiTexturePath(entity.metallicTexturePath);
			gDebugUi.editorAoTexturePath = NormalizeUiTexturePath(entity.aoTexturePath);
			gDebugUi.editorEmissiveTexturePath = NormalizeUiTexturePath(entity.emissiveTexturePath);
			gDebugUi.editorTextureTiling = ClampUiTextureTiling(entity.textureTiling);
			gDebugUi.editorRole = entity.role;
			gDebugUi.editorMaterial = entity.materialId;
			gDebugUi.editorOpenOffset = entity.openOffset;
			gDebugUi.editorDestination = entity.destination;
			gDebugUi.editorPingPongAxis = entity.pingPongAxis;
			gDebugUi.editorPingPongAmplitude = entity.pingPongAmplitude;
			gDebugUi.editorPingPongSpeed = entity.pingPongSpeed;
			gDebugUi.editorLightColor = entity.lightColor;
			gDebugUi.editorLightRadius = entity.lightRadius;
			gDebugUi.editorLightIntensity = entity.lightIntensity;
			gDebugUi.editorLightEnabled = entity.lightEnabled;
			gDebugUi.editorLightCastShadows = entity.lightCastShadows;
			gDebugUi.editorAddCollider = entity.hasCollider;
			gDebugUi.editorColliderShape = entity.colliderShape == EcsColliderShape::None ? EcsColliderShape::Box : entity.colliderShape;
			gDebugUi.editorDynamicBody = entity.dynamicBody;
			gDebugUi.editorTrigger = entity.trigger;
		}
	}

	void DrawEditorPanel(const DebugUiFrameData& data) {
		SyncEditorSelectionWithData(data);
		ImGui::Text("Runtime editor shell");
		ImGui::Separator();
		ImGui::Checkbox("Edit Mode", &gDebugUi.editorMode);
		ImGui::SameLine();
		ImGui::TextDisabled(gDebugUi.editorMode ? "gameplay input should be treated carefully" : "game mode");
		ImGui::Text("ECS entities %zu | primitive submissions %zu | draws %zu",
			data.ecsStats.aliveEntities,
			data.primitiveStats.submissions,
			data.primitiveStats.drawCalls);
		ImGui::Spacing();
		DrawEditorLevelToolbar();
		DrawEditorEditToolbar(data);
		ImGui::TextWrapped("Viewport edit: left click selects actors; drag colored gizmo axes/planes for constrained movement, or drag the center/actor again for view-plane movement. Shift + view-plane drag edits height. Level files save editor-created actors.");
		ImGui::Spacing();

		const float paletteWidth = 178.0f;
		const float outlinerWidth = 210.0f;
		const float inspectorWidth = (std::max)(260.0f,
			ImGui::GetContentRegionAvail().x - paletteWidth - outlinerWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f);
		ImGui::BeginChild("EditorPalette", ImVec2(paletteWidth, 0.0f), true);
		ImGui::Text("Palette");
		ImGui::Separator();
		ImGui::TextDisabled("Game Actors");
		DrawActorPaletteButton(DebugEditorActorType::PlayerStart);
		DrawActorPaletteButton(DebugEditorActorType::Checkpoint);
		DrawActorPaletteButton(DebugEditorActorType::EncounterVolume);
		DrawActorPaletteButton(DebugEditorActorType::EnemySpawn);
		ImGui::Spacing();
		ImGui::TextDisabled("Open Field / Hunt");
		DrawActorPaletteButton(DebugEditorActorType::Camp);
		DrawActorPaletteButton(DebugEditorActorType::RestPoint);
		DrawActorPaletteButton(DebugEditorActorType::HuntTarget);
		DrawActorPaletteButton(DebugEditorActorType::MonsterTerritory);
		DrawActorPaletteButton(DebugEditorActorType::TrackMarker);
		DrawActorPaletteButton(DebugEditorActorType::ResourceNode);
		DrawActorPaletteButton(DebugEditorActorType::Landmark);
		DrawActorPaletteButton(DebugEditorActorType::Shortcut);
		ImGui::Spacing();
		ImGui::TextDisabled("Ruin Trial / Route");
		DrawActorPaletteButton(DebugEditorActorType::RestPoint);
		DrawActorPaletteButton(DebugEditorActorType::ShortcutGate);
		DrawActorPaletteButton(DebugEditorActorType::SealGate);
		DrawActorPaletteButton(DebugEditorActorType::Relic);
		DrawActorPaletteButton(DebugEditorActorType::Echo);
		DrawActorPaletteButton(DebugEditorActorType::EliteGuard);
		DrawActorPaletteButton(DebugEditorActorType::RouteExit);
		ImGui::Spacing();
		ImGui::TextDisabled("Level Flow");
		DrawActorPaletteButton(DebugEditorActorType::ObjectiveTrigger);
		DrawActorPaletteButton(DebugEditorActorType::LevelExit);
		DrawActorPaletteButton(DebugEditorActorType::Door);
		DrawActorPaletteButton(DebugEditorActorType::Portal);
		DrawActorPaletteButton(DebugEditorActorType::Trigger);
		DrawActorPaletteButton(DebugEditorActorType::Switch);
		DrawActorPaletteButton(DebugEditorActorType::MovingPlatform);
		DrawActorPaletteButton(DebugEditorActorType::DynamicProp);
		DrawActorPaletteButton(DebugEditorActorType::GltfGirl);
		DrawActorPaletteButton(DebugEditorActorType::GltfMordred);
		ImGui::Spacing();
		ImGui::TextDisabled("Lighting");
		DrawActorPaletteButton(DebugEditorActorType::PointLight);
		ImGui::Spacing();
		ImGui::TextDisabled("Primitives");
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Cube);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Sphere);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Capsule);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Cylinder);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Cone);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Wedge);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Pyramid);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Octahedron);
		DrawPrimitivePaletteButton(PrimitiveMeshKind::Plane);
		ImGui::Spacing();
		ImGui::TextDisabled("Selected: %s / %s",
			DebugEditorActorTypeName(gDebugUi.editorActorType),
			PrimitiveMeshKindName(gDebugUi.editorKind));
		ImGui::EndChild();

		ImGui::SameLine();
		ImGui::BeginChild("EditorInspector", ImVec2(inspectorWidth, 0.0f), true);
		ImGui::Text("Details / Inspector");
		ImGui::Separator();
		if (const DebugEditorEntityInfo* selected = FindEditorEntity(data, gDebugUi.editorSelectedEntityId)) {
			DrawSelectedEditorEntityInspector(data, *selected);
			ImGui::Spacing();
			ImGui::Text("Create New Actor");
			ImGui::Separator();
		}
		else {
			ImGui::TextDisabled("No selected actor. Select one in Outliner.");
			ImGui::Spacing();
			ImGui::Text("Create New Actor");
			ImGui::Separator();
		}
		ImGui::DragFloat3("Position", &gDebugUi.editorPosition.x, 0.05f, -100.0f, 100.0f, "%.2f");
		ImGui::DragFloat3("Scale", &gDebugUi.editorScale.x, 0.05f, 0.01f, 100.0f, "%.2f");
		const bool createFormUsesSourceObjMaterial =
			gDebugUi.editorActorType == DebugEditorActorType::ModelProp &&
			ModelAssetKindFromPath(gDebugUi.editorModelPath) == DebugEditorModelAssetKind::Obj;
		if (gDebugUi.editorActorType != DebugEditorActorType::GltfGirl &&
			gDebugUi.editorActorType != DebugEditorActorType::GltfMordred &&
			!createFormUsesSourceObjMaterial) {
			DrawRenderMaterialPresetCombo("Render material preset", gDebugUi.editorColor, gDebugUi.editorRoughness, gDebugUi.editorMetallic);
			ImGui::ColorEdit4("Color##CreateActor", &gDebugUi.editorColor.x);
			ImGui::SliderFloat("Roughness##CreateActor", &gDebugUi.editorRoughness, 0.02f, 1.0f, "%.2f");
			ImGui::SliderFloat("Metallic##CreateActor", &gDebugUi.editorMetallic, 0.0f, 1.0f, "%.2f");
			DrawPbrTextureSetEditor("CreateActorTextureSet", gDebugUi.editorColor, gDebugUi.editorRoughness, gDebugUi.editorMetallic,
				gDebugUi.editorBaseColorTexturePath, gDebugUi.editorNormalTexturePath,
				gDebugUi.editorRoughnessTexturePath, gDebugUi.editorMetallicTexturePath,
				gDebugUi.editorAoTexturePath, gDebugUi.editorEmissiveTexturePath);
			ImGui::DragFloat("Texture Tiling##CreateActor", &gDebugUi.editorTextureTiling, 0.05f, 0.05f, 64.0f, "%.2f");
			ImGui::TextDisabled("PBR+IBL by default. Texture set authoring stores Base/Normal/Roughness/Metallic/AO/Emissive.");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::Door) {
			ImGui::DragFloat3("Open Offset", &gDebugUi.editorOpenOffset.x, 0.05f, -20.0f, 20.0f, "%.2f");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::Portal) {
			ImGui::DragFloat3("Destination", &gDebugUi.editorDestination.x, 0.05f, -100.0f, 100.0f, "%.2f");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::MovingPlatform) {
			ImGui::DragFloat3("Motion Axis", &gDebugUi.editorPingPongAxis.x, 0.01f, -1.0f, 1.0f, "%.2f");
			ImGui::DragFloat("Motion Amplitude", &gDebugUi.editorPingPongAmplitude, 0.05f, 0.0f, 20.0f, "%.2f");
			ImGui::DragFloat("Motion Speed", &gDebugUi.editorPingPongSpeed, 0.05f, 0.0f, 10.0f, "%.2f");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::PointLight) {
			ImGui::Separator();
			ImGui::TextDisabled("Point Light");
			ImGui::Checkbox("Enabled##CreatePointLight", &gDebugUi.editorLightEnabled);
			ImGui::ColorEdit3("Light Color##CreatePointLight", &gDebugUi.editorLightColor.x);
			ImGui::DragFloat("Radius##CreatePointLight", &gDebugUi.editorLightRadius, 0.05f, 0.1f, 100.0f, "%.2f");
			ImGui::DragFloat("Intensity##CreatePointLight", &gDebugUi.editorLightIntensity, 0.25f, 0.0f, 500.0f, "%.1f");
			ImGui::Checkbox("Cast Shadows##CreatePointLight", &gDebugUi.editorLightCastShadows);
		}
		ImGui::Separator();
		ImGui::Checkbox("Add collider", &gDebugUi.editorAddCollider);
		if (gDebugUi.editorActorType == DebugEditorActorType::ModelProp &&
			ModelAssetKindFromPath(gDebugUi.editorModelPath) == DebugEditorModelAssetKind::Obj) {
			ImGui::TextDisabled("Static OBJ uses optimized compound box colliders when shape is Auto/Box.");
		}
		DrawPhysicsRoleCombo();
		DrawPhysicsMaterialCombo();
		ImGui::Checkbox("Dynamic body", &gDebugUi.editorDynamicBody);
		ImGui::SameLine();
		ImGui::Checkbox("Trigger", &gDebugUi.editorTrigger);
		NormalizeEditorPhysicsAuthoring(gDebugUi.editorRole, gDebugUi.editorTrigger, gDebugUi.editorDynamicBody);
		ImGui::Spacing();
		if (!gDebugUi.editorMode) {
			ImGui::TextDisabled("Enable Edit Mode before creating objects.");
		}
		if (ImGui::Button("Create Actor")) {
			if (gDebugUi.editorMode) {
				QueueEditorPrimitiveCreate();
			}
		}
		if (gDebugUi.editorCreateRequested) {
			ImGui::SameLine();
			ImGui::TextDisabled("queued");
		}
		ImGui::TextWrapped("Created editor actors are saved into the active .dxlevel document. Actor templates can be extended later with materials, scripts, and richer prefab ids.");
		ImGui::EndChild();

		ImGui::SameLine();
		ImGui::BeginChild("EditorOutliner", ImVec2(outlinerWidth, 0.0f), true);
		ImGui::Text("Outliner");
		ImGui::Separator();
		ImGui::Text("Editable actors: %zu", data.editorEntities.size());
		if (gDebugUi.editorSelectedEntityId != 0) {
			ImGui::SameLine();
			if (ImGui::SmallButton("Clear")) {
				SetEditorSelectionSingle(0);
			}
		}
		ImGui::Separator();
		for (const DebugEditorEntityInfo& entity : data.editorEntities) {
			char label[256] = {};
			const char* name = entity.name.empty() ? "<unnamed>" : entity.name.c_str();
			std::snprintf(label, sizeof(label), "#%u %s (%s%s)",
				entity.entityId,
				name,
				DebugEditorActorTypeName(entity.actorType),
				entity.editorOwned ? "" : " code");
			const bool selected = IsEditorEntityInSelection(entity.entityId);
			if (ImGui::Selectable(label, selected)) {
				if (ImGui::GetIO().KeyCtrl) {
					ToggleEditorSelection(entity.entityId);
				}
				else {
					SetEditorSelectionSingle(entity.entityId);
				}
			}
		}
		if (data.editorEntities.empty()) {
			ImGui::TextWrapped("Create an actor first. Runtime editor entities will appear here.");
		}
		ImGui::EndChild();
	}

	void DrawEditorLauncherPanel(const DebugUiFrameData& data) {
		ImGui::Text("Editor Mode");
		ImGui::Separator();
		bool editorMode = gDebugUi.editorMode;
		if (ImGui::Checkbox("Edit Mode (F2)", &editorMode)) {
			SetEditorModeEnabled(editorMode);
		}
		ImGui::SameLine();
		ImGui::TextDisabled(gDebugUi.editorMode ? "simulation paused for editing" : "game mode");
		ImGui::Text("Editable actors: %zu | selected #%u",
			data.editorEntities.size(),
			gDebugUi.editorSelectedEntityId);
		ImGui::Spacing();
		if (gDebugUi.editorMode) {
			if (ImGui::Button("Open Editor Toolbar")) {
				gDebugUi.editorWindowVisible = true;
			}
			ImGui::SameLine();
			ImGui::TextDisabled(gDebugUi.editorWindowVisible ? "window open" : "window closed");
		}
		else {
			ImGui::TextWrapped("Enable Edit Mode to open the standalone DX12 Editor Toolbar. Editing pauses gameplay/physics simulation so dynamic and moving objects can be repositioned safely.");
		}
		ImGui::Spacing();
		ImGui::BulletText("Left click: select runtime actor");
		ImGui::BulletText("Left drag gizmo axis/plane: constrained move");
		ImGui::BulletText("Left drag gizmo center or selected actor: view-plane move");
		ImGui::BulletText("Shift + center drag: adjust height");
		ImGui::BulletText("Right drag: free camera look");
		ImGui::BulletText("F: frame selected actor");
		ImGui::BulletText("F2 toggles edit mode; Ctrl+C/V/Z/Y handles copy, paste, undo, redo.");
		ImGui::Separator();
		ImGui::TextWrapped("Editor now uses a compact toolbar plus optional Add Actor, Inspector, and Outliner windows. Keep only the panels you need open so the scene view stays readable while placing objects.");
	}

	void DrawEditorCompactToolbar(const DebugUiFrameData& data) {
		SyncEditorSelectionWithData(data);
		bool editorMode = gDebugUi.editorMode;
		if (ImGui::Checkbox("Edit (F2)", &editorMode)) {
			SetEditorModeEnabled(editorMode);
		}
		ImGui::SameLine();
		ImGui::TextDisabled("actors %zu | selected #%u | level v%d%s",
			data.editorEntities.size(),
			gDebugUi.editorSelectedEntityId,
			data.editorLevelVersion,
			data.editorLevelDirty ? " *dirty" : "");
		if (gDebugUi.editorSelectedEntityIds.size() > 1) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(0.45f, 0.82f, 1.0f, 1.0f), "multi %zu", gDebugUi.editorSelectedEntityIds.size());
		}
		ImGui::Separator();

		if (ImGui::RadioButton("Move Q", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Move)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Move);
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Rotate R", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Rotate)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Rotate);
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Scale T", gDebugUi.editorGizmo.mode == DebugEditorGizmoMode::Scale)) {
			SetEditorGizmoMode(DebugEditorGizmoMode::Scale);
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("World", gDebugUi.editorGizmo.space == DebugEditorGizmoSpace::World)) {
			gDebugUi.editorGizmo.space = DebugEditorGizmoSpace::World;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Local", gDebugUi.editorGizmo.space == DebugEditorGizmoSpace::Local)) {
			gDebugUi.editorGizmo.space = DebugEditorGizmoSpace::Local;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Pivot", gDebugUi.editorGizmo.pivot == DebugEditorGizmoPivot::Primary)) {
			gDebugUi.editorGizmo.pivot = DebugEditorGizmoPivot::Primary;
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("Center", gDebugUi.editorGizmo.pivot == DebugEditorGizmoPivot::Center)) {
			gDebugUi.editorGizmo.pivot = DebugEditorGizmoPivot::Center;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("Snap");
		ImGui::SameLine();
		ImGui::Checkbox("P", &gDebugUi.editorGizmo.positionSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(48.0f);
		ImGui::DragFloat("##ToolbarPosSnap", &gDebugUi.editorGizmo.positionSnapSize, 0.05f, 0.01f, 100.0f, "%.2f");
		ImGui::SameLine();
		ImGui::Checkbox("R", &gDebugUi.editorGizmo.rotationSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(48.0f);
		ImGui::DragFloat("##ToolbarRotSnap", &gDebugUi.editorGizmo.rotationSnapDegrees, 0.5f, 0.1f, 180.0f, "%.0f");
		ImGui::SameLine();
		ImGui::Checkbox("S", &gDebugUi.editorGizmo.scaleSnap);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(48.0f);
		ImGui::DragFloat("##ToolbarScaleSnap", &gDebugUi.editorGizmo.scaleSnapStep, 0.01f, 0.01f, 10.0f, "%.2f");
		gDebugUi.editorGizmo.positionSnapSize = (std::max)(0.01f, gDebugUi.editorGizmo.positionSnapSize);
		gDebugUi.editorGizmo.rotationSnapDegrees = (std::max)(0.1f, gDebugUi.editorGizmo.rotationSnapDegrees);
		gDebugUi.editorGizmo.scaleSnapStep = (std::max)(0.01f, gDebugUi.editorGizmo.scaleSnapStep);

		ImGui::Separator();
		if (ImGui::Button("Add Actor")) {
			gDebugUi.editorPaletteVisible = !gDebugUi.editorPaletteVisible;
		}
		ImGui::SameLine();
		if (ImGui::Button("Inspector")) {
			gDebugUi.editorInspectorVisible = !gDebugUi.editorInspectorVisible;
		}
		ImGui::SameLine();
		if (ImGui::Button("Outliner")) {
			gDebugUi.editorOutlinerVisible = !gDebugUi.editorOutlinerVisible;
		}
		ImGui::SameLine();
		if (ImGui::Button("Assets")) {
			gDebugUi.editorAssetBrowserVisible = !gDebugUi.editorAssetBrowserVisible;
		}
		ImGui::SameLine();
		if (ImGui::Button("Validate")) {
			gDebugUi.editorValidationVisible = !gDebugUi.editorValidationVisible;
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(108.0f);
		ImGui::InputText("##ToolbarLevelName", gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName));
		if (data.editorLevelDirty) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.76f, 0.24f, 1.0f), "Unsaved");
		}
		ImGui::SameLine();
		if (ImGui::Button("New")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::NewLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Save")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SaveLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Load")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::LoadLevel);
		}
		ImGui::SameLine();
		if (ImGui::Button("Levels")) {
			gDebugUi.editorLevelBrowserVisible = !gDebugUi.editorLevelBrowserVisible;
			if (gDebugUi.editorLevelBrowserVisible) {
				RefreshEditorLevelFileList();
			}
		}

		const DebugEditorEntityInfo* selectedEntity = FindEditorEntity(data, gDebugUi.editorSelectedEntityId);
		const bool hasSelection = selectedEntity != nullptr;
		ImGui::Separator();
		if (!hasSelection) {
			ImGui::BeginDisabled();
		}
		if (ImGui::Button("Copy")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Copy);
		}
		ImGui::SameLine();
		if (ImGui::Button("Duplicate")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Duplicate);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Delete);
		}
		ImGui::SameLine();
		if (ImGui::Button("Frame")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
		}
		ImGui::SameLine();
		if (ImGui::Button("Drop")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::DropToGround);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset R/S")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::ResetTransform);
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Prefab")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::SaveSelectionAsPrefab);
		}
		ImGui::SameLine();
		const bool canMakeParent = data.editorSelectedEntityCount >= 2 && selectedEntity && selectedEntity->editorOwned;
		if (!canMakeParent) {
			ImGui::BeginDisabled();
		}
		if (ImGui::Button("Parent")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::MakeParent);
		}
		if (!canMakeParent) {
			ImGui::EndDisabled();
		}
		ImGui::SameLine();
		if (ImGui::Button("Unparent")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::ClearParent);
		}
		ImGui::SameLine();
		if (ImGui::Button(selectedEntity && selectedEntity->locked ? "Unlock" : "Lock")) {
			if (selectedEntity) {
				DebugEditorEntityInfo updated = *selectedEntity;
				updated.locked = !updated.locked;
				QueueEditorEntityUpdate(updated, updated.position, updated.rotationEulerRadians, updated.scale, updated.color, updated.visible);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button(selectedEntity && !selectedEntity->visible ? "Show" : "Hide")) {
			if (selectedEntity) {
				DebugEditorEntityInfo updated = *selectedEntity;
				QueueEditorEntityUpdate(updated, updated.position, updated.rotationEulerRadians, updated.scale, updated.color, !updated.visible);
			}
		}
		if (!hasSelection) {
			ImGui::EndDisabled();
		}
		ImGui::SameLine();
		if (ImGui::Button("Paste")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Paste);
		}
		ImGui::SameLine();
		if (ImGui::Button("Undo")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Undo);
		}
		ImGui::SameLine();
		if (ImGui::Button("Redo")) {
			QueueEditorEditCommand(DebugEditorEditCommandKind::Redo);
		}
		if (GetDebugRuntimeSettings().showAdvancedDebugUi) {
			ImGui::SameLine();
			if (ImGui::Button("Legacy Panel")) {
				gDebugUi.editorLegacyPanelVisible = !gDebugUi.editorLegacyPanelVisible;
			}
		}
		ImGui::TextDisabled("Scene stays visible. Open Add/Inspector/Outliner only when needed. Parent uses the primary selected actor as the new parent.");
	}

	void DrawEditorCreateActorWindow(const DebugUiFrameData& data) {
		LoadEditorPrefabFileTemplates();
		LoadEditorModelFileTemplates();
		ImGui::Text("Place Actors");
		ImGui::SameLine();
		ImGui::TextDisabled("file prefabs %zu | models %zu", gEditorPrefabFileTemplates.size(), gEditorModelFileTemplates.size());
		ImGui::SameLine();
		if (ImGui::SmallButton("Reload Prefabs")) {
			LoadEditorPrefabFileTemplates(true);
			LoadEditorModelFileTemplates(true);
		}
		ImGui::Separator();
		if (ImGui::BeginTabBar("EditorAddActorTabs")) {
			if (ImGui::BeginTabItem("Primitives")) {
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Primitive, &data);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Physics")) {
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Physics, &data);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Gameplay")) {
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Gameplay, &data);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Characters")) {
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Character, &data);
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Display, &data);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Models")) {
				DrawEditorActorTemplateCategory(DebugEditorPrefabCategory::Model, &data);
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::Separator();
		ImGui::TextDisabled("Selected prefab: %s", gDebugUi.editorPrefabId.empty() ? "<legacy>" : gDebugUi.editorPrefabId.c_str());
		ImGui::TextDisabled("Actor: %s / %s",
			DebugEditorActorTypeName(gDebugUi.editorActorType),
			PrimitiveMeshKindName(gDebugUi.editorKind));
		ImGui::DragFloat3("Position", &gDebugUi.editorPosition.x, 0.05f, -100.0f, 100.0f, "%.2f");
		ImGui::DragFloat3("Scale", &gDebugUi.editorScale.x, 0.05f, 0.01f, 100.0f, "%.2f");
		const bool createFormUsesSourceObjMaterial =
			gDebugUi.editorActorType == DebugEditorActorType::ModelProp &&
			ModelAssetKindFromPath(gDebugUi.editorModelPath) == DebugEditorModelAssetKind::Obj;
		if (gDebugUi.editorActorType != DebugEditorActorType::GltfGirl &&
			gDebugUi.editorActorType != DebugEditorActorType::GltfMordred &&
			!createFormUsesSourceObjMaterial) {
			DrawRenderMaterialPresetCombo("Render material preset", gDebugUi.editorColor, gDebugUi.editorRoughness, gDebugUi.editorMetallic);
			ImGui::ColorEdit4("Color##PaletteCreate", &gDebugUi.editorColor.x);
			ImGui::SliderFloat("Roughness##PaletteCreate", &gDebugUi.editorRoughness, 0.02f, 1.0f, "%.2f");
			ImGui::SliderFloat("Metallic##PaletteCreate", &gDebugUi.editorMetallic, 0.0f, 1.0f, "%.2f");
			DrawPbrTextureSetEditor("PaletteCreateTextureSet", gDebugUi.editorColor, gDebugUi.editorRoughness, gDebugUi.editorMetallic,
				gDebugUi.editorBaseColorTexturePath, gDebugUi.editorNormalTexturePath,
				gDebugUi.editorRoughnessTexturePath, gDebugUi.editorMetallicTexturePath,
				gDebugUi.editorAoTexturePath, gDebugUi.editorEmissiveTexturePath);
			ImGui::DragFloat("Texture Tiling##PaletteCreate", &gDebugUi.editorTextureTiling, 0.05f, 0.05f, 64.0f, "%.2f");
			ImGui::TextDisabled("PBR+IBL by default. Texture set authoring stores Base/Normal/Roughness/Metallic/AO/Emissive.");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::ModelProp) {
			if (ImGui::SmallButton("Open Asset Browser")) {
				gDebugUi.editorAssetBrowserVisible = true;
				gDebugUi.editorWindowVisible = true;
			}
			ImGui::TextWrapped("Model: %s", gDebugUi.editorModelPath.empty() ? "<missing>" : gDebugUi.editorModelPath.c_str());
			const DebugEditorModelAssetInfo* selectedModelInfo = gDebugUi.editorModelPath.empty()
				? nullptr
				: FindRuntimeModelAssetInfo(data, gDebugUi.editorModelPath);
			DrawModelAssetRuntimeSummary(selectedModelInfo, gDebugUi.editorModelPath);
			if (createFormUsesSourceObjMaterial) {
				ImGui::TextDisabled("OBJ create uses source mtllib/usemtl/newmtl map_* materials by default; edit placed actors to override.");
			}
			else {
				ImGui::TextDisabled("Same modelPath instances share loaded glTF/OBJ mesh and material cache.");
			}
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::Door) {
			ImGui::DragFloat3("Open Offset", &gDebugUi.editorOpenOffset.x, 0.05f, -20.0f, 20.0f, "%.2f");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::Portal) {
			ImGui::DragFloat3("Destination", &gDebugUi.editorDestination.x, 0.05f, -100.0f, 100.0f, "%.2f");
		}
		if (gDebugUi.editorActorType == DebugEditorActorType::MovingPlatform) {
			ImGui::DragFloat3("Motion Axis", &gDebugUi.editorPingPongAxis.x, 0.01f, -1.0f, 1.0f, "%.2f");
			ImGui::DragFloat("Motion Amplitude", &gDebugUi.editorPingPongAmplitude, 0.05f, 0.0f, 20.0f, "%.2f");
			ImGui::DragFloat("Motion Speed", &gDebugUi.editorPingPongSpeed, 0.05f, 0.0f, 10.0f, "%.2f");
		}
		ImGui::Separator();
		ImGui::Checkbox("Add collider", &gDebugUi.editorAddCollider);
		if (gDebugUi.editorAddCollider) {
			DrawColliderShapeComboValue("Collider shape", &gDebugUi.editorColliderShape);
			if (gDebugUi.editorActorType == DebugEditorActorType::ModelProp) {
				ImGui::TextDisabled("Box/Sphere/Capsule are auto-fitted from the model local bounds.");
				if (ModelAssetKindFromPath(gDebugUi.editorModelPath) == DebugEditorModelAssetKind::Obj) {
					ImGui::TextWrapped("OBJ multi-collider: choose Box, create the actor, then select it and open Inspector -> OBJ Multi Collider / Parts.");
				}
			}
			DrawPhysicsRoleCombo();
			DrawPhysicsMaterialCombo();
			ImGui::Checkbox("Dynamic body", &gDebugUi.editorDynamicBody);
			ImGui::SameLine();
			ImGui::Checkbox("Trigger", &gDebugUi.editorTrigger);
			NormalizeEditorPhysicsAuthoring(gDebugUi.editorRole, gDebugUi.editorTrigger, gDebugUi.editorDynamicBody);
		}
		if (ImGui::Button("Create Actor")) {
			if (gDebugUi.editorMode) {
				QueueEditorPrimitiveCreate();
			}
		}
		if (gDebugUi.editorCreateRequested) {
			ImGui::SameLine();
			ImGui::TextDisabled("queued");
		}
	}

	void DrawEditorLevelBrowserWindow() {
		ImGui::Text("Level Browser");
		ImGui::Separator();
		ImGui::TextDisabled("Folder: Res/Levels/*.dxlevel");
		ImGui::SetNextItemWidth(180.0f);
		ImGui::InputText("Current", gDebugUi.editorLevelName, sizeof(gDebugUi.editorLevelName));
		ImGui::SameLine();
		if (ImGui::Button("Refresh")) {
			RefreshEditorLevelFileList();
		}
		if (ImGui::Button("Save Current")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::SaveLevel);
			RefreshEditorLevelFileList();
		}
		ImGui::SameLine();
		if (ImGui::Button("New Empty")) {
			QueueEditorLevelCommand(DebugEditorLevelCommandKind::NewLevel);
			RefreshEditorLevelFileList();
		}
		ImGui::Separator();
		if (gDebugUi.editorLevelFiles.empty()) {
			ImGui::TextWrapped("No .dxlevel files found yet. Save the current level to create one.");
			return;
		}
		for (const std::string& levelName : gDebugUi.editorLevelFiles) {
			const bool selected = levelName == gDebugUi.editorLevelName;
			if (ImGui::Selectable(levelName.c_str(), selected)) {
				SelectEditorLevelName(levelName);
				QueueEditorLevelCommand(DebugEditorLevelCommandKind::SwitchLevel);
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("Load Res/Levels/%s.dxlevel", levelName.c_str());
			}
		}
	}

	bool EditorModelRuntimeMatchesFilter(const DebugEditorActorTemplateDesc& desc, const DebugEditorModelAssetInfo* info, bool showOnlyLoaded) {
		if (showOnlyLoaded && (!info || !info->runtimeLoaded)) {
			return false;
		}
		return EditorModelTemplateMatchesFilter(desc);
	}

	void DrawEditorAssetBrowserWindow(const DebugUiFrameData& data) {
		LoadEditorModelFileTemplates();
		size_t loadedCount = 0;
		size_t objCount = 0;
		size_t gltfCount = 0;
		size_t instanceCount = 0;
		for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
			const DebugEditorModelAssetKind kind = ModelAssetKindFromPath(desc.modelPath);
			if (kind == DebugEditorModelAssetKind::Obj) {
				++objCount;
			}
			else if (kind == DebugEditorModelAssetKind::Gltf) {
				++gltfCount;
			}
			if (const DebugEditorModelAssetInfo* info = FindRuntimeModelAssetInfo(data, desc.modelPath)) {
				if (info->runtimeLoaded) {
					++loadedCount;
				}
				instanceCount += info->instanceCount;
			}
		}
		ImGui::Text("Model Assets");
		ImGui::SameLine();
		ImGui::TextDisabled("templates %zu | loaded %zu | glTF %zu | OBJ %zu | instances %zu",
			gEditorModelFileTemplates.size(),
			loadedCount,
			gltfCount,
			objCount,
			instanceCount);
		ImGui::Separator();
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##EditorAssetSearch", "Search model name/path...", gDebugUi.editorModelSearch, sizeof(gDebugUi.editorModelSearch));
		static bool sShowOnlyRuntimeLoaded = false;
		ImGui::Checkbox("Show loaded only", &sShowOnlyRuntimeLoaded);
		ImGui::SameLine();
		if (ImGui::SmallButton("Reload Models")) {
			LoadEditorModelFileTemplates(true);
		}
		ImGui::TextDisabled("Select an asset here to make it the current Add Actor model. Instances share mesh/texture by modelPath.");
		ImGui::Separator();
		const ImGuiTableFlags tableFlags =
			ImGuiTableFlags_RowBg |
			ImGuiTableFlags_BordersInnerV |
			ImGuiTableFlags_Resizable |
			ImGuiTableFlags_ScrollY;
		if (ImGui::BeginTable("EditorAssetBrowserTable", 5, tableFlags, ImVec2(0.0f, 260.0f))) {
			ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 52.0f);
			ImGui::TableSetupColumn("Asset", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Runtime", ImGuiTableColumnFlags_WidthFixed, 74.0f);
			ImGui::TableSetupColumn("Instances", ImGuiTableColumnFlags_WidthFixed, 64.0f);
			ImGui::TableSetupColumn("Material", ImGuiTableColumnFlags_WidthFixed, 96.0f);
			ImGui::TableHeadersRow();
			for (const DebugEditorActorTemplateDesc& desc : gEditorModelFileTemplates) {
				const DebugEditorModelAssetInfo* info = FindRuntimeModelAssetInfo(data, desc.modelPath);
				if (!EditorModelRuntimeMatchesFilter(desc, info, sShowOnlyRuntimeLoaded)) {
					continue;
				}
				const DebugEditorModelAssetKind kind = ModelAssetKindFromPath(desc.modelPath);
				ImGui::PushID(desc.prefabId.c_str());
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(DebugEditorModelAssetKindName(kind));
				ImGui::TableSetColumnIndex(1);
				const bool selected = gDebugUi.editorModelPath == desc.modelPath;
				if (ImGui::Selectable(desc.displayName.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
					ApplyEditorActorTemplate(desc);
				}
				if (ImGui::IsItemHovered()) {
					ImGui::SetTooltip("%s\n%s", desc.modelPath.c_str(), desc.description.c_str());
				}
				ImGui::TableSetColumnIndex(2);
				if (info && info->runtimeLoaded) {
					ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "loaded");
				}
				else {
					ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.24f, 1.0f), "missing");
				}
				ImGui::TableSetColumnIndex(3);
				ImGui::Text("%zu", info ? info->instanceCount : 0);
				ImGui::TableSetColumnIndex(4);
				if (kind == DebugEditorModelAssetKind::Obj) {
					const bool hasTexture = info && info->diffuseTexture;
					const bool hasKd = info && info->materialColor;
					ImGui::TextDisabled("%s%s",
						hasTexture ? "map_Kd" : "white",
						hasKd ? " + Kd" : "");
				}
				else {
					ImGui::TextDisabled("source");
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		ImGui::Separator();
		ImGui::Text("Selected Add Actor model");
		const DebugEditorModelAssetInfo* selectedInfo = gDebugUi.editorModelPath.empty()
			? nullptr
			: FindRuntimeModelAssetInfo(data, gDebugUi.editorModelPath);
		DrawModelAssetRuntimeSummary(selectedInfo, gDebugUi.editorModelPath);
		if (!gDebugUi.editorModelPath.empty()) {
			ImGui::TextDisabled("Create form will use: %s", gDebugUi.editorModelPath.c_str());
		}
	}

	void DrawEditorValidationWindow(const DebugUiFrameData& data) {
		int warningCount = 0;
		int errorCount = 0;
		for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
			if (diagnostic.severity == DebugEditorDiagnosticSeverity::Error) {
				++errorCount;
			}
			else if (diagnostic.severity == DebugEditorDiagnosticSeverity::Warning) {
				++warningCount;
			}
		}

		ImGui::Text("Level v%d | objects %zu%s | diagnostics %zu",
			data.editorLevelVersion,
			data.editorLevelObjectCount,
			data.editorLevelDirty ? " | dirty" : "",
			data.editorDiagnostics.size());
		ImGui::Separator();
		if (warningCount == 0 && errorCount == 0) {
			ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "No validation issues found.");
			ImGui::TextDisabled("Validation checks scene authoring, physics semantics, model loading, and common gameplay setup gaps.");
		}
		else {
			ImGui::Text("Summary: %d errors, %d warnings", errorCount, warningCount);
			ImGui::SameLine();
			if (ImGui::SmallButton("Frame First Issue")) {
				for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
					if (diagnostic.entityId != 0) {
						SetEditorSelectionSingle(diagnostic.entityId);
						ExpandEditorOutlinerToEntity(data, diagnostic.entityId);
						QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
						break;
					}
				}
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("Frame First Error")) {
				for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
					if (diagnostic.entityId != 0 && diagnostic.severity == DebugEditorDiagnosticSeverity::Error) {
						SetEditorSelectionSingle(diagnostic.entityId);
						ExpandEditorOutlinerToEntity(data, diagnostic.entityId);
						QueueEditorEditCommand(DebugEditorEditCommandKind::FrameSelected);
						break;
					}
				}
			}
			ImGui::TextDisabled("Click an entity issue to select and frame it. Highlighted issues are also drawn in the scene.");
			ImGui::Separator();
			if (ImGui::BeginChild("##editor_validation_issue_list", ImVec2(0.0f, 0.0f), true)) {
				int index = 0;
				for (const DebugEditorDiagnosticInfo& diagnostic : data.editorDiagnostics) {
					DrawEditorDiagnosticSelectable(data, diagnostic, index);
					++index;
					if (index < static_cast<int>(data.editorDiagnostics.size())) {
						ImGui::Separator();
					}
				}
			}
			ImGui::EndChild();
		}
	}

	void DrawEditorInspectorWindow(const DebugUiFrameData& data) {
		if (const DebugEditorEntityInfo* selected = FindEditorEntity(data, gDebugUi.editorSelectedEntityId)) {
			DrawSelectedEditorEntityInspector(data, *selected);
		}
		else {
			ImGui::TextDisabled("No selected actor.");
			ImGui::TextWrapped("Click an actor in the scene or select one from Outliner.");
		}
	}

	bool EditorEntityMatchesOutlinerFilter(const DebugEditorEntityInfo& entity) {
		if (!gDebugUi.editorOutlinerShowCodeActors && !entity.editorOwned) {
			return false;
		}
		if (gDebugUi.editorOutlinerSearch[0] == '\0') {
			return true;
		}
		const std::string needle = gDebugUi.editorOutlinerSearch;
		const std::string idText = "#" + std::to_string(entity.entityId);
		return entity.name.find(needle) != std::string::npos ||
			entity.prefabId.find(needle) != std::string::npos ||
			idText.find(needle) != std::string::npos ||
			std::string(DebugEditorActorTypeName(entity.actorType)).find(needle) != std::string::npos;
	}

	const char* EditorDiagnosticBadge(const DebugEditorEntityInfo& entity) {
		if (entity.diagnosticErrorCount > 0) {
			return "[!]";
		}
		if (entity.diagnosticWarningCount > 0) {
			return "[?]";
		}
		return "";
	}

	bool PushEditorDiagnosticRowColor(const DebugEditorEntityInfo& entity) {
		if (entity.diagnosticErrorCount > 0) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.36f, 0.28f, 1.0f));
			return true;
		}
		if (entity.diagnosticWarningCount > 0) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.28f, 1.0f));
			return true;
		}
		if (!entity.visible) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.62f, 0.64f, 1.0f));
			return true;
		}
		return false;
	}

	const char* kEditorOutlinerDragPayload = "DX12_EDITOR_ENTITY";

	void DrawEditorOutlinerDragDropPayload(const DebugEditorEntityInfo& entity, bool allowDropTarget) {
		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
			const uint32_t payloadEntityId = entity.entityId;
			ImGui::SetDragDropPayload(kEditorOutlinerDragPayload, &payloadEntityId, sizeof(payloadEntityId));
			ImGui::Text("Reparent #%u %s", entity.entityId, entity.name.empty() ? "<unnamed>" : entity.name.c_str());
			ImGui::EndDragDropSource();
		}
		if (!allowDropTarget) {
			return;
		}
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kEditorOutlinerDragPayload)) {
				if (payload->DataSize == sizeof(uint32_t)) {
					uint32_t childEntityId = 0;
					std::memcpy(&childEntityId, payload->Data, sizeof(childEntityId));
					if (childEntityId != 0 && childEntityId != entity.entityId) {
						QueueEditorParentCommand(DebugEditorEditCommandKind::MakeParent, childEntityId, entity.entityId);
					}
				}
			}
			ImGui::EndDragDropTarget();
		}
	}

	bool DrawEditorOutlinerEntityRow(const DebugEditorEntityInfo& entity) {
		char label[320] = {};
		const char* name = entity.name.empty() ? "<unnamed>" : entity.name.c_str();
		std::snprintf(label, sizeof(label), "#%u %s%s%s %s (%s%s%s)",
			entity.entityId,
			EditorDiagnosticBadge(entity),
			entity.locked ? "[L]" : "",
			entity.visible ? "" : "[H]",
			name,
			DebugEditorActorTypeName(entity.actorType),
			entity.editorOwned ? "" : " code",
			entity.childCount > 0 ? " +children" : "");
		const bool selected = IsEditorEntityInSelection(entity.entityId);
		const bool pushedColor = PushEditorDiagnosticRowColor(entity);
		const bool clicked = ImGui::Selectable(label, selected);
		if (pushedColor) {
			ImGui::PopStyleColor();
		}
		if (clicked) {
			if (ImGui::GetIO().KeyCtrl) {
				ToggleEditorSelection(entity.entityId);
			}
			else {
				SetEditorSelectionSingle(entity.entityId);
			}
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s%s%s\n%sWarnings: %zu  Errors: %zu\nPrefab: %s\nRole: %s",
				entity.locked ? "Locked\n" : "",
				entity.visible ? "" : "Hidden\n",
				entity.editorOwned ? "Editor actor" : "Runtime/code actor",
				(entity.diagnosticWarningCount || entity.diagnosticErrorCount) ? "Diagnostics active\n" : "",
				entity.diagnosticWarningCount,
				entity.diagnosticErrorCount,
				entity.prefabId.empty() ? "<none>" : entity.prefabId.c_str(),
				PhysicsColliderRoleName(entity.role));
		}
		DrawEditorOutlinerDragDropPayload(entity, entity.editorOwned);
		return clicked;
	}

	bool EditorOutlinerHasVisibleMatchRecursive(const DebugUiFrameData& data, const DebugEditorEntityInfo& entity, int depth) {
		if (depth > 32) {
			return false;
		}
		if (EditorEntityMatchesOutlinerFilter(entity)) {
			return true;
		}
		for (const DebugEditorEntityInfo& child : data.editorEntities) {
			if (child.parentEntityId == entity.entityId &&
				EditorOutlinerHasVisibleMatchRecursive(data, child, depth + 1)) {
				return true;
			}
		}
		return false;
	}

	bool EditorOutlinerHasDrawableChildren(const DebugUiFrameData& data, const DebugEditorEntityInfo& entity, int depth) {
		if (depth > 32) {
			return false;
		}
		for (const DebugEditorEntityInfo& child : data.editorEntities) {
			if (child.parentEntityId == entity.entityId &&
				EditorOutlinerHasVisibleMatchRecursive(data, child, depth + 1)) {
				return true;
			}
		}
		return false;
	}

	void DrawEditorOutlinerEntityTreeNode(const DebugUiFrameData& data, const DebugEditorEntityInfo& entity, size_t& visibleRows, int depth = 0) {
		if (!EditorOutlinerHasVisibleMatchRecursive(data, entity, depth)) {
			return;
		}
		++visibleRows;
		const bool hasDrawableChildren = EditorOutlinerHasDrawableChildren(data, entity, depth);
		const bool selected = IsEditorEntityInSelection(entity.entityId);
		char label[360] = {};
		const char* name = entity.name.empty() ? "<unnamed>" : entity.name.c_str();
		std::snprintf(label, sizeof(label), "#%u %s%s%s %s (%s%s)",
			entity.entityId,
			EditorDiagnosticBadge(entity),
			entity.locked ? "[L]" : "",
			entity.visible ? "" : "[H]",
			name,
			DebugEditorActorTypeName(entity.actorType),
			entity.editorOwned ? "" : " code");
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (selected) {
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		if (!hasDrawableChildren) {
			flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}
		const bool pushedColor = PushEditorDiagnosticRowColor(entity);
		if (ConsumeEditorOutlinerExpandRequest(entity.entityId)) {
			ImGui::SetNextItemOpen(true, ImGuiCond_Always);
		}
		const bool open = ImGui::TreeNodeEx(label, flags);
		if (pushedColor) {
			ImGui::PopStyleColor();
		}
		if (ImGui::IsItemClicked()) {
			if (ImGui::GetIO().KeyCtrl) {
				ToggleEditorSelection(entity.entityId);
			}
			else {
				SetEditorSelectionSingle(entity.entityId);
			}
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s%s%s\n%sWarnings: %zu  Errors: %zu\nPrefab: %s\nParent: #%u\nChildren: %zu\nRole: %s",
				entity.locked ? "Locked\n" : "",
				entity.visible ? "" : "Hidden\n",
				entity.editorOwned ? "Editor actor" : "Runtime/code actor",
				(entity.diagnosticWarningCount || entity.diagnosticErrorCount) ? "Diagnostics active\n" : "",
				entity.diagnosticWarningCount,
				entity.diagnosticErrorCount,
				entity.prefabId.empty() ? "<none>" : entity.prefabId.c_str(),
				entity.parentEntityId,
				entity.childCount,
				PhysicsColliderRoleName(entity.role));
		}
		if (hasDrawableChildren && open) {
			DrawEditorOutlinerDragDropPayload(entity, entity.editorOwned);
			for (const DebugEditorEntityInfo& child : data.editorEntities) {
				if (child.parentEntityId == entity.entityId) {
					DrawEditorOutlinerEntityTreeNode(data, child, visibleRows, depth + 1);
				}
			}
			ImGui::TreePop();
		}
		else {
			DrawEditorOutlinerDragDropPayload(entity, entity.editorOwned);
		}
	}

	void DrawEditorOutlinerWindow(const DebugUiFrameData& data) {
		SyncEditorSelectionWithData(data);
		ImGui::Text("Editable actors: %zu", data.editorEntities.size());
		if (!gDebugUi.editorSelectedEntityIds.empty()) {
			ImGui::SameLine();
			ImGui::TextDisabled("selected %zu", gDebugUi.editorSelectedEntityIds.size());
		}
		if (gDebugUi.editorSelectedEntityId != 0) {
			ImGui::SameLine();
			if (ImGui::SmallButton("Clear")) {
				SetEditorSelectionSingle(0);
			}
		}
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##EditorOutlinerSearch", gDebugUi.editorOutlinerSearch, sizeof(gDebugUi.editorOutlinerSearch));
		ImGui::Checkbox("Group by type (flat)", &gDebugUi.editorOutlinerGroupByType);
		ImGui::SameLine();
		ImGui::Checkbox("Show code actors", &gDebugUi.editorOutlinerShowCodeActors);
		ImGui::TextDisabled("[L] locked, [H] hidden. Tree mode shows runtime parent-child hierarchy.");
		ImGui::Separator();
		if (!gDebugUi.editorOutlinerGroupByType) {
			ImGui::Button("Drop here to unparent", ImVec2(-1.0f, 0.0f));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kEditorOutlinerDragPayload)) {
					if (payload->DataSize == sizeof(uint32_t)) {
						uint32_t childEntityId = 0;
						std::memcpy(&childEntityId, payload->Data, sizeof(childEntityId));
						if (childEntityId != 0) {
							QueueEditorParentCommand(DebugEditorEditCommandKind::ClearParent, childEntityId, 0);
						}
					}
				}
				ImGui::EndDragDropTarget();
			}
		}
		size_t visibleRows = 0;
		if (gDebugUi.editorOutlinerGroupByType) {
			for (int typeIndex = 0; typeIndex < static_cast<int>(DebugEditorActorType::Count); ++typeIndex) {
				const DebugEditorActorType type = static_cast<DebugEditorActorType>(typeIndex);
				size_t groupCount = 0;
				for (const DebugEditorEntityInfo& entity : data.editorEntities) {
					if (entity.actorType == type && EditorEntityMatchesOutlinerFilter(entity)) {
						++groupCount;
					}
				}
				if (groupCount == 0) {
					continue;
				}
				char header[128] = {};
				std::snprintf(header, sizeof(header), "%s (%zu)", DebugEditorActorTypeName(type), groupCount);
				if (ImGui::TreeNodeEx(header, ImGuiTreeNodeFlags_DefaultOpen)) {
					for (const DebugEditorEntityInfo& entity : data.editorEntities) {
						if (entity.actorType == type && EditorEntityMatchesOutlinerFilter(entity)) {
							DrawEditorOutlinerEntityRow(entity);
							++visibleRows;
						}
					}
					ImGui::TreePop();
				}
				else {
					visibleRows += groupCount;
				}
			}
		}
		else {
			for (const DebugEditorEntityInfo& entity : data.editorEntities) {
				if (entity.parentEntityId == 0 || FindEditorEntity(data, entity.parentEntityId) == nullptr) {
					DrawEditorOutlinerEntityTreeNode(data, entity, visibleRows);
				}
			}
		}
		if (data.editorEntities.empty()) {
			ImGui::TextWrapped("Create an actor first. Runtime editor entities will appear here.");
		}
		else if (visibleRows == 0) {
			ImGui::TextWrapped("No actors match the current Outliner filter.");
		}
	}

	void DrawPrimitivePanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const PrimitiveRendererStats& stats = data.primitiveStats;
		ImGui::Text("PrimitiveRenderer: %s | ready %d",
			settings.primitiveRenderer ? "enabled" : "disabled",
			stats.ready ? 1 : 0);
		ImGui::Text("Submissions %zu | visible %zu | draws %zu | meshes %zu",
			stats.submissions,
			stats.visibleSubmissions,
			stats.drawCalls,
			stats.meshCount);
		const StaticWorldLayerStats& staticWorld = data.staticWorldStats;
		ImGui::Text("StaticWorldLayer: %s | built %d | instances %zu | chunks %zu | batches %zu",
			staticWorld.enabled ? "on" : "off",
			staticWorld.built ? 1 : 0,
			staticWorld.instances,
			staticWorld.chunks,
			staticWorld.batches);
		ImGui::Text("StaticWorld submit %.3f ms | build %.3f ms | scene submissions %zu | frustum culled %zu | batch draws~%zu",
			staticWorld.submitMs,
			staticWorld.buildMs,
			staticWorld.submissionsToRenderScene,
			staticWorld.frustumCulled,
			staticWorld.drawCalls);
		ImGui::Text("Instanced draws %zu | instanced items %zu | instance buffer %.1f KB",
			stats.instancedDrawCalls,
			stats.instancedItems,
			static_cast<float>(stats.instanceBufferBytes) / 1024.0f);
		ImGui::Text("Mesh vertices %zu | indices %zu | GPU %.1f KB",
			stats.vertexCount,
			stats.indexCount,
			static_cast<float>(stats.vertexBufferBytes + stats.indexBufferBytes) / 1024.0f);
		ImGui::Text("Model textures %zu | texture GPU %.1f KB | lighting default PBR+IBL",
			stats.modelTextureCount,
			static_cast<float>(stats.textureBytes) / 1024.0f);
		ImGui::Checkbox("Enable Primitive Renderer", &settings.primitiveRenderer);
		ImGui::SameLine();
		ImGui::Checkbox("Gameplay primitive props", &settings.gameplayPrimitiveProps);
		ImGui::Checkbox("Primitive/model instancing", &settings.primitiveInstancing);
		ImGui::Checkbox("Primitive debug log", &settings.primitiveDebugLog);
		ImGui::Separator();
		ImGui::Text("Runtime spawn near player/camera");
		if (ImGui::Button("Spawn Cube")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Cube);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Sphere")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Sphere);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Capsule")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Capsule);
		}
		if (ImGui::Button("Spawn Cylinder")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Cylinder);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Cone")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Cone);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Plane")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Plane);
		}
		if (ImGui::Button("Spawn Wedge")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Wedge);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Pyramid")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Pyramid);
		}
		ImGui::SameLine();
		if (ImGui::Button("Spawn Octahedron")) {
			RequestPrimitiveSpawn(PrimitiveMeshKind::Octahedron);
		}
		if (gDebugUi.primitiveSpawnRequested) {
			ImGui::TextDisabled("Queued: %s", PrimitiveMeshKindName(gDebugUi.primitiveSpawnKind));
		}
		ImGui::TextWrapped("These spawn buttons are debug-only runtime helpers. They do not save level data yet.");
	}

	void DrawPostProcessPanel() {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		ImGui::Text("PostFX / Color Grading");
		const char* lookProfiles[] = { "DebugNeutral", "Natural", "Cinematic", "Contrast", "Studio" };
		int lookProfileIndex = (std::max)(0, (std::min)(static_cast<int>(settings.postLookProfile), 4));
		if (ImGui::Combo("Look Profile", &lookProfileIndex, lookProfiles, _countof(lookProfiles))) {
			ApplyPostLookProfile(static_cast<PostLookProfile>(lookProfileIndex));
		}
		ImGui::Checkbox("Bloom", &settings.postBloomEnabled);
		ImGui::SameLine();
		ImGui::Checkbox("Pyramid", &settings.postBloomPyramid);
		ImGui::SameLine();
		if (settings.postLookProfile == PostLookProfile::Studio) {
			ImGui::TextUnformatted("PBR Neutral / sRGB");
			ImGui::SliderFloat("Exposure compensation", &settings.postStudioExposureEV, -4.0f, 4.0f, "%.2f EV");
			ImGui::SliderFloat("White balance", &settings.postStudioWhiteBalanceKelvin, 4000.0f, 10000.0f, "%.0f K");
		} else {
			ImGui::Checkbox("ACES tonemap", &settings.postToneAces);
		}
		ImGui::DragFloat("Exposure", &settings.postToneExposure, 0.01f, 0.01f, 16.0f, "%.2f");
		ImGui::DragFloat("Bloom threshold", &settings.postBloomThreshold, 0.01f, 0.0f, 64.0f, "%.2f");
		ImGui::DragFloat("Bloom soft knee", &settings.postBloomSoftKnee, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Bloom strength", &settings.postBloomStrength, 0.01f, 0.0f, 16.0f, "%.2f");
		ImGui::DragFloat("Bloom radius", &settings.postBloomRadius, 0.05f, 0.1f, 8.0f, "%.2f");
		ImGui::SliderInt("Bloom quality", &settings.postBloomQuality, 0, 3);
		ImGui::Separator();
		ImGui::DragFloat("Contrast", &settings.postColorContrast, 0.01f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Saturation", &settings.postColorSaturation, 0.01f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Vibrance", &settings.postColorVibrance, 0.01f, -1.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Black point", &settings.postColorBlackPoint, 0.001f, 0.0f, 0.5f, "%.3f");
		ImGui::DragFloat("Output gamma", &settings.postOutputGamma, 0.01f, 0.5f, 4.0f, "%.2f");
		settings.postToneExposure = (std::max)(0.01f, (std::min)(settings.postToneExposure, 16.0f));
		settings.postBloomThreshold = (std::max)(0.0f, (std::min)(settings.postBloomThreshold, 64.0f));
		settings.postBloomSoftKnee = (std::max)(0.0f, (std::min)(settings.postBloomSoftKnee, 1.0f));
		settings.postBloomStrength = (std::max)(0.0f, (std::min)(settings.postBloomStrength, 16.0f));
		settings.postBloomRadius = (std::max)(0.1f, (std::min)(settings.postBloomRadius, 8.0f));
		settings.postBloomQuality = (std::max)(0, (std::min)(settings.postBloomQuality, 3));
		settings.postColorContrast = (std::max)(0.0f, (std::min)(settings.postColorContrast, 4.0f));
		settings.postColorSaturation = (std::max)(0.0f, (std::min)(settings.postColorSaturation, 4.0f));
		settings.postColorVibrance = (std::max)(-1.0f, (std::min)(settings.postColorVibrance, 1.0f));
		settings.postColorBlackPoint = (std::max)(0.0f, (std::min)(settings.postColorBlackPoint, 0.5f));
		settings.postOutputGamma = (std::max)(0.5f, (std::min)(settings.postOutputGamma, 4.0f));
		ImGui::TextDisabled("Natural uses a UE-like filmic baseline. Pyramid bloom replaces the old sparse ring bloom to avoid grainy glare.");
	}

	void DrawEnvironmentLightingPanel() {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		ImGui::Text("Environment Lighting / Reflection V1");
		ImGui::Checkbox("Reflection probes", &settings.reflectionProbes);
		ImGui::SameLine();
		ImGui::Checkbox("Box projection", &settings.reflectionBoxProjection);
		ImGui::DragFloat("Skylight diffuse", &settings.skylightDiffuseScale, 0.01f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Skylight specular", &settings.skylightSpecularScale, 0.01f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Specular occlusion", &settings.envSpecularOcclusionStrength, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Shadow occludes IBL", &settings.envShadowOcclusionStrength, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Probe intensity", &settings.reflectionProbeIntensity, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat3("Probe center", &settings.reflectionProbeCenterX, 0.10f, -1000.0f, 1000.0f, "%.2f");
		ImGui::DragFloat3("Probe extents", &settings.reflectionProbeExtentX, 0.10f, 0.10f, 1000.0f, "%.2f");
		settings.skylightDiffuseScale = (std::max)(0.0f, (std::min)(settings.skylightDiffuseScale, 4.0f));
		settings.skylightSpecularScale = (std::max)(0.0f, (std::min)(settings.skylightSpecularScale, 4.0f));
		settings.envSpecularOcclusionStrength = (std::max)(0.0f, (std::min)(settings.envSpecularOcclusionStrength, 1.0f));
		settings.envShadowOcclusionStrength = (std::max)(0.0f, (std::min)(settings.envShadowOcclusionStrength, 1.0f));
		settings.reflectionProbeIntensity = (std::max)(0.0f, (std::min)(settings.reflectionProbeIntensity, 1.0f));
		settings.reflectionProbeExtentX = (std::max)(0.10f, settings.reflectionProbeExtentX);
		settings.reflectionProbeExtentY = (std::max)(0.10f, settings.reflectionProbeExtentY);
		settings.reflectionProbeExtentZ = (std::max)(0.10f, settings.reflectionProbeExtentZ);
		ImGui::TextDisabled("V1 uses the current IBL cubemap as probe payload, then applies local box projection and AO/specular occlusion. Offline cubemap bake and SSR are reserved as the next renderer phases.");
		ImGui::SeparatorText("Local Point Lights");
		ImGui::Checkbox("Enable point lights", &settings.pointLights);
		ImGui::SameLine();
		ImGui::Checkbox("Debug light volumes", &settings.pointLightDebug);
		ImGui::SameLine();
		ImGui::Checkbox("Camera test light", &settings.pointLightCameraTest);
		ImGui::Checkbox("VFX event lights", &settings.pointLightVfx);
		ImGui::SameLine();
		ImGui::DragFloat("VFX light intensity", &settings.pointLightVfxIntensityScale, 0.02f, 0.0f, 8.0f, "%.2f");
		settings.pointLightVfxIntensityScale = (std::max)(0.0f, (std::min)(settings.pointLightVfxIntensityScale, 8.0f));
		ImGui::DragInt("Authored light count", &settings.pointLightAuthorCount, 1.0f, 0, 3);
		settings.pointLightAuthorCount = (std::max)(0, (std::min)(settings.pointLightAuthorCount, 3));
		ImGui::DragFloat("Point light intensity scale", &settings.pointLightIntensityScale, 0.02f, 0.0f, 8.0f, "%.2f");
		settings.pointLightIntensityScale = (std::max)(0.0f, (std::min)(settings.pointLightIntensityScale, 8.0f));
		auto drawPointLightControls = [](const char* label, float position[3], float color[3], float& radius, float& intensity) {
			if (ImGui::TreeNode(label)) {
				ImGui::DragFloat3("Position", position, 0.10f, -1000.0f, 1000.0f, "%.2f");
				ImGui::ColorEdit3("Color", color, ImGuiColorEditFlags_Float);
				ImGui::DragFloat("Radius", &radius, 0.10f, 0.10f, 200.0f, "%.2f");
				ImGui::DragFloat("Intensity", &intensity, 0.25f, 0.0f, 500.0f, "%.2f");
				color[0] = (std::max)(0.0f, (std::min)(color[0], 8.0f));
				color[1] = (std::max)(0.0f, (std::min)(color[1], 8.0f));
				color[2] = (std::max)(0.0f, (std::min)(color[2], 8.0f));
				radius = (std::max)(0.10f, (std::min)(radius, 200.0f));
				intensity = (std::max)(0.0f, (std::min)(intensity, 500.0f));
				ImGui::TreePop();
			}
		};
		drawPointLightControls("Point Light 0 Warm", settings.pointLight0Position, settings.pointLight0Color, settings.pointLight0Radius, settings.pointLight0Intensity);
		drawPointLightControls("Point Light 1 Cool", settings.pointLight1Position, settings.pointLight1Color, settings.pointLight1Radius, settings.pointLight1Intensity);
		drawPointLightControls("Point Light 2 Mystic", settings.pointLight2Position, settings.pointLight2Color, settings.pointLight2Radius, settings.pointLight2Intensity);
		ImGui::TextDisabled("These runtime bridge lights share the same PBR point-light array as saved Editor PointLight actors and VFX event lights.");
	}

	void DrawShadowPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const ShadowRendererStats& stats = data.shadowStats;
		ImGui::Text("ShadowRenderer: %s | ready %d | resolution %u",
			settings.shadows ? "enabled" : "disabled",
			stats.ready ? 1 : 0,
			stats.resolution);
		ImGui::Text("Draws %zu | terrain %zu | foliage %zu | primitive/model %zu | staticPBR %zu | glTF %zu",
			stats.drawCalls,
			stats.terrainDrawCalls,
			stats.foliageDrawCalls,
			stats.primitiveDrawCalls,
			stats.staticPbrDrawCalls,
			stats.gltfDrawCalls);
		ImGui::Checkbox("Enable shadows", &settings.shadows);
		ImGui::SameLine();
		ImGui::Checkbox("PCF 3x3", &settings.shadowPcf);
		ImGui::SameLine();
		ImGui::Checkbox("Freeze light camera", &settings.shadowFreeze);
		ImGui::Checkbox("Terrain caster", &settings.shadowTerrain);
		ImGui::SameLine();
		ImGui::Checkbox("Foliage caster", &settings.shadowFoliage);
		ImGui::SameLine();
		ImGui::DragInt("Foliage cascades", &settings.shadowFoliageCascadeLimit, 1.0f, 0, 4);
		settings.shadowFoliageCascadeLimit = (std::max)(0, (std::min)(settings.shadowFoliageCascadeLimit, 4));
		ImGui::SameLine();
		ImGui::Checkbox("Terrain cull", &settings.shadowTerrainCulling);
		ImGui::SameLine();
		ImGui::Checkbox("Terrain LOD", &settings.shadowTerrainLod);
		ImGui::Checkbox("Skinned caster", &settings.shadowSkinned);
		ImGui::SameLine();
		ImGui::Checkbox("glTF alpha casters", &settings.shadowGltfAlphaCasters);
		ImGui::SameLine();
		ImGui::Checkbox("Caster culling", &settings.shadowCasterCulling);
		ImGui::SameLine();
		ImGui::Checkbox("Shadow debug", &settings.shadowDebug);
		ImGui::Checkbox("Indoor fixture DXR (Studio)", &settings.roomDxrShadows);
		ImGui::Checkbox("Cascade decimation", &settings.shadowCascadeDecimation);
		ImGui::SameLine();
		ImGui::DragInt("C1 interval", &settings.shadowCascadeInterval1, 1.0f, 1, 16);
		ImGui::SameLine();
		ImGui::DragInt("C2 interval", &settings.shadowCascadeInterval2, 1.0f, 1, 16);
		ImGui::SameLine();
		ImGui::DragInt("C3 interval", &settings.shadowCascadeInterval3, 1.0f, 1, 16);
		settings.shadowCascadeInterval1 = (std::max)(1, (std::min)(settings.shadowCascadeInterval1, 16));
		settings.shadowCascadeInterval2 = (std::max)(1, (std::min)(settings.shadowCascadeInterval2, 16));
		settings.shadowCascadeInterval3 = (std::max)(1, (std::min)(settings.shadowCascadeInterval3, 16));
		ImGui::Checkbox("Shadow map viewer", &settings.shadowViewer);
		ImGui::SameLine();
		ImGui::DragInt("Viewer cascade", &settings.shadowViewerCascade, 1.0f, 0, 3);
		settings.shadowViewerCascade = (std::max)(0, (std::min)(settings.shadowViewerCascade, 3));
		ImGui::DragFloat("Viewer contrast", &settings.shadowViewerContrast, 0.1f, 0.1f, 64.0f, "%.1f");
		settings.shadowViewerContrast = (std::max)(0.1f, (std::min)(settings.shadowViewerContrast, 64.0f));
		ImGui::DragInt("Resolution", &settings.shadowResolution, 128.0f, 512, 8192);
		ImGui::DragInt("Cascades", &settings.shadowCascades, 1.0f, 1, 4);
		ImGui::DragInt("Skinned cascade limit", &settings.shadowSkinnedCascadeLimit, 1.0f, 0, 4);
		ImGui::DragFloat("Distance", &settings.shadowDistance, 1.0f, 8.0f, 1000.0f, "%.1f");
		ImGui::DragInt("Depth Bias", &settings.shadowDepthBias, 10.0f, 0, 100000);
		ImGui::DragFloat("Slope Bias", &settings.shadowSlopeScaledDepthBias, 0.05f, 0.0f, 16.0f, "%.2f");
		ImGui::DragFloat("Receiver Bias", &settings.shadowReceiverDepthBias, 0.0001f, 0.0f, 0.05f, "%.5f");
		ImGui::SliderFloat("Strength", &settings.shadowStrength, 0.0f, 1.0f, "%.2f");
		ImGui::Text("Cascades active: %u | splits %.1f / %.1f / %.1f / %.1f",
			stats.cascadeCount,
			stats.cascadeSplits[0],
			stats.cascadeSplits[1],
			stats.cascadeSplits[2],
			stats.cascadeSplits[3]);
		ImGui::Text("Texel world size: %.3f / %.3f / %.3f / %.3f",
			stats.cascadeTexelWorldSize[0],
			stats.cascadeTexelWorldSize[1],
			stats.cascadeTexelWorldSize[2],
			stats.cascadeTexelWorldSize[3]);
		ImGui::Text("Caster culling: %s | tested %zu | rejected %zu",
			stats.casterCulling ? "on" : "off",
			stats.casterCullCandidates,
			stats.casterCullRejected);
		if (ImGui::BeginTable("ShadowCascadeStats", 10, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			ImGui::TableSetupColumn("C");
			ImGui::TableSetupColumn("Upd");
			ImGui::TableSetupColumn("Age");
			ImGui::TableSetupColumn("CPU ms");
			ImGui::TableSetupColumn("Draws");
			ImGui::TableSetupColumn("Ter");
			ImGui::TableSetupColumn("Fol");
			ImGui::TableSetupColumn("Prim");
			ImGui::TableSetupColumn("PBR");
			ImGui::TableSetupColumn("glTF");
			ImGui::TableHeadersRow();
			for (uint32_t cascadeIndex = 0; cascadeIndex < stats.cascadeCount && cascadeIndex < kMaxShadowCascades; ++cascadeIndex) {
				const ShadowCascadeStats& cascade = stats.cascades[cascadeIndex];
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0); ImGui::Text("%u/%u", cascadeIndex, cascade.updateInterval);
				ImGui::TableSetColumnIndex(1); ImGui::Text("%s", cascade.updated ? "yes" : (cascade.valid ? "reuse" : "no"));
				ImGui::TableSetColumnIndex(2); ImGui::Text("%u", cascade.framesSinceUpdate);
				ImGui::TableSetColumnIndex(3); ImGui::Text("%.3f", cascade.cpuRecordMs);
				ImGui::TableSetColumnIndex(4); ImGui::Text("%zu", cascade.drawCalls);
				ImGui::TableSetColumnIndex(5); ImGui::Text("%zu", cascade.terrainDrawCalls);
				ImGui::TableSetColumnIndex(6); ImGui::Text("%zu", cascade.foliageDrawCalls);
				ImGui::TableSetColumnIndex(7); ImGui::Text("%zu", cascade.primitiveDrawCalls);
				ImGui::TableSetColumnIndex(8); ImGui::Text("%zu", cascade.staticPbrDrawCalls);
				ImGui::TableSetColumnIndex(9); ImGui::Text("%zu", cascade.gltfDrawCalls);
			}
			ImGui::EndTable();
		}
		if (settings.shadowDebug) {
			ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f),
				"Shadow debug: cascade receiver colors + light frustum DebugDraw are active.");
			ImGui::TextDisabled("Debug colors: red/green/blue/yellow = cascade 0/1/2/3. Frustums use the DebugDraw Camera category.");
		}
		if (settings.shadowViewer) {
			ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1.0f),
				"Shadow viewer draws the selected cascade as a 320x320 overlay before DebugUI.");
		}
		ImGui::TextDisabled("Skinned cascade limit keeps animated shadow casters in near cascades first; 0 disables skinned caster draws.");
		ImGui::TextDisabled("Cascade decimation reuses far cascade shadow slices and their previous light matrices; disable it for strict realtime shadow A/B.");
	}

	void DrawSSAOPanel() {
		DebugRuntimeSettings& s = GetDebugRuntimeSettings();
		ImGui::Text("SSAO / GTAO (V1 PostModulate)");
		ImGui::Checkbox("Enable SSAO", &s.ssaoEnabled);
		ImGui::SameLine();
		ImGui::TextDisabled("(DX12_SSAO=1)");
		if (!s.ssaoEnabled) {
			ImGui::TextDisabled("SSAO disabled - enable to show controls.");
			return;
		}
		ImGui::Separator();
		ImGui::Text("Quality");
		ImGui::DragFloat("Radius", &s.ssaoRadius, 0.01f, 0.05f, 32.0f, "%.2f");
		ImGui::DragFloat("Intensity", &s.ssaoIntensity, 0.01f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Power", &s.ssaoPower, 0.01f, 0.5f, 6.0f, "%.2f");
		ImGui::DragFloat("Thickness", &s.ssaoThickness, 0.01f, 0.01f, 1.0f, "%.2f");
		ImGui::DragFloat("Min AO", &s.ssaoMinAO, 0.01f, 0.0f, 0.95f, "%.2f");
		ImGui::Checkbox("Use GBuffer normal", &s.ssaoUseNormalBuffer);
		ImGui::DragFloat("Depth debug range", &s.ssaoDepthDebugRange, 0.25f, 0.25f, 4096.0f, "%.2f");
		ImGui::Separator();
		ImGui::Text("Debug View");
		const char* debugModes[] = { "Off", "Linear Depth", "View Normal", "Raw AO", "Blur AO", "Final AO" };
		ImGui::Combo("Debug mode", &s.ssaoDebug, debugModes, _countof(debugModes));
		s.ssaoDebug = (std::max)(0, (std::min)(s.ssaoDebug, 5));
		const char* debugOverrides[] = { "None", "Force White", "Force Gray 0.5", "Show ViewDepth", "Show Normal Z" };
		ImGui::Combo("Debug override", &s.ssaoDebugOverride, debugOverrides, _countof(debugOverrides));
		s.ssaoDebugOverride = (std::max)(0, (std::min)(s.ssaoDebugOverride, 4));
		if (s.ssaoDebug > 0) {
			ImGui::TextColored(ImVec4(1,1,0,1), "Debug overlay active - raw output shown");
		}
		ImGui::Separator();
		ImGui::TextDisabled("V1: PostModulate (full HDR * AO). V2: IBL ambient only.");
		ImGui::TextDisabled("Known: particles / alpha / emissive may darken incorrectly.");
	}

	void DrawTerrainPanel(const DebugUiFrameData& data) {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		const TerrainRendererStats& stats = data.terrainStats;
		const char* fallbackLayerNames[4] = { "Grass", "Dirt", "Rock", "Rock Road" };
		const DirectX::XMFLOAT4 fallbackLayerColors[4] = {
			{ 0.08f, 0.74f, 0.16f, 1.0f },
			{ 0.86f, 0.42f, 0.16f, 1.0f },
			{ 0.34f, 0.48f, 0.78f, 1.0f },
			{ 0.55f, 0.56f, 0.52f, 1.0f }
		};
		const float fallbackLayerRoughness[4] = { 0.86f, 0.92f, 0.78f, 0.72f };
		const float fallbackLayerMetallic[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		auto hasLayerStats = [&](int index) -> bool {
			return !stats.layers[index].name.empty();
		};
		auto layerName = [&](int index) -> const char* {
			return hasLayerStats(index) ? stats.layers[index].name.c_str() : fallbackLayerNames[index];
		};
		auto layerColor = [&](int index) -> DirectX::XMFLOAT4 {
			return hasLayerStats(index) ? stats.layers[index].baseColor : fallbackLayerColors[index];
		};
		auto layerRoughness = [&](int index) -> float {
			return hasLayerStats(index) ? stats.layers[index].roughness : fallbackLayerRoughness[index];
		};
		auto layerMetallic = [&](int index) -> float {
			return hasLayerStats(index) ? stats.layers[index].metallic : fallbackLayerMetallic[index];
		};
		ImGui::Text("TerrainRenderer: %s | ready %d | source %s",
			settings.terrain ? "enabled" : "disabled",
			stats.ready ? 1 : 0,
			stats.loadedFromFile ? "dxterrain" : "procedural fallback");
		ImGui::Text("Path: %s", data.terrainPath.empty() ? "(none)" : data.terrainPath.c_str());
		ImGui::Text("Source %ux%u | cooked %ux%u | render downsample %u | collision downsample %u",
			stats.asset.sourceWidth,
			stats.asset.sourceHeight,
			stats.asset.cookedWidth,
			stats.asset.cookedHeight,
			stats.asset.renderDownsample,
			stats.asset.collisionDownsample);
		ImGui::Text("Collision %ux%u | CPU %.1f KB | submitted %d | spacing %.3f",
			stats.asset.collisionWidth,
			stats.asset.collisionHeight,
			static_cast<float>(stats.asset.collisionHeightBytes) / 1024.0f,
			data.physicsStats.terrainSubmitted ? 1 : 0,
			data.physicsStats.terrainSpacing);
		ImGui::Text("Draws %zu | vertices %zu | indices %zu | GPU %.1f KB",
			stats.drawCalls,
			stats.vertexCount,
			stats.indexCount,
			static_cast<float>(stats.vertexBufferBytes + stats.indexBufferBytes) / 1024.0f);
		ImGui::Text("Chunks %zu | visible %zu | culled %zu | drawn indices %zu",
			stats.chunkCount,
			stats.visibleChunkCount,
			stats.culledChunkCount,
			stats.drawnIndexCount);
		ImGui::Text("LOD draws %zu / %zu / %zu | LOD indices %zu / %zu / %zu",
			stats.lodDrawCalls[0],
			stats.lodDrawCalls[1],
			stats.lodDrawCalls[2],
			stats.lodIndexCount[0],
			stats.lodIndexCount[1],
			stats.lodIndexCount[2]);
		ImGui::Text("Source CPU %.1f KB | Cooked %.1f KB",
			static_cast<float>(stats.asset.sourceHeightBytes + stats.asset.sourceWeightBytes) / 1024.0f,
			static_cast<float>(stats.asset.cookedVertexBytes + stats.asset.cookedIndexBytes) / 1024.0f);
		ImGui::Checkbox("Enable Terrain", &settings.terrain);
		ImGui::SameLine();
		ImGui::Checkbox("Terrain collision", &settings.terrainCollision);
		ImGui::SameLine();
		ImGui::Checkbox("Terrain debug log", &settings.terrainDebugLog);
		ImGui::Checkbox("Terrain LOD", &settings.terrainLod);
		ImGui::SameLine();
		ImGui::Checkbox("Chunk culling", &settings.terrainChunkCulling);
		ImGui::SameLine();
		ImGui::Checkbox("Chunk debug", &settings.terrainChunkDebug);
		ImGui::SameLine();
		ImGui::Checkbox("Layer textures", &settings.terrainTextures);
		ImGui::SameLine();
		ImGui::Checkbox("GPU mips", &settings.terrainGpuMips);
		ImGui::SameLine();
		ImGui::Checkbox("Parallax", &settings.terrainParallax);
		if (data.terrainDirty) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.34f, 1.0f), "Unsaved terrain edits");
		}
		if (settings.terrainParallax) {
			ImGui::DragFloat("Parallax strength", &settings.terrainParallaxStrength, 0.02f, 0.0f, 3.0f, "%.2f");
			ImGui::SameLine();
			ImGui::DragFloat("Parallax distance", &settings.terrainParallaxDistance, 1.0f, 1.0f, 240.0f, "%.0f");
		}
		ImGui::Text("Layer textures: enabled %d | gpuMips %d (%zu/%zu) | file %zu | builtin %zu | %.1f KB",
			stats.layerTexturesEnabled ? 1 : 0,
			stats.gpuMipsEnabled ? 1 : 0,
			stats.layerTextureGpuMipCount,
			stats.layerTextureCount,
			stats.layerTextureLoadedCount,
			stats.layerTextureProceduralCount,
			static_cast<float>(stats.layerTextureGpuBytes) / 1024.0f);
		ImGui::TextDisabled("GPU mips affect newly loaded/reloaded terrain textures; CPU mip generation remains the safe fallback.");
		ImGui::Text("Layer avg: Grass %.2f | Dirt %.2f | Rock %.2f | Rock Road %.2f",
			stats.asset.averageLayerWeights.x,
			stats.asset.averageLayerWeights.y,
			stats.asset.averageLayerWeights.z,
			stats.asset.averageLayerWeights.w);
		ImGui::TextWrapped("Terrain Phase 7.2 uses raw material diagnostic mode: no layer tint, BaseColor sRGB->linear, Normal/AO/Metallic from texture, and temporarily wet roughness for specular validation. Physics still uses the cooked heightfield.");
		ImGui::Separator();
		ImGui::Text("Terrain Brush");
		ImGui::Checkbox("Enable terrain brush", &gDebugUi.terrainBrush.enabled);
		const char* brushModes[] = { "Raise", "Lower", "Smooth", "Flatten", "Paint", "Foliage" };
		int brushMode = static_cast<int>(gDebugUi.terrainBrush.mode);
		if (ImGui::Combo("Mode", &brushMode, brushModes, _countof(brushModes))) {
			brushMode = (std::max)(0, (std::min)(brushMode, static_cast<int>(_countof(brushModes)) - 1));
			gDebugUi.terrainBrush.mode = static_cast<DebugTerrainBrushMode>(brushMode);
		}
		ImGui::TextDisabled("Current brush: %s", DebugTerrainBrushModeName(gDebugUi.terrainBrush.mode));
		const char* falloffModes[] = { "Soft", "Hard" };
		int falloffMode = static_cast<int>(gDebugUi.terrainBrush.falloff);
		if (ImGui::Combo("Falloff", &falloffMode, falloffModes, _countof(falloffModes))) {
			falloffMode = (std::max)(0, (std::min)(falloffMode, static_cast<int>(_countof(falloffModes)) - 1));
			gDebugUi.terrainBrush.falloff = static_cast<DebugTerrainBrushFalloff>(falloffMode);
		}
		ImGui::TextDisabled("Falloff: %s%s",
			DebugTerrainBrushFalloffName(gDebugUi.terrainBrush.falloff),
			gDebugUi.terrainBrush.falloff == DebugTerrainBrushFalloff::Hard ? " (constant inside radius)" : " (smooth edge)");
		ImGui::DragFloat("Radius", &gDebugUi.terrainBrush.radius, 0.05f, 0.25f, 32.0f, "%.2f");
		ImGui::DragFloat("Strength", &gDebugUi.terrainBrush.strength, 0.02f, 0.01f, 12.0f, "%.2f");
		if (gDebugUi.terrainBrush.mode == DebugTerrainBrushMode::Flatten) {
			ImGui::DragFloat("Flatten Height", &gDebugUi.terrainBrush.flattenHeight, 0.02f, -16.0f, 16.0f, "%.2f");
		}
		if (gDebugUi.terrainBrush.mode == DebugTerrainBrushMode::Paint) {
			const char* layerNames[4] = {
				layerName(0),
				layerName(1),
				layerName(2),
				layerName(3)
			};
			int paintLayer = static_cast<int>((std::min)(gDebugUi.terrainBrush.paintLayer, 3u));
			if (ImGui::Combo("Paint Layer", &paintLayer, layerNames, _countof(layerNames))) {
				gDebugUi.terrainBrush.paintLayer = static_cast<uint32_t>((std::max)(0, (std::min)(paintLayer, 3)));
			}
			ImGui::TextDisabled("Layer weights: %s", stats.asset.manualLayerWeights ? "manual paint" : "auto height/slope/noise");
		}
		if (gDebugUi.terrainBrush.mode == DebugTerrainBrushMode::Foliage) {
			ImGui::Checkbox("Erase foliage", &gDebugUi.terrainBrush.foliageErase);
			ImGui::Text("Foliage samples: %zu | avg density %.3f | source %.1f KB",
				stats.asset.foliageSampleCount,
				stats.asset.averageFoliageDensity,
				static_cast<float>(stats.asset.sourceFoliageBytes) / 1024.0f);
			ImGui::TextDisabled("Paints density only; renderer batches grass as instanced cards instead of spawning actors.");
		}
		if (ImGui::Button("Auto Material")) {
			gDebugUi.terrainCommandRequested = true;
			gDebugUi.terrainCommandRequest = {};
			gDebugUi.terrainCommandRequest.valid = true;
			gDebugUi.terrainCommandRequest.kind = DebugTerrainCommandKind::AutoMaterial;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("Height + slope + procedural noise -> Grass/Dirt/Rock; Rock Road is the dedicated manual paint layer.");
		if (ImGui::TreeNode("Terrain Layers")) {
			for (int i = 0; i < 4; ++i) {
				ImGui::PushID(i);
				const DirectX::XMFLOAT4 color = layerColor(i);
				ImGui::ColorButton("Color", ImVec4(color.x, color.y, color.z, color.w));
				ImGui::SameLine();
				ImGui::Text("%d: %s  rough %.2f metal %.2f",
					i,
					layerName(i),
					layerRoughness(i),
					layerMetallic(i));
				const TerrainLayerDesc& layer = stats.layers[i];
				ImGui::TextDisabled("base %s | tiling %.1f | strength %.2f",
					layer.baseColorTexturePath.empty() ? "builtin" : layer.baseColorTexturePath.c_str(),
					layer.textureTiling,
					layer.textureStrength);
				ImGui::TextDisabled("normal %s | n %.2f | AO %.2f | rough %.2f | metal %.2f",
					layer.normalTexturePath.empty() ? "builtin" : layer.normalTexturePath.c_str(),
					layer.normalStrength,
					layer.aoStrength,
					layer.roughnessTextureStrength,
					layer.metallicTextureStrength);
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		if (ImGui::Button("Save Terrain")) {
			gDebugUi.terrainCommandRequested = true;
			gDebugUi.terrainCommandRequest = {};
			gDebugUi.terrainCommandRequest.valid = true;
			gDebugUi.terrainCommandRequest.kind = DebugTerrainCommandKind::Save;
		}
		ImGui::SameLine();
		if (ImGui::Button("Reload")) {
			gDebugUi.terrainCommandRequested = true;
			gDebugUi.terrainCommandRequest = {};
			gDebugUi.terrainCommandRequest.valid = true;
			gDebugUi.terrainCommandRequest.kind = DebugTerrainCommandKind::Reload;
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset Procedural")) {
			gDebugUi.terrainCommandRequested = true;
			gDebugUi.terrainCommandRequest = {};
			gDebugUi.terrainCommandRequest.valid = true;
			gDebugUi.terrainCommandRequest.kind = DebugTerrainCommandKind::ResetProcedural;
		}
		ImGui::TextDisabled("Editor mode + left mouse drag paints terrain. UI controls and object gizmos block brush input.");
	}

	void DrawGameplayPromptOverlay(const DebugUiFrameData& data) {
		if (!DebugSetting_GameplayPromptOverlay()) {
			return;
		}
		if (!data.gameplayDemoEnabled || (!data.gameplayFocusValid && !data.levelFlow.active)) {
			return;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (!viewport) {
			return;
		}
		const ImVec2 position(
			viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
			viewport->WorkPos.y + viewport->WorkSize.y - 72.0f);
		ImGui::SetNextWindowPos(position, ImGuiCond_Always, ImVec2(0.5f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.62f);
		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoFocusOnAppearing |
			ImGuiWindowFlags_NoNav |
			ImGuiWindowFlags_NoInputs;
		if (ImGui::Begin("GameplayPromptOverlay", nullptr, flags)) {
			if (data.levelFlow.active && !data.levelFlow.objectiveLabel.empty()) {
				ImGui::Text("Objective: %s", data.levelFlow.objectiveLabel.c_str());
				if (data.levelFlow.state == EcsLevelFlowState::PlayerDefeated) {
					ImGui::Text("Respawn in %.1fs", data.levelFlow.stateTimer);
				}
				if (data.gameplayFocusValid) {
					ImGui::Separator();
				}
			}
			if (data.gameplayFocusValid) {
				const char* label = !data.gameplayFocusedPrompt.empty()
					? data.gameplayFocusedPrompt.c_str()
					: (data.gameplayFocusedLabel.empty() ? "Interactable" : data.gameplayFocusedLabel.c_str());
				const char* kind = data.gameplayFocusedKind.empty() ? "Unknown" : data.gameplayFocusedKind.c_str();
				ImGui::Text("E  %s", label);
				if (!data.gameplayFocusedState.empty()) {
					ImGui::Text("%s | %s | %.1fm", kind, data.gameplayFocusedState.c_str(), data.gameplayFocusedDistance);
				}
				else {
					ImGui::Text("%s | %.1fm", kind, data.gameplayFocusedDistance);
				}
				if (!data.gameplayFocusedHint.empty()) {
					ImGui::TextDisabled("%s", data.gameplayFocusedHint.c_str());
				}
				if (data.gameplayAbilityCooldownRemaining > 0.001f) {
					ImGui::Text("Cooldown %.2fs", data.gameplayAbilityCooldownRemaining);
				}
			}
		}
		ImGui::End();
	}

	float HudSaturate(float value) {
		return (std::max)(0.0f, (std::min)(1.0f, value));
	}

	void DrawHudBar(const char* label, float value, float maxValue, const ImVec4& color, const ImVec2& size) {
		const float fraction = maxValue > 0.001f ? HudSaturate(value / maxValue) : 0.0f;
		ImGui::Text("%s %.0f / %.0f", label, value, maxValue);
		ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
		ImGui::ProgressBar(fraction, size, "");
		ImGui::PopStyleColor();
	}

	void DrawRouteHudStep(const char* label, bool done) {
		ImGui::TextColored(done ? ImVec4(0.26f, 1.0f, 0.54f, 1.0f) : ImVec4(0.66f, 0.72f, 0.76f, 1.0f),
			"%s %s",
			done ? "OK" : "--",
			label);
	}

	std::string GameplayHudEventText(const EcsGameplayEvent& event) {
		std::string text = GameplayEventTypeName(event.type);
		if (!event.label.empty()) {
			text += ": ";
			text += event.label;
			return text;
		}
		if (event.combatAction != EcsCombatActionId::None) {
			text += ": ";
			text += CombatActionUiName(event.combatAction);
			return text;
		}
		if (event.target.IsValid()) {
			char buffer[96] = {};
			std::snprintf(buffer, sizeof(buffer), ": target #%u", event.target.id);
			text += buffer;
		}
		return text;
	}

	bool ProjectGameplayWorldToScreen(const DebugUiFrameData& data, const DirectX::XMFLOAT3& world, ImVec2& out) {
		if (!data.gameplayProjectionValid || data.gameplayViewportWidth <= 1.0f || data.gameplayViewportHeight <= 1.0f) {
			return false;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (!viewport) {
			return false;
		}
		const DirectX::XMMATRIX viewProjection = DirectX::XMLoadFloat4x4(&data.gameplayViewProjection);
		const DirectX::XMVECTOR clip = DirectX::XMVector3TransformCoord(DirectX::XMLoadFloat3(&world), viewProjection);
		DirectX::XMFLOAT3 ndc = {};
		DirectX::XMStoreFloat3(&ndc, clip);
		if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y) || !std::isfinite(ndc.z) ||
			ndc.z < 0.0f || ndc.z > 1.0f) {
			return false;
		}
		out = ImVec2(
			viewport->Pos.x + (ndc.x * 0.5f + 0.5f) * viewport->Size.x,
			viewport->Pos.y + (-ndc.y * 0.5f + 0.5f) * viewport->Size.y);
		return true;
	}

	void DrawGameplayDamageNumbersOverlay(const DebugUiFrameData& data) {
		if (!gDebugUi.combatFeedbackSettings.damageNumbersEnabled || data.combatPresentationActive.empty()) {
			return;
		}
		ImDrawList* drawList = ImGui::GetForegroundDrawList();
		ImFont* font = ImGui::GetFont();
		const float baseFontSize = ImGui::GetFontSize();
		for (const EcsCombatPresentationEvent& event : data.combatPresentationActive) {
			const bool hit = event.kind == EcsCombatPresentationEventKind::Hit;
			const bool heavy = event.kind == EcsCombatPresentationEventKind::HeavyHit;
			const bool death = event.kind == EcsCombatPresentationEventKind::Death;
			if ((!hit && !heavy && !death) || !event.showDebugMarker) {
				continue;
			}
			ImVec2 screen = {};
			if (!ProjectGameplayWorldToScreen(data, event.position, screen)) {
				continue;
			}
			const float lifetime = (std::max)(0.001f, event.lifetime);
			const float fade = HudSaturate(1.0f - event.age / lifetime);
			const float alpha = fade * fade;
			char text[32] = {};
			if (death) {
				std::snprintf(text, sizeof(text), "DOWN");
			}
			else {
				std::snprintf(text, sizeof(text), "%.0f", (std::max)(1.0f, event.value));
			}
			const float textScale = death ? 1.24f : (heavy ? 1.18f : 1.0f);
			const float fontSize = baseFontSize * textScale;
			const ImVec2 textSize = font->CalcTextSizeA(fontSize, 3.402823466e+38F, 0.0f, text);
			screen.x -= textSize.x * 0.5f;
			screen.y -= textSize.y * 0.5f;
			const ImU32 shadowColor = IM_COL32(0, 0, 0, static_cast<int>(alpha * 210.0f));
			const ImU32 mainColor = death
				? IM_COL32(178, 226, 255, static_cast<int>(alpha * 255.0f))
				: (heavy
					? IM_COL32(255, 118, 32, static_cast<int>(alpha * 255.0f))
					: IM_COL32(255, 218, 76, static_cast<int>(alpha * 255.0f)));
			drawList->AddText(font, fontSize, ImVec2(screen.x + 1.5f, screen.y + 1.5f), shadowColor, text);
			drawList->AddText(font, fontSize, screen, mainColor, text);
		}
	}

	const char* HudTextOrDash(const std::string& value) {
		return value.empty() ? "-" : value.c_str();
	}

	std::string HudShortText(const std::string& value, size_t limit = 68) {
		if (value.size() <= limit) {
			return value;
		}
		if (limit <= 3) {
			return value.substr(0, limit);
		}
		return value.substr(0, limit - 3) + "...";
	}

	ImVec4 AiPipelineHudStatusColor(const std::string& status) {
		if (status == "blocked" || status == "expired") {
			return ImVec4(1.0f, 0.32f, 0.24f, 1.0f);
		}
		if (status == "observed" || status == "completed" || status == "target_reached") {
			return ImVec4(0.25f, 0.95f, 0.48f, 1.0f);
		}
		if (status == "submitted" || status == "running" || status == "accepted") {
			return ImVec4(0.32f, 0.74f, 1.0f, 1.0f);
		}
		return ImVec4(0.84f, 0.86f, 0.90f, 1.0f);
	}

	ImVec4 AiPipelineHudMutedColor() {
		return ImVec4(1.0f, 0.86f, 0.34f, 1.0f);
	}

	ImVec4 AiPipelineHudInfoColor() {
		return ImVec4(0.62f, 0.92f, 1.0f, 1.0f);
	}

	// JP: AI Pipeline HUD は「今 AI が何をしているか」を観客に見せるための
	//     小さなステータス表示です。内部思考ではなく、観測可能な task/stage/feedback だけを出します。
	// EN: The AI Pipeline HUD is a compact observer-facing status display. It
	//     shows observable task/stage/feedback, not private reasoning.
	void DrawIsekaiDevDiagnosticsOverlay(const DebugUiFrameData& data) {
		if (!data.gameplayDemoEnabled && !data.isekaiSandboxActive) {
			return;
		}
		if (!GetEnvironmentFlag(L"DX12_ISEKAI_DEV_DIAG", false)) {
			return;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (!viewport) {
			return;
		}

		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoFocusOnAppearing |
			ImGuiWindowFlags_NoNav |
			ImGuiWindowFlags_NoInputs;

		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 16.0f, viewport->WorkPos.y + 16.0f), ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(0.72f);
		if (ImGui::Begin("IsekaiDevDiagnostics", nullptr, flags)) {
			ImGui::TextColored(ImVec4(0.42f, 0.92f, 1.0f, 1.0f), "ISEKAI DEV DIAG");
			ImGui::Separator();
			ImGui::Text("Profile: demo=%d isekai=%d", data.gameplayDemoEnabled ? 1 : 0, data.isekaiSandboxActive ? 1 : 0);
			ImGui::Text("Layer: %s | Location: %s",
				data.isekaiCurrentLayer.empty() ? "-" : data.isekaiCurrentLayer.c_str(),
				data.isekaiCurrentLocation.empty() ? "-" : data.isekaiCurrentLocation.c_str());
			ImGui::Text("Player: alive=%d id=%u", data.gameplayPlayerAlive ? 1 : 0, data.gameplayPlayerEntityId);
			ImGui::Text("Input: valid=%d E=%d LMB=%d move=(%.2f, %.2f)",
				data.gameplayInputDebugValid ? 1 : 0,
				data.gameplayInputInteractPressed ? 1 : 0,
				data.gameplayInputLightAttackPressed ? 1 : 0,
				data.gameplayInputMoveX,
				data.gameplayInputMoveY);
			ImGui::Text("Blocks: ui=%d editor=%d debugCam=%d",
				data.gameplayInputBlockedByDebugUi ? 1 : 0,
				data.gameplayInputBlockedByEditor ? 1 : 0,
				data.gameplayInputDebugCameraActive ? 1 : 0);
			ImGui::Text("ECS: interact=%zu queries=%zu focused=%zu",
				data.ecsStats.interactables,
				data.ecsStats.interactionQueries,
				data.ecsStats.focusedInteractables);
			if (data.gameplayFocusValid) {
				ImGui::TextColored(ImVec4(0.52f, 1.0f, 0.56f, 1.0f), "Focus: #%u %.2fm",
					data.gameplayFocusedEntityId,
					data.gameplayFocusedDistance);
				ImGui::Text("Kind: %s", data.gameplayFocusedKind.empty() ? "-" : data.gameplayFocusedKind.c_str());
				ImGui::Text("Label: %s", data.gameplayFocusedLabel.empty() ? "-" : data.gameplayFocusedLabel.c_str());
				if (!data.gameplayFocusedPrompt.empty()) {
					ImGui::Text("Prompt: %s", data.gameplayFocusedPrompt.c_str());
				}
				if (!data.gameplayFocusedHint.empty()) {
					ImGui::TextWrapped("Hint: %s", data.gameplayFocusedHint.c_str());
				}
			}
			else {
				ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.30f, 1.0f), "Focus: none");
			}
			if (!data.gameplayEventHistory.empty()) {
				const std::string text = HudShortText(GameplayHudEventText(data.gameplayEventHistory.back()), 56);
				ImGui::TextWrapped("Last event: %s", text.c_str());
			}
			else {
				ImGui::TextDisabled("Last event: none");
			}
		}
		ImGui::End();
	}

	void DrawAiPipelineHudOverlay(const DebugUiFrameData& data) {
		if (!data.aiPipelineHudEnabled) {
			return;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (!viewport) {
			return;
		}

		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoFocusOnAppearing |
			ImGuiWindowFlags_NoNav |
			ImGuiWindowFlags_NoInputs;

		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 14.0f, viewport->WorkPos.y + 14.0f), ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(0.50f);
		if (ImGui::Begin("AiPipelineHud", nullptr, flags)) {
			ImGui::Text("AI Pipeline");
			ImGui::Separator();
			if (!data.aiPipelineTaskLabel.empty()) {
				const std::string task = HudShortText(data.aiPipelineTaskLabel, 28);
				ImGui::Text("Task: %s", task.c_str());
			}
			if (!data.aiPipelineStageLabel.empty()) {
				const std::string stage = HudShortText(data.aiPipelineStageLabel, 24);
				ImGui::TextColored(AiPipelineHudInfoColor(), "Stage: %s", stage.c_str());
			}
			if (!data.aiPipelineWaitLabel.empty()) {
				const std::string wait = HudShortText(data.aiPipelineWaitLabel, 24);
				ImGui::TextColored(AiPipelineHudMutedColor(), "Wait: %s", wait.c_str());
			}
			if (!data.aiPipelineKeywords.empty()) {
				const std::string keywords = HudShortText(data.aiPipelineKeywords, 28);
				ImGui::TextColored(AiPipelineHudMutedColor(), "Keys: %s", keywords.c_str());
			}
			if (data.aiPipelineCommandValid) {
				const std::string commandName = HudShortText(data.aiPipelineCommandName, 24);
				ImGui::Text("Command: %s", commandName.empty() ? "-" : commandName.c_str());
				if (!data.aiPipelineCommandDetail.empty()) {
					const std::string detail = HudShortText(data.aiPipelineCommandDetail, 24);
					ImGui::Text("Detail: %s", detail.c_str());
				}
				if (!data.aiPipelineReason.empty()) {
					const std::string reason = HudShortText(data.aiPipelineReason, 24);
					ImGui::Text("Reason: %s", reason.c_str());
				}
				const std::string requestId = HudShortText(data.aiPipelineRequestId, 24);
				ImGui::TextColored(AiPipelineHudMutedColor(), "Request: %s", requestId.empty() ? "-" : requestId.c_str());
			}
			else {
				ImGui::TextDisabled("Command: waiting");
			}

			const ImVec4 statusColor = AiPipelineHudStatusColor(data.aiPipelineFeedbackStatus);
			ImGui::TextColored(statusColor, "Feedback: %s", HudTextOrDash(data.aiPipelineFeedbackStatus));
			if (!data.aiPipelineSafetyLabel.empty()) {
				const std::string safety = HudShortText(data.aiPipelineSafetyLabel, 28);
				ImGui::TextColored(AiPipelineHudMutedColor(), "Safety: %s", safety.c_str());
			}
			if (!data.aiPipelineObservedAction.empty() || !data.aiPipelineObservedPhase.empty()) {
				const std::string observedAction = HudShortText(data.aiPipelineObservedAction, 12);
				const std::string observedPhase = HudShortText(data.aiPipelineObservedPhase, 16);
				ImGui::Text("Observed: %s | %s",
					observedAction.empty() ? "-" : observedAction.c_str(),
					observedPhase.empty() ? "-" : observedPhase.c_str());
			}
			if (data.aiPipelineFeedbackKind == "semantic") {
				ImGui::Text("Distance %.2f | Progress %.2f", data.aiPipelineDistance, data.aiPipelineProgress);
			}
			if (data.aiPipelineRemainingSeconds > 0.001f) {
				ImGui::TextDisabled("Remaining %.2fs", data.aiPipelineRemainingSeconds);
			}
			// The AI pipeline HUD is intentionally compact for recording editor demos.
			// Combat bars belong to the gameplay HUD and otherwise obscure the work area.
			const bool hasAiPipelinePlayerState =
				data.aiPipelinePlayerMaxHealth > 0.001f ||
				data.aiPipelinePlayerMaxStamina > 0.001f;
			if (hasAiPipelinePlayerState && !data.aiPipelinePlayerAlive) {
				ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.22f, 1.0f), "Player state: not alive");
			}
		}
		ImGui::End();
		if (!data.aiNativeReadableText.empty()) {
			// Isolated lab presentation, not the authored game's UI or a comprehension verdict.
			const float width=(std::min)(650.0f,viewport->WorkSize.x*0.40f);
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x+viewport->WorkSize.x-width-28.0f,viewport->WorkPos.y+90.0f),ImGuiCond_Always);
			ImGui::SetNextWindowSize(ImVec2(width,0),ImGuiCond_Always);
			ImGui::SetNextWindowBgAlpha(0.96f);
			if (ImGui::Begin("AiNativeReadableAsset",nullptr,flags)) {
				ImGui::SetWindowFontScale(1.45f);
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextColored(ImVec4(1.0f,0.83f,0.40f,1.0f),"%s",data.aiNativeReadableTitle.c_str());
				ImGui::Separator();
				ImGui::TextWrapped("%s",data.aiNativeReadableText.c_str());
				ImGui::Spacing();
				ImGui::TextDisabled("%s",data.aiNativeOutcomeFeedback
					? "Resource activity | collect once, return and complete."
					: "Close or Cancel releases this reading position.");
				ImGui::PopTextWrapPos();
			}
			ImGui::End();
		}
	}

	void DrawGameplayHudOverlay(const DebugUiFrameData& data) {
		static bool sPlayerHealthSampleValid = false;
		static bool sPlayerHealthWasDropping = false;
		static float sPreviousPlayerHealth = 0.0f;
		static float sDamageFlashRemaining = 0.0f;
		constexpr float kDamageFlashDuration = 0.14f;
		if (!DebugSetting_GameplayHud() || !data.gameplayDemoEnabled) {
			sPlayerHealthSampleValid = false;
			sPlayerHealthWasDropping = false;
			sDamageFlashRemaining = 0.0f;
			return;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (!viewport) {
			return;
		}

		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoFocusOnAppearing |
			ImGuiWindowFlags_NoNav |
			ImGuiWindowFlags_NoInputs;

		const float feedbackDeltaTime = (std::max)(0.0f, (std::min)(data.deltaTime, 0.10f));
		sDamageFlashRemaining = (std::max)(0.0f, sDamageFlashRemaining - feedbackDeltaTime);
		if (data.combatMaxHealth > 0.001f && std::isfinite(data.combatHealth)) {
			const bool healthDropped = sPlayerHealthSampleValid && data.combatHealth < sPreviousPlayerHealth - 0.01f;
			if (healthDropped && !sPlayerHealthWasDropping) {
				sDamageFlashRemaining = kDamageFlashDuration;
			}
			sPreviousPlayerHealth = data.combatHealth;
			sPlayerHealthWasDropping = healthDropped;
			sPlayerHealthSampleValid = true;
		}
		else {
			sPlayerHealthSampleValid = false;
			sPlayerHealthWasDropping = false;
			sDamageFlashRemaining = 0.0f;
		}

		if (sDamageFlashRemaining > 0.001f) {
			const float normalizedFlash = (std::max)(0.0f, (std::min)(1.0f, sDamageFlashRemaining / kDamageFlashDuration));
			const float alpha = 0.18f * normalizedFlash * normalizedFlash;
			ImGui::GetForegroundDrawList()->AddRectFilled(
				viewport->Pos,
				ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y),
				ImGui::GetColorU32(ImVec4(1.0f, 0.08f, 0.04f, alpha)));
		}
		DrawGameplayDamageNumbersOverlay(data);

		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 24.0f, viewport->WorkPos.y + 24.0f), ImGuiCond_Always);
		ImGui::SetNextWindowBgAlpha(0.48f);
		if (ImGui::Begin("GameplayObjectiveHud", nullptr, flags)) {
			if (data.isekaiSandboxActive) {
				ImGui::Text("%s", data.isekaiCurrentLayer.empty() ? "Isekai Sandbox" : data.isekaiCurrentLayer.c_str());
				ImGui::Separator();
				ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.24f, 1.0f), "%s",
					data.isekaiCurrentLocation.empty() ? "Explore" : data.isekaiCurrentLocation.c_str());
				if (data.isekaiQuestHudVisible) {
					ImGui::Separator();
					ImGui::TextColored(ImVec4(0.58f, 0.88f, 1.0f, 1.0f), "%s",
						data.isekaiQuestHudQuestName.empty() ? "Local Quest" : data.isekaiQuestHudQuestName.c_str());
					if (!data.isekaiQuestHudStatus.empty()) {
						ImGui::SameLine();
						ImGui::TextDisabled("[%s]", data.isekaiQuestHudStatus.c_str());
					}
					if (!data.isekaiQuestHudObjective.empty()) {
						ImGui::TextWrapped("%s", data.isekaiQuestHudObjective.c_str());
					}
					if (!data.isekaiQuestHudInventoryLine.empty()) {
						ImGui::Text("%s", data.isekaiQuestHudInventoryLine.c_str());
					}
					if (!data.isekaiQuestHudFeedback.empty()) {
						const ImVec4 feedbackColor = data.isekaiQuestHudHasTurnInReward
							? ImVec4(0.48f, 1.0f, 0.52f, 1.0f)
							: data.isekaiQuestHudHasResourceDelta
							? ImVec4(0.64f, 1.0f, 0.72f, 1.0f)
							: ImVec4(1.0f, 0.86f, 0.36f, 1.0f);
						ImGui::TextColored(feedbackColor, "%s", data.isekaiQuestHudFeedback.c_str());
					}
					if (!data.isekaiQuestHudRewardLine.empty()) {
						ImGui::TextDisabled("%s", data.isekaiQuestHudRewardLine.c_str());
					}
				}
				if (data.isekaiTownStateHudVisible) {
					ImGui::Separator();
					ImGui::TextColored(ImVec4(0.72f, 1.0f, 0.76f, 1.0f), "Greenfall State");
					if (!data.isekaiTownStateStatusLine.empty()) {
						const ImVec4 statusColor = data.isekaiTownStateEconomyChanged
							? ImVec4(0.48f, 1.0f, 0.52f, 1.0f)
							: ImVec4(0.82f, 0.90f, 1.0f, 1.0f);
						ImGui::TextColored(statusColor, "%s", data.isekaiTownStateStatusLine.c_str());
					}
					if (!data.isekaiTownStateHerbStockLine.empty()) {
						ImGui::Text("%s", data.isekaiTownStateHerbStockLine.c_str());
					}
					if (!data.isekaiTownStatePressureLine.empty()) {
						ImGui::TextDisabled("%s", data.isekaiTownStatePressureLine.c_str());
					}
					if (!data.isekaiTownStateRewardImpactLine.empty()) {
						ImGui::TextDisabled("%s", data.isekaiTownStateRewardImpactLine.c_str());
					}
				}
				if (data.gameplayFocusValid) {
					const char* focus = !data.gameplayFocusedPrompt.empty()
						? data.gameplayFocusedPrompt.c_str()
						: (data.gameplayFocusedLabel.empty() ? "Interactable" : data.gameplayFocusedLabel.c_str());
					ImGui::TextDisabled("Focus: %s", focus);
				}
				else {
					ImGui::TextDisabled("Approach a marker or character");
				}
			}
			else if (data.routeProgression.active) {
				ImGui::Text("Ruin Trial");
				ImGui::Separator();
				ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.24f, 1.0f), "%s",
					data.routeProgression.objectiveLabel.empty() ? RouteProgressionStateUiName(data.routeProgression.state) : data.routeProgression.objectiveLabel.c_str());
				DrawRouteHudStep("Rest", data.routeProgression.restPointActivated);
				ImGui::SameLine(110.0f);
				DrawRouteHudStep("Shortcut", data.routeProgression.shortcutUnlocked);
				DrawRouteHudStep("Relic", data.routeProgression.hasRelic);
				ImGui::SameLine(110.0f);
				DrawRouteHudStep("Elite", data.routeProgression.eliteDefeated);
				DrawRouteHudStep("Seal", data.routeProgression.sealOpened);
				ImGui::SameLine(110.0f);
				DrawRouteHudStep("Exit", data.routeProgression.completed);
			}
			else if (data.levelFlow.active) {
				ImGui::Text("Objective");
				ImGui::Separator();
				ImGui::TextWrapped("%s", data.levelFlow.objectiveLabel.empty() ? LevelObjectiveUiName(data.levelFlow.objective) : data.levelFlow.objectiveLabel.c_str());
			}
			else {
				ImGui::TextDisabled("No active route objective");
			}
		}
		ImGui::End();

		if (data.combatValid) {
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 24.0f, viewport->WorkPos.y + viewport->WorkSize.y - 118.0f), ImGuiCond_Always);
			ImGui::SetNextWindowBgAlpha(0.44f);
			if (ImGui::Begin("GameplayPlayerHud", nullptr, flags)) {
				DrawHudBar("HP", data.combatHealth, data.combatMaxHealth, ImVec4(0.78f, 0.12f, 0.10f, 1.0f), ImVec2(260.0f, 12.0f));
				DrawHudBar("STA", data.combatStamina, data.combatMaxStamina, ImVec4(0.15f, 0.76f, 0.34f, 1.0f), ImVec2(260.0f, 10.0f));
				if (data.combatAction != static_cast<int>(EcsCombatActionId::None)) {
					ImGui::Text("%s | %s", CombatActionUiName(static_cast<EcsCombatActionId>(data.combatAction)), CombatPhaseUiName(data.combatPhase));
				}
				if (data.combatStaminaRegenDelay > 0.001f) {
					ImGui::TextDisabled("Stamina recovering %.2fs", data.combatStaminaRegenDelay);
				}
			}
			ImGui::End();
		}

		if (data.combatLockOnActive) {
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + 24.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
			ImGui::SetNextWindowBgAlpha(0.42f);
			if (ImGui::Begin("GameplayLockOnHud", nullptr, flags)) {
				ImGui::Text("Locked target #%u | %.1fm", data.combatLockOnTargetEntityId, data.combatLockOnDistance);
				DrawHudBar("Enemy", data.combatLockOnHealth, data.combatLockOnMaxHealth, ImVec4(0.88f, 0.20f, 0.15f, 1.0f), ImVec2(320.0f, 10.0f));
			}
			ImGui::End();
		}

		if (data.isekaiSandboxActive || data.gameplayFocusValid) {
			ImGui::SetNextWindowPos(
				ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y - 54.0f),
				ImGuiCond_Always,
				ImVec2(0.5f, 1.0f));
			ImGui::SetNextWindowBgAlpha(data.gameplayFocusValid ? 0.66f : 0.42f);
			if (ImGui::Begin("GameplayInteractHud", nullptr, flags)) {
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
				const char* label = !data.gameplayFocusedPrompt.empty()
					? data.gameplayFocusedPrompt.c_str()
					: (data.gameplayFocusedLabel.empty() ? "Interact" : data.gameplayFocusedLabel.c_str());
				if (data.gameplayFocusValid) {
					ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.30f, 1.0f), "[E] %s", label);
					ImGui::SameLine();
					ImGui::TextDisabled("| %s %.1fm", data.gameplayFocusedKind.empty() ? "Interactable" : data.gameplayFocusedKind.c_str(), data.gameplayFocusedDistance);
				}
				else {
					ImGui::TextDisabled("[E] Move closer to a character, notice board, chest, campfire, or portal");
				}
				ImGui::PopStyleVar();
				if (data.gameplayFocusValid && (!data.gameplayFocusedState.empty() || !data.gameplayFocusedHint.empty())) {
					const char* state = data.gameplayFocusedState.empty() ? "Ready" : data.gameplayFocusedState.c_str();
					const char* hint = data.gameplayFocusedHint.empty() ? "" : data.gameplayFocusedHint.c_str();
					ImGui::TextDisabled("%s%s%s", state, hint[0] ? " | " : "", hint);
				}
			}
			ImGui::End();
		}

		if (!data.gameplayEventHistory.empty()) {
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 24.0f, viewport->WorkPos.y + 96.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
			ImGui::SetNextWindowBgAlpha(0.32f);
			if (ImGui::Begin("GameplayEventToastHud", nullptr, flags)) {
				const size_t count = data.gameplayEventHistory.size();
				const size_t start = count > 3 ? count - 3 : 0;
				for (size_t i = count; i > start; --i) {
					const std::string text = GameplayHudEventText(data.gameplayEventHistory[i - 1]);
					ImGui::Text("%s", text.c_str());
				}
			}
			ImGui::End();
		}
	}

	void DrawResourcePanel() {
		ImGui::Text("Deferred releases: %zu", GetDeferredD3D12ReleaseCount());
		ImGui::Text("ImGui descriptors: %u / %u",
			static_cast<unsigned int>(std::count(gDebugUi.descriptorUsed.begin(), gDebugUi.descriptorUsed.end(), true)),
			gDebugUi.descriptorCount);
	}

	const char* DebugUiPageName(DebugUiPage page) {
		switch (page) {
		case DebugUiPage::Overview:
			return "Overview";
		case DebugUiPage::Editor:
			return "Editor";
		case DebugUiPage::Gameplay:
			return "Gameplay";
		case DebugUiPage::Arena:
			return "Combat Node Lab";
		case DebugUiPage::SceneTools:
			return "Scene Tools";
		case DebugUiPage::AnimationIk:
			return "Animation / IK";
		case DebugUiPage::Renderer:
			return "Renderer";
		case DebugUiPage::Ecs:
			return "ECS";
		case DebugUiPage::Physics:
			return "Physics";
		case DebugUiPage::SceneQuery:
			return "Scene Query";
		case DebugUiPage::Resources:
			return "Resources";
		case DebugUiPage::Settings:
			return "Settings";
		case DebugUiPage::Input:
			return "Input";
		default:
			return "Unknown";
		}
	}

	void DrawNavigationItem(DebugUiPage page) {
		const bool selected = gDebugUi.selectedPage == page;
		if (ImGui::Selectable(DebugUiPageName(page), selected)) {
			gDebugUi.selectedPage = page;
		}
	}

	void DrawOverviewPage(const DebugUiFrameData& data) {
		const float frameMs = data.deltaTime > 0.0f ? data.deltaTime * 1000.0f : 0.0f;
		const float fps = data.deltaTime > 0.0f ? 1.0f / data.deltaTime : 0.0f;
		ImGui::Text("Runtime");
		ImGui::Separator();
		ImGui::Text("Frame %.3f ms | %.1f FPS", frameMs, fps);
		ImGui::Text("Gameplay demo %s | Stress %s", data.gameplayDemoEnabled ? "on" : "off", data.stressTestEnabled ? "on" : "off");
		ImGui::Text("StateCache %s | PaletteInstancing %s",
			data.renderStateCacheEnabled ? "on" : "off",
			data.paletteInstancingEnabled ? "on" : "off");
		ImGui::Spacing();
		ImGui::Text("Scene");
		ImGui::Separator();
		ImGui::Text("Render submissions %zu | glTF runtimes %zu", data.renderSubmissionCount, data.gltfRuntimeEntryCount);
		if (data.renderGraphBarrierBatchingEnabled) {
			ImGui::Text("RenderGraph passes %zu | resources %zu | barriers %zu -> batches %zu",
				data.renderGraphPassCount,
				data.renderGraphResourceCount,
				data.renderGraphBarrierCount,
				data.renderGraphBarrierBatchCount);
		}
		else {
			ImGui::Text("RenderGraph passes %zu | resources %zu | barriers %zu | batching off",
				data.renderGraphPassCount,
				data.renderGraphResourceCount,
				data.renderGraphBarrierCount);
		}
		ImGui::Text("ECS entities %zu | renderables %zu | stress agents %zu",
			data.ecsStats.aliveEntities,
			data.ecsStats.renderables,
			data.ecsStats.stressAgents);
		ImGui::Spacing();
		ImGui::Text("Quick controls");
		ImGui::Separator();
		ImGui::BulletText("F1 toggles this debug UI.");
		ImGui::BulletText("F2 toggles editor mode and opens/closes the editor toolbar.");
		ImGui::BulletText("Tab toggles free scene camera.");
		ImGui::BulletText("Right mouse drag controls free camera look.");
		ImGui::BulletText("[ / ] lowers / raises the free scene camera.");
		ImGui::BulletText("Editor mode: left click selects an actor; gizmo axes, plane handles, and center view-plane handle move it.");
		ImGui::BulletText("Editor mode: Shift + center/view-plane drag adjusts height.");
		ImGui::BulletText("WASD / Shift / Space / E drive the gameplay demo.");
		ImGui::BulletText("Use the left navigation to inspect one system at a time.");
		ImGui::BulletText("Editor page is the new runtime object placement shell.");
	}

	void DrawInputPanel() {
		ImGuiIO& io = ImGui::GetIO();
		ImGui::Text("Input capture");
		ImGui::Separator();
		ImGui::Text("WantCaptureKeyboard=%d", io.WantCaptureKeyboard ? 1 : 0);
		ImGui::Text("WantCaptureMouse=%d", io.WantCaptureMouse ? 1 : 0);
		ImGui::Text("UI keyboard focus=%d | mouse over UI=%d",
			gDebugUi.lastFrameKeyboardFocus ? 1 : 0,
			gDebugUi.lastFrameMouseOverControl ? 1 : 0);
		ImGui::Spacing();
		ImGui::Text("Runtime controls");
		ImGui::Separator();
		ImGui::BulletText("F1: toggle debug UI visibility");
		ImGui::BulletText("F2: toggle editor mode");
		ImGui::BulletText("Tab: toggle free scene camera");
		ImGui::BulletText("Right mouse drag: free scene camera look");
		ImGui::BulletText("[ / ]: lower / raise free scene camera");
		ImGui::BulletText("Editor mode left click/drag: pick actors and move them with axis/plane/view-plane gizmos");
		ImGui::BulletText("Editor mode Shift + center drag: vertical height adjustment");
		ImGui::BulletText("WASD: player movement, or free camera movement when Tab camera is active");
		ImGui::BulletText("Arrow keys: camera yaw/pitch debug input");
		ImGui::BulletText("Shift: sprint / fast camera");
		ImGui::BulletText("Space: gameplay jump");
		ImGui::BulletText("E: focused interaction");
	}

	void DrawAiNativeRenderDebugPanel(const DebugUiFrameData& data) {
		const char* renderDebugLabel = "Rendering DEBUG";
		ImGui::SeparatorText("AI Native Runtime");
		ImGui::Text("Workflow: %s", renderDebugLabel);
		ImGui::TextWrapped("Freeze the current gameplay frame, then attach the live ROI selector to this running process. No save, no asset overwrite.");
		if (ImGui::Button(renderDebugLabel, ImVec2(190.0f, 0.0f))) {
			gDebugUi.renderDebugRequested = true;
		}
		if (data.renderDebugFrameFrozen) {
			ImGui::SameLine();
			if (ImGui::Button("Unfreeze", ImVec2(105.0f, 0.0f))) {
				gDebugUi.renderDebugUnfreezeRequested = true;
			}
		}
		ImGui::SameLine();
		ImGui::TextColored(
			data.renderDebugFrameFrozen ? ImVec4(0.45f, 0.95f, 1.0f, 1.0f) : ImVec4(1.0f, 0.82f, 0.25f, 1.0f),
			"%s",
			data.renderDebugFrameFrozen ? "frame frozen" : "not frozen");
		if (!data.renderDebugStatus.empty()) {
			ImGui::TextWrapped("%s", data.renderDebugStatus.c_str());
		}
		if (!data.renderDebugRequestPath.empty()) {
			ImGui::TextWrapped("Request: %s", data.renderDebugRequestPath.c_str());
		}
		ImGui::TextDisabled("Next: run AttachAiRuntimeLiveRoiDiagnosisSession.ps1 or use the opened selector, draw ROI, then SendAiRuntimeLiveRoiDiagnosis.ps1 writes the report.");
	}

	void DrawSelectedDebugUiPage(const DebugUiFrameData& data) {
		ImGui::Text("%s", DebugUiPageName(gDebugUi.selectedPage));
		ImGui::Separator();
		switch (gDebugUi.selectedPage) {
		case DebugUiPage::Overview:
			DrawOverviewPage(data);
			break;
		case DebugUiPage::Editor:
			DrawEditorLauncherPanel(data);
			break;
		case DebugUiPage::Gameplay:
			DrawGameplayPanel(data);
			break;
		case DebugUiPage::Arena:
			DrawArenaPanel(data);
			break;
		case DebugUiPage::SceneTools:
			DrawDebugDrawPanel(data);
			ImGui::Spacing();
			ImGui::Separator();
			DrawPrimitivePanel(data);
			ImGui::Spacing();
			ImGui::Separator();
			DrawTerrainPanel(data);
			break;
		case DebugUiPage::AnimationIk:
			DrawAnimationIkPanel(data);
			break;
		case DebugUiPage::Renderer:
			DrawAiNativeRenderDebugPanel(data);
			ImGui::Spacing();
			ImGui::Separator();
			DrawPerformancePanel(data);
			ImGui::Spacing();
			ImGui::Separator();
			DrawPostProcessPanel();
			ImGui::Spacing();
			ImGui::Separator();
			DrawEnvironmentLightingPanel();
			ImGui::Spacing();
			ImGui::Separator();
			DrawShadowPanel(data);
				ImGui::Spacing();
				ImGui::Separator();
				DrawSSAOPanel();
				break;
		case DebugUiPage::Ecs:
			DrawEcsPanel(data);
			break;
		case DebugUiPage::Physics:
			DrawPhysicsPanel(data);
			break;
		case DebugUiPage::SceneQuery:
			DrawSceneQueryPanel(data);
			break;
		case DebugUiPage::Resources:
			DrawResourcePanel();
			break;
		case DebugUiPage::Settings:
			DrawDebugSettingsPanel();
			break;
		case DebugUiPage::Input:
			DrawInputPanel();
			break;
		default:
			DrawOverviewPage(data);
			break;
		}
	}

	void DrawStandaloneEditorWindow(const DebugUiFrameData& data) {
		if (!gDebugUi.editorMode) {
			gDebugUi.editorWindowVisible = false;
			gDebugUi.editorPaletteVisible = false;
			gDebugUi.editorInspectorVisible = false;
			gDebugUi.editorOutlinerVisible = false;
			gDebugUi.editorLegacyPanelVisible = false;
			gDebugUi.editorLevelBrowserVisible = false;
			gDebugUi.editorValidationVisible = false;
			gDebugUi.editorAssetBrowserVisible = false;
			return;
		}
		if (!gDebugUi.editorWindowVisible) {
			return;
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (viewport) {
			ImGui::SetNextWindowPos(
				ImVec2(viewport->WorkPos.x + 16.0f, viewport->WorkPos.y + 16.0f),
				ImGuiCond_FirstUseEver);
		}
		ImGui::SetNextWindowSize(ImVec2(820.0f, 150.0f), ImGuiCond_FirstUseEver);
		const ImGuiWindowFlags toolbarFlags =
			ImGuiWindowFlags_NoCollapse |
			ImGuiWindowFlags_AlwaysAutoResize;
		if (ImGui::Begin("DX12 Editor Toolbar", &gDebugUi.editorWindowVisible, toolbarFlags)) {
			DrawEditorCompactToolbar(data);
		}
		ImGui::End();

		if (gDebugUi.editorPaletteVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + 16.0f, viewport->WorkPos.y + 190.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(380.0f, 560.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Add Actor", &gDebugUi.editorPaletteVisible)) {
				DrawEditorCreateActorWindow(data);
			}
			ImGui::End();
		}

		if (gDebugUi.editorInspectorVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 392.0f, viewport->WorkPos.y + 72.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(376.0f, 540.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Inspector", &gDebugUi.editorInspectorVisible)) {
				DrawEditorInspectorWindow(data);
			}
			ImGui::End();
		}

		if (gDebugUi.editorOutlinerVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 688.0f, viewport->WorkPos.y + 72.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(280.0f, 480.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Outliner", &gDebugUi.editorOutlinerVisible)) {
				DrawEditorOutlinerWindow(data);
			}
			ImGui::End();
		}

		if (gDebugUi.editorLevelBrowserVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + 410.0f, viewport->WorkPos.y + 190.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(320.0f, 420.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Level Browser", &gDebugUi.editorLevelBrowserVisible)) {
				DrawEditorLevelBrowserWindow();
			}
			ImGui::End();
		}

		if (gDebugUi.editorAssetBrowserVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + 410.0f, viewport->WorkPos.y + 190.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(560.0f, 520.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Asset Browser", &gDebugUi.editorAssetBrowserVisible)) {
				DrawEditorAssetBrowserWindow(data);
			}
			ImGui::End();
		}

		if (gDebugUi.editorValidationVisible) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + 410.0f, viewport->WorkPos.y + 190.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(460.0f, 420.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Level Validation", &gDebugUi.editorValidationVisible)) {
				DrawEditorValidationWindow(data);
			}
			ImGui::End();
		}

		if (gDebugUi.editorLegacyPanelVisible && GetDebugRuntimeSettings().showAdvancedDebugUi) {
			if (viewport) {
				ImGui::SetNextWindowPos(
					ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.18f, viewport->WorkPos.y + 56.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowSize(ImVec2(960.0f, 560.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("DX12 Editor Legacy", &gDebugUi.editorLegacyPanelVisible)) {
				DrawEditorPanel(data);
			}
			ImGui::End();
		}
		if (!gDebugUi.editorMode) {
			gDebugUi.editorWindowVisible = false;
		}
	}

	void DrawDebugUiWindows(const DebugUiFrameData& data) {
		if (!gDebugUi.visible) {
			return;
		}
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		ImGui::SetNextWindowSize(ImVec2(1080.0f, 680.0f), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("DX12 Debug Workspace", &gDebugUi.visible)) {
			ImGui::BeginChild("DebugUiSidebar", ImVec2(172.0f, 0.0f), true);
			ImGui::Text("Workspace");
			ImGui::Separator();
			DrawNavigationItem(DebugUiPage::Overview);
			DrawNavigationItem(DebugUiPage::Editor);
			DrawNavigationItem(DebugUiPage::Gameplay);
			DrawNavigationItem(DebugUiPage::Arena);
			DrawNavigationItem(DebugUiPage::SceneTools);
			DrawNavigationItem(DebugUiPage::AnimationIk);
			DrawNavigationItem(DebugUiPage::Renderer);
			DrawNavigationItem(DebugUiPage::Ecs);
			DrawNavigationItem(DebugUiPage::Physics);
			DrawNavigationItem(DebugUiPage::SceneQuery);
			DrawNavigationItem(DebugUiPage::Resources);
			DrawNavigationItem(DebugUiPage::Settings);
			DrawNavigationItem(DebugUiPage::Input);
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Checkbox("Advanced", &settings.showAdvancedDebugUi);
			ImGui::TextWrapped("Editor mode is still lightweight, but it now supports save/load plus scene-view move gizmos. ImGui remains a request layer; Scene owns ECS edits.");
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginChild("DebugUiContent", ImVec2(0.0f, 0.0f), true);
			DrawSelectedDebugUiPage(data);
			ImGui::EndChild();
		}
		ImGui::End();
		DrawStandaloneEditorWindow(data);
		if (gDebugUi.showDemo) {
			if (ImGui::Begin("Debug UI Demo", &gDebugUi.showDemo)) {
				ImGui::TextWrapped("This project keeps a tiny in-engine demo panel instead of compiling imgui_demo.cpp, so the runtime backend stays version-safe.");
				ImGui::Separator();
				ImGui::Text("Style, input capture, docking-like debug panels, and DX12 rendering are active.");
				ImGui::Button("Sample Button");
				ImGui::SameLine();
				ImGui::Text("descriptor pool %u", gDebugUi.descriptorCount);
			}
			ImGui::End();
		}
	}

	void DrawCubeRigV1GameplayTestPanel() {
		DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
		if (!settings.cubeRigV1GameplayPanel) {
			return;
		}
		ImGuiViewport* viewport = ImGui::GetMainViewport();
		if (viewport) {
			ImGui::SetNextWindowPos(
				ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 328.0f, viewport->WorkPos.y + 72.0f),
				ImGuiCond_FirstUseEver);
		}
		ImGui::SetNextWindowSize(ImVec2(300.0f, 0.0f), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("CubeRigV1 Gameplay Test", &settings.cubeRigV1GameplayPanel, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::TextUnformatted("Player cube rig pose");
			ImGui::Separator();
			int poseMode = settings.cubeRigV1PoseMode;
			if (ImGui::RadioButton("Rest", poseMode == 0)) {
				poseMode = 0;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Sword Guard", poseMode == 1)) {
				poseMode = 1;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Slash Preview", poseMode == 2)) {
				poseMode = 2;
			}
			settings.cubeRigV1PoseMode = (std::max)(0, (std::min)(poseMode, 2));
			ImGui::Checkbox("Dump CubeRigV1 pose", &settings.cubeRigV1Dump);
			ImGui::TextDisabled("Debug opens this panel by default.");
			ImGui::TextDisabled("Release keeps it closed unless DX12_CUBE_RIG_V1_PANEL=1.");
			ImGui::TextDisabled("Legacy fallback: DX12_CUBE_RIG_V1=0.");
		}
		ImGui::End();
	}

	bool GetDebugUiClientToRenderTargetScale(float& outScaleX, float& outScaleY) {
		outScaleX = 1.0f;
		outScaleY = 1.0f;
		if (!gDebugUi.hwnd) {
			return false;
		}
		RECT clientRect = {};
		if (!GetClientRect(gDebugUi.hwnd, &clientRect)) {
			return false;
		}
		const float clientWidth = static_cast<float>((std::max)(0L, clientRect.right - clientRect.left));
		const float clientHeight = static_cast<float>((std::max)(0L, clientRect.bottom - clientRect.top));
		const float targetWidth = static_cast<float>((std::max)(1, GetD3D12ViewportWidth()));
		const float targetHeight = static_cast<float>((std::max)(1, GetD3D12ViewportHeight()));
		if (clientWidth <= 0.0f || clientHeight <= 0.0f) {
			return false;
		}
		outScaleX = targetWidth / clientWidth;
		outScaleY = targetHeight / clientHeight;
		return true;
	}

	void ApplyDebugUiRenderTargetFramebufferScale() {
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		ImGuiIO& io = ImGui::GetIO();
		if (!GetDebugUiClientToRenderTargetScale(scaleX, scaleY)) {
			io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
			return;
		}
		// Keep ImGui input in Win32/client coordinates. Only the DX12 backend
		// needs this scale to render client-sized UI into our fixed backbuffer.
		io.DisplayFramebufferScale = ImVec2(scaleX, scaleY);
	}
}

const char* DebugEditorPrefabIdFor(DebugEditorActorType actorType, PrimitiveMeshKind kind) {
	if (const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateFor(actorType, kind)) {
		return desc->prefabId.c_str();
	}
	return "primitive.cube";
}

bool DebugEditorResolvePrefabId(const std::string& prefabId, DebugEditorActorType* outActorType, PrimitiveMeshKind* outKind) {
	const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateById(prefabId);
	if (!desc) {
		return false;
	}
	if (outActorType) {
		*outActorType = desc->actorType;
	}
	if (outKind) {
		*outKind = desc->kind;
	}
	return true;
}

bool DebugEditorResolvePrefabModelPath(const std::string& prefabId, std::string* outModelPath) {
	if (!outModelPath) {
		return false;
	}
	const DebugEditorActorTemplateDesc* desc = FindEditorActorTemplateById(prefabId);
	if (!desc || desc->modelPath.empty()) {
		return false;
	}
	*outModelPath = desc->modelPath;
	return true;
}

void DebugUiRequestEditorPrefabReload() {
	gEditorPrefabFileTemplatesLoaded = false;
	LoadEditorPrefabFileTemplates(true);
}

bool InitializeDebugUiSystem(HWND hwnd) {
	const bool cubeRigV1GameplayPanel = DebugSetting_CubeRigV1GameplayPanel();
	// Keep the workspace hidden on startup so the shipped view stays clean, but
	// initialize its input-transparent shell in the Isekai profile. This makes
	// the developer-only Arena Lab reachable with F1 in a stock Release launch;
	// no gameplay HUD, editor panel, or input capture is active until the user
	// explicitly opens the workspace.
	gDebugUi.enabled = GetEnvironmentFlag(
		L"DX12_IMGUI",
		cubeRigV1GameplayPanel || IsekaiSandboxProfileEnabled());
	gDebugUi.fpsOverlay = GetEnvironmentFlag(
		L"DX12_DEBUG_FPS_OVERLAY",
		IsekaiSandboxProfileEnabled());
	gDebugUi.visible = GetEnvironmentFlag(L"DX12_IMGUI_VISIBLE", false);
	gDebugUi.showDemo = GetEnvironmentFlag(L"DX12_IMGUI_DEMO", false);
	if (!gDebugUi.enabled && !gDebugUi.fpsOverlay) {
		printf("[DebugUI] ImGui disabled. Enable with DX12_IMGUI=1.\n");
		return true;
	}
	ID3D12Device* device = GetDirect3DDevice();
	ID3D12CommandQueue* queue = GetDirect3DCommandQueue();
	if (!hwnd || !device || !queue) {
		printf("[DebugUI] ImGui init skipped: missing hwnd/device/queue.\n");
		return false;
	}
	gDebugUi.hwnd = hwnd;
	const int defaultDescriptorCount = gDebugUi.enabled ? 128 : 8;
	gDebugUi.descriptorCount = static_cast<UINT>(GetEnvironmentInt(
		L"DX12_IMGUI_DESCRIPTOR_COUNT", defaultDescriptorCount));
	if (gDebugUi.descriptorCount < 8) {
		gDebugUi.descriptorCount = 8;
	}
	gDebugUi.srvHeap = CreateDescriptorHeap(
		static_cast<int>(gDebugUi.descriptorCount),
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::FeatureOwned,
		"DebugUi.ImGuiSrvHeap",
		L"DebugUi ImGui SRV Heap");
	if (!gDebugUi.srvHeap) {
		printf("[DebugUI] Failed to create ImGui SRV descriptor heap.\n");
		return false;
	}
	gDebugUi.descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	gDebugUi.cpuBase = gDebugUi.srvHeap->GetCPUDescriptorHandleForHeapStart();
	gDebugUi.gpuBase = gDebugUi.srvHeap->GetGPUDescriptorHandleForHeapStart();
	gDebugUi.descriptorUsed.assign(gDebugUi.descriptorCount, false);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	// The independent activity lab receives UTF-8 author text, not ASCII-only
	// debug labels. Bind an installed CJK font; the authored game's UI is unchanged.
	if (GetEnvironmentFlag(L"DX12_AI_NATIVE_TEST_WORLD",false)) {
		wchar_t windowsPath[MAX_PATH]={};
		if (GetWindowsDirectoryW(windowsPath,MAX_PATH)) {
			const auto fontPath=std::filesystem::path(windowsPath)/L"Fonts"/L"msyh.ttc";
			if (std::filesystem::exists(fontPath))
				io.FontDefault=io.Fonts->AddFontFromFileTTF(fontPath.u8string().c_str(),16.0f,nullptr,io.Fonts->GetGlyphRangesChineseFull());
			else printf("[AI Native] Activity feedback CJK font unavailable: msyh.ttc\n");
		}
	}
	// Viewport/editor hotkeys own the keyboard unless a widget is explicitly active.
	// We keep text/control input, but disable global ImGui keyboard navigation so
	// arrows and camera/tool keys do not steer hidden or unfocused panels.
	io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
	ApplyDebugUiStyle();

	if (!ImGui_ImplWin32_Init(hwnd)) {
		printf("[DebugUI] ImGui Win32 backend init failed.\n");
		ImGui::DestroyContext();
		gDebugUi.enabled = false;
		gDebugUi.descriptorUsed.clear();
		gDebugUi.descriptorCount = 0;
		gDebugUi.descriptorSize = 0;
		DeferredReleaseAndNull(gDebugUi.srvHeap, "DebugUi.ImGuiSrvHeap.InitFailed");
		return false;
	}
	ImGui_ImplDX12_InitInfo initInfo = {};
	initInfo.Device = device;
	initInfo.CommandQueue = queue;
	initInfo.NumFramesInFlight = GetDefaultFrameBufferCount();
	initInfo.RTVFormat = GetBackBufferFormat();
	initInfo.DSVFormat = GetDepthStencilFormat();
	initInfo.UserData = &gDebugUi;
	initInfo.SrvDescriptorHeap = gDebugUi.srvHeap;
	initInfo.SrvDescriptorAllocFn = DebugUiAllocSrvDescriptor;
	initInfo.SrvDescriptorFreeFn = DebugUiFreeSrvDescriptor;
	if (!ImGui_ImplDX12_Init(&initInfo)) {
		printf("[DebugUI] ImGui DX12 backend init failed.\n");
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		gDebugUi.enabled = false;
		gDebugUi.descriptorUsed.clear();
		gDebugUi.descriptorCount = 0;
		gDebugUi.descriptorSize = 0;
		DeferredReleaseAndNull(gDebugUi.srvHeap, "DebugUi.ImGuiSrvHeap.InitFailed");
		return false;
	}
	gDebugUi.initialized = true;
	printf("[DebugUI] ImGui active: workspace=%d fpsOverlay=%d descriptors=%u visible=%d demo=%d.\n",
		gDebugUi.enabled ? 1 : 0,
		gDebugUi.fpsOverlay ? 1 : 0,
		gDebugUi.descriptorCount,
		gDebugUi.visible ? 1 : 0,
		gDebugUi.showDemo ? 1 : 0);
	return true;
}

bool DebugUiHandleWin32Message(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	if (!gDebugUi.enabled || !gDebugUi.initialized) {
		return false;
	}
	return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam) != 0;
}

void DebugUiBeginFrame() {
	if (!gDebugUi.initialized) {
		return;
	}
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ApplyDebugUiRenderTargetFramebufferScale();
	ImGui::NewFrame();
	if (gDebugUi.enabled) {
		ProcessEditorShortcuts();
		TickVfxPreviewAutoReplay(ImGui::GetIO().DeltaTime);
	}
}

void DebugUiRenderFrame(ID3D12GraphicsCommandList* commandList, const DebugUiFrameData& data) {
	if (!gDebugUi.initialized || !commandList) {
		return;
	}
	if (!gDebugUi.visible || !gDebugUi.enabled || gDebugUi.selectedPage!=DebugUiPage::AnimationIk)
		CubeRigLibrary::Preview()={};
	if (gDebugUi.suppressAllOverlaysFrames <= 0) {
		DrawDebugFpsOverlay();
		if (gDebugUi.enabled) {
			DrawAiPipelineHudOverlay(data);
			DrawIsekaiDevDiagnosticsOverlay(data);
			DrawGameplayHudOverlay(data);
			DrawGameplayPromptOverlay(data);
			DrawCubeRigV1GameplayTestPanel();
			DrawDebugUiWindows(data);
			if (gDebugUi.visible || GetEnvironmentFlag(L"DX12_CLOTH_COURSE_PANEL", false))
				GetGameplayClothSystem().DrawDebugPanel();
			DrawEditorSelectionMarqueeOverlay();
		}
	}
	else {
		--gDebugUi.suppressAllOverlaysFrames;
	}
	const bool anyDebugUiControlVisible =
		gDebugUi.visible ||
		GetEnvironmentFlag(L"DX12_CLOTH_COURSE_PANEL", false) ||
		DebugSetting_CubeRigV1GameplayPanel();
	gDebugUi.lastFrameMouseOverControl =
		anyDebugUiControlVisible &&
		(ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) ||
			ImGui::IsAnyItemHovered() ||
			ImGui::IsAnyItemActive());
	gDebugUi.lastFrameKeyboardFocus =
		anyDebugUiControlVisible &&
		(ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow) ||
			ImGui::IsAnyItemActive() ||
			ImGui::GetIO().WantTextInput);
	if (gDebugUi.enabled) {
		ProcessDebugUiTexturePreviewUploads(commandList);
	}
	ImGui::Render();
	ID3D12DescriptorHeap* heaps[] = { gDebugUi.srvHeap };
	commandList->SetDescriptorHeaps(_countof(heaps), heaps);
	ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commandList);
}

void DebugUiShutdownAfterGpuIdle() {
	if (!gDebugUi.enabled && !gDebugUi.srvHeap) {
		return;
	}
	WaitForGpuIdle();
	if (gDebugUi.initialized) {
		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
	}
	gDebugUi.initialized = false;
	gDebugUi.enabled = false;
	gDebugUi.fpsOverlay = false;
	gDebugUi.hwnd = nullptr;
	for (DebugUiTexturePreview& preview : gDebugUi.texturePreviews) {
		DeferredReleaseAndNull(preview.texture, "DebugUi.TexturePreview");
	}
	gDebugUi.texturePreviews.clear();
	gDebugUi.descriptorUsed.clear();
	gDebugUi.descriptorCount = 0;
	gDebugUi.descriptorSize = 0;
	DeferredReleaseAndNull(gDebugUi.srvHeap, "DebugUi.ImGuiSrvHeap");
}

bool DebugUiIsEnabled() {
	return gDebugUi.enabled && gDebugUi.initialized;
}

bool DebugUiHasRenderOutput() {
	return gDebugUi.initialized;
}

bool DebugUiIsVisible() {
	return DebugUiIsEnabled() && gDebugUi.visible;
}

void DebugUiSetVisible(bool visible) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	gDebugUi.visible = visible;
}

bool DebugUiWantsCaptureInput() {
	if (!DebugUiIsEnabled()) {
		return false;
	}
	ImGuiIO& io = ImGui::GetIO();
	const bool keyboardCaptured =
		gDebugUi.lastFrameKeyboardFocus &&
		(io.WantCaptureKeyboard || io.WantTextInput || ImGui::IsAnyItemActive());
	const bool mouseCaptured =
		io.WantCaptureMouse ||
		((gDebugUi.visible || DebugSetting_CubeRigV1GameplayPanel()) &&
			(gDebugUi.lastFrameMouseOverControl || gDebugUi.lastFrameKeyboardFocus));
	return keyboardCaptured || mouseCaptured;
}

DebugEditorViewportInputState DebugUiGetEditorViewportInputState() {
	DebugEditorViewportInputState state = {};
	if (!DebugUiIsEditorModeEnabled()) {
		return state;
	}
	ImGuiIO& io = ImGui::GetIO();
	float scaleX = 1.0f;
	float scaleY = 1.0f;
	GetDebugUiClientToRenderTargetScale(scaleX, scaleY);
	state.mousePosition = { io.MousePos.x * scaleX, io.MousePos.y * scaleY };
	state.mouseDelta = { io.MouseDelta.x * scaleX, io.MouseDelta.y * scaleY };
	state.leftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	state.leftDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	state.leftReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
	state.rightDown = ImGui::IsMouseDown(ImGuiMouseButton_Right);
	state.shiftDown = io.KeyShift;
	state.ctrlDown = io.KeyCtrl;
	state.blockedByUiControl = gDebugUi.visible && gDebugUi.lastFrameMouseOverControl;
	const float width = static_cast<float>((std::max)(1, GetD3D12ViewportWidth()));
	const float height = static_cast<float>((std::max)(1, GetD3D12ViewportHeight()));
	state.valid =
		std::isfinite(state.mousePosition.x) &&
		std::isfinite(state.mousePosition.y) &&
		state.mousePosition.x >= 0.0f &&
		state.mousePosition.y >= 0.0f &&
		state.mousePosition.x < width &&
		state.mousePosition.y < height;
	return state;
}

bool DebugUiIsEditorViewportBlockedByUi() {
	return DebugUiIsEditorModeEnabled() && gDebugUi.visible && gDebugUi.lastFrameMouseOverControl;
}

void DebugUiToggleVisible() {
	if (!DebugUiIsEnabled()) {
		return;
	}
	gDebugUi.visible = !gDebugUi.visible;
}

void DebugUiSuppressAllOverlaysForFrames(int frameCount) {
	if (!DebugUiHasRenderOutput()) {
		return;
	}
	gDebugUi.suppressAllOverlaysFrames = (std::max)(gDebugUi.suppressAllOverlaysFrames, (std::max)(0, frameCount));
}

void DebugUiSetEditorModeEnabled(bool enabled) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	SetEditorModeEnabledInternal(enabled, false);
}

bool DebugUiConsumePrimitiveSpawnRequest(PrimitiveMeshKind* outKind) {
	if (!gDebugUi.primitiveSpawnRequested) {
		return false;
	}
	if (outKind) {
		*outKind = gDebugUi.primitiveSpawnKind;
	}
	gDebugUi.primitiveSpawnRequested = false;
	return true;
}

bool DebugUiConsumeEditorPrimitiveCreateRequest(DebugEditorPrimitiveCreateRequest* outRequest) {
	if (!gDebugUi.editorCreateRequested) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.editorCreateRequest;
	}
	gDebugUi.editorCreateRequested = false;
	gDebugUi.editorCreateRequest = {};
	return true;
}

bool DebugUiConsumeEditorEntityUpdateRequest(DebugEditorEntityUpdateRequest* outRequest) {
	if (!gDebugUi.editorEntityUpdateRequested) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.editorEntityUpdateRequest;
	}
	gDebugUi.editorEntityUpdateRequested = false;
	gDebugUi.editorEntityUpdateRequest = {};
	return true;
}

bool DebugUiConsumeEditorEditCommandRequest(DebugEditorEditCommandRequest* outRequest) {
	if (!gDebugUi.editorEditCommandRequested) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.editorEditCommandRequest;
	}
	gDebugUi.editorEditCommandRequested = false;
	gDebugUi.editorEditCommandRequest = {};
	return true;
}

bool DebugUiConsumeEditorLevelCommandRequest(DebugEditorLevelCommandRequest* outRequest) {
	if (!gDebugUi.editorLevelCommandRequested) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.editorLevelCommandRequest;
	}
	gDebugUi.editorLevelCommandRequested = false;
	gDebugUi.editorLevelCommandRequest = {};
	return true;
}

DebugTerrainBrushSettings DebugUiGetTerrainBrushSettings() {
	if (!DebugUiIsEnabled()) {
		return {};
	}
	gDebugUi.terrainBrush.radius = (std::max)(0.25f, (std::min)(gDebugUi.terrainBrush.radius, 32.0f));
	gDebugUi.terrainBrush.strength = (std::max)(0.01f, (std::min)(gDebugUi.terrainBrush.strength, 12.0f));
	gDebugUi.terrainBrush.paintLayer = (std::min)(gDebugUi.terrainBrush.paintLayer, 3u);
	return gDebugUi.terrainBrush;
}

bool DebugUiConsumeTerrainCommandRequest(DebugTerrainCommandRequest* outRequest) {
	if (!gDebugUi.terrainCommandRequested) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.terrainCommandRequest;
	}
	gDebugUi.terrainCommandRequested = false;
	gDebugUi.terrainCommandRequest = {};
	return true;
}

bool DebugUiConsumeCombatTrainingResetRequest() {
	if (!gDebugUi.combatTrainingResetRequested) {
		return false;
	}
	gDebugUi.combatTrainingResetRequested = false;
	return true;
}

bool DebugUiConsumeCombatDataReloadRequest() {
	if (!gDebugUi.combatDataReloadRequested) {
		return false;
	}
	gDebugUi.combatDataReloadRequested = false;
	return true;
}

bool DebugUiConsumeArenaRosterRequest(DebugArenaRosterRequest* outRequest) {
	if (!gDebugUi.arenaRosterRequested || !gDebugUi.arenaRosterRequest.valid) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.arenaRosterRequest;
	}
	gDebugUi.arenaRosterRequested = false;
	gDebugUi.arenaRosterRequest = {};
	return true;
}

void DebugUiSetArenaRosterStatus(const char* status) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	gDebugUi.arenaRosterStatus = status ? status : "";
}

bool DebugUiConsumePlayerKillRequest() {
	if (!gDebugUi.playerKillRequested) {
		return false;
	}
	gDebugUi.playerKillRequested = false;
	return true;
}

bool DebugUiConsumePlayerRespawnRequest() {
	if (!gDebugUi.playerRespawnRequested) {
		return false;
	}
	gDebugUi.playerRespawnRequested = false;
	return true;
}

bool DebugUiConsumePlayerCombatArtSlotRequest(DebugPlayerCombatArtSlotRequest* outRequest) {
	if (!gDebugUi.playerCombatArtSlotRequested || !gDebugUi.playerCombatArtSlotRequest.valid) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.playerCombatArtSlotRequest;
	}
	gDebugUi.playerCombatArtSlotRequested = false;
	gDebugUi.playerCombatArtSlotRequest = {};
	return true;
}

bool DebugUiConsumeVfxTestRequest(DebugVfxTestRequest* outRequest) {
	if (!gDebugUi.vfxTestRequested || !gDebugUi.vfxTestRequest.valid) {
		return false;
	}
	if (outRequest) {
		*outRequest = gDebugUi.vfxTestRequest;
	}
	gDebugUi.vfxTestRequested = false;
	gDebugUi.vfxTestRequest = {};
	return true;
}

void DebugUiQueueVfxGraphTest(const std::string& graphPath) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	QueueVfxGraphTest(graphPath);
}

bool DebugUiConsumeRenderDebugRequest() {
	if (!gDebugUi.renderDebugRequested) {
		return false;
	}
	gDebugUi.renderDebugRequested = false;
	return true;
}

bool DebugUiConsumeRenderDebugUnfreezeRequest() {
	if (!gDebugUi.renderDebugUnfreezeRequested) {
		return false;
	}
	gDebugUi.renderDebugUnfreezeRequested = false;
	return true;
}

EcsCombatFeedbackSettings DebugUiGetCombatFeedbackSettings() {
	if (!DebugUiIsEnabled()) {
		return {};
	}
	EcsCombatFeedbackSettings& settings = gDebugUi.combatFeedbackSettings;
	settings.lightHitStopSeconds = (std::max)(0.0f, (std::min)(settings.lightHitStopSeconds, 0.160f));
	settings.heavyHitStopSeconds = (std::max)(0.0f, (std::min)(settings.heavyHitStopSeconds, 0.220f));
	settings.deathHitStopSeconds = (std::max)(0.0f, (std::min)(settings.deathHitStopSeconds, 0.300f));
	settings.cameraShakeStrength = (std::max)(0.0f, (std::min)(settings.cameraShakeStrength, 0.180f));
	settings.cameraShakeDuration = (std::max)(0.0f, (std::min)(settings.cameraShakeDuration, 0.500f));
	settings.damageNumberLifetime = (std::max)(0.10f, (std::min)(settings.damageNumberLifetime, 2.00f));
	settings.damageNumberRiseSpeed = (std::max)(0.0f, (std::min)(settings.damageNumberRiseSpeed, 3.0f));
	return settings;
}

bool DebugUiIsEditorModeEnabled() {
	return DebugUiIsEnabled() && gDebugUi.editorMode;
}

uint32_t DebugUiGetEditorSelectedEntityId() {
	return DebugUiIsEnabled() ? gDebugUi.editorSelectedEntityId : 0;
}

size_t DebugUiGetEditorSelectedEntityCount() {
	if (!DebugUiIsEnabled()) {
		return 0;
	}
	return gDebugUi.editorSelectedEntityIds.empty()
		? (gDebugUi.editorSelectedEntityId != 0 ? 1 : 0)
		: gDebugUi.editorSelectedEntityIds.size();
}

std::vector<uint32_t> DebugUiGetEditorSelectedEntityIds() {
	if (!DebugUiIsEnabled()) {
		return {};
	}
	return CurrentEditorSelectionTargets();
}

void DebugUiSetEditorSelectedEntityId(uint32_t entityId) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	SetEditorSelectionSingle(entityId);
}

void DebugUiSetEditorSelectedEntityIds(const std::vector<uint32_t>& entityIds, uint32_t primaryEntityId) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	SetEditorSelectionList(entityIds, primaryEntityId);
}

void DebugUiToggleEditorSelectedEntityId(uint32_t entityId) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	ToggleEditorSelection(entityId);
}

void DebugUiSetEditorSelectionMarquee(bool active, const DirectX::XMFLOAT2& start, const DirectX::XMFLOAT2& end) {
	if (!DebugUiIsEnabled()) {
		return;
	}
	gDebugUi.editorSelectionMarqueeActive = active;
	gDebugUi.editorSelectionMarqueeStart = start;
	gDebugUi.editorSelectionMarqueeEnd = end;
}

DebugEditorGizmoSettings DebugUiGetEditorGizmoSettings() {
	return DebugUiIsEnabled() ? gDebugUi.editorGizmo : DebugEditorGizmoSettings{};
}

DebugEditorObjCompoundColliderPreviewSettings DebugUiGetEditorObjCompoundColliderPreviewSettings() {
	return DebugUiIsEnabled() ? gDebugUi.editorObjCompoundColliderPreview : DebugEditorObjCompoundColliderPreviewSettings{};
}

bool DebugUiConsumePhysicsImpulseRequest(float* outStrength) {
	if (!gDebugUi.physicsImpulseRequested) {
		return false;
	}
	if (outStrength) {
		*outStrength = gDebugUi.physicsImpulseStrength;
	}
	gDebugUi.physicsImpulseRequested = false;
	return true;
}

bool DebugUiGetPhysicsForceState(float* outStrength) {
	if (!gDebugUi.physicsForceActive) {
		return false;
	}
	if (outStrength) {
		*outStrength = gDebugUi.physicsForceStrength;
	}
	return true;
}
