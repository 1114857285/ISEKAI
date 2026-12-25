/*
Interview Review Notes / 面接レビュー注釈
JP: 人間向けデバッグ UI と AI デモ HUD の層です。表示は観測用で、AI の安全境界とは分離します。
EN: Human debug UI and AI demo HUD layer. Display is for observation and remains separated from AI safety boundaries.
Focus: debug UI and AI demo HUD.
*/

#pragma once

#include "DebugDrawSystem.h"
#include "BattlefieldComputeTypes.h"
#include "EcsSystems.h"
#include "EcsWorld.h"
#include "EffectsSystem.h"
#include "LivingWorldTypes.h"
#include "PhysicsWorld.h"
#include "PrimitiveRenderer.h"
#include "ShadowRenderer.h"
#include "StaticWorldLayer.h"
#include "TerrainRenderer.h"

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class DebugEditorActorType {
	Primitive,
	PlayerStart,
	Door,
	Portal,
	Trigger,
	Switch,
	MovingPlatform,
	DynamicProp,
	GltfGirl,
	GltfMordred,
	ModelProp,
	Checkpoint,
	EncounterVolume,
	ObjectiveTrigger,
	LevelExit,
	EnemySpawn,
	Camp,
	RestPoint,
	HuntTarget,
	MonsterTerritory,
	TrackMarker,
	ResourceNode,
	Landmark,
	Shortcut,
	ShortcutGate,
	SealGate,
	Relic,
	Echo,
	EliteGuard,
	RouteExit,
	PointLight,
	Count
};

enum class DebugEditorPrefabCategory {
	Primitive,
	Physics,
	Gameplay,
	Character,
	Model,
	Lighting,
	Display,
	Count
};

struct DebugEditorPrimitiveCreateRequest {
	bool valid = false;
	std::string prefabId = "primitive.cube";
	std::string modelPath;
	DebugEditorActorType actorType = DebugEditorActorType::Primitive;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.5f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	std::string baseColorTexturePath;
	std::string normalTexturePath;
	std::string roughnessTexturePath;
	std::string metallicTexturePath;
	std::string aoTexturePath;
	std::string emissiveTexturePath;
	float textureTiling = 1.0f;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
	DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 6.0f };
	DirectX::XMFLOAT3 pingPongAxis = { 1.0f, 0.0f, 0.0f };
	float pingPongAmplitude = 2.0f;
	float pingPongSpeed = 0.75f;
	DirectX::XMFLOAT3 lightColor = { 1.0f, 0.72f, 0.42f };
	float lightRadius = 8.0f;
	float lightIntensity = 24.0f;
	bool lightEnabled = true;
	bool lightCastShadows = false;
	bool addCollider = true;
	EcsColliderShape colliderShape = EcsColliderShape::Box;
	bool dynamicBody = false;
	bool trigger = false;
};

struct DebugEditorCompoundColliderPartInfo {
	uint32_t entityId = 0;
	std::string name;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
};

struct DebugEditorObjCompoundColliderPreviewSettings {
	bool enabled = true;
	bool xray = true;
	int highlightIndex = -1;
};

struct DebugEditorEntityInfo {
	uint32_t entityId = 0;
	std::string name;
	std::string prefabId;
	std::string modelPath;
	DebugEditorActorType actorType = DebugEditorActorType::Primitive;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	std::string baseColorTexturePath;
	std::string normalTexturePath;
	std::string roughnessTexturePath;
	std::string metallicTexturePath;
	std::string aoTexturePath;
	std::string emissiveTexturePath;
	float textureTiling = 1.0f;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 6.0f };
	DirectX::XMFLOAT3 pingPongAxis = { 1.0f, 0.0f, 0.0f };
	float pingPongAmplitude = 0.0f;
	float pingPongSpeed = 0.0f;
	DirectX::XMFLOAT3 lightColor = { 1.0f, 0.72f, 0.42f };
	float lightRadius = 8.0f;
	float lightIntensity = 24.0f;
	bool lightEnabled = false;
	bool lightCastShadows = false;
	uint32_t parentEntityId = 0;
	size_t childCount = 0;
	bool visible = true;
	bool editorOwned = false;
	bool hasPrimitive = false;
	bool hasStaticModel = false;
	bool hasGltf = false;
	bool hasCollider = false;
	EcsColliderShape colliderShape = EcsColliderShape::Box;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
	bool trigger = false;
	bool dynamicBody = false;
	bool locked = false;
	std::vector<DebugEditorCompoundColliderPartInfo> compoundColliderParts;
	size_t diagnosticWarningCount = 0;
	size_t diagnosticErrorCount = 0;
};

enum class DebugEditorModelAssetKind {
	Unknown,
	Gltf,
	Obj
};

struct DebugEditorModelAssetInfo {
	std::string prefabId;
	std::string displayName;
	std::string modelPath;
	DebugEditorModelAssetKind kind = DebugEditorModelAssetKind::Unknown;
	bool templateFound = false;
	bool runtimeLoaded = false;
	bool materialColor = false;
	bool diffuseTexture = false;
	bool normalTexture = false;
	bool roughnessTexture = false;
	bool metallicTexture = false;
	bool aoTexture = false;
	bool emissiveTexture = false;
	size_t vertexCount = 0;
	size_t indexCount = 0;
	size_t instanceCount = 0;
	size_t collisionPartCount = 0;
	DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	std::string diffuseTexturePath;
	std::string normalTexturePath;
	std::string roughnessTexturePath;
	std::string metallicTexturePath;
	std::string aoTexturePath;
	std::string emissiveTexturePath;
};

enum class DebugEditorDiagnosticSeverity {
	Info,
	Warning,
	Error
};

enum class DebugEditorDiagnosticKind {
	General,
	MissingPlayerStart,
	MissingCheckpoint,
	MissingEncounter,
	MissingLevelExit,
	MissingEnemySpawn,
	MissingCamp,
	MissingHuntTarget,
	MissingMonsterTerritory,
	NearZeroScale,
	MissingModelPath,
	RuntimeModelMissing,
	MissingObjTexture,
	ColliderInvalid,
	PhysicsAuthoringConflict,
	GameplayAuthoring
};

struct DebugEditorDiagnosticInfo {
	DebugEditorDiagnosticSeverity severity = DebugEditorDiagnosticSeverity::Info;
	DebugEditorDiagnosticKind kind = DebugEditorDiagnosticKind::General;
	uint32_t entityId = 0;
	std::string title;
	std::string detail;
	bool sceneHighlight = false;
};

struct DebugEditorEntityUpdateRequest {
	bool valid = false;
	uint32_t entityId = 0;
	std::string name;
	std::string modelPath;
	bool mergeUndo = false;
	DebugEditorActorType actorType = DebugEditorActorType::Primitive;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	std::string baseColorTexturePath;
	std::string normalTexturePath;
	std::string roughnessTexturePath;
	std::string metallicTexturePath;
	std::string aoTexturePath;
	std::string emissiveTexturePath;
	float textureTiling = 1.0f;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 6.0f };
	DirectX::XMFLOAT3 pingPongAxis = { 1.0f, 0.0f, 0.0f };
	float pingPongAmplitude = 0.0f;
	float pingPongSpeed = 0.0f;
	DirectX::XMFLOAT3 lightColor = { 1.0f, 0.72f, 0.42f };
	float lightRadius = 8.0f;
	float lightIntensity = 24.0f;
	bool lightEnabled = false;
	bool lightCastShadows = false;
	bool hasCollider = true;
	EcsColliderShape colliderShape = EcsColliderShape::Box;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
	bool trigger = false;
	bool dynamicBody = false;
	bool visible = true;
	bool locked = false;
};

enum class DebugEditorEditCommandKind {
	None,
	Copy,
	Paste,
	Duplicate,
	Delete,
	Undo,
	Redo,
	FrameSelected,
	DropToGround,
	ResetTransform,
	SaveSelectionAsPrefab,
	MakeParent,
	ClearParent
};

struct DebugEditorEditCommandRequest {
	bool valid = false;
	DebugEditorEditCommandKind kind = DebugEditorEditCommandKind::None;
	std::vector<uint32_t> targetEntityIds;
	uint32_t parentEntityId = 0;
};

enum class DebugEditorGizmoMode {
	Move,
	Rotate,
	Scale
};

enum class DebugEditorGizmoSpace {
	World,
	Local
};

enum class DebugEditorGizmoPivot {
	Primary,
	Center
};

struct DebugEditorGizmoSettings {
	DebugEditorGizmoMode mode = DebugEditorGizmoMode::Move;
	DebugEditorGizmoSpace space = DebugEditorGizmoSpace::World;
	DebugEditorGizmoPivot pivot = DebugEditorGizmoPivot::Primary;
	bool positionSnap = false;
	bool rotationSnap = false;
	bool scaleSnap = false;
	float positionSnapSize = 0.5f;
	float rotationSnapDegrees = 15.0f;
	float scaleSnapStep = 0.25f;
};

enum class DebugEditorLevelCommandKind {
	None,
	NewLevel,
	SaveLevel,
	LoadLevel,
	SwitchLevel
};

struct DebugEditorLevelCommandRequest {
	bool valid = false;
	DebugEditorLevelCommandKind kind = DebugEditorLevelCommandKind::None;
	std::string levelName;
};

enum class DebugTerrainBrushMode {
	Raise,
	Lower,
	Smooth,
	Flatten,
	Paint,
	Foliage
};

enum class DebugTerrainBrushFalloff {
	Soft,
	Hard
};

struct DebugTerrainBrushSettings {
	bool enabled = false;
	DebugTerrainBrushMode mode = DebugTerrainBrushMode::Raise;
	DebugTerrainBrushFalloff falloff = DebugTerrainBrushFalloff::Soft;
	float radius = 3.0f;
	float strength = 1.0f;
	float flattenHeight = 0.0f;
	uint32_t paintLayer = 0;
	bool foliageErase = false;
};

enum class DebugTerrainCommandKind {
	None,
	Save,
	Reload,
	ResetProcedural,
	AutoMaterial
};

struct DebugTerrainCommandRequest {
	bool valid = false;
	DebugTerrainCommandKind kind = DebugTerrainCommandKind::None;
};

struct DebugPlayerCombatArtSlotRequest {
	bool valid = false;
	size_t slotIndex = 0;
	EcsPlayerCombatArtId art = EcsPlayerCombatArtId::None;
};

// Compact, developer-visible combat composition request.  The ordering is
// shared with GameplayArenaRosterArchetype so the UI remains a thin request
// layer instead of owning any combat or spawning policy.
enum class DebugArenaRosterArchetype : uint8_t {
	Goblin,
	Bandit,
	Slime,
	Guard,
	Ranger,
	Arcanist,
	Count
};

inline constexpr size_t kDebugArenaRosterArchetypeCount =
	static_cast<size_t>(DebugArenaRosterArchetype::Count);

// Must stay ordinal-compatible with GameplayArenaBattleMode.  This keeps the
// debug surface a thin request layer while leaving the game-side mode contract
// independent of ImGui headers.
enum class DebugArenaBattleMode : uint8_t {
	Encounter,
	Legion,
	Siege,
	Count
};

struct DebugArenaRosterRequest {
	bool valid = false;
	bool clearOnly = false;
	DebugArenaBattleMode mode = DebugArenaBattleMode::Encounter;
	std::array<int, kDebugArenaRosterArchetypeCount> allyCounts = {};
	std::array<int, kDebugArenaRosterArchetypeCount> enemyCounts = {};
};

enum class DebugVfxTestKind {
	None,
	AttackSwing,
	HitImpact,
	HeavyHitImpact,
	AttackSlamFinisher,
	DeathBurst,
	DodgeDust,
	LockOnMarker,
	RouteGuidePulse,
	InteractHighlight,
	EnemyTelegraph,
	EncounterPulse,
	BloodSpray,
	HealBurst,
	CheckpointFog,
	HandFlameLightning,
	SlashPackFire,
	SlashPackElectric,
	SlashPackMystic,
	ArrowTrail,
	ArrowImpact,
	FullBurst
};

struct DebugVfxTestRequest {
	bool valid = false;
	DebugVfxTestKind kind = DebugVfxTestKind::None;
	std::string graphPath;
};

struct DebugEditorViewportInputState {
	bool valid = false;
	DirectX::XMFLOAT2 mousePosition = { -1.0f, -1.0f };
	DirectX::XMFLOAT2 mouseDelta = { 0.0f, 0.0f };
	bool leftClicked = false;
	bool leftDown = false;
	bool leftReleased = false;
	bool rightDown = false;
	bool shiftDown = false;
	bool ctrlDown = false;
	bool blockedByUiControl = false;
};

struct DebugPerfPassEntry {
	std::string name;
	float averageMs = 0.0f;
	float budgetPercent = 0.0f;
};

struct DebugUiOverworldIntelEntry {
	uint32_t intelId = 0;
	std::string type;
	std::string source;
	std::string status;
	uint32_t sourceActorId = 0;
	uint32_t targetPartyId = 0;
	uint32_t targetPoiId = 0;
	std::string zoneId;
	int estimatedCount = 0;
	float confidence = 0.0f;
	DirectX::XMFLOAT3 approximatePosition = { 0.0f, 0.0f, 0.0f };
	float approximateRadius = 0.0f;
	double createdTime = 0.0;
	double lastUpdatedTime = 0.0;
	double expireTime = 0.0;
	uint32_t observationCount = 0;
	std::string displayText;
};

struct DebugUiTownRumorEntry {
	uint32_t rumorId = 0;
	std::string type;
	std::string status;
	uint32_t sourceIntelId = 0;
	uint32_t sourceFactId = 0;
	std::string sourceFact;
	uint64_t sourceEventId = 0;
	uint32_t sourcePartyId = 0;
	uint32_t zoneId = 0;
	uint32_t poiId = 0;
	std::string zoneKey;
	std::string poiKey;
	float confidence = 0.0f;
	float spreadScore = 0.0f;
	uint32_t heardCount = 0;
	double createdTime = 0.0;
	double lastUpdatedTime = 0.0;
	double staleTime = 0.0;
	double expireTime = 0.0;
	double resolvedTime = 0.0;
	std::string shortText;
	std::string publicLine;
	std::string heardFrom;
	std::string ageLabel;
	std::string emotionalTone;
	std::string debugReason;
};

struct DebugUiTownNpcReactionEntry {
	uint32_t actorId = 0;
	std::string actorType;
	uint32_t availableReactionCount = 0;
	std::string selectedReactionText;
	std::string reactionStyle;
	uint32_t sourceRumorId = 0;
	uint32_t sourceFactId = 0;
	std::string sourceFact;
	std::string sourcePublicLine;
	std::string sourceHeardFrom;
	std::string sourceAgeLabel;
	std::string sourceEmotionalTone;
	float sourceSpreadScore = 0.0f;
	double lastReactionTime = 0.0;
	double reactionCooldown = 0.0;
};

struct DebugUiTownLifePresentationEntry {
	uint32_t sourceRumorId = 0;
	std::string context;
	std::string presentationStyle;
	std::string speakerType;
	std::string speakerRole;
	std::string rumorStatus;
	float confidence = 0.0f;
	float displayPriority = 0.0f;
	bool isEligible = false;
	std::string shortLine;
	std::string fullLine;
	std::string debugReason;
};

struct DebugUiTownLifeFacilityNpcEntry {
	uint32_t actorId = 0;
	std::string role;
	std::string facility;
	std::string currentAnchorId;
	std::string lifeState;
	bool interactionAvailable = false;
	uint32_t selectedRumorId = 0;
	double lastInteractionTime = 0.0;
};

struct DebugUiRegionalOverworldNodeEntry {
	uint32_t nodeId = 0;
	uint32_t regionId = 0;
	std::string regionName;
	std::string name;
	std::string type;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	uint32_t activePartiesInside = 0;
	uint32_t departedToday = 0;
	uint32_t arrivedToday = 0;
	float dangerLevelNearby = 0.0f;
	float supplyLevel = 0.0f;
	float securityLevel = 0.0f;
	float questPressure = 0.0f;
	uint32_t visitorCount = 0;
	std::string lastVisitor;
	std::string lastVisitSummary;
	uint32_t reportCount = 0;
	uint32_t lastReportPartyId = 0;
	std::string lastReportLeader;
	std::string lastReportSummary;
};

struct DebugUiRegionalOverworldRouteEntry {
	uint32_t routeId = 0;
	uint32_t regionId = 0;
	std::string regionName;
	std::string name;
	uint32_t fromNodeId = 0;
	uint32_t toNodeId = 0;
	std::string safetyState;
	float dangerLevel = 0.0f;
	uint32_t activePartiesOnRoute = 0;
	float guardCoverage = 0.0f;
	uint32_t waypointCount = 0;
};

struct DebugUiRegionalOverworldPartyEntry {
	uint32_t partyId = 0;
	uint32_t regionId = 0;
	std::string regionName;
	std::string type;
	std::string name;
	std::string role;
	std::string relationToPlayer;
	std::string intent;
	std::string stateLabel;
	std::string leaderName;
	std::string originLabel;
	std::string temperament;
	std::string condition;
	int memberCount = 0;
	int woundedCount = 0;
	bool recognizesPlayer = false;
	int relationshipTrust = 0;
	uint32_t completedPlayerContracts = 0;
	bool hiredByPlayer = false;
	float escortSecondsRemaining = 0.0f;
	int escortPricePaid = 0;
	float partyPower = 0.0f;
	float perceptionRadius = 0.0f;
	uint32_t homeNodeId = 0;
	uint32_t targetNodeId = 0;
	uint32_t safeNodeId = 0;
	uint32_t currentRouteId = 0;
	float routeProgress = 0.0f;
	uint32_t targetPartyId = 0;
	uint32_t threatPartyId = 0;
	bool isReinforcement = false;
	uint32_t reinforcementSourceTownId = 0;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	std::string lastContactEvent;
};

struct DebugUiRegionalOverworldRegionEntry {
	uint32_t regionId = 0;
	std::string name;
	std::string majorFactionName;
	std::string localAuthorityName;
	std::string simulationTier;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	uint32_t nodeCount = 0;
	uint32_t routeCount = 0;
	uint32_t activePartyCount = 0;
	uint32_t activeHostilePartyCount = 0;
	uint32_t activeCivilianPartyCount = 0;
	float supplyLevel = 0.0f;
	float securityLevel = 0.0f;
	float dangerLevel = 0.0f;
	float questPressure = 0.0f;
	float nextThinkInterval = 0.0f;
	uint32_t simulationTickCount = 0;
	bool simulationTick = false;
};

struct DebugUiRegionalOverworldContactEntry {
	uint32_t contactId = 0;
	std::string type;
	uint32_t partyA = 0;
	uint32_t partyB = 0;
	float partyAPower = 0.0f;
	float partyBPower = 0.0f;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	std::string result;
	double timestamp = 0.0;
};

struct DebugUiFrameData {
	float deltaTime = 0.0f;
	bool profileModeEnabled = false;
	bool profileConsoleLogEnabled = false;
	bool gameplayDemoEnabled = false;
	bool stressTestEnabled = false;
	bool renderStateCacheEnabled = false;
	bool paletteInstancingEnabled = false;
	size_t renderSubmissionCount = 0;
	size_t gltfRuntimeEntryCount = 0;
	size_t renderGraphPassCount = 0;
	size_t renderGraphResourceCount = 0;
	size_t renderGraphBarrierCount = 0;
	size_t renderGraphBarrierBatchCount = 0;
	bool renderGraphBarrierBatchingEnabled = true;
	bool scenePerfValid = false;
	float scenePerfGraphMs = 0.0f;
	float scenePerfPassSumMs = 0.0f;
	float scenePerfGraphOverheadMs = 0.0f;
	uint32_t scenePerfSampleFrames = 0;
	std::vector<DebugPerfPassEntry> scenePerfPasses;
	DebugDrawStats debugDrawStats = {};
	EffectsStats effectsStats = {};
	ShadowRendererStats shadowStats = {};
	PrimitiveRendererStats primitiveStats = {};
	StaticWorldLayerStats staticWorldStats = {};
	TerrainRendererStats terrainStats = {};
	std::string battlefieldVisualMode;
	uint32_t battlefieldSoldierCount = 0;
	uint32_t battlefieldFrustumTestedSoldierCount = 0;
	uint32_t battlefieldFrustumCulledSoldierCount = 0;
	uint32_t battlefieldVisualPartCount = 0;
	uint32_t battlefieldInstanceCount = 0;
	float battlefieldVisualBuildMs = 0.0f;
	float battlefieldInstanceUploadMs = 0.0f;
	uint32_t battlefieldVisualDrawCallsMain = 0;
	uint32_t battlefieldVisualDrawCallsShadow = 0;
	uint32_t battlefieldLegacyVisualChildCount = 0;
	uint32_t battlefieldRenderSceneSubmissionCount = 0;
	uint32_t battlefieldTacticCount = 0;
	uint32_t battlefieldSquadCount = 0;
	uint32_t battlefieldBacklineCount = 0;
	std::vector<EcsBattlefieldSquadRuntime> battlefieldSquads;
	uint32_t projectileFlyingArrowCount = 0;
	uint32_t projectileEmbeddedArrowCount = 0;
	std::string terrainPath;
	bool terrainCollisionEnabled = false;
	bool terrainDirty = false;
	bool gameplayPlayerAlive = false;
	uint32_t gameplayPlayerEntityId = 0;
	bool gameplayInputDebugValid = false;
	bool gameplayInputDebugCameraActive = false;
	bool gameplayInputInteractPressed = false;
	bool gameplayInputLightAttackPressed = false;
	bool gameplayInputBlockedByDebugUi = false;
	bool gameplayInputBlockedByEditor = false;
	float gameplayInputMoveX = 0.0f;
	float gameplayInputMoveY = 0.0f;
	bool isekaiSandboxActive = false;
	std::string isekaiCurrentLayer;
	std::string isekaiCurrentLocation;
	bool isekaiQuestHudVisible = false;
	bool isekaiQuestHudReady = false;
	bool isekaiQuestHudCompleted = false;
	bool isekaiQuestHudHasResourceDelta = false;
	bool isekaiQuestHudHasTurnInReward = false;
	std::string isekaiQuestHudQuestName;
	std::string isekaiQuestHudStatus;
	std::string isekaiQuestHudObjective;
	std::string isekaiQuestHudNextAction;
	std::string isekaiQuestHudFeedback;
	std::string isekaiQuestHudInventoryLine;
	std::string isekaiQuestHudRewardLine;
	bool isekaiLivingWorldVisible = false;
	bool isekaiLivingWorldInitialized = false;
	float isekaiLivingWorldWorldTime = 0.0f;
	uint32_t isekaiLivingWorldLivingActorCount = 0;
	uint32_t isekaiLivingWorldTownNpcCount = 0;
	uint32_t isekaiLivingWorldRoadTravelerCount = 0;
	uint32_t isekaiLivingWorldWildCreatureCount = 0;
	uint32_t isekaiLivingWorldZoneCount = 0;
	uint32_t isekaiLivingWorldPoiCount = 0;
	uint32_t isekaiLivingWorldWorldFactCount = 0;
	uint32_t isekaiLivingWorldPendingEventCount = 0;
	uint32_t isekaiLivingWorldSummaryCount = 0;
	uint32_t isekaiLivingWorldPerceptionChecksPerFrame = 0;
	std::string isekaiLivingWorldRouteSafetyState;
	float isekaiLivingWorldRoadThreatLevel = 0.0f;
	uint32_t isekaiLivingWorldActiveThreatActorId = 0;
	uint32_t isekaiLivingWorldActiveCampThreatPoiId = 0;
	uint32_t isekaiLivingWorldCaravanWaitingCount = 0;
	uint32_t isekaiLivingWorldTravelerFleeingCount = 0;
	uint32_t isekaiLivingWorldGuardAlertCount = 0;
	uint32_t isekaiLivingWorldGuardInvestigatingCount = 0;
	std::vector<WorldEventDebugEntry> isekaiLivingWorldRecentEvents;
	std::vector<WorldFactDebugEntry> isekaiLivingWorldWorldFacts;
	std::vector<LivingActorDebugEntry> isekaiLivingWorldActors;
	std::vector<ActivityZoneDebugEntry> isekaiLivingWorldZones;
	std::vector<LivingPoiDebugEntry> isekaiLivingWorldPois;
	std::vector<OverworldEventSummaryDebugEntry> isekaiLivingWorldSummaries;
	bool isekaiLivingWorldReactionHudVisible = false;
	bool isekaiLivingWorldReactionHudReady = false;
	std::string isekaiLivingWorldReactionTitle;
	std::string isekaiLivingWorldSummaryTitle;
	std::string isekaiLivingWorldSummaryDescription;
	std::string isekaiLivingWorldFactsLine;
	std::string isekaiLivingWorldReactionsLine;
	std::vector<std::string> isekaiLivingWorldNpcReactionLines;
	uint32_t isekaiOverworldActiveIntelCount = 0;
	uint32_t isekaiOverworldExpiredIntelCount = 0;
	uint32_t isekaiOverworldResolvedIntelCount = 0;
	uint32_t isekaiOverworldHostileIntelCount = 0;
	uint32_t isekaiOverworldRouteIntelCount = 0;
	uint32_t isekaiOverworldCampRumorIntelCount = 0;
	std::string isekaiOverworldLastIntelSource;
	std::string isekaiOverworldLastIntelText;
	std::string isekaiOverworldLastIntelStatusChange;
	std::vector<DebugUiOverworldIntelEntry> isekaiOverworldIntelRecords;
	uint32_t isekaiTownRumorCount = 0;
	uint32_t isekaiActiveTownRumorCount = 0;
	uint32_t isekaiStaleTownRumorCount = 0;
	uint32_t isekaiResolvedTownRumorCount = 0;
	uint32_t isekaiExpiredTownRumorCount = 0;
	std::string isekaiGreenfallTownMood;
	std::string isekaiLastRumorGenerated;
	std::string isekaiLastRumorSource;
	uint32_t isekaiDuplicateRumorSuppressedCount = 0;
	uint32_t isekaiNpcReactionCandidateCount = 0;
	uint32_t isekaiNpcReactionShownCount = 0;
	std::vector<DebugUiTownRumorEntry> isekaiTownRumorRecords;
	std::vector<DebugUiTownNpcReactionEntry> isekaiTownNpcReactionProjection;
	uint32_t isekaiTavernNpcCount = 0;
	uint32_t isekaiGuildNpcCount = 0;
	uint32_t isekaiTavernEligibleRumorCount = 0;
	uint32_t isekaiGuildEligibleReportCount = 0;
	uint32_t isekaiTavernConversationShownCount = 0;
	uint32_t isekaiGuildReportShownCount = 0;
	uint32_t isekaiRumorPresentationProjectionCount = 0;
	uint32_t isekaiActiveTavernRumorId = 0;
	uint32_t isekaiActiveGuildReportRumorId = 0;
	std::string isekaiLastTavernSpeakerType;
	std::string isekaiLastGuildSpeakerType;
	std::vector<DebugUiTownLifePresentationEntry> isekaiTownLifePresentations;
	std::vector<DebugUiTownLifePresentationEntry> isekaiTavernRumorProjection;
	std::vector<DebugUiTownLifePresentationEntry> isekaiGuildReportProjection;
	std::vector<DebugUiTownLifeFacilityNpcEntry> isekaiTownLifeFacilityNpcStates;
	uint32_t isekaiRegionalOverworldNodeCount = 0;
	uint32_t isekaiRegionalOverworldRouteCount = 0;
	uint32_t isekaiRegionalOverworldRegionCount = 0;
	uint32_t isekaiRegionalOverworldGreenfallNodeId = 0;
	uint32_t isekaiRegionalOverworldMajorTownNodeId = 0;
	uint32_t isekaiRegionalActiveTradePartyCount = 0;
	uint32_t isekaiRegionalActiveTravelerPartyCount = 0;
	uint32_t isekaiRegionalActiveMerchantCaravanCount = 0;
	uint32_t isekaiRegionalActiveAdventurerPartyCount = 0;
	uint32_t isekaiRegionalActiveGuardPatrolCount = 0;
	uint32_t isekaiRegionalActiveHostilePartyCount = 0;
	uint32_t isekaiRegionalActiveReinforcementCount = 0;
	uint32_t isekaiRegionalPartyContactCount = 0;
	uint32_t isekaiRegionalAutoResolveCount = 0;
	uint32_t isekaiRegionalGuardReinforcementRequestCount = 0;
	uint32_t isekaiRegionalGuardReinforcementSuccessCount = 0;
	uint32_t isekaiRegionalGuardReinforcementReturnCount = 0;
	uint32_t isekaiRegionalPartyPerceptionChecksPerFrame = 0;
	bool isekaiGuildCompanyChartered = false;
	bool isekaiGuildCompanyActive = false;
	bool isekaiGuildCompanyReadyToReport = false;
	bool isekaiGuildCompanyPlayerLed = false;
	std::string isekaiGuildCompanyName;
	std::string isekaiGuildCompanyRank;
	std::string isekaiGuildCompanyState;
	std::string isekaiGuildCompanyExpedition;
	std::string isekaiGuildCompanyComposition;
	std::string isekaiGuildCompanyRoster;
	std::string isekaiGuildCompanyPreparation;
	std::string isekaiGuildCompanyOutcome;
	std::string isekaiGuildCompanyLastCampEvent;
	int isekaiGuildCompanyMembers = 0;
	int isekaiGuildCompanyWounded = 0;
	int isekaiGuildCompanyFatigue = 0;
	int isekaiGuildCompanyRenown = 0;
	int isekaiGuildCompanyRiskPercent = 0;
	int isekaiGuildCompanySuccessChancePercent = 0;
	int isekaiGuildCompanyCampActivityCount = 0;
	bool isekaiGuildCompanyCampEventPending = false;
	bool isekaiGuildCompanyHomecomingActive = false;
	bool isekaiGuildCompanyLegacyRequestActive = false;
	std::string isekaiGuildCompanyHomecomingLine;
	std::string isekaiGuildCompanyLegacyRequestLine;
	std::string isekaiGuildCompanyRelationshipLine;
	bool isekaiSunglassCompactActive = false;
	bool isekaiSunglassCompactReadyToReport = false;
	bool isekaiSunglassCompactEventPending = false;
	std::string isekaiSunglassCompactState;
	std::string isekaiSunglassCompactProgress;
	std::string isekaiSunglassCompactOutcome;
	std::string isekaiSunglassCompactFaction;
	std::string isekaiSunglassCompactPressure;
	int isekaiSunglassCouncilStanding = 0;
	int isekaiSunglassCaravanStanding = 0;
	int isekaiSunglassRedScorpionHostility = 0;
	std::string isekaiDuskwoodRegionalServiceLine;
	std::string isekaiFrostmereRegionalServiceLine;
	std::string isekaiSunglassRegionalServiceLine;
	std::vector<DebugUiRegionalOverworldNodeEntry> isekaiRegionalOverworldNodes;
	std::vector<DebugUiRegionalOverworldRouteEntry> isekaiRegionalOverworldRoutes;
	std::vector<DebugUiRegionalOverworldPartyEntry> isekaiRegionalOverworldParties;
	std::vector<DebugUiRegionalOverworldRegionEntry> isekaiRegionalOverworldRegions;
	std::vector<DebugUiRegionalOverworldContactEntry> isekaiRegionalOverworldContacts;
	bool isekaiTownStateHudVisible = false;
	bool isekaiTownStateHudReady = false;
	bool isekaiTownStateEconomyChanged = false;
	std::string isekaiTownStateStatusLine;
	std::string isekaiTownStateHerbStockLine;
	std::string isekaiTownStatePressureLine;
	std::string isekaiTownStateRewardImpactLine;
	EcsLevelFlowDebugState levelFlow = {};
	bool gameplayFocusValid = false;
	uint32_t gameplayFocusedEntityId = 0;
	float gameplayFocusedDistance = 0.0f;
	std::string gameplayFocusedKind;
	std::string gameplayFocusedLabel;
	std::string gameplayFocusedPrompt;
	std::string gameplayFocusedHint;
	std::string gameplayFocusedState;
	float gameplayAbilityCooldownRemaining = 0.0f;
	uint32_t gameplayAbilityUses = 0;
	bool combatValid = false;
	float combatHealth = 0.0f;
	float combatMaxHealth = 0.0f;
	float combatStamina = 0.0f;
	float combatMaxStamina = 0.0f;
	float combatStaminaRegenDelay = 0.0f;
	int combatAction = 0;
	int combatQueuedAction = 0;
	int combatPhase = 0;
	float combatActionTime = 0.0f;
	float combatActionDuration = 0.0f;
	float combatActionStartup = 0.0f;
	float combatActionActive = 0.0f;
	float combatActionRecovery = 0.0f;
	float combatActionCancelStart = 0.0f;
	float combatActionCancelEnd = 0.0f;
	float combatActiveHitboxRemaining = 0.0f;
	float combatCommittedMoveRemaining = 0.0f;
	DirectX::XMFLOAT3 combatCommittedMoveDirection = { 0.0f, 0.0f, 1.0f };
	bool combatCommittedMoveDirectionValid = false;
	float combatCollisionCapsuleHeightScale = 1.0f;
	float combatCollisionCapsuleCenterYOffset = 0.0f;
	float combatCollisionMeshYOffset = 0.0f;
	float combatCollisionEffectiveCapsuleHeight = 0.0f;
	float combatLightBufferRemaining = 0.0f;
	float combatHeavyBufferRemaining = 0.0f;
	float combatDodgeBufferRemaining = 0.0f;
	float combatIFrameStart = 0.0f;
	float combatIFrameEnd = 0.0f;
	float combatHitStun = 0.0f;
	float combatInvulnerable = 0.0f;
	float combatHitFlash = 0.0f;
	float combatDeathTimer = 0.0f;
	float combatLastDamage = 0.0f;
	EcsPlayerCombatArtLoadoutSnapshot playerCombatArts = {};
	EcsCombatFeedbackStats combatFeedbackStats = {};
	size_t combatEnemyCount = 0;
	size_t combatActiveHitboxes = 0;
	int combatFirstEnemyAiState = 0;
	float combatFirstEnemyDistance = 0.0f;
	float combatFirstEnemyCooldown = 0.0f;
	size_t combatEnemyAiIdle = 0;
	size_t combatEnemyAiPatrol = 0;
	size_t combatEnemyAiChase = 0;
	size_t combatEnemyAiWindup = 0;
	size_t combatEnemyAiAttack = 0;
	size_t combatEnemyAiRecovery = 0;
	size_t combatEnemyAiHitStun = 0;
	size_t combatEnemyAiDead = 0;
	BattlefieldComputeDebugState battlefieldCompute = {};
	bool combatLockOnActive = false;
	uint32_t combatLockOnTargetEntityId = 0;
	float combatLockOnDistance = 0.0f;
	float combatLockOnHealth = 0.0f;
	float combatLockOnMaxHealth = 0.0f;
	size_t combatLockOnCandidateCount = 0;
	float combatLockOnSwitchCooldown = 0.0f;
	size_t gameplayDoorCount = 0;
	size_t gameplayPortalCount = 0;
	size_t gameplayTriggerCount = 0;
	size_t gameplayActiveTriggerCount = 0;
	std::vector<EcsGimmickDebugInfo> gameplayGimmicks;
	size_t huntCampCount = 0;
	size_t huntRestPointCount = 0;
	size_t huntTargetCount = 0;
	size_t huntMonsterTerritoryCount = 0;
	size_t huntTrackMarkerCount = 0;
	size_t huntResourceNodeCount = 0;
	size_t huntLandmarkCount = 0;
	size_t huntShortcutCount = 0;
	uint32_t huntNearestCampEntityId = 0;
	float huntNearestCampDistance = 0.0f;
	std::string huntPrimaryTargetLabel;
	bool huntRuntimeActive = false;
	int huntRuntimeState = 0;
	uint32_t huntRuntimeTargetEntityId = 0;
	uint32_t huntRuntimeTerritoryEntityId = 0;
	uint32_t huntRuntimeNearestTrackEntityId = 0;
	uint32_t huntRuntimeDiscoveredTracks = 0;
	uint32_t huntRuntimeTotalTracks = 0;
	float huntRuntimeTargetPlayerDistance = 0.0f;
	float huntRuntimeTargetTerritoryDistance = 0.0f;
	float huntRuntimeNearestTrackDistance = 0.0f;
	EcsRouteProgressionDebugState routeProgression = {};
	bool animationStateValid = false;
	int animationState = 0;
	int animationPreviousState = 0;
	int animationTargetState = 0;
	int animationClipIndex = 0;
	int animationPreviousClipIndex = 0;
	int animationRuntimeClipCount = 0;
	std::string animationPrimaryModelPath;
	std::vector<std::string> animationRuntimeClipNames;
	float animationStateTime = 0.0f;
	float animationPreviousStateTime = 0.0f;
	float animationNormalizedTime = 0.0f;
	float animationPlaybackSpeed = 1.0f;
	float animationBlendWeight = 1.0f;
	float animationTransitionElapsed = 0.0f;
	float animationTransitionDuration = 0.0f;
	bool animationStateChangedThisFrame = false;
	bool animationTransitionActive = false;
	bool animationRootMotionActive = false;
	bool animationRootMotionRemoveFromPose = false;
	bool animationRootMotionPoseExpected = false;
	bool animationRootMotionTransitionGuard = false;
	bool animationRootMotionCurrentSource = false;
	bool animationRootMotionPreviousSource = false;
	float animationRootMotionCurrentWeight = 0.0f;
	float animationRootMotionPreviousWeight = 0.0f;
	int animationRootMotionClip = -1;
	float animationRootMotionTime = 0.0f;
	float animationRootMotionDistance = 0.0f;
	DirectX::XMFLOAT3 animationRootMotionDeltaLocal = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 animationRootMotionDeltaWorld = { 0.0f, 0.0f, 0.0f };
	std::string animationCurrentClipHint;
	std::string animationPreviousClipHint;
	bool ikRuntimeEnabled = false;
	bool playerIkComponent = false;
	bool playerFootIkEnabled = false;
	bool playerLookAtIkEnabled = false;
	bool playerIkBlocksSharedPalette = false;
	float playerFootIkWeight = 0.0f;
	float playerLookAtIkWeight = 0.0f;
	bool physicsRenderInterpolationEnabled = false;
	float physicsRenderInterpolationAlpha = 1.0f;
	PhysicsWorldStats physicsStats = {};
	EcsWorldStats ecsStats = {};
	bool editorLevelDirty = false;
	int editorLevelVersion = 0;
	size_t editorLevelObjectCount = 0;
	std::vector<EcsSystemProfileEntry> ecsProfiles;
	std::vector<EcsPhysicsEvent> physicsEventHistory;
	std::vector<EcsGameplayEvent> gameplayEventHistory;
	std::vector<EcsCombatPresentationEvent> combatPresentationHistory;
	std::vector<EcsCombatPresentationEvent> combatPresentationActive;
	std::vector<EcsSceneQueryDebugRecord> sceneQueryDebugRecords;
	std::vector<DebugEditorEntityInfo> editorEntities;
	std::vector<DebugEditorModelAssetInfo> editorModelAssets;
	std::vector<DebugEditorDiagnosticInfo> editorDiagnostics;
	uint32_t editorSelectedEntityId = 0;
	size_t editorSelectedEntityCount = 0;
	DirectX::XMFLOAT4X4 gameplayViewProjection = {};
	float gameplayViewportWidth = 0.0f;
	float gameplayViewportHeight = 0.0f;
	bool gameplayProjectionValid = false;
	bool aiPipelineHudEnabled = false;
	std::string aiNativeReadableTitle;
	std::string aiNativeReadableText;
	bool aiNativeOutcomeFeedback = false;
	bool aiPipelineCommandValid = false;
	std::string aiPipelineTaskLabel;
	std::string aiPipelineStageLabel;
	std::string aiPipelineWaitLabel;
	std::string aiPipelineSafetyLabel;
	std::string aiPipelineKeywords;
	std::string aiPipelineCommandName;
	std::string aiPipelineCommandDetail;
	std::string aiPipelineReason;
	std::string aiPipelineRequestId;
	std::string aiPipelineCorrelationId;
	std::string aiPipelineFeedbackStatus;
	std::string aiPipelineFeedbackKind;
	std::string aiPipelineObservedAction;
	std::string aiPipelineObservedPhase;
	float aiPipelineDistance = 0.0f;
	float aiPipelineProgress = 0.0f;
	float aiPipelineRemainingSeconds = 0.0f;
	float aiPipelinePlayerHealth = 0.0f;
	float aiPipelinePlayerMaxHealth = 0.0f;
	float aiPipelinePlayerStamina = 0.0f;
	float aiPipelinePlayerMaxStamina = 0.0f;
	bool aiPipelinePlayerAlive = false;
	bool renderDebugRequestPending = false;
	bool renderDebugFrameFrozen = false;
	std::string renderDebugRequestPath;
	std::string renderDebugStatus;
};
