/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include "CubeRigAnimationSet.h"
#include "CubeRigDirectionalMotion.h"
#include "CubeRigGroundedTurn.h"
#include "ArenaRosterLayout.h"

#include "EcsWorld.h"
#include "CharacterDefinition.h"
#include "GameplayCloth.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

struct GameplayTestLevelAssets {
	RenderAssetHandle playerAsset = {};
	std::wstring playerModelPath;
	float playerUnitScale = 1.0f;
	RenderAssetHandle npcAsset = {};
	std::wstring npcModelPath;
	float npcUnitScale = 1.0f;
	RenderAssetHandle archerAsset = {};
	std::wstring archerModelPath;
	float archerUnitScale = 1.0f;
	RenderAssetHandle girlAsset = {};
	std::wstring girlModelPath;
	float girlUnitScale = 1.0f;
};

struct GameplayLevelStaticPropDesc {
	std::string name;
	std::string label;
	EcsInteractableKind kind = EcsInteractableKind::ToggleVisibility;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	float yaw = 0.0f;
	float scaleMultiplier = 1.0f;
	float interactableRangeMultiplier = 1.0f;
	bool oneShot = true;
	bool idleMotion = true;
	bool hasRenderable = true;
};

struct GameplayLevelPrimitiveDesc {
	std::string name;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	// Optional emissive source texture. This is deliberately part of the
	// gameplay descriptor instead of a renderer-only side channel so a
	// authored light source can be reviewed from the same level plan as its
	// collision proxy and point light.
	std::wstring emissiveTexturePath;
	EcsColliderShape colliderShape = EcsColliderShape::Box;
	PhysicsColliderRole colliderRole = PhysicsColliderRole::Wall;
	bool hasCollider = true;
	bool hasRenderable = true;
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
};

struct GameplayLevelPointLightDesc {
	std::string name;
	DirectX::XMFLOAT3 position = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 color = { 1.0f, 0.72f, 0.42f };
	float radius = 8.0f;
	float intensity = 24.0f;
	bool enabled = true;
	bool castShadows = false;
	AiNativeFixtureLighting::Volume fixtureVolume;
};

struct GameplayStaticVisualDesc {
	std::string name;
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	uint32_t materialFlags = 0;
	float textureTiling = 1.0f;
	bool terrainSurface = false;
};

struct GameplayLevelDoorDesc {
	std::string name;
	std::string label;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
	float yaw = 0.0f;
	float scaleMultiplier = 1.15f;
	float speed = 2.8f;
};

struct GameplayLevelPortalDesc {
	std::string name;
	std::string label;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	float yaw = 0.0f;
	float destinationYaw = 0.0f;
	float scaleMultiplier = 0.7f;
	float interactableRangeMultiplier = 1.0f;
	float cooldownSeconds = 1.0f;
};

struct GameplayLevelTriggerDesc {
	std::string name;
	std::string label;
	std::string targetName;
	EcsTriggerActionKind action = EcsTriggerActionKind::None;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 1.0f, 1.0f, 1.0f };
	float scaleMultiplier = 0.35f;
};

enum class GameplayVoxelActorRole {
	Villager,
	Merchant,
	Guard,
	Adventurer,
	Bandit,
	GoblinPlaceholder,
	Slime,
	Creature
};

struct GameplayVoxelActorDesc {
	std::string name;
	std::string label;
	GameplayVoxelActorRole role = GameplayVoxelActorRole::Villager;
	EcsVoxelSpecies species = EcsVoxelSpecies::Unspecified;
	EcsVoxelProfession profession = EcsVoxelProfession::Unspecified;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	float yaw = 0.0f;
	bool interactable = false;
	bool enemy = false;
	// Optional developer arena combatant. Unlike `enemy`, this can place a
	// Player-faction actor with the same autonomous combat AI used by enemies.
	bool combatant = false;
	EcsCombatFaction combatFaction = EcsCombatFaction::Neutral;
	bool enemyAiEnabled = false;
	bool battlefieldRenderProxy = false;
	bool battlefieldUnifiedVisual = false;
	float rigScaleMultiplier = 1.0f; // Authored uniform instance scale for the unified rig and combat body.
	// Unset inherits the profession/role kit. An explicit zero means empty hands.
	std::optional<uint32_t> equipmentMaskOverride;
	EcsVoxelCombatStance combatStance{};
	bool adventurerAnimationGraph = false;
	bool ambientNpcEnabled = false;
	float ambientNpcWanderRadius = 0.0f;
	EcsAmbientNpcLocomotionStyle ambientNpcLocomotionStyle = EcsAmbientNpcLocomotionStyle::Standard;
	bool battlefieldTacticEnabled = false;
	bool formationCrowdBody = false;
	uint8_t adventurerMobilityLevel = 0;
	EcsBattlefieldTacticRole battlefieldTacticRole = EcsBattlefieldTacticRole::None;
	uint32_t battlefieldArmyId = 0;
	uint32_t battlefieldSquadId = 0;
	uint32_t battlefieldSlotId = 0;
	uint32_t battlefieldTargetSquadId = 0;
	DirectX::XMFLOAT3 battlefieldSlotPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 battlefieldFrontDirection = { 0.0f, 0.0f, 1.0f };
	float battlefieldSlotRadius = 1.25f;
	float battlefieldEngagementDepth = 6.0f;
	float battlefieldHoldStrength = 0.65f;
	bool battlefieldProtectBackline = false;
	float enemyMaxHealth = 0.0f;
	float enemyMaxStamina = 0.0f;
	float enemyStaminaRegenPerSecond = EcsCombatStatsComponent{}.staminaRegenPerSecond;
	float enemyAggroRadius = 0.0f;
	float enemyAttackRange = 0.0f;
	float enemyPreferredDistance = 0.0f;
	float enemyLeashRadius = 0.0f;
	float enemyMoveSpeed = 0.0f;
	float enemyAttackCooldown = 0.0f;
	// Optional per-roster decision tuning. Zero keeps the role defaults used by
	// ordinary gameplay actors; the arena uses these to make each selectable
	// archetype's spacing and repositioning behavior intentional and inspectable.
	float enemyDecisionSkill = 0.0f;
	float enemyRepositionChance = 0.0f;
	float enemyInitialCooldown = 0.0f;
	float enemyTargetRefreshInterval = 0.0f;
	float enemyGroundProbeInterval = 0.0f;
	DirectX::XMFLOAT3 enemyHurtboxHalfExtents = { 0.0f, 0.0f, 0.0f };
	int enemyAllowSweepAttack = -1;
	uint8_t enemyLightComboLimit = 0;
	bool requireCompleteCharacterTargets = false;
	int enemyAllowPunchAttack = -1;
	int enemyAllowJumpAttack = -1;
	int enemyRanged = -1;
	// Base shot type; advanced legion abilities remain owned by the tactic.
	EcsProjectileKind enemyProjectileKind = EcsProjectileKind::Arrow;
	float enemyProjectileSpeed = 0.0f;
	float enemyProjectileDamage = 0.0f;
	float enemyProjectileRadius = 0.0f;
	float enemyProjectileLifetime = 0.0f;
	float enemyProjectileLaunchHeight = 0.0f;
	float enemyProjectileLaunchForward = 0.0f;
	float enemyProjectileTrailInterval = 0.0f;
	// An authored actor may own a combat body before a party deploys it,
	// independently of whether the generic enemy/arena AI is installed.
	bool reserveCombatBody = false;
	DirectX::XMFLOAT3 combatHurtboxLocalCenter = isekai::character::CharacterCombatDefinition::HumanoidHurtboxCenter();

	std::optional<isekai::character::CharacterCombatDefinition> ResolveCombatDefinition() const {
		if (!enemy && !combatant && !reserveCombatBody) return std::nullopt;
		const auto faction = enemy ? EcsCombatFaction::Enemy :
			(combatFaction == EcsCombatFaction::Neutral ? EcsCombatFaction::Player : combatFaction);
		const float health = enemyMaxHealth != 0.0f ? enemyMaxHealth :
			(role == GameplayVoxelActorRole::Bandit ? 70.0f :
				role == GameplayVoxelActorRole::GoblinPlaceholder ? 42.0f : 40.0f);
		isekai::character::CharacterCombatDefinition definition{
			faction, health, enemyMaxStamina != 0.0f ? enemyMaxStamina : 60.0f, enemyStaminaRegenPerSecond };
		definition.hurtboxCenter = combatHurtboxLocalCenter;
		if (enemyHurtboxHalfExtents.x != 0.0f || enemyHurtboxHalfExtents.y != 0.0f || enemyHurtboxHalfExtents.z != 0.0f) {
			definition.hurtboxHalfExtents = enemyHurtboxHalfExtents;
		} else if (role == GameplayVoxelActorRole::GoblinPlaceholder) {
			definition.hurtboxHalfExtents = { 0.34f, 0.68f, 0.34f };
		}
		if (battlefieldUnifiedVisual && rigScaleMultiplier != 1.0f) {
			auto scale = [factor=rigScaleMultiplier](DirectX::XMFLOAT3& v) {
				v.x *= factor; v.y *= factor; v.z *= factor;
			};
			scale(definition.hurtboxCenter);
			scale(definition.hurtboxHalfExtents);
		}
		return definition;
	}
};

// The arena intentionally exposes the same three combat contracts that the
// game will use in production.  Siege is a reserved boundary only: keeping it
// in the data contract lets the UI and future castle scenes agree on a mode
// without pretending that siege rules already exist.
enum class GameplayArenaBattleMode : uint8_t {
	Encounter,
	Legion,
	Siege,
	Count
};

struct GameplayArenaRosterConfig {
	bool clearOnly = false;
	// Borrow the authored companion definition, never the campaign character's
	// mutable entity. Only the formal practice encounters supply this.
	const GameplayVoxelActorDesc* practiceCompanion = nullptr;
	bool practiceAdventurerBoss = false; // Only the explicit, two-on-one arena practice preset.
	bool practiceAdventurerEndurance = false; // Explicit no-save Copperback rehearsal only.
	bool practiceTnt = false; // Nia and TNT against Copperback and two swordsmen.
	// Formal map-node launches reuse the authored arena footprint. The diagnostic
	// lab keeps this false so it can still build a disposable court elsewhere.
	bool reuseExistingNodeVisual = false;
	GameplayArenaBattleMode mode = GameplayArenaBattleMode::Encounter;
	std::array<int, kGameplayArenaRosterArchetypeCount> allyCounts = {};
	std::array<int, kGameplayArenaRosterArchetypeCount> enemyCounts = {};
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };

	constexpr bool CountsPlayerInRoster() const {
		return reuseExistingNodeVisual && mode == GameplayArenaBattleMode::Encounter && !practiceCompanion;
	}
};

struct GameplayArenaRosterResult {
	bool launched = false;
	bool cleared = false;
	bool unsupported = false;
	GameplayArenaBattleMode mode = GameplayArenaBattleMode::Encounter;
	uint32_t allyCount = 0;
	uint32_t enemyCount = 0;
	EcsEntity encounter = {};
	// Roots are returned so the formal Arena node can hand the roster to the
	// shared roaming-encounter lifecycle instead of running a second overworld
	// combat loop.  The vectors contain only the spawned actor roots; the
	// temporary arena controller remains in `encounter`.
	std::vector<EcsEntity> allies;
	std::vector<EcsEntity> enemies;
	// Borrowed identities for this round; vector order is not a character ID.
	EcsEntity practiceNia = {};
	EcsEntity practiceTnt = {};
};

// A disposable, developer-visible diagnostic of the ordinary combat pipeline.
// This is not an SDK map/Actor validation and never supplies synthetic damage.
enum class GameplayCombatObstructionDiagnosticPhase : uint8_t {
	Inactive,
	Closed,
	Opening,
	Open,
	ClosingAfterStartup,
	ClosedAfterStartup,
	Invalid
};

struct GameplayCombatObstructionDiagnosticState {
	bool spawned = false;
	GameplayCombatObstructionDiagnosticPhase phase = GameplayCombatObstructionDiagnosticPhase::Inactive;
	EcsEntity player = {};
	EcsEntity enemy = {};
	EcsEntity door = {};
	EcsEntity floor = {};
	DirectX::XMFLOAT3 center = {};
	float elapsedSeconds = 0.0f;
	uint32_t firstClosedAttackSerial = 0;
	uint32_t closingAttackSerial = 0;
	bool firstClosedAttackCompleted = false;
	bool openPlayerDamageObserved = false;
	bool openEnemyDamageObserved = false;
	bool closedBeforeActive = false;
	bool closingAttackCompleted = false;
	bool actorsRemainSeparated = true;
	float initialClosedDamageToPlayer = 0.0f;
	float initialClosedDamageToEnemy = 0.0f;
	float openDamageToPlayer = 0.0f;
	float openDamageToEnemy = 0.0f;
	float reclosedDamageToPlayer = 0.0f;
	float reclosedDamageToEnemy = 0.0f;
	float closingOldActionDamage = 0.0f;
	bool damageableGate = false;
	float gateDurability = 0.0f;
	float gateDamageObserved = 0.0f;
	uint32_t gateDamageEvents = 0;
	uint32_t gateDestroyedEvents = 0;
	uint32_t gateCharacterDeathEvents = 0;
	bool gateDestroyed = false;
	uint32_t gateLastDamageSerial = 0;
	uint32_t openProofSerial = 0;
	float openProofDamage = 0.0f;
	bool openProofCompleted = false;
	float transitionDamageToPlayer = 0.0f;
	float transitionDamageToEnemy = 0.0f;
	// Empty does not mean passed: all observation flags above still need evidence.
	std::string invalidReason;
};

struct GameplayTestLevelDesc {
	std::string name = "GameplayTestLevel";
	DirectX::XMFLOAT3 playerStart = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 npcStart = { 3.0f, 0.0f, 4.0f };
	DirectX::XMFLOAT3 girlDisplayStart = { -3.0f, 0.0f, 4.0f };
	bool spawnNpc = true;
	bool spawnGirlDisplay = true;
	bool spawnDefaultTrainingActors = true;
	bool spawnDefaultGeometry = true;
	bool spawnVerticalSliceGeometry = true;
	bool spawnLevelFlow = true;
	bool sandboxMinimalPlayer = false;
	bool voxelSandboxPlayer = false;
	std::vector<GameplayLevelPrimitiveDesc> primitives;
	std::vector<GameplayLevelPointLightDesc> pointLights;
	std::vector<GameplayLevelStaticPropDesc> staticProps;
	std::vector<GameplayLevelDoorDesc> doors;
	std::vector<GameplayLevelPortalDesc> portals;
	std::vector<GameplayLevelTriggerDesc> triggers;
	std::vector<GameplayVoxelActorDesc> voxelActors;
	std::vector<GameplayStaticVisualDesc> staticVisuals;
	std::vector<GameplayClothDesc> clothFlags;
};

struct GameplayTestLevelSpawnResult {
	EcsEntity player = {};
	EcsEntity encounter = {};
	EcsEntity levelFlow = {};
	std::vector<EcsEntity> gltfEntities;
	uint32_t staticPropCount = 0;
	uint32_t interactableCount = 0;
	uint32_t doorCount = 0;
	uint32_t portalCount = 0;
	uint32_t triggerCount = 0;
	uint32_t voxelActorCount = 0;
	uint32_t voxelInteractableActorCount = 0;
	uint32_t voxelEnemyActorCount = 0;
	uint32_t staticVisualCount = 0;
	uint32_t pointLightCount = 0;
};

struct CubeRigV1RuntimePoseInput {
	float deltaTime = 0.0f;
	float elapsedSeconds = 0.0f;
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	bool grounded = true;
	bool alive = true;
	float hitStunRemaining = 0.0f;
	float deathTimer = 0.0f;
	EcsCombatActionId combatAction = EcsCombatActionId::None;
	EcsDodgeDirection8 dodgeDirection = EcsDodgeDirection8::Forward;
	float combatActionTime = 0.0f;
	float combatActionDuration = 0.0f;
	float combatActionStartup = 0.0f;
	float combatActionActive = 0.0f;
	float combatActionRecovery = 0.0f;
	bool shieldGuard = false;
	bool twoHandCarry = false;
	bool strategicTravel = false;
	uint8_t professionTechniquePose = 0;
	float professionTechniqueProgress = 0.0f;
};

enum class CubeRigV2AmbientLocomotion : uint8_t {
	Standard,
	Holding,
	Drunk,
	CarryCase
};

enum class CubeRigV2ContextAction : uint8_t {
	None,
	Greeting,
	Dismissing,
	Salute,
	CarryStop,
	Victory,
	RunSettle,
	AirFall,
	AirLand,
	SiegeWeaponReady,
	ShieldImpact,
	CinderOperate,
	AirRunLand
};

enum class CubeRigV2BattlefieldNode : uint8_t {
	Hips,
	Spine,
	Chest,
	Neck,
	Head,
	LeftClavicle,
	LeftShoulder,
	LeftElbow,
	LeftWrist,
	RightClavicle,
	RightShoulder,
	RightElbow,
	RightWrist,
	LeftHip,
	LeftKnee,
	LeftAnkle,
	LeftFoot,
	RightHip,
	RightKnee,
	RightAnkle,
	RightFoot,
	WeaponGrip,
	ShieldGrip,
	Count
};

struct CubeRigV2BattlefieldNodePose {
	DirectX::XMFLOAT4X4 modelMatrix = {};
	bool valid = false;
};

struct CubeRigV2BattlefieldPoseRequest {
	CubeRigV2AnimationSet animationSet = CubeRigV2AnimationSet::SwordShield;
	EcsCombatActionId action = EcsCombatActionId::None;
	EcsDodgeDirection8 dodgeDirection = EcsDodgeDirection8::Forward;
	int comboIndex = 0;
	float elapsedSeconds = 0.0f;
	float gaitPhase = 0.0f;
	isekai::character::TravelWeights travel = isekai::character::ForwardTravel();
	float movingWeight = 0.0f;
	float runWeight = 0.0f;
	float braceWeight = 0.0f;
	float actionProgress = 0.0f;
	// Authoritative combat seconds. Negative values preserve preview callers,
	// which resolve their timing from the shared combat definition.
	float actionTime = -1.0f;
	float actionDuration = -1.0f;
	float actionStartup = -1.0f;
	float actionActive = -1.0f;
	uint32_t actionSerial = 0;
	bool showBowDraw = false; // Only the near presentation path opts in, never projectile authority.
	bool mobileBowPose = false; // Layer action above motor-driven gait in player presentation only.
	// This is a presentation copy of the existing support transaction, not
	// a synthetic attack or a new source of healing/events.
	CombatSupportCastState supportCast = {};
	float hitWeight = 0.0f;
	float hitProgress = 0.0f;
	isekai::character::ImpactSide hitPresentationSide = isekai::character::ImpactSide::Unknown;
	isekai::character::ImpactSide defeatPresentationSide = isekai::character::ImpactSide::Unknown;
	float deathProgress = 0.0f;
	float reviveProgress = 0.0f;
	float contextActionProgress = 0.0f;
	uint32_t clipVariant = 0;
	uint32_t deathVariant = 0;
	CubeRigV2AmbientLocomotion ambientLocomotion = CubeRigV2AmbientLocomotion::Standard;
	CubeRigV2ContextAction contextAction = CubeRigV2ContextAction::None;
	bool dead = false;
	bool reviving = false;
	isekai::character::GroundTurnFrame groundedTurn{};
	bool freeSwordArm = false; // actual visible sword without off-hand gear; never set by weapon authority
	float siegeVictoryProgress = 0.f; // visit-verified cosmetic gesture, never an action/weapon sampler input
	float arrowResupplyProgress = 0.f; // set only by near presentation after a real stock transfer
};

struct CubeRigV2BattlefieldPose {
	CubeRigV2BattlefieldNodePose nodes[static_cast<size_t>(CubeRigV2BattlefieldNode::Count)] = {};
	bool valid = false;
	// Non-owning references to permanent gameplay clip-cache entries. The near
	// skin uses the actual sampled take/time, never a guessed attack ID or clock.
	const std::string* handSource = nullptr;
	const std::string* strideSource = nullptr; // strongest sampled leg cycle; diagnostics only
	float handTime = 0.f, handDuration = 0.f;
};

namespace CubeRigLibrary { struct DetailClip; }
// Close-up only. Empty for an unmigrated action; never alters authoritative sockets.
struct CubeRigNearDigits {
	const CubeRigLibrary::DetailClip* clip = nullptr;
	float seconds = 0.f;
};
// Samples the exact same body asset used by standard neutral locomotion.
bool SampleIsekaiAmbientLocomotionClip(bool run, double seconds, CubeRigV2BattlefieldPose& output,
	CubeRigNearDigits& digits, float& sampleTime, float& duration, const char*& clipName,
	const char*& clipPath, const char*& sourceFbx);
bool SampleCubeRigLibraryPreview(int selection, float seconds,
	CubeRigV2BattlefieldPose& output, CubeRigNearDigits& digits);
CubeRigNearDigits ResolveCubeRigNearDigits(const CubeRigV2BattlefieldPose& sampled);
bool SampleCubeRigEquipmentBind(const CubeRigV2BattlefieldPoseRequest& request,CubeRigV2BattlefieldPose& out);

struct CubeRigDirectionalCycle {
	float walkDistance = 0.0f, runDistance = 0.0f;
	float walkDuration = 0.0f, runDuration = 0.0f;
};
bool GetCubeRigDirectionalCycle(CubeRigV2AnimationSet set,
	const isekai::character::TravelWeights& weights, CubeRigDirectionalCycle& out);
bool GetCubeRigAmbientLocomotionCycle(CubeRigV2AmbientLocomotion style, CubeRigDirectionalCycle& out);

const char* GameplayInteractableKindName(EcsInteractableKind kind);
GameplayTestLevelDesc BuildDefaultGameplayTestLevelDesc();
EcsSpawnResult SpawnGameplayEnemy(
	EcsWorld& world,
	const GameplayTestLevelAssets& assets,
	const DirectX::XMFLOAT3& position,
	float yawRadians,
	const char* name = nullptr,
	const char* archetypeName = "Grunt");
GameplayTestLevelSpawnResult SpawnGameplayTestLevel(EcsWorld& world, const GameplayTestLevelAssets& assets);
GameplayTestLevelSpawnResult SpawnGameplayTestLevel(EcsWorld& world, const GameplayTestLevelAssets& assets, const GameplayTestLevelDesc& desc);
// Mount only authored ECS content; player, defaults and render-only batches belong to the caller.
// A mount requires empty ownership. Invalid roots or trigger links roll back this entire mount.
bool SpawnGameplaySceneContents(EcsWorld& world, const GameplayTestLevelDesc& desc, std::vector<EcsEntity>& ownedRoots,
	std::vector<EcsEntity>* rejectedRoots = nullptr);
void RetireGameplaySceneContents(EcsWorld& world, std::vector<EcsEntity>& ownedRoots);
EcsSpawnResult SpawnGameplayVoxelActor(EcsWorld& world, const GameplayVoxelActorDesc& desc);
// Same opponent on the field and in paired practice; placement/identity strings are caller-owned.
void ConfigureIsekaiOrdinaryDuelSwordsman(GameplayVoxelActorDesc& actor);
GameplayArenaRosterResult SpawnGameplayArenaRoster(EcsWorld& world, const GameplayArenaRosterConfig& config);
bool IsGameplayArenaActive(const EcsWorld& world);
GameplayArenaBattleMode GameplayArenaActiveMode(const EcsWorld& world);
uint32_t GameplayArenaActiveAllyCount(const EcsWorld& world);
uint32_t GameplayArenaActiveEnemyCount(const EcsWorld& world);
// center is the ground-level door midpoint. The caller selects the scene and
// places the player once at {center.x, center.y, center.z - 0.70m}; the fixture
// spawns the Guard at +0.70m and never resets either actor's Transform.
GameplayCombatObstructionDiagnosticState SpawnCombatObstructionDiagnostic(
	EcsWorld& world, const DirectX::XMFLOAT3& center, EcsEntity player);
// Observe once after each normal gameplay tick. Door commands are then consumed
// by the next ordinary Door/physics tick, not by a diagnostic Transform write.
void UpdateCombatObstructionDiagnostic(EcsWorld& world, float deltaTime, EcsEntity player);
// Completion observer is bounded to default fallback non-fixed-step; not Jolt
// or multi-substep completion evidence. Never reset actors to manufacture proof.
const GameplayCombatObstructionDiagnosticState& GetCombatObstructionDiagnosticState();
bool ApplyCubeRigV1DebugPoseToPlayer(EcsWorld& world, EcsEntity player);
bool ApplyCubeRigV1RuntimePoseToPlayer(EcsWorld& world, EcsEntity player, const CubeRigV1RuntimePoseInput& input);
bool SampleCubeRigV2BattlefieldPose(
	const CubeRigV2BattlefieldPoseRequest& request,
	CubeRigV2BattlefieldPose& outPose);
// Only the render submission owns this transient exact locomotion cache.
void BeginCubeRigV2BattlefieldPresentationBatch(bool reuseCycles,bool trace,uint64_t worldEpoch,uint64_t roundId);
void ReadCubeRigV2BattlefieldPresentationBatch(unsigned& cycleHits,unsigned& cycleMisses,unsigned& retainedCycleHits,
	unsigned& onceHits,unsigned& onceMisses,unsigned& retainedOnceHits);
void ReadCubeRigV2BattlefieldBlendReuseCounts(unsigned& hits,unsigned& misses,unsigned& auditChecks,unsigned& auditMismatches);
void ReadCubeRigV2BattlefieldDisplayTiming(double& clipAndMixMs,double& modelAndPublishMs);
bool SampleCubeRigV2BattlefieldDisplayPose(const CubeRigV2BattlefieldPoseRequest& request,CubeRigV2BattlefieldPose& out);
