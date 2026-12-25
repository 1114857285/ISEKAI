/*
Interview Review Notes / 面接レビュー注釈
JP: AI Bridge のライブ観測・コマンド入口です。デモではゲーム内 Editor 操作と結果フィードバックをここで接続します。
EN: AI Bridge live observation and command ingress. Demos use this path to connect in-game editor actions with feedback.
Focus: AI Bridge live command and observation path.
*/

#pragma once

#include "AiBridgeObservationWriter.h"
#include "AiBridgeCommandReader.h"
#include "AiRequestLifecycleController.h"
#include "AiRequestLifecycleRegistry.h"

#include <DirectXMath.h>
#include <cstdint>
#include <string>
#include <vector>

struct AiBridgeConfig {
	bool enabled = false;
	bool commandsEnabled = true;
	bool log = false;
	float observeHz = 5.0f;
	std::wstring directory = L"Res/AiBridge";
};

// JP: これは外部公開 API ではなく、ローカル demo / validation 用の軽量 bridge
//     command set です。AI Runtime 本線とは分け、古い file bridge の互換口として扱います。
// EN: This is a lightweight local demo/validation bridge command set, not the
//     final external API. It remains separate from the AI Runtime mainline.
enum class AiBridgeCommandType {
	Unknown,
	Ping,
	KillPlayer,
	RespawnPlayer,
	ResetCombat,
	ReloadCombatData,
	SetDebugUiVisible,
	TeleportPlayer,
	SetPlayerInputIntent,
	MovePlayerToPoint,
	CirclePlayerAnchor,
	ClearPlayerIntent,
	PerformPlayerAction,
	SetEditorMode,
	EditorSpawnTemporaryPrimitive,
	EditorSelectEntity,
	EditorTranslateSelectedTemporary,
	EditorSetSelectedTemporaryTransform,
	EditorInspectSelection,
	EditorSetObserverCamera,
	EditorCreateTemporaryBox,
	EditorSetTemporaryObjectTransform,
	EditorSetCameraView,
	EditorInspectTemporaryObjects,
	EditorResetTemporaryObjects,
	EditorVfxPreviewDraftTemporary,
	IsekaiDraftOverworldNode,
	IsekaiDraftBuildingBlock,
	IsekaiClearDrafts,
	RenderDiagnoseRoiLightingColor,
	AiNativeDescribe,
	AiNativeInvoke,
	AiNativePoll,
	AiNativeCancel,
	SetRuntimeFrameFreeze
};

// JP: 1 行 JSON command を Scene が扱いやすい C++ データに変換した形です。
//     Editor 系は temporary/no-save を前提にし、展示で安全に見せるための入口です。
// EN: Parsed form of one JSON command line. Editor commands are designed around
//     temporary/no-save operations so live demos remain safe.
struct AiBridgeCommand {
	AiBridgeCommandType type = AiBridgeCommandType::Unknown;
	uint64_t lifecycleId = 0;
	uint64_t lifecycleCreatedAtUnixMs = 0;
	uint64_t lifecycleTimeoutBudgetMs = 30000;
	uint64_t lifecycleTimeoutAtUnixMs = 0;
	std::string raw;
	std::string command;
	std::string requestId;
	std::string correlationId;
	std::string aiIntent;
	std::string action;
	std::string selector;
	std::string sourcePath;
	std::string outputPath;
	std::string profile;
	// Optional observer presentation only; never changes draft geometry/collision.
	std::string editorPreviewMode;
	std::string userQuestion;
	std::string draftKind;
	std::string displayName;
	std::string blockId;
	std::string contractVersion;
	std::string capabilityId;
	std::string capabilityVersion;
	std::string method;
	std::string requestedAccess;
	std::string sessionId;
	std::string transactionId;
	std::string payloadJson;
	std::string targetRequestId;
	uint32_t entityId = 0;
	bool hasEntityId = false;
	uint32_t emitterIndex = 0;
	bool hasEmitterIndex = false;
	bool boolValue = false;
	bool hasBoolValue = false;
	uint32_t roiX = 0;
	uint32_t roiY = 0;
	uint32_t roiWidth = 0;
	uint32_t roiHeight = 0;
	bool hasRoi = false;
	bool reviveEnemies = true;
	bool hasAllowMutation = false;
	bool allowMutation = true;
	bool hasPosition = false;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	bool hasLookAt = false;
	DirectX::XMFLOAT3 lookAt = { 0.0f, 0.0f, 0.0f };
	bool hasCameraPosition = false;
	DirectX::XMFLOAT3 cameraPosition = { 0.0f, 0.0f, 0.0f };
	bool hasViewDirection = false;
	DirectX::XMFLOAT3 viewDirection = { 0.0f, -0.18f, 1.0f };
	bool hasDeltaPosition = false;
	DirectX::XMFLOAT3 deltaPosition = { 0.0f, 0.0f, 0.0f };
	bool hasRotationEulerRadians = false;
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	bool hasScale = false;
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	bool hasMoveAxis = false;
	DirectX::XMFLOAT2 moveAxis = { 0.0f, 0.0f };
	bool hasTargetXZ = false;
	DirectX::XMFLOAT2 targetXZ = { 0.0f, 0.0f };
	bool hasAnchorXZ = false;
	DirectX::XMFLOAT2 anchorXZ = { 0.0f, 0.0f };
	bool sprint = false;
	bool hasSprint = false;
	bool interactHeld = false;
	bool hasInteractHeld = false;
	bool clockwise = true;
	bool hasClockwise = false;
	float durationSeconds = 0.0f;
	bool hasDurationSeconds = false;
	float radius = 0.0f;
	bool hasRadius = false;
	float stopDistance = 0.0f;
	bool hasStopDistance = false;
	float emissiveScale = 0.0f;
	bool hasEmissiveScale = false;
	float bloomScale = 0.0f;
	bool hasBloomScale = false;
	float sizeScale = 0.0f;
	bool hasSizeScale = false;
	float burstScale = 0.0f;
	bool hasBurstScale = false;
	std::string shapeOverride;
	bool hasShapeOverride = false;
	std::string facingOverride;
	bool hasFacingOverride = false;
	std::string blendOverride;
	bool hasBlendOverride = false;
	std::string sortOverride;
	bool hasSortOverride = false;
	DirectX::XMFLOAT4 colorTint = { 1.0f, 1.0f, 1.0f, 1.0f };
	bool hasColorTint = false;
	bool addCollider = false;
	bool hasAddCollider = false;
	float spawnRate = 0.0f;
	bool hasSpawnRate = false;
	float vfxDuration = 0.0f;
	bool hasVfxDuration = false;
	float lifetimeMin = 0.0f;
	bool hasLifetimeMin = false;
	float lifetimeMax = 0.0f;
	bool hasLifetimeMax = false;
	float velocityMin = 0.0f;
	bool hasVelocityMin = false;
	float velocityMax = 0.0f;
	bool hasVelocityMax = false;
	float velocityConeDeg = 0.0f;
	bool hasVelocityConeDeg = false;
	float gravity = 0.0f;
	bool hasGravity = false;
	float drag = 0.0f;
	bool hasDrag = false;
	float startSize = 0.0f;
	bool hasStartSize = false;
	float endSize = 0.0f;
	bool hasEndSize = false;
	float aspectRatio = 0.0f;
	bool hasAspectRatio = false;
	float angularVelocity = 0.0f;
	bool hasAngularVelocity = false;
	float emissive = 0.0f;
	bool hasEmissive = false;
	float bloom = 0.0f;
	bool hasBloom = false;
	float softness = 0.0f;
	bool hasSoftness = false;
	float depthFade = 0.0f;
	bool hasDepthFade = false;
	float noiseScale = 0.0f;
	bool hasNoiseScale = false;
	float dissolve = 0.0f;
	bool hasDissolve = false;
	float distortion = 0.0f;
	bool hasDistortion = false;
	uint32_t burstCount = 0;
	bool hasBurstCount = false;
	uint32_t atlasColumns = 0;
	bool hasAtlasColumns = false;
	uint32_t atlasRows = 0;
	bool hasAtlasRows = false;
	uint32_t atlasFrameCount = 0;
	bool hasAtlasFrameCount = false;
	float flipbookFps = 0.0f;
	bool hasFlipbookFps = false;
	bool flipbookRandomStart = false;
	bool hasFlipbookRandomStart = false;
	bool twoSided = false;
	bool hasTwoSided = false;
	uint32_t ribbonSegments = 0;
	bool hasRibbonSegments = false;
	float ribbonLength = 0.0f;
	bool hasRibbonLength = false;
	float ribbonTaper = 0.0f;
	bool hasRibbonTaper = false;
	float ribbonArc = 0.0f;
	bool hasRibbonArc = false;
	float ribbonNoise = 0.0f;
	bool hasRibbonNoise = false;
	float ribbonUvScale = 0.0f;
	bool hasRibbonUvScale = false;
	bool beamMode = false;
	bool hasBeamMode = false;
	float beamLength = 0.0f;
	bool hasBeamLength = false;
	float beamTangentStrength = 0.0f;
	bool hasBeamTangentStrength = false;
	float beamEndpointJitter = 0.0f;
	bool hasBeamEndpointJitter = false;
	bool curlNoise = false;
	bool hasCurlNoise = false;
	bool vortex = false;
	bool hasVortex = false;
	bool dynamicMaterial = false;
	bool hasDynamicMaterial = false;
	bool orbit = false;
	bool hasOrbit = false;
	float curlNoiseStrength = 0.0f;
	bool hasCurlNoiseStrength = false;
	float curlNoiseFrequency = 0.0f;
	bool hasCurlNoiseFrequency = false;
	float vortexStrength = 0.0f;
	bool hasVortexStrength = false;
	float vortexRadius = 0.0f;
	bool hasVortexRadius = false;
	float orbitStrength = 0.0f;
	bool hasOrbitStrength = false;
	float dynamicMaterialScale = 0.0f;
	bool hasDynamicMaterialScale = false;
	DirectX::XMFLOAT3 vfxLocalOffset = { 0.0f, 0.0f, 0.0f };
	bool hasVfxLocalOffset = false;
	DirectX::XMFLOAT3 vfxLocalJitter = { 0.0f, 0.0f, 0.0f };
	bool hasVfxLocalJitter = false;
};

class AiBridgeSystem {
public:
	bool Initialize(const AiBridgeConfig& config);
	void Shutdown();
	// Scene binds this to the same Host-owned journal after both initialize.
	// Unbind before Host shutdown/reinitialization; no second Bridge logger.
	void BindDataChangeJournal(AiDataChangeJournal* journal, uint64_t sessionId,
		AiDataTextEvidenceStore* textStore = nullptr);

	bool IsEnabled() const { return mConfig.enabled; }
	bool CommandsEnabled() const { return mConfig.enabled && mConfig.commandsEnabled; }
	bool TickObservationTimer(float deltaTime);

	std::vector<AiBridgeCommand> PollCommands();
	void WriteObservationJson(std::string jsonLine);
	void WriteCommandResult(const AiBridgeCommand& command, bool ok, const std::string& message);
	void WriteEventJson(const std::string& jsonLine);

	const AiBridgeConfig& GetConfig() const { return mConfig; }

private:
	AiBridgeConfig mConfig = {};
	std::wstring mObservePath;
	AiBridgeObservationWriter mObservationWriter;
	std::wstring mCommandsPath;
	std::wstring mResultsPath;
	std::wstring mLifecyclePath;
	std::wstring mSessionPath;
	uint64_t mCommandReadOffset = 0;
	float mObserveAccumulator = 0.0f;
	uint64_t mSessionId = 0;
	uint64_t mObservationSequence = 0;
	uint64_t mCommandSequence = 0;
	uint64_t mLifecycleSequence = 0;
	// Allocated process-wide on Initialize; distinct Bridge lifetimes never share it.
	uint64_t mDataProducerGeneration = 0;
	AiRequestLifecycleRegistry mLifecycleRegistry;
	AiRequestLifecycleController mLifecycleController;
	// Destroy this before the session path/offset its source closure reads.
	AiBridgeCommandReader mCommandReader;

	AiBridgeCommandReader::Rows ReadCommandRows();
	void WriteLifecycleIngress(const AiBridgeCommand& command);
	void WriteLifecycleResult(const AiBridgeCommand& command, bool ok, const std::string& message);
	void WriteCommandSafetyBlocked(const AiBridgeCommand& command, const std::string& errorCode, const std::string& message);
};

std::string AiBridgeEscapeJson(const std::string& value);
