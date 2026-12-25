/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once
#include "CompanionFollowup.h"

#include "MeleeDefenseTargetLimit.h"

#include "PhysicsWorld.h"
#include "AiNativeFixtureLighting.h"
#include "RenderScene.h"
#include "ViewFrustumCulling.h"
#include "AiDataChangeJournal.h"
#include "CombatSupportCast.h"
#include "CharacterShieldDefense.h"
#include "CharacterWeaponControl.h"
#include "CharacterCompactArms.h"
#include "CombatArrowQuiver.h"
#include "CombatScopedGroundBurst.h"
#include "CombatScopedProjectileOrder.h"
#include "BattlefieldTargetBroadphase.h"
#include "GroundObstacleSteering.h"
#include "LocalStationArrival.h"
#include "StationaryRangedAcquisition.h"
#include "CharacterBodyContact.h"
#include "CharacterMobility.h"
#include "CharacterImpactPresentation.h"
#include "IsekaiSiegeRound.h"
#include "IsekaiSiegeLivery.h"
#include "GameplayEventDomain.h"

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class Camera;
class DebugDrawSystem;
class EcsCommandBuffer;
class EcsWorld;
struct DebugDrawSettings;
struct EcsRootMotionSampleContext;

struct EcsEntity {
	uint32_t id = 0;
	uint32_t generation = 0;

	bool IsValid() const { return id != 0; }
};

// AI_NAV_TNT_PRACTICE: a value snapshot of the one ground spell. Presentation
// deduplicates on (sessionId, serial); a target handle is NOT a moving anchor.
struct EcsTntPracticeState {
	uint64_t sessionId = 0, serial = 0, castFrame = 0, burstFrame = 0;
	EcsEntity player{}, nia{}, tnt{}, target{};
	DirectX::XMFLOAT3 center{};
	float radius = 0.f, duration = 0.f, remaining = 0.f, burstAge = -1.f;
	bool armed = false, empowered = false, triggeredByPlayer = false;
	uint32_t actionSerial = 0, hits = 0;
	float damageDealt = 0.f;
};

// Observation only. A Scene cut or effect may consume these handles but
// never owns an action clock, an attack, or either damage result.
struct EcsNiaPairContact {
	DirectX::XMFLOAT3 point{}, normal{};
	uint32_t actionSerial = 0;
	uint64_t projectileSerial = 0;
	uint8_t ordinal = 0; // 1=first physical contact, 2=convergence.
	bool fromCompanion = false;
};
struct EcsNiaFollowupPresentation {
	uint64_t round=0, visit=0;
	uint32_t openingSerial=0;
	EcsEntity player{},nia{},target{};
	isekai::companion::FollowupPhase phase{};
	isekai::companion::FollowupTier tier{};
	uint32_t actionSerial=0;
	uint32_t playerActionSerial=0;
	uint64_t projectileSerial=0;
	float drawProgress=-1.f,acknowledgeCue=0.f,jointAge=0.f;
	std::optional<float> swordPerformanceAge;
	isekai::performance::Frame pairedTake{};
	float swordReturnStart = 0.f;
	bool swordExitInputAvailable = false;
	bool swordPairUsesDirector = false;
	bool playerHit=false,companionHit=false,cameraEligible=false,jointFatal=false;
	bool coordinatedWindup=false;
	DirectX::XMFLOAT3 jointContact{};
	std::array<EcsNiaPairContact, 2> contacts{};
	uint64_t playerProjectileSerial=0;
};

// A presentation snapshot, not a copy of the combat actors. The accepted
// opening supplies all three generation-qualified handles. The Scene can
// decline the read-only look when it has no compatible authored stage asset.
enum class EcsNiaSwordShieldStageLook : uint8_t { None, Copperback, DuelSwordsman };
struct EcsNiaSwordShieldCinematicTake {
	uint64_t round = 0, visit = 0;
	uint32_t openingSerial = 0;
	EcsEntity player{}, nia{}, target{};
	EcsNiaSwordShieldStageLook targetLook = EcsNiaSwordShieldStageLook::None;
};

// Optional, scene-authored traversal. The scene reserves routes and submits
// movement intent; ECS remains the only writer of the resolved feet/velocity.
enum class EcsTraversalMotorMode { Inactive, Drive, Detach, Defer };
struct EcsTraversalMotorFrame {
	EcsEntity actor{};
	const void* worldDomain = nullptr;
	uint64_t worldEpoch = 0, physicsStep = 0;
	bool alive = false, controlAllowed = false, grounded = false;
};
struct EcsTraversalMotorCallbacks {
	void* context = nullptr;
	bool (*active)(void*, EcsEntity) = nullptr;
	EcsTraversalMotorMode (*prepare)(void*, PhysicsWorld&, const EcsTraversalMotorFrame&,
		PhysicsCharacterMoveRequest&) = nullptr;
	void (*complete)(void*, PhysicsWorld&, const EcsTraversalMotorFrame&,
		const PhysicsCharacterMoveRequest&, const PhysicsCharacterMoveResult&, EcsTraversalMotorMode) = nullptr;
};

// A hosted battle may classify a first-world projectile contact. ECS still
// verifies native ownership, generation, faction and damage and is the
// sole writer. A claimed rejection may not fall through to regular damage.
struct EcsScopedWorldProjectileContact {
	bool claimed = false;
	EcsEntity approvedTarget{};
	uint64_t round = 0;
	float approvedDamage = 0.f;
	// Borrowed only for this synchronous impact. The active visit owns the
	// exact deployed roster; ECS still owns filtering, cover and damage.
	CombatScopedGroundBurst::Permit troopBurst{};
	const EcsEntity* troopBurstRoster = nullptr;
	std::size_t troopBurstRosterCount = 0;
};
using EcsScopedWorldProjectileResolver = EcsScopedWorldProjectileContact(*)(void*, EcsWorld&, PhysicsWorld&,
	EcsEntity, const DirectX::XMFLOAT3&, float, const PhysicsRaycastHit&);
// Optional encounter-local, non-solid geometry. It can only supply an earlier
// hit, never erase the native world hit. Character/shield ordering follows.
using EcsScopedProjectileGeometry = PhysicsRaycastHit(*)(void*, const EcsWorld&, EcsEntity, const PhysicsRaycastRequest&);

struct EcsNameComponent {
	std::string name;
};

struct EcsTransformComponent {
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotationQuaternion = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT3 previousPhysicsPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 previousPhysicsRotationQuaternion = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 previousPhysicsScale = { 1.0f, 1.0f, 1.0f };
	bool useRotationQuaternion = false;
	bool hasPreviousPhysicsTransform = false;
};

struct EcsLocalToWorldComponent {
	DirectX::XMFLOAT4X4 world = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	DirectX::XMFLOAT4X4 renderWorld = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	bool dirty = true;
	uint32_t version = 0;
};

struct EcsParentComponent {
	EcsEntity parent = {};
};

struct EcsChildrenComponent {
	std::vector<EcsEntity> children;
};

struct EcsVisibilityComponent {
	bool visible = true;
};

struct EcsBoundsComponent {
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 extents = { 0.0f, 0.0f, 0.0f };
	bool valid = false;
};

struct EcsPointLightComponent {
	AiNativeFixtureLighting::Volume fixtureVolume;
	DirectX::XMFLOAT3 color = { 1.0f, 0.72f, 0.42f };
	float radius = 8.0f;
	float intensity = 24.0f;
	bool enabled = true;
	bool castShadows = false;
};

// Native authored material scalars. This finite-only boundary preserves legacy
// values; normalized public Session ranges are enforced by the shared SDK.
struct EcsMaterialParameters {
	DirectX::XMFLOAT3 color = {};
	float roughness = 0.0f;
	float metallic = 0.0f;
};

struct EcsStaticMeshRenderableComponent {
	RenderAssetHandle asset = {};
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	float alpha = 1.0f;
	uint32_t materialFlags = 0;
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	float textureTiling = 1.0f;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	bool visible = true;
};

struct EcsPrimitiveRenderableComponent {
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	float alpha = 1.0f;
	uint32_t materialFlags = 0;
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	float textureTiling = 1.0f;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	bool visible = true;
};

struct EcsGltfRenderableComponent {
	RenderAssetHandle asset = {};
	bool visible = true;
	float animationTime = 0.0f;
	bool overrideAnimationTime = false;
};

struct EcsAnimationPlayerComponent {
	float time = 0.0f;
	float speed = 1.0f;
	float duration = 0.0f;
	float phaseOffset = 0.0f;
	bool playing = true;
	bool loop = true;
	bool useSharedClock = false;
};

enum class EcsAnimationState {
	Idle,
	Walk,
	Run,
	Jump,
	Fall,
	Land,
	Interact,
	Custom,
	Count
};

struct EcsAnimationClipBinding {
	int clipIndex = -1;
	std::string nameHint;
	bool loop = true;
	float playbackSpeed = 1.0f;
	float blendSeconds = 0.15f;
};

struct EcsAnimationClipSetComponent {
	std::array<EcsAnimationClipBinding, static_cast<size_t>(EcsAnimationState::Count)> bindings = {};
};

struct EcsAnimationStateComponent {
	EcsAnimationState state = EcsAnimationState::Idle;
	EcsAnimationState previousState = EcsAnimationState::Idle;
	EcsAnimationState targetState = EcsAnimationState::Idle;
	float stateTime = 0.0f;
	float previousStateTime = 0.0f;
	float normalizedTime = 0.0f;
	int clipIndex = 0;
	int currentClip = 0;
	int previousClip = 0;
	float playbackSpeed = 1.0f;
	float previousPlaybackSpeed = 1.0f;
	bool loop = true;
	bool previousLoop = true;
	float blendWeight = 1.0f;
	float transitionElapsed = 0.0f;
	float transitionDuration = 0.0f;
	float landHoldSeconds = 0.12f;
	float interactHoldSeconds = 0.25f;
	bool stateChangedThisFrame = false;
	bool rootMotionInitialized = false;
	bool rootMotionDrivenThisFrame = false;
	bool rootMotionPoseRemovalActive = false;
	bool rootMotionPoseRemovalExpected = false;
	bool rootMotionTransitionGuardActive = false;
	bool rootMotionCurrentSourceActive = false;
	bool rootMotionPreviousSourceActive = false;
	bool rootMotionClockFixedStep = false;
	bool renderTimeInterpolationValid = false;
	float rootMotionCurrentSourceWeight = 0.0f;
	float rootMotionPreviousSourceWeight = 0.0f;
	float renderPreviousStateTime = 0.0f;
	float renderCurrentStateTime = 0.0f;
	float renderPreviousPreviousStateTime = 0.0f;
	float renderCurrentPreviousStateTime = 0.0f;
	int rootMotionClip = -1;
	float rootMotionTime = 0.0f;
	float rootMotionPreviousTime = 0.0f;
	float rootMotionDistance = 0.0f;
	DirectX::XMFLOAT3 rootMotionLastDeltaLocal = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rootMotionLastDeltaWorld = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT2 lockOnLocomotionAxis = { 0.0f, 0.0f };
	std::string lockOnLocomotionClipHint;
	float lockOnLocomotionClipHold = 0.0f;
	std::string currentClipNameHint;
	std::string previousClipNameHint;
	std::string debugRequestedBindingKey;
	std::string debugRequestedBindingSource;
	std::string debugRequestedClipHint;
	std::string debugRequestedLockOnBindingKey;
	std::string debugRequestedCombatBindingKey;
	std::string debugRequestedCombatFallbackClipHint;
	uint32_t combatActionSerial = 0;
};

enum class EcsVoxelRigPart : uint8_t {
	None,
	Body,
	Head,
	Headwear,
	Backpack,
	LeftUpperArm,
	LeftForeArm,
	LeftHand,
	RightUpperArm,
	RightForeArm,
	RightHand,
	LeftUpperLeg,
	LeftLowerLeg,
	LeftFoot,
	RightUpperLeg,
	RightLowerLeg,
	RightFoot,
	Weapon,
	Shield,
	Accessory,
	LeftClavicle,
	RightClavicle,
	Hips,
	Spine,
	Chest
};

struct EcsVoxelRigAnimPartComponent {
	EcsVoxelRigPart part = EcsVoxelRigPart::None;
	DirectX::XMFLOAT3 baseLocalPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 baseLocalRotation = { 0.0f, 0.0f, 0.0f };
	float time = 0.0f;
	float phaseOffset = 0.0f;
	float intensity = 1.0f;
	bool enabled = true;
};

// AI_NAV_CHARACTER_VISUAL_IDENTITY
// Species owns body proportion and anatomy; profession owns clothing, tools and
// combat-readable silhouette. Keeping the two axes independent lets the same
// profession remain recognizable across every people in the world.
enum class EcsVoxelSpecies : uint8_t {
	Unspecified,
	Human,
	Halfling,
	Beastfolk,
	Foxfolk,
	Lizardfolk,
	FrostSpirit,
	Demon,
	Goblin,
	Orc,
	Slime,
	Count
};

enum class EcsVoxelProfession : uint8_t {
	Unspecified,
	Civilian,
	Farmer,
	Merchant,
	Artisan,
	Prospector,
	Alchemist,
	Scholar,
	Guard,
	Vanguard,
	Ranger,
	Arcanist,
	Priest,
	Adventurer,
	Mercenary,
	Bandit,
	Noble,
	Chieftain,
	Warleader,
	Hero,
	Elder,
	Count
};

enum class EcsVoxelCombatStance : uint8_t { Default, FrostInvoker, ReedPriest, SwordSidearm, Townsfolk };

struct EcsBattlefieldVoxelVisualComponent {
	uint32_t role = 0;
	uint32_t paletteSeed = 0;
	uint32_t equipmentMask = 0;
	float phaseOffset = 0.0f;
	EcsVoxelSpecies species = EcsVoxelSpecies::Unspecified;
	EcsVoxelProfession profession = EcsVoxelProfession::Unspecified;
	bool restrained = false;
	bool enabled = true;
	bool adventurerAnimationGraph = false;
	EcsVoxelCombatStance combatStance = EcsVoxelCombatStance::Default;
	IsekaiSiegeLivery::Uniform siegeLivery = IsekaiSiegeLivery::Uniform::None;
	// Authored instance multiplier shared by the rendered rig, equipment
	// contact probes and the solid body. The root transform stays unscaled.
	float rigScaleMultiplier = 1.0f;
};

enum class EcsAmbientNpcRole : uint8_t {
	Civilian,
	Merchant,
	Guard,
	Adventurer
};

enum class EcsAmbientNpcActivityState : uint8_t {
	Pausing,
	Walking,
	WatchingPlayer
};

enum class EcsAmbientNpcLocomotionStyle : uint8_t {
	Standard,
	Holding,
	Drunk,
	CarryCase
};

enum class EcsAmbientNpcGesture : uint8_t {
	None,
	Greeting,
	Dismissing,
	Salute,
	CarryStop
};

// Lightweight local-scene life for current ECS actors. This deliberately does
// not revive the retired LivingWorldRuntime prototype or mirror overworld party
// authority. Low-frequency destination choices feed continuous root motion so
// the shared CubeRig V2 visual path can produce grounded, distance-driven gait.
struct EcsAmbientNpcComponent {
	DirectX::XMFLOAT3 homePosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	float wanderRadius = 3.0f;
	float walkSpeed = 1.15f;
	float acceleration = 5.5f;
	float braking = 7.5f;
	float turnSpeed = 7.0f;
	float attentionRadius = 5.5f;
	float pauseRemaining = 0.0f;
	float attentionRemaining = 0.0f;
	float gestureElapsed = 0.0f;
	float gestureDuration = 0.0f;
	float gestureCooldownRemaining = 0.0f;
	uint32_t activityStep = 0;
	EcsAmbientNpcRole role = EcsAmbientNpcRole::Civilian;
	EcsAmbientNpcActivityState state = EcsAmbientNpcActivityState::Pausing;
	EcsAmbientNpcLocomotionStyle locomotionStyle = EcsAmbientNpcLocomotionStyle::Standard;
	EcsAmbientNpcGesture gesture = EcsAmbientNpcGesture::None;
	bool wasWatchingPlayer = false;
	bool initialized = false;
	bool enabled = true;
};

enum class EcsBattlefieldTacticRole : uint8_t {
	None,
	LineShield,
	LineSword,
	Archer,
	Support,
	Skirmisher,
	Mage,
	EliteSword,
	EliteMage,
	EliteArcher,
	EliteSupport
};

enum class EcsBattlefieldMobilityState : uint8_t {
	None,
	Charge,
	Lunge
};

struct EcsBattlefieldTacticComponent {
	uint32_t armyId = 0;
	uint32_t squadId = 0;
	uint32_t slotId = 0;
	uint32_t targetSquadId = 0;
	EcsBattlefieldTacticRole role = EcsBattlefieldTacticRole::None;
	DirectX::XMFLOAT3 slotPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 frontDirection = { 0.0f, 0.0f, 1.0f };
	float slotRadius = 1.25f;
	float engagementDepth = 6.0f;
	float holdStrength = 0.65f;
	DirectX::XMFLOAT3 mobilityDirection = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 launchVelocity = { 0.0f, 0.0f, 0.0f };
	float chargeCooldownRemaining = 0.0f;
	float lungeCooldownRemaining = 0.0f;
	float dashSlashCooldownRemaining = 0.0f;
	float groundSlamCooldownRemaining = 0.0f;
	float whirlwindCooldownRemaining = 0.0f;
	float retreatSlashCooldownRemaining = 0.0f;
	float mobilityTimeRemaining = 0.0f;
	float mobilityVfxTimer = 0.0f;
	float launchTimeRemaining = 0.0f;
	float launchAirTime = 0.0f;
	float launchLandingRecovery = 0.0f;
	float launchGroundY = 0.0f;
	float launchSpinSpeed = 0.0f;
	float meteorCooldownRemaining = 0.0f;
	float personalResolve = 1.0f;
	float personalMorale = 1.0f;
	float moraleReactionDelayRemaining = 0.0f;
	float personalDisengageTimeRemaining = 0.0f;
	CombatSupportCastState medicalCast = {};
	EcsEntity medicalCaster = {};
	uint32_t medicalArmyId = 0;
	uint32_t medicalSquadId = 0;
	uint32_t medicalActionSerial = 0;
	uint8_t medicalFaction = 0;
	EcsBattlefieldTacticRole medicalRole = EcsBattlefieldTacticRole::None;
	float medicalHealFraction = 0.0f;
	float medicalRadius = 0.0f;
	float medicalRange = 0.0f;
	float medicalSuccessCooldown = 0.0f;
	float reviveRecoveryRemaining = 0.0f;
	float reviveRecoveryDuration = 0.0f;
	isekai::character::ImpactSide reviveDefeatPresentationSide = isekai::character::ImpactSide::Unknown;
	EcsEntity medicalTarget = {};
	DirectX::XMFLOAT3 medicalTargetPosition = { 0.0f, 0.0f, 0.0f };
	float victoryCelebrationDelayRemaining = 0.0f;
	float victoryCelebrationElapsed = 0.0f;
	float victoryCelebrationDuration = 0.0f;
	EcsBattlefieldMobilityState mobilityState = EcsBattlefieldMobilityState::None;
	bool mobilityInitialized = false;
	bool eliteMeleeSkillsInitialized = false;
	bool meteorInitialized = false;
	bool moraleInitialized = false;
	bool moraleWithdrawing = false;
	bool personalDisengaging = false;
	bool rangedPursuitActive = false;
	bool protectBackline = false;
	bool victoryCelebrating = false;
	bool enabled = true;
};

enum class EcsBattlefieldSquadState : uint8_t {
	Advancing,
	Engaged,
	Pressing,
	UnderPressure,
	BacklineThreatened,
	Wavering,
	FallingBack,
	Rallying
};

struct EcsBattlefieldSquadRuntime {
	uint32_t armyId = 0;
	uint32_t squadId = 0;
	uint8_t faction = 0;
	uint32_t lineShieldCount = 0;
	uint32_t lineSwordCount = 0;
	uint32_t archerCount = 0;
	uint32_t supportCount = 0;
	uint32_t skirmisherCount = 0;
	uint32_t mageCount = 0;
	uint32_t eliteCount = 0;
	uint32_t aliveSupportCount = 0;
	uint32_t aliveEliteSupportCount = 0;
	uint32_t aliveEliteCount = 0;
	uint32_t aliveCount = 0;
	uint32_t deadCount = 0;
	uint32_t woundedCount = 0;
	uint32_t recoveryCandidateCount = 0;
	uint32_t reviveCandidateCount = 0;
	uint32_t medicThreatCount = 0;
	EcsEntity rallyActor = {};
	EcsEntity medicActor = {};
	EcsEntity medicalCaster = {};
	EcsEntity eliteSupportActor = {};
	std::array<EcsEntity, 6> recoveryCandidates = {};
	std::array<float, 6> recoveryCandidateHealthFractions = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
	std::array<EcsEntity, 3> reviveCandidates = {};
	std::array<float, 3> reviveCandidatePriorities = { -1.0f, -1.0f, -1.0f };
	DirectX::XMFLOAT3 centerPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 medicPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 slotCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 backlineSlotCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 frontDirection = { 0.0f, 0.0f, 0.0f };
	float frontProgress = 0.0f;
	float nearestEnemyDistance = 0.0f;
	uint32_t contactCount = 0;
	uint32_t nearbyEnemyCount = 0;
	uint32_t backlineThreatCount = 0;
	float pressureScore = 0.0f;
	float casualtyRatio = 0.0f;
	float formationErrorSum = 0.0f;
	float formationCohesion = 1.0f;
	float morale = 1.0f;
	float moraleTarget = 1.0f;
	float stateTime = 0.0f;
	float rallyCooldownRemaining = 0.0f;
	float routeCooldownRemaining = 0.0f;
	float rallyBoostRemaining = 0.0f;
	float medicalPulseCooldownRemaining = 0.0f;
	float eliteReviveCooldownRemaining = 0.0f;
	EcsBattlefieldSquadState state = EcsBattlefieldSquadState::Advancing;
};

struct EcsIkRigComponent {
	bool autoDetectJoints = true;
	int leftFoot = -1;
	int rightFoot = -1;
	int leftKnee = -1;
	int rightKnee = -1;
	int head = -1;
	int chest = -1;
	int hips = -1;
	bool valid = false;
};

struct EcsIkTargetComponent {
	DirectX::XMFLOAT3 targetPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 targetNormal = { 0.0f, 1.0f, 0.0f };
	float weight = 0.0f;
	bool enabled = false;
};

struct EcsCharacterIkComponent {
	bool enableFootIk = false;
	bool enableLookAtIk = false;
	float footWeight = 0.72f;
	float lookAtWeight = 0.0f;
	float maxFootOffset = 0.32f;
	float maxLookYawPitch = 0.65f;
	EcsIkTargetComponent leftFoot = {};
	EcsIkTargetComponent rightFoot = {};
	EcsIkTargetComponent lookAt = {};
	bool blockedPaletteInstancing = false;
};

struct EcsAssetReferenceComponent {
	enum class Kind {
		None,
		StaticPbr,
		StaticModel,
		Gltf,
		Primitive
	};

	Kind kind = Kind::None;
	RenderAssetHandle renderAsset = {};
	std::wstring sourcePath;
};

struct EcsCameraComponent {
	bool primary = true;
};

struct EcsDebugCameraControllerComponent {
	DirectX::XMFLOAT3 position = { 0.0f, 1.5f, -5.0f };
	float yaw = 0.0f;
	float pitch = 0.0f;
	float lookSpeed = 2.0f;
	float moveSpeed = 5.0f;
	float fastMultiplier = 3.0f;
	float slowMultiplier = 0.35f;
	bool active = false;
	bool lastTogglePressed = false;
};

struct EcsPlayerControllerComponent {
	float moveSpeed = 3.0f;
	bool enabled = false;
};

struct EcsCharacterIntentComponent {
	DirectX::XMFLOAT2 moveAxis = { 0.0f, 0.0f };
	bool jumpPressed = false;
	bool sprintHeld = false;
	bool interactPressed = false;
};

enum class EcsCharacterMovementMode {
	Walking,
	Falling,
	Flying,
	Swimming,
	Custom
};

struct EcsCharacterMotorComponent {
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	float walkSpeed = 3.2f;
	float sprintSpeed = 6.4f;
	float acceleration = 24.0f;
	float damping = 16.0f;
	float turnSpeed = 12.0f;
	float gravity = -18.0f;
	float jumpSpeed = 6.1f;
	bool useControllerV4 = true;
	EcsCharacterMovementMode movementMode = EcsCharacterMovementMode::Walking;
	EcsCharacterMovementMode previousMovementMode = EcsCharacterMovementMode::Walking;
	float maxAcceleration = 30.0f;
	float groundFriction = 12.0f;
	float brakingFrictionFactor = 1.0f;
	float brakingDecelerationWalking = 28.0f;
	float brakingDecelerationFalling = 4.0f;
	float airControl = 0.45f;
	float fallingLateralFriction = 0.10f;
	float maxFallSpeed = 28.0f;
	float gravityScale = 1.05f;
	float rotationRateYawDegrees = 720.0f;
	bool orientRotationToMovement = true;
	bool maintainHorizontalGroundVelocity = true;
	// Local battle proficiency, projected from RPG growth (arena uses its ceiling).
	// This is not an XP/level owner and is not serialized.
	int adventurerMobilityLevel = 0;
};

struct EcsGroundingComponent {
	bool grounded = true;
	bool wasGrounded = true;
	float groundY = 0.0f;
	// Persistent gravity state for physics-grounded actors that do not use the
	// player CharacterMotor (ambient villagers, stationary contacts, lecturers,
	// companions and other local-scene actors).
	float verticalVelocity = 0.0f;
	float radius = 0.35f;
	float height = 1.8f;
	float stepHeight = 0.38f;
	float groundSnapDistance = 0.32f;
	float skinWidth = 0.035f;
	float jumpBufferSeconds = 0.16f;
	float groundedGraceSeconds = 0.12f;
	float jumpBufferTimer = 0.0f;
	float groundedGraceTimer = 0.0f;
	float minMoveDistance = 0.001f;
	int maxSlideIterations = 3;
	int jumpMaxCount = 1;
	int jumpCount = 0;
};

enum class EcsInteractableKind {
	Pickup,
	ToggleVisibility,
	SpawnPrefab,
	ToggleDoor,
	Portal,
	OperateSiegeEngine
};

enum class EcsInteractableSpawnKind {
	None,
	StaticPbr,
	GltfPreview
};

struct EcsInteractableComponent {
	EcsInteractableKind kind = EcsInteractableKind::Pickup;
	float range = 2.5f;
	// Additive focus score for authored interaction hierarchy. Keep ordinary
	// pickups/NPCs at zero; critical transitions such as portals may outrank
	// overlapping ambient or roaming-party conversations.
	float focusPriority = 0.0f;
	float cooldownSeconds = 0.0f;
	bool enabled = true;
	bool oneShot = false;
	bool consumed = false;
	EcsEntity targetEntity = {};
	EcsInteractableSpawnKind spawnKind = EcsInteractableSpawnKind::None;
	RenderAssetHandle spawnAsset = {};
	DirectX::XMFLOAT3 spawnOffset = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 spawnScale = { 1.0f, 1.0f, 1.0f };
	float spawnYaw = 0.0f;
	uint32_t spawnCount = 1;
	std::string debugLabel;
	std::string gameplayTag;
	std::string promptVerb;
	std::string promptHint;
	std::string lockedReason;
};

struct EcsDoorComponent {
	bool open = false;
	float progress = 0.0f;
	float speed = 3.5f;
	DirectX::XMFLOAT3 closedPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 openOffset = { 0.0f, 1.8f, 0.0f };
	bool initialized = false;
	std::string debugLabel;
};

struct EcsPortalComponent {
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	float destinationYaw = 0.0f;
	float cooldownSeconds = 1.0f;
	float cooldownRemaining = 0.0f;
	bool enabled = true;
	std::string debugLabel;
};

enum class EcsTriggerActionKind {
	None,
	OpenDoor,
	CloseDoor,
	ToggleDoor,
	Teleport
};

struct EcsTriggerVolumeComponent {
	DirectX::XMFLOAT3 halfExtents = { 1.0f, 1.0f, 1.0f };
	EcsTriggerActionKind action = EcsTriggerActionKind::None;
	EcsEntity targetEntity = {};
	bool enabled = true;
	bool oneShot = false;
	bool consumed = false;
	bool playerInside = false;
	uint32_t enterCount = 0;
	uint32_t stayFrames = 0;
	uint32_t exitCount = 0;
	std::string debugLabel;
};

struct EcsInteractionQueryComponent {
	float searchRadius = 3.0f;
	float focusConeDot = 0.15f;
	float inputBufferSeconds = 0.18f;
	float inputBufferRemaining = 0.0f;
	EcsEntity focusedTarget = {};
	float focusedDistance = 0.0f;
	float focusedScore = 0.0f;
	uint32_t candidateCount = 0;
	bool hasFocus = false;
	bool focusChanged = false;
};

struct EcsFocusedInteractableComponent {
	EcsEntity target = {};
	float distance = 0.0f;
	float score = 0.0f;
	EcsInteractableKind kind = EcsInteractableKind::Pickup;
	std::string promptLabel;
	std::string promptHint;
	std::string stateText;
	bool valid = false;
};

enum class EcsGimmickDebugKind {
	Interactable,
	Door,
	Portal,
	Trigger
};

struct EcsGimmickDebugInfo {
	EcsGimmickDebugKind kind = EcsGimmickDebugKind::Interactable;
	uint32_t entityId = 0;
	uint32_t targetEntityId = 0;
	std::string label;
	std::string gameplayTag;
	std::string action;
	std::string state;
	std::string prompt;
	std::string hint;
	bool enabled = true;
	bool active = false;
	bool consumed = false;
	bool linkedTargetAlive = false;
};

enum class EcsSceneQueryDebugSource {
	Interaction,
	Camera,
	IkFoot,
	Trigger,
	Character,
	Count
};

struct EcsSceneQueryDebugRecord {
	EcsSceneQueryDebugSource source = EcsSceneQueryDebugSource::Interaction;
	DirectX::XMFLOAT3 start = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 end = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 hitPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 hitNormal = { 0.0f, 1.0f, 0.0f };
	uint32_t ownerEntity = 0;
	uint64_t hitOwnerKey = 0;
	PhysicsColliderRole hitRole = PhysicsColliderRole::Wall;
	float maxDistance = 0.0f;
	float hitDistance = 0.0f;
	bool hit = false;
	bool blocked = false;
	const char* label = "";
};

struct EcsAbilityComponent {
	int actionId = 0;
	bool enabled = true;
	float cooldownSeconds = 0.1f;
	float cooldownRemaining = 0.0f;
	float cost = 0.0f;
	uint32_t state = 0;
	uint32_t uses = 0;
};

enum class EcsCombatFaction {
	Neutral,
	Player,
	Enemy
};

enum class EcsCombatActionId {
	None,
	Light1,
	Light2,
	Light3,
	Light4,
	Heavy,
	Dodge,
	EnemyAttack,
	EnemySweep,
	EnemyPunch,
	EnemyJumpAttack,
	EnemyShoot,
	HitReact,
	Dead,
	PlayerShoot,
	EnemyDashSlash,
	EnemyGroundSlam,
	EnemyWhirlwind,
	EnemyRetreatSlash,
	SwordThrust,
	ShieldShove,
	SpearJab,
	SpearAdvance,
	StaffBolt,
	StaffScreen,
	FreeCut,
	FreePoint,
	KnifePoint,
	KnifeRepeat,
	KnifeOffBeat,
	AxeShort,
	AxeLong,
	SwordReturn,
	SwordWide,
	SwordDrop,
	HalberdPoint,
	HalberdEdge,
	MaulTap,
	MaulDrop,
	CrossbowLoad,
	CrossbowFire,
	FocusSpark
};

enum class EcsPlayerCombatArtId : uint8_t {
	None,
	RiftstepSlash,
	KingsCleave,
	StarwheelCyclone,
	HeavenfallBreaker,
	AfterimageReversal,
	Count
};

inline constexpr size_t kEcsPlayerCombatArtSlotCount = 4;
inline constexpr size_t kEcsPlayerCombatArtCount = static_cast<size_t>(EcsPlayerCombatArtId::Count);

const char* EcsPlayerCombatArtName(EcsPlayerCombatArtId art);
const char* EcsPlayerCombatArtDescription(EcsPlayerCombatArtId art);
const char* EcsPlayerCombatArtKeyName(size_t slotIndex);
EcsCombatActionId EcsPlayerCombatArtAction(EcsPlayerCombatArtId art);
float EcsPlayerCombatArtCooldownSeconds(EcsPlayerCombatArtId art);
float EcsPlayerCombatArtStaminaCost(EcsPlayerCombatArtId art);

struct EcsPlayerCombatArtLoadoutSnapshot {
	bool valid = false;
	std::array<EcsPlayerCombatArtId, kEcsPlayerCombatArtSlotCount> slots = {
		EcsPlayerCombatArtId::RiftstepSlash,
		EcsPlayerCombatArtId::StarwheelCyclone,
		EcsPlayerCombatArtId::HeavenfallBreaker,
		EcsPlayerCombatArtId::AfterimageReversal
	};
	std::array<float, kEcsPlayerCombatArtCount> cooldownRemaining = {};
	EcsPlayerCombatArtId active = EcsPlayerCombatArtId::None;
	EcsPlayerCombatArtId queued = EcsPlayerCombatArtId::None;
	float inputBufferRemaining = 0.0f;
};

enum class EcsDodgeDirection8 : uint8_t {
	Back,
	BackLeft,
	Left,
	ForwardLeft,
	Forward,
	ForwardRight,
	Right,
	BackRight
};

// Physical participation in this world, independent of HP, faction and controller.
enum class EcsCharacterDeployment : uint8_t { Field, Reserve };

struct EcsCombatStatsComponent {
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	float maxHealth = 100.0f;
	float health = 100.0f;
	float maxStamina = 100.0f;
	float stamina = 100.0f;
	float staminaRegenPerSecond = 28.0f;
	float staminaRegenDelayRemaining = 0.0f;
	float hitStunRemaining = 0.0f;
	float invulnerableRemaining = 0.0f;
	float hitFlashRemaining = 0.0f;
	float deathTimer = 0.0f;
	float lastDamage = 0.0f;
	// Runtime equipment and status effects project onto outgoing attacks here.
	// Defaults to identity so existing actors and authored timings remain unchanged.
	float outgoingDamageMultiplier = 1.0f;
	float equippedArmorDamageMultiplier = 1.0f;
	CharacterShieldDefense::State shield = {};
	CombatArrowQuiver arrows = {};
	bool practiceShieldEnabled = false;
	uint64_t siegeGuardVisit = 0; // Ordinary admitted arena only; not an equipment override.
	bool usesLoadoutWeapon = false;
	bool alive = true;
	EcsCharacterDeployment deployment = EcsCharacterDeployment::Field;
	bool retainDefeatedFieldBody = false; // Persistent field companions, not ordinary enemy corpses.
	uint64_t deploymentRevision = 0; // Simulation-local; invalidates observations across visits.
};

// World durability is not character health: destruction cannot grant a kill,
// trigger corpse/revive handling or apply character knockback.
struct EcsDamageableWorldComponent {
	EcsCombatFaction faction = EcsCombatFaction::Enemy;
	float maxDurability = 100.0f;
	float durability = 100.0f;
	bool destroyed = false;
	bool enabled = true;
	bool openDoorOnDestroyed = true;
	// Nonzero only on structures owned by an authored siege round. A destroyed
	// wall keeps its solid proxy until the separate geometry owner swaps it.
	uint64_t siegeRound = 0;
	IsekaiSiege::BarrierKind siegeBarrier = IsekaiSiege::BarrierKind::Gate;
	uint32_t siegeWardCharge = 0;
};

struct EcsSiegeEngineComponent {
	uint64_t round = 0;
	IsekaiSiege::SiegeTool tool = IsekaiSiege::SiegeTool::Ram;
	EcsEntity operatorEntity;
	uint32_t impactPower = 0;
	float maxContactDistanceMeters = 0.0f;
	float operatorReachMeters = 0.0f;
	DirectX::XMFLOAT3 localContactOrigin = {};
	EcsEntity target = {};
	DirectX::XMFLOAT3 targetLocalContact = {};
	EcsEntity alternateTarget = {};
	EcsEntity aimGround = {}; // Optional authored ground surface for defensive area fire.
	DirectX::XMFLOAT3 operatorStationOffset = {};
	float operatorStationRadius = 0;
	float windupSeconds = .74f;
	float recoverySeconds = 1.15f;
};

enum class EcsSiegeImpactStatus { Unavailable, InvalidEngine, InvalidOperator, DuplicateStroke,
	InvalidTarget, WrongTool, InvalidContact, Obstructed, Damaged, Destroyed, Interrupted };

struct EcsSiegeImpactResult {
	EcsSiegeImpactStatus status = EcsSiegeImpactStatus::Unavailable;
	uint64_t blockerOwnerKey = 0;
	float damage = 0.0f;
	uint32_t wardSpent = 0;
	EcsEntity target = {};
	uint64_t round = 0;
	uint32_t strokeSerial = 0;
	DirectX::XMFLOAT3 contactPoint = {};
	bool hasContact = false;
};

struct EcsSiegeEngineView {
	IsekaiSiege::EnginePhase phase = IsekaiSiege::EnginePhase::Ready;
	float charge = 0;
	bool targetLive = false;
	IsekaiSiege::SiegeTool tool = IsekaiSiege::SiegeTool::ResonanceEngine;
	EcsSiegeImpactStatus lastImpact = EcsSiegeImpactStatus::Unavailable;
	bool operatorReady = false;
	bool interruptedByHit = false;
	bool projectileInFlight = false;
	bool aimValid = false;
	IsekaiSiege::ArcPoint aimOrigin{}, aimEnd{};
	DirectX::XMFLOAT3 projectilePosition = {};
	unsigned ammoRemaining = 0;
	float aimYaw = 0, aimPitch = 0;
};

struct EcsCombatActionStateComponent {
	EcsCombatActionId current = EcsCombatActionId::None;
	EcsCombatActionId queued = EcsCombatActionId::None;
	float time = 0.0f;
	// Previous simulation time, not the last rendered animation sample.
	float previousTime = 0.0f;
	float duration = 0.0f;
	float startup = 0.0f;
	float active = 0.0f;
	float recovery = 0.0f;
	float cancelWindowStart = 0.0f;
	float cancelWindowEnd = 0.0f;
	float hitStopRemaining = 0.0f;
	float moveLockRemaining = 0.0f;
	float activeHitboxRemaining = 0.0f;
	float heavyWorldStopTime = -1.0f;
	float committedMoveDistance = 0.0f;
	float committedMoveRemaining = 0.0f;
	DirectX::XMFLOAT3 committedMoveDirection = { 0.0f, 0.0f, 1.0f };
	isekai::character::ImpactSide hitPresentationSide = isekai::character::ImpactSide::Unknown;
	EcsDodgeDirection8 dodgeDirection8 = EcsDodgeDirection8::Forward;
	uint32_t actionSerial = 0;
	float iframeStart = 0.0f;
	float iframeEnd = 0.0f;
	float lightBufferRemaining = 0.0f;
	float heavyBufferRemaining = 0.0f;
	EcsCombatActionId bufferedHeavyAction = EcsCombatActionId::Heavy;
	float dodgeBufferRemaining = 0.0f;
	DirectX::XMFLOAT3 dodgeBufferDirection = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT2 dodgeBufferMoveAxis = { 0.0f, 0.0f };
	bool dodgeBufferHasDirection = false;
	bool dodgeBufferHadMoveInput = false;
	bool dodgeBufferForceForwardClip = false;
	int comboIndex = 0;
	bool activeHitboxSpawned = false;
	// Unlike activeHitboxSpawned (release consumed), this confirms real emission.
	bool projectileReleased = false;
	bool lightBuffered = false;
	bool heavyBuffered = false;
	bool dodgeBuffered = false;
	float collisionCapsuleHeightScale = 1.0f;
	float collisionCapsuleCenterYOffset = 0.0f;
	float collisionMeshYOffset = 0.0f;
	float collisionEffectiveCapsuleHeight = 0.0f;
	int equippedWeaponSlot = 1;
	bool shieldGuardRequested = false;
	isekai::character::weapon::BowDraw bowDraw;
	isekai::character::compactarms::Chamber crossbow;
	bool bowReleaseBuffered = false; // actual up edge for a press waiting through recovery
	float rangedCooldownRemaining = 0.0f;
	std::array<EcsPlayerCombatArtId, kEcsPlayerCombatArtSlotCount> combatArtSlots = {
		EcsPlayerCombatArtId::RiftstepSlash,
		EcsPlayerCombatArtId::StarwheelCyclone,
		EcsPlayerCombatArtId::HeavenfallBreaker,
		EcsPlayerCombatArtId::AfterimageReversal
	};
	std::array<float, kEcsPlayerCombatArtCount> combatArtCooldownRemaining = {};
	EcsPlayerCombatArtId activeCombatArt = EcsPlayerCombatArtId::None;
	EcsPlayerCombatArtId queuedCombatArt = EcsPlayerCombatArtId::None;
	float combatArtBufferRemaining = 0.0f;
};

struct EcsHurtboxComponent {
	DirectX::XMFLOAT3 localCenter = { 0.0f, 0.9f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.45f, 0.9f, 0.45f };
	bool enabled = true;
};

struct EcsCombatBladePose {
	DirectX::XMFLOAT3 base = {};
	DirectX::XMFLOAT3 tip = {};
	float radius = 0.06f;
};

struct EcsCombatWeaponPose {
	std::array<EcsCombatBladePose, 2> blades = {};
	size_t bladeCount = 0;
	uint64_t signature = 0;
};

// Unsupported means this action intentionally uses its authored volume (for
// example a shockwave or an unarmed strike). Failed must never widen a sword
// strike into the old root-relative hit box.
enum class EcsCombatWeaponPoseStatus { Unsupported, Valid, Failed };
using EcsCombatWeaponPoseSampler = std::function<EcsCombatWeaponPoseStatus(
	EcsEntity, float actionTime, EcsCombatWeaponPose&)>;

enum class EcsImpactDelivery : uint8_t { Effect, Melee, Projectile };

// A launch-time snapshot keeps delayed damage independent of the source's
// current animation/faction. It never authorizes a recycled entity generation.
struct EcsCombatDamageSourceContext {
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	uint32_t actionSerial = 0;
	uint64_t creationSerial = 0;
	DirectX::XMFLOAT3 impactOrigin = {};
	bool hasImpactOrigin = false;
	bool allowDeadSource = false;
	EcsImpactDelivery delivery = EcsImpactDelivery::Projectile;
};

// Forward contact envelope from the requested action's authored active poses.
// Includes blade radius, but excludes target bounds and root-motion travel.
using EcsCombatAttackReachQuery = std::function<EcsCombatWeaponPoseStatus(
	EcsEntity, EcsCombatActionId requestedAction, float& forwardReachMeters)>;

struct EcsHitboxComponent {
	EcsEntity owner = {};
	uint64_t creationSerial = 0;
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	DirectX::XMFLOAT3 localCenter = { 0.0f, 0.95f, 0.85f };
	DirectX::XMFLOAT3 halfExtents = { 0.55f, 0.45f, 0.65f };
	float damage = 10.0f;
	float knockback = 3.0f;
	float hitStun = 0.25f;
	float targetInvulnerableSeconds = 0.08f;
	float hitStopSeconds = 0.045f;
	float remainingSeconds = 0.08f;
	EcsCombatActionId combatAction = EcsCombatActionId::None;
	uint32_t actionSerial = 0;
	float lastEvaluatedActionTime = 0.0f;
	EcsCombatWeaponPose previousWeaponPose = {};
	DirectX::XMFLOAT3 previousOwnerPosition = {};
	bool hasPreviousWeaponPose = false;
	bool active = false;
	bool hitOncePerTarget = true;
	std::vector<uint32_t> hitEntities;
};

struct EcsCombatActionDebugDefinition {
	EcsCombatActionId action = EcsCombatActionId::None;
	float duration = 0.0f;
	float startup = 0.0f;
	float active = 0.0f;
	float recovery = 0.0f;
	float cancelStart = 0.0f;
	float cancelEnd = 0.0f;
	float damage = 0.0f;
	float knockback = 0.0f;
	float hitStun = 0.0f;
	float committedMoveDistance = 0.0f;
	float committedMoveEnd = 0.0f;
	DirectX::XMFLOAT3 hitboxCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 hitboxHalfExtents = { 0.0f, 0.0f, 0.0f };
	bool valid = false;
};

EcsCombatActionDebugDefinition GetEcsCombatActionDefinition(EcsCombatActionId action);
uint64_t GetEcsAnimationClipBindingsRevision();

enum class EcsProjectileKind : uint8_t {
	Arrow,
	MagicBolt,
	MagicAreaOrb,
	EliteMagicOrb,
	EliteMeteor,
	EliteBurstArrow,
	SiegeCinder
};

struct EcsCombatProjectileLaunchPose {
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };
	uint64_t signature = 0;
	float visualScale = 1.0f;
	bool adventurerArrow = false; // chosen by the actual approved socket, used only to render the arrow
};

using EcsCombatProjectileLaunchPoseSampler = std::function<EcsCombatWeaponPoseStatus(
	EcsEntity, EcsCombatActionId, uint32_t actionSerial, float actionTime,
	EcsProjectileKind, EcsCombatProjectileLaunchPose&)>;

// Provenance for a real player bow release, not for an action enum reused by spells.
struct EcsPlayerArrowReleaseSample {
	DirectX::XMFLOAT3 origin = {};
	DirectX::XMFLOAT3 shooterFeet = {};
};

struct EcsProjectileComponent {
	EcsEntity owner = {};
	uint64_t creationSerial = 0;
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	EcsProjectileKind kind = EcsProjectileKind::Arrow;
	float visualScale = 1.0f;
	bool adventurerArrow = false;
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	float damage = 12.0f;
	float knockback = 2.4f;
	float hitStun = 0.24f;
	float targetInvulnerableSeconds = 0.08f;
	float hitStopSeconds = 0.035f;
	float radius = 0.16f;
	float gravity = 9.81f;
	float remainingSeconds = 3.0f;
	float trailEmitTimer = 0.0f;
	float trailEmitInterval = 0.035f;
	float splashRadius = 0.0f;
	float splashDamageScale = 0.70f;
	uint32_t splashMaxTargets = 0;
	EcsCombatActionId combatAction = EcsCombatActionId::None;
	uint32_t actionSerial = 0;
	bool active = true;
	bool charactersOnly = false;
	bool terrainBurst = false; // Flight contacts solids, then the native area resolver settles characters.
	float fracturePower = 0.f; // Charge captured on release; independent of later casts.
	CombatScopedProjectileOrder::ReleaseStamp siegeRelease;
	std::vector<uint32_t> hitEntities;
	std::optional<EcsPlayerArrowReleaseSample> playerArrowRelease;
};

struct EcsProjectileVisualSnapshot {
	EcsEntity entity = {};
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	EcsProjectileKind kind = EcsProjectileKind::Arrow;
	float visualScale = 1.0f;
	bool adventurerArrow = false;
	float radius = 0.0f;
	float splashRadius = 0.0f;
	float remainingSeconds = 0.0f;
};

struct EcsConductorScreenVisual {
	EcsEntity owner{};
	DirectX::XMFLOAT3 floor{}, forward{};
	float remainingSeconds = 0.f;
};

struct EcsEmbeddedArrowVisualSnapshot {
	EcsEntity attachedEntity = {};
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f };
	EcsCombatFaction faction = EcsCombatFaction::Neutral;
	float visualScale = 1.0f;
	bool adventurerArrow = false;
};

struct EcsCombatLockOnComponent {
	EcsEntity target = {};
	float searchRadius = 9.0f;
	float breakRadius = 12.0f;
	float targetDistance = 0.0f;
	float targetHealth = 0.0f;
	float targetMaxHealth = 0.0f;
	size_t candidateCount = 0;
	float switchCooldownRemaining = 0.0f;
	float switchCooldownSeconds = 0.18f;
	float targetLostGraceRemaining = 0.0f;
	float targetLostGraceSeconds = 0.16f;
	float frontAngleWeight = 0.32f;
	bool enabled = true;
	bool locked = false;
	bool lockToggleConsumed = false;
};

enum class EcsSimpleEnemyAiState {
	Idle,
	Patrol,
	Chase,
	Windup,
	Attack,
	Recovery,
	HitStun,
	Dead
};

// AI_NAV_BATTLEFIELD_CHARACTER_MOTOR
enum class EcsSimpleEnemyMoveIntent : uint8_t {
	Hold,
	Approach,
	Retreat,
	Orbit,
	Ability
};

struct EcsSimpleEnemyAiComponent {
	std::string animationSet = "Enemy";
	uint8_t adventurerMobilityLevel = 0;
	isekai::character::Footwork footworkKind = isekai::character::Footwork::None;
	float footworkRemaining = 0.0f, footworkCooldown = 0.0f, footworkSpeed = 0.0f;
	DirectX::XMFLOAT3 footworkDirection = {};
	EcsEntity footworkTarget = {};
	bool footworkReverseSide = false;
	// Large formation units keep the existing crowd grid/LOD; duelists do not.
	bool formationCrowdBody = false;
	// Multi-level encounter roster: walk only onto nearby real support.
	bool localStationSupportOnly = false;
	// Opt-in acquisition limit for melee on stacked floors; zero is legacy.
	float meleeTargetVerticalReachMeters = 0.0f;
	MeleeDefenseTargetLimit meleeDefenseTargetLimit{};
	// Live obstruction-aware acquisition while a ranged actor is stationed.
	bool stationaryRangedAcquisition = false;
	size_t stationaryRangedScanCursor = 0;
	StationaryRangedAcquisition::FocusVolume stationaryRangedFocus{};
	EcsEntity stationaryRangedThreat{};
	// Granted ordinary sword sequence, not a battlefield rank. Zero keeps the
	// actor's original move set; 1-4 uses the matching player light actions.
	uint8_t lightComboLimit = 0;
	// The optional army GPU snapshot need not contain deployed adventurers.
	bool requireCompleteCharacterTargets = false;
	float aggroRadius = 8.0f;
	float attackRange = 1.65f;
	float preferredDistance = 1.35f;
	float leashRadius = 11.0f;
	float moveSpeed = 1.6f;
	DirectX::XMFLOAT3 locomotionVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 desiredLocomotionVelocity = { 0.0f, 0.0f, 0.0f };
	// Per-actor short-lived steering, never a cached collider pointer or route.
	GroundObstacleSteering::State obstacleSteering = {};
	float locomotionAcceleration = 7.5f;
	float locomotionBraking = 10.0f;
	float backoffSpeed = 0.55f;
	float strafeSpeed = 0.22f;
	float faceTurnSpeed = 10.0f;
	float attackCooldown = 1.2f;
	float jumpAttackMinRange = 2.2f;
	float jumpAttackMaxRange = 5.4f;
	float decisionSkill = 0.35f;
	float repositionChance = 0.25f;
	float cooldownRemaining = 0.0f;
	float stateTimer = 0.0f;
	float targetDistance = 0.0f;
	float targetDistanceSq = 0.0f;
	float targetRefreshInterval = 0.0f;
	float targetRefreshTimer = 0.0f;
	float groundProbeInterval = 0.0f;
	float groundProbeTimer = 0.0f;
	float moveIntentHoldRemaining = 0.0f;
	float orbitSide = 1.0f;
	EcsEntity cachedTarget = {};
	// Explicit authored/runtime objective only; world objects are not inserted
	// into nearest-character or battlefield tactical target discovery.
	EcsEntity explicitWorldTarget = {};
	// Optional same-floor walking assignment. Ignored while executing a combat
	// action, and never interpreted as authority to cross a portal or obstacle.
	DirectX::XMFLOAT3 localStation = {};
	bool localStationActive = false;
	IsekaiLocalStationArrival::Mode localStationArrival = IsekaiLocalStationArrival::Mode::Standard;
	IsekaiLocalStationArrival::DeckEdgeSupport localStationDeckEdgeSupport{};
	void SetLocalStationTarget(const DirectX::XMFLOAT3& target,
		IsekaiLocalStationArrival::Mode arrival = IsekaiLocalStationArrival::Mode::Standard) {
		localStation = target;
		localStationArrival = arrival;
		localStationDeckEdgeSupport = {};
	}
	// An in-flight action keeps its original entity generation, not a refreshed
	// nearest target. Recovery-only is sticky until that action finishes.
	EcsEntity actionTarget = {};
	uint32_t actionTargetSerial = 0;
	bool actionRecoveryOnly = false;
	EcsSimpleEnemyMoveIntent moveIntent = EcsSimpleEnemyMoveIntent::Hold;
	int aiProfile = 0;
	bool allowSweepAttack = true;
	bool allowPunchAttack = false;
	bool allowJumpAttack = false;
	bool ranged = false;
	EcsProjectileKind projectileKind = EcsProjectileKind::Arrow;
	float projectileSpeed = 14.0f;
	float projectileDamage = 18.0f;
	float projectileRadius = 0.16f;
	float projectileLifetime = 3.0f;
	float projectileLaunchHeight = 1.25f;
	float projectileLaunchForward = 0.45f;
	float projectileTrailInterval = 0.035f;
	// Runtime-resolved role damage; zero keeps the action timing default.
	float attackDamageOverride = 0.0f;
	EcsSimpleEnemyAiState state = EcsSimpleEnemyAiState::Idle;
	bool enabled = true;
};

struct EcsPhysicsCharacterComponent {
	PhysicsCharacterHandle handle = {};
	bool enabled = true;
	// Authored surfaces, not the last grounded elevation, provide support.
	bool colliderSupportOnly = false;
};

enum class EcsRagdollPoseProfile {
	Auto = 0,
	ForwardFall,
	BackFall,
	LeftFall,
	RightFall,
	HeavyLaunch,
	Collapse
};

struct EcsRagdollComponent {
	bool enabled = true;
	bool active = false;
	bool visualPoseEnabled = true;
	bool advancedPoseEnabled = true;
	bool initialized = false;
	bool disableCharacterController = true;
	bool disableHurtbox = true;
	bool settled = false;
	bool poseProfileLocked = false;
	bool joltAssetReady = false;
	float time = 0.0f;
	float fallSeconds = 0.55f;
	float settleSeconds = 2.5f;
	float limbLooseSeconds = 1.1f;
	float gravity = -18.0f;
	float groundY = 0.0f;
	float strength = 0.0f;
	float settle = 0.0f;
	float boneStrength = 0.45f;
	float impulseScale = 3.2f;
	float bounce = 0.12f;
	float friction = 7.0f;
	float sleepSpeed = 0.08f;
	float sleepDelay = 0.35f;
	float sleepTimer = 0.0f;
	float seed = 0.0f;
	float poseConfidence = 0.0f;
	float lastImpactStrength = 0.0f;
	int assetBodyCount = 0;
	int assetConstraintCount = 0;
	int lastGroundContactCount = 0;
	EcsRagdollPoseProfile poseProfile = EcsRagdollPoseProfile::Auto;
	EcsRagdollPoseProfile resolvedPoseProfile = EcsRagdollPoseProfile::Auto;
	DirectX::XMFLOAT3 fallDirection = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 localFallDirection = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 groundNormal = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 linearVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 initialRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 targetRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 restPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 torsoPose = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 headPose = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 leftArmPose = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rightArmPose = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 leftLegPose = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rightLegPose = { 0.0f, 0.0f, 0.0f };
	bool logged = false;
};

struct EcsThirdPersonCameraRigComponent {
	EcsEntity target = {};
	float distance = 4.2f;
	float height = 1.45f;
	float yaw = 0.0f;
	float pitch = -0.25f;
	float yawSpeed = 2.4f;
	float pitchSpeed = 1.8f;
	float mouseYawSensitivity = 0.0024f;
	float mousePitchSensitivity = 0.0019f;
	float damping = 12.0f;
	bool lockOnAssist = true;
	float lockOnYawDamping = 9.0f;
	float lockOnPitch = -0.12f;
	float lockOnFocusBlend = 0.22f;
	float lockOnDistanceBoost = 0.65f;
	float lockOnSideOffset = 0.28f;
	// Shorten immediately for safety; only recover after a stable clear interval.
	float collisionProbeRadius = 0.25f;
	float collisionRecoveryDelay = 0.18f;
	float collisionRecoveryDamping = 6.0f;
	float collisionResolvedDistance = 0.0f;
	float collisionRecoveryDelayRemaining = 0.0f;
	float collisionAvailableDistance = 0.0f;
	uint64_t collisionHitOwnerKey = 0;
	bool collisionDistanceInitialized = false;
	bool collisionWasBlocked = false;
	bool collisionRecoverWithinClearSpan = false; // Opt in for dense indoor spaces.
	bool active = true;
	// Optional world-Y follow stabilization; never filters orbit input or X/Z.
	// These history fields are runtime-only, not authored camera settings.
	bool smoothVerticalFollow = false;
	bool verticalFollowAirborne = false;
	EcsEntity verticalFollowTarget = {};
	DirectX::XMFLOAT3 verticalFollowPreviousPosition = {};
	float verticalFollowY = 0.0f;
	// Transient over-shoulder framing in metres (camera right, world up).
	DirectX::XMFLOAT2 aimFraming = {};
};

enum class EcsEncounterState {
	Dormant,
	Active,
	Cleared,
	Failed
};

struct EcsEncounterComponent {
	DirectX::XMFLOAT3 localCenter = { 0.0f, 0.0f, 0.0f };
	float radius = 12.0f;
	float activationRadius = 9.0f;
	size_t activeEnemyCount = 0;
	size_t totalEnemyCount = 0;
	EcsEncounterState state = EcsEncounterState::Dormant;
	bool enabled = true;
	bool activatedOnce = false;
	bool completed = false;
	std::string label;
};

enum class EcsLevelFlowState {
	Playing,
	PlayerDefeated,
	Respawning,
	Completed
};

enum class EcsLevelObjectiveKind {
	EnterArena,
	ClearEncounter,
	ReachExit,
	Completed
};

struct EcsLevelFlowComponent {
	bool enabled = true;
	EcsLevelFlowState state = EcsLevelFlowState::Playing;
	EcsLevelObjectiveKind objective = EcsLevelObjectiveKind::EnterArena;
	int objectiveIndex = 0;
	float stateTimer = 0.0f;
	float respawnDelaySeconds = 1.65f;
	DirectX::XMFLOAT3 checkpointPosition = { 0.0f, 0.0f, 0.0f };
	float checkpointYaw = 0.0f;
	EcsEntity player = {};
	EcsEntity encounter = {};
	EcsEntity door = {};
	EcsEntity portal = {};
	bool autoOpenDoorOnEncounterClear = true;
	bool unlockPortalOnEncounterClear = true;
	bool doorOpened = false;
	bool portalUnlocked = false;
	bool completed = false;
	std::string levelName;
	std::string objectiveLabel;
};

struct EcsLevelFlowDebugState {
	bool active = false;
	EcsLevelFlowState state = EcsLevelFlowState::Playing;
	EcsLevelObjectiveKind objective = EcsLevelObjectiveKind::EnterArena;
	int objectiveIndex = 0;
	float stateTimer = 0.0f;
	bool completed = false;
	bool doorOpened = false;
	bool portalUnlocked = false;
	uint32_t playerEntityId = 0;
	uint32_t encounterEntityId = 0;
	uint32_t doorEntityId = 0;
	uint32_t portalEntityId = 0;
	std::string levelName;
	std::string objectiveLabel;
};

enum class EcsOpenFieldHuntRole {
	None,
	Camp,
	RestPoint,
	HuntTarget,
	MonsterTerritory,
	TrackMarker,
	ResourceNode,
	Landmark,
	Shortcut
};

enum class EcsHuntTargetState {
	Dormant,
	Patrol,
	Alert,
	Chase,
	Return
};

struct EcsOpenFieldHuntComponent {
	EcsOpenFieldHuntRole role = EcsOpenFieldHuntRole::None;
	EcsEntity linkedTarget = {};
	EcsEntity linkedTerritory = {};
	uint32_t routeIndex = 0;
	float radius = 2.0f;
	float cooldownSeconds = 2.0f;
	float cooldownRemaining = 0.0f;
	bool enabled = true;
	bool discovered = false;
	std::string label;
};

struct EcsHuntTargetRuntimeComponent {
	EcsHuntTargetState state = EcsHuntTargetState::Dormant;
	EcsHuntTargetState previousState = EcsHuntTargetState::Dormant;
	EcsEntity territory = {};
	EcsEntity activeTrack = {};
	DirectX::XMFLOAT3 homePosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 patrolTarget = { 0.0f, 0.0f, 0.0f };
	float stateTimer = 0.0f;
	float alertRadius = 14.0f;
	float chaseRadius = 7.5f;
	float returnRadius = 22.0f;
	float patrolRadius = 5.0f;
	float patrolSpeed = 0.75f;
	float returnSpeed = 1.85f;
	float distanceToPlayer = 0.0f;
	float distanceToTerritoryCenter = 0.0f;
	uint32_t discoveredTrackCount = 0;
	uint32_t totalTrackCount = 0;
	bool initialized = false;
	bool active = true;
	std::string label;
};

struct EcsOpenFieldHuntDebugState {
	bool active = false;
	EcsHuntTargetState state = EcsHuntTargetState::Dormant;
	uint32_t targetEntityId = 0;
	uint32_t territoryEntityId = 0;
	uint32_t nearestTrackEntityId = 0;
	float targetPlayerDistance = 0.0f;
	float targetTerritoryDistance = 0.0f;
	float nearestTrackDistance = 0.0f;
	uint32_t discoveredTracks = 0;
	uint32_t totalTracks = 0;
	size_t campCount = 0;
	size_t restPointCount = 0;
	size_t resourceNodeCount = 0;
	size_t landmarkCount = 0;
	size_t shortcutCount = 0;
	std::string targetLabel;
};

enum class EcsRouteNodeRole {
	None,
	RestPoint,
	ShortcutGate,
	SealGate,
	Relic,
	Echo,
	EliteGuard,
	Exit
};

enum class EcsRouteProgressionState {
	Dormant,
	ActivateRestPoint,
	Explore,
	UnlockShortcut,
	ClaimRelic,
	DefeatElite,
	OpenSeal,
	ReturnToRest,
	Completed
};

struct EcsRouteNodeComponent {
	EcsRouteNodeRole role = EcsRouteNodeRole::None;
	EcsEntity linkedEntity = {};
	uint32_t routeIndex = 0;
	float radius = 2.0f;
	bool enabled = true;
	bool activated = false;
	bool discovered = false;
	std::string label;
	std::string message;
};

struct EcsRouteProgressionComponent {
	bool enabled = true;
	EcsRouteProgressionState state = EcsRouteProgressionState::ActivateRestPoint;
	int objectiveIndex = 0;
	float stateTimer = 0.0f;
	float respawnDelaySeconds = 1.65f;
	EcsEntity player = {};
	EcsEntity activeRestPoint = {};
	EcsEntity shortcutGate = {};
	EcsEntity sealGate = {};
	EcsEntity relic = {};
	EcsEntity eliteGuard = {};
	EcsEntity exit = {};
	DirectX::XMFLOAT3 restPointPosition = { 0.0f, 0.0f, 0.0f };
	float restPointYaw = 0.0f;
	bool restPointActivated = false;
	bool shortcutUnlocked = false;
	bool hasRelic = false;
	bool eliteDefeated = false;
	bool sealOpened = false;
	bool completed = false;
	bool respawning = false;
	std::string routeName;
	std::string objectiveLabel;
};

struct EcsRouteProgressionDebugState {
	bool active = false;
	EcsRouteProgressionState state = EcsRouteProgressionState::Dormant;
	int objectiveIndex = 0;
	float stateTimer = 0.0f;
	bool restPointActivated = false;
	bool shortcutUnlocked = false;
	bool hasRelic = false;
	bool eliteDefeated = false;
	bool sealOpened = false;
	bool completed = false;
	bool respawning = false;
	uint32_t playerEntityId = 0;
	uint32_t restPointEntityId = 0;
	uint32_t shortcutEntityId = 0;
	uint32_t sealEntityId = 0;
	uint32_t relicEntityId = 0;
	uint32_t eliteEntityId = 0;
	uint32_t exitEntityId = 0;
	size_t restPointCount = 0;
	size_t shortcutCount = 0;
	size_t sealGateCount = 0;
	size_t relicCount = 0;
	size_t echoCount = 0;
	size_t eliteGuardCount = 0;
	size_t exitCount = 0;
	std::string routeName;
	std::string objectiveLabel;
};

struct EcsPlayerTagComponent {
	uint32_t localPlayerIndex = 0;
};

namespace EcsBuiltInTags {
	static constexpr uint64_t Renderable = 1ull << 0;
	static constexpr uint64_t Camera = 1ull << 1;
	static constexpr uint64_t Player = 1ull << 2;
	static constexpr uint64_t Physics = 1ull << 3;
	static constexpr uint64_t Trigger = 1ull << 4;
	static constexpr uint64_t Demo = 1ull << 5;
	static constexpr uint64_t Stress = 1ull << 6;
}

struct EcsTagComponent {
	uint64_t mask = 0;
};

struct EcsLayerComponent {
	uint32_t layer = 0;
	uint32_t mask = 0xffffffffu;
};

enum class EcsPhysicsBodyType {
	Static,
	Kinematic,
	Dynamic
};

struct EcsRigidBodyComponent {
	EcsPhysicsBodyType type = EcsPhysicsBodyType::Static;
	PhysicsMaterialId materialId = PhysicsMaterialId::Default;
	DirectX::XMFLOAT3 linearVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f };
	float mass = 1.0f;
	bool autoMassFromDensity = false;
	float friction = 0.55f;
	float restitution = 0.08f;
	float linearDamping = 0.05f;
	float angularDamping = 0.05f;
	bool useGravity = true;
	bool allowSleeping = true;
	bool useMaterialPreset = false;
	bool enabled = true;
};

enum class EcsColliderShape {
	None,
	Box,
	Sphere,
	Capsule,
	Mesh
};

struct EcsColliderComponent {
	EcsColliderShape shape = EcsColliderShape::None;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
	float radius = 0.5f;
	float height = 1.0f;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
	bool useMaterialPreset = true;
	PhysicsCollisionLayer collisionLayer = PhysicsCollisionLayer::WorldStatic;
	uint32_t collisionMask = 0;
	bool overrideCollisionLayer = false;
	bool isTrigger = false;
	bool enabled = true;
};

struct EcsPhysicsEvent {
	enum class Type {
		ContactBegin,
		ContactEnd,
		TriggerEnter,
		TriggerStay,
		TriggerExit
	};

	uint64_t sequence = 0;
	Type type = Type::ContactBegin;
	EcsEntity a = {};
	EcsEntity b = {};
	DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	std::string label;
};

struct EcsGameplayEvent {
	enum class Type {
		InteractionRequested,
		InteractionPerformed,
		InteractionBlocked,
		CombatActionStarted,
		CombatHit,
		CombatDamage,
		CombatDamageIgnored,
		CombatDeath,
		EncounterStarted,
		EncounterCompleted,
		LevelObjectiveChanged,
		LevelCompleted,
		PlayerDefeated,
		PlayerRespawned,
		WorldTargetDamaged,
		WorldTargetDestroyed
	};

	uint64_t sequence = 0;
	uint64_t creationSerial = 0;
	Type type = Type::InteractionRequested;
	EcsEntity actor = {};
	EcsEntity target = {};
	EcsInteractableKind interactableKind = EcsInteractableKind::Pickup;
	EcsCombatActionId combatAction = EcsCombatActionId::None;
	uint32_t actionSerial = 0;
	DirectX::XMFLOAT3 contactPoint = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 contactNormal = { 0.0f, 1.0f, 0.0f };
	float value = 0.0f;
	float healthBefore = 0.0f;
	float healthAfter = 0.0f;
	bool hasContact = false;
	bool hasHealthDelta = false;
	std::string label;
	// Set by the detector. Never infer delayed physical contact from a label, damage or faction.
	EcsImpactDelivery impactDelivery = EcsImpactDelivery::Effect;
	float authoredHitStop = 0.0f;
	EcsGameplayEventDomain domain = EcsGameplayEventDomain::Campaign;
	uint64_t domainVisit = 0;
	std::optional<EcsPlayerArrowReleaseSample> playerArrowRelease;
};

enum class EcsCombatPresentationEventKind {
	Hit,
	HeavyHit,
	Death,
	Dodge,
	LockOn,
	StaminaEmpty,
	EnemyTelegraph,
	EncounterStart,
	EncounterClear,
	ProjectileTrail,
	ProjectileImpact,
	ShieldContact,
	ShieldShoveResistance,
	HeavyWeaponWorldContact
};

// Rendering provenance for the splitmoon staff. The ordinary impact FX
// keeps its MagicBoltImpact label; only traces left on level surfaces use this.
enum class EcsConductorBoltContact : uint8_t { Unspecified, Body, Ground, Solid };

struct EcsCombatPresentationEvent {
	uint64_t sequence = 0;
	uint64_t creationSerial = 0;
	EcsCombatPresentationEventKind kind = EcsCombatPresentationEventKind::Hit;
	EcsEntity actor = {};
	EcsEntity target = {};
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	// Zero means the producer has no reliable attack/travel direction. Presentation
	// consumers can then choose an isotropic response instead of inventing +Z.
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	float value = 0.0f;
	// World-space gameplay coverage represented by this event. Zero means the
	// event is a point effect rather than an area attack.
	float effectRadius = 0.0f;
	float age = 0.0f;
	float lifetime = 0.85f;
	bool playerInvolved = false;
	bool applied = false;
	bool showDebugMarker = true;
	EcsConductorBoltContact conductorBoltContact = EcsConductorBoltContact::Unspecified;
	std::string label;
	EcsGameplayEventDomain domain = EcsGameplayEventDomain::Campaign;
	uint64_t domainVisit = 0;
	// Trail provenance is independent of the presentation event's own serial.
	uint64_t sourceArrowPairRound = 0;
	uint64_t sourceArrowProjectileSerial = 0;
	uint32_t sourceArrowOpeningSerial = 0;
	uint32_t sourceArrowActionSerial = 0;
};

struct EcsCombatTransientCleanupResult {
	size_t hitboxes = 0;
	size_t projectiles = 0;
	size_t embeddedArrows = 0;
	size_t presentationEvents = 0;
	size_t Total() const { return hitboxes + projectiles + embeddedArrows + presentationEvents; }
};

struct EcsCombatFeedbackSettings {
	bool enabled = true;
	bool hitStopEnabled = true;
	bool cameraShakeEnabled = true;
	bool damageNumbersEnabled = true;
	bool deathMarkerEnabled = true;
	float lightHitStopSeconds = 0.055f;
	float heavyHitStopSeconds = 0.095f;
	float deathHitStopSeconds = 0.110f;
	float cameraShakeStrength = 0.055f;
	float cameraShakeDuration = 0.16f;
	float damageNumberLifetime = 0.85f;
	float damageNumberRiseSpeed = 0.85f;
};

struct EcsCombatFeedbackStats {
	size_t activeDamageNumbers = 0;
	size_t activePresentationEvents = 0;
	size_t processedEvents = 0;
	size_t processedPresentationEvents = 0;
	size_t hitPresentationEvents = 0;
	size_t deathPresentationEvents = 0;
	size_t dodgePresentationEvents = 0;
	size_t lockOnPresentationEvents = 0;
	size_t staminaEmptyPresentationEvents = 0;
	float cameraShakeRemaining = 0.0f;
	float cameraShakeAmplitude = 0.0f;
	float lastDamage = 0.0f;
	uint32_t lastDamageTarget = 0;
};

struct EcsDodgeIFrameDamageProbeResult {
	bool valid = false;
	bool ignored = false;
	bool applied = false;
	float damage = 0.0f;
	float healthBefore = 0.0f;
	float healthAfter = 0.0f;
	float invulnerableBefore = 0.0f;
};

enum class EcsRepresentationKind {
	None,
	StaticMesh,
	Primitive,
	Gltf,
	LightweightProxy
};

struct EcsRepresentationComponent {
	EcsRepresentationKind kind = EcsRepresentationKind::None;
	int lodLevel = 0;
	float maxDrawDistance = 0.0f;
	bool visible = true;
};

struct EcsCullingComponent {
	bool visible = true;
	bool culledByDistance = false;
	float distanceToCamera = 0.0f;
};

struct EcsClosureDemoComponent {
	bool enabled = true;
	float orbitRadius = 0.0f;
	float orbitSpeed = 0.0f;
	float phase = 0.0f;
};

struct EcsLifetimeComponent {
	float age = 0.0f;
	float lifetime = 0.0f;
	bool destroyOnExpire = true;
};

struct EcsPingPongMotionComponent {
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 axis = { 1.0f, 0.0f, 0.0f };
	float amplitude = 0.0f;
	float speed = 0.0f;
	float phase = 0.0f;
	float yawSpeed = 0.0f;
	float age = 0.0f;
};

struct EcsStressAgentComponent {
	uint32_t serial = 0;
	int archetype = 0;
};

struct EcsStressSpawnDesc {
	const char* debugName = nullptr;
	uint32_t serial = 0;
	int archetype = 0;
	bool gltf = false;
	RenderAssetHandle gltfAsset = {};
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 axis = { 1.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	float amplitude = 0.0f;
	float speed = 0.0f;
	float phase = 0.0f;
	float yawSpeed = 0.0f;
	float lifetime = 0.0f;
	float animationTime = 0.0f;
	float animationSpeed = 1.0f;
};

struct EcsInputSnapshot {
	bool debugCameraActive = false;
	bool toggleDebugCameraPressed = false;
	bool yawLeft = false;
	bool yawRight = false;
	bool pitchUp = false;
	bool pitchDown = false;
	bool moveForward = false;
	bool moveBackward = false;
	bool moveLeft = false;
	bool moveRight = false;
	bool moveUp = false;
	bool moveDown = false;
	bool fastModifier = false;
	bool slowModifier = false;
	DirectX::XMFLOAT2 moveAxis = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 lookAxis = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 lookDelta = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 mousePosition = { 0.0f, 0.0f };
	bool mouseLookActive = false;
	bool mousePositionValid = false;
	bool mousePrimaryPressed = false;
	bool gamepadConnected = false;
	int keyboardPressedVirtualKey = 0;
	float mouseWheelDelta = 0.0f;
	bool overworldZoomInDown = false;
	bool overworldZoomOutDown = false;
	bool toggleDebugUiPressed = false;
	bool jumpPressed = false;
	bool sprintHeld = false;
	bool interactPressed = false;
	bool interactHeld = false;
	bool inventoryPressed = false;
	bool worldMapPressed = false;
	bool hudDensityPressed = false;
	bool weaponSlot1Pressed = false;
	bool weaponSlot2Pressed = false;
	bool lightAttackPressed = false;
	bool lightAttackHeld = false;
	bool lightAttackReleased = false;
	bool weaponInputAvailable = false;
	bool ownedArenaWeaponReplay = false; // project-local replay, not generic AI intent authority
	bool shieldGuardHeld = false;
	bool heavyAttackPressed = false;
	bool companionFollowupPressed = false;
	bool dodgePressed = false;
	bool professionTechniquePressed = false;
	bool ctrlDashPressed = false;
	bool lockOnPressed = false;
	bool lockOnLeftPressed = false;
	bool lockOnRightPressed = false;
	bool combatArtSlot1Pressed = false;
	bool combatArtSlot2Pressed = false;
	bool combatArtSlot3Pressed = false;
	bool combatArtSlot4Pressed = false;
	bool pausePressed = false;
	bool aiInputIntentActive = false;
	DirectX::XMFLOAT2 aiInputIntentMoveAxis = { 0.0f, 0.0f };
	bool aiInputIntentSprintHeld = false;
	bool aiActionIntentActive = false;
};

struct EcsPrefabNodeDesc {
	uint32_t sourceId = 0;
	std::string name;
	bool hasTransform = false;
	EcsTransformComponent transform = {};
	bool hasVisibility = false;
	EcsVisibilityComponent visibility = {};
	bool hasBounds = false;
	EcsBoundsComponent bounds = {};
	bool hasPointLight = false;
	EcsPointLightComponent pointLight = {};
	bool hasStaticMeshRenderable = false;
	EcsStaticMeshRenderableComponent staticMeshRenderable = {};
	bool hasPrimitiveRenderable = false;
	EcsPrimitiveRenderableComponent primitiveRenderable = {};
	bool hasGltfRenderable = false;
	EcsGltfRenderableComponent gltfRenderable = {};
	bool hasAnimationPlayer = false;
	EcsAnimationPlayerComponent animationPlayer = {};
	bool hasAnimationState = false;
	EcsAnimationStateComponent animationState = {};
	bool hasAnimationClipSet = false;
	EcsAnimationClipSetComponent animationClipSet = {};
	bool hasVoxelRigAnimPart = false;
	EcsVoxelRigAnimPartComponent voxelRigAnimPart = {};
	bool hasBattlefieldVoxelVisual = false;
	EcsBattlefieldVoxelVisualComponent battlefieldVoxelVisual = {};
	bool hasAmbientNpc = false;
	EcsAmbientNpcComponent ambientNpc = {};
	bool hasBattlefieldTactic = false;
	EcsBattlefieldTacticComponent battlefieldTactic = {};
	bool hasIkRig = false;
	EcsIkRigComponent ikRig = {};
	bool hasCharacterIk = false;
	EcsCharacterIkComponent characterIk = {};
	bool hasAssetReference = false;
	EcsAssetReferenceComponent assetReference = {};
	bool hasCamera = false;
	EcsCameraComponent camera = {};
	bool hasDebugCameraController = false;
	EcsDebugCameraControllerComponent debugCameraController = {};
	bool hasPlayerController = false;
	EcsPlayerControllerComponent playerController = {};
	bool hasCharacterIntent = false;
	EcsCharacterIntentComponent characterIntent = {};
	bool hasCharacterMotor = false;
	EcsCharacterMotorComponent characterMotor = {};
	bool hasGrounding = false;
	EcsGroundingComponent grounding = {};
	bool hasInteractable = false;
	EcsInteractableComponent interactable = {};
	bool hasDoor = false;
	EcsDoorComponent door = {};
	bool hasPortal = false;
	EcsPortalComponent portal = {};
	bool hasTriggerVolume = false;
	EcsTriggerVolumeComponent triggerVolume = {};
	bool hasInteractionQuery = false;
	EcsInteractionQueryComponent interactionQuery = {};
	bool hasFocusedInteractable = false;
	EcsFocusedInteractableComponent focusedInteractable = {};
	bool hasAbility = false;
	EcsAbilityComponent ability = {};
	bool hasCombatStats = false;
	EcsCombatStatsComponent combatStats = {};
	bool hasCombatActionState = false;
	EcsCombatActionStateComponent combatActionState = {};
	bool hasHurtbox = false;
	EcsHurtboxComponent hurtbox = {};
	bool hasHitbox = false;
	EcsHitboxComponent hitbox = {};
	bool hasProjectile = false;
	EcsProjectileComponent projectile = {};
	bool hasCombatLockOn = false;
	EcsCombatLockOnComponent combatLockOn = {};
	bool hasSimpleEnemyAi = false;
	EcsSimpleEnemyAiComponent simpleEnemyAi = {};
	bool hasEncounter = false;
	EcsEncounterComponent encounter = {};
	bool hasLevelFlow = false;
	EcsLevelFlowComponent levelFlow = {};
	bool hasOpenFieldHunt = false;
	EcsOpenFieldHuntComponent openFieldHunt = {};
	bool hasHuntTargetRuntime = false;
	EcsHuntTargetRuntimeComponent huntTargetRuntime = {};
	bool hasRouteNode = false;
	EcsRouteNodeComponent routeNode = {};
	bool hasRouteProgression = false;
	EcsRouteProgressionComponent routeProgression = {};
	bool hasPhysicsCharacter = false;
	EcsPhysicsCharacterComponent physicsCharacter = {};
	bool hasRagdoll = false;
	EcsRagdollComponent ragdoll = {};
	bool hasThirdPersonCameraRig = false;
	EcsThirdPersonCameraRigComponent thirdPersonCameraRig = {};
	bool hasPlayerTag = false;
	EcsPlayerTagComponent playerTag = {};
	bool hasTags = false;
	EcsTagComponent tags = {};
	bool hasLayer = false;
	EcsLayerComponent layer = {};
	bool hasRigidBody = false;
	EcsRigidBodyComponent rigidBody = {};
	bool hasCollider = false;
	EcsColliderComponent collider = {};
	bool hasRepresentation = false;
	EcsRepresentationComponent representation = {};
	bool hasCulling = false;
	EcsCullingComponent culling = {};
	bool hasClosureDemo = false;
	EcsClosureDemoComponent closureDemo = {};
	bool hasLifetime = false;
	EcsLifetimeComponent lifetime = {};
	bool hasPingPongMotion = false;
	EcsPingPongMotionComponent pingPongMotion = {};
	bool hasStressAgent = false;
	EcsStressAgentComponent stressAgent = {};
	std::vector<EcsPrefabNodeDesc> children;
};

struct EcsPrefabDesc {
	std::string name;
	EcsPrefabNodeDesc root;
};

struct EcsEntityRemapEntry {
	uint32_t sourceId = 0;
	EcsEntity entity = {};
};

struct EcsSpawnResult {
	EcsEntity root = {};
	std::vector<EcsEntityRemapEntry> remap;
};

struct EcsWorldStats {
	size_t aliveEntities = 0;
	size_t transforms = 0;
	size_t renderables = 0;
	size_t primitiveRenderables = 0;
	size_t pointLights = 0;
	size_t cameras = 0;
	size_t tags = 0;
	size_t layers = 0;
	size_t rigidBodies = 0;
	size_t colliders = 0;
	size_t characterMotors = 0;
	size_t interactables = 0;
	size_t doors = 0;
	size_t portals = 0;
	size_t triggerVolumes = 0;
	size_t activeTriggerVolumes = 0;
	size_t activeTriggerOverlaps = 0;
	size_t interactionQueries = 0;
	size_t focusedInteractables = 0;
	size_t abilities = 0;
	size_t combatStats = 0;
	size_t combatActionStates = 0;
	size_t hurtboxes = 0;
	size_t hitboxes = 0;
	size_t projectiles = 0;
	size_t combatLockOns = 0;
	size_t combatLockedTargets = 0;
	size_t simpleEnemyAi = 0;
	size_t battlefieldTactics = 0;
	size_t ambientNpcs = 0;
	size_t ambientNpcPausing = 0;
	size_t ambientNpcWalking = 0;
	size_t ambientNpcWatchingPlayer = 0;
	size_t enemyAiIdle = 0;
	size_t enemyAiPatrol = 0;
	size_t enemyAiChase = 0;
	size_t enemyAiWindup = 0;
	size_t enemyAiAttack = 0;
	size_t enemyAiRecovery = 0;
	size_t enemyAiHitStun = 0;
	size_t enemyAiDead = 0;
	int firstEnemyAiState = 0;
	float firstEnemyAiTargetDistance = 0.0f;
	float firstEnemyAiCooldown = 0.0f;
	size_t encounters = 0;
	size_t activeEncounters = 0;
	size_t clearedEncounters = 0;
	size_t encounterStartedEvents = 0;
	size_t encounterCompletedEvents = 0;
	size_t levelFlows = 0;
	size_t activeLevelFlows = 0;
	size_t completedLevelFlows = 0;
	size_t levelObjectiveEvents = 0;
	size_t levelCompletedEvents = 0;
	size_t playerDefeatedEvents = 0;
	size_t playerRespawnedEvents = 0;
	int firstEncounterState = 0;
	size_t firstEncounterActiveEnemies = 0;
	size_t firstEncounterTotalEnemies = 0;
	size_t openFieldHuntComponents = 0;
	size_t huntTargetRuntimes = 0;
	size_t huntCamps = 0;
	size_t huntRestPoints = 0;
	size_t huntTargets = 0;
	size_t huntTerritories = 0;
	size_t huntTracks = 0;
	size_t huntDiscoveredTracks = 0;
	size_t huntResources = 0;
	int firstHuntTargetState = 0;
	float firstHuntTargetPlayerDistance = 0.0f;
	size_t routeNodes = 0;
	size_t routeProgressions = 0;
	size_t activeRouteProgressions = 0;
	size_t completedRouteProgressions = 0;
	size_t routeRestPoints = 0;
	size_t routeShortcuts = 0;
	size_t routeSealGates = 0;
	size_t routeRelics = 0;
	size_t routeEchoes = 0;
	size_t routeEliteGuards = 0;
	int firstRouteProgressionState = 0;
	size_t combatAlive = 0;
	size_t combatEnemies = 0;
	size_t combatHitEvents = 0;
	size_t combatDamageEvents = 0;
	size_t combatDamageIgnoredEvents = 0;
	size_t combatDeathEvents = 0;
	size_t combatFeedbackEvents = 0;
	size_t combatDamageNumbers = 0;
	float combatCameraShakeRemaining = 0.0f;
	float combatCameraShakeAmplitude = 0.0f;
	size_t physicsCharacters = 0;
	size_t ragdolls = 0;
	size_t activeRagdolls = 0;
	size_t settledRagdolls = 0;
	size_t advancedRagdolls = 0;
	int firstActiveRagdollProfile = 0;
	float firstActiveRagdollSettle = 0.0f;
	float firstActiveRagdollImpact = 0.0f;
	size_t ragdollAssetBodyCount = 0;
	size_t ragdollAssetConstraintCount = 0;
	size_t thirdPersonCameraRigs = 0;
	size_t playerTags = 0;
	size_t representations = 0;
	size_t isekaiVoxelActorRoots = 0;
	size_t isekaiVoxelNpcRoots = 0;
	size_t isekaiVoxelMerchantRoots = 0;
	size_t isekaiVoxelCompanionRoots = 0;
	size_t isekaiVoxelEnemyRoots = 0;
	size_t culling = 0;
	size_t closureDemos = 0;
	size_t pingPongMotions = 0;
	size_t stressAgents = 0;
	size_t animationPlayers = 0;
	size_t animationStates = 0;
	size_t animationClipSets = 0;
	size_t voxelRigAnimParts = 0;
	size_t ikRigs = 0;
	size_t characterIk = 0;
	size_t pendingPhysicsEvents = 0;
	size_t contactBeginEvents = 0;
	size_t contactEndEvents = 0;
	size_t triggerEnterEvents = 0;
	size_t triggerStayEvents = 0;
	size_t triggerExitEvents = 0;
	size_t pendingGameplayEvents = 0;
	size_t interactionRequestedEvents = 0;
	size_t interactionPerformedEvents = 0;
	size_t interactionBlockedEvents = 0;
	size_t sceneQueryDebugRecords = 0;
	size_t sceneQueryInteraction = 0;
	size_t sceneQueryCamera = 0;
	size_t sceneQueryIkFoot = 0;
	size_t sceneQueryTrigger = 0;
	size_t sceneQueryCharacter = 0;
	size_t sceneQueryBlocked = 0;
};

template <typename T>
class EcsComponentPool {
public:
	void Clear() {
		mSparse.clear();
		mDenseEntities.clear();
		mComponents.clear();
	}

	bool Has(uint32_t entityId) const {
		if (entityId == 0 || entityId >= mSparse.size()) {
			return false;
		}
		const uint32_t denseIndex = mSparse[entityId];
		return denseIndex != kInvalidIndex &&
			denseIndex < mDenseEntities.size() &&
			mDenseEntities[denseIndex] == entityId;
	}

	T* Get(uint32_t entityId) {
		if (!Has(entityId)) {
			return nullptr;
		}
		return &mComponents[mSparse[entityId]];
	}

	const T* Get(uint32_t entityId) const {
		if (!Has(entityId)) {
			return nullptr;
		}
		return &mComponents[mSparse[entityId]];
	}

	T& Assign(uint32_t entityId, const T& component) {
		EnsureSparse(entityId);
		if (Has(entityId)) {
			T& existing = mComponents[mSparse[entityId]];
			existing = component;
			return existing;
		}
		const uint32_t denseIndex = static_cast<uint32_t>(mComponents.size());
		mSparse[entityId] = denseIndex;
		mDenseEntities.push_back(entityId);
		mComponents.push_back(component);
		return mComponents.back();
	}

	void Remove(uint32_t entityId) {
		if (!Has(entityId)) {
			return;
		}
		const uint32_t denseIndex = mSparse[entityId];
		const uint32_t lastIndex = static_cast<uint32_t>(mComponents.size() - 1);
		if (denseIndex != lastIndex) {
			mComponents[denseIndex] = mComponents[lastIndex];
			mDenseEntities[denseIndex] = mDenseEntities[lastIndex];
			mSparse[mDenseEntities[denseIndex]] = denseIndex;
		}
		mComponents.pop_back();
		mDenseEntities.pop_back();
		mSparse[entityId] = kInvalidIndex;
	}

	size_t Size() const { return mComponents.size(); }
	uint32_t EntityIdAt(size_t index) const { return mDenseEntities[index]; }
	T& ComponentAt(size_t index) { return mComponents[index]; }
	const T& ComponentAt(size_t index) const { return mComponents[index]; }

private:
	static constexpr uint32_t kInvalidIndex = 0xffffffffu;

	void EnsureSparse(uint32_t entityId) {
		if (entityId >= mSparse.size()) {
			mSparse.resize(entityId + 1, kInvalidIndex);
		}
	}

	std::vector<uint32_t> mSparse;
	std::vector<uint32_t> mDenseEntities;
	std::vector<T> mComponents;
};

struct EcsRenderSubmitFilter {
	bool enabled = false;
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
	ViewFrustumCullData frustum = {};
};

// Spatial simulation partition used by the Isekai large/local-map layout.
// This is deliberately independent from camera/frustum culling: entities in
// the active map keep simulating even when the god-view camera looks away,
// while entities belonging to every other map retain their state and sleep.
struct EcsSimulationFilter {
	bool enabled = false;
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
};

class EcsWorld {
public:
	// Nonowning, single-thread observation sink. Bind/unbind on the native owner
	// thread; the installed SDK journal must outlive this world and its scopes.
	void BindDataChangeJournal(AiDataChangeJournal* journal, uint64_t sessionId = 0);
	const AiDataChangeContext& GetDataChangeContext() const;
	class DataChangeScope {
	public:
		DataChangeScope(EcsWorld& world, const AiDataChangeContext& context);
		~DataChangeScope();
		DataChangeScope(const DataChangeScope&) = delete;
		DataChangeScope& operator=(const DataChangeScope&) = delete;
	private:
		EcsWorld* mWorld = nullptr;
		AiDataChangeContext mPreviousContext;
		bool mPreviousContextValid = true;
	};
	// Observe authored pose / light / five material parameters only. Mutable references,
	// internal simulation writes, fixtureVolume and GPU-derived values are uncovered.
	bool SetLocalTransform(EcsEntity entity, const EcsTransformComponent& component,
		const AiDataChangeContext& context = {});
	bool SetPointLightParameters(EcsEntity entity, const EcsPointLightComponent& component,
		const AiDataChangeContext& context = {});
	static bool ValidateMaterialParameters(const EcsMaterialParameters& parameters);
	bool GetMaterialParameters(EcsEntity entity, EcsMaterialParameters& parameters) const;
	bool SetMaterialParameters(EcsEntity entity, const EcsMaterialParameters& parameters,
		const AiDataChangeContext& context = {});
	void Clear();
	// Clear invalidates all entity handles even when this EcsWorld object survives.
	uint64_t GetWorldLifetimeEpoch() const { return mDataChangeWorldEpoch; }

	EcsEntity CreateEntity(const char* debugName = nullptr);
	void DestroyEntity(EcsEntity entity);
	// Destroys a prefab root and every child spawned under it.  Callers that
	// own temporary compound actors (such as the arena lab) can cleanly rebuild
	// without leaving renderables, colliders, or animation parts behind.
	void DestroyEntityHierarchy(EcsEntity entity);
	bool IsAlive(EcsEntity entity) const;
	// World presence, not life or allegiance. Includes attached visuals/colliders.
	bool IsCharacterDeployed(EcsEntity entity) const;
	bool TryGetCharacterBodyCapsule(EcsEntity entity, float& radius, float& height) const;
	struct GroundContactDisplacement { EcsEntity actor{}; DirectX::XMFLOAT3 from{},to{}; float radius=0.f,height=0.f; };
	std::optional<GroundContactDisplacement> PlanGroundContactDisplacement(PhysicsWorld& physics,EcsEntity actor,
		DirectX::XMFLOAT3 horizontalDelta,uint64_t driveOwner) const;
	bool CommitGroundContactDisplacements(const GroundContactDisplacement* moves,size_t count);
	void SetTraversalMotorCallbacks(EcsTraversalMotorCallbacks callbacks) { mTraversalMotor = callbacks; }
	void SetScopedWorldProjectileResolver(void* context, EcsScopedWorldProjectileResolver resolver,
		EcsScopedProjectileGeometry geometry = nullptr) {
		mScopedWorldProjectileContext = context;
		mScopedWorldProjectileResolver = resolver;
		mScopedProjectileGeometry = resolver ? geometry : nullptr;
	}
	// NPC grounding here is eligibility, not measured support. A route must
	// establish the actual ground owner at these feet before reserving.
	bool TryDescribeTraversalActor(EcsEntity actor, EcsTraversalMotorFrame& frame, PhysicsCharacterDesc& desc) const;
	// Traversal can lose its reservation before the real capsule reaches support.
	bool TraversalLandingPending(EcsEntity actor) const;
	bool HasTraversalMotorLease(EcsEntity actor) const { return TraversalMotorOwnsStep(actor); }

	EcsNameComponent& AddName(EcsEntity entity, const EcsNameComponent& component);
	EcsTransformComponent& AddTransform(EcsEntity entity, const EcsTransformComponent& component);
	EcsLocalToWorldComponent& AddLocalToWorld(EcsEntity entity, const EcsLocalToWorldComponent& component);
	EcsVisibilityComponent& AddVisibility(EcsEntity entity, const EcsVisibilityComponent& component);
	EcsBoundsComponent& AddBounds(EcsEntity entity, const EcsBoundsComponent& component);
	EcsPointLightComponent& AddPointLight(EcsEntity entity, const EcsPointLightComponent& component);
	EcsStaticMeshRenderableComponent& AddStaticMeshRenderable(EcsEntity entity, const EcsStaticMeshRenderableComponent& component);
	EcsPrimitiveRenderableComponent& AddPrimitiveRenderable(EcsEntity entity, const EcsPrimitiveRenderableComponent& component);
	EcsGltfRenderableComponent& AddGltfRenderable(EcsEntity entity, const EcsGltfRenderableComponent& component);
	EcsAnimationPlayerComponent& AddAnimationPlayer(EcsEntity entity, const EcsAnimationPlayerComponent& component);
	EcsAnimationStateComponent& AddAnimationState(EcsEntity entity, const EcsAnimationStateComponent& component);
	EcsAnimationClipSetComponent& AddAnimationClipSet(EcsEntity entity, const EcsAnimationClipSetComponent& component);
	EcsVoxelRigAnimPartComponent& AddVoxelRigAnimPart(EcsEntity entity, const EcsVoxelRigAnimPartComponent& component);
	EcsBattlefieldVoxelVisualComponent& AddBattlefieldVoxelVisual(EcsEntity entity, const EcsBattlefieldVoxelVisualComponent& component);
	EcsAmbientNpcComponent& AddAmbientNpc(EcsEntity entity, const EcsAmbientNpcComponent& component);
	EcsBattlefieldTacticComponent& AddBattlefieldTactic(EcsEntity entity, const EcsBattlefieldTacticComponent& component);
	EcsIkRigComponent& AddIkRig(EcsEntity entity, const EcsIkRigComponent& component);
	EcsCharacterIkComponent& AddCharacterIk(EcsEntity entity, const EcsCharacterIkComponent& component);
	EcsAssetReferenceComponent& AddAssetReference(EcsEntity entity, const EcsAssetReferenceComponent& component);
	EcsCameraComponent& AddCamera(EcsEntity entity, const EcsCameraComponent& component);
	EcsDebugCameraControllerComponent& AddDebugCameraController(EcsEntity entity, const EcsDebugCameraControllerComponent& component);
	EcsPlayerControllerComponent& AddPlayerController(EcsEntity entity, const EcsPlayerControllerComponent& component);
	EcsCharacterIntentComponent& AddCharacterIntent(EcsEntity entity, const EcsCharacterIntentComponent& component);
	EcsCharacterMotorComponent& AddCharacterMotor(EcsEntity entity, const EcsCharacterMotorComponent& component);
	EcsGroundingComponent& AddGrounding(EcsEntity entity, const EcsGroundingComponent& component);
	EcsInteractableComponent& AddInteractable(EcsEntity entity, const EcsInteractableComponent& component);
	EcsDoorComponent& AddDoor(EcsEntity entity, const EcsDoorComponent& component);
	EcsPortalComponent& AddPortal(EcsEntity entity, const EcsPortalComponent& component);
	EcsTriggerVolumeComponent& AddTriggerVolume(EcsEntity entity, const EcsTriggerVolumeComponent& component);
	EcsInteractionQueryComponent& AddInteractionQuery(EcsEntity entity, const EcsInteractionQueryComponent& component);
	EcsFocusedInteractableComponent& AddFocusedInteractable(EcsEntity entity, const EcsFocusedInteractableComponent& component);
	EcsAbilityComponent& AddAbility(EcsEntity entity, const EcsAbilityComponent& component);
	EcsCombatStatsComponent& AddCombatStats(EcsEntity entity, const EcsCombatStatsComponent& component);
	EcsDamageableWorldComponent& AddDamageableWorld(EcsEntity entity, const EcsDamageableWorldComponent& component);
	bool RegisterSiegeEngine(EcsEntity engine, const EcsSiegeEngineComponent& component);
	bool AimSiegeCatapult(PhysicsWorld& physics, EcsEntity engine, EcsEntity user,
		const DirectX::XMFLOAT3& cameraOrigin, const DirectX::XMFLOAT3& viewDirection);
	bool AimSiegeBallista(PhysicsWorld& physics, EcsEntity engine, EcsEntity user,
		const DirectX::XMFLOAT3& aimOrigin, const DirectX::XMFLOAT3& viewDirection, EcsEntity observedThreat = {});
	void CancelSiegeEngineUse(EcsEntity engine);
	bool ReassignDeployedRamOperator(EcsEntity engine, uint64_t round, EcsEntity previous, EcsEntity replacement);
	bool BeginSiegeEngineUse(EcsEntity engine, EcsEntity user);
	std::optional<EcsSiegeImpactResult> AdvanceSiegeEngineUse(PhysicsWorld& physics, EcsEntity engine, float dt);
	std::optional<EcsSiegeEngineView> ObserveSiegeEngine(EcsEntity engine) const;
	// Internal gameplay entry, called by the owning engine action at a contact
	// frame. It verifies the first actual collider instead of trusting a UI hit.
	EcsSiegeImpactResult CommitSiegeEngineImpact(PhysicsWorld& physics, EcsEntity engine,
		EcsEntity operatorEntity, EcsEntity target, uint32_t strokeSerial, const DirectX::XMFLOAT3& endPoint);
	EcsCombatActionStateComponent& AddCombatActionState(EcsEntity entity, const EcsCombatActionStateComponent& component);
	EcsHurtboxComponent& AddHurtbox(EcsEntity entity, const EcsHurtboxComponent& component);
	EcsHitboxComponent& AddHitbox(EcsEntity entity, const EcsHitboxComponent& component);
	EcsProjectileComponent& AddProjectile(EcsEntity entity, const EcsProjectileComponent& component);
	EcsCombatLockOnComponent& AddCombatLockOn(EcsEntity entity, const EcsCombatLockOnComponent& component);
	EcsSimpleEnemyAiComponent& AddSimpleEnemyAi(EcsEntity entity, const EcsSimpleEnemyAiComponent& component);
	EcsEncounterComponent& AddEncounter(EcsEntity entity, const EcsEncounterComponent& component);
	EcsLevelFlowComponent& AddLevelFlow(EcsEntity entity, const EcsLevelFlowComponent& component);
	EcsOpenFieldHuntComponent& AddOpenFieldHunt(EcsEntity entity, const EcsOpenFieldHuntComponent& component);
	EcsHuntTargetRuntimeComponent& AddHuntTargetRuntime(EcsEntity entity, const EcsHuntTargetRuntimeComponent& component);
	EcsRouteNodeComponent& AddRouteNode(EcsEntity entity, const EcsRouteNodeComponent& component);
	EcsRouteProgressionComponent& AddRouteProgression(EcsEntity entity, const EcsRouteProgressionComponent& component);
	EcsPhysicsCharacterComponent& AddPhysicsCharacter(EcsEntity entity, const EcsPhysicsCharacterComponent& component);
	EcsRagdollComponent& AddRagdoll(EcsEntity entity, const EcsRagdollComponent& component);
	EcsThirdPersonCameraRigComponent& AddThirdPersonCameraRig(EcsEntity entity, const EcsThirdPersonCameraRigComponent& component);
	EcsPlayerTagComponent& AddPlayerTag(EcsEntity entity, const EcsPlayerTagComponent& component);
	EcsTagComponent& AddTags(EcsEntity entity, const EcsTagComponent& component);
	EcsLayerComponent& AddLayer(EcsEntity entity, const EcsLayerComponent& component);
	EcsRigidBodyComponent& AddRigidBody(EcsEntity entity, const EcsRigidBodyComponent& component);
	EcsColliderComponent& AddCollider(EcsEntity entity, const EcsColliderComponent& component);
	EcsRepresentationComponent& AddRepresentation(EcsEntity entity, const EcsRepresentationComponent& component);
	EcsCullingComponent& AddCulling(EcsEntity entity, const EcsCullingComponent& component);
	EcsClosureDemoComponent& AddClosureDemo(EcsEntity entity, const EcsClosureDemoComponent& component);
	EcsLifetimeComponent& AddLifetime(EcsEntity entity, const EcsLifetimeComponent& component);
	EcsPingPongMotionComponent& AddPingPongMotion(EcsEntity entity, const EcsPingPongMotionComponent& component);
	EcsStressAgentComponent& AddStressAgent(EcsEntity entity, const EcsStressAgentComponent& component);

	EcsNameComponent* GetName(EcsEntity entity);
	EcsTransformComponent* GetTransform(EcsEntity entity);
	EcsLocalToWorldComponent* GetLocalToWorld(EcsEntity entity);
	EcsVisibilityComponent* GetVisibility(EcsEntity entity);
	EcsBoundsComponent* GetBounds(EcsEntity entity);
	EcsPointLightComponent* GetPointLight(EcsEntity entity);
	EcsStaticMeshRenderableComponent* GetStaticMeshRenderable(EcsEntity entity);
	EcsPrimitiveRenderableComponent* GetPrimitiveRenderable(EcsEntity entity);
	EcsGltfRenderableComponent* GetGltfRenderable(EcsEntity entity);
	EcsAnimationPlayerComponent* GetAnimationPlayer(EcsEntity entity);
	EcsAnimationStateComponent* GetAnimationState(EcsEntity entity);
	EcsAnimationClipSetComponent* GetAnimationClipSet(EcsEntity entity);
	EcsVoxelRigAnimPartComponent* GetVoxelRigAnimPart(EcsEntity entity);
	EcsBattlefieldVoxelVisualComponent* GetBattlefieldVoxelVisual(EcsEntity entity);
	EcsAmbientNpcComponent* GetAmbientNpc(EcsEntity entity);
	EcsBattlefieldTacticComponent* GetBattlefieldTactic(EcsEntity entity);
	EcsIkRigComponent* GetIkRig(EcsEntity entity);
	EcsCharacterIkComponent* GetCharacterIk(EcsEntity entity);
	EcsAssetReferenceComponent* GetAssetReference(EcsEntity entity);
	EcsCameraComponent* GetCamera(EcsEntity entity);
	EcsDebugCameraControllerComponent* GetDebugCameraController(EcsEntity entity);
	EcsPlayerControllerComponent* GetPlayerController(EcsEntity entity);
	EcsCharacterIntentComponent* GetCharacterIntent(EcsEntity entity);
	EcsCharacterMotorComponent* GetCharacterMotor(EcsEntity entity);
	EcsGroundingComponent* GetGrounding(EcsEntity entity);
	EcsInteractableComponent* GetInteractable(EcsEntity entity);
	EcsDoorComponent* GetDoor(EcsEntity entity);
	EcsPortalComponent* GetPortal(EcsEntity entity);
	EcsTriggerVolumeComponent* GetTriggerVolume(EcsEntity entity);
	EcsInteractionQueryComponent* GetInteractionQuery(EcsEntity entity);
	EcsFocusedInteractableComponent* GetFocusedInteractable(EcsEntity entity);
	EcsAbilityComponent* GetAbility(EcsEntity entity);
	EcsCombatStatsComponent* GetCombatStats(EcsEntity entity);
	EcsDamageableWorldComponent* GetDamageableWorld(EcsEntity entity);
	EcsCombatActionStateComponent* GetCombatActionState(EcsEntity entity);
	EcsHurtboxComponent* GetHurtbox(EcsEntity entity);
	EcsHitboxComponent* GetHitbox(EcsEntity entity);
	EcsProjectileComponent* GetProjectile(EcsEntity entity);
	EcsCombatLockOnComponent* GetCombatLockOn(EcsEntity entity);
	EcsSimpleEnemyAiComponent* GetSimpleEnemyAi(EcsEntity entity);
	EcsEncounterComponent* GetEncounter(EcsEntity entity);
	EcsLevelFlowComponent* GetLevelFlow(EcsEntity entity);
	EcsOpenFieldHuntComponent* GetOpenFieldHunt(EcsEntity entity);
	EcsHuntTargetRuntimeComponent* GetHuntTargetRuntime(EcsEntity entity);
	EcsRouteNodeComponent* GetRouteNode(EcsEntity entity);
	EcsRouteProgressionComponent* GetRouteProgression(EcsEntity entity);
	EcsPhysicsCharacterComponent* GetPhysicsCharacter(EcsEntity entity);
	EcsRagdollComponent* GetRagdoll(EcsEntity entity);
	EcsThirdPersonCameraRigComponent* GetThirdPersonCameraRig(EcsEntity entity);
	EcsPlayerTagComponent* GetPlayerTag(EcsEntity entity);
	EcsTagComponent* GetTags(EcsEntity entity);
	EcsLayerComponent* GetLayer(EcsEntity entity);
	EcsRigidBodyComponent* GetRigidBody(EcsEntity entity);
	EcsColliderComponent* GetCollider(EcsEntity entity);
	EcsRepresentationComponent* GetRepresentation(EcsEntity entity);
	EcsCullingComponent* GetCulling(EcsEntity entity);
	EcsClosureDemoComponent* GetClosureDemo(EcsEntity entity);
	EcsLifetimeComponent* GetLifetime(EcsEntity entity);
	EcsPingPongMotionComponent* GetPingPongMotion(EcsEntity entity);
	EcsStressAgentComponent* GetStressAgent(EcsEntity entity);
	const EcsNameComponent* GetName(EcsEntity entity) const;
	const EcsTransformComponent* GetTransform(EcsEntity entity) const;
	const EcsLocalToWorldComponent* GetLocalToWorld(EcsEntity entity) const;
	const EcsVisibilityComponent* GetVisibility(EcsEntity entity) const;
	const EcsBoundsComponent* GetBounds(EcsEntity entity) const;
	const EcsPointLightComponent* GetPointLight(EcsEntity entity) const;
	const EcsStaticMeshRenderableComponent* GetStaticMeshRenderable(EcsEntity entity) const;
	const EcsPrimitiveRenderableComponent* GetPrimitiveRenderable(EcsEntity entity) const;
	const EcsGltfRenderableComponent* GetGltfRenderable(EcsEntity entity) const;
	const EcsAnimationPlayerComponent* GetAnimationPlayer(EcsEntity entity) const;
	const EcsAnimationStateComponent* GetAnimationState(EcsEntity entity) const;
	const EcsAnimationClipSetComponent* GetAnimationClipSet(EcsEntity entity) const;
	const EcsVoxelRigAnimPartComponent* GetVoxelRigAnimPart(EcsEntity entity) const;
	const EcsBattlefieldVoxelVisualComponent* GetBattlefieldVoxelVisual(EcsEntity entity) const;
	const EcsAmbientNpcComponent* GetAmbientNpc(EcsEntity entity) const;
	const EcsBattlefieldTacticComponent* GetBattlefieldTactic(EcsEntity entity) const;
	const EcsIkRigComponent* GetIkRig(EcsEntity entity) const;
	const EcsCharacterIkComponent* GetCharacterIk(EcsEntity entity) const;
	const EcsAssetReferenceComponent* GetAssetReference(EcsEntity entity) const;
	const EcsCameraComponent* GetCamera(EcsEntity entity) const;
	const EcsDebugCameraControllerComponent* GetDebugCameraController(EcsEntity entity) const;
	const EcsPlayerControllerComponent* GetPlayerController(EcsEntity entity) const;
	const EcsCharacterIntentComponent* GetCharacterIntent(EcsEntity entity) const;
	const EcsCharacterMotorComponent* GetCharacterMotor(EcsEntity entity) const;
	const EcsGroundingComponent* GetGrounding(EcsEntity entity) const;
	const EcsInteractableComponent* GetInteractable(EcsEntity entity) const;
	const EcsDoorComponent* GetDoor(EcsEntity entity) const;
	const EcsPortalComponent* GetPortal(EcsEntity entity) const;
	const EcsTriggerVolumeComponent* GetTriggerVolume(EcsEntity entity) const;
	const EcsInteractionQueryComponent* GetInteractionQuery(EcsEntity entity) const;
	const EcsFocusedInteractableComponent* GetFocusedInteractable(EcsEntity entity) const;
	const EcsAbilityComponent* GetAbility(EcsEntity entity) const;
	const EcsCombatStatsComponent* GetCombatStats(EcsEntity entity) const;
	bool IsCharacterShieldRaised(EcsEntity entity) const;
	bool PlayerShieldGuardAuthorized(EcsEntity entity) const;
	const EcsDamageableWorldComponent* GetDamageableWorld(EcsEntity entity) const;
	const EcsCombatActionStateComponent* GetCombatActionState(EcsEntity entity) const;
	const EcsHurtboxComponent* GetHurtbox(EcsEntity entity) const;
	// Read the same world-space body box used by projectile contact (before radius expansion).
	bool ReadProjectileBodyBounds(EcsEntity entity, DirectX::XMFLOAT3& center, DirectX::XMFLOAT3& half) const;
	const EcsHitboxComponent* GetHitbox(EcsEntity entity) const;
	const EcsProjectileComponent* GetProjectile(EcsEntity entity) const;
	const EcsCombatLockOnComponent* GetCombatLockOn(EcsEntity entity) const;
	const EcsSimpleEnemyAiComponent* GetSimpleEnemyAi(EcsEntity entity) const;
	const EcsEncounterComponent* GetEncounter(EcsEntity entity) const;
	const EcsLevelFlowComponent* GetLevelFlow(EcsEntity entity) const;
	const EcsOpenFieldHuntComponent* GetOpenFieldHunt(EcsEntity entity) const;
	const EcsHuntTargetRuntimeComponent* GetHuntTargetRuntime(EcsEntity entity) const;
	const EcsRouteNodeComponent* GetRouteNode(EcsEntity entity) const;
	const EcsRouteProgressionComponent* GetRouteProgression(EcsEntity entity) const;
	const EcsPhysicsCharacterComponent* GetPhysicsCharacter(EcsEntity entity) const;
	const EcsRagdollComponent* GetRagdoll(EcsEntity entity) const;
	const EcsThirdPersonCameraRigComponent* GetThirdPersonCameraRig(EcsEntity entity) const;
	const EcsPlayerTagComponent* GetPlayerTag(EcsEntity entity) const;
	const EcsTagComponent* GetTags(EcsEntity entity) const;
	const EcsLayerComponent* GetLayer(EcsEntity entity) const;
	const EcsRigidBodyComponent* GetRigidBody(EcsEntity entity) const;
	const EcsColliderComponent* GetCollider(EcsEntity entity) const;
	const EcsRepresentationComponent* GetRepresentation(EcsEntity entity) const;
	const EcsCullingComponent* GetCulling(EcsEntity entity) const;
	const EcsClosureDemoComponent* GetClosureDemo(EcsEntity entity) const;
	const EcsLifetimeComponent* GetLifetime(EcsEntity entity) const;
	const EcsPingPongMotionComponent* GetPingPongMotion(EcsEntity entity) const;
	const EcsStressAgentComponent* GetStressAgent(EcsEntity entity) const;
	const EcsParentComponent* GetParent(EcsEntity entity) const;
	const EcsChildrenComponent* GetChildren(EcsEntity entity) const;

	bool SetParent(EcsEntity child, EcsEntity parent);
	void ClearParent(EcsEntity child);
	void MarkTransformDirty(EcsEntity entity);
	EcsSpawnResult SpawnPrefab(const EcsPrefabDesc& prefab);
	EcsEntity SpawnStressRenderable(const EcsStressSpawnDesc& desc);
	std::vector<EcsEntity> QueryEntitiesWithTags(uint64_t requiredMask) const;
	std::vector<EcsEntity> QueryEntitiesInLayer(uint32_t layer) const;
	std::vector<EcsEntity> QueryRenderableEntities() const;
	std::vector<EcsEntity> QueryBattlefieldVoxelVisualEntities() const;
	void GatherBattlefieldVoxelVisualEntities(std::vector<EcsEntity>& result) const;
	std::vector<EcsEntity> QueryInteractableEntities() const;
	std::vector<EcsEntity> QueryCombatStatEntities() const;
	std::vector<EcsEntity> QueryPortalEntities() const;
	std::vector<EcsEntity> QueryPointLightEntities() const;
	std::vector<EcsEntity> QueryLevelFlowEntities() const;
	void BeginPhysicsEventFrame();
	void QueuePhysicsEvent(const EcsPhysicsEvent& event);
	void ImportPhysicsBackendEvents(const PhysicsContactEvent* events, size_t count, bool enableLog);
	std::vector<EcsPhysicsEvent> DrainPhysicsEvents();
	size_t GetPendingPhysicsEventCount() const { return mPhysicsEvents.size(); }
	std::vector<EcsPhysicsEvent> GetRecentPhysicsEvents(size_t maxCount) const;
	std::vector<EcsSceneQueryDebugRecord> GetRecentSceneQueryDebugRecords(size_t maxCount) const;
	void BeginGameplayEventFrame();
	void QueueGameplayEvent(const EcsGameplayEvent& event);
	EcsGameplayEventScope& GameplayEventScope() { return mGameplayEventScope; }
	std::vector<EcsGameplayEvent> DrainGameplayEvents();
	size_t GetPendingGameplayEventCount() const { return mGameplayEvents.size(); }
	std::vector<EcsGameplayEvent> GetRecentGameplayEvents(size_t maxCount = 16) const;
	std::vector<EcsGameplayEvent> GetGameplayEventsAfter(uint64_t sequence, size_t maxCount = 4096) const;
	void SetSimulationFilter(const EcsSimulationFilter& filter);
	void UpdateClosureDemo(float deltaTime);
	void UpdatePingPongMotions(float deltaTime, bool includeStressAgents);
	void UpdateStressAgents(float deltaTime, std::vector<EcsEntity>& expiredEntities);
	void UpdateRepresentationVisibility(const DirectX::XMFLOAT4& cameraPosition);
	void UpdateWorldTransforms();
	void UpdateRenderInterpolation(float alpha, bool enabled);
	void UpdateAnimationStates(float deltaTime);
	void UpdateAnimationPlayers(float deltaTime);
	void UpdateVoxelRigAnimations(float deltaTime);
	void UpdateCharacterIk(float deltaTime, const Camera* camera, PhysicsWorld* physicsWorld, bool enableLog);
	void UpdateCameraControllers(float deltaTime, const EcsInputSnapshot* input, Camera* camera);
	void ApplyPhysicsBodyStates(PhysicsWorld& physicsWorld);
	void SyncPhysicsStaticColliders(PhysicsWorld& physicsWorld) const;
	void UpdateCharacterControllers(float deltaTime, const EcsInputSnapshot* input, const Camera* camera, PhysicsWorld* physicsWorld, const EcsRootMotionSampleContext* rootMotion);
	void UpdateThirdPersonCameras(float deltaTime, const EcsInputSnapshot* input, Camera* camera, PhysicsWorld* physicsWorld, bool enableLog);
	void UpdateGameplayTriggers(float deltaTime, PhysicsWorld* physicsWorld, bool enableLog);
	void UpdateInteractionQueries(float deltaTime, const EcsInputSnapshot* input, const Camera* camera, PhysicsWorld* physicsWorld, bool enableLog);
	void ActivateInteractions(float deltaTime, const EcsInputSnapshot* input, EcsCommandBuffer& commandBuffer, bool enableLog);
	bool ActivatePortal(EcsEntity actor, EcsEntity portalEntity, bool enableLog);
	// Optional host-owned portal dispatch. A handled request is only queued;
	// the host finishes it outside component-pool iteration.
	using DeferredPortalHandler = bool (*)(const EcsGameplayEvent&, EcsEntity, EcsEntity);
	void SetDeferredPortalHandler(DeferredPortalHandler handler) { mDeferredPortalHandler = handler; }
	void UpdateAbilityCooldowns(float deltaTime);
	void UpdateCombatLockOn(float deltaTime, const EcsInputSnapshot* input, bool enableLog);
	void UpdatePlayerCombatActions(float deltaTime, const EcsInputSnapshot* input, const Camera* camera, bool enableLog,
		PhysicsWorld* physicsWorld = nullptr);
	void UpdateAmbientNpcs(float deltaTime);
	void UpdatePassiveCharacterGrounding(float deltaTime, PhysicsWorld* physicsWorld);
	void UpdateSimpleEnemyCombat(float deltaTime, PhysicsWorld* physicsWorld, bool enableLog);
	// Opening a round requires its exact hostile roster. An empty session clears it.
	bool BindTntPractice(uint64_t sessionId, EcsEntity player, EcsEntity nia, EcsEntity tnt,
		const std::vector<EcsEntity>& enemies = {});
	EcsTntPracticeState ReadTntPractice() const;
	using NiaFollowupInputAvailable = bool (*)();
	void BindNiaFollowup(uint64_t round, EcsEntity player, EcsEntity nia, NiaFollowupInputAvailable inputAvailable = nullptr);
	void RequestNiaFollowup() {
		if (NiaFollowupBound() && mNiaFollowup.window.phase == isekai::companion::FollowupPhase::Offered)
			mNiaFollowup.requested = true;
	}
	bool HasNiaFollowupHit(uint64_t round) const { return NiaFollowupBound() && mNiaFollowup.round == round && mNiaFollowup.hitThisRound; }
	bool HasNiaComboHit(uint64_t round) const { return NiaFollowupBound() && mNiaFollowup.round == round && mNiaFollowup.comboHitThisRound; }
	isekai::companion::FollowupWindow ReadNiaFollowup(bool& canCall, float& drawProgress) const;
	isekai::companion::BalancePressure ReadNiaFollowupPressure(EcsEntity& target) const;
	std::optional<EcsNiaFollowupPresentation> ReadNiaFollowupPresentation() const;
	using NiaSwordShieldStageResolver = EcsNiaSwordShieldStageLook (*)(const EcsNiaSwordShieldCinematicTake&);
	void SetNiaSwordShieldCinematicResolver(NiaSwordShieldStageResolver resolve) { mNiaSwordShieldStageResolver = resolve; }
	std::optional<EcsNiaSwordShieldCinematicTake> BeginNiaSwordShieldCinematic();
	bool IsNiaSwordShieldCinematicTakeCurrent(const EcsNiaSwordShieldCinematicTake& take) const;
	void EndNiaSwordShieldCinematic();
	void RequestNiaSwordPerformanceViewExit(uint64_t round, uint32_t opening);
	void BeginCharacterBodyStep();
	void ResolveCharacterBodyStep(PhysicsWorld& physicsWorld);
	void UpdateCombatHitboxes(float deltaTime, PhysicsWorld* physicsWorld, bool enableLog);
	void SetCombatWeaponPoseSampler(const EcsCombatWeaponPoseSampler& sampler) { mCombatWeaponPoseSampler = sampler; }
	void SetCombatProjectileLaunchPoseSampler(const EcsCombatProjectileLaunchPoseSampler& sampler) { mCombatProjectileLaunchPoseSampler = sampler; }
	using CombatShieldPlateSampler = std::function<bool(EcsEntity, DirectX::XMFLOAT4X4&, float&, CharacterShieldDefense::PlateShape&)>;
	void SetCombatShieldPlateSampler(const CombatShieldPlateSampler& sampler) { mCombatShieldPlateSampler = sampler; }
	void SetCombatAttackReachQuery(const EcsCombatAttackReachQuery& query) { mCombatAttackReachQuery = query; }
	void UpdateCombatProjectiles(float deltaTime, PhysicsWorld* physicsWorld, bool enableLog,
		EcsEntity projectilePhaseNativePlayer = {});
	// No visibility, simulation-filter or presentation-budget truncation.
	std::vector<EcsEntity> QueryProjectileEntities() const;
	uint64_t GetCombatTransientSerial() const { return mCombatTransientSerial; }
	EcsCombatTransientCleanupResult CancelCombatTransientsOwnedBy(
		const std::vector<EcsEntity>& owners, uint64_t afterSerial = 0);
	// Historical records are immutable; live consumers must reject cancelled
	// provenance rather than recreating effects from that history.
	bool IsCombatPresentationEventCancelled(const EcsCombatPresentationEvent& event) const;
	void UpdateGameplayEncounters(float deltaTime, bool enableLog);
	void UpdateLevelFlow(float deltaTime, bool enableLog);
	void UpdateOpenFieldHunt(float deltaTime, bool enableLog);
	void UpdateRouteProgression(float deltaTime, bool enableLog);
	void UpdateCombatFeedback(float deltaTime, const EcsCombatFeedbackSettings* settings = nullptr);
	void UpdateRagdolls(float deltaTime, PhysicsWorld* physicsWorld, bool enableLog);
	void TriggerCombatCameraShake(float amplitude, float duration);
	void ApplyCombatCameraFeedback(
		float deltaTime,
		Camera* camera,
		const EcsCombatFeedbackSettings* settings = nullptr,
		bool applyCameraTransform = true);
	EcsCombatFeedbackStats GetCombatFeedbackStats() const;
	EcsLevelFlowDebugState GetLevelFlowDebugState() const;
	EcsOpenFieldHuntDebugState GetOpenFieldHuntDebugState() const;
	EcsRouteProgressionDebugState GetRouteProgressionDebugState() const;
	std::vector<EcsGimmickDebugInfo> BuildGimmickDebugInfo() const;
	std::vector<EcsCombatPresentationEvent> GetActiveCombatPresentationEvents(size_t maxCount = 16) const;
	// An invalid actor selects any source; a valid target is always required.
	bool HasActiveCombatPresentation(EcsCombatPresentationEventKind kind, EcsEntity actor, EcsEntity target) const;
	std::vector<EcsCombatPresentationEvent> GetRecentCombatPresentationEvents(size_t maxCount = 16) const;
	std::vector<EcsCombatPresentationEvent> GetCombatPresentationEventsAfter(uint64_t sequence, size_t maxCount = 4096) const;
	void ResetCombatTrainingState(bool reviveEnemies);
	bool RestoreCombatStats(EcsEntity entity, float invulnerableSeconds = 0.25f);
	bool ReviveBattlefieldCombatant(EcsEntity entity, float healthFraction, float invulnerableSeconds);
	// Damage settlement only: callers own action initiation and active-frame timing.
	bool ApplyCombatDamage(EcsEntity actor, EcsEntity target, EcsCombatActionId action, float damage, float hitStun, float knockback, const char* label,
		const EcsCombatDamageSourceContext* sourceContext = nullptr);
	void KillPlayerForDebug();
	void RespawnPlayerForDebug();
	bool RunDodgeIFrameDamageProbe(EcsEntity target, float damage, bool forceInvulnerable, const char* label, EcsDodgeIFrameDamageProbeResult* result = nullptr);
	EcsCombatActionDebugDefinition GetCombatActionDebugDefinition(EcsCombatActionId action) const;
	EcsPlayerCombatArtLoadoutSnapshot GetPlayerCombatArtLoadoutSnapshot(EcsEntity player) const;
	bool SetPlayerCombatArtSlot(EcsEntity player, size_t slotIndex, EcsPlayerCombatArtId art);
	bool ReloadCombatData(bool enableLog = true);
	void SubmitRenderScene(RenderScene& renderScene, const EcsRenderSubmitFilter* filter = nullptr) const;
	void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const;
	std::string SerializePrefabDebugText(const EcsPrefabDesc& prefab) const;
	EcsWorldStats GetStats() const;
	std::vector<EcsProjectileVisualSnapshot> BuildProjectileVisualSnapshot(size_t maxCount = 2048) const;
	const EcsConductorScreenVisual* LiveConductorScreen() const;
	void ClearConductorScreen(EcsEntity owner);
	std::vector<EcsEmbeddedArrowVisualSnapshot> BuildEmbeddedArrowVisualSnapshot(size_t maxCount = 5000) const;
	std::vector<EcsBattlefieldSquadRuntime> BuildBattlefieldSquadRuntimeSnapshot(size_t maxCount = 20) const;
	std::string BuildInspectorDebugText() const;

	size_t GetAliveEntityCount() const;
	size_t GetStaticMeshRenderableCount() const { return mStaticMeshRenderables.Size(); }
	size_t GetPrimitiveRenderableCount() const { return mPrimitiveRenderables.Size(); }
	size_t GetGltfRenderableCount() const { return mGltfRenderables.Size(); }
	size_t GetPointLightCount() const { return mPointLights.Size(); }
	size_t GetStressAgentCount() const { return mStressAgents.Size(); }
	size_t GetBattlefieldTacticCount() const { return mBattlefieldTactics.Size(); }
	size_t GetVoxelRigAnimPartCount() const { return mVoxelRigAnimParts.Size(); }

private:
	struct CombatPresentationCancellationScope {
		EcsEntity owner = {};
		uint64_t afterSerial = 0;
		uint64_t throughSerial = 0;
	};
	std::vector<CombatPresentationCancellationScope> mCombatPresentationCancellationScopes;
	struct EmbeddedArrowRecord {
		EcsEntity attachedEntity = {};
		EcsEntity sourceOwner = {};
		uint64_t creationSerial = 0;
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f };
		EcsCombatFaction faction = EcsCombatFaction::Neutral;
		float visualScale = 1.0f;
		bool adventurerArrow = false;
		bool attached = false;
	};

	struct EntitySlot {
		uint32_t generation = 1;
		bool alive = false;
	};

	EcsEntity FindFirstPlayerEntity() const;
	bool TryDisplaceShieldShoveTarget(PhysicsWorld* physics, EcsEntity attacker, EcsEntity target,
		const DirectX::XMFLOAT3& facing, PhysicsSweepHit* blockingSweep);
	std::optional<GroundContactDisplacement> PlanGroundContactImpl(PhysicsWorld& physics,EcsEntity actor,
		DirectX::XMFLOAT3 horizontalDelta,uint64_t driveOwner,bool sampleWalkingAiSupport,PhysicsSweepHit* blockingSweep=nullptr) const;
	bool CommitGroundContactImpl(const GroundContactDisplacement* moves,size_t count,bool sampleWalkingAiSupport);
	CharacterShieldDefense::Impact ResolveCharacterShieldImpact(EcsEntity actor, EcsEntity target,
		EcsCombatActionId action, uint32_t actionSerial, uint64_t creationSerial, float damage,
		const DirectX::XMFLOAT3& towardSource, const DirectX::XMFLOAT3& contact,
		bool arrowContact);
	bool HasCombatWorldAccess(PhysicsWorld* physicsWorld, EcsEntity source,
		EcsEntity target, EcsCombatActionId action, const char* stage,
		const DirectX::XMFLOAT3* worldOrigin = nullptr,
		const DirectX::XMFLOAT3* worldEndpoint = nullptr, bool* blockedByWorld = nullptr) const;
	bool NiaFollowupLaneAvailable(PhysicsWorld* physicsWorld, const char* stage, bool* blockedByWorld = nullptr) const;
	bool IsTntCaster(EcsEntity actor) const;
	bool TntPracticeLive() const;
	bool TntEnemyInMark(PhysicsWorld* physicsWorld, EcsEntity enemy) const;
	bool ReleaseTntMark(PhysicsWorld* physicsWorld, EcsEntity target, uint32_t actionSerial, float damage);
	void RecordTntContact(PhysicsWorld* physicsWorld, const EcsGameplayEvent& damage);
	void TickTntPractice(float dt, PhysicsWorld* physicsWorld);
	bool NiaFollowupBound() const;
	bool NiaPairPlayerBeatDue() const;
	bool NiaOpeningStillUsable() const;
	bool NiaPerformanceOwnsPlayer(EcsEntity entity) const;
	const char* NiaPerformanceEntryBlocker(PhysicsWorld* physicsWorld) const;
	bool NiaPerformanceHasNearbyThreat() const;
	EcsCombatActionId ResolveNiaPairPlayerAction() const;
	bool NiaPairPlayerLaneAvailable(PhysicsWorld* physicsWorld, EcsCombatActionId action, const char* stage,
		bool* blockedByWorld = nullptr) const;
	void RecordNiaOpening(PhysicsWorld* physicsWorld, EcsEntity actor, EcsEntity target, uint32_t serial,
		bool confirmedStagger, bool qualifiesSmall, bool shieldBreak, float hpBefore, float hpAfter);
	void RecordNiaPairPlayerContact(EcsEntity actor, EcsEntity target, EcsCombatActionId action, uint32_t serial,
		uint64_t projectile, float hpBefore, float hpAfter, const DirectX::XMFLOAT3& contact,
		const DirectX::XMFLOAT3& normal);
	void ConfirmNiaPairImpact(float hpBefore, float hpAfter, const DirectX::XMFLOAT3& contact);
	void CancelNiaPairActions();
	void TickNiaFollowup(float dt, PhysicsWorld* physicsWorld);
	EcsNiaSwordShieldStageLook ClassifyNiaSwordShieldStageLook(EcsEntity target) const;
	bool MatchesNiaSwordShieldCinematicBinding(const EcsNiaSwordShieldCinematicTake& take) const;
	void LogNiaFollowup(const char* stage, float hpBefore = -1.0f, float hpAfter = -1.0f,
		const char* stopSource = nullptr) const;
	bool CanDamageWorldTarget(EcsEntity target, EcsCombatFaction sourceFaction, uint64_t siegeRound = 0) const;
	bool ApplyWorldTargetDamage(EcsEntity source, EcsEntity target, EcsCombatFaction sourceFaction,
		EcsCombatActionId action, uint32_t actionSerial, float damage,
		const DirectX::XMFLOAT3& contactPoint, const DirectX::XMFLOAT3& contactNormal, const char* label,
		uint64_t creationSerial = 0);
	void CommitConfirmedWorldTargetDamage(EcsEntity source, EcsEntity target, EcsDamageableWorldComponent& damageable,
		EcsCombatFaction sourceFaction, EcsCombatActionId action, uint32_t actionSerial, float damage,
		const DirectX::XMFLOAT3& contactPoint, const DirectX::XMFLOAT3& contactNormal, const char* label,
		uint64_t creationSerial);
	void ResetPlayerRuntimeState(EcsEntity player, const DirectX::XMFLOAT3& position, float yawRadians, float invulnerableSeconds);

	DirectX::XMFLOAT4X4 BuildWorldMatrix(const EcsTransformComponent* transform) const;
	DirectX::XMFLOAT4X4 BuildInterpolatedWorldMatrix(const EcsTransformComponent* transform, float alpha) const;
	EcsLocalToWorldComponent& EnsureLocalToWorld(EcsEntity entity);
	EcsEntity SpawnPrefabNodeRecursive(const EcsPrefabNodeDesc& node, EcsEntity parent, EcsSpawnResult& result);
	void UpdateWorldTransformRecursive(uint32_t entityId, const DirectX::XMFLOAT4X4& parentWorld, uint32_t depth);
	void UpdateRenderInterpolationRecursive(uint32_t entityId, const DirectX::XMFLOAT4X4& parentRenderWorld, float alpha, bool enabled, uint32_t depth);
	bool WouldCreateParentCycle(EcsEntity child, EcsEntity parent) const;
	void RemoveChildReference(uint32_t parentId, EcsEntity child);
	EntitySlot* GetSlot(EcsEntity entity);
	const EntitySlot* GetSlot(EcsEntity entity) const;
	void RemoveAllComponents(uint32_t entityId);
	bool IsEntitySimulationActive(uint32_t entityId) const;
	uint32_t ResolveDeployedRoot(uint32_t entityId, uint64_t* ownerRevision = nullptr) const;
	PhysicsCharacterLifetime CharacterControllerLifetime(EcsEntity entity) const;
	bool TraversalMotorReserved(EcsEntity actor) const;
	bool TraversalMotorOwnsStep(EcsEntity actor) const;
	bool StepTraversalMotor(EcsEntity actor, float deltaTime, PhysicsWorld* physicsWorld);
	void RecordSceneQueryDebug(const EcsSceneQueryDebugRecord& record);
	void QueueCombatPresentationEvent(const EcsCombatPresentationEvent& event);
	bool DataChangeCaptureEnabled() const;
	void RegisterDataChangeCoverage();
	AiDataChangeContext BuildDataChangeContext(EcsEntity entity, const char* domain,
		const char* stage, const AiDataChangeContext* context = nullptr) const;
	void RecordTransformDataChange(EcsEntity entity, const EcsTransformComponent* before,
		const EcsTransformComponent& after, const char* stage, const AiDataChangeContext* context = nullptr);
	void RecordPointLightDataChange(EcsEntity entity, const float* before,
		const EcsPointLightComponent& after, const char* stage, const AiDataChangeContext* context = nullptr);
	void RecordMaterialDataChange(EcsEntity entity, const EcsMaterialParameters* before,
		const EcsMaterialParameters& after, const char* domain, const char* stage,
		const AiDataChangeContext* context = nullptr);
	void RecordEntityAliveDataChange(EcsEntity entity, bool before, bool after, const char* stage);
	// Copies keep normal component behavior but receive a fresh observation identity.
	// Clear advances the epoch, separating reused entity id/generation pairs.
	struct DataChangeWorldIdentity {
		DataChangeWorldIdentity();
		DataChangeWorldIdentity(const DataChangeWorldIdentity&);
		DataChangeWorldIdentity& operator=(const DataChangeWorldIdentity&);
		uint64_t value = 0;
	};
	DataChangeWorldIdentity mDataChangeWorldIdentity;
	uint64_t mDataChangeWorldEpoch = 1;
	EcsTraversalMotorCallbacks mTraversalMotor{};
	void* mScopedWorldProjectileContext = nullptr;
	EcsScopedWorldProjectileResolver mScopedWorldProjectileResolver = nullptr;
	EcsScopedProjectileGeometry mScopedProjectileGeometry = nullptr;
	struct TraversalActorRuntime {
		EcsEntity actor{};
		PhysicsCharacterLifetime lifetime{};
		PhysicsCharacterHandle handle{};
		DirectX::XMFLOAT3 velocity{};
		uint64_t lastStep = 0;
		bool pendingGround = false;
	};
	uint64_t mTraversalPhysicsStep = 0;
	std::vector<TraversalActorRuntime> mTraversalActors;
	AiDataChangeJournal* mDataChangeJournal = nullptr;
	uint64_t mDataChangeSessionId = 0;
	AiDataChangeContext mDataChangeContext;
	bool mDataChangeContextValid = true;
	void UpdateBattlefieldSquadRuntime(float deltaTime);
	void PushEmbeddedArrow(
		const DirectX::XMFLOAT3& impactPosition,
		const DirectX::XMFLOAT3& direction,
		EcsCombatFaction faction,
		EcsEntity attachedEntity = {},
		const DirectX::XMFLOAT3& impactNormal = { 0.0f, 0.0f, 0.0f },
		float visualScale = 1.0f, EcsEntity sourceOwner = {}, uint64_t creationSerial = 0,
		bool adventurerArrow = false);

	std::vector<EntitySlot> mSlots;
	std::vector<uint32_t> mFreeIds;
	EcsComponentPool<EcsNameComponent> mNames;
	EcsComponentPool<EcsTransformComponent> mTransforms;
	EcsComponentPool<EcsLocalToWorldComponent> mLocalToWorlds;
	EcsComponentPool<EcsParentComponent> mParents;
	EcsComponentPool<EcsChildrenComponent> mChildren;
	EcsComponentPool<EcsVisibilityComponent> mVisibilities;
	EcsComponentPool<EcsBoundsComponent> mBounds;
	EcsComponentPool<EcsPointLightComponent> mPointLights;
	EcsComponentPool<EcsStaticMeshRenderableComponent> mStaticMeshRenderables;
	EcsComponentPool<EcsPrimitiveRenderableComponent> mPrimitiveRenderables;
	EcsComponentPool<EcsGltfRenderableComponent> mGltfRenderables;
	EcsComponentPool<EcsAnimationPlayerComponent> mAnimationPlayers;
	EcsComponentPool<EcsAnimationStateComponent> mAnimationStates;
	EcsComponentPool<EcsAnimationClipSetComponent> mAnimationClipSets;
	EcsComponentPool<EcsVoxelRigAnimPartComponent> mVoxelRigAnimParts;
	EcsComponentPool<EcsBattlefieldVoxelVisualComponent> mBattlefieldVoxelVisuals;
	EcsComponentPool<EcsAmbientNpcComponent> mAmbientNpcs;
	EcsComponentPool<EcsBattlefieldTacticComponent> mBattlefieldTactics;
	std::vector<EcsBattlefieldSquadRuntime> mBattlefieldSquadRuntime;
	std::vector<EcsBattlefieldSquadRuntime> mPreviousBattlefieldSquadRuntime;
	struct BattlefieldSquadThreatSource {
		DirectX::XMFLOAT3 position;
		uint8_t faction;
	};
	std::vector<BattlefieldSquadThreatSource> mBattlefieldSquadThreatSources;
	BattlefieldTargetSelection::StableBlocks mBattlefieldTargetBlocks;
	std::uint64_t mBattlefieldTargetAuditQueries = 0;
	std::uint64_t mBattlefieldTargetAuditMismatches = 0;
	std::uint64_t mBattlefieldTargetAuditSkippedCandidates = 0;
	std::uint64_t mBattlefieldTargetAuditTotalCandidates = 0;
	EcsComponentPool<EcsIkRigComponent> mIkRigs;
	EcsComponentPool<EcsCharacterIkComponent> mCharacterIk;
	EcsComponentPool<EcsAssetReferenceComponent> mAssetReferences;
	EcsComponentPool<EcsCameraComponent> mCameras;
	EcsComponentPool<EcsDebugCameraControllerComponent> mDebugCameraControllers;
	EcsComponentPool<EcsPlayerControllerComponent> mPlayerControllers;
	EcsComponentPool<EcsCharacterIntentComponent> mCharacterIntents;
	EcsComponentPool<EcsCharacterMotorComponent> mCharacterMotors;
	EcsComponentPool<EcsGroundingComponent> mGrounding;
	EcsComponentPool<EcsInteractableComponent> mInteractables;
	EcsComponentPool<EcsDoorComponent> mDoors;
	EcsComponentPool<EcsPortalComponent> mPortals;
	DeferredPortalHandler mDeferredPortalHandler = nullptr;
	EcsComponentPool<EcsTriggerVolumeComponent> mTriggerVolumes;
	EcsComponentPool<EcsInteractionQueryComponent> mInteractionQueries;
	EcsComponentPool<EcsFocusedInteractableComponent> mFocusedInteractables;
	EcsComponentPool<EcsAbilityComponent> mAbilities;
	EcsComponentPool<EcsCombatStatsComponent> mCombatStats;
	struct BodyStepEntry {
		CharacterBodyContact::Body body;
		EcsEntity entity;
		float minX,maxX;
		CharacterBodyContact::ContactSupportMemo contactFloor{};
		GroundMotion::UprightCapsule worldClearance{};
		bool protectWalkingEnvelope=false;
	};
	std::vector<BodyStepEntry> mBodyStep;
	EcsComponentPool<EcsDamageableWorldComponent> mDamageableWorlds;
	struct SiegeEngineRuntime {
		EcsSiegeEngineComponent config;
		IsekaiSiege::StrokeSequence stroke;
		IsekaiSiege::EngineCycle cycle;
		uint32_t serial = 0;
		float healthAtStart = 0;
		EcsSiegeImpactStatus lastImpact = EcsSiegeImpactStatus::Unavailable;
		bool interruptedByHit = false;
		bool inFlight = false;
		bool aimValid = false;
		float flightProgress = 0;
		EcsCombatFaction shotFaction = EcsCombatFaction::Neutral;
		IsekaiSiege::ArcPoint launch{}, aim{};
		DirectX::XMFLOAT3 flightPosition{};
		unsigned ammoRemaining = 0;
		float homeYaw = 0, aimYaw = 0, aimPitch = 0;
	};
	EcsSiegeImpactResult CommitConfirmedSiegeContact(PhysicsWorld& physics, EcsEntity engine, SiegeEngineRuntime& runtime,
		EcsCombatFaction faction, uint32_t serial, const DirectX::XMFLOAT3& from, const PhysicsRaycastHit& contact);
	EcsComponentPool<SiegeEngineRuntime> mSiegeEngines;
	struct SiegeColliderStamp { EcsEntity entity; uint64_t round; };
	// A world collider key is a numeric entity ID. Keep its published generation
	// so a recycled ECS slot cannot borrow an earlier physics body.
	mutable std::vector<SiegeColliderStamp> mSiegePublishedColliders;
	mutable const PhysicsWorld* mSiegePublishedPhysics = nullptr;
	EcsComponentPool<EcsCombatActionStateComponent> mCombatActionStates;
	EcsComponentPool<EcsHurtboxComponent> mHurtboxes;
	EcsComponentPool<EcsHitboxComponent> mHitboxes;
	EcsCombatWeaponPoseSampler mCombatWeaponPoseSampler;
	CombatShieldPlateSampler mCombatShieldPlateSampler;
	EcsCombatProjectileLaunchPoseSampler mCombatProjectileLaunchPoseSampler;
	EcsCombatAttackReachQuery mCombatAttackReachQuery;
	EcsComponentPool<EcsProjectileComponent> mProjectiles;
	std::deque<EmbeddedArrowRecord> mEmbeddedArrows;
	uint64_t mCombatTransientSerial = 0;
	EcsComponentPool<EcsCombatLockOnComponent> mCombatLockOns;
	EcsComponentPool<EcsSimpleEnemyAiComponent> mSimpleEnemyAi;
	EcsComponentPool<EcsEncounterComponent> mEncounters;
	EcsComponentPool<EcsLevelFlowComponent> mLevelFlows;
	EcsComponentPool<EcsOpenFieldHuntComponent> mOpenFieldHunts;
	EcsComponentPool<EcsHuntTargetRuntimeComponent> mHuntTargetRuntimes;
	EcsComponentPool<EcsRouteNodeComponent> mRouteNodes;
	EcsComponentPool<EcsRouteProgressionComponent> mRouteProgressions;
	EcsComponentPool<EcsPhysicsCharacterComponent> mPhysicsCharacters;
	EcsComponentPool<EcsRagdollComponent> mRagdolls;
	EcsComponentPool<EcsThirdPersonCameraRigComponent> mThirdPersonCameraRigs;
	EcsComponentPool<EcsPlayerTagComponent> mPlayerTags;
	EcsComponentPool<EcsTagComponent> mTags;
	EcsComponentPool<EcsLayerComponent> mLayers;
	EcsComponentPool<EcsRigidBodyComponent> mRigidBodies;
	EcsComponentPool<EcsColliderComponent> mColliders;
	EcsComponentPool<EcsRepresentationComponent> mRepresentations;
	EcsComponentPool<EcsCullingComponent> mCulling;
	EcsComponentPool<EcsClosureDemoComponent> mClosureDemos;
	EcsComponentPool<EcsLifetimeComponent> mLifetimes;
	EcsComponentPool<EcsPingPongMotionComponent> mPingPongMotions;
	EcsComponentPool<EcsStressAgentComponent> mStressAgents;
	std::vector<EcsPhysicsEvent> mPhysicsEvents;
	std::vector<EcsPhysicsEvent> mPhysicsEventHistory;
	std::vector<EcsSceneQueryDebugRecord> mSceneQueryDebugRecords;
	uint64_t mPhysicsEventSequence = 0;
	std::vector<EcsGameplayEvent> mGameplayEvents;
	std::vector<EcsGameplayEvent> mGameplayEventHistory;
	EcsGameplayEventScope mGameplayEventScope;
	void TryPlaceConductorScreen(EcsEntity owner, const EcsTransformComponent& transform,
		const EcsCombatActionStateComponent& action, PhysicsWorld* physicsWorld);
	struct {
		EcsConductorScreenVisual visual{};
		uint64_t epoch = 0, visit = 0;
		EcsGameplayEventDomain domain = EcsGameplayEventDomain::Campaign;
		uint32_t layer = 0;
		uint64_t deploymentRevision = 0;
	} mConductorScreen;
	struct {
		EcsTntPracticeState state{};
		std::vector<EcsEntity> enemies;
		uint64_t baselineSerial = 0;
		float baseDamage = 0.f;
	} mTntPractice;
	struct {
		uint64_t round = 0;
		uint64_t visit = 0;
		EcsGameplayEventDomain domain = EcsGameplayEventDomain::Campaign;
		EcsEntity player{}, nia{}, target{};
		EcsEntity pressureTarget{};
		EcsEntity niaFlight{};
		EcsEntity playerFlight{};
		isekai::companion::BalancePressure pressure{};
		isekai::companion::FollowupWindow window{};
		isekai::companion::SwordPairPerformance swordPerformance{};
		EcsNiaSwordShieldCinematicTake swordCinematicTake{};
		bool swordCinematicPending = false, swordCinematicActive = false;
		bool performanceViewExitRequested = false;
		NiaFollowupInputAvailable inputAvailable = nullptr;
		uint32_t openingActionSerial = 0;
		uint32_t openingTargetActionSerial = 0;
		EcsCombatActionId pairPlayerAction = EcsCombatActionId::None;
		bool ready = false, requested = false, hitThisRound = false, comboHitThisRound = false;
		bool jointBeatPending = false, jointFatal = false;
		DirectX::XMFLOAT3 jointContact{};
		std::array<EcsNiaPairContact, 2> contacts{};
	} mNiaFollowup;
	NiaSwordShieldStageResolver mNiaSwordShieldStageResolver = nullptr;
	EcsSimulationFilter mSimulationFilter = {};
	std::vector<EcsCombatPresentationEvent> mCombatPresentationEvents;
	std::vector<EcsCombatPresentationEvent> mCombatPresentationEventHistory;
	EcsCombatFeedbackStats mCombatFeedbackStats = {};
	uint64_t mCombatFeedbackLastEventSequence = 0;
	uint64_t mCombatPresentationEventSequence = 0;
	float mCombatCameraShakeRemaining = 0.0f;
	float mCombatCameraShakeDuration = 0.0f;
	float mCombatCameraShakeAmplitude = 0.0f;
	float mCombatCameraShakePhase = 0.0f;
	uint64_t mGameplayEventSequence = 0;
	float mSharedAnimationClock = 0.0f;
	float mSmoothedAnimationDeltaTime = 0.0f;
	float mPhysicsRenderInterpolationAlpha = 1.0f;
	bool mPhysicsRenderInterpolationEnabled = false;
};
