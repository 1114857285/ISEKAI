/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
AI_NAV: AI_NAV_GAMEPLAY_TEST_LEVEL AI_NAV_CUBERIG AI_NAV_VOXEL_ACTORS AI_NAV_ISEKAI_CONTENT
*/

#include "GameplayTestLevel.h"
#include "CultureAmbientMotion.h"
#include "CultureStaffReactions.h"
#include "CubeRigDodgeClips.h"
#include "CubeRigRunSettle.h"
#include "CubeRigAirContact.h"
#include "CubeRigAirContactPose.h"
#include "CubeRigGroundedTurnPose.h"
#include "CubeRigFreeSwordArm.h"
#include "CubeRigWeaponReady.h"
#include "CubeRigBowDraw.h"
#include "CubeRigShieldImpact.h"
#include "CubeRigCinderOperate.h"
#include "CubeRigSiegeVictory.h"
#include "CharacterAdventurerDefinition.h"
#include "CombatMotionTiming.h"
#include "CharacterContactExecution.h"
#include "CubeRigAdventurerGraph.h"
#include "CubeRigDirectionalClips.h"
#include "CubeRigAnimationRuntime.h"
#include "CubeRigBattlefieldCycleCache.h"
#include "CubeRigDisplayLocalAffine.h"
#include "CubeRigNeutralPosture.h"
#include "CubeRigLibraryPlayback.h"
#include "CubeRigSkinMap.h"
#include "CubeRigPoseEvaluationPolicy.h"

#include "DebugRuntimeSettings.h"
#include "IsekaiWorldUnits.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <fstream>
#include <chrono>
#include <functional>
#include <iomanip>
#include <memory>
#include <new>
#include <sstream>
#include <string_view>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
	using namespace CubeRigAnimation;
	thread_local std::unique_ptr<CubeRigBattlefieldCycleCache> gBattlefieldDisplayCycleCache;
	struct BattlefieldDisplayTiming {
		using Clock = std::chrono::steady_clock;
		bool enabled = false;
		Clock::duration clipAndMix{}, modelAndPublish{};
	};
	thread_local BattlefieldDisplayTiming gBattlefieldDisplayTiming;

	bool AuditBattlefieldPoseEquivalence() {
		static const bool audit = GetEnvironmentFlag(L"DX12_CUBE_RIG_V2_EQUIVALENCE_AUDIT", false);
		return audit;
	}

	bool SampleBattlefieldDisplayClip(const CubeRigClipV2Asset& clip,float seconds,
		CubeRigV1Pose& out,CubeRigBattlefieldCycleCache* cycles,
		CubeRigClipSampling::Playback playback=CubeRigClipSampling::Playback::AuthoredCycle) {
		return cycles ? cycles->Sample(clip,seconds,out,playback) : SampleCubeRigClipV2Pose(clip,seconds,true,out,playback);
	}
	using isekai::character::CharacterCombatDefinition;
	using isekai::character::CharacterSpawnParticipation;
	struct EnemyArchetypeDesc {
		float maxHealth = 0.0f;
		float maxStamina = 0.0f;
		float aggroRadius = 0.0f;
		float attackRange = 0.0f;
		float preferredDistance = 0.0f;
		float leashRadius = 0.0f;
		float moveSpeed = 0.0f;
		float backoffSpeed = 0.0f;
		float strafeSpeed = 0.0f;
		float faceTurnSpeed = 0.0f;
		float attackCooldown = 0.0f;
		float jumpAttackMinRange = 0.0f;
		float jumpAttackMaxRange = 0.0f;
		float decisionSkill = 0.0f;
		float repositionChance = 0.0f;
		float modelScale = 0.0f;
		DirectX::XMFLOAT3 hurtboxCenter = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 hurtboxHalfExtents = { 0.0f, 0.0f, 0.0f };
		std::string animationSet;
		int aiProfile = -1;
		int allowSweepAttack = -1;
		int allowPunchAttack = -1;
		int allowJumpAttack = -1;
		int ranged = -1;
		float projectileSpeed = 0.0f;
		float projectileDamage = 0.0f;
		float projectileRadius = 0.0f;
		float projectileLifetime = 0.0f;
		float projectileLaunchHeight = 0.0f;
		float projectileLaunchForward = 0.0f;
		float projectileTrailInterval = 0.0f;
		bool hasHurtboxCenter = false;
		bool hasHurtboxHalfExtents = false;
	};

	std::unordered_map<std::string, EnemyArchetypeDesc> gEnemyArchetypes;
	std::vector<EcsEntity> gGameplayArenaEntities;
	const EcsWorld* gGameplayArenaOwnerWorld = nullptr;
	uint64_t gGameplayArenaOwnerEpoch = 0;
	EcsEntity gGameplayArenaEncounter = {};
	bool gGameplayArenaActive = false;
	GameplayArenaBattleMode gGameplayArenaActiveMode = GameplayArenaBattleMode::Encounter;
	uint32_t gGameplayArenaActiveAllyCount = 0;
	uint32_t gGameplayArenaActiveEnemyCount = 0;
	// AI_NAV_COMBAT_OBSTRUCTION_DIAGNOSTIC: a disposable authored-game combat
	// fixture. No SDK construction/profile claim and no diagnostic damage writer.
	GameplayCombatObstructionDiagnosticState gCombatObstructionDiagnostic;
	struct CombatObstructionDiagnosticRuntime {
		EcsWorld* world = nullptr;
		uint64_t eventSequence = 0;
		EcsCombatActionId firstAction = EcsCombatActionId::None;
		EcsCombatActionId closingAction = EcsCombatActionId::None;
		EcsCombatActionId openProofAction = EcsCombatActionId::None;
		uint32_t closeEligibleAfterSerial = 0;
		bool closeArmed = false;
		float sampleRemaining = 0.0f;
		uint32_t logCount = 0;
		EcsCombatActionStateComponent previousPlayerAction = {};
		EcsCombatActionStateComponent previousEnemyAction = {};
		DirectX::XMFLOAT3 previousDoorPosition = {};
		bool previousDoorClosed = false;
		bool previousDoorOpen = false;
	};
	CombatObstructionDiagnosticRuntime gCombatObstructionDiagnosticRuntime;
	constexpr uint32_t kCombatObstructionDiagnosticLogLimit = 512;

	bool SameCombatObstructionEntity(EcsEntity a, EcsEntity b) {
		return a.id == b.id && a.generation == b.generation;
	}

	bool IsCombatObstructionNamedEntity(EcsWorld& world, EcsEntity entity, const char* name) {
		const auto* actualName = world.IsAlive(entity) ? world.GetName(entity) : nullptr;
		return actualName && actualName->name == name;
	}

	bool IsCombatObstructionLightAction(EcsCombatActionId action) {
		return action == EcsCombatActionId::Light1 || action == EcsCombatActionId::Light2 ||
			action == EcsCombatActionId::Light3 || action == EcsCombatActionId::Light4;
	}

	const char* CombatObstructionDiagnosticPhaseName(GameplayCombatObstructionDiagnosticPhase phase) {
		switch (phase) {
		case GameplayCombatObstructionDiagnosticPhase::Closed: return "Closed";
		case GameplayCombatObstructionDiagnosticPhase::Opening: return "Opening";
		case GameplayCombatObstructionDiagnosticPhase::Open: return "Open";
		case GameplayCombatObstructionDiagnosticPhase::ClosingAfterStartup: return "ClosingAfterStartup";
		case GameplayCombatObstructionDiagnosticPhase::ClosedAfterStartup: return "ClosedAfterStartup";
		case GameplayCombatObstructionDiagnosticPhase::Invalid: return "Invalid";
		default: return "Inactive";
		}
	}

	const char* CombatObstructionDiagnosticActionName(EcsCombatActionId action) {
		switch (action) {
		case EcsCombatActionId::Light1: return "Light1";
		case EcsCombatActionId::Light2: return "Light2";
		case EcsCombatActionId::Light3: return "Light3";
		case EcsCombatActionId::Light4: return "Light4";
		case EcsCombatActionId::EnemyAttack: return "EnemyAttack";
		case EcsCombatActionId::HitReact: return "HitReact";
		case EcsCombatActionId::Dead: return "Dead";
		case EcsCombatActionId::None: return "None";
		default: return "Other";
		}
	}

	void LogCombatObstructionDiagnostic(EcsWorld& world, const char* reason) {
		auto& runtime = gCombatObstructionDiagnosticRuntime;
		if (runtime.logCount >= kCombatObstructionDiagnosticLogLimit) return;
		++runtime.logCount;
		const auto& state = gCombatObstructionDiagnostic;
		const auto* playerStats = world.GetCombatStats(state.player);
		const auto* enemyStats = world.GetCombatStats(state.enemy);
		const auto* playerAction = world.GetCombatActionState(state.player);
		const auto* enemyAction = world.GetCombatActionState(state.enemy);
		const auto* playerTransform = world.GetTransform(state.player);
		const auto* enemyTransform = world.GetTransform(state.enemy);
		const auto* doorTransform = world.GetTransform(state.door);
		const auto* door = world.GetDoor(state.door);
		const DirectX::XMFLOAT3 playerPosition = playerTransform ? playerTransform->position : DirectX::XMFLOAT3{};
		const DirectX::XMFLOAT3 enemyPosition = enemyTransform ? enemyTransform->position : DirectX::XMFLOAT3{};
		const DirectX::XMFLOAT3 doorPosition = doorTransform ? doorTransform->position : DirectX::XMFLOAT3{};
		printf("[CombatObstructionDiagnostic] reason=%s phase=%s elapsed=%.3f player=%u:%u hp=%.3f action=%s serial=%u time=%.4f startup=%.4f duration=%.4f pos=(%.3f,%.3f,%.3f) enemy=%u:%u hp=%.3f action=%s serial=%u time=%.4f pos=(%.3f,%.3f,%.3f) door=%u:%u open=%u progress=%.4f pos=(%.3f,%.3f,%.3f) closed_damage=(%.3f,%.3f) open_damage=(%.3f,%.3f) reclosed_damage=(%.3f,%.3f) old_action_damage=%.3f flags=(%u,%u,%u,%u,%u) invalid=%s\n",
			reason, CombatObstructionDiagnosticPhaseName(state.phase), state.elapsedSeconds,
			state.player.id, state.player.generation, playerStats ? playerStats->health : -1.0f,
			CombatObstructionDiagnosticActionName(playerAction ? playerAction->current : EcsCombatActionId::None),
			playerAction ? playerAction->actionSerial : 0u, playerAction ? playerAction->time : -1.0f,
			playerAction ? playerAction->startup : -1.0f, playerAction ? playerAction->duration : -1.0f,
			playerPosition.x, playerPosition.y, playerPosition.z,
			state.enemy.id, state.enemy.generation, enemyStats ? enemyStats->health : -1.0f,
			CombatObstructionDiagnosticActionName(enemyAction ? enemyAction->current : EcsCombatActionId::None),
			enemyAction ? enemyAction->actionSerial : 0u, enemyAction ? enemyAction->time : -1.0f,
			enemyPosition.x, enemyPosition.y, enemyPosition.z,
			state.door.id, state.door.generation, door && door->open ? 1u : 0u, door ? door->progress : -1.0f,
			doorPosition.x, doorPosition.y, doorPosition.z,
			state.initialClosedDamageToPlayer, state.initialClosedDamageToEnemy,
			state.openDamageToPlayer, state.openDamageToEnemy,
			state.reclosedDamageToPlayer, state.reclosedDamageToEnemy, state.closingOldActionDamage,
			state.firstClosedAttackCompleted ? 1u : 0u, state.openPlayerDamageObserved ? 1u : 0u,
			state.openEnemyDamageObserved ? 1u : 0u, state.closedBeforeActive ? 1u : 0u,
			state.closingAttackCompleted ? 1u : 0u, state.invalidReason.empty() ? "none" : state.invalidReason.c_str());
	}

	void TransitionCombatObstructionDiagnostic(EcsWorld& world,
		GameplayCombatObstructionDiagnosticPhase phase, const char* reason) {
		LogCombatObstructionDiagnostic(world, "phase_before");
		gCombatObstructionDiagnostic.phase = phase;
		LogCombatObstructionDiagnostic(world, reason);
	}

	bool CombatObstructionActionFinished(const EcsCombatActionStateComponent& action,
		uint32_t serial, EcsCombatActionId expectedAction, float deltaTime) {
		const EcsCombatActionDebugDefinition timing = GetEcsCombatActionDefinition(expectedAction);
		// Natural completion clears current/time/duration but retains the previous
		// simulation time. A cancel, combo edge or HitReact cannot satisfy this.
		return timing.valid && action.current == EcsCombatActionId::None && action.actionSerial == serial &&
			action.previousTime >= timing.startup + timing.active &&
			action.previousTime + deltaTime + 0.0001f >= timing.duration;
	}

	bool IsArcherArchetype(const char* archetypeName) {
		return archetypeName && _stricmp(archetypeName, "Archer") == 0;
	}

	std::string ToLowerAsciiGameplay(const std::string& value) {
		std::string result = value;
		for (char& ch : result) {
			const unsigned char c = static_cast<unsigned char>(ch);
			ch = static_cast<char>(std::tolower(c));
		}
		return result;
	}

	bool ContainsNoCaseAsciiGameplay(const std::string& value, const char* needle) {
		return needle && needle[0] &&
			ToLowerAsciiGameplay(value).find(ToLowerAsciiGameplay(needle)) != std::string::npos;
	}

	const char* IsekaiPromptVerbForLabel(const std::string& label, EcsInteractableKind kind) {
		if (ContainsNoCaseAsciiGameplay(label, "Notice Board")) {
			return "Read";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Herb Patch")) {
			return "Gather";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Campfire") ||
			ContainsNoCaseAsciiGameplay(label, "Rest Point") ||
			ContainsNoCaseAsciiGameplay(label, "Grain Supplies") ||
			ContainsNoCaseAsciiGameplay(label, "Field Ration")) {
			return "Rest";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Merchant")) {
			return "Trade";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Adventurer")) {
			return "Invite";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Guard") ||
			ContainsNoCaseAsciiGameplay(label, "Villager")) {
			return "Talk to";
		}
		if (kind == EcsInteractableKind::Portal) {
			return "Enter";
		}
		return nullptr;
	}

	const char* IsekaiPromptHintForLabel(const std::string& label) {
		if (ContainsNoCaseAsciiGameplay(label, "Notice Board")) {
			return "Accept or report local work.";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Herb Patch")) {
			return "Adds wild herbs for Greenfall requests.";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Campfire") ||
			ContainsNoCaseAsciiGameplay(label, "Rest Point") ||
			ContainsNoCaseAsciiGameplay(label, "Grain Supplies") ||
			ContainsNoCaseAsciiGameplay(label, "Field Ration")) {
			return "Recover health and stamina.";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Merchant")) {
			return "Turn in supplies when the objective is ready.";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Adventurer")) {
			return "Invite this adventurer to follow and assist in Wild Forest.";
		}
		if (ContainsNoCaseAsciiGameplay(label, "Guard") ||
			ContainsNoCaseAsciiGameplay(label, "Villager")) {
			return "Talk for local sandbox context.";
		}
		return nullptr;
	}

	bool gEnemyArchetypesLoaded = false;

	void LoadEnemyArchetypes() {
		if (gEnemyArchetypesLoaded) {
			return;
		}
		gEnemyArchetypesLoaded = true;
		std::ifstream in("Res/Gameplay/EnemyArchetypes.txt");
		if (!in.is_open()) {
			return;
		}
		std::string currentName;
		EnemyArchetypeDesc current = {};
		auto commitCurrent = [&]() {
			if (!currentName.empty()) {
				gEnemyArchetypes[currentName] = current;
			}
		};
		std::string token;
		while (in >> token) {
			if (!token.empty() && token[0] == '#') {
				std::string ignored;
				std::getline(in, ignored);
				continue;
			}
			if (token == "DX12_ENEMY_ARCHETYPES") {
				int version = 1;
				in >> version;
				continue;
			}
			if (token == "archetype") {
				commitCurrent();
				in >> currentName;
				current = {};
				continue;
			}
			if (token == "end") {
				commitCurrent();
				currentName.clear();
				current = {};
				continue;
			}
			if (currentName.empty()) {
				std::string ignored;
				std::getline(in, ignored);
				continue;
			}
			if (token == "maxHealth") in >> current.maxHealth;
			else if (token == "maxStamina") in >> current.maxStamina;
			else if (token == "aggroRadius") in >> current.aggroRadius;
			else if (token == "attackRange") in >> current.attackRange;
			else if (token == "preferredDistance") in >> current.preferredDistance;
			else if (token == "leashRadius") in >> current.leashRadius;
			else if (token == "moveSpeed") in >> current.moveSpeed;
			else if (token == "backoffSpeed") in >> current.backoffSpeed;
			else if (token == "strafeSpeed") in >> current.strafeSpeed;
			else if (token == "faceTurnSpeed") in >> current.faceTurnSpeed;
			else if (token == "attackCooldown") in >> current.attackCooldown;
			else if (token == "jumpAttackMinRange") in >> current.jumpAttackMinRange;
			else if (token == "jumpAttackMaxRange") in >> current.jumpAttackMaxRange;
			else if (token == "decisionSkill") in >> current.decisionSkill;
			else if (token == "repositionChance") in >> current.repositionChance;
			else if (token == "aiProfile") in >> current.aiProfile;
			else if (token == "allowSweepAttack") in >> current.allowSweepAttack;
			else if (token == "allowPunchAttack") in >> current.allowPunchAttack;
			else if (token == "allowJumpAttack") in >> current.allowJumpAttack;
			else if (token == "ranged") in >> current.ranged;
			else if (token == "animationSet") in >> current.animationSet;
			else if (token == "projectileSpeed") in >> current.projectileSpeed;
			else if (token == "projectileDamage") in >> current.projectileDamage;
			else if (token == "projectileRadius") in >> current.projectileRadius;
			else if (token == "projectileLifetime") in >> current.projectileLifetime;
			else if (token == "projectileLaunchHeight") in >> current.projectileLaunchHeight;
			else if (token == "projectileLaunchForward") in >> current.projectileLaunchForward;
			else if (token == "projectileTrailInterval") in >> current.projectileTrailInterval;
			else if (token == "modelScale") in >> current.modelScale;
			else if (token == "hurtboxCenter") {
				in >> current.hurtboxCenter.x >> current.hurtboxCenter.y >> current.hurtboxCenter.z;
				current.hasHurtboxCenter = true;
			}
			else if (token == "hurtboxHalfExtents") {
				in >> current.hurtboxHalfExtents.x >> current.hurtboxHalfExtents.y >> current.hurtboxHalfExtents.z;
				current.hasHurtboxHalfExtents = true;
			}
			else {
				std::string ignored;
				std::getline(in, ignored);
			}
		}
		commitCurrent();
		if (!gEnemyArchetypes.empty()) {
			printf("[CombatData] Loaded %zu enemy archetypes from Res/Gameplay/EnemyArchetypes.txt.\n", gEnemyArchetypes.size());
		}
	}

	void ApplyEnemyArchetype(EcsPrefabNodeDesc& node, const char* archetypeName) {
		LoadEnemyArchetypes();
		const auto found = gEnemyArchetypes.find(archetypeName ? archetypeName : "");
		if (found == gEnemyArchetypes.end()) {
			return;
		}
		const EnemyArchetypeDesc& desc = found->second;
		if (node.hasCombatStats) {
			if (desc.maxHealth > 0.0f) {
				node.combatStats.maxHealth = desc.maxHealth;
				node.combatStats.health = desc.maxHealth;
			}
			if (desc.maxStamina > 0.0f) {
				node.combatStats.maxStamina = desc.maxStamina;
				node.combatStats.stamina = desc.maxStamina;
			}
		}
		if (node.hasSimpleEnemyAi) {
			if (desc.aggroRadius > 0.0f) node.simpleEnemyAi.aggroRadius = desc.aggroRadius;
			if (desc.attackRange > 0.0f) node.simpleEnemyAi.attackRange = desc.attackRange;
			if (desc.preferredDistance > 0.0f) node.simpleEnemyAi.preferredDistance = desc.preferredDistance;
			if (desc.leashRadius > 0.0f) node.simpleEnemyAi.leashRadius = desc.leashRadius;
			if (desc.moveSpeed > 0.0f) node.simpleEnemyAi.moveSpeed = desc.moveSpeed;
			if (desc.backoffSpeed > 0.0f) node.simpleEnemyAi.backoffSpeed = desc.backoffSpeed;
			if (desc.strafeSpeed > 0.0f) node.simpleEnemyAi.strafeSpeed = desc.strafeSpeed;
			if (desc.faceTurnSpeed > 0.0f) node.simpleEnemyAi.faceTurnSpeed = desc.faceTurnSpeed;
			if (desc.attackCooldown > 0.0f) node.simpleEnemyAi.attackCooldown = desc.attackCooldown;
			if (desc.jumpAttackMinRange > 0.0f) node.simpleEnemyAi.jumpAttackMinRange = desc.jumpAttackMinRange;
			if (desc.jumpAttackMaxRange > 0.0f) node.simpleEnemyAi.jumpAttackMaxRange = desc.jumpAttackMaxRange;
			if (desc.decisionSkill > 0.0f) node.simpleEnemyAi.decisionSkill = desc.decisionSkill;
			if (desc.repositionChance > 0.0f) node.simpleEnemyAi.repositionChance = desc.repositionChance;
			if (desc.aiProfile >= 0) node.simpleEnemyAi.aiProfile = desc.aiProfile;
			if (desc.allowSweepAttack >= 0) node.simpleEnemyAi.allowSweepAttack = desc.allowSweepAttack != 0;
			if (desc.allowPunchAttack >= 0) node.simpleEnemyAi.allowPunchAttack = desc.allowPunchAttack != 0;
			if (desc.allowJumpAttack >= 0) node.simpleEnemyAi.allowJumpAttack = desc.allowJumpAttack != 0;
			if (desc.ranged >= 0) node.simpleEnemyAi.ranged = desc.ranged != 0;
			if (!desc.animationSet.empty()) node.simpleEnemyAi.animationSet = desc.animationSet;
			if (desc.projectileSpeed > 0.0f) node.simpleEnemyAi.projectileSpeed = desc.projectileSpeed;
			if (desc.projectileDamage > 0.0f) node.simpleEnemyAi.projectileDamage = desc.projectileDamage;
			if (desc.projectileRadius > 0.0f) node.simpleEnemyAi.projectileRadius = desc.projectileRadius;
			if (desc.projectileLifetime > 0.0f) node.simpleEnemyAi.projectileLifetime = desc.projectileLifetime;
			if (desc.projectileLaunchHeight > 0.0f) node.simpleEnemyAi.projectileLaunchHeight = desc.projectileLaunchHeight;
			if (desc.projectileLaunchForward > 0.0f) node.simpleEnemyAi.projectileLaunchForward = desc.projectileLaunchForward;
			if (desc.projectileTrailInterval > 0.0f) node.simpleEnemyAi.projectileTrailInterval = desc.projectileTrailInterval;
		}
		if (desc.modelScale > 0.0f && desc.modelScale != 1.0f) {
			node.transform.scale.x *= desc.modelScale;
			node.transform.scale.y *= desc.modelScale;
			node.transform.scale.z *= desc.modelScale;
		}
		if (node.hasHurtbox) {
			if (desc.hasHurtboxCenter) node.hurtbox.localCenter = desc.hurtboxCenter;
			if (desc.hasHurtboxHalfExtents) node.hurtbox.halfExtents = desc.hurtboxHalfExtents;
		}
	}

	void ApplyRagdollAdvancedTuning(EcsRagdollComponent& ragdoll) {
		ragdoll.advancedPoseEnabled = GetEnvironmentFlag(L"DX12_RAGDOLL_ADVANCED_POSE", false);
		ragdoll.limbLooseSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_LIMB_LOOSE_SECONDS", 1.1f);
		ragdoll.bounce = GetEnvironmentFloat(L"DX12_RAGDOLL_BOUNCE", 0.12f);
		ragdoll.friction = GetEnvironmentFloat(L"DX12_RAGDOLL_FRICTION", 7.0f);
		ragdoll.sleepSpeed = GetEnvironmentFloat(L"DX12_RAGDOLL_SLEEP_SPEED", 0.08f);
		ragdoll.sleepDelay = GetEnvironmentFloat(L"DX12_RAGDOLL_SLEEP_DELAY", 0.35f);
		ragdoll.assetBodyCount = (std::max)(0, GetEnvironmentInt(L"DX12_RAGDOLL_ASSET_BODIES", 6));
		ragdoll.assetConstraintCount = (std::max)(0, GetEnvironmentInt(L"DX12_RAGDOLL_ASSET_CONSTRAINTS", 5));
		const int poseProfile = GetEnvironmentInt(L"DX12_RAGDOLL_POSE_PROFILE", 0);
		if (poseProfile >= static_cast<int>(EcsRagdollPoseProfile::ForwardFall) &&
			poseProfile <= static_cast<int>(EcsRagdollPoseProfile::Collapse)) {
			ragdoll.poseProfile = static_cast<EcsRagdollPoseProfile>(poseProfile);
			ragdoll.poseProfileLocked = true;
		}
		else {
			ragdoll.poseProfile = EcsRagdollPoseProfile::Auto;
			ragdoll.poseProfileLocked = false;
		}
	}

	EcsPrefabDesc BuildGltfGameplayPrefab(
		RenderAssetHandle asset,
		const std::wstring& modelPath,
		float unitScale,
		const char* prefabName,
		const char* entityName,
		const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = {};
		prefab.name = prefabName ? prefabName : "GameplayGltfPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = entityName ? entityName : "Gameplay.Gltf";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = { unitScale, unitScale, unitScale };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		prefab.root.hasGltfRenderable = true;
		prefab.root.gltfRenderable.asset = asset;
		prefab.root.gltfRenderable.visible = true;
		prefab.root.hasAnimationPlayer = true;
		prefab.root.animationPlayer.playing = true;
		prefab.root.animationPlayer.loop = true;
		prefab.root.hasAnimationState = true;
		prefab.root.animationState.clipIndex = 0;
		prefab.root.animationState.loop = true;
		prefab.root.animationState.playbackSpeed = 1.0f;
		prefab.root.hasAnimationClipSet = true;
		prefab.root.hasAssetReference = true;
		prefab.root.assetReference.kind = EcsAssetReferenceComponent::Kind::Gltf;
		prefab.root.assetReference.renderAsset = asset;
		prefab.root.assetReference.sourcePath = modelPath;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		prefab.root.hasRepresentation = true;
		prefab.root.representation.kind = EcsRepresentationKind::Gltf;
		prefab.root.representation.visible = true;
		return prefab;
	}

	void ConfigurePrimitiveRenderable(EcsPrefabNodeDesc& node, PrimitiveMeshKind kind, const DirectX::XMFLOAT4& color);

	struct VoxelHumanoidPalette {
		DirectX::XMFLOAT4 skin = { 0.82f, 0.64f, 0.48f, 1.0f };
		DirectX::XMFLOAT4 tunic = { 0.20f, 0.48f, 0.78f, 1.0f };
		DirectX::XMFLOAT4 sleeve = { 0.18f, 0.38f, 0.64f, 1.0f };
		DirectX::XMFLOAT4 trousers = { 0.18f, 0.26f, 0.36f, 1.0f };
		DirectX::XMFLOAT4 boots = { 0.16f, 0.11f, 0.08f, 1.0f };
		DirectX::XMFLOAT4 hair = { 0.20f, 0.12f, 0.07f, 1.0f };
		DirectX::XMFLOAT4 pack = { 0.32f, 0.22f, 0.12f, 1.0f };
		DirectX::XMFLOAT4 accent = { 0.86f, 0.82f, 0.58f, 1.0f };
	};

	EcsPrefabNodeDesc BuildVoxelPlayerCubePart(
		const char* name,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& localScale,
		const DirectX::XMFLOAT4& color,
		EcsVoxelRigPart rigPart = EcsVoxelRigPart::None,
		float roughness = 0.86f) {
		EcsPrefabNodeDesc child = {};
		child.name = name ? name : "Player.Sandbox.CubeRig.Part";
		child.hasTransform = true;
		child.transform.position = localPosition;
		child.transform.scale = localScale;
		if (rigPart != EcsVoxelRigPart::None) {
			child.hasVoxelRigAnimPart = true;
			child.voxelRigAnimPart.part = rigPart;
			child.voxelRigAnimPart.baseLocalPosition = localPosition;
			child.voxelRigAnimPart.baseLocalRotation = child.transform.rotationEulerRadians;
			child.voxelRigAnimPart.phaseOffset = localPosition.x * 1.7f + localPosition.z * 0.6f;
			child.voxelRigAnimPart.intensity = 1.0f;
		}
		child.hasVisibility = true;
		child.visibility.visible = true;
		ConfigurePrimitiveRenderable(child, PrimitiveMeshKind::Cube, color);
		child.primitiveRenderable.roughness = roughness;
		child.primitiveRenderable.metallic = 0.0f;
		child.hasTags = true;
		child.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		child.hasLayer = true;
		child.layer.layer = 0;
		return child;
	}

	EcsPrefabNodeDesc BuildVoxelRigJoint(
		const char* name,
		const DirectX::XMFLOAT3& localPosition,
		EcsVoxelRigPart rigPart,
		float phaseOffset = 0.0f) {
		EcsPrefabNodeDesc joint = {};
		joint.name = name ? name : "Voxel.Humanoid.Joint";
		joint.hasTransform = true;
		joint.transform.position = localPosition;
		joint.transform.scale = { 1.0f, 1.0f, 1.0f };
		joint.hasVoxelRigAnimPart = true;
		joint.voxelRigAnimPart.part = rigPart;
		joint.voxelRigAnimPart.baseLocalPosition = localPosition;
		joint.voxelRigAnimPart.baseLocalRotation = joint.transform.rotationEulerRadians;
		joint.voxelRigAnimPart.phaseOffset = phaseOffset != 0.0f ? phaseOffset : (localPosition.x * 1.7f + localPosition.z * 0.6f);
		joint.voxelRigAnimPart.intensity = 1.0f;
		joint.hasVisibility = true;
		joint.visibility.visible = false;
		joint.hasTags = true;
		joint.tags.mask = EcsBuiltInTags::Demo;
		joint.hasLayer = true;
		joint.layer.layer = 0;
		return joint;
	}

	EcsPrefabNodeDesc BuildVoxelSegmentCube(
		const char* name,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& localScale,
		const DirectX::XMFLOAT4& color,
		float roughness = 0.86f) {
		return BuildVoxelPlayerCubePart(name, localPosition, localScale, color, EcsVoxelRigPart::None, roughness);
	}


	struct CubeRigRenderBinding {
		EcsVoxelRigPart renderPart = EcsVoxelRigPart::None;
		CubeRigNodeId parentNode = CubeRigNodeId::None;
		const char* nameSuffix = "";
		DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 localRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 localScale = { 1.0f, 1.0f, 1.0f };
		float roughness = 0.86f;
	};


	struct CubeRigV1RuntimeAnimationState {
		EcsEntity player = {};
		bool initialized = false;
		float filteredSpeed = 0.0f;
		float gaitPhase = 0.0f;
		float hitReactionElapsed = 0.0f;
		float hitReactionRemaining = 0.0f;
		float previousHitStunRemaining = 0.0f;
		float inertialTimeRemaining = 0.0f;
		float inertialDuration = 0.0f;
		EcsCombatActionId previousAction = EcsCombatActionId::None;
		float previousActionTime = 0.0f;
		CubeRigV1Pose actionEntryPose = {};
		CubeRigV1Pose outputPose = {};
		CubeRigV1Pose previousOutputPose = {};
	};


	CubeRigV1RuntimeAnimationState gCubeRigV1RuntimeAnimationState;
	constexpr const char* kCubeRigV1PlayerWalkClipPath =
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk.cuberigclip";
	constexpr const char* kCubeRigV1PlayerRunClipPath =
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_run.cuberigclip";
	constexpr const char* kCubeRigV1StrategicIdleClipPath =
		"Res/Gameplay/CubeRig/Clips/ambient/idle.cuberigclip";
	constexpr const char* kCubeRigV1StrategicWalkClipPath =
		"Res/Gameplay/CubeRig/Clips/ambient/male_walking.cuberigclip";

	enum class CubeRigV1PoseMode : uint8_t {
		Rest,
		SwordGuard,
		SlashPreview
	};


	static const CubeRigRenderBinding kCubeRigV1RenderBindings[] = {
		{ EcsVoxelRigPart::Accessory, CubeRigNodeId::Hips, "Pelvis", { 0.0f, -0.03f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.48f, 0.22f, 0.32f }, 0.86f },
		{ EcsVoxelRigPart::Body, CubeRigNodeId::Chest, "Body", { 0.0f, -0.12f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.52f, 0.68f, 0.34f }, 0.86f },
		{ EcsVoxelRigPart::Backpack, CubeRigNodeId::BackSocket, "Backpack", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.42f, 0.52f, 0.16f }, 0.86f },
		{ EcsVoxelRigPart::Head, CubeRigNodeId::Head, "HeadBlock", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.46f, 0.46f, 0.46f }, 0.86f },
		{ EcsVoxelRigPart::Headwear, CubeRigNodeId::Head, "HairCap", { 0.0f, 0.25f, -0.02f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.49f, 0.10f, 0.49f }, 0.86f },
		{ EcsVoxelRigPart::Accessory, CubeRigNodeId::LeftClavicle, "LeftShoulderCap", { -0.05f, -0.03f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.20f, 0.16f, 0.20f }, 0.86f },
		{ EcsVoxelRigPart::LeftUpperArm, CubeRigNodeId::LeftShoulder, "LeftUpperArm", { 0.0f, -0.18f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.14f, 0.36f, 0.14f }, 0.86f },
		{ EcsVoxelRigPart::LeftForeArm, CubeRigNodeId::LeftElbow, "LeftForeArm", { 0.0f, -0.17f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.13f, 0.34f, 0.13f }, 0.86f },
		{ EcsVoxelRigPart::LeftHand, CubeRigNodeId::LeftHandSocket, "LeftHand", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.16f, 0.13f, 0.14f }, 0.86f },
		{ EcsVoxelRigPart::Accessory, CubeRigNodeId::RightClavicle, "RightShoulderCap", { 0.05f, -0.03f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.20f, 0.16f, 0.20f }, 0.86f },
		{ EcsVoxelRigPart::RightUpperArm, CubeRigNodeId::RightShoulder, "RightUpperArm", { 0.0f, -0.18f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.14f, 0.36f, 0.14f }, 0.86f },
		{ EcsVoxelRigPart::RightForeArm, CubeRigNodeId::RightElbow, "RightForeArm", { 0.0f, -0.17f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.13f, 0.34f, 0.13f }, 0.86f },
		{ EcsVoxelRigPart::RightHand, CubeRigNodeId::RightHandSocket, "RightHand", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.16f, 0.13f, 0.14f }, 0.86f },
		{ EcsVoxelRigPart::LeftUpperLeg, CubeRigNodeId::LeftHip, "LeftUpperLeg", { 0.0f, -0.205f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.18f, 0.41f, 0.18f }, 0.86f },
		{ EcsVoxelRigPart::LeftLowerLeg, CubeRigNodeId::LeftKnee, "LeftLowerLeg", { 0.0f, -0.19f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.16f, 0.38f, 0.16f }, 0.86f },
		{ EcsVoxelRigPart::LeftFoot, CubeRigNodeId::LeftFootSocket, "LeftFoot", { 0.0f, 0.0f, 0.08f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.22f, 0.12f, 0.32f }, 0.86f },
		{ EcsVoxelRigPart::RightUpperLeg, CubeRigNodeId::RightHip, "RightUpperLeg", { 0.0f, -0.205f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.18f, 0.41f, 0.18f }, 0.86f },
		{ EcsVoxelRigPart::RightLowerLeg, CubeRigNodeId::RightKnee, "RightLowerLeg", { 0.0f, -0.19f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.16f, 0.38f, 0.16f }, 0.86f },
		{ EcsVoxelRigPart::RightFoot, CubeRigNodeId::RightFootSocket, "RightFoot", { 0.0f, 0.0f, 0.08f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.22f, 0.12f, 0.32f }, 0.86f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordGrip", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.18f, 0.28f, 0.18f }, 0.82f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordPommel", { 0.0f, -0.22f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.22f, 0.12f, 0.22f }, 0.80f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordGuard", { 0.0f, 0.18f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.64f, 0.10f, 0.16f }, 0.80f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordBlade", { 0.0f, 0.82f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.30f, 1.12f, 0.12f }, 0.76f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordFuller", { 0.0f, 0.82f, 0.075f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.10f, 1.02f, 0.04f }, 0.72f },
		{ EcsVoxelRigPart::Weapon, CubeRigNodeId::WeaponGrip, "Weapon.SwordTip", { 0.0f, kCubeRigV1WeaponBladeLength, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.22f, 0.22f, 0.10f }, 0.72f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldGrip, "Weapon.Shield", { 0.0f, 0.10f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.42f, 0.62f, 0.12f }, 0.78f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldCore", { 0.0f, 0.10f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.32f, 0.50f, 0.08f }, 0.82f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldTopRim", { 0.0f, 0.38f, 0.05f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.48f, 0.08f, 0.08f }, 0.72f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldBottomRim", { 0.0f, -0.18f, 0.05f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.48f, 0.08f, 0.08f }, 0.72f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldLeftRim", { -0.22f, 0.10f, 0.05f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.08f, 0.58f, 0.08f }, 0.72f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldRightRim", { 0.22f, 0.10f, 0.05f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.08f, 0.58f, 0.08f }, 0.72f },
		{ EcsVoxelRigPart::Shield, CubeRigNodeId::ShieldFront, "Weapon.ShieldBoss", { 0.0f, 0.10f, 0.10f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.16f, 0.16f, 0.08f }, 0.70f },
	};


	DirectX::XMFLOAT4 CubeRigQuaternionFromEuler(float pitch, float yaw, float roll) {
		DirectX::XMFLOAT4 result = {};
		const DirectX::XMVECTOR q = DirectX::XMQuaternionRotationRollPitchYaw(pitch, yaw, roll);
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionNormalize(q));
		return result;
	}

	DirectX::XMFLOAT4 CubeRigMultiplyQuaternions(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b) {
		DirectX::XMFLOAT4 result = {};
		const DirectX::XMVECTOR qa = DirectX::XMLoadFloat4(&a);
		const DirectX::XMVECTOR qb = DirectX::XMLoadFloat4(&b);
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(qa, qb)));
		return result;
	}


	float CubeRigExponentialBlend(float response, float deltaTime) {
		if (!std::isfinite(response) || !std::isfinite(deltaTime) || response <= 0.0f || deltaTime <= 0.0f) {
			return 0.0f;
		}
		return CubeRigClamp01(1.0f - std::exp(-response * deltaTime));
	}


	bool LoadCubeRigClipV2(CubeRigClipV2Asset& asset, const char* path) {
		asset = {};
		asset.attempted = true;
		asset.path = path ? path : "";
		std::ifstream input(asset.path);
		if (!input.is_open()) {
			std::printf("[CubeRigClipV2] Missing clip: %s\n", asset.path.c_str());
			return false;
		}
		return ReadCubeRigClipV2(asset, input);
	}

	const CubeRigClipV2Asset* GetCubeRigClipV2(const char* path) {
		if (!path || !path[0]) {
			return nullptr;
		}
		static const bool reuseClipKey = GetEnvironmentFlag(L"DX12_ISEKAI_CUBERIG_CLIP_KEY_REUSE", true);
		if (!reuseClipKey) {
			static std::unordered_map<std::string, CubeRigClipV2Asset> legacyAssets;
			CubeRigClipV2Asset& asset = legacyAssets[path];
			if (!asset.attempted) LoadCubeRigClipV2(asset, path);
			return asset.loaded ? &asset : nullptr;
		}

		// Each view points into its own immutable asset. Map rehashes cannot move
		// the assets, whose addresses are also used by the display pose cache.
		static std::unordered_map<std::string_view, std::unique_ptr<const CubeRigClipV2Asset>> assets;
		auto found = assets.find(std::string_view(path));
		if (found == assets.end()) {
			auto asset = std::make_unique<CubeRigClipV2Asset>();
			LoadCubeRigClipV2(*asset, path);
			const std::string_view ownedPath(asset->path);
			found = assets.try_emplace(ownedPath, std::move(asset)).first;
		}
		return found->second->loaded ? found->second.get() : nullptr;
	}


	void BlendCubeRigV1LocalPoses(
		const CubeRigV1Pose& from,
		const CubeRigV1Pose& to,
		float weight,
		CubeRigV1Pose& outPose) {
		const float t = CubeRigClamp01(weight);
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			const size_t index = CubeRigNodeIndex(spec.id);
			const CubeRigV1LocalNodePose& a = from.local[index];
			const CubeRigV1LocalNodePose& b = to.local[index];
			if (!a.valid || !b.valid) {
				outPose.local[index] = b.valid ? b : a;
				outPose.model[index] = {};
				continue;
			}
			CubeRigV1LocalNodePose& result = outPose.local[index];
			result.position = {
				CubeRigLerp(a.position.x, b.position.x, t),
				CubeRigLerp(a.position.y, b.position.y, t),
				CubeRigLerp(a.position.z, b.position.z, t)
			};
			result.rotation = CubeRigSlerpShortest(a.rotation, b.rotation, t);
			result.scale = {
				CubeRigLerp(a.scale.x, b.scale.x, t),
				CubeRigLerp(a.scale.y, b.scale.y, t),
				CubeRigLerp(a.scale.z, b.scale.z, t)
			};
			result.valid = true;
			outPose.model[index] = {};
		}
	}

	bool CubeRigNodeUsesUpperBodyInertia(CubeRigNodeId id) {
		switch (id) {
		case CubeRigNodeId::Spine:
		case CubeRigNodeId::Chest:
		case CubeRigNodeId::Neck:
		case CubeRigNodeId::Head:
		case CubeRigNodeId::LeftClavicle:
		case CubeRigNodeId::LeftShoulder:
		case CubeRigNodeId::LeftElbow:
		case CubeRigNodeId::LeftWrist:
		case CubeRigNodeId::LeftHandSocket:
		case CubeRigNodeId::RightClavicle:
		case CubeRigNodeId::RightShoulder:
		case CubeRigNodeId::RightElbow:
		case CubeRigNodeId::RightWrist:
		case CubeRigNodeId::RightHandSocket:
		case CubeRigNodeId::WeaponGrip:
		case CubeRigNodeId::WeaponTip:
		case CubeRigNodeId::ShieldGrip:
		case CubeRigNodeId::ShieldFront:
			return true;
		default:
			return false;
		}
	}

	void BlendCubeRigV1UpperBodyOverlay(
		const CubeRigV1Pose& base,
		const CubeRigV1Pose& overlay,
		float weight,
		CubeRigV1Pose& outPose) {
		CubeRigV1Pose fullyBlended = {};
		BlendCubeRigV1LocalPoses(base, overlay, weight, fullyBlended);
		outPose = base;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			const size_t index = CubeRigNodeIndex(spec.id);
			if (CubeRigNodeUsesUpperBodyInertia(spec.id)) {
				outPose.local[index] = fullyBlended.local[index];
			}
			outPose.model[index] = {};
		}
	}

	void BlendCubeRigV1LocomotionStanceOverlay(
		const CubeRigV1Pose& locomotionPose,
		const CubeRigV1Pose& stancePose,
		float weight,
		CubeRigV1Pose& outPose) {
		// A role idle is useful for keeping the hands on a sword, shield, bow or
		// staff, but it must not replace the locomotion spine/neck/head tracks.
		// The previous full upper-body overlay made moving actors retain the idle
		// clip's side-to-side look even though their legs used walk/run clips.
		const CubeRigNodeId stanceNodes[] = {
			CubeRigNodeId::LeftClavicle,
			CubeRigNodeId::LeftShoulder,
			CubeRigNodeId::LeftElbow,
			CubeRigNodeId::LeftWrist,
			CubeRigNodeId::LeftHandSocket,
			CubeRigNodeId::RightClavicle,
			CubeRigNodeId::RightShoulder,
			CubeRigNodeId::RightElbow,
			CubeRigNodeId::RightWrist,
			CubeRigNodeId::RightHandSocket,
			CubeRigNodeId::WeaponGrip,
			CubeRigNodeId::WeaponTip,
			CubeRigNodeId::ShieldGrip,
			CubeRigNodeId::ShieldFront
		};
		// Only these local nodes survive the stance overlay. Finish their blend
		// before copying either input so outPose may alias locomotionPose/stancePose.
		std::array<CubeRigV1LocalNodePose, sizeof(stanceNodes) / sizeof(stanceNodes[0])> blendedStance = {};
		const float t = CubeRigClamp01(weight);
		for (size_t i = 0; i < blendedStance.size(); ++i) {
			const size_t index = CubeRigNodeIndex(stanceNodes[i]);
			const CubeRigV1LocalNodePose& a = locomotionPose.local[index];
			const CubeRigV1LocalNodePose& b = stancePose.local[index];
			CubeRigV1LocalNodePose& result = blendedStance[i];
			if (!a.valid || !b.valid) {
				result = b.valid ? b : a;
				continue;
			}
			result.position = {
				CubeRigLerp(a.position.x, b.position.x, t),
				CubeRigLerp(a.position.y, b.position.y, t),
				CubeRigLerp(a.position.z, b.position.z, t)
			};
			result.rotation = CubeRigSlerpShortest(a.rotation, b.rotation, t);
			result.scale = {
				CubeRigLerp(a.scale.x, b.scale.x, t),
				CubeRigLerp(a.scale.y, b.scale.y, t),
				CubeRigLerp(a.scale.z, b.scale.z, t)
			};
			result.valid = true;
		}
		outPose = locomotionPose;
		for (size_t i = 0; i < blendedStance.size(); ++i) {
			const size_t index = CubeRigNodeIndex(stanceNodes[i]);
			outPose.local[index] = blendedStance[i];
			outPose.model[index] = {};
		}
	}

	void StabilizeCubeRigV1LocomotionRoot(
		const CubeRigV1Pose& referencePose,
		float stabilizationWeight,
		CubeRigV1Pose& inOutPose) {
		// Human FBX locomotion puts a useful amount of bounce and twist into the
		// root/hips.  On the deliberately large-headed CubeRig that motion is
		// magnified through the whole upper-body silhouette.  Keep the authored
		// local leg tracks, but damp the two parent nodes against the role idle.
		const float t = CubeRigClamp01(stabilizationWeight);
		const CubeRigNodeId stabilizedNodes[] = {
			CubeRigNodeId::Root,
			CubeRigNodeId::Hips
		};
		for (CubeRigNodeId nodeId : stabilizedNodes) {
			const size_t index = CubeRigNodeIndex(nodeId);
			const CubeRigV1LocalNodePose& reference = referencePose.local[index];
			CubeRigV1LocalNodePose& locomotion = inOutPose.local[index];
			if (!reference.valid || !locomotion.valid) {
				continue;
			}
			locomotion.position = {
				nodeId == CubeRigNodeId::Root ? reference.position.x : CubeRigLerp(locomotion.position.x, reference.position.x, t),
				CubeRigLerp(locomotion.position.y, reference.position.y, t),
				nodeId == CubeRigNodeId::Root ? reference.position.z : CubeRigLerp(locomotion.position.z, reference.position.z, t)
			};
			// Gameplay movement already owns world translation. The baked Root track is
			// motion metadata, not a second visual motor, so keep it fully in-place.
			locomotion.rotation = nodeId == CubeRigNodeId::Root
				? reference.rotation
				: CubeRigSlerpShortest(locomotion.rotation, reference.rotation, t);
			inOutPose.model[index] = {};
		}
	}

	bool BuildCubeRigV1ModelRotation(
		const CubeRigV1Pose& pose,
		CubeRigNodeId nodeId,
		DirectX::XMMATRIX& outRotation) {
		const CubeRigNodeSpec* chain[static_cast<size_t>(CubeRigNodeId::Count)] = {};
		size_t chainLength = 0;
		CubeRigNodeId cursor = nodeId;
		while (cursor != CubeRigNodeId::None && chainLength < std::size(chain)) {
			const CubeRigNodeSpec* spec = FindCubeRigNodeSpec(cursor);
			if (!spec || !CubeRigNodeIndexValid(cursor)) {
				return false;
			}
			const CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(cursor)];
			if (!local.valid) {
				return false;
			}
			chain[chainLength++] = spec;
			cursor = spec->parent;
		}
		if (cursor != CubeRigNodeId::None || chainLength == 0) {
			return false;
		}
		outRotation = DirectX::XMMatrixIdentity();
		for (size_t i = chainLength; i > 0; --i) {
			const CubeRigNodeId id = chain[i - 1]->id;
			const DirectX::XMFLOAT4 localRotation =
				CubeRigNormalizeQuaternionOrIdentity(pose.local[CubeRigNodeIndex(id)].rotation);
			outRotation = DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&localRotation)) * outRotation;
		}
		return true;
	}

	void ConstrainCubeRigV1ModelFacingYaw(
		CubeRigV1Pose& pose,
		CubeRigNodeId nodeId,
		float retainedYawRadians,
		float correctionWeight) {
		const CubeRigNodeSpec* spec = FindCubeRigNodeSpec(nodeId);
		if (!spec || !CubeRigNodeIndexValid(nodeId)) {
			return;
		}
		CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(nodeId)];
		if (!local.valid) {
			return;
		}

		DirectX::XMMATRIX parentRotation = DirectX::XMMatrixIdentity();
		if (spec->parent != CubeRigNodeId::None &&
			!BuildCubeRigV1ModelRotation(pose, spec->parent, parentRotation)) {
			return;
		}
		const DirectX::XMFLOAT4 normalizedLocalRotation = CubeRigNormalizeQuaternionOrIdentity(local.rotation);
		const DirectX::XMMATRIX localRotation =
			DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&normalizedLocalRotation));
		const DirectX::XMMATRIX modelRotation = localRotation * parentRotation;
		const DirectX::XMVECTOR modelForward = DirectX::XMVector3TransformNormal(
			DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
			modelRotation);
		const float forwardX = DirectX::XMVectorGetX(modelForward);
		const float forwardZ = DirectX::XMVectorGetZ(modelForward);
		if (!std::isfinite(forwardX) || !std::isfinite(forwardZ) ||
			forwardX * forwardX + forwardZ * forwardZ <= 1.0e-6f) {
			return;
		}
		const float authoredYaw = std::atan2(forwardX, forwardZ);
		const float retainedYaw = (std::max)(
			-retainedYawRadians,
			(std::min)(retainedYawRadians, authoredYaw));
		const float yawCorrection = (retainedYaw - authoredYaw) * correctionWeight;
		if (std::fabs(yawCorrection) <= 1.0e-5f) {
			return;
		}

		DirectX::XMVECTOR parentDeterminant = {};
		const DirectX::XMMATRIX inverseParent = DirectX::XMMatrixInverse(&parentDeterminant, parentRotation);
		const float determinant = DirectX::XMVectorGetX(parentDeterminant);
		if (!std::isfinite(determinant) || std::fabs(determinant) <= 1.0e-6f) {
			return;
		}
		const DirectX::XMMATRIX correctedModelRotation =
			modelRotation * DirectX::XMMatrixRotationY(yawCorrection);
		const DirectX::XMMATRIX correctedLocalRotation = correctedModelRotation * inverseParent;
		DirectX::XMStoreFloat4(
			&local.rotation,
			DirectX::XMQuaternionNormalize(DirectX::XMQuaternionRotationMatrix(correctedLocalRotation)));
		pose.model[CubeRigNodeIndex(nodeId)] = {};
	}

	void StraightenCubeRigV1LocomotionFacing(float movementWeight, CubeRigV1Pose& inOutPose) {
		const float clampedMovementWeight = CubeRigClamp01(movementWeight);
		const float correctionWeight = clampedMovementWeight * clampedMovementWeight *
			(3.0f - 2.0f * clampedMovementWeight);
		if (correctionWeight <= 0.001f) {
			return;
		}
		// Source packs can carry their facing offset in either Hips or the upper-body
		// chain. Correct in model space so the chest follows gameplay forward without
		// freezing the authored leg and foot swing.
		ConstrainCubeRigV1ModelFacingYaw(
			inOutPose,
			CubeRigNodeId::Hips,
			0.08726646f,
			correctionWeight);
		ConstrainCubeRigV1ModelFacingYaw(
			inOutPose,
			CubeRigNodeId::Chest,
			0.12217305f,
			correctionWeight);
	}

	float CubeRigNodeBlendResponse(CubeRigNodeId id, const CubeRigV1RuntimePoseInput& input) {
		if (!input.alive || input.combatAction == EcsCombatActionId::Dead) {
			return 8.0f;
		}
		if (input.hitStunRemaining > 0.001f || input.combatAction == EcsCombatActionId::HitReact) {
			return CubeRigNodeUsesUpperBodyInertia(id) ? 25.0f : 18.0f;
		}
		const bool attackAction = input.combatAction == EcsCombatActionId::Light1 ||
			input.combatAction == EcsCombatActionId::Light2 ||
			input.combatAction == EcsCombatActionId::Light3 ||
			input.combatAction == EcsCombatActionId::Light4 ||
			input.combatAction == EcsCombatActionId::Heavy;
		switch (id) {
		case CubeRigNodeId::Hips:
		case CubeRigNodeId::LeftHip:
		case CubeRigNodeId::LeftKnee:
		case CubeRigNodeId::LeftAnkle:
		case CubeRigNodeId::LeftFootSocket:
		case CubeRigNodeId::RightHip:
		case CubeRigNodeId::RightKnee:
		case CubeRigNodeId::RightAnkle:
		case CubeRigNodeId::RightFootSocket:
			return 18.0f;
		case CubeRigNodeId::Neck:
		case CubeRigNodeId::Head:
			return 11.0f;
		case CubeRigNodeId::LeftShoulder:
		case CubeRigNodeId::LeftElbow:
		case CubeRigNodeId::LeftWrist:
		case CubeRigNodeId::RightShoulder:
		case CubeRigNodeId::RightElbow:
		case CubeRigNodeId::RightWrist:
		case CubeRigNodeId::WeaponGrip:
		case CubeRigNodeId::ShieldGrip:
			return attackAction ? 22.0f : 14.0f;
		default:
			return 13.0f;
		}
	}

	float CubeRigSmoothStep(float value) {
		const float t = CubeRigClamp01(value);
		return t * t * (3.0f - 2.0f * t);
	}

	float CubeRigSafeActionProgress(const CubeRigV1RuntimePoseInput& input) {
		const float duration = input.combatActionDuration > 0.001f ? input.combatActionDuration : 0.55f;
		return CubeRigClamp01(input.combatActionTime / duration);
	}

	float CubeRigHorizontalSpeed(const DirectX::XMFLOAT3& velocity) {
		const float speedSq = velocity.x * velocity.x + velocity.z * velocity.z;
		if (!std::isfinite(speedSq) || speedSq <= 0.0f) {
			return 0.0f;
		}
		return std::sqrt(speedSq);
	}

	DirectX::XMFLOAT3 CubeRigSubtract3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	float CubeRigDot3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	float CubeRigLength3(const DirectX::XMFLOAT3& value) {
		const float lengthSq = CubeRigDot3(value, value);
		if (!std::isfinite(lengthSq) || lengthSq <= 0.0f) {
			return 0.0f;
		}
		return std::sqrt(lengthSq);
	}

	DirectX::XMFLOAT3 CubeRigNormalize3OrFallback(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback) {
		const float length = CubeRigLength3(value);
		if (length <= 1.0e-6f) {
			return fallback;
		}
		return { value.x / length, value.y / length, value.z / length };
	}

	bool CubeRigIsPlayerAttackAction(EcsCombatActionId action) {
		return action == EcsCombatActionId::Light1 ||
			action == EcsCombatActionId::Light2 ||
			action == EcsCombatActionId::Light3 ||
			action == EcsCombatActionId::Light4 ||
			action == EcsCombatActionId::Heavy;
	}

	DirectX::XMFLOAT4X4 CubeRigIdentityMatrix() {
		DirectX::XMFLOAT4X4 result = {};
		DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixIdentity());
		return result;
	}


	void BuildCubeRigV1RestLocalPose(CubeRigV1Pose& pose) {
		for (size_t i = 0; i < CubeRigNodeIndex(CubeRigNodeId::Count); ++i) {
			pose.local[i] = {};
			pose.model[i] = {};
			pose.model[i].matrix = CubeRigIdentityMatrix();
		}
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (!CubeRigNodeIndexValid(spec.id)) {
				continue;
			}
			CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(spec.id)];
			local.position = spec.restLocalPosition;
			local.rotation = CubeRigNormalizeQuaternionOrIdentity(spec.restLocalRotation);
			local.scale = { 1.0f, 1.0f, 1.0f };
			local.valid = true;
		}
	}

	void SetCubeRigV1LocalPose(
		CubeRigV1Pose& pose,
		CubeRigNodeId id,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT4& rotation) {
		if (!CubeRigNodeIndexValid(id)) {
			return;
		}
		CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(id)];
		local.position = position;
		local.rotation = CubeRigNormalizeQuaternionOrIdentity(rotation);
		local.scale = { 1.0f, 1.0f, 1.0f };
		local.valid = true;
	}

	void RotateCubeRigV1LocalPose(CubeRigV1Pose& pose, CubeRigNodeId id, const DirectX::XMFLOAT4& deltaRotation) {
		if (!CubeRigNodeIndexValid(id)) {
			return;
		}
		CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(id)];
		if (!local.valid) {
			return;
		}
		local.rotation = CubeRigMultiplyQuaternions(local.rotation, deltaRotation);
	}

	void SetCubeRigV1WeaponSocketPose(
		CubeRigV1Pose& pose,
		const DirectX::XMFLOAT3& gripLocalPosition,
		const DirectX::XMFLOAT4& gripLocalRotation) {
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::WeaponGrip,
			gripLocalPosition,
			gripLocalRotation);
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::WeaponTip,
			{ 0.0f, kCubeRigV1WeaponBladeLength, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 1.0f });
	}

	void SetCubeRigV1ShieldSocketPose(
		CubeRigV1Pose& pose,
		const DirectX::XMFLOAT3& gripLocalPosition,
		const DirectX::XMFLOAT4& gripLocalRotation) {
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::ShieldGrip,
			gripLocalPosition,
			gripLocalRotation);
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::ShieldFront,
			{ 0.0f, 0.0f, kCubeRigV1ShieldFrontOffset },
			{ 0.0f, 0.0f, 0.0f, 1.0f });
	}

	void ApplyCubeRigV1TwoHandCarryPose(CubeRigV1Pose& pose) {
		// Carrying is a persistent full-body state rather than an item socket on one
		// wrist. Keep both forearms wrapped around the same centered load while the
		// source clip continues to provide hips, torso and leg motion.
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftClavicle,
			{ -0.30f, 0.15f, 0.05f },
			CubeRigQuaternionFromEuler(-0.08f, 0.04f, 0.08f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftShoulder,
			{ -0.18f, -0.03f, 0.06f },
			CubeRigQuaternionFromEuler(-0.58f, 0.05f, 0.24f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftElbow,
			{ -0.03f, -0.34f, 0.16f },
			CubeRigQuaternionFromEuler(-0.46f, -0.06f, -0.10f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftWrist,
			{ -0.04f, -0.28f, 0.18f },
			CubeRigQuaternionFromEuler(-0.14f, -0.08f, -0.04f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftHandSocket,
			{ 0.0f, -0.075f, 0.035f },
			CubeRigQuaternionFromEuler(0.0f, -0.05f, 0.0f));

		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightClavicle,
			{ 0.30f, 0.15f, 0.05f },
			CubeRigQuaternionFromEuler(-0.08f, -0.04f, -0.08f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightShoulder,
			{ 0.18f, -0.03f, 0.06f },
			CubeRigQuaternionFromEuler(-0.58f, -0.05f, -0.24f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightElbow,
			{ 0.03f, -0.34f, 0.16f },
			CubeRigQuaternionFromEuler(-0.46f, 0.06f, 0.10f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightWrist,
			{ 0.04f, -0.28f, 0.18f },
			CubeRigQuaternionFromEuler(-0.14f, 0.08f, 0.04f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightHandSocket,
			{ 0.0f, -0.075f, 0.035f },
			CubeRigQuaternionFromEuler(0.0f, 0.05f, 0.0f));
	}

	CubeRigV1PoseMode ResolveCubeRigV1PoseMode() {
		switch (DebugSetting_CubeRigV1PoseMode()) {
		case 1:
			return CubeRigV1PoseMode::SwordGuard;
		case 2:
			return CubeRigV1PoseMode::SlashPreview;
		case 0:
		default:
			return CubeRigV1PoseMode::Rest;
		}
	}

	const char* CubeRigV1PoseModeName(CubeRigV1PoseMode mode) {
		switch (mode) {
		case CubeRigV1PoseMode::SwordGuard:
			return "sword_guard";
		case CubeRigV1PoseMode::SlashPreview:
			return "slash_preview";
		case CubeRigV1PoseMode::Rest:
		default:
			return "rest";
		}
	}

	void ApplyCubeRigV1SwordGuardPose(CubeRigV1Pose& pose) {
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Hips, CubeRigQuaternionFromEuler(0.0f, -0.10f, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Spine, CubeRigQuaternionFromEuler(-0.04f, -0.08f, 0.02f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(-0.08f, -0.18f, 0.04f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Neck, CubeRigQuaternionFromEuler(0.04f, 0.10f, 0.0f));

		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightClavicle,
			{ 0.32f, 0.18f, 0.07f },
			CubeRigQuaternionFromEuler(-0.14f, -0.18f, -0.10f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightShoulder,
			{ 0.16f, -0.02f, 0.04f },
			CubeRigQuaternionFromEuler(-0.58f, -0.18f, -0.32f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightElbow,
			{ 0.04f, -0.32f, 0.18f },
			CubeRigQuaternionFromEuler(-0.36f, 0.20f, 0.18f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightWrist,
			{ 0.08f, -0.30f, 0.18f },
			CubeRigQuaternionFromEuler(-0.18f, 0.26f, 0.10f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightHandSocket,
			{ 0.04f, -0.08f, 0.05f },
			CubeRigQuaternionFromEuler(-0.06f, 0.08f, 0.0f));
		SetCubeRigV1WeaponSocketPose(
			pose,
			{ 0.035f, 0.02f, 0.11f },
			CubeRigQuaternionFromEuler(0.96f, -0.12f, -0.03f));

		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftClavicle,
			{ -0.32f, 0.17f, 0.07f },
			CubeRigQuaternionFromEuler(-0.08f, 0.10f, 0.10f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftShoulder,
			{ -0.16f, -0.03f, 0.04f },
			CubeRigQuaternionFromEuler(-0.40f, 0.16f, 0.28f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftElbow,
			{ -0.04f, -0.34f, 0.15f },
			CubeRigQuaternionFromEuler(-0.24f, -0.12f, -0.12f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftWrist,
			{ -0.06f, -0.30f, 0.16f },
			CubeRigQuaternionFromEuler(-0.12f, -0.18f, -0.06f));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftHandSocket,
			{ -0.03f, -0.08f, 0.04f },
			CubeRigQuaternionFromEuler(0.0f, -0.08f, 0.0f));
		SetCubeRigV1ShieldSocketPose(
			pose,
			{ -0.05f, 0.12f, 0.26f },
			CubeRigQuaternionFromEuler(0.96f, 0.56f, -1.58f));
	}

	void ApplyCubeRigV1ShieldGuardPose(CubeRigV1Pose& pose, float intensity);

	void ApplyCubeRigV1AuthoredSwordSlashPose(CubeRigV1Pose& pose, float progress, float weight, float heavyScale) {
		const float w = CubeRigClamp01(weight);
		if (w <= 0.001f) {
			return;
		}

		const float p = CubeRigClamp01(progress);
		const float windupIn = CubeRigSmoothStep(p / 0.22f);
		const float windupOut = 1.0f - CubeRigSmoothStep((p - 0.32f) / 0.16f);
		const float windup = windupIn * windupOut * w;
		const float sweep = CubeRigSmoothStep((p - 0.20f) / 0.42f);
		const float strike = CubeRigSmoothStep((p - 0.24f) / 0.18f) *
			(1.0f - CubeRigSmoothStep((p - 0.56f) / 0.18f)) * w;
		const float follow = CubeRigSmoothStep((p - 0.50f) / 0.24f) *
			(1.0f - CubeRigSmoothStep((p - 0.86f) / 0.18f)) * w;
		const float recover = CubeRigSmoothStep((p - 0.74f) / 0.24f) * w;
		const float arc = std::sin(CubeRigClamp01((p - 0.20f) / 0.44f) * 3.14159265f) * w;
		const float side = (0.46f - 0.92f * sweep) * w;
		const float reach = (0.22f + 0.16f * strike + 0.08f * follow - 0.04f * recover) * heavyScale;

		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Hips, CubeRigQuaternionFromEuler(-0.03f * strike, (-0.18f * windup + 0.28f * follow) * heavyScale, 0.04f * arc));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Spine, CubeRigQuaternionFromEuler((-0.04f * windup - 0.05f * strike) * heavyScale, (-0.22f * windup + 0.42f * follow) * heavyScale, 0.04f * arc));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler((-0.02f * windup - 0.09f * strike + 0.03f * recover) * heavyScale, (-0.28f * windup + 0.56f * follow) * heavyScale, 0.06f * arc));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Neck, CubeRigQuaternionFromEuler(0.03f * strike, (0.14f * windup - 0.24f * follow) * heavyScale, 0.0f));

		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightClavicle,
			{ 0.32f + 0.03f * windup, 0.18f, 0.08f + 0.08f * strike },
			CubeRigQuaternionFromEuler(0.04f * windup + 0.06f * strike, -0.16f * windup + 0.26f * follow, -0.12f - 0.08f * arc));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightShoulder,
			{ 0.17f + 0.03f * side, -0.01f + 0.02f * windup, 0.09f + reach * 0.22f },
			CubeRigQuaternionFromEuler((0.40f * windup + 0.16f * strike - 0.08f * recover) * heavyScale, -0.18f * windup + 0.38f * follow, -0.56f + 0.32f * sweep));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightElbow,
			{ 0.07f * side, -0.28f + 0.04f * windup, 0.20f + reach * 0.34f },
			CubeRigQuaternionFromEuler((0.28f * windup + 0.12f * strike) * heavyScale, 0.16f * strike - 0.08f * recover, 0.26f - 0.26f * sweep));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightWrist,
			{ 0.08f * side, -0.26f - 0.03f * recover, 0.24f + reach * 0.32f },
			CubeRigQuaternionFromEuler((0.16f * windup + 0.04f * strike) * heavyScale, 0.20f * strike + 0.14f * follow, 0.16f - 0.46f * sweep));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::RightHandSocket,
			{ 0.035f * side, -0.075f, 0.07f + 0.07f * strike },
			CubeRigQuaternionFromEuler(0.06f * strike, 0.08f * strike + 0.06f * follow, -0.08f * sweep));

		SetCubeRigV1WeaponSocketPose(
			pose,
			{ 0.040f * side, 0.01f + 0.020f * windup, 0.11f + 0.035f * strike + 0.025f * follow },
			CubeRigQuaternionFromEuler(0.90f + 0.08f * windup - 0.03f * recover, 0.54f - 1.08f * sweep, 0.20f + 0.30f * sweep + 0.04f * follow));
	}

	void ApplyCubeRigV1SlashPreviewPose(CubeRigV1Pose& pose) {
		ApplyCubeRigV1AuthoredSwordSlashPose(pose, 0.43f, 1.0f, 1.0f);
		ApplyCubeRigV1ShieldGuardPose(pose, 0.62f);
	}

	void ApplyCubeRigV1PoseMode(CubeRigV1Pose& pose, CubeRigV1PoseMode mode) {
		switch (mode) {
		case CubeRigV1PoseMode::SwordGuard:
			ApplyCubeRigV1SwordGuardPose(pose);
			break;
		case CubeRigV1PoseMode::SlashPreview:
			ApplyCubeRigV1SlashPreviewPose(pose);
			break;
		case CubeRigV1PoseMode::Rest:
		default:
			break;
		}
	}

	const CubeRigV1ModelNodePose* CubeRigV1ModelPoseForNode(const CubeRigV1Pose& pose, CubeRigNodeId id);

	void ApplyCubeRigV1ShieldGuardPose(CubeRigV1Pose& pose, float intensity) {
		const float t = CubeRigClamp01(intensity);
		if (t <= 0.001f) {
			return;
		}
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(-0.06f * t, -0.10f * t, 0.03f * t));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftClavicle,
			{ -0.31f, 0.17f, 0.06f },
			CubeRigQuaternionFromEuler(-0.10f * t, 0.08f * t, 0.10f * t));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftShoulder,
			{ -0.17f, -0.03f, 0.05f },
			CubeRigQuaternionFromEuler(-0.38f * t, 0.18f * t, 0.30f * t));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftElbow,
			{ -0.04f, -0.34f, 0.14f },
			CubeRigQuaternionFromEuler(-0.22f * t, -0.10f * t, -0.10f * t));
		SetCubeRigV1LocalPose(
			pose,
			CubeRigNodeId::LeftWrist,
			{ -0.06f, -0.30f, 0.15f },
			CubeRigQuaternionFromEuler(-0.12f * t, -0.16f * t, -0.04f * t));
		SetCubeRigV1ShieldSocketPose(
			pose,
			{ -0.05f, 0.12f, 0.25f },
			CubeRigQuaternionFromEuler(0.28f + 0.76f * t, 0.20f - 0.16f * t, -1.56f));
	}

	void ApplyCubeRigV1IdlePose(CubeRigV1Pose& pose, float elapsedSeconds, float weight) {
		const float t = CubeRigClamp01(weight);
		if (t <= 0.001f) {
			return;
		}
		const float breath = std::sin(elapsedSeconds * 2.4f);
		CubeRigV1LocalNodePose& hips = pose.local[CubeRigNodeIndex(CubeRigNodeId::Hips)];
		if (hips.valid) {
			hips.position.y += 0.018f * breath * t;
		}
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Spine, CubeRigQuaternionFromEuler(-0.015f * breath * t, 0.0f, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(-0.025f * breath * t, 0.012f * breath * t, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Head, CubeRigQuaternionFromEuler(0.012f * breath * t, 0.0f, 0.0f));
	}

	void ApplyCubeRigV1LocomotionPose(
		CubeRigV1Pose& pose,
		float speed,
		float phase,
		bool grounded) {
		const float locomotion = CubeRigClamp01(speed / 5.2f);
		if (locomotion <= 0.001f) {
			return;
		}
		const float stride = std::sin(phase);
		const float counter = std::sin(phase + 3.14159265f);
		const float chestStride = std::sin(phase - 0.12f);
		const float leftArmStride = std::sin(phase + 3.14159265f - 0.20f);
		const float rightArmStride = std::sin(phase - 0.16f);
		const float leftLift = (std::max)(0.0f, -stride);
		const float rightLift = (std::max)(0.0f, -counter);
		const float stepLift = (std::max)(leftLift, rightLift);
		const float groundedWeight = grounded ? 1.0f : 0.34f;
		CubeRigV1LocalNodePose& hips = pose.local[CubeRigNodeIndex(CubeRigNodeId::Hips)];
		if (hips.valid) {
			hips.position.y += 0.030f * stepLift * locomotion * groundedWeight;
		}
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Hips, CubeRigQuaternionFromEuler(0.0f, 0.0f, 0.035f * stride * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Spine, CubeRigQuaternionFromEuler(-0.035f * locomotion, 0.0f, -0.025f * chestStride * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(-0.055f * locomotion, 0.018f * chestStride * locomotion, -0.025f * chestStride * locomotion));

		const float leftHipPitch = 0.42f * stride * locomotion * groundedWeight;
		const float rightHipPitch = 0.42f * counter * locomotion * groundedWeight;
		const float leftKneePitch = (0.07f + 0.30f * leftLift) * locomotion * groundedWeight;
		const float rightKneePitch = (0.07f + 0.30f * rightLift) * locomotion * groundedWeight;
		const float leftStance = CubeRigSmoothStep((stride - 0.08f) / 0.92f) * groundedWeight;
		const float rightStance = CubeRigSmoothStep((counter - 0.08f) / 0.92f) * groundedWeight;
		const float leftAnklePitch = CubeRigLerp(-0.12f * stride * locomotion, -(leftHipPitch + leftKneePitch), leftStance);
		const float rightAnklePitch = CubeRigLerp(-0.12f * counter * locomotion, -(rightHipPitch + rightKneePitch), rightStance);
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftHip, CubeRigQuaternionFromEuler(leftHipPitch, 0.0f, 0.04f * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightHip, CubeRigQuaternionFromEuler(rightHipPitch, 0.0f, -0.04f * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftKnee, CubeRigQuaternionFromEuler(leftKneePitch, 0.0f, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightKnee, CubeRigQuaternionFromEuler(rightKneePitch, 0.0f, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftAnkle, CubeRigQuaternionFromEuler(leftAnklePitch, 0.0f, 0.0f));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightAnkle, CubeRigQuaternionFromEuler(rightAnklePitch, 0.0f, 0.0f));

		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftShoulder, CubeRigQuaternionFromEuler(-0.28f * leftArmStride * locomotion, 0.0f, 0.08f * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightShoulder, CubeRigQuaternionFromEuler(-0.24f * rightArmStride * locomotion, 0.0f, -0.08f * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftElbow, CubeRigQuaternionFromEuler(-0.08f * locomotion, 0.0f, -0.04f * locomotion));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightElbow, CubeRigQuaternionFromEuler(-0.06f * locomotion, 0.0f, 0.04f * locomotion));
	}

	void ApplyCubeRigV1LightAttackPose(CubeRigV1Pose& pose, const CubeRigV1RuntimePoseInput& input) {
		if (!CubeRigIsPlayerAttackAction(input.combatAction)) {
			return;
		}
		const float p = CubeRigSafeActionProgress(input);
		const float heavy = input.combatAction == EcsCombatActionId::Heavy ? 1.18f : 1.0f;
		ApplyCubeRigV1AuthoredSwordSlashPose(pose, p, 1.0f, heavy);
		ApplyCubeRigV1ShieldGuardPose(pose, 0.75f);
	}

	void ApplyCubeRigV1HitReactPose(CubeRigV1Pose& pose, const CubeRigV1RuntimePoseInput& input) {
		float weight = CubeRigClamp01(input.hitStunRemaining / 0.30f);
		if (input.combatAction == EcsCombatActionId::HitReact) {
			weight = (std::max)(weight, 1.0f - CubeRigSmoothStep(CubeRigSafeActionProgress(input)));
		}
		if (weight <= 0.001f) {
			return;
		}
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Hips, CubeRigQuaternionFromEuler(0.04f * weight, 0.10f * weight, -0.05f * weight));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(0.22f * weight, 0.16f * weight, -0.10f * weight));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Head, CubeRigQuaternionFromEuler(0.08f * weight, -0.08f * weight, 0.04f * weight));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftShoulder, CubeRigQuaternionFromEuler(0.12f * weight, -0.10f * weight, 0.18f * weight));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightShoulder, CubeRigQuaternionFromEuler(0.12f * weight, 0.10f * weight, -0.18f * weight));
	}

	void ApplyCubeRigV1DeathPose(CubeRigV1Pose& pose, const CubeRigV1RuntimePoseInput& input) {
		if (input.alive && input.combatAction != EcsCombatActionId::Dead) {
			return;
		}
		const float t = CubeRigSmoothStep(input.deathTimer > 0.0f ? input.deathTimer / 0.75f : CubeRigSafeActionProgress(input));
		CubeRigV1LocalNodePose& hips = pose.local[CubeRigNodeIndex(CubeRigNodeId::Hips)];
		if (hips.valid) {
			hips.position.y -= 0.38f * t;
			hips.position.z += 0.18f * t;
		}
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Hips, CubeRigQuaternionFromEuler(0.35f * t, 0.20f * t, -0.18f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Spine, CubeRigQuaternionFromEuler(0.48f * t, 0.12f * t, -0.18f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Chest, CubeRigQuaternionFromEuler(0.70f * t, 0.16f * t, -0.24f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::Head, CubeRigQuaternionFromEuler(0.22f * t, -0.10f * t, 0.10f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftHip, CubeRigQuaternionFromEuler(-0.35f * t, 0.0f, 0.12f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightHip, CubeRigQuaternionFromEuler(-0.20f * t, 0.0f, -0.10f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::LeftShoulder, CubeRigQuaternionFromEuler(0.32f * t, -0.08f * t, 0.32f * t));
		RotateCubeRigV1LocalPose(pose, CubeRigNodeId::RightShoulder, CubeRigQuaternionFromEuler(0.28f * t, 0.10f * t, -0.34f * t));
	}

	bool ValidateCubeRigV1RuntimeModelPose(const CubeRigV1Pose& pose) {
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			const CubeRigV1ModelNodePose* model = CubeRigV1ModelPoseForNode(pose, spec.id);
			if (!model ||
				!std::isfinite(model->position.x) ||
				!std::isfinite(model->position.y) ||
				!std::isfinite(model->position.z)) {
				std::printf("[CubeRigV1] Runtime pose invalid: missing/non-finite model position for %s\n", spec.name);
				return false;
			}
			// WeaponTip and ShieldFront are measurement sockets, not rendered body
			// joints. A valid authored attack can move the hand close to the old 4 m
			// body envelope and then extend WeaponTip another 1.46 m. Rejecting that
			// helper socket made the whole actor fall back to the legacy block rig for
			// several attack frames. Keep strict finite validation, but give attachment
			// probes an envelope that includes their declared authored reach.
			const float localBounds = spec.id == CubeRigNodeId::WeaponTip
				? 5.60f
				: spec.id == CubeRigNodeId::ShieldFront ? 4.40f : 4.0f;
			if (std::fabs(model->position.x) > localBounds ||
				std::fabs(model->position.y) > localBounds ||
				std::fabs(model->position.z) > localBounds) {
				std::printf("[CubeRigV1] Runtime pose invalid: %s escaped local bounds (%.2f, %.2f, %.2f)\n",
					spec.name,
					model->position.x,
					model->position.y,
					model->position.z);
				return false;
			}
		}
		return true;
	}

	void BlendCubeRigV1RuntimePose(
		CubeRigV1RuntimeAnimationState& state,
		const CubeRigV1Pose& targetPose,
		const CubeRigV1RuntimePoseInput& input,
		float deltaTime) {
		const CubeRigV1Pose frameStartPose = state.outputPose;
		const float transitionWeight = state.inertialDuration > 0.001f
			? CubeRigClamp01(state.inertialTimeRemaining / state.inertialDuration)
			: 0.0f;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (!CubeRigNodeIndexValid(spec.id)) {
				continue;
			}
			const size_t index = CubeRigNodeIndex(spec.id);
			const CubeRigV1LocalNodePose& target = targetPose.local[index];
			CubeRigV1LocalNodePose& output = state.outputPose.local[index];
			const CubeRigV1LocalNodePose& previous = state.previousOutputPose.local[index];
			if (!target.valid || !output.valid || !previous.valid) {
				output = target;
				continue;
			}

			float response = CubeRigNodeBlendResponse(spec.id, input);
			if (transitionWeight > 0.0f && CubeRigNodeUsesUpperBodyInertia(spec.id)) {
				response *= CubeRigLerp(0.62f, 1.0f, 1.0f - transitionWeight);
			}
			const float blend = CubeRigExponentialBlend(response, deltaTime);
			const float carry = CubeRigNodeUsesUpperBodyInertia(spec.id) ? transitionWeight * 0.34f : 0.0f;
			const auto carriedPosition = [&](float previousValue, float currentValue) -> float {
				const float delta = (std::max)(-0.10f, (std::min)(0.10f, currentValue - previousValue));
				return currentValue + delta * carry;
			};
			output.position.x = CubeRigLerp(carriedPosition(previous.position.x, output.position.x), target.position.x, blend);
			output.position.y = CubeRigLerp(carriedPosition(previous.position.y, output.position.y), target.position.y, blend);
			output.position.z = CubeRigLerp(carriedPosition(previous.position.z, output.position.z), target.position.z, blend);
			output.scale.x = CubeRigLerp(output.scale.x, target.scale.x, blend);
			output.scale.y = CubeRigLerp(output.scale.y, target.scale.y, blend);
			output.scale.z = CubeRigLerp(output.scale.z, target.scale.z, blend);
			const DirectX::XMFLOAT4 carriedRotation = carry > 0.001f
				? CubeRigSlerpShortest(previous.rotation, output.rotation, 1.0f + carry)
				: output.rotation;
			output.rotation = CubeRigSlerpShortest(carriedRotation, target.rotation, blend);
			output.valid = true;
		}
		state.previousOutputPose = frameStartPose;
		state.inertialTimeRemaining = (std::max)(0.0f, state.inertialTimeRemaining - deltaTime);
	}

	const char* CubeRigCombatActionName(EcsCombatActionId action) {
		switch (action) {
		case EcsCombatActionId::Light1: return "Light1";
		case EcsCombatActionId::Light2: return "Light2";
		case EcsCombatActionId::Light3: return "Light3";
		case EcsCombatActionId::Light4: return "Light4";
		case EcsCombatActionId::Heavy: return "Heavy";
		case EcsCombatActionId::SwordThrust: return "SwordThrust";
		case EcsCombatActionId::ShieldShove: return "ShieldShove";
		case EcsCombatActionId::Dodge: return "Dodge";
		case EcsCombatActionId::PlayerShoot: return "PlayerShoot";
		case EcsCombatActionId::EnemyAttack: return "EnemyAttack";
		case EcsCombatActionId::EnemySweep: return "EnemySweep";
		case EcsCombatActionId::EnemyPunch: return "EnemyPunch";
		case EcsCombatActionId::EnemyJumpAttack: return "EnemyJumpAttack";
		case EcsCombatActionId::EnemyDashSlash: return "EnemyDashSlash";
		case EcsCombatActionId::EnemyGroundSlam: return "EnemyGroundSlam";
		case EcsCombatActionId::EnemyWhirlwind: return "EnemyWhirlwind";
		case EcsCombatActionId::EnemyRetreatSlash: return "EnemyRetreatSlash";
		case EcsCombatActionId::EnemyShoot: return "EnemyShoot";
		case EcsCombatActionId::HitReact: return "HitReact";
		case EcsCombatActionId::Dead: return "Dead";
		default: return "None";
		}
	}

	struct CubeRigCombatClipBinding {
		std::string clipPath;
		float blendSeconds = 0.06f;
		float contactBegin = -1.0f;
		float contactEnd = -1.0f;
	};

	const CubeRigCombatClipBinding* FindCubeRigNamedClipBinding(
		CubeRigV2AnimationSet animationSet, const char* slot, bool shared = false) {
		// Share the existing authored-binding asset with the glTF lane. CubeRig
		// consumes only its own keys; action identity never comes from comboIndex.
		static std::unordered_map<std::string, CubeRigCombatClipBinding> bindings;
		static uint64_t loadedRevision = 0;
		const uint64_t revision = GetEcsAnimationClipBindingsRevision();
		if (loadedRevision != revision) {
		bindings = [] {
			std::unordered_map<std::string, CubeRigCombatClipBinding> result;
			const std::wstring configured = GetEnvironmentPath(L"DX12_ANIMATION_CLIP_BINDINGS");
			const std::wstring path = configured.empty() ? L"Res/Gameplay/AnimationClipBindings.txt" : configured;
			std::ifstream input(path.c_str());
			std::string line;
			while (std::getline(input, line)) {
				line.resize(line.find('#') == std::string::npos ? line.size() : line.find('#'));
				std::istringstream row(line);
				std::string command, key, token;
				row >> command >> key;
				if (command != "bind" || key.rfind("CubeRig.", 0) != 0) continue;
				CubeRigCombatClipBinding binding;
				bool hasContactBegin = false;
				bool hasContactEnd = false;
				while (row >> token) {
					if (token == "clip") row >> std::quoted(binding.clipPath);
					else if (token == "blend") row >> binding.blendSeconds;
					else if (token == "contactBegin") { hasContactBegin = true; row >> binding.contactBegin; }
					else if (token == "contactEnd") { hasContactEnd = true; row >> binding.contactEnd; }
					else { std::string ignored; row >> std::quoted(ignored); }
				}
				const CubeRigClipV2Asset* clip = binding.clipPath.empty() ? nullptr : GetCubeRigClipV2(binding.clipPath.c_str());
				const bool noContact = !hasContactBegin && !hasContactEnd;
				const bool validContact = clip && std::isfinite(binding.contactBegin) && std::isfinite(binding.contactEnd) &&
					hasContactBegin && hasContactEnd && binding.contactBegin >= 0.0f &&
					binding.contactEnd > binding.contactBegin && binding.contactEnd <= clip->duration;
				if (!clip || (!noContact && !validContact) || !std::isfinite(binding.blendSeconds) || binding.blendSeconds < 0.0f) {
					std::printf("[CubeRigCombatBinding] Rejected invalid clip/contact window: %s\n", key.c_str());
					continue;
				}
				if (!result.emplace(key, std::move(binding)).second) {
					std::printf("[CubeRigCombatBinding] Rejected duplicate key: %s\n", key.c_str());
					result.clear();
					return result;
				}
			}
			return result;
		}();
		loadedRevision = revision;
		}
		const char* setName = "SwordShield";
		switch (animationSet) {
		case CubeRigV2AnimationSet::GreatSword: setName = "GreatSword"; break;
		case CubeRigV2AnimationSet::Archer: setName = "Archer"; break;
		case CubeRigV2AnimationSet::Mage: setName = "Mage"; break;
		case CubeRigV2AnimationSet::Priest: setName = "Priest"; break;
		case CubeRigV2AnimationSet::HandAxe: setName = "HandAxe"; break;
		case CubeRigV2AnimationSet::Husk: setName = "Husk"; break;
		case CubeRigV2AnimationSet::FrostInvoker: setName = "FrostInvoker"; break;
		case CubeRigV2AnimationSet::ReedPriest: setName = "ReedPriest"; break;
		default: break;
		}
		const auto found = bindings.find(std::string("CubeRig.") + (shared ? "Shared" : setName) + "." + slot);
		return found != bindings.end() ? &found->second : nullptr;
	}

	const CubeRigCombatClipBinding* FindCubeRigCombatClipBinding(
		CubeRigV2AnimationSet animationSet, EcsCombatActionId action,
		EcsDodgeDirection8 dodgeDirection = EcsDodgeDirection8::Forward) {
		if (action == EcsCombatActionId::Dodge && isekai::character::UsesSharedDirectionalDodge(animationSet)) {
			if (const char* slot = isekai::character::CubeRigDirectionalDodgeSlot(dodgeDirection)) {
				if (const auto* authored = FindCubeRigNamedClipBinding(animationSet, slot)) return authored;
				if (const auto* shared = FindCubeRigNamedClipBinding(animationSet, slot, true)) return shared;
			}
		}
		return FindCubeRigNamedClipBinding(animationSet, CubeRigCombatActionName(action));
	}

	float CubeRigCombatClipTime(const CubeRigCombatClipBinding& binding, const CubeRigClipV2Asset& clip,
		EcsCombatActionId action, float progress, float time, float duration, float startup, float active) {
		const EcsCombatActionDebugDefinition definition = duration > 0.0f && startup >= 0.0f && active >= 0.0f
			? EcsCombatActionDebugDefinition{} : GetEcsCombatActionDefinition(action);
		const float resolvedDuration = duration > 0.0f ? duration : definition.duration;
		const float durationScale = definition.duration > 0.0f ? resolvedDuration / definition.duration : 1.0f;
		const float resolvedStartup = startup >= 0.0f ? startup : definition.startup * durationScale;
		const float resolvedActive = active >= 0.0f ? active : definition.active * durationScale;
		const float resolvedTime = time >= 0.0f ? time : CubeRigClamp01(progress) * resolvedDuration;
		return MapCombatActionTimeToClipTime(clip.duration, binding.contactBegin, binding.contactEnd,
			resolvedTime, resolvedDuration, resolvedStartup, resolvedActive);
	}

	EcsCombatActionId ResolveCubeRigV1RuntimeOverrideAction(const CubeRigV1RuntimePoseInput& input) {
		// Terminal states always win. In particular, do not depend on another
		// system keeping combatAction == Dead after health has already reached 0.
		if (!input.alive || input.combatAction == EcsCombatActionId::Dead) {
			return EcsCombatActionId::Dead;
		}
		if (input.hitStunRemaining > 0.001f || input.combatAction == EcsCombatActionId::HitReact) {
			return EcsCombatActionId::HitReact;
		}
		return input.combatAction;
	}

	bool BuildCubeRigV2RetargetedRuntimePose(
		CubeRigV1Pose& pose,
		const CubeRigV1RuntimePoseInput& input,
		float filteredSpeed,
		float gaitPhase,
		float hitReactionProgress) {
		const CubeRigClipV2Asset* idleClip = GetCubeRigClipV2(input.twoHandCarry
			? "Res/Gameplay/CubeRig/Clips/ambient/carry_case_stop.cuberigclip"
			: input.strategicTravel
			? kCubeRigV1StrategicIdleClipPath
			: "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle.cuberigclip");
		// Keep the player's pelvis, legs and weapon-bearing upper body in one authored
		// animation set. The archer walk carries a roughly 68-degree Hips yaw and
		// looked like diagonal locomotion even though gameplay velocity was correct.
		const CubeRigClipV2Asset* walkClip = GetCubeRigClipV2(input.twoHandCarry
			? "Res/Gameplay/CubeRig/Clips/ambient/carry_case_walk.cuberigclip"
			: input.strategicTravel
			? kCubeRigV1StrategicWalkClipPath
			: kCubeRigV1PlayerWalkClipPath);
		const CubeRigClipV2Asset* runClip = GetCubeRigClipV2(input.twoHandCarry
			? "Res/Gameplay/CubeRig/Clips/ambient/carry_case_walk.cuberigclip"
			: input.strategicTravel
			? kCubeRigV1StrategicWalkClipPath
			: kCubeRigV1PlayerRunClipPath);
		if (!idleClip || !walkClip || !runClip) {
			return false;
		}

		CubeRigV1Pose idlePose = {};
		CubeRigV1Pose walkPose = {};
		CubeRigV1Pose runPose = {};
		const float gaitNormalized = std::fmod((std::max)(0.0f, gaitPhase), 6.28318530f) / 6.28318530f;
		if (!SampleCubeRigClipV2Pose(*idleClip, input.elapsedSeconds, true, idlePose) ||
			!SampleCubeRigClipV2Pose(*walkClip, CubeRigClipV2LocomotionPhaseTime(*walkClip, gaitNormalized), true, walkPose) ||
			!SampleCubeRigClipV2Pose(*runClip, CubeRigClipV2LocomotionPhaseTime(*runClip, gaitNormalized), true, runPose)) {
			return false;
		}
		CubeRigV1Pose locomotionPose = {};
		const float runWeight = CubeRigClamp01((filteredSpeed - 1.65f) / 3.15f);
		BlendCubeRigV1LocalPoses(walkPose, runPose, runWeight, locomotionPose);
		CubeRigV1Pose layeredLocomotionPose = {};
		// These clips already contain the sword/shield arm motion. Retain only a small
		// idle overlay to stabilize the rigid hand sockets instead of replacing the
		// authored moving arms with the sideways combat-idle pose.
		const float movingStanceWeight = input.twoHandCarry || input.strategicTravel
			? 0.0f
			: CubeRigLerp(0.30f, 0.16f, runWeight);
		BlendCubeRigV1LocomotionStanceOverlay(
			locomotionPose,
			idlePose,
			movingStanceWeight,
			layeredLocomotionPose);
		StabilizeCubeRigV1LocomotionRoot(idlePose, 0.82f, layeredLocomotionPose);
		const float locomotionWeight = CubeRigClamp01(filteredSpeed / 0.85f) * (input.grounded ? 1.0f : 0.55f);
		BlendCubeRigV1LocalPoses(idlePose, layeredLocomotionPose, locomotionWeight, pose);
		StraightenCubeRigV1LocomotionFacing(locomotionWeight, pose);
		if (input.alive && !input.twoHandCarry && input.shieldGuard && input.combatAction == EcsCombatActionId::None) {
			if (const CubeRigClipV2Asset* blockClip = GetCubeRigClipV2(
				"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip")) {
				CubeRigV1Pose blockPose = {};
				if (SampleCubeRigClipV2Pose(*blockClip, input.elapsedSeconds, true, blockPose)) {
					CubeRigV1Pose bracedPose = {};
					BlendCubeRigV1UpperBodyOverlay(pose, blockPose, 1.0f, bracedPose);
					pose = bracedPose;
				}
			}
		}
		if (input.alive && !input.twoHandCarry && input.professionTechniquePose != 0 &&
			input.combatAction == EcsCombatActionId::None) {
			const char* professionClipPath = input.professionTechniquePose == 1
				? "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip"
				: input.professionTechniquePose == 2
				? "Res/Gameplay/CubeRig/Clips/archer/standing_idle_03_examine.cuberigclip"
				: "Res/Gameplay/CubeRig/Clips/ambient/carry_case_stop.cuberigclip";
			if (const CubeRigClipV2Asset* professionClip = GetCubeRigClipV2(professionClipPath)) {
				CubeRigV1Pose professionPose = {};
				const float sampleTime = input.professionTechniquePose == 1
					? input.elapsedSeconds
					: CubeRigClamp01(input.professionTechniqueProgress) * professionClip->duration;
				if (SampleCubeRigClipV2Pose(
					*professionClip,
					sampleTime,
					input.professionTechniquePose == 1,
					professionPose, input.professionTechniquePose == 1 ? CubeRigClipSampling::Playback::AuthoredCycle
						: CubeRigClipSampling::Playback::Once)) {
					CubeRigV1Pose licensedPose = {};
					BlendCubeRigV1UpperBodyOverlay(pose, professionPose, 1.0f, licensedPose);
					pose = licensedPose;
				}
			}
		}

		const EcsCombatActionId overrideAction = input.twoHandCarry
			? EcsCombatActionId::None
			: ResolveCubeRigV1RuntimeOverrideAction(input);
		const CubeRigCombatClipBinding* actionBinding = FindCubeRigCombatClipBinding(
			CubeRigV2AnimationSet::SwordShield, overrideAction, input.dodgeDirection);
		if (overrideAction != EcsCombatActionId::None && !actionBinding) return false;
		if (actionBinding) {
			const CubeRigClipV2Asset* actionClip = GetCubeRigClipV2(actionBinding->clipPath.c_str());
			if (!actionClip) {
				return false;
			}
			float normalizedActionTime = CubeRigSafeActionProgress(input);
			if (overrideAction == EcsCombatActionId::HitReact) {
				normalizedActionTime = CubeRigClamp01(hitReactionProgress);
			}
			if (overrideAction == EcsCombatActionId::Dead) {
				normalizedActionTime = actionClip->duration > 0.001f
					? CubeRigClamp01(input.deathTimer / actionClip->duration)
					: 1.0f;
			}
			const float sampleTime = overrideAction == EcsCombatActionId::Dead || overrideAction == EcsCombatActionId::HitReact
				? normalizedActionTime * actionClip->duration
				: CubeRigCombatClipTime(*actionBinding, *actionClip, overrideAction, normalizedActionTime,
					input.combatActionTime, input.combatActionDuration, input.combatActionStartup, input.combatActionActive);
			CubeRigV1Pose actionPose = {};
			if (!SampleCubeRigClipV2Pose(
				*actionClip,
				sampleTime,
				true,
				actionPose, CubeRigClipSampling::Playback::Once)) {
				return false;
			}
			pose = actionPose;
		}
		if (input.alive && input.twoHandCarry) {
			ApplyCubeRigV1TwoHandCarryPose(pose);
		}
		return true;
	}

	float CubeRigV1BootMinimumY(const CubeRigV1ModelNodePose* foot) {
		if (!foot || !foot->valid) {
			return 0.0f;
		}
		DirectX::XMFLOAT4X4 part = {};
		DirectX::XMStoreFloat4x4(
			&part,
			DirectX::XMMatrixScaling(0.22f, 0.12f, 0.32f) *
			DirectX::XMMatrixTranslation(0.0f, 0.0f, 0.08f) *
			DirectX::XMLoadFloat4x4(&foot->matrix));
		return part._42 - 0.5f * (
			std::fabs(part._12) + std::fabs(part._22) + std::fabs(part._32));
	}

	bool BuildCubeRigV1RuntimePose(
		CubeRigV1Pose& pose,
		const CubeRigV1RuntimePoseInput& input,
		float filteredSpeed,
		float gaitPhase,
		float hitReactionProgress) {
		if (!BuildCubeRigV2RetargetedRuntimePose(pose, input, filteredSpeed, gaitPhase, hitReactionProgress)) {
			BuildCubeRigV1RestLocalPose(pose);
			const float idleWeight = 1.0f - CubeRigClamp01(filteredSpeed / 1.2f);
			ApplyCubeRigV1IdlePose(pose, input.elapsedSeconds, idleWeight);
			ApplyCubeRigV1LocomotionPose(pose, filteredSpeed, gaitPhase, input.grounded);
			ApplyCubeRigV1ShieldGuardPose(pose, input.shieldGuard ? 1.0f : 0.34f);
			ApplyCubeRigV1LightAttackPose(pose, input);
			ApplyCubeRigV1HitReactPose(pose, input);
			ApplyCubeRigV1DeathPose(pose, input);
		}
		if (!EvaluateCubeRigV1ModelPose(pose)) {
			std::printf("[CubeRigV1] Runtime model pose evaluation failed.\n");
			return false;
		}
		if (input.alive && input.grounded) {
			const float leftBootMinY = CubeRigV1BootMinimumY(
				CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::LeftFootSocket));
			const float rightBootMinY = CubeRigV1BootMinimumY(
				CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::RightFootSocket));
			const float correction = -(std::min)(leftBootMinY, rightBootMinY);
			if (std::isfinite(correction) && std::fabs(correction) > 0.0001f) {
				CubeRigV1LocalNodePose& root = pose.local[CubeRigNodeIndex(CubeRigNodeId::Root)];
				root.position.y += (std::max)(-0.80f, (std::min)(0.80f, correction));
				for (CubeRigV1ModelNodePose& model : pose.model) {
					model = {};
				}
				if (!EvaluateCubeRigV1ModelPose(pose)) {
					std::printf("[CubeRigV1] Grounded pose re-evaluation failed.\n");
					return false;
				}
			}
		}
		return ValidateCubeRigV1RuntimeModelPose(pose);
	}


	const CubeRigV1ModelNodePose* CubeRigV1ModelPoseForNode(const CubeRigV1Pose& pose, CubeRigNodeId id) {
		if (!CubeRigNodeIndexValid(id)) {
			return nullptr;
		}
		const CubeRigV1ModelNodePose& model = pose.model[CubeRigNodeIndex(id)];
		return model.valid ? &model : nullptr;
	}

	bool ValidateCubeRigV1RestModelPose(const CubeRigV1Pose& pose) {
		bool valid = true;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			const CubeRigV1ModelNodePose* model = CubeRigV1ModelPoseForNode(pose, spec.id);
			if (!model) {
				std::printf("[CubeRigV1] Missing model pose for %s\n", spec.name);
				valid = false;
				continue;
			}
			if (!std::isfinite(model->position.x) ||
				!std::isfinite(model->position.y) ||
				!std::isfinite(model->position.z)) {
				std::printf("[CubeRigV1] Non-finite model position for %s\n", spec.name);
				valid = false;
			}
		}
		const CubeRigV1ModelNodePose* hips = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::Hips);
		const CubeRigV1ModelNodePose* chest = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::Chest);
		const CubeRigV1ModelNodePose* head = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::Head);
		const CubeRigV1ModelNodePose* leftFoot = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::LeftFootSocket);
		const CubeRigV1ModelNodePose* rightFoot = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::RightFootSocket);
		const CubeRigV1ModelNodePose* weaponGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::WeaponGrip);
		const CubeRigV1ModelNodePose* shieldGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::ShieldGrip);
		if (hips && chest && !(chest->position.y > hips->position.y)) {
			std::printf("[CubeRigV1] Rest pose invalid: Chest is not above Hips.\n");
			valid = false;
		}
		if (chest && head && !(head->position.y > chest->position.y)) {
			std::printf("[CubeRigV1] Rest pose invalid: Head is not above Chest.\n");
			valid = false;
		}
		if (leftFoot && rightFoot && std::fabs(leftFoot->position.y - rightFoot->position.y) > 0.03f) {
			std::printf("[CubeRigV1] Rest pose invalid: feet are not height-symmetric.\n");
			valid = false;
		}
		if (weaponGrip && shieldGrip && !(weaponGrip->position.x > shieldGrip->position.x)) {
			std::printf("[CubeRigV1] Rest pose invalid: weapon grip is not on the right side of shield grip.\n");
			valid = false;
		}
		return valid;
	}

	bool ValidateCubeRigV1AuthoredWeaponAndShieldPose(const CubeRigV1Pose& pose, CubeRigV1PoseMode mode) {
		const CubeRigV1ModelNodePose* chest = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::Chest);
		const CubeRigV1ModelNodePose* rightElbow = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::RightElbow);
		const CubeRigV1ModelNodePose* rightWrist = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::RightWrist);
		const CubeRigV1ModelNodePose* leftElbow = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::LeftElbow);
		const CubeRigV1ModelNodePose* leftWrist = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::LeftWrist);
		const CubeRigV1ModelNodePose* weaponGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::WeaponGrip);
		const CubeRigV1ModelNodePose* weaponTip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::WeaponTip);
		const CubeRigV1ModelNodePose* shieldGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::ShieldGrip);
		const CubeRigV1ModelNodePose* shieldFront = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::ShieldFront);
		if (!chest || !rightElbow || !rightWrist || !leftElbow || !leftWrist || !weaponGrip || !weaponTip || !shieldGrip || !shieldFront) {
			std::printf("[CubeRigV1] Authored pose invalid: missing key nodes for %s.\n", CubeRigV1PoseModeName(mode));
			return false;
		}

		bool valid = true;
		const DirectX::XMFLOAT3 up = { 0.0f, 1.0f, 0.0f };
		const DirectX::XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };
		const DirectX::XMFLOAT3 weaponVector = CubeRigSubtract3(weaponTip->position, weaponGrip->position);
		const DirectX::XMFLOAT3 shieldVector = CubeRigSubtract3(shieldFront->position, shieldGrip->position);
		const DirectX::XMFLOAT3 weaponDir = CubeRigNormalize3OrFallback(weaponVector, up);
		const DirectX::XMFLOAT3 shieldDir = CubeRigNormalize3OrFallback(shieldVector, forward);

		if (CubeRigLength3(weaponVector) < kCubeRigV1WeaponBladeLength * 0.80f) {
			std::printf("[CubeRigV1] %s invalid: weapon blade collapsed.\n", CubeRigV1PoseModeName(mode));
			valid = false;
		}
		if (CubeRigLength3(shieldVector) < kCubeRigV1ShieldFrontOffset * 0.70f) {
			std::printf("[CubeRigV1] %s invalid: shield front collapsed.\n", CubeRigV1PoseModeName(mode));
			valid = false;
		}

		switch (mode) {
		case CubeRigV1PoseMode::Rest:
			if (CubeRigDot3(weaponDir, up) < 0.88f) {
				std::printf("[CubeRigV1] rest invalid: weapon is not mostly upright.\n");
				valid = false;
			}
			if (CubeRigDot3(shieldDir, forward) < 0.85f) {
				std::printf("[CubeRigV1] rest invalid: shield is not facing forward.\n");
				valid = false;
			}
			break;
		case CubeRigV1PoseMode::SwordGuard:
			if (CubeRigDot3(weaponDir, forward) < 0.18f) {
				std::printf("[CubeRigV1] %s invalid: weapon is not clearly forward enough.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (CubeRigDot3(weaponDir, up) < 0.18f) {
				std::printf("[CubeRigV1] %s invalid: weapon is dropping toward the body.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (CubeRigDot3(shieldDir, forward) < 0.85f) {
				std::printf("[CubeRigV1] %s invalid: shield is not facing forward.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			break;
		case CubeRigV1PoseMode::SlashPreview:
			if (CubeRigDot3(weaponDir, forward) < 0.35f) {
				std::printf("[CubeRigV1] %s invalid: weapon is not clearly forward enough.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (weaponDir.y < -0.08f) {
				std::printf("[CubeRigV1] %s invalid: weapon is too downward-facing.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (CubeRigDot3(shieldDir, forward) < 0.85f) {
				std::printf("[CubeRigV1] %s invalid: shield is not facing forward.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			break;
		}

		switch (mode) {
		case CubeRigV1PoseMode::SwordGuard:
		case CubeRigV1PoseMode::SlashPreview:
			if (rightElbow->position.x < chest->position.x - 0.03f || rightWrist->position.x < chest->position.x - 0.05f) {
				std::printf("[CubeRigV1] %s invalid: right arm is too deep into the torso.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (leftElbow->position.x > chest->position.x + 0.03f || leftWrist->position.x > chest->position.x + 0.05f) {
				std::printf("[CubeRigV1] %s invalid: shield arm crossed too far through the torso.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			if (weaponTip->position.z <= weaponGrip->position.z + 0.02f) {
				std::printf("[CubeRigV1] %s invalid: weapon tip is not in front of the grip.\n", CubeRigV1PoseModeName(mode));
				valid = false;
			}
			break;
		case CubeRigV1PoseMode::Rest:
		default:
			break;
		}
		return valid;
	}

	bool BuildAndValidateCubeRigV1Pose(CubeRigV1Pose& pose, CubeRigV1PoseMode mode) {
		BuildCubeRigV1RestLocalPose(pose);
		ApplyCubeRigV1PoseMode(pose, mode);
		if (!EvaluateCubeRigV1ModelPose(pose)) {
			std::printf("[CubeRigV1] Model pose evaluation failed.\n");
			return false;
		}
		if (mode == CubeRigV1PoseMode::Rest) {
			return ValidateCubeRigV1RestModelPose(pose) && ValidateCubeRigV1AuthoredWeaponAndShieldPose(pose, mode);
		}
		return ValidateCubeRigV1RuntimeModelPose(pose) && ValidateCubeRigV1AuthoredWeaponAndShieldPose(pose, mode);
	}

	bool ValidateCubeRigV1Spec() {
		static bool sValidated = false;
		static bool sValid = true;
		if (sValidated) {
			return sValid;
		}
		sValidated = true;
		const size_t specCount = sizeof(kCubeRigV1NodeSpecs) / sizeof(kCubeRigV1NodeSpecs[0]);
		for (size_t i = 0; i < specCount; ++i) {
			const CubeRigNodeSpec& spec = kCubeRigV1NodeSpecs[i];
			if (spec.id == CubeRigNodeId::None) {
				std::printf("[CubeRigV1] Invalid None node at index %zu\n", i);
				sValid = false;
			}
			for (size_t j = i + 1; j < specCount; ++j) {
				if (spec.id == kCubeRigV1NodeSpecs[j].id) {
					std::printf("[CubeRigV1] Duplicate node id %s\n", spec.name);
					sValid = false;
				}
			}
			if (spec.id != CubeRigNodeId::Root && !FindCubeRigNodeSpec(spec.parent)) {
				std::printf("[CubeRigV1] Missing parent for %s\n", spec.name);
				sValid = false;
			}
			CubeRigNodeId cursor = spec.id;
			for (size_t guard = 0; guard <= specCount; ++guard) {
				const CubeRigNodeSpec* cursorSpec = FindCubeRigNodeSpec(cursor);
				if (!cursorSpec) {
					sValid = false;
					break;
				}
				if (cursorSpec->parent == CubeRigNodeId::None) {
					break;
				}
				cursor = cursorSpec->parent;
				if (cursor == spec.id) {
					std::printf("[CubeRigV1] Cycle detected at %s\n", spec.name);
					sValid = false;
					break;
				}
				if (guard == specCount) {
					std::printf("[CubeRigV1] Parent chain too deep at %s\n", spec.name);
					sValid = false;
				}
			}
		}
		return sValid;
	}

	void DumpCubeRigV1SpecOnce() {
		static bool sDumped = false;
		if (sDumped || !DebugSetting_CubeRigV1Dump()) {
			return;
		}
		sDumped = true;
		std::printf("[CubeRigV1] NodeSpec parent-child table\n");
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			std::printf(
				"  %s <- %s pos=(%.2f, %.2f, %.2f) len=%.2f\n",
				spec.name,
				CubeRigNodeName(spec.parent),
				spec.restLocalPosition.x,
				spec.restLocalPosition.y,
				spec.restLocalPosition.z,
				spec.segmentLength);
		}
		std::printf("[CubeRigV1] RenderBinding table\n");
		for (const CubeRigRenderBinding& binding : kCubeRigV1RenderBindings) {
			std::printf(
				"  %s parent=%s offset=(%.2f, %.2f, %.2f) scale=(%.2f, %.2f, %.2f)\n",
				binding.nameSuffix,
				CubeRigNodeName(binding.parentNode),
				binding.localOffset.x,
				binding.localOffset.y,
				binding.localOffset.z,
				binding.localScale.x,
				binding.localScale.y,
				binding.localScale.z);
		}
	}

	void DumpCubeRigV1ModelPoseOnce(const CubeRigV1Pose& pose, CubeRigV1PoseMode mode) {
		static bool sWasDumpEnabled = false;
		static size_t sLastModeIndex = 999u;
		const size_t modeIndex = static_cast<size_t>(mode);
		const bool dumpEnabled = DebugSetting_CubeRigV1Dump();
		if (!dumpEnabled) {
			sWasDumpEnabled = false;
			return;
		}
		if (sWasDumpEnabled && sLastModeIndex == modeIndex) {
			return;
		}
		sWasDumpEnabled = true;
		sLastModeIndex = modeIndex;
		const CubeRigNodeId keyNodes[] = {
			CubeRigNodeId::Root,
			CubeRigNodeId::Hips,
			CubeRigNodeId::Chest,
			CubeRigNodeId::Head,
			CubeRigNodeId::LeftHandSocket,
			CubeRigNodeId::RightHandSocket,
			CubeRigNodeId::LeftFootSocket,
			CubeRigNodeId::RightFootSocket,
			CubeRigNodeId::WeaponGrip,
			CubeRigNodeId::WeaponTip,
			CubeRigNodeId::ShieldGrip
		};
		std::printf("[CubeRigV1] %s model pose key nodes\n", CubeRigV1PoseModeName(mode));
		const CubeRigV1ModelNodePose* weaponGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::WeaponGrip);
		const CubeRigV1ModelNodePose* weaponTip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::WeaponTip);
		const CubeRigV1ModelNodePose* shieldGrip = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::ShieldGrip);
		const CubeRigV1ModelNodePose* shieldFront = CubeRigV1ModelPoseForNode(pose, CubeRigNodeId::ShieldFront);
		for (CubeRigNodeId id : keyNodes) {
			const CubeRigV1ModelNodePose* model = CubeRigV1ModelPoseForNode(pose, id);
			if (!model) {
				std::printf("  %s missing\n", CubeRigNodeName(id));
				continue;
			}
			std::printf(
				"  %s modelPos=(%.2f, %.2f, %.2f)\n",
				CubeRigNodeName(id),
				model->position.x,
				model->position.y,
				model->position.z);
		}
		if (weaponGrip && weaponTip) {
			const DirectX::XMFLOAT3 weaponDir = CubeRigNormalize3OrFallback(
				CubeRigSubtract3(weaponTip->position, weaponGrip->position),
				{ 0.0f, 1.0f, 0.0f });
			std::printf("  weaponDir=(%.2f, %.2f, %.2f)\n", weaponDir.x, weaponDir.y, weaponDir.z);
		}
		if (shieldGrip && shieldFront) {
			const DirectX::XMFLOAT3 shieldDir = CubeRigNormalize3OrFallback(
				CubeRigSubtract3(shieldFront->position, shieldGrip->position),
				{ 0.0f, 0.0f, 1.0f });
			std::printf("  shieldDir=(%.2f, %.2f, %.2f)\n", shieldDir.x, shieldDir.y, shieldDir.z);
		}
	}

	const CubeRigNodeSpec* FindCubeRigNodeSpecByName(const std::string& nodeName) {
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (nodeName == spec.name) {
				return &spec;
			}
		}
		return nullptr;
	}

	bool ApplyCubeRigV1PoseToEntityRecursive(
		EcsWorld& world,
		EcsEntity entity,
		const std::string& base,
		const CubeRigV1Pose& pose) {
		bool applied = false;
		const EcsNameComponent* name = world.GetName(entity);
		const std::string prefix = base + ".";
		if (name && name->name.compare(0, prefix.size(), prefix) == 0) {
			const std::string nodeName = name->name.substr(prefix.size());
			if (const CubeRigNodeSpec* spec = FindCubeRigNodeSpecByName(nodeName)) {
				if (CubeRigNodeIndexValid(spec->id)) {
					const CubeRigV1LocalNodePose& local = pose.local[CubeRigNodeIndex(spec->id)];
					if (local.valid) {
						if (EcsTransformComponent* transform = world.GetTransform(entity)) {
							transform->position = local.position;
							transform->rotationQuaternion = CubeRigNormalizeQuaternionOrIdentity(local.rotation);
							transform->rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
							transform->scale = local.scale;
							transform->useRotationQuaternion = true;
							world.MarkTransformDirty(entity);
							applied = true;
						}
					}
				}
			}
		}
		if (const EcsChildrenComponent* children = world.GetChildren(entity)) {
			for (const EcsEntity& child : children->children) {
				applied = ApplyCubeRigV1PoseToEntityRecursive(world, child, base, pose) || applied;
			}
		}
		return applied;
	}

	bool UseCubeRigV1InternalPoseForPlayer() {
		return GetEnvironmentFlag(L"DX12_CUBE_RIG_V1", true);
	}

	DirectX::XMFLOAT4 CubeRigV1ColorForBinding(const CubeRigRenderBinding& binding, const VoxelHumanoidPalette& colors) {
		const char* suffix = binding.nameSuffix ? binding.nameSuffix : "";
		switch (binding.renderPart) {
		case EcsVoxelRigPart::Body:
			return colors.tunic;
		case EcsVoxelRigPart::Head:
		case EcsVoxelRigPart::LeftHand:
		case EcsVoxelRigPart::RightHand:
		case EcsVoxelRigPart::LeftForeArm:
		case EcsVoxelRigPart::RightForeArm:
			return colors.skin;
		case EcsVoxelRigPart::Headwear:
			return colors.hair;
		case EcsVoxelRigPart::Backpack:
			return colors.pack;
		case EcsVoxelRigPart::LeftUpperArm:
		case EcsVoxelRigPart::RightUpperArm:
			return colors.sleeve;
		case EcsVoxelRigPart::LeftUpperLeg:
		case EcsVoxelRigPart::LeftLowerLeg:
		case EcsVoxelRigPart::RightUpperLeg:
		case EcsVoxelRigPart::RightLowerLeg:
			return colors.trousers;
		case EcsVoxelRigPart::LeftFoot:
		case EcsVoxelRigPart::RightFoot:
			return colors.boots;
		case EcsVoxelRigPart::Weapon:
			if (std::strstr(suffix, "Blade") || std::strstr(suffix, "Fuller") || std::strstr(suffix, "Tip")) {
				return { 0.78f, 0.86f, 0.92f, 1.0f };
			}
			if (std::strstr(suffix, "Guard") || std::strstr(suffix, "Pommel")) {
				return { 0.90f, 0.72f, 0.32f, 1.0f };
			}
			return { 0.28f, 0.17f, 0.10f, 1.0f };
		case EcsVoxelRigPart::Shield:
			if (std::strstr(suffix, "Core")) {
				return colors.accent;
			}
			if (std::strstr(suffix, "Rim") || std::strstr(suffix, "Boss")) {
				return { 0.82f, 0.72f, 0.42f, 1.0f };
			}
			return { 0.24f, 0.18f, 0.13f, 1.0f };
		case EcsVoxelRigPart::Accessory:
			if (std::strstr(suffix, "Pelvis")) {
				return colors.trousers;
			}
			return colors.sleeve;
		default:
			return colors.accent;
		}
	}

	EcsPrefabNodeDesc BuildCubeRigV1SkeletonNode(
		const std::string& base,
		const CubeRigNodeSpec& spec,
		const CubeRigV1Pose& pose) {
		EcsPrefabNodeDesc node = {};
		node.name = base + "." + spec.name;
		node.hasTransform = true;
		const CubeRigV1LocalNodePose* localPose = CubeRigNodeIndexValid(spec.id)
			? &pose.local[CubeRigNodeIndex(spec.id)]
			: nullptr;
		node.transform.position = localPose && localPose->valid ? localPose->position : spec.restLocalPosition;
		node.transform.scale = { 1.0f, 1.0f, 1.0f };
		node.transform.rotationQuaternion = localPose && localPose->valid ? localPose->rotation : spec.restLocalRotation;
		node.transform.useRotationQuaternion = true;
		node.hasVisibility = true;
		node.visibility.visible = false;
		node.hasTags = true;
		node.tags.mask = EcsBuiltInTags::Demo;
		node.hasLayer = true;
		node.layer.layer = 0;
		return node;
	}

	EcsPrefabNodeDesc BuildCubeRigV1RenderPart(
		const std::string& base,
		const CubeRigRenderBinding& binding,
		const VoxelHumanoidPalette& colors) {
		const std::string name = base + "." + (binding.nameSuffix ? binding.nameSuffix : "RenderPart");
		EcsPrefabNodeDesc part = BuildVoxelPlayerCubePart(
			name.c_str(),
			binding.localOffset,
			binding.localScale,
			CubeRigV1ColorForBinding(binding, colors),
			EcsVoxelRigPart::None,
			binding.roughness);
		part.transform.rotationQuaternion = binding.localRotation;
		part.transform.useRotationQuaternion = true;
		return part;
	}

	void AppendCubeRigV1RenderBindings(
		EcsPrefabNodeDesc& parent,
		const std::string& base,
		CubeRigNodeId parentNode,
		const VoxelHumanoidPalette& colors,
		bool includeLegacyEquipmentGeometry) {
		for (const CubeRigRenderBinding& binding : kCubeRigV1RenderBindings) {
			const bool legacyEquipment =
				binding.renderPart == EcsVoxelRigPart::Weapon ||
				binding.renderPart == EcsVoxelRigPart::Shield;
			if (binding.parentNode == parentNode && (includeLegacyEquipmentGeometry || !legacyEquipment)) {
				parent.children.push_back(BuildCubeRigV1RenderPart(base, binding, colors));
			}
		}
	}

	void AppendCubeRigV1Children(
		EcsPrefabNodeDesc& parent,
		const std::string& base,
		CubeRigNodeId parentNode,
		const VoxelHumanoidPalette& colors,
		const CubeRigV1Pose& pose,
		bool includeLegacyEquipmentGeometry) {
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (spec.parent != parentNode) {
				continue;
			}
			EcsPrefabNodeDesc child = BuildCubeRigV1SkeletonNode(base, spec, pose);
			AppendCubeRigV1RenderBindings(child, base, spec.id, colors, includeLegacyEquipmentGeometry);
			AppendCubeRigV1Children(child, base, spec.id, colors, pose, includeLegacyEquipmentGeometry);
			parent.children.push_back(child);
		}
	}

	void AppendCubeRigV1HumanoidRestPose(
		EcsPrefabNodeDesc& root,
		const char* prefix,
		const VoxelHumanoidPalette& colors,
		bool includeLegacyEquipmentGeometry) {
		const std::string base = prefix && prefix[0] ? prefix : "Voxel.CubeRigV1";
		if (!ValidateCubeRigV1Spec()) {
			std::printf("[CubeRigV1] Spec validation failed; rest pose was not appended.\n");
			return;
		}
		const CubeRigV1PoseMode poseMode = ResolveCubeRigV1PoseMode();
		CubeRigV1Pose pose = {};
		if (!BuildAndValidateCubeRigV1Pose(pose, poseMode)) {
			std::printf("[CubeRigV1] %s model pose validation failed; pose was not appended.\n", CubeRigV1PoseModeName(poseMode));
			return;
		}
		DumpCubeRigV1SpecOnce();
		DumpCubeRigV1ModelPoseOnce(pose, poseMode);
		AppendCubeRigV1RenderBindings(root, base, CubeRigNodeId::Root, colors, includeLegacyEquipmentGeometry);
		AppendCubeRigV1Children(root, base, CubeRigNodeId::Root, colors, pose, includeLegacyEquipmentGeometry);
	}

	void AppendVoxelArmRig(EcsPrefabNodeDesc& root, const std::string& base, bool leftSide, const VoxelHumanoidPalette& colors) {
		const float side = leftSide ? -1.0f : 1.0f;
		const char* sideName = leftSide ? "Left" : "Right";
		const EcsVoxelRigPart claviclePart = leftSide ? EcsVoxelRigPart::LeftClavicle : EcsVoxelRigPart::RightClavicle;
		const EcsVoxelRigPart shoulderPart = leftSide ? EcsVoxelRigPart::LeftUpperArm : EcsVoxelRigPart::RightUpperArm;
		const EcsVoxelRigPart elbowPart = leftSide ? EcsVoxelRigPart::LeftForeArm : EcsVoxelRigPart::RightForeArm;
		const EcsVoxelRigPart handPart = leftSide ? EcsVoxelRigPart::LeftHand : EcsVoxelRigPart::RightHand;
		EcsPrefabNodeDesc clavicle = BuildVoxelRigJoint(
			(base + "." + sideName + "Clavicle").c_str(),
			{ side * 0.31f, 1.42f, 0.01f },
			claviclePart,
			side * 0.87f);
		clavicle.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "ShoulderCap").c_str(),
			{ side * 0.08f, -0.03f, 0.0f },
			{ 0.20f, 0.16f, 0.20f },
			colors.sleeve));
		EcsPrefabNodeDesc shoulder = BuildVoxelRigJoint(
			(base + "." + sideName + "Shoulder").c_str(),
			{ side * 0.13f, -0.06f, -0.01f },
			shoulderPart,
			side * 1.13f);
		shoulder.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "UpperArm").c_str(),
			{ 0.0f, -0.21f, 0.0f },
			{ 0.18f, 0.42f, 0.18f },
			colors.sleeve));

		EcsPrefabNodeDesc elbow = BuildVoxelRigJoint(
			(base + "." + sideName + "Elbow").c_str(),
			{ 0.0f, -0.42f, 0.0f },
			elbowPart,
			side * 1.33f);
		elbow.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "ForeArm").c_str(),
			{ 0.0f, -0.19f, 0.0f },
			{ 0.18f, 0.38f, 0.18f },
			colors.skin));

		EcsPrefabNodeDesc wrist = BuildVoxelRigJoint(
			(base + "." + sideName + "Wrist").c_str(),
			{ 0.0f, -0.38f, 0.03f },
			handPart,
			side * 1.51f);
		wrist.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "HandSocket").c_str(),
			{ 0.0f, -0.08f, 0.0f },
			{ 0.20f, 0.16f, 0.16f },
			colors.skin));

		elbow.children.push_back(wrist);
		shoulder.children.push_back(elbow);
		clavicle.children.push_back(shoulder);
		root.children.push_back(clavicle);
	}

	void AppendVoxelArmRigToParent(EcsPrefabNodeDesc& parent, const std::string& base, bool leftSide, const VoxelHumanoidPalette& colors) {
		const float side = leftSide ? -1.0f : 1.0f;
		const char* sideName = leftSide ? "Left" : "Right";
		const EcsVoxelRigPart claviclePart = leftSide ? EcsVoxelRigPart::LeftClavicle : EcsVoxelRigPart::RightClavicle;
		const EcsVoxelRigPart shoulderPart = leftSide ? EcsVoxelRigPart::LeftUpperArm : EcsVoxelRigPart::RightUpperArm;
		const EcsVoxelRigPart elbowPart = leftSide ? EcsVoxelRigPart::LeftForeArm : EcsVoxelRigPart::RightForeArm;
		const EcsVoxelRigPart handPart = leftSide ? EcsVoxelRigPart::LeftHand : EcsVoxelRigPart::RightHand;
		EcsPrefabNodeDesc clavicle = BuildVoxelRigJoint(
			(base + "." + sideName + "Clavicle").c_str(),
			{ side * 0.31f, 0.26f, 0.01f },
			claviclePart,
			side * 0.87f);
		clavicle.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "ShoulderCap").c_str(),
			{ side * 0.08f, -0.03f, 0.0f },
			{ 0.20f, 0.16f, 0.20f },
			colors.sleeve));
		EcsPrefabNodeDesc shoulder = BuildVoxelRigJoint(
			(base + "." + sideName + "Shoulder").c_str(),
			{ side * 0.13f, -0.06f, -0.01f },
			shoulderPart,
			side * 1.13f);
		shoulder.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "UpperArm").c_str(),
			{ 0.0f, -0.21f, 0.0f },
			{ 0.18f, 0.42f, 0.18f },
			colors.sleeve));

		EcsPrefabNodeDesc elbow = BuildVoxelRigJoint(
			(base + "." + sideName + "Elbow").c_str(),
			{ 0.0f, -0.42f, 0.0f },
			elbowPart,
			side * 1.33f);
		elbow.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "ForeArm").c_str(),
			{ 0.0f, -0.19f, 0.0f },
			{ 0.18f, 0.38f, 0.18f },
			colors.skin));

		EcsPrefabNodeDesc wrist = BuildVoxelRigJoint(
			(base + "." + sideName + "Wrist").c_str(),
			{ 0.0f, -0.38f, 0.03f },
			handPart,
			side * 1.51f);
		wrist.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "HandSocket").c_str(),
			{ 0.0f, -0.08f, 0.0f },
			{ 0.20f, 0.16f, 0.16f },
			colors.skin));

		elbow.children.push_back(wrist);
		shoulder.children.push_back(elbow);
		clavicle.children.push_back(shoulder);
		parent.children.push_back(clavicle);
	}

	EcsPrefabNodeDesc* FindPrefabNodeByName(EcsPrefabNodeDesc& node, const std::string& name) {
		if (node.name == name) {
			return &node;
		}
		for (EcsPrefabNodeDesc& child : node.children) {
			if (EcsPrefabNodeDesc* found = FindPrefabNodeByName(child, name)) {
				return found;
			}
		}
		return nullptr;
	}

	EcsPrefabNodeDesc BuildVoxelShieldRig(const std::string& base, const VoxelHumanoidPalette& colors) {
		EcsPrefabNodeDesc shield = BuildVoxelPlayerCubePart(
			(base + ".Shield").c_str(),
			{ -0.12f, -0.08f, 0.26f },
			{ 0.42f, 0.62f, 0.12f },
			{ 0.24f, 0.18f, 0.13f, 1.0f },
			EcsVoxelRigPart::Shield,
			0.78f);
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldCore").c_str(),
			{ 0.00f, 0.00f, 0.08f },
			{ 0.32f, 0.50f, 0.08f },
			colors.accent,
			EcsVoxelRigPart::None,
			0.82f));
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldTopRim").c_str(),
			{ 0.00f, 0.28f, 0.13f },
			{ 0.48f, 0.08f, 0.08f },
			{ 0.82f, 0.72f, 0.42f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldBottomRim").c_str(),
			{ 0.00f, -0.28f, 0.13f },
			{ 0.48f, 0.08f, 0.08f },
			{ 0.82f, 0.72f, 0.42f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldLeftRim").c_str(),
			{ -0.22f, 0.00f, 0.13f },
			{ 0.08f, 0.58f, 0.08f },
			{ 0.82f, 0.72f, 0.42f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldRightRim").c_str(),
			{ 0.22f, 0.00f, 0.13f },
			{ 0.08f, 0.58f, 0.08f },
			{ 0.82f, 0.72f, 0.42f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		shield.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".ShieldBoss").c_str(),
			{ 0.00f, 0.00f, 0.18f },
			{ 0.16f, 0.16f, 0.08f },
			{ 0.92f, 0.82f, 0.52f, 1.0f },
			EcsVoxelRigPart::None,
			0.70f));
		return shield;
	}

	EcsPrefabNodeDesc BuildVoxelSwordRig(const std::string& base) {
		EcsPrefabNodeDesc swordGrip = BuildVoxelPlayerCubePart(
			(base + ".SwordGrip").c_str(),
			{ 0.08f, -0.10f, 0.16f },
			{ 0.16f, 0.28f, 0.16f },
			{ 0.28f, 0.17f, 0.10f, 1.0f },
			EcsVoxelRigPart::Weapon,
			0.82f);
		swordGrip.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".SwordPommel").c_str(),
			{ 0.00f, -0.24f, 0.00f },
			{ 0.22f, 0.12f, 0.22f },
			{ 0.82f, 0.72f, 0.42f, 1.0f },
			EcsVoxelRigPart::None,
			0.80f));
		swordGrip.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".SwordGuard").c_str(),
			{ 0.00f, 0.18f, 0.00f },
			{ 0.62f, 0.10f, 0.16f },
			{ 0.90f, 0.72f, 0.32f, 1.0f },
			EcsVoxelRigPart::None,
			0.80f));
		swordGrip.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".SwordBlade").c_str(),
			{ 0.00f, 0.82f, 0.00f },
			{ 0.30f, 1.12f, 0.12f },
			{ 0.78f, 0.86f, 0.92f, 1.0f },
			EcsVoxelRigPart::None,
			0.76f));
		swordGrip.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".SwordFuller").c_str(),
			{ 0.00f, 0.82f, 0.08f },
			{ 0.10f, 1.02f, 0.04f },
			{ 0.90f, 0.96f, 1.0f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		swordGrip.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".SwordTip").c_str(),
			{ 0.00f, 1.44f, 0.00f },
			{ 0.22f, 0.22f, 0.10f },
			{ 0.90f, 0.96f, 1.0f, 1.0f },
			EcsVoxelRigPart::None,
			0.72f));
		return swordGrip;
	}

	void AttachVoxelSwordToRightWrist(EcsPrefabNodeDesc& root, const std::string& base, const std::string& itemBase) {
		if (EcsPrefabNodeDesc* rightWrist = FindPrefabNodeByName(root, base + ".RightWrist")) {
			rightWrist->children.push_back(BuildVoxelSwordRig(itemBase));
			return;
		}
		root.children.push_back(BuildVoxelSwordRig(itemBase));
	}

	void AttachVoxelShieldToLeftWrist(EcsPrefabNodeDesc& root, const std::string& base, const VoxelHumanoidPalette& colors, const std::string& itemBase) {
		if (EcsPrefabNodeDesc* leftWrist = FindPrefabNodeByName(root, base + ".LeftWrist")) {
			leftWrist->children.push_back(BuildVoxelShieldRig(itemBase, colors));
			return;
		}
		EcsPrefabNodeDesc fallback = BuildVoxelShieldRig(itemBase, colors);
		fallback.transform.position = { -0.62f, 1.02f, 0.18f };
		root.children.push_back(fallback);
	}

	void AppendVoxelLegRig(EcsPrefabNodeDesc& root, const std::string& base, bool leftSide, const VoxelHumanoidPalette& colors) {
		const float side = leftSide ? -1.0f : 1.0f;
		const char* sideName = leftSide ? "Left" : "Right";
		const EcsVoxelRigPart hipPart = leftSide ? EcsVoxelRigPart::LeftUpperLeg : EcsVoxelRigPart::RightUpperLeg;
		const EcsVoxelRigPart kneePart = leftSide ? EcsVoxelRigPart::LeftLowerLeg : EcsVoxelRigPart::RightLowerLeg;
		const EcsVoxelRigPart footPart = leftSide ? EcsVoxelRigPart::LeftFoot : EcsVoxelRigPart::RightFoot;
		EcsPrefabNodeDesc hip = BuildVoxelRigJoint(
			(base + "." + sideName + "Hip").c_str(),
			{ side * 0.16f, 0.98f, 0.0f },
			hipPart,
			side * 0.71f);
		hip.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "UpperLeg").c_str(),
			{ 0.0f, -0.22f, 0.0f },
			{ 0.20f, 0.45f, 0.20f },
			colors.trousers));

		EcsPrefabNodeDesc knee = BuildVoxelRigJoint(
			(base + "." + sideName + "Knee").c_str(),
			{ 0.0f, -0.45f, 0.0f },
			kneePart,
			side * 0.93f);
		knee.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "LowerLeg").c_str(),
			{ 0.0f, -0.21f, 0.0f },
			{ 0.20f, 0.42f, 0.20f },
			colors.trousers));

		EcsPrefabNodeDesc ankle = BuildVoxelRigJoint(
			(base + "." + sideName + "Ankle").c_str(),
			{ 0.0f, -0.42f, 0.08f },
			footPart,
			side * 1.07f);
		ankle.children.push_back(BuildVoxelSegmentCube(
			(base + "." + sideName + "Foot").c_str(),
			{ 0.0f, -0.07f, 0.07f },
			{ 0.24f, 0.14f, 0.34f },
			colors.boots));

		knee.children.push_back(ankle);
		hip.children.push_back(knee);
		root.children.push_back(hip);
	}

	void AppendVoxelHumanoidParts(EcsPrefabNodeDesc& root, const char* prefix, const VoxelHumanoidPalette& colors) {
		std::string base = prefix && prefix[0] ? prefix : "Voxel.Humanoid";
		EcsPrefabNodeDesc hips = BuildVoxelRigJoint(
			(base + ".Hips").c_str(),
			{ 0.0f, 1.00f, 0.0f },
			EcsVoxelRigPart::Hips,
			0.31f);
		EcsPrefabNodeDesc spine = BuildVoxelRigJoint(
			(base + ".Spine").c_str(),
			{ 0.0f, 0.20f, 0.0f },
			EcsVoxelRigPart::Spine,
			0.43f);
		EcsPrefabNodeDesc chest = BuildVoxelRigJoint(
			(base + ".Chest").c_str(),
			{ 0.0f, 0.22f, 0.0f },
			EcsVoxelRigPart::Chest,
			0.59f);
		chest.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".Body").c_str(),
			{ 0.0f, -0.06f, 0.0f },
			{ 0.55f, 0.75f, 0.35f },
			colors.tunic,
			EcsVoxelRigPart::Body));
		chest.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".Head").c_str(),
			{ 0.0f, 0.47f, 0.0f },
			{ 0.45f, 0.45f, 0.45f },
			colors.skin,
			EcsVoxelRigPart::Head));
		chest.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".HairCap").c_str(),
			{ 0.0f, 0.72f, -0.02f },
			{ 0.48f, 0.10f, 0.48f },
			colors.hair,
			EcsVoxelRigPart::Headwear));
		chest.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".Backpack").c_str(),
			{ 0.0f, -0.03f, -0.25f },
			{ 0.40f, 0.52f, 0.16f },
			colors.pack,
			EcsVoxelRigPart::Backpack));

		AppendVoxelArmRigToParent(chest, base, true, colors);
		AppendVoxelArmRigToParent(chest, base, false, colors);
		spine.children.push_back(chest);
		hips.children.push_back(spine);
		root.children.push_back(hips);
		AppendVoxelLegRig(root, base, true, colors);
		AppendVoxelLegRig(root, base, false, colors);
	}

	void AppendVoxelSandboxPlayerParts(EcsPrefabNodeDesc& root) {
		VoxelHumanoidPalette colors = {};
		// A contact indicator must not inherit the animated actor's transform.
		// The strategic renderer already draws its own world-plane marker.
		if (UseCubeRigV1InternalPoseForPlayer()) {
			// The equipment system owns visible weapons and shields. Keep the CubeRig
			// sockets in the hierarchy for animation, but never instantiate its old
			// rest-pose equipment geometry on the player as a second visible copy.
			AppendCubeRigV1HumanoidRestPose(root, "Player.Sandbox.CubeRig", colors, false);
		}
		else {
			AppendVoxelHumanoidParts(root, "Player.Sandbox.CubeRig", colors);
			AttachVoxelSwordToRightWrist(root, "Player.Sandbox.CubeRig", "Player.Sandbox.CubeRig.Weapon");
			AttachVoxelShieldToLeftWrist(root, "Player.Sandbox.CubeRig", colors, "Player.Sandbox.CubeRig.Weapon");
		}

		// FUN-021: a centered, chest-height relief crate stays parented to the player.
		// Visibility is runtime-controlled; keeping all parts under the player root makes
		// the load follow turns and locomotion without a drifting world-space socket.
		auto appendHiddenCarryPart = [&root](const char* name, const DirectX::XMFLOAT3& position,
			const DirectX::XMFLOAT3& scale, const DirectX::XMFLOAT4& color, float roughness) {
			EcsPrefabNodeDesc part = BuildVoxelPlayerCubePart(name, position, scale, color, EcsVoxelRigPart::None, roughness);
			part.visibility.visible = false;
			part.primitiveRenderable.visible = false;
			root.children.push_back(std::move(part));
		};
		appendHiddenCarryPart("Player.Sandbox.ReliefCrate.Body", { 0.0f, 1.27f, 0.49f }, { 0.86f, 0.44f, 0.42f }, { 0.50f, 0.29f, 0.12f, 1.0f }, 0.90f);
		appendHiddenCarryPart("Player.Sandbox.ReliefCrate.Lid", { 0.0f, 1.52f, 0.49f }, { 0.93f, 0.10f, 0.46f }, { 0.64f, 0.40f, 0.18f, 1.0f }, 0.86f);
		appendHiddenCarryPart("Player.Sandbox.ReliefCrate.BandLeft", { -0.29f, 1.28f, 0.51f }, { 0.08f, 0.54f, 0.47f }, { 0.80f, 0.70f, 0.42f, 1.0f }, 0.76f);
		appendHiddenCarryPart("Player.Sandbox.ReliefCrate.BandRight", { 0.29f, 1.28f, 0.51f }, { 0.08f, 0.54f, 0.47f }, { 0.80f, 0.70f, 0.42f, 1.0f }, 0.76f);
		appendHiddenCarryPart("Player.Sandbox.ReliefCrate.Seal", { 0.0f, 1.31f, 0.73f }, { 0.18f, 0.18f, 0.04f }, { 0.74f, 0.14f, 0.10f, 1.0f }, 0.70f);
	}

	VoxelHumanoidPalette VoxelActorPalette(GameplayVoxelActorRole role) {
		VoxelHumanoidPalette colors = {};
		switch (role) {
		case GameplayVoxelActorRole::Merchant:
			colors.tunic = { 0.92f, 0.58f, 0.22f, 1.0f };
			colors.sleeve = { 0.72f, 0.38f, 0.16f, 1.0f };
			colors.trousers = { 0.30f, 0.20f, 0.12f, 1.0f };
			colors.pack = { 0.80f, 0.64f, 0.22f, 1.0f };
			colors.accent = { 0.98f, 0.86f, 0.42f, 1.0f };
			break;
		case GameplayVoxelActorRole::Guard:
			colors.tunic = { 0.20f, 0.34f, 0.76f, 1.0f };
			colors.sleeve = { 0.14f, 0.24f, 0.56f, 1.0f };
			colors.trousers = { 0.16f, 0.18f, 0.26f, 1.0f };
			colors.pack = { 0.38f, 0.40f, 0.46f, 1.0f };
			colors.accent = { 0.62f, 0.68f, 0.78f, 1.0f };
			break;
		case GameplayVoxelActorRole::Adventurer:
			colors.tunic = { 0.38f, 0.30f, 0.64f, 1.0f };
			colors.sleeve = { 0.30f, 0.22f, 0.48f, 1.0f };
			colors.trousers = { 0.20f, 0.26f, 0.34f, 1.0f };
			colors.pack = { 0.34f, 0.20f, 0.12f, 1.0f };
			colors.accent = { 0.72f, 0.76f, 0.90f, 1.0f };
			break;
		case GameplayVoxelActorRole::Bandit:
			colors.skin = { 0.72f, 0.52f, 0.40f, 1.0f };
			colors.tunic = { 0.55f, 0.18f, 0.14f, 1.0f };
			colors.sleeve = { 0.36f, 0.12f, 0.10f, 1.0f };
			colors.trousers = { 0.16f, 0.15f, 0.14f, 1.0f };
			colors.hair = { 0.05f, 0.04f, 0.04f, 1.0f };
			colors.pack = { 0.18f, 0.12f, 0.10f, 1.0f };
			colors.accent = { 0.95f, 0.26f, 0.16f, 1.0f };
			break;
		case GameplayVoxelActorRole::GoblinPlaceholder:
			colors.skin = { 0.36f, 0.86f, 0.28f, 1.0f };
			colors.tunic = { 0.18f, 0.42f, 0.16f, 1.0f };
			colors.sleeve = { 0.22f, 0.62f, 0.20f, 1.0f };
			colors.trousers = { 0.12f, 0.24f, 0.12f, 1.0f };
			colors.boots = { 0.08f, 0.14f, 0.08f, 1.0f };
			colors.hair = { 0.08f, 0.20f, 0.06f, 1.0f };
			colors.pack = { 0.14f, 0.20f, 0.09f, 1.0f };
			colors.accent = { 0.62f, 1.0f, 0.34f, 1.0f };
			break;
	case GameplayVoxelActorRole::Slime:
			colors.skin = { 0.30f, 0.88f, 0.64f, 1.0f };
			colors.tunic = { 0.26f, 0.78f, 0.56f, 1.0f };
			colors.sleeve = { 0.20f, 0.68f, 0.48f, 1.0f };
			colors.trousers = { 0.18f, 0.54f, 0.42f, 1.0f };
			colors.boots = { 0.16f, 0.42f, 0.34f, 1.0f };
			colors.hair = { 0.50f, 0.96f, 0.78f, 1.0f };
			colors.pack = { 0.18f, 0.54f, 0.42f, 1.0f };
			colors.accent = { 0.64f, 1.0f, 0.82f, 1.0f };
			break;
		case GameplayVoxelActorRole::Creature:
			colors.skin = { 0.58f, 0.72f, 0.68f, 1.0f };
			colors.tunic = { 0.34f, 0.56f, 0.50f, 1.0f };
			colors.sleeve = { 0.24f, 0.42f, 0.38f, 1.0f };
			colors.trousers = { 0.20f, 0.31f, 0.29f, 1.0f };
			colors.boots = { 0.16f, 0.23f, 0.22f, 1.0f };
			colors.hair = { 0.74f, 0.86f, 0.80f, 1.0f };
			colors.pack = { 0.42f, 0.26f, 0.16f, 1.0f };
			colors.accent = { 0.38f, 0.88f, 0.76f, 1.0f };
			break;
		case GameplayVoxelActorRole::Villager:
		default:
			colors.tunic = { 0.25f, 0.55f, 0.38f, 1.0f };
			colors.sleeve = { 0.20f, 0.42f, 0.30f, 1.0f };
			colors.trousers = { 0.22f, 0.26f, 0.22f, 1.0f };
			colors.pack = { 0.30f, 0.22f, 0.12f, 1.0f };
			colors.accent = { 0.62f, 0.76f, 0.46f, 1.0f };
			break;
		}
		return colors;
	}

	void AppendVoxelCreatureParts(EcsPrefabNodeDesc& root, const std::string& base,
		const VoxelHumanoidPalette& colors) {
		auto addPart = [&root, &base](const char* suffix, const DirectX::XMFLOAT3& position,
			const DirectX::XMFLOAT3& scale, const DirectX::XMFLOAT4& color,
			const DirectX::XMFLOAT3& rotation = {}, PrimitiveMeshKind kind = PrimitiveMeshKind::Cube) {
			EcsPrefabNodeDesc part = BuildVoxelPlayerCubePart(
				(base + suffix).c_str(), position, scale, color, EcsVoxelRigPart::None, 0.82f);
			part.primitiveRenderable.kind = kind;
			part.transform.rotationEulerRadians = rotation;
			root.children.push_back(std::move(part));
		};
		// Shared Moonhorn anatomy. Paws and face stay on the established anchors;
		// one continuous barrel replaces the overlapping body and chest boxes.
		addPart(".Creature.Body", { 0.0f, 0.92f, 0.05f }, { 0.82f, 0.76f, 1.51f }, colors.skin, {}, PrimitiveMeshKind::CharacterTunic);
		addPart(".Creature.Neck", { 0.0f, 1.25f, 0.68f }, { 0.48f, 0.54f, 0.42f }, colors.skin, { -0.18f, 0.0f, 0.0f });
		addPart(".Creature.Head", { 0.0f, 1.48f, 0.94f }, { 0.64f, 0.56f, 0.62f }, colors.skin);
		addPart(".Creature.Muzzle", { 0.0f, 1.37f, 1.26f }, { 0.45f, 0.25f, 0.37f }, colors.sleeve, {}, PrimitiveMeshKind::CharacterMuzzle);
		constexpr DirectX::XMFLOAT3 faceNormal{ 1.57079633f, 0.f, 0.f };
		addPart(".Creature.Nose", { 0.0f, 1.395f, 1.446f }, { 0.23f, 1.f, 0.08f }, colors.trousers, faceNormal, PrimitiveMeshKind::Plane);
		addPart(".Creature.EyeLeft", { -0.20f, 1.57f, 1.251f }, { 0.08f, 1.f, 0.087f }, { 0.06f, 0.10f, 0.09f, 1.0f }, faceNormal, PrimitiveMeshKind::Plane);
		addPart(".Creature.EyeRight", { 0.20f, 1.57f, 1.251f }, { 0.08f, 1.f, 0.087f }, { 0.06f, 0.10f, 0.09f, 1.0f }, faceNormal, PrimitiveMeshKind::Plane);
		addPart(".Creature.EarLeft", { -0.31f, 1.66f, 0.94f }, { 0.20f, 0.29f, 0.14f }, colors.hair, { 0.05f, 0.0f, -0.42f }, PrimitiveMeshKind::CharacterCrest);
		addPart(".Creature.EarRight", { 0.31f, 1.66f, 0.94f }, { 0.20f, 0.29f, 0.14f }, colors.hair, { 0.05f, 0.0f, 0.42f }, PrimitiveMeshKind::CharacterCrest);
		addPart(".Creature.HornLeft", { -0.19f, 1.82f, 0.90f }, { 0.16f, 0.43f, 0.18f }, colors.accent, { -0.20f, 0.0f, 0.19f }, PrimitiveMeshKind::CharacterCrest);
		addPart(".Creature.HornRight", { 0.19f, 1.82f, 0.90f }, { 0.16f, 0.43f, 0.18f }, colors.accent, { -0.20f, 0.0f, -0.19f }, PrimitiveMeshKind::CharacterCrest);
		const DirectX::XMFLOAT3 legScale = { 0.24f, 0.68f, 0.28f };
		const DirectX::XMFLOAT3 hoofScale = { 0.30f, 0.18f, 0.38f };
		for (int side = -1; side <= 1; side += 2) {
			for (int front = -1; front <= 1; front += 2) {
				const std::string id = std::string(side < 0 ? ".Creature.Left" : ".Creature.Right") +
					(front > 0 ? "Front" : "Rear");
				addPart(id.c_str(), { 0.29f * side, 0.50f, 0.42f * front }, legScale, colors.trousers, {}, PrimitiveMeshKind::CharacterLimb);
				addPart((id + "Hoof").c_str(), { 0.29f * side, 0.12f, 0.46f * front + 0.06f }, hoofScale, colors.boots, {}, PrimitiveMeshKind::CharacterBoot);
			}
		}
		addPart(".Creature.TailBase", { 0.0f, 0.97f, -0.76f }, { 0.20f, 0.23f, 0.42f }, colors.skin, { 0.45f, 0.0f, 0.0f });
		addPart(".Creature.TailTip", { 0.0f, 1.065f, -0.96f }, { 0.24f, 0.25f, 0.25f }, colors.hair, {}, PrimitiveMeshKind::CharacterMuzzle);
		if (base.find("BeastClinic.Patient") != std::string::npos) {
			addPart(".Creature.WoundWrap", { -0.30f, 0.63f, 0.40f }, { 0.34f, 0.42f, 0.34f }, { 0.86f, 0.84f, 0.72f, 1.0f }, { 0.0f, 0.0f, 0.10f });
			addPart(".Creature.ClinicKnot", { -0.49f, 0.76f, 0.42f }, { 0.18f, 0.18f, 0.12f }, { 0.34f, 0.82f, 0.70f, 1.0f });
		}
		if (base.find("MoonhornAccord") != std::string::npos) {
			// Every authored role is a connected harness rather than a floating badge.
			// Scene presentation selects one branch after the persistent accord is signed.
			addPart(".AccordHarness.TrialLead.Collar", { 0.0f, 1.18f, 0.64f },
				{ 0.74f, 0.16f, 0.60f }, { 0.30f, 0.82f, 0.84f, 1.0f });
			addPart(".AccordHarness.TrialLead.Knot", { 0.48f, 1.14f, 0.72f },
				{ 0.18f, 0.26f, 0.18f }, { 0.94f, 0.62f, 0.24f, 1.0f });
			addPart(".AccordHarness.Common.ChestBand", { 0.0f, 0.98f, 0.42f },
				{ 0.92f, 0.18f, 0.52f }, colors.pack);
			addPart(".AccordHarness.Common.MoonKnot", { 0.0f, 1.11f, 0.68f },
				{ 0.26f, 0.30f, 0.14f }, colors.accent);
			addPart(".AccordHarness.Scout.LeftFin", { -0.48f, 1.08f, 0.10f },
				{ 0.18f, 0.42f, 0.62f }, { 0.34f, 0.90f, 0.72f, 1.0f }, { 0.0f, 0.0f, -0.28f });
			addPart(".AccordHarness.Scout.RightFin", { 0.48f, 1.08f, 0.10f },
				{ 0.18f, 0.42f, 0.62f }, { 0.34f, 0.90f, 0.72f, 1.0f }, { 0.0f, 0.0f, 0.28f });
			addPart(".AccordHarness.Scout.Chime", { 0.0f, 0.98f, 0.78f },
				{ 0.18f, 0.28f, 0.18f }, { 0.76f, 0.96f, 0.88f, 1.0f });
			addPart(".AccordHarness.Pack.LeftRail", { -0.50f, 1.12f, -0.05f },
				{ 0.16f, 0.34f, 1.42f }, colors.pack);
			addPart(".AccordHarness.Pack.RightRail", { 0.50f, 1.12f, -0.05f },
				{ 0.16f, 0.34f, 1.42f }, colors.pack);
			addPart(".AccordHarness.Pack.Crossbar", { 0.0f, 1.26f, -0.26f },
				{ 1.12f, 0.18f, 0.22f }, { 0.72f, 0.48f, 0.24f, 1.0f });
			addPart(".AccordHarness.Pack.LeftPannier", { -0.64f, 0.90f, -0.10f },
				{ 0.38f, 0.54f, 0.72f }, { 0.54f, 0.36f, 0.20f, 1.0f });
			addPart(".AccordHarness.Pack.RightPannier", { 0.64f, 0.90f, -0.10f },
				{ 0.38f, 0.54f, 0.72f }, { 0.54f, 0.36f, 0.20f, 1.0f });
			addPart(".AccordHarness.Warden.Brow", { 0.0f, 1.70f, 1.02f },
				{ 0.72f, 0.18f, 0.42f }, { 0.34f, 0.46f, 0.54f, 1.0f });
			addPart(".AccordHarness.Warden.LeftGuard", { -0.48f, 1.02f, 0.48f },
				{ 0.22f, 0.56f, 0.58f }, { 0.38f, 0.54f, 0.62f, 1.0f }, { 0.0f, 0.0f, -0.16f });
			addPart(".AccordHarness.Warden.RightGuard", { 0.48f, 1.02f, 0.48f },
				{ 0.22f, 0.56f, 0.58f }, { 0.38f, 0.54f, 0.62f, 1.0f }, { 0.0f, 0.0f, 0.16f });
			addPart(".AccordHarness.Warden.Crest", { 0.0f, 1.38f, 0.56f },
				{ 0.24f, 0.40f, 0.18f }, { 0.92f, 0.44f, 0.20f, 1.0f });
		}
	}

	void AppendVoxelActorRoleParts(EcsPrefabNodeDesc& root, GameplayVoxelActorRole role, const VoxelHumanoidPalette& colors, const std::string& base) {
		switch (role) {
		case GameplayVoxelActorRole::Merchant:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".MerchantHat").c_str(),
				{ 0.0f, 2.02f, -0.02f },
				{ 0.62f, 0.12f, 0.56f },
				colors.accent));
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".CoinPouch").c_str(),
				{ 0.38f, 0.98f, 0.22f },
				{ 0.16f, 0.20f, 0.12f },
				colors.accent));
			break;
		case GameplayVoxelActorRole::Guard:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".Helmet").c_str(),
				{ 0.0f, 1.94f, -0.02f },
				{ 0.52f, 0.16f, 0.52f },
				colors.accent));
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".ShieldHint").c_str(),
				{ -0.62f, 1.02f, 0.08f },
				{ 0.12f, 0.54f, 0.34f },
				colors.accent));
			AttachVoxelSwordToRightWrist(root, base, base + ".Guard");
			AttachVoxelShieldToLeftWrist(root, base, colors, base + ".Guard");
			break;
		case GameplayVoxelActorRole::Adventurer:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".Cloak").c_str(),
				{ 0.0f, 1.05f, -0.36f },
				{ 0.64f, 0.82f, 0.10f },
				colors.accent));
			AttachVoxelSwordToRightWrist(root, base, base + ".Adventurer");
			AttachVoxelShieldToLeftWrist(root, base, colors, base + ".Adventurer");
			break;
		case GameplayVoxelActorRole::Bandit:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".BanditMask").c_str(),
				{ 0.0f, 1.62f, 0.24f },
				{ 0.50f, 0.12f, 0.06f },
				{ 0.08f, 0.07f, 0.06f, 1.0f }));
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".DaggerHint").c_str(),
				{ 0.62f, 0.74f, 0.14f },
				{ 0.10f, 0.42f, 0.08f },
				colors.accent));
			AttachVoxelSwordToRightWrist(root, base, base + ".Bandit");
			AttachVoxelShieldToLeftWrist(root, base, colors, base + ".Bandit");
			break;
		case GameplayVoxelActorRole::GoblinPlaceholder:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".GoblinEarLeft").c_str(),
				{ -0.42f, 1.72f, 0.02f },
				{ 0.20f, 0.12f, 0.10f },
				colors.skin));
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".GoblinEarRight").c_str(),
				{ 0.42f, 1.72f, 0.02f },
				{ 0.20f, 0.12f, 0.10f },
				colors.skin));
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".GoblinBladeHint").c_str(),
				{ 0.54f, 0.72f, 0.10f },
				{ 0.10f, 0.34f, 0.08f },
				colors.accent));
			AttachVoxelSwordToRightWrist(root, base, base + ".Goblin");
			break;
		case GameplayVoxelActorRole::Slime:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".SlimeCrown").c_str(),
				{ 0.0f, 1.96f, -0.02f },
				{ 0.34f, 0.10f, 0.34f },
				colors.accent));
			AttachVoxelSwordToRightWrist(root, base, base + ".Slime");
			AttachVoxelShieldToLeftWrist(root, base, colors, base + ".Slime");
			break;
		case GameplayVoxelActorRole::Villager:
		default:
			root.children.push_back(BuildVoxelPlayerCubePart(
				(base + ".VillagerCap").c_str(),
				{ 0.0f, 1.96f, -0.04f },
				{ 0.50f, 0.12f, 0.46f },
				colors.accent));
			break;
		}
	}

	const char* VoxelActorRoleName(GameplayVoxelActorRole role) {
		switch (role) {
		case GameplayVoxelActorRole::Merchant: return "merchant";
		case GameplayVoxelActorRole::Guard: return "guard";
		case GameplayVoxelActorRole::Adventurer: return "adventurer";
		case GameplayVoxelActorRole::Bandit: return "bandit";
		case GameplayVoxelActorRole::GoblinPlaceholder: return "goblin_placeholder";
		case GameplayVoxelActorRole::Slime: return "slime";
		case GameplayVoxelActorRole::Creature: return "creature";
		case GameplayVoxelActorRole::Villager:
		default: return "villager";
		}
	}

	void AppendBattlefieldVoxelActorProxyParts(
		EcsPrefabNodeDesc& root,
		const std::string& base,
		GameplayVoxelActorRole role,
		const VoxelHumanoidPalette& colors) {
		float bodyY = 1.00f;
		float headY = 1.58f;
		float armY = 1.02f;
		float legY = 0.36f;
		float weaponY = 1.08f;
		DirectX::XMFLOAT3 bodyScale = { 0.48f, 0.70f, 0.32f };
		DirectX::XMFLOAT3 headScale = { 0.36f, 0.36f, 0.36f };
		DirectX::XMFLOAT3 armScale = { 0.15f, 0.54f, 0.15f };
		DirectX::XMFLOAT3 legScale = { 0.15f, 0.58f, 0.15f };
		DirectX::XMFLOAT3 weaponScale = { 0.08f, 0.78f, 0.08f };
		if (role == GameplayVoxelActorRole::Slime) {
			bodyY = 0.52f;
			headY = 0.90f;
			armY = 0.54f;
			legY = 0.18f;
			weaponY = 0.72f;
			bodyScale = { 0.62f, 0.56f, 0.62f };
			headScale = { 0.28f, 0.24f, 0.28f };
			armScale = { 0.12f, 0.36f, 0.12f };
			legScale = { 0.12f, 0.26f, 0.12f };
			weaponScale = { 0.07f, 0.52f, 0.07f };
		}
		else if (role == GameplayVoxelActorRole::GoblinPlaceholder) {
			bodyY = 0.78f;
			headY = 1.20f;
			armY = 0.78f;
			legY = 0.28f;
			weaponY = 0.86f;
			bodyScale = { 0.38f, 0.54f, 0.28f };
			headScale = { 0.30f, 0.30f, 0.30f };
			armScale = { 0.12f, 0.40f, 0.12f };
			legScale = { 0.12f, 0.42f, 0.12f };
			weaponScale = { 0.06f, 0.56f, 0.06f };
		}

		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.Body").c_str(),
			{ 0.0f, bodyY, 0.0f },
			bodyScale,
			colors.tunic));
		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.Head").c_str(),
			{ 0.0f, headY, 0.0f },
			headScale,
			colors.skin));
		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.LeftArm").c_str(),
			{ -bodyScale.x * 0.68f, armY, 0.03f },
			armScale,
			colors.sleeve));
		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.RightArm").c_str(),
			{ bodyScale.x * 0.68f, armY, 0.03f },
			armScale,
			colors.sleeve));
		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.LeftLeg").c_str(),
			{ -bodyScale.x * 0.22f, legY, 0.0f },
			legScale,
			colors.trousers));
		root.children.push_back(BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.RightLeg").c_str(),
			{ bodyScale.x * 0.22f, legY, 0.0f },
			legScale,
			colors.trousers));

		EcsPrefabNodeDesc weapon = BuildVoxelPlayerCubePart(
			(base + ".BattlefieldProxy.Weapon").c_str(),
			{ bodyScale.x * 0.88f, weaponY, 0.18f },
			weaponScale,
			colors.accent,
			EcsVoxelRigPart::None,
			0.72f);
		weapon.transform.rotationEulerRadians.x = -0.46f;
		weapon.transform.rotationEulerRadians.z = -0.24f;
		root.children.push_back(weapon);
	}

	EcsVoxelSpecies ResolveGameplayVoxelSpecies(const GameplayVoxelActorDesc& desc) {
		if (desc.species != EcsVoxelSpecies::Unspecified) {
			return desc.species;
		}
		switch (desc.role) {
		case GameplayVoxelActorRole::GoblinPlaceholder:
			return EcsVoxelSpecies::Goblin;
		case GameplayVoxelActorRole::Slime:
			return EcsVoxelSpecies::Slime;
		default:
			return EcsVoxelSpecies::Human;
		}
	}

	EcsVoxelProfession ResolveGameplayVoxelProfession(const GameplayVoxelActorDesc& desc) {
		if (desc.profession != EcsVoxelProfession::Unspecified) {
			return desc.profession;
		}
		switch (desc.role) {
		case GameplayVoxelActorRole::Merchant:
			return EcsVoxelProfession::Merchant;
		case GameplayVoxelActorRole::Guard:
			return EcsVoxelProfession::Guard;
		case GameplayVoxelActorRole::Adventurer:
			return EcsVoxelProfession::Adventurer;
		case GameplayVoxelActorRole::Bandit:
			return EcsVoxelProfession::Bandit;
		case GameplayVoxelActorRole::GoblinPlaceholder:
			return EcsVoxelProfession::Bandit;
		default:
			return EcsVoxelProfession::Civilian;
		}
	}

	uint32_t VoxelEquipmentMaskForProfession(EcsVoxelProfession profession) {
		switch (profession) {
		case EcsVoxelProfession::Guard:
		case EcsVoxelProfession::Vanguard:
			return 0x3u;
		case EcsVoxelProfession::Ranger:
			return 0x4u;
		case EcsVoxelProfession::Arcanist:
			return 0x8u;
		case EcsVoxelProfession::Priest:
			return 0x40u;
		case EcsVoxelProfession::Adventurer:
			return 0x1u;
		case EcsVoxelProfession::Mercenary:
		case EcsVoxelProfession::Hero:
			return 0x10u;
		case EcsVoxelProfession::Bandit:
			return 0x100u;
		default:
			return 0u;
		}
	}

	std::optional<EcsPrefabDesc> BuildVoxelActorPrefab(const GameplayVoxelActorDesc& desc) {
		const std::string actorName = desc.name.empty() ? "Isekai.Greenfall.VoxelActor" : desc.name;
		if (!std::isfinite(desc.rigScaleMultiplier) || !(desc.rigScaleMultiplier > 0.0f) ||
			(!desc.battlefieldUnifiedVisual && desc.rigScaleMultiplier != 1.0f)) {
			std::printf("[CharacterDefinition] Rejected invalid rig scale: %s\n", actorName.c_str());
			return std::nullopt;
		}
		const std::string base = actorName + ".CubeRig";
		const VoxelHumanoidPalette colors = VoxelActorPalette(desc.role);
		const EcsVoxelSpecies species = ResolveGameplayVoxelSpecies(desc);
		const EcsVoxelProfession profession = ResolveGameplayVoxelProfession(desc);
		EcsPrefabDesc prefab = {};
		prefab.name = actorName + ".Prefab";
		prefab.root.sourceId = 1;
		prefab.root.name = base;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		prefab.root.transform.rotationEulerRadians.y = desc.yaw;
		prefab.root.transform.scale = desc.role == GameplayVoxelActorRole::Slime
			? DirectX::XMFLOAT3{ 0.82f, 0.72f, 0.82f }
			: desc.role == GameplayVoxelActorRole::GoblinPlaceholder
			? DirectX::XMFLOAT3{ 0.72f, 0.76f, 0.72f }
			: DirectX::XMFLOAT3{ 1.0f, 1.0f, 1.0f };
		if (desc.battlefieldRenderProxy || desc.battlefieldUnifiedVisual) {
			prefab.root.transform.scale = { 1.0f, 1.0f, 1.0f };
		}
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		prefab.root.hasRepresentation = true;
		prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
		prefab.root.representation.visible = false;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		if (!desc.enemy) {
			// Local-scene actors use the same bottom-origin capsule convention as the
			// player. Their authored position supplies X/Z and initial Y only; runtime
			// Ground collision and gravity resolve the actual standing height.
			prefab.root.hasGrounding = true;
			prefab.root.grounding.grounded = false;
			prefab.root.grounding.wasGrounded = false;
			prefab.root.grounding.groundY = -1000.0f;
			prefab.root.grounding.verticalVelocity = 0.0f;
			if (desc.role == GameplayVoxelActorRole::GoblinPlaceholder) {
				prefab.root.grounding.radius = 0.27f;
				prefab.root.grounding.height = 1.38f;
			}
			else if (desc.role == GameplayVoxelActorRole::Slime) {
				prefab.root.grounding.radius = 0.34f;
				prefab.root.grounding.height = 0.76f;
			}
			else if (desc.role == GameplayVoxelActorRole::Creature) {
				prefab.root.grounding.radius = 0.42f;
				prefab.root.grounding.height = 1.28f;
			}
			else {
				prefab.root.grounding.radius = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
				prefab.root.grounding.height = IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
			}
			prefab.root.grounding.radius *= desc.rigScaleMultiplier;
			prefab.root.grounding.height *= desc.rigScaleMultiplier;
			prefab.root.grounding.stepHeight = 0.36f;
			prefab.root.grounding.groundSnapDistance = 0.34f;
			prefab.root.hasPhysicsCharacter = true;
			prefab.root.physicsCharacter.enabled = true;
		}
		if (desc.battlefieldUnifiedVisual) {
			prefab.root.hasBattlefieldVoxelVisual = true;
			prefab.root.battlefieldVoxelVisual.enabled = true;
			prefab.root.battlefieldVoxelVisual.role = static_cast<uint32_t>(desc.role);
			prefab.root.battlefieldVoxelVisual.paletteSeed =
				static_cast<uint32_t>(std::hash<std::string>{}(actorName));
			prefab.root.battlefieldVoxelVisual.species = species;
			prefab.root.battlefieldVoxelVisual.profession = profession;
			prefab.root.battlefieldVoxelVisual.rigScaleMultiplier = desc.rigScaleMultiplier;
			prefab.root.battlefieldVoxelVisual.adventurerAnimationGraph = desc.adventurerAnimationGraph;
			const uint32_t paletteSeed = prefab.root.battlefieldVoxelVisual.paletteSeed;
			uint32_t equipmentMask = VoxelEquipmentMaskForProfession(profession);
			switch (desc.role) {
			case GameplayVoxelActorRole::Guard:
				equipmentMask = equipmentMask != 0u ? equipmentMask : 0x3u;
				break;
			case GameplayVoxelActorRole::Adventurer:
				equipmentMask = equipmentMask != 0u ? equipmentMask : 0x1u;
				break;
			case GameplayVoxelActorRole::Bandit:
				equipmentMask = (paletteSeed & 0x3u) == 0u ? 0x3u : ((paletteSeed & 0x1u) != 0u ? 0x100u : 0x1u);
				break;
			case GameplayVoxelActorRole::GoblinPlaceholder:
				equipmentMask = (paletteSeed & 0x1u) != 0u ? 0x100u : 0x1u;
				break;
			default:
				break;
			}
			if (desc.battlefieldTacticEnabled) {
				switch (desc.battlefieldTacticRole) {
				case EcsBattlefieldTacticRole::LineShield:
					equipmentMask = 0x3u;
					break;
				case EcsBattlefieldTacticRole::LineSword:
					equipmentMask = 0x1u;
					break;
				case EcsBattlefieldTacticRole::Archer:
					equipmentMask = 0x4u;
					break;
				case EcsBattlefieldTacticRole::Support:
					equipmentMask = 0x40u;
					break;
				case EcsBattlefieldTacticRole::Skirmisher:
					equipmentMask = 0x100u;
					break;
				case EcsBattlefieldTacticRole::Mage:
					equipmentMask = 0x8u;
					break;
				case EcsBattlefieldTacticRole::EliteSword:
					equipmentMask = 0x10u;
					break;
				case EcsBattlefieldTacticRole::EliteMage:
					equipmentMask = 0x8u;
					break;
				case EcsBattlefieldTacticRole::EliteArcher:
					equipmentMask = 0x20u;
					break;
				case EcsBattlefieldTacticRole::EliteSupport:
					equipmentMask = 0x80u;
					break;
				default:
					break;
				}
			}
			prefab.root.battlefieldVoxelVisual.equipmentMask = desc.equipmentMaskOverride.value_or(equipmentMask);
			prefab.root.battlefieldVoxelVisual.combatStance = desc.combatStance;
			prefab.root.battlefieldVoxelVisual.phaseOffset =
				std::fmod(static_cast<float>(prefab.root.battlefieldVoxelVisual.paletteSeed & 0xFFFFu) * 0.0137f, 6.2831853f);
		}
		else if (desc.battlefieldRenderProxy) {
			AppendBattlefieldVoxelActorProxyParts(prefab.root, base, desc.role, colors);
		}
		else if (desc.role == GameplayVoxelActorRole::Creature) {
			AppendVoxelCreatureParts(prefab.root, base, colors);
		}
		else {
			AppendVoxelHumanoidParts(prefab.root, base.c_str(), colors);
			AppendVoxelActorRoleParts(prefab.root, desc.role, colors, base);
		}
		if (desc.battlefieldTacticEnabled) {
			prefab.root.hasBattlefieldTactic = true;
			prefab.root.battlefieldTactic.enabled = true;
			prefab.root.battlefieldTactic.armyId = desc.battlefieldArmyId;
			prefab.root.battlefieldTactic.squadId = desc.battlefieldSquadId;
			prefab.root.battlefieldTactic.slotId = desc.battlefieldSlotId;
			prefab.root.battlefieldTactic.targetSquadId = desc.battlefieldTargetSquadId;
			prefab.root.battlefieldTactic.role = desc.battlefieldTacticRole;
			prefab.root.battlefieldTactic.slotPosition = desc.battlefieldSlotPosition;
			prefab.root.battlefieldTactic.frontDirection = desc.battlefieldFrontDirection;
			prefab.root.battlefieldTactic.slotRadius = desc.battlefieldSlotRadius;
			prefab.root.battlefieldTactic.engagementDepth = desc.battlefieldEngagementDepth;
			prefab.root.battlefieldTactic.holdStrength = desc.battlefieldHoldStrength;
			prefab.root.battlefieldTactic.protectBackline = desc.battlefieldProtectBackline;
		}
		if (desc.interactable) {
			prefab.root.hasInteractable = true;
			prefab.root.interactable.kind = EcsInteractableKind::Pickup;
			prefab.root.interactable.range = 2.8f;
			prefab.root.interactable.cooldownSeconds = 0.35f;
			prefab.root.interactable.oneShot = false;
			prefab.root.interactable.debugLabel = desc.label.empty() ? actorName : desc.label;
			if (const char* verb = IsekaiPromptVerbForLabel(prefab.root.interactable.debugLabel, EcsInteractableKind::Pickup)) {
				prefab.root.interactable.promptVerb = verb;
			}
			if (const char* hint = IsekaiPromptHintForLabel(prefab.root.interactable.debugLabel)) {
				prefab.root.interactable.promptHint = hint;
			}
		}
		if (desc.ambientNpcEnabled && !desc.enemy && !desc.combatant) {
			prefab.root.hasAmbientNpc = true;
			prefab.root.ambientNpc.enabled = true;
			prefab.root.ambientNpc.homePosition = desc.position;
			prefab.root.ambientNpc.destination = desc.position;
			prefab.root.ambientNpc.locomotionStyle = desc.ambientNpcLocomotionStyle;
			prefab.root.ambientNpc.wanderRadius = desc.ambientNpcWanderRadius > 0.0f
				? desc.ambientNpcWanderRadius
				: (desc.interactable ? 1.15f : 3.4f);
			switch (desc.role) {
			case GameplayVoxelActorRole::Merchant:
				prefab.root.ambientNpc.role = EcsAmbientNpcRole::Merchant;
				prefab.root.ambientNpc.walkSpeed = 0.88f;
				prefab.root.ambientNpc.attentionRadius = 4.8f;
				break;
			case GameplayVoxelActorRole::Guard:
				prefab.root.ambientNpc.role = EcsAmbientNpcRole::Guard;
				prefab.root.ambientNpc.walkSpeed = 1.18f;
				prefab.root.ambientNpc.attentionRadius = 7.0f;
				break;
			case GameplayVoxelActorRole::Adventurer:
				prefab.root.ambientNpc.role = EcsAmbientNpcRole::Adventurer;
				prefab.root.ambientNpc.walkSpeed = 1.26f;
				prefab.root.ambientNpc.attentionRadius = 6.4f;
				break;
			default:
				prefab.root.ambientNpc.role = EcsAmbientNpcRole::Civilian;
				prefab.root.ambientNpc.walkSpeed = 1.04f;
				prefab.root.ambientNpc.attentionRadius = 5.5f;
				break;
			}
		}
		if (const auto definition = desc.ResolveCombatDefinition()) {
			if (!ApplyCharacterCombatDefinition(prefab.root, *definition, desc.reserveCombatBody
				? CharacterSpawnParticipation::AwaitingDeployment : CharacterSpawnParticipation::Active)) {
				std::printf("[CharacterDefinition] Rejected invalid combat body: %s\n", actorName.c_str());
				return std::nullopt;
			}
		}
		if (desc.enemy || desc.combatant) {
			const bool modernizedBandit = desc.role == GameplayVoxelActorRole::Bandit;
			const bool modernizedGoblin = desc.role == GameplayVoxelActorRole::GoblinPlaceholder;
			const bool modernizedSlime = desc.role == GameplayVoxelActorRole::Slime;
			prefab.root.hasSimpleEnemyAi = true;
			prefab.root.simpleEnemyAi.enabled = desc.enemyAiEnabled;
			prefab.root.simpleEnemyAi.aggroRadius = desc.enemyAggroRadius > 0.0f
				? desc.enemyAggroRadius
				: modernizedGoblin ? 15.0f : modernizedBandit ? 14.0f : modernizedSlime ? 11.0f : 2.0f;
			prefab.root.simpleEnemyAi.attackRange = desc.enemyAttackRange > 0.0f ? desc.enemyAttackRange : 1.55f;
			prefab.root.simpleEnemyAi.preferredDistance = desc.enemyPreferredDistance > 0.0f ? desc.enemyPreferredDistance : 1.20f;
			prefab.root.simpleEnemyAi.leashRadius = desc.enemyLeashRadius > 0.0f
				? desc.enemyLeashRadius
				: modernizedGoblin ? 26.0f : modernizedBandit ? 24.0f : modernizedSlime ? 18.0f : 3.8f;
			prefab.root.simpleEnemyAi.moveSpeed = desc.enemyMoveSpeed > 0.0f
				? desc.enemyMoveSpeed
				: modernizedGoblin ? 3.15f : modernizedBandit ? 2.75f : modernizedSlime ? 2.20f : 1.15f;
			prefab.root.simpleEnemyAi.locomotionAcceleration = 6.5f;
			prefab.root.simpleEnemyAi.locomotionBraking = 9.0f;
			prefab.root.simpleEnemyAi.strafeSpeed = 0.0f;
			prefab.root.simpleEnemyAi.faceTurnSpeed = 7.0f;
			if (modernizedGoblin) {
				prefab.root.simpleEnemyAi.backoffSpeed = 0.95f;
				prefab.root.simpleEnemyAi.strafeSpeed = 1.55f;
				prefab.root.simpleEnemyAi.faceTurnSpeed = 13.0f;
				prefab.root.simpleEnemyAi.decisionSkill = 0.78f;
				prefab.root.simpleEnemyAi.repositionChance = 0.72f;
				prefab.root.simpleEnemyAi.aiProfile = 1;
				prefab.root.simpleEnemyAi.locomotionAcceleration = 9.2f;
				prefab.root.simpleEnemyAi.locomotionBraking = 11.6f;
			}
			else if (modernizedBandit) {
				prefab.root.simpleEnemyAi.backoffSpeed = 0.75f;
				prefab.root.simpleEnemyAi.strafeSpeed = 1.05f;
				prefab.root.simpleEnemyAi.faceTurnSpeed = 11.5f;
				prefab.root.simpleEnemyAi.decisionSkill = 0.68f;
				prefab.root.simpleEnemyAi.repositionChance = 0.58f;
				prefab.root.simpleEnemyAi.aiProfile = 1;
				prefab.root.simpleEnemyAi.locomotionAcceleration = 8.2f;
				prefab.root.simpleEnemyAi.locomotionBraking = 10.5f;
			}
			else if (modernizedSlime) {
				prefab.root.simpleEnemyAi.backoffSpeed = 0.62f;
				prefab.root.simpleEnemyAi.strafeSpeed = 0.88f;
				prefab.root.simpleEnemyAi.faceTurnSpeed = 10.0f;
				prefab.root.simpleEnemyAi.decisionSkill = 0.58f;
				prefab.root.simpleEnemyAi.repositionChance = 0.46f;
				prefab.root.simpleEnemyAi.aiProfile = 1;
				prefab.root.simpleEnemyAi.locomotionAcceleration = 7.4f;
				prefab.root.simpleEnemyAi.locomotionBraking = 9.8f;
			}
			if (desc.battlefieldTacticEnabled) {
				switch (desc.battlefieldTacticRole) {
				case EcsBattlefieldTacticRole::EliteSword:
					prefab.root.simpleEnemyAi.backoffSpeed = 1.05f;
					prefab.root.simpleEnemyAi.strafeSpeed = 1.20f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 15.0f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.94f;
					prefab.root.simpleEnemyAi.repositionChance = 0.72f;
					prefab.root.simpleEnemyAi.aiProfile = 2;
					prefab.root.simpleEnemyAi.locomotionAcceleration = 9.5f;
					prefab.root.simpleEnemyAi.locomotionBraking = 13.0f;
					break;
				case EcsBattlefieldTacticRole::EliteMage:
					prefab.root.simpleEnemyAi.backoffSpeed = 2.35f;
					prefab.root.simpleEnemyAi.strafeSpeed = 2.60f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 13.0f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.96f;
					prefab.root.simpleEnemyAi.repositionChance = 0.88f;
					prefab.root.simpleEnemyAi.aiProfile = 2;
					prefab.root.simpleEnemyAi.locomotionAcceleration = 8.0f;
					prefab.root.simpleEnemyAi.locomotionBraking = 11.5f;
					break;
				case EcsBattlefieldTacticRole::EliteArcher:
					prefab.root.simpleEnemyAi.backoffSpeed = 2.65f;
					prefab.root.simpleEnemyAi.strafeSpeed = 2.90f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 14.0f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.98f;
					prefab.root.simpleEnemyAi.repositionChance = 0.92f;
					prefab.root.simpleEnemyAi.aiProfile = 2;
					prefab.root.simpleEnemyAi.locomotionAcceleration = 8.8f;
					prefab.root.simpleEnemyAi.locomotionBraking = 12.5f;
					break;
				case EcsBattlefieldTacticRole::EliteSupport:
					prefab.root.simpleEnemyAi.backoffSpeed = 1.45f;
					prefab.root.simpleEnemyAi.strafeSpeed = 1.65f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 13.5f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.96f;
					prefab.root.simpleEnemyAi.repositionChance = 0.80f;
					prefab.root.simpleEnemyAi.aiProfile = 2;
					prefab.root.simpleEnemyAi.locomotionAcceleration = 8.2f;
					prefab.root.simpleEnemyAi.locomotionBraking = 12.0f;
					break;
				case EcsBattlefieldTacticRole::Skirmisher:
					prefab.root.simpleEnemyAi.backoffSpeed = 0.92f;
					prefab.root.simpleEnemyAi.strafeSpeed = 1.75f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 12.5f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.82f;
					prefab.root.simpleEnemyAi.repositionChance = 0.78f;
					prefab.root.simpleEnemyAi.aiProfile = 1;
					prefab.root.simpleEnemyAi.locomotionAcceleration = 8.8f;
					prefab.root.simpleEnemyAi.locomotionBraking = 11.0f;
					break;
				case EcsBattlefieldTacticRole::Support:
					prefab.root.simpleEnemyAi.backoffSpeed = 0.80f;
					prefab.root.simpleEnemyAi.strafeSpeed = 0.62f;
					prefab.root.simpleEnemyAi.faceTurnSpeed = 10.0f;
					prefab.root.simpleEnemyAi.decisionSkill = 0.62f;
					prefab.root.simpleEnemyAi.repositionChance = 0.48f;
					prefab.root.simpleEnemyAi.aiProfile = 1;
					break;
				default:
					break;
				}
			}
			if (desc.enemyDecisionSkill > 0.0f) {
				prefab.root.simpleEnemyAi.decisionSkill = (std::max)(0.0f, (std::min)(1.0f, desc.enemyDecisionSkill));
			}
			if (desc.enemyRepositionChance > 0.0f) {
				prefab.root.simpleEnemyAi.repositionChance = (std::max)(0.0f, (std::min)(1.0f, desc.enemyRepositionChance));
			}
			prefab.root.simpleEnemyAi.attackCooldown = desc.enemyAttackCooldown > 0.0f ? desc.enemyAttackCooldown : 1.85f;
			prefab.root.simpleEnemyAi.cooldownRemaining = (std::max)(0.0f, desc.enemyInitialCooldown);
			const float defaultTargetRefreshInterval = modernizedGoblin ? 0.16f
				: modernizedBandit ? 0.18f
				: modernizedSlime ? 0.22f
				: desc.battlefieldTacticEnabled ? 0.20f : 0.24f;
			prefab.root.simpleEnemyAi.targetRefreshInterval = desc.enemyTargetRefreshInterval > 0.0f
				? desc.enemyTargetRefreshInterval
				: desc.enemyAiEnabled ? defaultTargetRefreshInterval : 0.0f;
			prefab.root.simpleEnemyAi.groundProbeInterval = (std::max)(0.0f, desc.enemyGroundProbeInterval);
			if (prefab.root.simpleEnemyAi.targetRefreshInterval > 0.0f) {
				prefab.root.simpleEnemyAi.targetRefreshTimer = std::fmod(
					(std::max)(0.0f, desc.enemyInitialCooldown),
					prefab.root.simpleEnemyAi.targetRefreshInterval);
			}
			if (prefab.root.simpleEnemyAi.groundProbeInterval > 0.0f) {
				prefab.root.simpleEnemyAi.groundProbeTimer = std::fmod(
					(std::max)(0.0f, desc.enemyInitialCooldown) + 0.037f,
					prefab.root.simpleEnemyAi.groundProbeInterval);
			}
			prefab.root.simpleEnemyAi.lightComboLimit = desc.enemyLightComboLimit;
			prefab.root.simpleEnemyAi.requireCompleteCharacterTargets = desc.requireCompleteCharacterTargets;
			prefab.root.simpleEnemyAi.formationCrowdBody = desc.formationCrowdBody;
			prefab.root.simpleEnemyAi.adventurerMobilityLevel = desc.adventurerMobilityLevel;
			prefab.root.simpleEnemyAi.allowSweepAttack = desc.enemyAllowSweepAttack >= 0
				? desc.enemyAllowSweepAttack != 0
				: modernizedBandit || modernizedGoblin || modernizedSlime;
			if (desc.enemyAllowPunchAttack >= 0) {
				prefab.root.simpleEnemyAi.allowPunchAttack = desc.enemyAllowPunchAttack != 0;
			}
			else {
				prefab.root.simpleEnemyAi.allowPunchAttack = modernizedBandit || modernizedGoblin || modernizedSlime;
			}
			prefab.root.simpleEnemyAi.allowJumpAttack = desc.enemyAllowJumpAttack >= 0
				? desc.enemyAllowJumpAttack != 0
				: modernizedGoblin || modernizedSlime;
			if (desc.enemyRanged >= 0) {
				prefab.root.simpleEnemyAi.ranged = desc.enemyRanged != 0;
			}
			prefab.root.simpleEnemyAi.projectileKind = desc.enemyProjectileKind;
			if (desc.enemyProjectileSpeed > 0.0f) {
				prefab.root.simpleEnemyAi.projectileSpeed = desc.enemyProjectileSpeed;
			}
			if (desc.enemyProjectileDamage > 0.0f) {
				prefab.root.simpleEnemyAi.projectileDamage = desc.enemyProjectileDamage;
			}
			if (desc.enemyProjectileRadius > 0.0f) {
				prefab.root.simpleEnemyAi.projectileRadius = desc.enemyProjectileRadius;
			}
			if (desc.enemyProjectileLifetime > 0.0f) {
				prefab.root.simpleEnemyAi.projectileLifetime = desc.enemyProjectileLifetime;
			}
			if (desc.enemyProjectileLaunchHeight > 0.0f) {
				prefab.root.simpleEnemyAi.projectileLaunchHeight = desc.enemyProjectileLaunchHeight;
			}
			if (desc.enemyProjectileLaunchForward > 0.0f) {
				prefab.root.simpleEnemyAi.projectileLaunchForward = desc.enemyProjectileLaunchForward;
			}
			if (desc.enemyProjectileTrailInterval > 0.0f) {
				prefab.root.simpleEnemyAi.projectileTrailInterval = desc.enemyProjectileTrailInterval;
			}
		}
		return prefab;
	}

	EcsPrefabDesc BuildPrimitiveGameplayPlayerPrefab(const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = {};
		prefab.name = "PrimitiveGameplayPlayerPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = "Player";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = { 0.62f, 1.35f, 0.62f };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Capsule, { 0.24f, 0.62f, 0.96f, 1.0f });
		prefab.root.primitiveRenderable.roughness = 0.74f;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		prefab.root.hasRepresentation = true;
		prefab.root.representation.kind = EcsRepresentationKind::Primitive;
		prefab.root.representation.visible = true;
		return prefab;
	}

	EcsPrefabDesc BuildSandboxPlayerPrefab(const DirectX::XMFLOAT3& position, const GameplayTestLevelAssets& assets = {}) {
		// Presentation only: retain the minimal test player's motor, grounding and
		// camera instead of loading the authored-game player or combat systems.
		EcsPrefabDesc prefab = assets.playerAsset.IsValid()
			? BuildGltfGameplayPrefab(assets.playerAsset, assets.playerModelPath, assets.playerUnitScale,
				"TestWorldPlayerVisual", "Player", position)
			: BuildPrimitiveGameplayPlayerPrefab(position);
		prefab.name = "IsekaiSandboxPlayerPrefab";
		prefab.root.name = "Player.Sandbox";
		prefab.root.hasPlayerController = true;
		prefab.root.playerController.enabled = true;
		prefab.root.playerController.moveSpeed = 3.0f;
		prefab.root.hasCharacterIntent = true;
		prefab.root.hasCharacterMotor = true;
		prefab.root.characterMotor.walkSpeed = GetEnvironmentFloat(L"DX12_PLAYER_WALK_SPEED", 3.2f);
		prefab.root.characterMotor.sprintSpeed = GetEnvironmentFloat(L"DX12_PLAYER_SPRINT_SPEED", 6.4f);
		prefab.root.characterMotor.useControllerV4 = GetEnvironmentFlag(L"DX12_PLAYER_CONTROLLER_V4", true);
		prefab.root.characterMotor.maxAcceleration = GetEnvironmentFloat(L"DX12_PLAYER_MAX_ACCELERATION", 30.0f);
		prefab.root.characterMotor.groundFriction = GetEnvironmentFloat(L"DX12_PLAYER_GROUND_FRICTION", 12.0f);
		prefab.root.characterMotor.brakingFrictionFactor = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_FRICTION_FACTOR", 1.0f);
		prefab.root.characterMotor.brakingDecelerationWalking = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_DECEL_WALKING", 28.0f);
		prefab.root.characterMotor.brakingDecelerationFalling = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_DECEL_FALLING", 4.0f);
		prefab.root.characterMotor.airControl = GetEnvironmentFloat(L"DX12_PLAYER_AIR_CONTROL", 0.45f);
		prefab.root.characterMotor.fallingLateralFriction = GetEnvironmentFloat(L"DX12_PLAYER_FALLING_LATERAL_FRICTION", 0.10f);
		prefab.root.characterMotor.maxFallSpeed = GetEnvironmentFloat(L"DX12_PLAYER_MAX_FALL_SPEED", 28.0f);
		prefab.root.characterMotor.gravityScale = GetEnvironmentFloat(L"DX12_PLAYER_GRAVITY_SCALE", 1.05f);
		prefab.root.characterMotor.jumpSpeed = GetEnvironmentFloat(L"DX12_PLAYER_JUMP_SPEED", 6.1f);
		prefab.root.characterMotor.rotationRateYawDegrees = GetEnvironmentFloat(L"DX12_PLAYER_ROTATION_RATE_YAW", 720.0f);
		prefab.root.hasGrounding = true;
		// Playable scenes must provide visible Ground colliders. This sentinel only
		// supports the non-physics diagnostic fallback and cannot become an
		// invisible floor at a portal or authored spawn height.
		prefab.root.grounding.groundY = -1000.0f;
		prefab.root.grounding.stepHeight = GetEnvironmentFloat(L"DX12_PLAYER_STEP_HEIGHT", 0.42f);
		prefab.root.grounding.groundSnapDistance = GetEnvironmentFloat(L"DX12_PLAYER_GROUND_SNAP", 0.36f);
		prefab.root.grounding.jumpBufferSeconds = GetEnvironmentFloat(L"DX12_PLAYER_JUMP_BUFFER", 0.12f);
		prefab.root.grounding.groundedGraceSeconds = GetEnvironmentFloat(L"DX12_PLAYER_COYOTE_TIME", 0.10f);
		prefab.root.grounding.jumpMaxCount = (std::max)(1, GetEnvironmentInt(L"DX12_PLAYER_JUMP_MAX_COUNT", 1));
		prefab.root.hasPhysicsCharacter = true;
		prefab.root.physicsCharacter.enabled = true;
		prefab.root.hasInteractionQuery = true;
		prefab.root.interactionQuery.searchRadius = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_RADIUS", 3.8f);
		prefab.root.interactionQuery.focusConeDot = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_CONE_DOT", -1.0f);
		prefab.root.hasFocusedInteractable = true;
		prefab.root.hasThirdPersonCameraRig = true;
		prefab.root.thirdPersonCameraRig.distance = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_DISTANCE", 22.0f);
		prefab.root.thirdPersonCameraRig.height = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_HEIGHT", 5.0f);
		prefab.root.thirdPersonCameraRig.yaw = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_YAW", 3.14159265f);
		prefab.root.thirdPersonCameraRig.pitch = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_PITCH", -1.0f);
		prefab.root.thirdPersonCameraRig.lockOnAssist = false;
		prefab.root.hasPlayerTag = true;
		prefab.root.playerTag.localPlayerIndex = 0;
		prefab.root.tags.mask |= EcsBuiltInTags::Player;
		return prefab;
	}

	EcsPrefabDesc BuildVoxelSandboxPlayerPrefab(const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = BuildSandboxPlayerPrefab(position);
		prefab.name = "IsekaiSandboxVoxelPlayerPrefab";
		prefab.root.name = "Player.Sandbox.CubeRig";
		prefab.root.transform.scale = { 1.0f, 1.0f, 1.0f };
		prefab.root.hasPrimitiveRenderable = false;
		prefab.root.hasAssetReference = false;
		prefab.root.hasRepresentation = true;
		prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
		prefab.root.representation.visible = false;
		prefab.root.tags.mask &= ~EcsBuiltInTags::Renderable;
		prefab.root.tags.mask |= EcsBuiltInTags::Player | EcsBuiltInTags::Demo;
		prefab.root.characterMotor.walkSpeed = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_WALK_SPEED", 4.2f);
		prefab.root.characterMotor.sprintSpeed = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_SPRINT_SPEED", 7.8f);
		prefab.root.characterMotor.maxAcceleration = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_MAX_ACCELERATION", 58.0f);
		prefab.root.characterMotor.groundFriction = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_GROUND_FRICTION", 20.0f);
		prefab.root.characterMotor.brakingDecelerationWalking = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_BRAKING_DECEL_WALKING", 46.0f);
		prefab.root.characterMotor.rotationRateYawDegrees = GetEnvironmentFloat(L"DX12_ISEKAI_PLAYER_ROTATION_RATE_YAW", 1320.0f);
		prefab.root.grounding.radius = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
		prefab.root.grounding.height = IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
		prefab.root.interactionQuery.searchRadius = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_RADIUS", 5.2f);
		prefab.root.interactionQuery.focusConeDot = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_CONE_DOT", -0.35f);
		prefab.root.interactionQuery.inputBufferSeconds = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_BUFFER", 0.22f);
		prefab.root.thirdPersonCameraRig.distance = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_DISTANCE", 4.35f);
		prefab.root.thirdPersonCameraRig.height = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_HEIGHT", 1.58f);
		prefab.root.thirdPersonCameraRig.yaw = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_YAW", 3.14159265f);
		prefab.root.thirdPersonCameraRig.pitch = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_PITCH", -0.12f);
		prefab.root.thirdPersonCameraRig.yawSpeed = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_YAW_SPEED", 4.2f);
		prefab.root.thirdPersonCameraRig.pitchSpeed = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_PITCH_SPEED", 3.0f);
		prefab.root.thirdPersonCameraRig.mouseYawSensitivity = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_MOUSE_YAW", 0.0056f);
		prefab.root.thirdPersonCameraRig.mousePitchSensitivity = GetEnvironmentFloat(L"DX12_ISEKAI_LOCAL_CAMERA_MOUSE_PITCH", 0.0042f);
		prefab.root.thirdPersonCameraRig.lockOnAssist = true;
		prefab.root.hasAbility = true;
		prefab.root.ability.cooldownSeconds = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_COOLDOWN", 0.12f);
		ApplyCharacterCombatDefinition(prefab.root, CharacterCombatDefinition::Player());
		prefab.root.hasCombatLockOn = true;
		prefab.root.combatLockOn.searchRadius = 9.5f;
		prefab.root.combatLockOn.breakRadius = 13.0f;
		prefab.root.children.clear();
		AppendVoxelSandboxPlayerParts(prefab.root);
		return prefab;
	}

	EcsPrefabDesc BuildGameplayPlayerPrefab(const GameplayTestLevelAssets& assets, const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = assets.playerAsset.IsValid()
			? BuildGltfGameplayPrefab(
				assets.playerAsset,
				assets.playerModelPath,
				assets.playerUnitScale,
				"GameplayPlayerPrefab",
				"Player",
				position)
			: BuildPrimitiveGameplayPlayerPrefab(position);
		prefab.root.hasPlayerController = true;
		prefab.root.playerController.enabled = true;
		prefab.root.playerController.moveSpeed = 3.0f;
		prefab.root.hasCharacterIntent = true;
		prefab.root.hasCharacterMotor = true;
		prefab.root.characterMotor.walkSpeed = GetEnvironmentFloat(L"DX12_PLAYER_WALK_SPEED", 3.2f);
		prefab.root.characterMotor.sprintSpeed = GetEnvironmentFloat(L"DX12_PLAYER_SPRINT_SPEED", 6.4f);
		prefab.root.characterMotor.useControllerV4 = GetEnvironmentFlag(L"DX12_PLAYER_CONTROLLER_V4", true);
		prefab.root.characterMotor.maxAcceleration = GetEnvironmentFloat(L"DX12_PLAYER_MAX_ACCELERATION", 30.0f);
		prefab.root.characterMotor.groundFriction = GetEnvironmentFloat(L"DX12_PLAYER_GROUND_FRICTION", 12.0f);
		prefab.root.characterMotor.brakingFrictionFactor = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_FRICTION_FACTOR", 1.0f);
		prefab.root.characterMotor.brakingDecelerationWalking = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_DECEL_WALKING", 28.0f);
		prefab.root.characterMotor.brakingDecelerationFalling = GetEnvironmentFloat(L"DX12_PLAYER_BRAKING_DECEL_FALLING", 4.0f);
		prefab.root.characterMotor.airControl = GetEnvironmentFloat(L"DX12_PLAYER_AIR_CONTROL", 0.45f);
		prefab.root.characterMotor.fallingLateralFriction = GetEnvironmentFloat(L"DX12_PLAYER_FALLING_LATERAL_FRICTION", 0.10f);
		prefab.root.characterMotor.maxFallSpeed = GetEnvironmentFloat(L"DX12_PLAYER_MAX_FALL_SPEED", 28.0f);
		prefab.root.characterMotor.gravityScale = GetEnvironmentFloat(L"DX12_PLAYER_GRAVITY_SCALE", 1.05f);
		prefab.root.characterMotor.jumpSpeed = GetEnvironmentFloat(L"DX12_PLAYER_JUMP_SPEED", 6.1f);
		prefab.root.characterMotor.rotationRateYawDegrees = GetEnvironmentFloat(L"DX12_PLAYER_ROTATION_RATE_YAW", 720.0f);
		prefab.root.hasGrounding = true;
		prefab.root.grounding.groundY = -1000.0f;
		prefab.root.grounding.stepHeight = GetEnvironmentFloat(L"DX12_PLAYER_STEP_HEIGHT", 0.42f);
		prefab.root.grounding.groundSnapDistance = GetEnvironmentFloat(L"DX12_PLAYER_GROUND_SNAP", 0.36f);
		prefab.root.grounding.jumpBufferSeconds = GetEnvironmentFloat(L"DX12_PLAYER_JUMP_BUFFER", 0.12f);
		prefab.root.grounding.groundedGraceSeconds = GetEnvironmentFloat(L"DX12_PLAYER_COYOTE_TIME", 0.10f);
		prefab.root.grounding.jumpMaxCount = (std::max)(1, GetEnvironmentInt(L"DX12_PLAYER_JUMP_MAX_COUNT", 1));
		prefab.root.hasPhysicsCharacter = true;
		prefab.root.physicsCharacter.enabled = true;
		prefab.root.hasInteractionQuery = true;
		prefab.root.interactionQuery.searchRadius = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_RADIUS", 3.2f);
		prefab.root.interactionQuery.focusConeDot = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_CONE_DOT", 0.10f);
		prefab.root.hasFocusedInteractable = true;
		prefab.root.hasAbility = true;
		prefab.root.ability.cooldownSeconds = GetEnvironmentFloat(L"DX12_PLAYER_INTERACT_COOLDOWN", 0.18f);
		ApplyCharacterCombatDefinition(prefab.root, CharacterCombatDefinition::Player());
		prefab.root.hasRagdoll = true;
		prefab.root.ragdoll.enabled = GetEnvironmentFlag(L"DX12_RAGDOLL", false);
		prefab.root.ragdoll.visualPoseEnabled = GetEnvironmentFlag(L"DX12_RAGDOLL_VISUAL_POSE", false);
		prefab.root.ragdoll.gravity = GetEnvironmentFloat(L"DX12_RAGDOLL_GRAVITY", -18.0f);
		prefab.root.ragdoll.fallSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_FALL_SECONDS", 0.55f);
		prefab.root.ragdoll.settleSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_SETTLE_SECONDS", 2.5f);
		prefab.root.ragdoll.impulseScale = GetEnvironmentFloat(L"DX12_RAGDOLL_IMPULSE", 3.2f);
		prefab.root.ragdoll.boneStrength = GetEnvironmentFloat(L"DX12_RAGDOLL_BONE_STRENGTH", 1.0f);
		ApplyRagdollAdvancedTuning(prefab.root.ragdoll);
		prefab.root.hasCombatLockOn = true;
		prefab.root.combatLockOn.searchRadius = 9.0f;
		prefab.root.combatLockOn.breakRadius = 13.0f;
		prefab.root.hasThirdPersonCameraRig = true;
		prefab.root.thirdPersonCameraRig.distance = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_DISTANCE", 4.2f);
		prefab.root.thirdPersonCameraRig.height = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_HEIGHT", 1.45f);
		prefab.root.thirdPersonCameraRig.yaw = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_YAW", 3.14159265f);
		prefab.root.thirdPersonCameraRig.pitch = GetEnvironmentFloat(L"DX12_PLAYER_CAMERA_PITCH", -0.18f);
		prefab.root.hasPlayerTag = true;
		prefab.root.playerTag.localPlayerIndex = 0;
		prefab.root.hasIkRig = true;
		prefab.root.ikRig.autoDetectJoints = true;
		prefab.root.hasCharacterIk = true;
		prefab.root.characterIk.enableFootIk = true;
		prefab.root.characterIk.enableLookAtIk = true;
		prefab.root.characterIk.footWeight = GetEnvironmentFloat(L"DX12_PLAYER_FOOT_IK_WEIGHT", 0.72f);
		prefab.root.characterIk.lookAtWeight = 0.0f;
		prefab.root.characterIk.maxFootOffset = GetEnvironmentFloat(L"DX12_PLAYER_FOOT_IK_MAX_OFFSET", 0.32f);
		prefab.root.characterIk.maxLookYawPitch = 0.65f;
		prefab.root.tags.mask |= EcsBuiltInTags::Player;
		return prefab;
	}

	EcsPrefabDesc BuildGameplayNpcPrefab(const GameplayTestLevelAssets& assets, const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = BuildGltfGameplayPrefab(
			assets.npcAsset,
			assets.npcModelPath,
			assets.npcUnitScale,
			"GameplayNpcPrefab",
			"Gameplay.Mordred",
			position);
		prefab.root.hasPingPongMotion = true;
		prefab.root.pingPongMotion.origin = prefab.root.transform.position;
		prefab.root.pingPongMotion.axis = { 1.0f, 0.0f, 0.0f };
		prefab.root.pingPongMotion.amplitude = 0.75f;
		prefab.root.pingPongMotion.speed = 0.65f;
		prefab.root.pingPongMotion.yawSpeed = 0.25f;
		prefab.root.hasAnimationState = true;
		prefab.root.animationState.clipIndex = 0;
		prefab.root.animationState.loop = true;
		prefab.root.animationState.playbackSpeed = 1.0f;
		prefab.root.hasAnimationClipSet = true;
		CharacterCombatDefinition body{ EcsCombatFaction::Enemy, 80.0f, 80.0f };
		body.hurtboxCenter = { 0.0f, 0.85f, 0.0f };
		body.hurtboxHalfExtents = { 0.48f, 0.85f, 0.48f };
		ApplyCharacterCombatDefinition(prefab.root, body);
		prefab.root.hasRagdoll = true;
		prefab.root.ragdoll.enabled = GetEnvironmentFlag(L"DX12_RAGDOLL", false);
		prefab.root.ragdoll.visualPoseEnabled = GetEnvironmentFlag(L"DX12_RAGDOLL_VISUAL_POSE", false);
		prefab.root.ragdoll.gravity = GetEnvironmentFloat(L"DX12_RAGDOLL_GRAVITY", -18.0f);
		prefab.root.ragdoll.fallSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_FALL_SECONDS", 0.55f);
		prefab.root.ragdoll.settleSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_SETTLE_SECONDS", 2.5f);
		prefab.root.ragdoll.impulseScale = GetEnvironmentFloat(L"DX12_RAGDOLL_IMPULSE", 3.2f);
		prefab.root.ragdoll.boneStrength = GetEnvironmentFloat(L"DX12_RAGDOLL_BONE_STRENGTH", 1.0f);
		ApplyRagdollAdvancedTuning(prefab.root.ragdoll);
		prefab.root.hasSimpleEnemyAi = true;
		prefab.root.simpleEnemyAi.aggroRadius = 7.5f;
		prefab.root.simpleEnemyAi.attackRange = 1.7f;
		prefab.root.simpleEnemyAi.preferredDistance = 1.38f;
		prefab.root.simpleEnemyAi.leashRadius = 10.5f;
		prefab.root.simpleEnemyAi.moveSpeed = 1.35f;
		prefab.root.simpleEnemyAi.backoffSpeed = 0.45f;
		prefab.root.simpleEnemyAi.faceTurnSpeed = 8.0f;
		prefab.root.simpleEnemyAi.attackCooldown = 1.35f;
		prefab.root.hasPingPongMotion = false;
		ApplyEnemyArchetype(prefab.root, "Grunt");
		return prefab;
	}

	EcsPrefabDesc BuildGameplayGirlDisplayPrefab(const GameplayTestLevelAssets& assets, const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = BuildGltfGameplayPrefab(
			assets.girlAsset,
			assets.girlModelPath,
			assets.girlUnitScale,
			"GameplayGirlDisplayPrefab",
			"Gameplay.GirlDisplay",
			position);
		prefab.root.transform.rotationEulerRadians.y = -2.45f;
		prefab.root.animationPlayer.time = 0.35f;
		prefab.root.animationPlayer.phaseOffset = 0.35f;
		prefab.root.animationState.stateTime = 0.35f;
		prefab.root.animationState.clipIndex = 0;
		prefab.root.animationState.currentClip = 0;
		prefab.root.animationState.loop = true;
		prefab.root.animationState.playbackSpeed = 1.0f;
		return prefab;
	}

	bool UsePrimitiveGameplayProps() {
		return DebugSetting_GameplayPrimitiveProps();
	}

	void ConfigureStaticHelmetRenderable(EcsPrefabNodeDesc& node) {
		node.hasStaticMeshRenderable = true;
		node.staticMeshRenderable.visible = true;
		node.hasAssetReference = true;
		node.assetReference.kind = EcsAssetReferenceComponent::Kind::StaticPbr;
		node.hasRepresentation = true;
		node.representation.kind = EcsRepresentationKind::StaticMesh;
		node.representation.visible = true;
	}

	void ConfigurePrimitiveRenderable(EcsPrefabNodeDesc& node, PrimitiveMeshKind kind, const DirectX::XMFLOAT4& color) {
		node.hasPrimitiveRenderable = true;
		node.primitiveRenderable.kind = kind;
		node.primitiveRenderable.color = color;
		node.primitiveRenderable.visible = true;
		node.primitiveRenderable.roughness = 0.82f;
		node.primitiveRenderable.metallic = 0.0f;
		node.hasAssetReference = true;
		node.assetReference.kind = EcsAssetReferenceComponent::Kind::Primitive;
		node.hasRepresentation = true;
		node.representation.kind = EcsRepresentationKind::Primitive;
		node.representation.visible = true;
	}

	EcsPrefabNodeDesc BuildGameplayPrimitiveChild(
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& localScale,
		const DirectX::XMFLOAT4& color,
		float roughness = 0.72f,
		float metallic = 0.0f) {
		EcsPrefabNodeDesc child = {};
		child.name = name ? name : "Gameplay.VisualChild";
		child.hasTransform = true;
		child.transform.position = localPosition;
		child.transform.scale = localScale;
		child.hasVisibility = true;
		child.visibility.visible = true;
		ConfigurePrimitiveRenderable(child, kind, color);
		child.primitiveRenderable.roughness = roughness;
		child.primitiveRenderable.metallic = metallic;
		child.hasTags = true;
		child.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		child.hasLayer = true;
		child.layer.layer = 0;
		return child;
	}

	void AppendRestPointBonfireChildren(EcsPrefabNodeDesc& root) {
		root.children.push_back(BuildGameplayPrimitiveChild(
			"RestPoint.Bonfire.EmberBowl",
			PrimitiveMeshKind::Cylinder,
			{ 0.0f, 0.22f, 0.0f },
			{ 0.58f, 0.18f, 0.58f },
			{ 0.28f, 0.16f, 0.08f, 1.0f },
			0.88f));
		root.children.push_back(BuildGameplayPrimitiveChild(
			"RestPoint.Bonfire.FlameCore",
			PrimitiveMeshKind::Cone,
			{ 0.0f, 0.66f, 0.0f },
			{ 0.34f, 0.82f, 0.34f },
			{ 1.0f, 0.46f, 0.08f, 0.92f },
			0.35f));
		root.children.push_back(BuildGameplayPrimitiveChild(
			"RestPoint.Bonfire.FlameGlow",
			PrimitiveMeshKind::Sphere,
			{ 0.0f, 0.92f, 0.0f },
			{ 0.46f, 0.32f, 0.46f },
			{ 1.0f, 0.72f, 0.22f, 0.58f },
			0.25f));
		root.children.push_back(BuildGameplayPrimitiveChild(
			"RestPoint.Bonfire.SmokeMarker",
			PrimitiveMeshKind::Sphere,
			{ 0.0f, 1.42f, 0.0f },
			{ 0.52f, 0.42f, 0.52f },
			{ 0.48f, 0.54f, 0.58f, 0.30f },
			0.96f));
	}

	EcsPrefabDesc BuildGameplayEnemyProxyPrefab(const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayEnemyProxyPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = "Gameplay.EnemyProxy";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = { 0.68f, 1.45f, 0.68f };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Capsule, { 0.95f, 0.22f, 0.14f, 1.0f });
		prefab.root.primitiveRenderable.roughness = 0.64f;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		CharacterCombatDefinition body{ EcsCombatFaction::Enemy, 80.0f, 80.0f };
		body.hurtboxCenter = { 0.0f, 0.75f, 0.0f };
		body.hurtboxHalfExtents = { 0.48f, 0.78f, 0.48f };
		ApplyCharacterCombatDefinition(prefab.root, body);
		prefab.root.hasSimpleEnemyAi = true;
		prefab.root.simpleEnemyAi.aggroRadius = 7.5f;
		prefab.root.simpleEnemyAi.attackRange = 1.7f;
		prefab.root.simpleEnemyAi.preferredDistance = 1.38f;
		prefab.root.simpleEnemyAi.leashRadius = 10.5f;
		prefab.root.simpleEnemyAi.moveSpeed = 1.35f;
		prefab.root.simpleEnemyAi.backoffSpeed = 0.45f;
		prefab.root.simpleEnemyAi.faceTurnSpeed = 8.0f;
		prefab.root.simpleEnemyAi.attackCooldown = 1.35f;
		ApplyEnemyArchetype(prefab.root, "Grunt");
		return prefab;
	}

	void ConfigureBoxCollider(EcsPrefabNodeDesc& node, const DirectX::XMFLOAT3& halfExtents, bool trigger = false) {
		node.hasCollider = true;
		node.collider.shape = EcsColliderShape::Box;
		node.collider.halfExtents = halfExtents;
		node.collider.isTrigger = trigger;
		node.collider.role = trigger ? PhysicsColliderRole::Trigger : PhysicsColliderRole::Wall;
		node.collider.enabled = true;
	}

	void ConfigureSphereCollider(EcsPrefabNodeDesc& node, float radius, bool trigger = false) {
		node.hasCollider = true;
		node.collider.shape = EcsColliderShape::Sphere;
		node.collider.radius = radius;
		node.collider.isTrigger = trigger;
		node.collider.role = trigger ? PhysicsColliderRole::Trigger : PhysicsColliderRole::Wall;
		node.collider.enabled = true;
	}

	void ConfigureCapsuleCollider(EcsPrefabNodeDesc& node, float radius, float height, bool trigger = false) {
		node.hasCollider = true;
		node.collider.shape = EcsColliderShape::Capsule;
		node.collider.radius = radius;
		node.collider.height = height;
		node.collider.isTrigger = trigger;
		node.collider.role = trigger ? PhysicsColliderRole::Trigger : PhysicsColliderRole::Wall;
		node.collider.enabled = true;
	}

	void ConfigureColliderRole(EcsPrefabNodeDesc& node, PhysicsColliderRole role) {
		if (!node.hasCollider) {
			return;
		}
		node.collider.role = role;
		node.collider.isTrigger = role == PhysicsColliderRole::Trigger;
		node.collider.materialId = role == PhysicsColliderRole::Trigger ? PhysicsMaterialId::Default : PhysicsMaterialId::StaticWorld;
		node.collider.useMaterialPreset = role != PhysicsColliderRole::Trigger;
		node.collider.collisionLayer = DefaultPhysicsCollisionLayer(node.collider.role,
			node.hasRigidBody ? (node.rigidBody.type == EcsPhysicsBodyType::Dynamic ? PhysicsBodyType::Dynamic :
				node.rigidBody.type == EcsPhysicsBodyType::Kinematic ? PhysicsBodyType::Kinematic : PhysicsBodyType::Static) : PhysicsBodyType::Static,
			node.collider.isTrigger);
		node.collider.collisionMask = DefaultPhysicsCollisionMask(node.collider.collisionLayer);
		node.collider.overrideCollisionLayer = true;
	}

	void ConfigureRigidBody(EcsPrefabNodeDesc& node, EcsPhysicsBodyType type, bool useGravity = false, float mass = 1.0f) {
		node.hasRigidBody = true;
		node.rigidBody.type = type;
		node.rigidBody.useGravity = useGravity;
		node.rigidBody.mass = mass;
		node.rigidBody.autoMassFromDensity = false;
		node.rigidBody.enabled = true;
		if (node.hasCollider) {
			node.collider.collisionLayer = DefaultPhysicsCollisionLayer(node.collider.role,
				type == EcsPhysicsBodyType::Dynamic ? PhysicsBodyType::Dynamic :
				type == EcsPhysicsBodyType::Kinematic ? PhysicsBodyType::Kinematic : PhysicsBodyType::Static,
				node.collider.isTrigger);
			node.collider.collisionMask = DefaultPhysicsCollisionMask(node.collider.collisionLayer);
			node.collider.overrideCollisionLayer = true;
		}
	}

	void ConfigureRigidBodyVelocity(EcsPrefabNodeDesc& node,
		const DirectX::XMFLOAT3& linearVelocity,
		const DirectX::XMFLOAT3& angularVelocity = { 0.0f, 0.0f, 0.0f }) {
		if (!node.hasRigidBody) {
			return;
		}
		node.rigidBody.linearVelocity = linearVelocity;
		node.rigidBody.angularVelocity = angularVelocity;
	}

	void ConfigureRigidBodyMaterial(EcsPrefabNodeDesc& node,
		float friction,
		float restitution,
		float linearDamping = 0.05f,
		float angularDamping = 0.05f,
		bool allowSleeping = true) {
		if (!node.hasRigidBody) {
			return;
		}
		node.rigidBody.friction = friction;
		node.rigidBody.restitution = restitution;
		node.rigidBody.linearDamping = linearDamping;
		node.rigidBody.angularDamping = angularDamping;
		node.rigidBody.allowSleeping = allowSleeping;
		node.rigidBody.useMaterialPreset = false;
		node.rigidBody.autoMassFromDensity = false;
	}

	void ConfigureRigidBodyMaterialPreset(EcsPrefabNodeDesc& node, PhysicsMaterialId materialId) {
		if (!node.hasRigidBody) {
			return;
		}
		const PhysicsMaterialPreset& preset = GetPhysicsMaterialPreset(materialId);
		node.rigidBody.materialId = materialId;
		node.rigidBody.friction = preset.friction;
		node.rigidBody.restitution = preset.restitution;
		node.rigidBody.linearDamping = preset.linearDamping;
		node.rigidBody.angularDamping = preset.angularDamping;
		node.rigidBody.allowSleeping = preset.allowSleeping;
		node.rigidBody.useMaterialPreset = true;
		node.rigidBody.autoMassFromDensity = preset.autoMassFromDensity;
	}

	void ConfigurePingPongMotion(EcsPrefabNodeDesc& node,
		const DirectX::XMFLOAT3& axis,
		float amplitude,
		float speed,
		float phase = 0.0f,
		float yawSpeed = 0.0f) {
		if (!node.hasTransform) {
			return;
		}
		node.hasPingPongMotion = true;
		node.pingPongMotion.origin = node.transform.position;
		node.pingPongMotion.axis = axis;
		node.pingPongMotion.amplitude = amplitude;
		node.pingPongMotion.speed = speed;
		node.pingPongMotion.phase = phase;
		node.pingPongMotion.yawSpeed = yawSpeed;
	}

	PrimitiveMeshKind PrimitiveKindForInteractable(EcsInteractableKind kind) {
		switch (kind) {
		case EcsInteractableKind::Pickup:
			return PrimitiveMeshKind::Sphere;
		case EcsInteractableKind::SpawnPrefab:
			return PrimitiveMeshKind::Cylinder;
		case EcsInteractableKind::ToggleVisibility:
			return PrimitiveMeshKind::Cube;
		case EcsInteractableKind::Portal:
			return PrimitiveMeshKind::Cylinder;
		case EcsInteractableKind::ToggleDoor:
		default:
			return PrimitiveMeshKind::Cube;
		}
	}

	DirectX::XMFLOAT4 PrimitiveColorForInteractable(EcsInteractableKind kind) {
		switch (kind) {
		case EcsInteractableKind::Pickup:
			return { 0.20f, 0.85f, 0.42f, 1.0f };
		case EcsInteractableKind::SpawnPrefab:
			return { 0.95f, 0.62f, 0.22f, 1.0f };
		case EcsInteractableKind::ToggleVisibility:
			return { 0.30f, 0.58f, 0.95f, 1.0f };
		case EcsInteractableKind::Portal:
			return { 0.15f, 0.78f, 0.95f, 1.0f };
		case EcsInteractableKind::ToggleDoor:
		default:
			return { 0.76f, 0.78f, 0.72f, 1.0f };
		}
	}

	EcsPrefabDesc BuildGameplayFloorPrefab() {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayFloorPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = "Gameplay.Floor";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = { 0.0f, -0.02f, 6.0f };
		prefab.root.transform.scale = { 18.0f, 1.0f, 18.0f };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Plane, { 0.18f, 0.26f, 0.28f, 1.0f });
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		ConfigureBoxCollider(prefab.root, { 0.5f, 0.04f, 0.5f });
		ConfigureColliderRole(prefab.root, PhysicsColliderRole::Ground);
		return prefab;
	}

	bool ShouldSpawnGameplayFloor() {
		return GetEnvironmentFlag(L"DX12_GAMEPLAY_FLOOR", !DebugSetting_Terrain());
	}

EcsPrefabDesc BuildGameplayLevelPrimitive(const char* name,
	PrimitiveMeshKind primitiveKind,
	const DirectX::XMFLOAT3& position,
	const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
	EcsColliderShape colliderShape,
	PhysicsColliderRole role,
	bool hasCollider = true,
	bool hasRenderable = true,
	const std::wstring& emissiveTexturePath = {}) {
		EcsPrefabDesc prefab = {};
		prefab.name = name && name[0] ? name : "GameplayLevelPrimitive";
		prefab.root.sourceId = 1;
		prefab.root.name = name && name[0] ? name : "Gameplay.LevelPrimitive";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = scale;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		if (hasRenderable) {
			ConfigurePrimitiveRenderable(prefab.root, primitiveKind, color);
			if (!emissiveTexturePath.empty()) {
				prefab.root.primitiveRenderable.emissiveTexturePath = emissiveTexturePath;
				prefab.root.primitiveRenderable.materialFlags |= PrimitiveMaterialFlag_EmissiveTexture;
			}
		}
		else {
			prefab.root.hasRepresentation = true;
			prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
			prefab.root.representation.visible = false;
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Demo;
		if (hasRenderable) {
			prefab.root.tags.mask |= EcsBuiltInTags::Renderable;
		}
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		if (hasCollider) {
			switch (colliderShape) {
			case EcsColliderShape::Sphere:
				ConfigureSphereCollider(prefab.root, 0.5f);
				break;
			case EcsColliderShape::Capsule:
				ConfigureCapsuleCollider(prefab.root, 0.5f, 2.0f);
				break;
			case EcsColliderShape::Box:
			default:
				ConfigureBoxCollider(prefab.root, { 0.5f, 0.5f, 0.5f });
				break;
			}
			ConfigureColliderRole(prefab.root, role);
			ConfigureRigidBody(prefab.root, EcsPhysicsBodyType::Static);
			ConfigureRigidBodyMaterialPreset(prefab.root, PhysicsMaterialId::StaticWorld);
		}
		return prefab;
	}

	EcsPrefabDesc BuildGameplayLevelPointLight(const GameplayLevelPointLightDesc& desc) {
		EcsPrefabDesc prefab = {};
		prefab.name = desc.name.empty() ? "Gameplay.LevelPointLight" : desc.name;
		prefab.root.sourceId = 1;
		prefab.root.name = prefab.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = desc.enabled;
		prefab.root.hasPointLight = true;
		prefab.root.pointLight.color = desc.color;
		prefab.root.pointLight.radius = desc.radius;
		prefab.root.pointLight.intensity = desc.intensity;
		prefab.root.pointLight.enabled = desc.enabled;
		prefab.root.pointLight.castShadows = desc.castShadows;
		prefab.root.pointLight.fixtureVolume = desc.fixtureVolume;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		prefab.root.hasRepresentation = true;
		prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
		prefab.root.representation.visible = false;
		return prefab;
	}

	EcsSpawnResult SpawnGameplayVoxelActorInternal(EcsWorld& world, const GameplayVoxelActorDesc& desc) {
		const auto prefab = BuildVoxelActorPrefab(desc);
		return prefab ? world.SpawnPrefab(*prefab) : EcsSpawnResult{};
	}

	EcsPrefabDesc BuildStaticPropPrefab(const GameplayLevelStaticPropDesc& desc, float scale, float interactableRange) {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayStaticPropPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = desc.name.empty() ? "Gameplay.DamagedHelmet" : desc.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		const float propScale = scale * (std::max)(0.05f, desc.scaleMultiplier);
		prefab.root.transform.scale = { propScale, propScale, propScale };
		prefab.root.transform.rotationEulerRadians.y = desc.yaw;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		if (desc.hasRenderable) {
			if (UsePrimitiveGameplayProps()) {
				const PrimitiveMeshKind primitiveKind = PrimitiveKindForInteractable(desc.kind);
				ConfigurePrimitiveRenderable(prefab.root, primitiveKind, PrimitiveColorForInteractable(desc.kind));
				if (primitiveKind == PrimitiveMeshKind::Sphere) {
					ConfigureSphereCollider(prefab.root, 0.55f);
				}
				else {
					ConfigureBoxCollider(prefab.root, { 0.55f, 0.55f, 0.55f });
				}
				ConfigureRigidBody(prefab.root, EcsPhysicsBodyType::Kinematic);
				ConfigureColliderRole(prefab.root, PhysicsColliderRole::Kinematic);
			}
			else {
				ConfigureStaticHelmetRenderable(prefab.root);
			}
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = (desc.hasRenderable ? EcsBuiltInTags::Renderable : 0u) | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		if (desc.idleMotion) {
			prefab.root.hasPingPongMotion = true;
			prefab.root.pingPongMotion.origin = desc.position;
			prefab.root.pingPongMotion.axis = { 0.0f, 0.0f, 1.0f };
			prefab.root.pingPongMotion.amplitude = 0.35f;
			prefab.root.pingPongMotion.speed = 0.45f + std::fabs(desc.yaw) * 0.12f;
		}
		prefab.root.hasInteractable = true;
		prefab.root.interactable.kind = desc.kind;
		prefab.root.interactable.range = interactableRange * (std::max)(0.10f, desc.interactableRangeMultiplier);
		prefab.root.interactable.cooldownSeconds = 0.35f;
		prefab.root.interactable.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		if (const char* verb = IsekaiPromptVerbForLabel(prefab.root.interactable.debugLabel, desc.kind)) {
			prefab.root.interactable.promptVerb = verb;
		}
		if (const char* hint = IsekaiPromptHintForLabel(prefab.root.interactable.debugLabel)) {
			prefab.root.interactable.promptHint = hint;
		}
		if (desc.kind == EcsInteractableKind::SpawnPrefab) {
			prefab.root.interactable.spawnKind = EcsInteractableSpawnKind::StaticPbr;
			prefab.root.interactable.spawnOffset = { 0.0f, 0.0f, 1.6f };
			prefab.root.interactable.spawnScale = { scale * 0.75f, scale * 0.75f, scale * 0.75f };
			prefab.root.interactable.spawnCount = 1;
		}
		else if (desc.kind == EcsInteractableKind::Pickup) {
			prefab.root.interactable.oneShot = desc.oneShot;
		}
		return prefab;
	}

	EcsPrefabDesc BuildDoorPrefab(const GameplayLevelDoorDesc& desc, float scale, float interactableRange) {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayDoorPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = desc.name.empty() ? "Door.Gate" : desc.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		prefab.root.transform.scale = UsePrimitiveGameplayProps()
			? DirectX::XMFLOAT3{ 1.35f * desc.scaleMultiplier, 1.90f * desc.scaleMultiplier, 0.25f * desc.scaleMultiplier }
			: DirectX::XMFLOAT3{ scale * desc.scaleMultiplier, scale * desc.scaleMultiplier, scale * desc.scaleMultiplier };
		prefab.root.transform.rotationEulerRadians.y = desc.yaw;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		if (UsePrimitiveGameplayProps()) {
			ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Cube, { 0.72f, 0.74f, 0.70f, 1.0f });
			ConfigureBoxCollider(prefab.root, { 0.5f, 0.5f, 0.5f });
			ConfigureRigidBody(prefab.root, EcsPhysicsBodyType::Kinematic);
			ConfigureColliderRole(prefab.root, PhysicsColliderRole::Kinematic);
		}
		else {
			ConfigureStaticHelmetRenderable(prefab.root);
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		prefab.root.hasInteractable = true;
		prefab.root.interactable.kind = EcsInteractableKind::ToggleDoor;
		prefab.root.interactable.range = interactableRange;
		prefab.root.interactable.cooldownSeconds = 0.25f;
		prefab.root.interactable.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		prefab.root.hasDoor = true;
		prefab.root.door.speed = desc.speed;
		prefab.root.door.openOffset = desc.openOffset;
		prefab.root.door.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		return prefab;
	}

	EcsPrefabDesc BuildPortalPrefab(const GameplayLevelPortalDesc& desc, float scale, float interactableRange) {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayPortalPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = desc.name.empty() ? "Portal.Home" : desc.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		prefab.root.transform.scale = UsePrimitiveGameplayProps()
			? DirectX::XMFLOAT3{ 0.95f * desc.scaleMultiplier, 0.16f * desc.scaleMultiplier, 0.95f * desc.scaleMultiplier }
			: DirectX::XMFLOAT3{ scale * desc.scaleMultiplier, scale * desc.scaleMultiplier, scale * desc.scaleMultiplier };
		prefab.root.transform.rotationEulerRadians.y = desc.yaw;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		if (UsePrimitiveGameplayProps()) {
			ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Cylinder, PrimitiveColorForInteractable(EcsInteractableKind::Portal));
			ConfigureBoxCollider(prefab.root, { 0.5f, 0.25f, 0.5f }, true);
			ConfigureColliderRole(prefab.root, PhysicsColliderRole::Trigger);
		}
		else {
			ConfigureStaticHelmetRenderable(prefab.root);
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		prefab.root.hasInteractable = true;
		prefab.root.interactable.kind = EcsInteractableKind::Portal;
		prefab.root.interactable.range = interactableRange * (std::max)(0.10f, desc.interactableRangeMultiplier);
		prefab.root.interactable.focusPriority = 2.5f;
		prefab.root.interactable.cooldownSeconds = 0.35f;
		prefab.root.interactable.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		prefab.root.hasPortal = true;
		prefab.root.portal.destination = desc.destination;
		prefab.root.portal.destinationYaw = desc.destinationYaw;
		prefab.root.portal.cooldownSeconds = desc.cooldownSeconds;
		prefab.root.portal.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		return prefab;
	}

	EcsPrefabDesc BuildTriggerPrefab(const GameplayLevelTriggerDesc& desc, float scale) {
		EcsPrefabDesc prefab = {};
		prefab.name = "GameplayDoorTriggerPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = desc.name.empty() ? "Trigger.Volume" : desc.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = desc.position;
		prefab.root.transform.scale = { scale * desc.scaleMultiplier, scale * desc.scaleMultiplier, scale * desc.scaleMultiplier };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		if (!UsePrimitiveGameplayProps()) {
			ConfigureStaticHelmetRenderable(prefab.root);
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Trigger | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		if (UsePrimitiveGameplayProps()) {
			prefab.root.hasRepresentation = true;
			prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
			prefab.root.representation.visible = false;
		}
		prefab.root.hasTriggerVolume = true;
		prefab.root.triggerVolume.halfExtents = desc.halfExtents;
		prefab.root.triggerVolume.action = desc.action;
		prefab.root.triggerVolume.debugLabel = desc.label.empty() ? prefab.root.name : desc.label;
		ConfigureBoxCollider(prefab.root, desc.halfExtents, true);
		ConfigureColliderRole(prefab.root, PhysicsColliderRole::Trigger);
		return prefab;
	}

	EcsPrefabDesc BuildPhysicsZooPrimitive(const char* name,
		PrimitiveMeshKind primitiveKind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		EcsColliderShape colliderShape,
		PhysicsColliderRole role,
		EcsPhysicsBodyType bodyType = EcsPhysicsBodyType::Static,
		bool visible = true,
		bool useGravity = false,
		float mass = 1.0f) {
		EcsPrefabDesc prefab = {};
		prefab.name = name ? name : "PhysicsZooPrimitive";
		prefab.root.sourceId = 1;
		prefab.root.name = name ? name : "Physics.Zoo";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = scale;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = visible;
		if (visible) {
			ConfigurePrimitiveRenderable(prefab.root, primitiveKind, color);
		}
		else {
			prefab.root.hasRepresentation = true;
			prefab.root.representation.kind = EcsRepresentationKind::LightweightProxy;
			prefab.root.representation.visible = false;
		}
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Demo | EcsBuiltInTags::Physics;
		if (visible) {
			prefab.root.tags.mask |= EcsBuiltInTags::Renderable;
		}
		if (role == PhysicsColliderRole::Trigger) {
			prefab.root.tags.mask |= EcsBuiltInTags::Trigger;
		}
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		switch (colliderShape) {
		case EcsColliderShape::Sphere:
			ConfigureSphereCollider(prefab.root, 0.5f, role == PhysicsColliderRole::Trigger);
			break;
		case EcsColliderShape::Capsule:
			ConfigureCapsuleCollider(prefab.root, 0.5f, 2.0f, role == PhysicsColliderRole::Trigger);
			break;
		case EcsColliderShape::Box:
		default:
			ConfigureBoxCollider(prefab.root, { 0.5f, 0.5f, 0.5f }, role == PhysicsColliderRole::Trigger);
			break;
		}
		ConfigureColliderRole(prefab.root, role);
		ConfigureRigidBody(prefab.root, bodyType, useGravity, mass);
		return prefab;
	}

	EcsPrefabDesc BuildCombatTrainingDummyPrefab(const DirectX::XMFLOAT3& position) {
		EcsPrefabDesc prefab = {};
		prefab.name = "CombatTrainingDummyPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = "Combat.TrainingDummy";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = { 0.75f, 1.65f, 0.75f };
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Capsule, { 0.92f, 0.48f, 0.20f, 1.0f });
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasLayer = true;
		prefab.root.layer.layer = 0;
		ConfigureCapsuleCollider(prefab.root, 0.5f, 1.65f);
		ConfigureColliderRole(prefab.root, PhysicsColliderRole::Kinematic);
		ConfigureRigidBody(prefab.root, EcsPhysicsBodyType::Kinematic);
		ConfigureRigidBodyMaterialPreset(prefab.root, PhysicsMaterialId::StaticWorld);
		CharacterCombatDefinition body{ EcsCombatFaction::Enemy, 180.0f, 100.0f };
		body.hurtboxCenter = { 0.0f, 0.55f, 0.0f };
		body.hurtboxHalfExtents = { 0.55f, 0.75f, 0.55f };
		ApplyCharacterCombatDefinition(prefab.root, body);
		prefab.root.hasRagdoll = true;
		prefab.root.ragdoll.enabled = GetEnvironmentFlag(L"DX12_RAGDOLL", false);
		prefab.root.ragdoll.visualPoseEnabled = false;
		prefab.root.ragdoll.gravity = GetEnvironmentFloat(L"DX12_RAGDOLL_GRAVITY", -18.0f);
		prefab.root.ragdoll.fallSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_FALL_SECONDS", 0.55f);
		prefab.root.ragdoll.settleSeconds = GetEnvironmentFloat(L"DX12_RAGDOLL_SETTLE_SECONDS", 2.5f);
		prefab.root.ragdoll.impulseScale = GetEnvironmentFloat(L"DX12_RAGDOLL_IMPULSE", 3.2f);
		prefab.root.ragdoll.boneStrength = GetEnvironmentFloat(L"DX12_RAGDOLL_BONE_STRENGTH", 1.0f);
		ApplyRagdollAdvancedTuning(prefab.root.ragdoll);
		ApplyEnemyArchetype(prefab.root, "TrainingDummy");
		return prefab;
	}

	EcsPrefabDesc BuildCombatEncounterPrefab(const DirectX::XMFLOAT3& center, float radius, float activationRadius, const char* label) {
		EcsPrefabDesc prefab = {};
		prefab.name = "CombatEncounterPrefab";
		prefab.root.sourceId = 1;
		prefab.root.name = label && label[0] ? label : "Encounter.CombatArena";
		prefab.root.hasTransform = true;
		prefab.root.transform.position = center;
		prefab.root.hasEncounter = true;
		prefab.root.encounter.radius = radius;
		prefab.root.encounter.activationRadius = activationRadius;
		prefab.root.encounter.label = label && label[0] ? label : "CombatArena";
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Demo;
		return prefab;
	}

	struct ArenaRosterSpec {
		const char* label = "Unit";
		GameplayVoxelActorRole role = GameplayVoxelActorRole::Adventurer;
		EcsVoxelSpecies species = EcsVoxelSpecies::Human;
		EcsVoxelProfession profession = EcsVoxelProfession::Adventurer;
		float maxHealth = 60.0f;
		float maxStamina = 60.0f;
		float aggroRadius = 18.0f;
		float attackRange = 1.55f;
		float preferredDistance = 1.25f;
		float leashRadius = 26.0f;
		float moveSpeed = 2.5f;
		float attackCooldown = 1.6f;
		float decisionSkill = 0.65f;
		float repositionChance = 0.50f;
		bool ranged = false;
		float projectileSpeed = 14.0f;
		float projectileDamage = 18.0f;
		float projectileRadius = 0.16f;
		float projectileLifetime = 3.0f;
		float projectileLaunchHeight = 1.25f;
		float projectileLaunchForward = 0.45f;
		float projectileTrailInterval = 0.035f;
		int allowSweep = 1;
		int allowPunch = 0;
		int allowJump = 0;
		EcsProjectileKind projectileKind = EcsProjectileKind::Arrow;
	};

	const ArenaRosterSpec kArenaRosterSpecs[kGameplayArenaRosterArchetypeCount] = {
		{ "Goblin", GameplayVoxelActorRole::GoblinPlaceholder, EcsVoxelSpecies::Goblin, EcsVoxelProfession::Bandit,
			42.0f, 52.0f, 18.0f, 1.55f, 1.20f, 26.0f, 3.15f, 1.35f, 0.78f, 0.72f,
			false, 14.0f, 18.0f, 0.16f, 3.0f, 1.25f, 0.45f, 0.035f, 1, 1, 1 },
		{ "Bandit", GameplayVoxelActorRole::Bandit, EcsVoxelSpecies::Human, EcsVoxelProfession::Bandit,
			70.0f, 64.0f, 18.0f, 1.60f, 1.28f, 24.0f, 2.75f, 1.55f, 0.68f, 0.58f,
			false, 14.0f, 18.0f, 0.16f, 3.0f, 1.25f, 0.45f, 0.035f, 1, 1, 0 },
		{ "Slime", GameplayVoxelActorRole::Slime, EcsVoxelSpecies::Slime, EcsVoxelProfession::Civilian,
			55.0f, 58.0f, 16.0f, 1.60f, 1.20f, 22.0f, 2.20f, 1.80f, 0.58f, 0.46f,
			false, 14.0f, 18.0f, 0.16f, 3.0f, 1.25f, 0.45f, 0.035f, 1, 1, 1 },
		{ "Guard", GameplayVoxelActorRole::Guard, EcsVoxelSpecies::Human, EcsVoxelProfession::Guard,
			95.0f, 76.0f, 18.0f, 1.65f, 1.30f, 26.0f, 2.35f, 1.65f, 0.72f, 0.40f,
			false, 14.0f, 18.0f, 0.16f, 3.0f, 1.25f, 0.45f, 0.035f, 1, 1, 0 },
		{ "Ranger", GameplayVoxelActorRole::Adventurer, EcsVoxelSpecies::Human, EcsVoxelProfession::Ranger,
			72.0f, 70.0f, 24.0f, 10.0f, 7.0f, 30.0f, 2.45f, 1.75f, 0.82f, 0.70f,
			true, 16.0f, 18.0f, 0.16f, 3.0f, 1.35f, 0.45f, 0.035f, 0, 0, 0 },
		{ "Arcanist", GameplayVoxelActorRole::Adventurer, EcsVoxelSpecies::Human, EcsVoxelProfession::Arcanist,
			68.0f, 82.0f, 24.0f, 11.0f, 7.5f, 30.0f, 2.20f, 2.20f, 0.88f, 0.78f,
			true, 12.0f, 24.0f, 0.22f, 3.5f, 1.35f, 0.45f, 0.040f, 0, 0, 0, EcsProjectileKind::MagicBolt },
		{ "Greatsword", GameplayVoxelActorRole::Adventurer, EcsVoxelSpecies::Orc },
		{ "Shieldbearer", GameplayVoxelActorRole::Guard, EcsVoxelSpecies::Halfling },
		{ "Longbow", GameplayVoxelActorRole::Adventurer, EcsVoxelSpecies::Foxfolk },
		{ "AxeWarden" }, { "FrostInvoker" }, { "ReedPriest" }, { "Husk" },
		{ "Woodcutter" }, { "LevyBow" }
	};

	bool GameplayArenaRegistryMatchesWorld(const EcsWorld& world) {
		// Compare the saved address only; it may refer to a destroyed world.
		return gGameplayArenaOwnerWorld == &world &&
			gGameplayArenaOwnerEpoch == world.GetWorldLifetimeEpoch();
	}

	void DestroyGameplayArena(EcsWorld& world) {
		if (GameplayArenaRegistryMatchesWorld(world)) {
			for (const EcsEntity root : gGameplayArenaEntities) {
				if (root.IsValid() && world.IsAlive(root)) {
					world.DestroyEntityHierarchy(root);
				}
			}
		}
		gGameplayArenaEntities.clear();
		gGameplayArenaOwnerWorld = nullptr;
		gGameplayArenaOwnerEpoch = 0;
		gGameplayArenaEncounter = {};
		gGameplayArenaActive = false;
		gGameplayArenaActiveAllyCount = 0;
		gGameplayArenaActiveEnemyCount = 0;
	}

	void SpawnVerticalSliceLevelGeometry(EcsWorld& world, GameplayTestLevelSpawnResult& result) {
		struct LevelPrimitiveDesc {
			const char* name;
			PrimitiveMeshKind primitiveKind;
			DirectX::XMFLOAT3 position;
			DirectX::XMFLOAT3 scale;
			DirectX::XMFLOAT4 color;
			EcsColliderShape colliderShape;
			PhysicsColliderRole role;
			bool hasCollider;
		};

		const LevelPrimitiveDesc primitives[] = {
			{ "Level01.ArenaBackWall", PrimitiveMeshKind::Cube, { 0.0f, 0.90f, 14.0f }, { 7.0f, 1.80f, 0.35f }, { 0.38f, 0.48f, 0.52f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Wall, true },
			{ "Level01.LeftBoundary", PrimitiveMeshKind::Cube, { -4.8f, 0.45f, 5.6f }, { 0.32f, 0.90f, 8.8f }, { 0.26f, 0.42f, 0.46f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Wall, true },
			{ "Level01.RightBoundary", PrimitiveMeshKind::Cube, { 4.8f, 0.45f, 5.6f }, { 0.32f, 0.90f, 8.8f }, { 0.26f, 0.42f, 0.46f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Wall, true },
			{ "Level01.LeftLowCover", PrimitiveMeshKind::Cube, { -2.35f, 0.34f, 4.0f }, { 1.75f, 0.68f, 0.55f }, { 0.50f, 0.40f, 0.31f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Wall, true },
			{ "Level01.RightLowCover", PrimitiveMeshKind::Cube, { 2.25f, 0.34f, 5.7f }, { 1.65f, 0.68f, 0.55f }, { 0.50f, 0.40f, 0.31f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Wall, true },
			{ "Level01.GateStep", PrimitiveMeshKind::Cube, { 0.0f, 0.14f, 8.1f }, { 2.25f, 0.28f, 1.35f }, { 0.28f, 0.52f, 0.42f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Ground, true },
			{ "Level01.PortalPlinth", PrimitiveMeshKind::Cylinder, { -3.25f, 0.12f, 12.6f }, { 1.25f, 0.24f, 1.25f }, { 0.18f, 0.58f, 0.72f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Ground, true }
		};

		for (const LevelPrimitiveDesc& primitive : primitives) {
			world.SpawnPrefab(BuildGameplayLevelPrimitive(
				primitive.name,
				primitive.primitiveKind,
				primitive.position,
				primitive.scale,
				primitive.color,
				primitive.colliderShape,
				primitive.role,
				primitive.hasCollider));
			++result.staticPropCount;
		}
	}

	EcsEntity SpawnLevelFlowController(
		EcsWorld& world,
		const GameplayTestLevelDesc& desc,
		EcsEntity player,
		EcsEntity encounter,
		EcsEntity door,
		EcsEntity portal) {
		EcsEntity entity = world.CreateEntity("Level.Flow");
		EcsTransformComponent transform = {};
		transform.position = desc.playerStart;
		world.AddTransform(entity, transform);

		EcsLevelFlowComponent flow = {};
		flow.levelName = desc.name;
		flow.player = player;
		flow.encounter = encounter;
		flow.door = door;
		flow.portal = portal;
		flow.checkpointPosition = desc.playerStart;
		flow.checkpointYaw = 0.0f;
		flow.respawnDelaySeconds = GetEnvironmentFloat(L"DX12_GAMEPLAY_RESPAWN_DELAY", 1.65f);
		flow.objectiveLabel = "Enter the training arena";
		world.AddLevelFlow(entity, flow);

		if (portal.IsValid()) {
			if (EcsPortalComponent* portalComponent = world.GetPortal(portal)) {
				portalComponent->enabled = false;
				portalComponent->cooldownRemaining = 0.0f;
			}
			if (EcsInteractableComponent* interactable = world.GetInteractable(portal)) {
				interactable->enabled = false;
				interactable->consumed = false;
			}
		}
		if (door.IsValid()) {
			if (EcsDoorComponent* doorComponent = world.GetDoor(door)) {
				doorComponent->open = false;
				doorComponent->progress = 0.0f;
			}
		}
		return entity;
	}

	bool ShouldSpawnRuinTrialRoute() {
		return GetEnvironmentFlag(L"DX12_RUIN_TRIAL", true);
	}

	EcsPrefabDesc BuildRouteMarkerPrefab(
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT4& color,
		EcsRouteNodeRole role,
		float radius,
		const char* label,
		const char* message = nullptr) {
		EcsPrefabDesc prefab = {};
		prefab.name = name ? name : "Route.Marker";
		prefab.root.sourceId = 1;
		prefab.root.name = prefab.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = scale;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, kind, color);
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		prefab.root.hasRouteNode = true;
		prefab.root.routeNode.role = role;
		prefab.root.routeNode.radius = radius;
		prefab.root.routeNode.label = label && label[0] ? label : prefab.name;
		prefab.root.routeNode.message = message && message[0] ? message : "";
		if (role == EcsRouteNodeRole::RestPoint) {
			prefab.root.primitiveRenderable.color = { 0.95f, 0.48f, 0.14f, 1.0f };
			prefab.root.primitiveRenderable.roughness = 0.44f;
			AppendRestPointBonfireChildren(prefab.root);
		}
		if (role == EcsRouteNodeRole::RestPoint || role == EcsRouteNodeRole::Relic || role == EcsRouteNodeRole::Echo || role == EcsRouteNodeRole::Exit) {
			prefab.root.hasCollider = true;
			prefab.root.collider.shape = EcsColliderShape::Box;
			prefab.root.collider.halfExtents = { 0.5f, 0.5f, 0.5f };
			prefab.root.collider.role = PhysicsColliderRole::Trigger;
			prefab.root.collider.isTrigger = true;
			prefab.root.collider.materialId = PhysicsMaterialId::Default;
			prefab.root.hasTriggerVolume = true;
			prefab.root.triggerVolume.halfExtents = { 0.5f, 0.5f, 0.5f };
			prefab.root.triggerVolume.action = EcsTriggerActionKind::None;
			prefab.root.triggerVolume.debugLabel = prefab.root.routeNode.label;
			prefab.root.tags.mask |= EcsBuiltInTags::Trigger;
		}
		return prefab;
	}

	// Arena battles are launched from a developer-facing selector, but the
	// resulting space must still read like an authored game node.  Reuse the
	// route-node contract (root anchor + readable landmark) and attach the
	// encounter controller to that same node instead of spawning a debug slab
	// with a detached trigger.
	EcsPrefabDesc BuildArenaCombatNodePrefab(
		const DirectX::XMFLOAT3& center,
		GameplayArenaBattleMode mode) {
		const bool legion = mode == GameplayArenaBattleMode::Legion;
		const DirectX::XMFLOAT4 signalColor = legion
			? DirectX::XMFLOAT4{ 0.96f, 0.52f, 0.16f, 1.0f }
			: DirectX::XMFLOAT4{ 0.16f, 0.78f, 0.96f, 1.0f };
		const DirectX::XMFLOAT4 darkSignal = legion
			? DirectX::XMFLOAT4{ 0.46f, 0.20f, 0.08f, 1.0f }
			: DirectX::XMFLOAT4{ 0.08f, 0.28f, 0.38f, 1.0f };
		const char* modeLabel = legion ? "Legion Combat Node" : "Encounter Combat Node";
		const char* modeMessage = legion
			? "A battlefield node for squad pressure and formation decisions."
			: "A battlefield node for individual threat, distance, and skill decisions.";

		EcsPrefabDesc prefab = BuildRouteMarkerPrefab(
			"ArenaNode.Combat",
			center,
			{ 1.0f, 1.0f, 1.0f },
			PrimitiveMeshKind::Cylinder,
			darkSignal,
			EcsRouteNodeRole::None,
			8.0f,
			modeLabel,
			modeMessage);
		// The route marker helper gives ordinary nodes a root primitive.  The
		// authored arena node uses explicit children instead, matching the
		// overworld node visual convention and avoiding a hidden one-metre cube.
		prefab.root.hasPrimitiveRenderable = false;
		prefab.root.hasRepresentation = false;
		prefab.root.hasAssetReference = false;
		prefab.root.hasEncounter = true;
		prefab.root.encounter.radius = 8.0f;
		prefab.root.encounter.activationRadius = 8.0f;
		prefab.root.encounter.label = modeLabel;

		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.PaverCourt",
			PrimitiveMeshKind::Cylinder,
			{ 0.0f, 0.055f, 0.0f },
			{ 1.75f, 0.11f, 1.75f },
			{ 0.22f, 0.20f, 0.17f, 1.0f },
			0.94f));
		prefab.root.children.back().primitiveRenderable.materialFlags |= PrimitiveMaterialFlag_BlockSurface;
		prefab.root.children.back().primitiveRenderable.textureTiling = 26.0f;
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.SignalRing",
			PrimitiveMeshKind::Cylinder,
			{ 0.0f, 0.125f, 0.0f },
			{ 1.48f, 0.035f, 1.48f },
			signalColor,
			0.52f,
			0.08f));
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.GatePost.Left",
			PrimitiveMeshKind::Cube,
			{ -0.72f, 0.78f, -0.16f },
			{ 0.18f, 1.45f, 0.18f },
			darkSignal,
			0.76f));
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.GatePost.Right",
			PrimitiveMeshKind::Cube,
			{ 0.72f, 0.78f, -0.16f },
			{ 0.18f, 1.45f, 0.18f },
			darkSignal,
			0.76f));
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.GateBeam",
			PrimitiveMeshKind::Cube,
			{ 0.0f, 1.52f, -0.16f },
			{ 1.62f, 0.18f, 0.22f },
			signalColor,
			0.62f,
			0.08f));
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.Core",
			PrimitiveMeshKind::Sphere,
			{ 0.0f, 0.78f, 0.10f },
			{ 0.34f, 0.54f, 0.34f },
			signalColor,
			0.26f,
			0.12f));
		prefab.root.children.push_back(BuildGameplayPrimitiveChild(
			"ArenaNode.Crown",
			PrimitiveMeshKind::Cone,
			{ 0.0f, 1.28f, 0.10f },
			{ 0.38f, 0.34f, 0.38f },
			signalColor,
			0.38f,
			0.08f));
		return prefab;
	}

	EcsPrefabDesc BuildRouteGatePrefab(
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		EcsRouteNodeRole role,
		const char* label,
		const DirectX::XMFLOAT3& openOffset) {
		EcsPrefabDesc prefab = {};
		prefab.name = name ? name : "Route.Gate";
		prefab.root.sourceId = 1;
		prefab.root.name = prefab.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = scale;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, PrimitiveMeshKind::Cube, color);
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		ConfigureBoxCollider(prefab.root, { 0.5f, 0.5f, 0.5f });
		ConfigureRigidBody(prefab.root, EcsPhysicsBodyType::Kinematic);
		ConfigureColliderRole(prefab.root, PhysicsColliderRole::Kinematic);
		ConfigureRigidBodyMaterialPreset(prefab.root, PhysicsMaterialId::MovingPlatform);
		prefab.root.hasDoor = true;
		prefab.root.door.open = false;
		prefab.root.door.openOffset = openOffset;
		prefab.root.door.speed = 2.6f;
		prefab.root.door.debugLabel = label && label[0] ? label : prefab.root.name;
		prefab.root.hasRouteNode = true;
		prefab.root.routeNode.role = role;
		prefab.root.routeNode.radius = 2.1f;
		prefab.root.routeNode.label = label && label[0] ? label : prefab.root.name;
		return prefab;
	}

	EcsEntity SpawnRuinTrialRoute(
		EcsWorld& world,
		const GameplayTestLevelDesc& desc,
		const GameplayTestLevelAssets& assets,
		GameplayTestLevelSpawnResult& result,
		EcsEntity player) {
		if (!player.IsValid()) {
			return {};
		}

		const EcsSpawnResult rest = world.SpawnPrefab(BuildRouteMarkerPrefab(
			"Route.RestPoint.FirstFlame",
			{ -1.6f, 0.08f, -1.9f },
			{ 0.82f, 0.22f, 0.82f },
			PrimitiveMeshKind::Cylinder,
			{ 0.16f, 0.86f, 0.62f, 1.0f },
			EcsRouteNodeRole::RestPoint,
			2.7f,
			"First Rest Point",
			"The broken shrine remembers you."));
		++result.staticPropCount;

		const EcsSpawnResult echo = world.SpawnPrefab(BuildRouteMarkerPrefab(
			"Route.Echo.FallenKnight",
			{ 1.9f, 0.14f, 2.6f },
			{ 0.42f, 0.42f, 0.42f },
			PrimitiveMeshKind::Sphere,
			{ 0.52f, 0.72f, 1.0f, 1.0f },
			EcsRouteNodeRole::Echo,
			1.7f,
			"Fallen Knight Echo",
			"Echo: The lower path returns to the shrine."));
		(void)echo;
		++result.staticPropCount;

		const EcsSpawnResult shortcut = world.SpawnPrefab(BuildRouteGatePrefab(
			"Route.ShortcutGate.Return",
			{ -3.8f, 0.75f, 5.2f },
			{ 1.55f, 1.50f, 0.30f },
			{ 0.86f, 0.68f, 0.25f, 1.0f },
			EcsRouteNodeRole::ShortcutGate,
			"Return Shortcut Gate",
			{ 0.0f, 1.65f, 0.0f }));
		++result.staticPropCount;
		++result.doorCount;

		const EcsSpawnResult relic = world.SpawnPrefab(BuildRouteMarkerPrefab(
			"Route.Relic.SunShard",
			{ 3.65f, 0.45f, 8.8f },
			{ 0.45f, 0.45f, 0.45f },
			PrimitiveMeshKind::Sphere,
			{ 0.95f, 0.78f, 0.22f, 1.0f },
			EcsRouteNodeRole::Relic,
			1.65f,
			"Sun Shard Relic",
			"Relic claimed. The sealed door weakens."));
		++result.staticPropCount;

		const EcsSpawnResult seal = world.SpawnPrefab(BuildRouteGatePrefab(
			"Route.SealGate.North",
			{ 0.0f, 0.95f, 13.05f },
			{ 2.4f, 1.90f, 0.36f },
			{ 0.42f, 0.50f, 0.62f, 1.0f },
			EcsRouteNodeRole::SealGate,
			"North Seal Gate",
			{ 0.0f, 2.05f, 0.0f }));
		++result.staticPropCount;
		++result.doorCount;

		auto registerEnemySpawn = [&](const EcsSpawnResult& spawn) {
			if (spawn.root.IsValid() && world.GetGltfRenderable(spawn.root)) {
				result.gltfEntities.push_back(spawn.root);
			}
		};
		struct RouteEnemyScatterDesc {
			const char* name;
			const char* archetype;
			DirectX::XMFLOAT3 position;
			float yaw;
		};
		const RouteEnemyScatterDesc routeEnemies[] = {
			{ "Route.MutantGrunt.LowerPath", "MutantGrunt", { -6.6f, 0.0f, -3.8f }, 0.55f },
			{ "Route.Archer.RidgeOverwatch", "Archer", { 5.8f, 0.0f, 3.6f }, -2.45f },
			{ "Route.MutantGrunt.CourtyardLeft", "MutantGrunt", { -7.4f, 0.0f, 8.2f }, 1.25f },
			{ "Route.MutantGrunt.CourtyardRight", "MutantGrunt", { 7.8f, 0.0f, 11.6f }, -2.70f }
		};
		for (const RouteEnemyScatterDesc& enemy : routeEnemies) {
			registerEnemySpawn(SpawnGameplayEnemy(
				world,
				assets,
				enemy.position,
				enemy.yaw,
				enemy.name,
				enemy.archetype));
		}

		EcsEntity elite = {};
		const EcsSpawnResult eliteSpawn = SpawnGameplayEnemy(
			world,
			assets,
			{ 0.35f, 0.0f, 10.2f },
			3.14159265f,
			"Route.MutantBoss.Warden",
			"MutantBoss");
		if (eliteSpawn.root.IsValid()) {
			elite = eliteSpawn.root;
			registerEnemySpawn(eliteSpawn);
			EcsRouteNodeComponent eliteNode = {};
			eliteNode.role = EcsRouteNodeRole::EliteGuard;
			eliteNode.radius = 3.0f;
			eliteNode.label = "Seal Warden";
			world.AddRouteNode(elite, eliteNode);
		}

		const EcsSpawnResult exit = world.SpawnPrefab(BuildRouteMarkerPrefab(
			"Route.Exit.NorthTrail",
			{ 0.0f, 0.10f, 16.0f },
			{ 1.10f, 0.20f, 1.10f },
			PrimitiveMeshKind::Cylinder,
			{ 0.18f, 0.80f, 0.95f, 1.0f },
			EcsRouteNodeRole::Exit,
			2.2f,
			"North Trail Exit",
			"Trial route clear."));
		++result.staticPropCount;

		EcsEntity controller = world.CreateEntity("Route.RuinTrial");
		EcsTransformComponent transform = {};
		transform.position = desc.playerStart;
		world.AddTransform(controller, transform);
		EcsRouteProgressionComponent route = {};
		route.routeName = "Ruin Trial";
		route.player = player;
		route.activeRestPoint = rest.root;
		route.shortcutGate = shortcut.root;
		route.sealGate = seal.root;
		route.relic = relic.root;
		route.eliteGuard = elite;
		route.exit = exit.root;
		route.restPointPosition = desc.playerStart;
		route.respawnDelaySeconds = GetEnvironmentFloat(L"DX12_GAMEPLAY_RESPAWN_DELAY", 1.35f);
		route.objectiveLabel = "Activate the rest point";
		world.AddRouteProgression(controller, route);
		return controller;
	}

	void SpawnPhysicsTestZoo(EcsWorld& world, GameplayTestLevelSpawnResult& result) {
		const EcsPrefabDesc wall = BuildPhysicsZooPrimitive(
			"PhysicsZoo.StaticWall",
			PrimitiveMeshKind::Cube,
			{ 7.2f, 1.0f, 4.8f },
			{ 0.35f, 2.0f, 3.2f },
			{ 0.18f, 0.55f, 0.95f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Wall);
		world.SpawnPrefab(wall);
		++result.staticPropCount;

		EcsPrefabDesc step = BuildPhysicsZooPrimitive(
			"PhysicsZoo.StepGround",
			PrimitiveMeshKind::Cube,
			{ 5.5f, 0.12f, 1.8f },
			{ 1.6f, 0.24f, 0.9f },
			{ 0.24f, 0.78f, 0.44f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Ground);
		world.SpawnPrefab(step);
		++result.staticPropCount;

		EcsPrefabDesc thinPlatform = BuildPhysicsZooPrimitive(
			"PhysicsZoo.ThinPlatformGround",
			PrimitiveMeshKind::Cube,
			{ 8.8f, 0.55f, 1.8f },
			{ 2.1f, 0.12f, 1.2f },
			{ 0.18f, 0.70f, 0.52f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Ground);
		world.SpawnPrefab(thinPlatform);
		++result.staticPropCount;

		EcsPrefabDesc movingPlatform = BuildPhysicsZooPrimitive(
			"PhysicsZoo.MovingPlatformGround",
			PrimitiveMeshKind::Cube,
			{ -5.6f, 0.28f, 3.2f },
			{ 1.8f, 0.16f, 1.35f },
			{ 0.20f, 0.82f, 0.62f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Ground,
			EcsPhysicsBodyType::Kinematic);
		ConfigurePingPongMotion(movingPlatform.root, { 1.0f, 0.0f, 0.0f }, 1.75f, 0.72f, 0.0f, 0.0f);
		ConfigureRigidBodyMaterialPreset(movingPlatform.root, PhysicsMaterialId::MovingPlatform);
		world.SpawnPrefab(movingPlatform);
		++result.staticPropCount;

		EcsPrefabDesc elevator = BuildPhysicsZooPrimitive(
			"PhysicsZoo.ElevatorGround",
			PrimitiveMeshKind::Cube,
			{ -7.6f, 0.34f, 8.2f },
			{ 1.45f, 0.16f, 1.45f },
			{ 0.30f, 0.74f, 0.85f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Ground,
			EcsPhysicsBodyType::Kinematic);
		ConfigurePingPongMotion(elevator.root, { 0.0f, 1.0f, 0.0f }, 0.55f, 0.58f, 1.1f, 0.0f);
		ConfigureRigidBodyMaterialPreset(elevator.root, PhysicsMaterialId::MovingPlatform);
		world.SpawnPrefab(elevator);
		++result.staticPropCount;

		EcsPrefabDesc blockingBox = BuildPhysicsZooPrimitive(
			"PhysicsZoo.BlockingBox",
			PrimitiveMeshKind::Cube,
			{ 6.1f, 0.5f, 8.2f },
			{ 1.0f, 1.0f, 1.0f },
			{ 0.75f, 0.42f, 0.28f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Wall);
		world.SpawnPrefab(blockingBox);
		++result.staticPropCount;

		EcsPrefabDesc movingWall = BuildPhysicsZooPrimitive(
			"PhysicsZoo.MovingWallKinematic",
			PrimitiveMeshKind::Cube,
			{ -5.8f, 0.9f, 11.0f },
			{ 0.34f, 1.8f, 1.55f },
			{ 0.22f, 0.46f, 0.96f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Kinematic,
			EcsPhysicsBodyType::Kinematic);
		ConfigurePingPongMotion(movingWall.root, { 0.0f, 0.0f, 1.0f }, 1.45f, 0.82f, 0.4f, 0.0f);
		world.SpawnPrefab(movingWall);
		++result.staticPropCount;

		EcsPrefabDesc sweeper = BuildPhysicsZooPrimitive(
			"PhysicsZoo.SweeperKinematic",
			PrimitiveMeshKind::Cube,
			{ 0.2f, 0.50f, 13.0f },
			{ 2.4f, 0.22f, 0.22f },
			{ 0.95f, 0.36f, 0.28f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Kinematic,
			EcsPhysicsBodyType::Kinematic);
		ConfigurePingPongMotion(sweeper.root, { 1.0f, 0.0f, 0.0f }, 2.25f, 1.05f, 2.2f, 0.0f);
		world.SpawnPrefab(sweeper);
		++result.staticPropCount;

		EcsPrefabDesc sphere = BuildPhysicsZooPrimitive(
			"PhysicsZoo.DynamicSpherePlaceholder",
			PrimitiveMeshKind::Sphere,
			{ 8.4f, 0.65f, 8.2f },
			{ 1.3f, 1.3f, 1.3f },
			{ 0.95f, 0.82f, 0.22f, 1.0f },
			EcsColliderShape::Sphere,
			PhysicsColliderRole::DynamicPlaceholder,
			EcsPhysicsBodyType::Dynamic,
			true,
			true,
			1.4f);
		ConfigureRigidBodyVelocity(sphere.root, { -0.45f, 0.0f, 0.25f }, { 0.0f, 0.0f, 1.6f });
		ConfigureRigidBodyMaterialPreset(sphere.root, PhysicsMaterialId::Bouncy);
		sphere.root.primitiveRenderable.materialFlags |= PrimitiveMaterialFlag_RotationMarker;
		world.SpawnPrefab(sphere);
		++result.staticPropCount;

		EcsPrefabDesc pushCrate = BuildPhysicsZooPrimitive(
			"PhysicsZoo.DynamicPushCrate",
			PrimitiveMeshKind::Cube,
			{ 1.7f, 0.52f, 12.3f },
			{ 0.92f, 0.92f, 0.92f },
			{ 1.0f, 0.66f, 0.18f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::DynamicPlaceholder,
			EcsPhysicsBodyType::Dynamic,
			true,
			true,
			1.2f);
		ConfigureRigidBodyVelocity(pushCrate.root, { 0.35f, 0.0f, -0.18f }, { 0.0f, 0.7f, 0.2f });
		ConfigureRigidBodyMaterialPreset(pushCrate.root, PhysicsMaterialId::HeavyCrate);
		world.SpawnPrefab(pushCrate);
		++result.staticPropCount;

		EcsPrefabDesc tallBox = BuildPhysicsZooPrimitive(
			"PhysicsZoo.DynamicTallBox",
			PrimitiveMeshKind::Cube,
			{ 3.2f, 1.25f, 12.8f },
			{ 0.55f, 2.35f, 0.55f },
			{ 0.95f, 0.48f, 0.24f, 1.0f },
			EcsColliderShape::Box,
			PhysicsColliderRole::DynamicPlaceholder,
			EcsPhysicsBodyType::Dynamic,
			true,
			true,
			0.65f);
		ConfigureRigidBodyVelocity(tallBox.root, { 0.0f, 0.0f, 0.0f }, { 0.35f, 0.0f, 0.18f });
		ConfigureRigidBodyMaterialPreset(tallBox.root, PhysicsMaterialId::LightProp);
		world.SpawnPrefab(tallBox);
		++result.staticPropCount;

		EcsPrefabDesc rollBall = BuildPhysicsZooPrimitive(
			"PhysicsZoo.DynamicRollBall",
			PrimitiveMeshKind::Sphere,
			{ 4.9f, 0.58f, 11.7f },
			{ 1.1f, 1.1f, 1.1f },
			{ 1.0f, 0.90f, 0.28f, 1.0f },
			EcsColliderShape::Sphere,
			PhysicsColliderRole::DynamicPlaceholder,
			EcsPhysicsBodyType::Dynamic,
			true,
			true,
			0.8f);
		ConfigureRigidBodyVelocity(rollBall.root, { -0.85f, 0.0f, 0.0f }, { 0.0f, 0.0f, 2.4f });
		ConfigureRigidBodyMaterialPreset(rollBall.root, PhysicsMaterialId::NoFriction);
		rollBall.root.primitiveRenderable.materialFlags |= PrimitiveMaterialFlag_RotationMarker;
		world.SpawnPrefab(rollBall);
		++result.staticPropCount;

		EcsPrefabDesc capsule = BuildPhysicsZooPrimitive(
			"PhysicsZoo.CapsulePillar",
			PrimitiveMeshKind::Capsule,
			{ 6.6f, 1.0f, 10.4f },
			{ 1.0f, 1.0f, 1.0f },
			{ 0.55f, 0.48f, 0.96f, 1.0f },
			EcsColliderShape::Capsule,
			PhysicsColliderRole::DynamicPlaceholder,
			EcsPhysicsBodyType::Dynamic,
			true,
			true,
			0.9f);
		ConfigureRigidBodyVelocity(capsule.root, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.25f, 0.0f });
		ConfigureRigidBodyMaterialPreset(capsule.root, PhysicsMaterialId::LightProp);
		world.SpawnPrefab(capsule);
		++result.staticPropCount;

		EcsPrefabDesc trigger = BuildPhysicsZooPrimitive(
			"PhysicsZoo.TriggerOnly",
			PrimitiveMeshKind::Cube,
			{ 9.2f, 0.75f, 4.0f },
			{ 2.0f, 1.5f, 2.0f },
			{ 1.0f, 0.62f, 0.12f, 0.25f },
			EcsColliderShape::Box,
			PhysicsColliderRole::Trigger,
			EcsPhysicsBodyType::Static,
			false);
		trigger.root.hasTriggerVolume = true;
		trigger.root.triggerVolume.halfExtents = { 1.0f, 0.75f, 1.0f };
		trigger.root.triggerVolume.action = EcsTriggerActionKind::None;
		trigger.root.triggerVolume.debugLabel = "Physics Test Trigger";
		world.SpawnPrefab(trigger);
		++result.staticPropCount;
		++result.triggerCount;
	}
}

EcsSpawnResult SpawnGameplayVoxelActor(EcsWorld& world, const GameplayVoxelActorDesc& desc) {
	return SpawnGameplayVoxelActorInternal(world, desc);
}

void ConfigureIsekaiOrdinaryDuelSwordsman(GameplayVoxelActorDesc& actor) {
	// Do not inherit a roster's formation, elite abilities, or default/random weapon.
	GameplayVoxelActorDesc sword = {};
	sword.name = actor.name;
	sword.label = actor.label;
	sword.position = actor.position;
	sword.yaw = actor.yaw;
	sword.role = GameplayVoxelActorRole::Bandit;
	sword.profession = EcsVoxelProfession::Mercenary;
	sword.species = EcsVoxelSpecies::Human;
	sword.enemy = sword.enemyAiEnabled = sword.battlefieldUnifiedVisual = true;
	sword.combatFaction = EcsCombatFaction::Enemy;
	sword.equipmentMaskOverride = 0x1u; // Standard one-handed sword.
	sword.enemyMaxHealth = 96.0f;
	sword.enemyAttackRange = 1.32f;
	sword.enemyPreferredDistance = 1.10f;
	sword.enemyMoveSpeed = 1.75f;
	sword.enemyAttackCooldown = 1.78f;
	sword.enemyInitialCooldown = 0.25f;
	sword.enemyAggroRadius = 28.0f;
	sword.enemyLeashRadius = 38.0f;
	sword.enemyTargetRefreshInterval = 0.12f;
	sword.enemyAllowSweepAttack = sword.enemyAllowPunchAttack = sword.enemyAllowJumpAttack = sword.enemyRanged = 0;
	sword.enemyLightComboLimit = 2;
	sword.requireCompleteCharacterTargets = true;
	actor = std::move(sword);
}

static constexpr float IsekaiArenaAdventurerBossMaxHealth(bool endurance) {
	return 156.0f * (endurance ? 50.0f : 1.0f);
}
static_assert(IsekaiArenaAdventurerBossMaxHealth(false) == 156.0f);
static_assert(IsekaiArenaAdventurerBossMaxHealth(true) == 7800.0f);

static void ConfigureIsekaiArenaAdventurerBoss(GameplayVoxelActorDesc& actor, bool endurance) {
	ConfigureIsekaiOrdinaryDuelSwordsman(actor);
	actor.name = "Arena.AdventurerBoss";
	actor.label = "Arena Rival";
	actor.role = GameplayVoxelActorRole::Adventurer;
	actor.rigScaleMultiplier = 1.20f;
	actor.enemyMaxHealth = IsekaiArenaAdventurerBossMaxHealth(endurance);
	actor.enemyAttackRange *= actor.rigScaleMultiplier;
	actor.enemyPreferredDistance *= actor.rigScaleMultiplier;
	// Exercise the ordinary sweep's readable wind-up and punishable recovery.
	// Setting a light combo would mask the sweep in the shared AI selector.
	actor.enemyAllowSweepAttack = 1;
	actor.enemyLightComboLimit = 0;
}

GameplayArenaRosterResult SpawnGameplayArenaRoster(EcsWorld& world, const GameplayArenaRosterConfig& config) {
	GameplayArenaRosterResult result = {};
	result.mode = config.mode;
	if (config.practiceAdventurerEndurance && !config.practiceAdventurerBoss) {
		result.unsupported = true;
		return result;
	}
	if ((config.practiceAdventurerBoss || config.practiceTnt) && !config.clearOnly) {
		isekai::arena::Counts allies{}, enemies{};
		allies[static_cast<size_t>(GameplayArenaRosterArchetype::Ranger)] = 1;
		if (config.practiceTnt) allies[static_cast<size_t>(GameplayArenaRosterArchetype::Arcanist)] = 1;
		enemies[static_cast<size_t>(GameplayArenaRosterArchetype::Bandit)] = config.practiceTnt ? 3 : 1;
		if (!config.practiceCompanion || !config.reuseExistingNodeVisual ||
			config.mode != GameplayArenaBattleMode::Encounter ||
			(config.practiceTnt && config.practiceAdventurerBoss) ||
			config.allyCounts != allies || config.enemyCounts != enemies) {
			result.unsupported = true;
			return result;
		}
	}
	DestroyGameplayArena(world);
	if (config.clearOnly) {
		result.cleared = true;
		printf("[Arena] roster cleared.\n");
		return result;
	}
	if (config.mode != GameplayArenaBattleMode::Encounter &&
		config.mode != GameplayArenaBattleMode::Legion) {
		// Siege (and any future unknown value) is deliberately a contract
		// placeholder. Failing closed here prevents a castle test from silently
		// using encounter or legion rules.
		result.unsupported = true;
		printf("[Arena] unsupported battle mode; no actors spawned.\n");
		return result;
	}
	gGameplayArenaOwnerWorld = &world;
	gGameplayArenaOwnerEpoch = world.GetWorldLifetimeEpoch();

	const DirectX::XMFLOAT3 center = config.center;
	const int allyTotal = static_cast<int>(isekai::arena::RosterTotal(config.allyCounts));
	const int enemyTotal = static_cast<int>(isekai::arena::RosterTotal(config.enemyCounts));
	// The court grows only for genuinely large rosters.  Normal tests stay close
	// to the footprint of a world node; the upper bound keeps 72-vs-72 legion
	// previews on the same continuous ground instead of spawning a second slab.
	const int largestRoster = (std::max)(allyTotal, enemyTotal);
	const float courtWidth = (std::max)(16.0f, (std::min)(24.0f, 14.0f + static_cast<float>(largestRoster) * 0.14f));
	const float courtDepth = (std::max)(14.0f, (std::min)(28.0f, 12.0f + static_cast<float>(largestRoster) * 0.22f));
	const auto spawnArenaPrimitive = [&](const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		EcsColliderShape shape,
		PhysicsColliderRole role,
		bool collider = true,
		bool blockSurface = false) {
		EcsPrefabDesc primitive = BuildGameplayLevelPrimitive(
			name, PrimitiveMeshKind::Cube, position, scale, color, shape, role, collider);
		if (blockSurface && primitive.root.hasPrimitiveRenderable) {
			primitive.root.primitiveRenderable.materialFlags |= PrimitiveMaterialFlag_BlockSurface;
			primitive.root.primitiveRenderable.textureTiling = 24.0f;
			primitive.root.primitiveRenderable.roughness = 0.94f;
		}
		const EcsSpawnResult spawn = world.SpawnPrefab(primitive);
		if (spawn.root.IsValid()) {
			gGameplayArenaEntities.push_back(spawn.root);
		}
	};

	// A formal map-node launch never places combatants on the strategic ground
	// plane.  The authored node remains only the entrance/return landmark; the
	// local EncounterTestMap owns the floor and camera-sized play space.  Only
	// the combat controller and actors are temporary.  The disposable court
	// remains available to the F1 diagnostics path, so the real town map cannot
	// be covered by a second slab.
	if (!config.reuseExistingNodeVisual) {
		spawnArenaPrimitive("ArenaNode.Court",
			{ center.x, center.y - 0.08f, center.z },
			{ courtWidth, 0.16f, courtDepth },
			{ 0.22f, 0.20f, 0.17f, 1.0f },
			EcsColliderShape::Box, PhysicsColliderRole::Ground, true, true);
		const float halfWidth = courtWidth * 0.5f;
		const float halfDepth = courtDepth * 0.5f;
		const DirectX::XMFLOAT4 boundaryColor = { 0.32f, 0.29f, 0.24f, 1.0f };
		const DirectX::XMFLOAT3 boundaryScale = { 0.52f, 0.48f, 0.52f };
		spawnArenaPrimitive("ArenaNode.Boundary.NorthWest",
			{ center.x - halfWidth + 0.60f, center.y + 0.24f, center.z + halfDepth - 0.60f },
			boundaryScale, boundaryColor, EcsColliderShape::Box, PhysicsColliderRole::Wall);
		spawnArenaPrimitive("ArenaNode.Boundary.NorthEast",
			{ center.x + halfWidth - 0.60f, center.y + 0.24f, center.z + halfDepth - 0.60f },
			boundaryScale, boundaryColor, EcsColliderShape::Box, PhysicsColliderRole::Wall);
		spawnArenaPrimitive("ArenaNode.Boundary.SouthWest",
			{ center.x - halfWidth + 0.60f, center.y + 0.24f, center.z - halfDepth + 0.60f },
			boundaryScale, boundaryColor, EcsColliderShape::Box, PhysicsColliderRole::Wall);
		spawnArenaPrimitive("ArenaNode.Boundary.SouthEast",
			{ center.x + halfWidth - 0.60f, center.y + 0.24f, center.z - halfDepth + 0.60f },
			boundaryScale, boundaryColor, EcsColliderShape::Box, PhysicsColliderRole::Wall);
	}

	const float encounterRadius = config.reuseExistingNodeVisual ? 3.7f : courtWidth * 0.5f;
	const float activationRadius = config.reuseExistingNodeVisual ? 1.0f : (std::max)(1.5f, encounterRadius * 0.85f);
	const EcsSpawnResult arenaNode = world.SpawnPrefab(BuildCombatEncounterPrefab(
		center, encounterRadius, activationRadius,
		config.reuseExistingNodeVisual ? "GreenfallCombatArena.Battle" : "Encounter.CombatArena"));
	gGameplayArenaEncounter = arenaNode.root;
	if (arenaNode.root.IsValid()) {
		gGameplayArenaEntities.push_back(arenaNode.root);
		result.encounter = arenaNode.root;
	}
	const int allyColumns = (std::max)(1, (std::min)(6, allyTotal));
	const int enemyColumns = (std::max)(1, (std::min)(6, enemyTotal));
	int allyOrdinal = 0;
	int enemyOrdinal = 0;
	auto spawnRosterActor = [&](const ArenaRosterSpec& spec, bool enemy, int ordinal, int total, int archetypeIndex) {
		const int columns = enemy ? enemyColumns : allyColumns;
		const int row = ordinal / columns;
		const int column = ordinal % columns;
		const int rows = (total + columns - 1) / columns;
		const float x = (static_cast<float>(column) - static_cast<float>(columns - 1) * 0.5f) * 1.48f;
		const float rowOffset = (static_cast<float>(row) - static_cast<float>(rows - 1) * 0.5f) * 1.28f;
		const float baseZ = enemy ? 4.90f : -4.90f;
		float z = baseZ + (enemy ? -rowOffset : rowOffset);
		using namespace isekai::character;
		const size_t slot = static_cast<size_t>(archetypeIndex);
		const bool frontier = slot >= isekai::arena::frontierOffset;
		const size_t frontierIndex = frontier ? slot - isekai::arena::frontierOffset : 0;
		static_assert(std::size(FrontierKits) == isekai::arena::Rows(isekai::arena::Page::Frontier));
		const bool backlineArchetype = (frontier && FrontierKits[frontierIndex].body.shot.speed > 0.0f) ||
			archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::Ranger) ||
			archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::FoxfolkRanger) ||
			archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::Arcanist);
		if (config.mode == GameplayArenaBattleMode::Legion && backlineArchetype) {
			// Keep ranged specialists behind their own line so the legion test reads
			// as a formation, while still leaving the shared combat AI in charge of
			// pursuit and skill timing.
			z += enemy ? 2.15f : -2.15f;
		}
		GameplayVoxelActorDesc actor = {};
		char name[128] = {};
		_snprintf_s(name, sizeof(name), _TRUNCATE, "CombatNode.%s.%s.%02d",
			enemy ? "Enemy" : "Ally", spec.label, ordinal + 1);
		actor.name = name;
		actor.label = spec.label;
		actor.role = spec.role;
		actor.species = spec.species;
		actor.profession = spec.profession;
		actor.position = { center.x + x, center.y, center.z + z };
		actor.yaw = enemy ? 3.14159265f : 0.0f;
		actor.enemy = enemy;
		actor.combatant = !enemy;
		actor.combatFaction = enemy ? EcsCombatFaction::Enemy : EcsCombatFaction::Player;
		actor.enemyAiEnabled = true;
		// Arena rosters are part of the same authored battlefield presentation as
		// roaming encounters.  Keep the modern species/profession/equipment visual
		// enabled for both sides; leaving this false silently falls back to the old
		// un-equipped voxel humanoid parts.
		actor.battlefieldUnifiedVisual = true;
		actor.battlefieldRenderProxy = false;
		actor.ambientNpcEnabled = false;
		actor.enemyMaxHealth = spec.maxHealth;
		actor.enemyMaxStamina = spec.maxStamina;
		actor.enemyAggroRadius = spec.aggroRadius;
		actor.enemyAttackRange = spec.attackRange;
		actor.enemyPreferredDistance = spec.preferredDistance;
		actor.enemyLeashRadius = spec.leashRadius;
		actor.enemyMoveSpeed = spec.moveSpeed;
		actor.enemyAttackCooldown = spec.attackCooldown;
		actor.enemyDecisionSkill = spec.decisionSkill;
		actor.enemyRepositionChance = spec.repositionChance;
		actor.enemyInitialCooldown = 0.20f + static_cast<float>((ordinal + archetypeIndex * 3) % 7) * 0.08f;
		actor.enemyTargetRefreshInterval = 0.14f + static_cast<float>((ordinal + archetypeIndex) % 3) * 0.03f;
		actor.enemyGroundProbeInterval = 0.0f;
		actor.enemyAllowSweepAttack = spec.allowSweep;
		actor.enemyAllowPunchAttack = spec.allowPunch;
		actor.enemyAllowJumpAttack = spec.allowJump;
		actor.enemyRanged = spec.ranged ? 1 : 0;
		actor.enemyProjectileKind = spec.projectileKind;
		actor.enemyProjectileSpeed = spec.projectileSpeed;
		actor.enemyProjectileDamage = spec.projectileDamage;
		actor.enemyProjectileRadius = spec.projectileRadius;
		actor.enemyProjectileLifetime = spec.projectileLifetime;
		actor.enemyProjectileLaunchHeight = spec.projectileLaunchHeight;
		actor.enemyProjectileLaunchForward = spec.projectileLaunchForward;
		actor.enemyProjectileTrailInterval = spec.projectileTrailInterval;
		if (config.mode == GameplayArenaBattleMode::Legion) {
			const bool backline = backlineArchetype;
			actor.formationCrowdBody = true;
			actor.battlefieldTacticEnabled = true;
			actor.battlefieldArmyId = enemy ? 2u : 1u;
			actor.battlefieldSquadId = backline ? 1u : 0u;
			actor.battlefieldTargetSquadId = backline ? 1u : 0u;
			actor.battlefieldSlotId = static_cast<uint32_t>(ordinal);
			actor.battlefieldSlotPosition = { center.x + x, center.y, center.z + z };
			actor.battlefieldFrontDirection = enemy
				? DirectX::XMFLOAT3{ 0.0f, 0.0f, -1.0f }
				: DirectX::XMFLOAT3{ 0.0f, 0.0f, 1.0f };
			actor.battlefieldSlotRadius = backline ? 1.35f : 1.20f;
			actor.battlefieldEngagementDepth = backline ? 7.0f : 9.0f;
			actor.battlefieldHoldStrength =
				archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::Guard) ? 0.82f :
				archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::Bandit) ? 0.56f :
				archetypeIndex == static_cast<int>(GameplayArenaRosterArchetype::Goblin) ? 0.38f :
				backline ? 0.76f : 0.52f;
			actor.battlefieldProtectBackline = backline;
			switch (static_cast<GameplayArenaRosterArchetype>(archetypeIndex)) {
			case GameplayArenaRosterArchetype::Guard:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::LineShield;
				break;
			case GameplayArenaRosterArchetype::Bandit:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::LineSword;
				break;
			case GameplayArenaRosterArchetype::Goblin:
			case GameplayArenaRosterArchetype::Slime:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::Skirmisher;
				break;
			case GameplayArenaRosterArchetype::Ranger:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::Archer;
				break;
			case GameplayArenaRosterArchetype::Arcanist:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::Mage;
				break;
			default:
				actor.battlefieldTacticRole = EcsBattlefieldTacticRole::LineSword;
				break;
			}
		}
		if (slot >= isekai::arena::regularCount) {
			static constexpr const AdventurerVocationProfile* vocations[] = {
				&GreatswordVocation, &VanguardVocation, &RangerVocation
			};
			static_assert(std::size(vocations) == isekai::arena::vocationCount);
			actor.battlefieldSlotId = static_cast<uint32_t>(ordinal);
			actor.battlefieldArmyId = enemy ? 2u : 1u;
			actor.battlefieldSquadId = actor.battlefieldTargetSquadId = backlineArchetype ? 1u : 0u;
			actor.battlefieldSlotPosition = actor.position;
			actor.battlefieldFrontDirection = {0.0f, 0.0f, enemy ? -1.0f : 1.0f};
			if (frontier) {
				if (!ConfigureFrontierCombatBody(actor, static_cast<FrontierRole>(frontierIndex), actor.combatFaction)) return;
			} else if (!ConfigureAdventurerCombatBody(actor, vocations[slot - isekai::arena::regularCount],
				actor.combatFaction)) return;
			// Train the full movement ceiling without fabricating levels, HP or rewards.
			if (!frontier || FrontierKits[frontierIndex].adventurer) actor.adventurerMobilityLevel = kMobilityLevelCap;
		}
		const bool partnerPractice = config.practiceCompanion != nullptr &&
			config.reuseExistingNodeVisual && config.mode == GameplayArenaBattleMode::Encounter;
		const bool tnt = config.practiceTnt && !enemy && slot == static_cast<size_t>(GameplayArenaRosterArchetype::Arcanist);
		if (partnerPractice) {
			if (enemy) {
				if (config.practiceTnt) {
					// Copperback leads a shallow wedge. Both flanks use ordinary duel AI.
					const float flank = ordinal == 1 ? -1.45f : 1.45f;
					actor.position = { center.x + (ordinal == 0 ? 0.f : flank), center.y,
						center.z + (ordinal == 0 ? 2.20f : 2.85f) };
				}
				if (config.practiceAdventurerBoss || (config.practiceTnt && ordinal == 0))
					ConfigureIsekaiArenaAdventurerBoss(actor, config.practiceAdventurerEndurance);
				else ConfigureIsekaiOrdinaryDuelSwordsman(actor);
			} else if (tnt) {
				// Keep the ordinary Arcanist AI and MagicBolt. The 1.60 m body
				// excludes the ribbon, hair, backpack and skirt from incoming hits.
				actor.name = "Arena.Tnt.ArenaPractice";
				actor.label = "TNT";
				actor.position = { center.x + 1.75f, center.y, center.z - 8.25f };
				actor.equipmentMaskOverride = 0u;
				actor.combatHurtboxLocalCenter = { 0.f, .81f, 0.f };
				actor.enemyHurtboxHalfExtents = { .28f, .79f, .24f };
				actor.enemyProjectileLaunchHeight = 1.20f;
			} else {
				// The selected ordinary Ranger slot owns the field kit. Preserve
				// Nia's named identity, authored body and look, not the dormant
				// campaign copy's sword/shield or its recruitment behavior.
				const auto& nia = *config.practiceCompanion;
				if (config.practiceTnt) actor.position = { center.x - 1.75f, center.y, center.z - 8.25f };
				actor.name = nia.name + ".ArenaPractice";
				actor.label = nia.label;
				actor.species = nia.species;
				actor.role = nia.role;
				actor.profession = nia.profession;
				actor.equipmentMaskOverride = VoxelEquipmentMaskForProfession(EcsVoxelProfession::Ranger);
				actor.adventurerAnimationGraph = nia.adventurerAnimationGraph;
				actor.adventurerMobilityLevel = nia.adventurerMobilityLevel;
				actor.enemyMaxHealth = nia.enemyMaxHealth;
				actor.enemyMaxStamina = nia.enemyMaxStamina;
				actor.enemyStaminaRegenPerSecond = nia.enemyStaminaRegenPerSecond;
				actor.combatHurtboxLocalCenter = nia.combatHurtboxLocalCenter;
				actor.enemyHurtboxHalfExtents = nia.enemyHurtboxHalfExtents;
			}
		}
		const EcsSpawnResult spawn = SpawnGameplayVoxelActorInternal(world, actor);
		if (spawn.root.IsValid()) {
			gGameplayArenaEntities.push_back(spawn.root);
			(enemy ? result.enemies : result.allies).push_back(spawn.root);
			if (partnerPractice && !enemy) {
				if (tnt) result.practiceTnt = spawn.root;
				else if (slot == static_cast<size_t>(GameplayArenaRosterArchetype::Ranger))
					result.practiceNia = spawn.root;
			}
		}
	};

	for (size_t i = 0; i < kGameplayArenaRosterArchetypeCount; ++i) {
		const int allyCount = isekai::arena::ClampRosterCount(config.allyCounts[i]);
		for (int index = 0; index < allyCount; ++index) {
			spawnRosterActor(kArenaRosterSpecs[i], false, allyOrdinal++, allyTotal, static_cast<int>(i));
		}
		const int enemyCount = isekai::arena::ClampRosterCount(config.enemyCounts[i]);
		for (int index = 0; index < enemyCount; ++index) {
			spawnRosterActor(kArenaRosterSpecs[i], true, enemyOrdinal++, enemyTotal, static_cast<int>(i));
		}
	}
	if (result.allies.size() != static_cast<size_t>(allyTotal) || result.enemies.size() != static_cast<size_t>(enemyTotal)) {
		DestroyGameplayArena(world);
		GameplayArenaRosterResult rejected{};
		rejected.mode = config.mode;
		return rejected;
	}
	result.allyCount = static_cast<uint32_t>(result.allies.size());
	result.enemyCount = static_cast<uint32_t>(result.enemies.size());
	world.UpdateWorldTransforms();
	result.launched = isekai::arena::SupportsRoster(result.allyCount, result.enemyCount, config.CountsPlayerInRoster());
	if (result.launched) {
		gGameplayArenaActive = true;
		gGameplayArenaActiveMode = config.mode;
		gGameplayArenaActiveAllyCount = result.allyCount;
		gGameplayArenaActiveEnemyCount = result.enemyCount;
	}
	printf("[Arena] %s roster launched allies=%u enemies=%u center=(%.2f, %.2f, %.2f)\n",
		config.mode == GameplayArenaBattleMode::Legion ? "legion" : "encounter",
		result.allyCount, result.enemyCount, center.x, center.y, center.z);
	return result;
}

bool IsGameplayArenaActive(const EcsWorld& world) {
	return GameplayArenaRegistryMatchesWorld(world) && gGameplayArenaActive;
}

GameplayArenaBattleMode GameplayArenaActiveMode(const EcsWorld& world) {
	return GameplayArenaRegistryMatchesWorld(world)
		? gGameplayArenaActiveMode : GameplayArenaBattleMode::Encounter;
}

uint32_t GameplayArenaActiveAllyCount(const EcsWorld& world) {
	return GameplayArenaRegistryMatchesWorld(world) ? gGameplayArenaActiveAllyCount : 0;
}

uint32_t GameplayArenaActiveEnemyCount(const EcsWorld& world) {
	return GameplayArenaRegistryMatchesWorld(world) ? gGameplayArenaActiveEnemyCount : 0;
}

GameplayCombatObstructionDiagnosticState SpawnCombatObstructionDiagnostic(
	EcsWorld& world, const DirectX::XMFLOAT3& center, EcsEntity player) {
	auto& state = gCombatObstructionDiagnostic;
	auto& runtime = gCombatObstructionDiagnosticRuntime;
	// Only a previous fixture in this same world belongs to this function. Never
	// clear ordinary rosters/encounters or interpret ids from a different world.
	if (runtime.world == &world) {
		const auto destroyOwnRoot = [&](EcsEntity root, const char* name) {
			if (IsCombatObstructionNamedEntity(world, root, name)) world.DestroyEntityHierarchy(root);
		};
		destroyOwnRoot(state.enemy, "CombatObstructionDiagnostic.Guard.CubeRig");
		destroyOwnRoot(state.door, "CombatObstructionDiagnostic.Door");
		destroyOwnRoot(state.floor, "CombatObstructionDiagnostic.Floor");
	}
	state = {};
	runtime = {};
	runtime.world = &world;
	state.player = player;
	state.center = center;
	if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
		!world.IsAlive(player) || !world.GetTransform(player) ||
		!world.GetCombatStats(player) || !world.GetCombatActionState(player)) {
		state.invalidReason = "invalid_spawn_player_or_center";
		state.phase = GameplayCombatObstructionDiagnosticPhase::Invalid;
		LogCombatObstructionDiagnostic(world, "spawn_rejected");
		return state;
	}

	// The finite floor is a disposable diagnostic prop, following the existing
	// local arena fixture lifecycle, not authored/SDK map construction.
	const EcsSpawnResult floor = world.SpawnPrefab(BuildGameplayLevelPrimitive(
		"CombatObstructionDiagnostic.Floor", PrimitiveMeshKind::Cube,
		{ center.x, center.y - 0.10f, center.z }, { 12.0f, 0.20f, 12.0f },
		{ 0.24f, 0.28f, 0.30f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Ground));
	state.floor = floor.root;

	EcsPrefabDesc gate = BuildGameplayLevelPrimitive(
		"CombatObstructionDiagnostic.Door", PrimitiveMeshKind::Cube,
		{ center.x, center.y + 1.50f, center.z }, { 4.40f, 3.0f, 0.12f },
		{ 0.66f, 0.28f, 0.12f, 1.0f }, EcsColliderShape::Box, PhysicsColliderRole::Kinematic);
	ConfigureRigidBody(gate.root, EcsPhysicsBodyType::Kinematic);
	ConfigureColliderRole(gate.root, PhysicsColliderRole::Kinematic);
	gate.root.hasDoor = true;
	gate.root.door.open = false;
	gate.root.door.progress = 0.0f;
	gate.root.door.speed = 120.0f;
	gate.root.door.closedPosition = gate.root.transform.position;
	gate.root.door.openOffset = { 0.0f, 3.40f, 0.0f };
	gate.root.door.initialized = true;
	gate.root.door.debugLabel = "Combat obstruction diagnostic gate";
	// Deliberately no Interactable: E cannot silently bypass the action sequence,
	// and this diagnostic supplies no player-facing tutorial/UI narration.
	state.door = world.SpawnPrefab(gate).root;
	state.damageableGate = GetEnvironmentFlag(L"DX12_COMBAT_DAMAGEABLE_GATE_DIAGNOSTIC", false);
	if (state.damageableGate && world.IsAlive(state.door)) {
		EcsDamageableWorldComponent durability = {};
		durability.faction = EcsCombatFaction::Enemy;
		durability.maxDurability = 24.0f;
		durability.durability = 24.0f;
		durability.openDoorOnDestroyed = true;
		world.AddDamageableWorld(state.door, durability);
		EcsHurtboxComponent gateHurtbox = {};
		// The primitive Transform carries full dimensions. Local half extents
		// are normalized, not a second multiplication by world meters.
		gateHurtbox.localCenter = {};
		gateHurtbox.halfExtents = { 0.5f, 0.5f, 0.5f };
		world.AddHurtbox(state.door, gateHurtbox);
		state.gateDurability = durability.durability;
	}

	GameplayVoxelActorDesc guard = {};
	guard.name = "CombatObstructionDiagnostic.Guard";
	guard.label = "Guard";
	guard.role = GameplayVoxelActorRole::Guard;
	guard.species = EcsVoxelSpecies::Human;
	guard.profession = EcsVoxelProfession::Guard;
	guard.position = { center.x, center.y, center.z + 0.70f };
	guard.yaw = 3.14159265f;
	guard.enemy = true;
	guard.enemyAiEnabled = true;
	guard.battlefieldUnifiedVisual = true;
	guard.enemyMaxHealth = 10000.0f;
	guard.enemyMaxStamina = 100.0f;
	guard.enemyAggroRadius = 8.0f;
	guard.enemyAttackRange = 1.65f;
	guard.enemyPreferredDistance = 1.30f;
	guard.enemyLeashRadius = 8.0f;
	guard.enemyAttackCooldown = 1.65f;
	guard.enemyAllowSweepAttack = 0;
	guard.enemyAllowPunchAttack = 0;
	guard.enemyAllowJumpAttack = 0;
	guard.enemyRanged = 0;
	auto enemy = BuildVoxelActorPrefab(guard);
	// Descriptor zero means "role default", so tune this fixture prefab directly
	// instead of changing ordinary Guard defaults. Authored attack travel and
	// genuine knockback remain untouched and must be visible in the logs.
	if (enemy) {
		enemy->root.simpleEnemyAi.moveSpeed = 0.0f;
		enemy->root.simpleEnemyAi.backoffSpeed = 0.0f;
		enemy->root.simpleEnemyAi.strafeSpeed = 0.0f;
		enemy->root.simpleEnemyAi.repositionChance = 0.0f;
		enemy->root.simpleEnemyAi.aiProfile = 0;
		state.enemy = world.SpawnPrefab(*enemy).root;
	}
	if (!world.IsAlive(state.floor) || !world.IsAlive(state.door) || !world.IsAlive(state.enemy)) {
		state.invalidReason = "fixture_spawn_incomplete";
		state.phase = GameplayCombatObstructionDiagnosticPhase::Invalid;
		LogCombatObstructionDiagnostic(world, "spawn_incomplete");
		return state;
	}

	// Initial setup only, never a heal/damage writer during the observation loop.
	EcsCombatStatsComponent* playerStats = world.GetCombatStats(player);
	playerStats->maxHealth = 10000.0f;
	playerStats->health = 10000.0f;
	const auto recent = world.GetRecentGameplayEvents(1);
	if (!recent.empty()) runtime.eventSequence = recent.back().sequence;
	runtime.previousPlayerAction = *world.GetCombatActionState(player);
	runtime.previousEnemyAction = *world.GetCombatActionState(state.enemy);
	runtime.previousDoorPosition = world.GetTransform(state.door)->position;
	runtime.previousDoorClosed = true;
	state.spawned = true;
	state.phase = GameplayCombatObstructionDiagnosticPhase::Closed;
	LogCombatObstructionDiagnostic(world, "spawn_closed_waiting_real_light_attack");
	return state;
}

void UpdateCombatObstructionDiagnostic(EcsWorld& world, float deltaTime, EcsEntity player) {
	auto& state = gCombatObstructionDiagnostic;
	auto& runtime = gCombatObstructionDiagnosticRuntime;
	if (!state.spawned || runtime.world != &world) return;
	const float dt = std::isfinite(deltaTime) ? (std::max)(0.0f, (std::min)(deltaTime, 0.1f)) : 0.0f;
	state.elapsedSeconds += dt;
	if (!SameCombatObstructionEntity(player, state.player) || !world.IsAlive(state.player) ||
		!IsCombatObstructionNamedEntity(world, state.enemy, "CombatObstructionDiagnostic.Guard.CubeRig") ||
		!IsCombatObstructionNamedEntity(world, state.door, "CombatObstructionDiagnostic.Door") ||
		!IsCombatObstructionNamedEntity(world, state.floor, "CombatObstructionDiagnostic.Floor")) {
		if (state.phase != GameplayCombatObstructionDiagnosticPhase::Invalid) {
			state.invalidReason = "actor_identity_or_lifetime_changed";
			TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "identity_invalid");
		}
		return;
	}
	EcsDoorComponent* door = world.GetDoor(state.door);
	const auto* doorTransform = world.GetTransform(state.door);
	const auto* playerTransform = world.GetTransform(state.player);
	const auto* enemyTransform = world.GetTransform(state.enemy);
	const auto* playerAction = world.GetCombatActionState(state.player);
	const auto* enemyAction = world.GetCombatActionState(state.enemy);
	const auto* playerStats = world.GetCombatStats(state.player);
	const auto* enemyStats = world.GetCombatStats(state.enemy);
	const auto* doorCollider = world.GetCollider(state.door);
	const auto* floorCollider = world.GetCollider(state.floor);
	const auto* doorBody = world.GetRigidBody(state.door);
	if (!door || !doorTransform || !playerTransform || !enemyTransform || !playerAction ||
		!enemyAction || !playerStats || !enemyStats || !doorCollider || !floorCollider || !doorBody ||
		!doorCollider->enabled || doorCollider->isTrigger || doorCollider->shape != EcsColliderShape::Box ||
		!floorCollider->enabled || floorCollider->isTrigger || floorCollider->shape != EcsColliderShape::Box ||
		!doorBody->enabled || doorBody->type != EcsPhysicsBodyType::Kinematic) {
		state.invalidReason = "fixture_required_component_missing";
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "component_invalid");
		return;
	}
	const auto positionNear = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return std::fabs(a.x - b.x) < 0.001f && std::fabs(a.y - b.y) < 0.001f && std::fabs(a.z - b.z) < 0.001f;
	};
	const DirectX::XMFLOAT3 actualOpenPosition = {
		door->closedPosition.x + door->openOffset.x,
		door->closedPosition.y + door->openOffset.y,
		door->closedPosition.z + door->openOffset.z };
	const bool actuallyClosed = door->progress <= 0.001f && positionNear(doorTransform->position, door->closedPosition);
	const bool actuallyOpen = door->progress >= 0.999f && positionNear(doorTransform->position, actualOpenPosition);
	// Door motion follows FixedGameplay contact resolution. Only attribute damage
	// to an endpoint observed on both sides of this tick; motion frames are unknown.
	const bool closedDuringCombatTick = actuallyClosed && runtime.previousDoorClosed;
	const bool openDuringCombatTick = actuallyOpen && runtime.previousDoorOpen;
	const bool separated = playerTransform->position.z < state.center.z - 0.06f &&
		enemyTransform->position.z > state.center.z + 0.06f &&
		std::fabs(playerTransform->position.x - state.center.x) < 2.10f &&
		std::fabs(enemyTransform->position.x - state.center.x) < 2.10f;
	if (!separated && state.actorsRemainSeparated &&
		(!state.damageableGate || state.phase == GameplayCombatObstructionDiagnosticPhase::Closed)) {
		state.actorsRemainSeparated = false;
		state.invalidReason = "actors_crossed_gate_plane_or_end";
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "separation_lost_no_actor_reset");
	}

	if (state.phase == GameplayCombatObstructionDiagnosticPhase::Opening && actuallyOpen) {
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Open, "actual_open_transform_observed");
	}
	if (state.phase == GameplayCombatObstructionDiagnosticPhase::ClosingAfterStartup && actuallyClosed) {
		state.closedBeforeActive = playerAction->actionSerial == state.closingAttackSerial &&
			IsCombatObstructionLightAction(playerAction->current) && playerAction->time < playerAction->startup;
		if (!state.closedBeforeActive) state.invalidReason = "actual_closed_not_observed_before_active";
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::ClosedAfterStartup,
			state.closedBeforeActive ? "actual_closed_before_active" : "actual_closed_timing_unverified");
	}

	// Read the immutable event history; do not drain events from normal gameplay.
	// HP deltas alone are not enough: only this exact pair/generation's positive
	// CombatDamage events prove the two open-door production damage directions.
	const auto events = world.GetGameplayEventsAfter(runtime.eventSequence, 256);
	if (!events.empty() && events.front().sequence != runtime.eventSequence + 1) {
		state.invalidReason = "event_history_gap_or_world_reset";
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "event_history_incomplete_no_zero_damage_claim");
		runtime.eventSequence = events.back().sequence;
		return;
	}
	for (const EcsGameplayEvent& event : events) {
		runtime.eventSequence = event.sequence;
		if (state.damageableGate && SameCombatObstructionEntity(event.target, state.door)) {
			if (event.type == EcsGameplayEvent::Type::WorldTargetDamaged && event.hasHealthDelta &&
				std::isfinite(event.healthBefore) && std::isfinite(event.healthAfter) && event.healthBefore > event.healthAfter) {
				if (!SameCombatObstructionEntity(event.actor, state.player) || !IsCombatObstructionLightAction(event.combatAction) ||
					event.actionSerial == 0 || event.actionSerial <= state.gateLastDamageSerial) {
					state.invalidReason = "gate_damage_not_a_distinct_real_player_light_contact";
					TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "gate_damage_identity_or_serial_invalid");
				}
				state.gateLastDamageSerial = event.actionSerial;
				state.gateDamageObserved += event.healthBefore - event.healthAfter;
				++state.gateDamageEvents;
			}
			if (event.type == EcsGameplayEvent::Type::WorldTargetDestroyed) ++state.gateDestroyedEvents;
			if (event.type == EcsGameplayEvent::Type::CombatDamage || event.type == EcsGameplayEvent::Type::CombatDeath) {
				++state.gateCharacterDeathEvents;
				state.invalidReason = "world_gate_entered_character_damage_or_death_pipeline";
				TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "world_target_event_isolation_failed");
			}
		}
		if (event.type == EcsGameplayEvent::Type::CombatActionStarted &&
			state.damageableGate && state.phase == GameplayCombatObstructionDiagnosticPhase::Open &&
			SameCombatObstructionEntity(event.actor, state.player) && IsCombatObstructionLightAction(event.combatAction) &&
			state.openProofSerial == 0) {
			state.openProofSerial = event.actionSerial;
			runtime.openProofAction = event.combatAction;
		}
		if (event.type == EcsGameplayEvent::Type::CombatActionStarted &&
			SameCombatObstructionEntity(event.actor, state.player) && IsCombatObstructionLightAction(event.combatAction) &&
			state.phase == GameplayCombatObstructionDiagnosticPhase::Closed && state.firstClosedAttackSerial == 0) {
			state.firstClosedAttackSerial = event.actionSerial;
			runtime.firstAction = event.combatAction;
			LogCombatObstructionDiagnostic(world, "first_closed_light_started");
		}
		if (event.type != EcsGameplayEvent::Type::CombatDamage || !event.hasHealthDelta ||
			!std::isfinite(event.healthBefore) || !std::isfinite(event.healthAfter) || event.healthBefore <= event.healthAfter) continue;
		const bool toPlayer = SameCombatObstructionEntity(event.actor, state.enemy) && SameCombatObstructionEntity(event.target, state.player);
		const bool toEnemy = SameCombatObstructionEntity(event.actor, state.player) && SameCombatObstructionEntity(event.target, state.enemy);
		if (!toPlayer && !toEnemy) continue;
		const float damage = event.healthBefore - event.healthAfter;
		if (!closedDuringCombatTick && !openDuringCombatTick) {
			(toPlayer ? state.transitionDamageToPlayer : state.transitionDamageToEnemy) += damage;
		}
		if (state.damageableGate && toEnemy && event.actionSerial == state.openProofSerial && state.openProofSerial != 0) {
			state.openProofDamage += damage;
		}
		if (state.phase == GameplayCombatObstructionDiagnosticPhase::Closed && closedDuringCombatTick) {
			(toPlayer ? state.initialClosedDamageToPlayer : state.initialClosedDamageToEnemy) += damage;
		}
		if (state.phase == GameplayCombatObstructionDiagnosticPhase::Open && openDuringCombatTick) {
			(toPlayer ? state.openDamageToPlayer : state.openDamageToEnemy) += damage;
			if (toPlayer) state.openEnemyDamageObserved = true;
			if (toEnemy) state.openPlayerDamageObserved = true;
		}
		if (state.phase == GameplayCombatObstructionDiagnosticPhase::ClosedAfterStartup && closedDuringCombatTick) {
			(toPlayer ? state.reclosedDamageToPlayer : state.reclosedDamageToEnemy) += damage;
			if (toEnemy && event.actionSerial == state.closingAttackSerial) state.closingOldActionDamage += damage;
		}
		if (runtime.logCount < kCombatObstructionDiagnosticLogLimit) {
			++runtime.logCount;
			printf("[CombatObstructionDiagnosticDamage] phase=%s sequence=%llu actor=%u:%u target=%u:%u action=%s serial=%u hp_before=%.3f hp_after=%.3f damage=%.3f actual_closed=%u actual_open=%u endpoint_held_during_combat=(%u,%u)\n",
				CombatObstructionDiagnosticPhaseName(state.phase), static_cast<unsigned long long>(event.sequence),
				event.actor.id, event.actor.generation, event.target.id, event.target.generation,
				CombatObstructionDiagnosticActionName(event.combatAction), event.actionSerial,
				event.healthBefore, event.healthAfter, damage, actuallyClosed ? 1u : 0u, actuallyOpen ? 1u : 0u,
				closedDuringCombatTick ? 1u : 0u, openDuringCombatTick ? 1u : 0u);
		}
		LogCombatObstructionDiagnostic(world, "real_damage_event");
	}

	if (state.damageableGate) {
		const EcsDamageableWorldComponent* durability = world.GetDamageableWorld(state.door);
		if (!durability || !std::isfinite(durability->durability) || durability->durability < 0.0f) {
			state.invalidReason = "damageable_gate_missing_or_nonfinite";
			TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "gate_durability_invalid");
			return;
		}
		state.gateDurability = durability->durability;
		state.gateDestroyed = durability->destroyed;
		if (state.openProofSerial != 0 && !state.openProofCompleted &&
			CombatObstructionActionFinished(*playerAction, state.openProofSerial, runtime.openProofAction, dt)) {
			state.openProofCompleted = true;
		}
		if (state.phase == GameplayCombatObstructionDiagnosticPhase::Closed && durability->destroyed) {
			if (state.gateDestroyedEvents != 1 || state.gateDamageEvents < 2 ||
				std::fabs(state.gateDamageObserved - durability->maxDurability) > 0.001f || !door->open) {
				state.invalidReason = "gate_destroyed_without_real_finite_damage_or_open_command";
				TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "gate_destruction_invalid");
			}
			else TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Opening, "real_gate_durability_exhausted");
		}
		// The diagnostic never writes HP or opens this gate. Only production
		// contact damage and the DamageableWorld door response can advance it.
		if (runtime.sampleRemaining <= 0.0f || playerAction->actionSerial != runtime.previousPlayerAction.actionSerial ||
			playerAction->current != runtime.previousPlayerAction.current ||
			!positionNear(doorTransform->position, runtime.previousDoorPosition)) {
			printf("[DamageableGateDiagnostic] phase=%s gate=%u:%u durability=%.3f damage=%.3f damage_events=%u destroyed_events=%u character_events=%u destroyed=%u actual_open=%u closed_actor_damage=(%.3f,%.3f) open_actor_damage=(%.3f,%.3f)\n",
				CombatObstructionDiagnosticPhaseName(state.phase), state.door.id, state.door.generation,
				state.gateDurability, state.gateDamageObserved, state.gateDamageEvents, state.gateDestroyedEvents,
				state.gateCharacterDeathEvents, state.gateDestroyed ? 1u : 0u, actuallyOpen ? 1u : 0u,
				state.initialClosedDamageToPlayer, state.initialClosedDamageToEnemy, state.openDamageToPlayer, state.openDamageToEnemy);
			fflush(stdout);
			runtime.sampleRemaining = 0.25f;
		}
		runtime.sampleRemaining -= dt;
		runtime.previousPlayerAction = *playerAction;
		runtime.previousEnemyAction = *enemyAction;
		runtime.previousDoorPosition = doorTransform->position;
		runtime.previousDoorClosed = actuallyClosed;
		runtime.previousDoorOpen = actuallyOpen;
		return;
	}
	if (state.phase == GameplayCombatObstructionDiagnosticPhase::Closed && state.firstClosedAttackSerial != 0) {
		if (CombatObstructionActionFinished(*playerAction, state.firstClosedAttackSerial, runtime.firstAction, dt)) {
			state.firstClosedAttackCompleted = true;
			LogCombatObstructionDiagnostic(world, "first_closed_light_complete_before_open_command");
			door->open = true;
			TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Opening, "open_command_after_complete_light");
		}
		else if (playerAction->actionSerial != state.firstClosedAttackSerial ||
			(!IsCombatObstructionLightAction(playerAction->current) && playerAction->current != EcsCombatActionId::None)) {
			state.invalidReason = "first_closed_light_interrupted_not_completed";
			TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "first_light_incomplete_keep_closed");
		}
	}
	if (state.phase == GameplayCombatObstructionDiagnosticPhase::Open) {
		if (!runtime.closeArmed && state.openPlayerDamageObserved && state.openEnemyDamageObserved) {
			runtime.closeArmed = true;
			runtime.closeEligibleAfterSerial = playerAction->actionSerial;
			LogCombatObstructionDiagnostic(world, "both_real_open_damage_directions_observed_wait_next_light");
		}
		else if (runtime.closeArmed && playerAction->actionSerial != runtime.closeEligibleAfterSerial &&
			IsCombatObstructionLightAction(playerAction->current)) {
			state.closingAttackSerial = playerAction->actionSerial;
			runtime.closingAction = playerAction->current;
			if (playerAction->time >= playerAction->startup) state.invalidReason = "close_command_observed_after_active_start";
			LogCombatObstructionDiagnostic(world, "next_real_light_started_before_close_command");
			door->open = false;
			TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::ClosingAfterStartup, "close_command_after_light_start");
		}
	}
	if ((state.phase == GameplayCombatObstructionDiagnosticPhase::ClosingAfterStartup ||
		state.phase == GameplayCombatObstructionDiagnosticPhase::ClosedAfterStartup) && !state.closingAttackCompleted &&
		(playerAction->actionSerial != state.closingAttackSerial ||
			(playerAction->current != runtime.closingAction && playerAction->current != EcsCombatActionId::None))) {
		state.invalidReason = "closing_light_interrupted_not_completed";
		TransitionCombatObstructionDiagnostic(world, GameplayCombatObstructionDiagnosticPhase::Invalid, "closing_light_incomplete_no_actor_reset");
	}
	if (state.phase == GameplayCombatObstructionDiagnosticPhase::ClosedAfterStartup && !state.closingAttackCompleted &&
		CombatObstructionActionFinished(*playerAction, state.closingAttackSerial, runtime.closingAction, dt)) {
		state.closingAttackCompleted = true;
		LogCombatObstructionDiagnostic(world, "reclosed_light_completed_keep_closed_no_auto_pass");
	}

	runtime.sampleRemaining -= dt;
	const bool actionEdge = playerAction->actionSerial != runtime.previousPlayerAction.actionSerial ||
		playerAction->current != runtime.previousPlayerAction.current ||
		enemyAction->actionSerial != runtime.previousEnemyAction.actionSerial || enemyAction->current != runtime.previousEnemyAction.current;
	if (runtime.sampleRemaining <= 0.0f || actionEdge || !positionNear(doorTransform->position, runtime.previousDoorPosition)) {
		LogCombatObstructionDiagnostic(world, actionEdge ? "actual_action_edge" : "actual_state_sample");
		runtime.sampleRemaining = 0.25f;
	}
	runtime.previousPlayerAction = *playerAction;
	runtime.previousEnemyAction = *enemyAction;
	runtime.previousDoorPosition = doorTransform->position;
	runtime.previousDoorClosed = actuallyClosed;
	runtime.previousDoorOpen = actuallyOpen;
}

const GameplayCombatObstructionDiagnosticState& GetCombatObstructionDiagnosticState() {
	return gCombatObstructionDiagnostic;
}

const char* GameplayInteractableKindName(EcsInteractableKind kind) {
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

GameplayTestLevelDesc BuildDefaultGameplayTestLevelDesc() {
	GameplayTestLevelDesc desc = {};
	desc.name = "ActionVerticalSlice.Level01";
	desc.playerStart = { 0.0f, 0.0f, -4.0f };
	desc.npcStart = { 0.8f, 0.0f, 7.0f };
	desc.girlDisplayStart = { -4.0f, 0.0f, 2.4f };
	desc.staticProps = {
		{ "SpawnHelmetStation", "Spawn Test Prop", EcsInteractableKind::SpawnPrefab, { -3.15f, 0.0f, 1.8f }, 0.0f },
		{ "PickupHelmet", "Supply Pickup", EcsInteractableKind::Pickup, { 2.65f, 0.0f, 2.0f }, 0.45f },
		{ "ToggleDoorLever", "Gate Lever", EcsInteractableKind::ToggleVisibility, { -1.85f, 0.0f, 7.5f }, 0.90f },
		{ "ToggleArenaMarker", "Arena Marker", EcsInteractableKind::ToggleVisibility, { 2.65f, 0.0f, 8.1f }, 1.35f }
	};
	GameplayLevelDoorDesc door = {};
	door.name = "Door.Gate";
	door.label = "Training Gate";
	door.position = { 0.0f, 0.0f, 11.5f };
	door.openOffset = { 0.0f, 1.8f, 0.0f };
	door.scaleMultiplier = 1.15f;
	door.speed = 2.8f;
	desc.doors.push_back(door);
	GameplayLevelPortalDesc portal = {};
	portal.name = "Portal.Home";
	portal.label = "Return Portal";
	portal.position = { -3.25f, 0.0f, 12.6f };
	portal.destination = { 0.0f, 0.0f, -3.4f };
	portal.yaw = 0.6f;
	portal.destinationYaw = 3.14159265f;
	portal.scaleMultiplier = 0.7f;
	portal.cooldownSeconds = 1.0f;
	desc.portals.push_back(portal);
	GameplayLevelTriggerDesc trigger = {};
	trigger.name = "Trigger.DoorPlate";
	trigger.label = "Door Pressure Plate";
	trigger.targetName = "Door.Gate";
	trigger.action = EcsTriggerActionKind::ToggleDoor;
	trigger.position = { 0.0f, 0.0f, 9.2f };
	trigger.halfExtents = { 1.25f, 1.2f, 1.25f };
	trigger.scaleMultiplier = 0.35f;
	desc.triggers.push_back(trigger);
	return desc;
}

	EcsSpawnResult SpawnGameplayEnemy(
		EcsWorld& world,
		const GameplayTestLevelAssets& assets,
		const DirectX::XMFLOAT3& position,
		float yawRadians,
		const char* name,
		const char* archetypeName) {
	GameplayTestLevelAssets selectedAssets = assets;
	if (IsArcherArchetype(archetypeName) && assets.archerAsset.IsValid()) {
		selectedAssets.npcAsset = assets.archerAsset;
		selectedAssets.npcModelPath = assets.archerModelPath;
		selectedAssets.npcUnitScale = assets.archerUnitScale;
	}
	EcsPrefabDesc prefab = selectedAssets.npcAsset.IsValid()
		? BuildGameplayNpcPrefab(selectedAssets, position)
		: BuildGameplayEnemyProxyPrefab(position);
	if (name && name[0] != '\0') {
		prefab.root.name = name;
	}
	prefab.root.transform.rotationEulerRadians.y = yawRadians;
	prefab.root.transform.useRotationQuaternion = false;
	if (archetypeName && archetypeName[0] != '\0') {
		ApplyEnemyArchetype(prefab.root, archetypeName);
		if (!assets.npcAsset.IsValid() && prefab.root.hasPrimitiveRenderable) {
			if (std::strcmp(archetypeName, "MutantBoss") == 0) {
				prefab.root.primitiveRenderable.color = { 0.42f, 0.88f, 0.45f, 1.0f };
			}
			else if (std::strcmp(archetypeName, "MutantGrunt") == 0) {
				prefab.root.primitiveRenderable.color = { 0.52f, 0.72f, 0.36f, 1.0f };
			}
			else if (std::strcmp(archetypeName, "Heavy") == 0) {
				prefab.root.transform.scale = { 0.86f, 1.78f, 0.86f };
				prefab.root.primitiveRenderable.color = { 0.82f, 0.18f, 0.12f, 1.0f };
			}
			else if (std::strcmp(archetypeName, "Fast") == 0) {
				prefab.root.transform.scale = { 0.56f, 1.28f, 0.56f };
				prefab.root.primitiveRenderable.color = { 1.0f, 0.42f, 0.10f, 1.0f };
			}
			else if (std::strcmp(archetypeName, "Archer") == 0) {
				prefab.root.transform.scale = { 0.58f, 1.55f, 0.58f };
				prefab.root.primitiveRenderable.color = { 0.30f, 0.62f, 0.96f, 1.0f };
			}
		}
	}
	return world.SpawnPrefab(prefab);
}

	bool ShouldSpawnOpenFieldHuntTest() {
		return GetEnvironmentFlag(L"DX12_OPEN_FIELD_HUNT_TEST", false);
	}

	EcsPrefabDesc BuildOpenFieldHuntMarkerPrefab(
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT4& color,
		EcsOpenFieldHuntRole role,
		float radius,
		uint32_t routeIndex = 0) {
		EcsPrefabDesc prefab = {};
		prefab.name = name ? name : "OpenFieldHunt.Marker";
		prefab.root.name = prefab.name;
		prefab.root.hasTransform = true;
		prefab.root.transform.position = position;
		prefab.root.transform.scale = scale;
		prefab.root.hasVisibility = true;
		prefab.root.visibility.visible = true;
		ConfigurePrimitiveRenderable(prefab.root, kind, color);
		prefab.root.hasOpenFieldHunt = true;
		prefab.root.openFieldHunt.role = role;
		prefab.root.openFieldHunt.radius = radius;
		prefab.root.openFieldHunt.routeIndex = routeIndex;
		prefab.root.openFieldHunt.label = prefab.name;
		prefab.root.hasTags = true;
		prefab.root.tags.mask = EcsBuiltInTags::Renderable | EcsBuiltInTags::Demo;
		if (role == EcsOpenFieldHuntRole::Camp || role == EcsOpenFieldHuntRole::RestPoint || role == EcsOpenFieldHuntRole::ResourceNode) {
			prefab.root.hasInteractable = true;
			prefab.root.interactable.kind = EcsInteractableKind::Pickup;
			prefab.root.interactable.range = (std::max)(2.0f, radius);
			prefab.root.interactable.cooldownSeconds = 0.35f;
			prefab.root.interactable.debugLabel = prefab.name;
		}
		if (role == EcsOpenFieldHuntRole::MonsterTerritory || role == EcsOpenFieldHuntRole::Shortcut) {
			prefab.root.hasCollider = true;
			prefab.root.collider.shape = EcsColliderShape::Box;
			prefab.root.collider.halfExtents = { 0.5f, 0.5f, 0.5f };
			prefab.root.collider.role = PhysicsColliderRole::Trigger;
			prefab.root.collider.isTrigger = true;
			prefab.root.collider.materialId = PhysicsMaterialId::Default;
			prefab.root.hasTriggerVolume = true;
			prefab.root.triggerVolume.halfExtents = { 0.5f, 0.5f, 0.5f };
			prefab.root.triggerVolume.action = EcsTriggerActionKind::None;
			prefab.root.triggerVolume.debugLabel = prefab.name;
			prefab.root.tags.mask |= EcsBuiltInTags::Trigger;
		}
		return prefab;
	}

	void SpawnOpenFieldHuntTestArea(EcsWorld& world, const GameplayTestLevelAssets& assets, GameplayTestLevelSpawnResult& result) {
		const EcsSpawnResult camp = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Camp.South",
			{ -8.0f, 0.05f, -3.0f },
			{ 1.4f, 0.35f, 1.4f },
			PrimitiveMeshKind::Cylinder,
			{ 0.18f, 0.85f, 0.95f, 1.0f },
			EcsOpenFieldHuntRole::Camp,
			3.3f));
		(void)camp;
		++result.staticPropCount;
		++result.interactableCount;

		const EcsSpawnResult rest = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.RestPoint.Ridge",
			{ 7.5f, 0.05f, 5.2f },
			{ 0.8f, 0.8f, 0.8f },
			PrimitiveMeshKind::Capsule,
			{ 0.15f, 0.95f, 0.55f, 1.0f },
			EcsOpenFieldHuntRole::RestPoint,
			2.4f));
		(void)rest;
		++result.staticPropCount;
		++result.interactableCount;

		const EcsSpawnResult territory = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Territory.Alpha",
			{ 8.0f, 0.2f, 14.0f },
			{ 12.0f, 0.35f, 10.0f },
			PrimitiveMeshKind::Cube,
			{ 1.0f, 0.45f, 0.10f, 0.25f },
			EcsOpenFieldHuntRole::MonsterTerritory,
			13.0f));
		++result.staticPropCount;
		++result.triggerCount;

		EcsEntity huntTarget = {};
		const EcsSpawnResult enemy = SpawnGameplayEnemy(
			world,
			assets,
			{ 8.0f, 0.0f, 14.0f },
			-2.65f,
			"Hunt.Target.Alpha",
			"Grunt");
		if (enemy.root.IsValid()) {
			huntTarget = enemy.root;
			if (world.GetGltfRenderable(enemy.root)) {
				result.gltfEntities.push_back(enemy.root);
			}
			EcsOpenFieldHuntComponent hunt = {};
			hunt.role = EcsOpenFieldHuntRole::HuntTarget;
			hunt.linkedTerritory = territory.root;
			hunt.radius = 2.2f;
			hunt.label = "Hunt Target Alpha";
			world.AddOpenFieldHunt(enemy.root, hunt);
			EcsHuntTargetRuntimeComponent runtime = {};
			runtime.state = EcsHuntTargetState::Patrol;
			runtime.previousState = EcsHuntTargetState::Patrol;
			runtime.territory = territory.root;
			runtime.homePosition = { 8.0f, 0.0f, 14.0f };
			runtime.patrolTarget = runtime.homePosition;
			runtime.alertRadius = 16.0f;
			runtime.chaseRadius = 8.5f;
			runtime.returnRadius = 20.0f;
			runtime.patrolRadius = 5.0f;
			runtime.label = "Hunt Target Alpha";
			runtime.initialized = true;
			world.AddHuntTargetRuntime(enemy.root, runtime);
			if (EcsSimpleEnemyAiComponent* ai = world.GetSimpleEnemyAi(enemy.root)) {
				ai->enabled = false;
				ai->aggroRadius = 16.0f;
				ai->leashRadius = 20.0f;
				ai->moveSpeed = 1.55f;
			}
		}
		else {
			const EcsSpawnResult marker = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
				"Hunt.Target.MarkerFallback",
				{ 8.0f, 0.6f, 14.0f },
				{ 0.8f, 1.3f, 0.8f },
				PrimitiveMeshKind::Capsule,
				{ 1.0f, 0.22f, 0.12f, 1.0f },
				EcsOpenFieldHuntRole::HuntTarget,
				2.2f));
			huntTarget = marker.root;
			if (EcsOpenFieldHuntComponent* hunt = world.GetOpenFieldHunt(marker.root)) {
				hunt->linkedTerritory = territory.root;
			}
			world.AddHuntTargetRuntime(marker.root, EcsHuntTargetRuntimeComponent{});
		}

		const DirectX::XMFLOAT3 trackPositions[] = {
			{ -2.5f, 0.10f, 1.8f },
			{ 1.5f, 0.10f, 5.8f },
			{ 4.8f, 0.10f, 9.2f },
			{ 7.0f, 0.10f, 12.2f }
		};
		const uint32_t trackCount = static_cast<uint32_t>(sizeof(trackPositions) / sizeof(trackPositions[0]));
		for (uint32_t i = 0; i < trackCount; ++i) {
			const EcsSpawnResult track = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
				"Hunt.TrackMarker",
				trackPositions[i],
				{ 0.35f, 0.35f, 0.35f },
				PrimitiveMeshKind::Sphere,
				{ 1.0f, 0.86f, 0.20f, 1.0f },
				EcsOpenFieldHuntRole::TrackMarker,
				1.25f,
				i));
			if (EcsOpenFieldHuntComponent* hunt = world.GetOpenFieldHunt(track.root)) {
				hunt->linkedTarget = huntTarget;
				hunt->linkedTerritory = territory.root;
			}
			++result.staticPropCount;
		}

		const EcsSpawnResult herbs = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Resource.Herbs",
			{ -5.5f, 0.10f, 4.5f },
			{ 0.55f, 0.55f, 0.55f },
			PrimitiveMeshKind::Sphere,
			{ 0.35f, 0.95f, 0.30f, 1.0f },
			EcsOpenFieldHuntRole::ResourceNode,
			2.0f));
		(void)herbs;
		const EcsSpawnResult ore = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Resource.Ore",
			{ 10.2f, 0.10f, 7.8f },
			{ 0.65f, 0.45f, 0.65f },
			PrimitiveMeshKind::Cone,
			{ 0.55f, 0.72f, 1.0f, 1.0f },
			EcsOpenFieldHuntRole::ResourceNode,
			2.0f));
		(void)ore;
		result.staticPropCount += 2;
		result.interactableCount += 2;

		const EcsSpawnResult landmark = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Landmark.StoneArch",
			{ 3.0f, 0.2f, 15.8f },
			{ 0.7f, 2.0f, 0.7f },
			PrimitiveMeshKind::Cylinder,
			{ 0.55f, 0.72f, 1.0f, 1.0f },
			EcsOpenFieldHuntRole::Landmark,
			2.0f));
		(void)landmark;
		++result.staticPropCount;

		const EcsSpawnResult shortcut = world.SpawnPrefab(BuildOpenFieldHuntMarkerPrefab(
			"Hunt.Shortcut.LogBridge",
			{ 4.8f, 0.15f, 3.0f },
			{ 2.2f, 0.18f, 0.65f },
			PrimitiveMeshKind::Cube,
			{ 0.95f, 0.72f, 0.22f, 1.0f },
			EcsOpenFieldHuntRole::Shortcut,
			2.0f));
		(void)shortcut;
		++result.staticPropCount;
		++result.triggerCount;
	}

GameplayTestLevelSpawnResult SpawnGameplayTestLevel(EcsWorld& world, const GameplayTestLevelAssets& assets) {
	return SpawnGameplayTestLevel(world, assets, BuildDefaultGameplayTestLevelDesc());
}

namespace {
struct LoadedDirectionalCycle {
	const CubeRigClipV2Asset* walk = nullptr;
	const CubeRigClipV2Asset* run = nullptr;
};

// Ordinary animation choices are explicit design decisions, not "search the
// library for attack". Preserve existing combat bindings and their hit windows.
const char* LibraryIdle(const CubeRigV2BattlefieldPoseRequest& r) {
	const bool variant=(r.clipVariant&1u)!=0;
	switch (r.animationSet) {
	case CubeRigV2AnimationSet::Ambient:
		return isekai::culture::AmbientIdle(r.ambientLocomotion==CubeRigV2AmbientLocomotion::Standard,r.clipVariant);
	case CubeRigV2AnimationSet::SwordShield:
		return variant ? "Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle_2.cuberigclip"
			: "Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip";
	case CubeRigV2AnimationSet::GreatSword:
		return variant ? "Res/Gameplay/CubeRig/Library/Clips/great_sword_pack/great_sword_idle_2.cuberigclip"
			: "Res/Gameplay/CubeRig/Library/Clips/great_sword_pack/great_sword_idle.cuberigclip";
	case CubeRigV2AnimationSet::Mage:
		return variant ? "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_02.cuberigclip"
			: "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle.cuberigclip";
	case CubeRigV2AnimationSet::Priest:
		return isekai::culture::PriestIdle(r.clipVariant);
	default: return nullptr;
	}
}
constexpr char kLibraryDismiss[]="Res/Gameplay/CubeRig/Library/Clips/gestures_pack_basic/dismissing_gesture.cuberigclip";

struct AmbientStridePaths { const char* walk; const char* run; };
AmbientStridePaths AmbientStride(CubeRigV2AmbientLocomotion style) {
	const char* special = nullptr;
	switch (style) {
	case CubeRigV2AmbientLocomotion::Holding: special = "Res/Gameplay/CubeRig/Clips/ambient/holding_walk.cuberigclip"; break;
	case CubeRigV2AmbientLocomotion::Drunk: special = "Res/Gameplay/CubeRig/Clips/ambient/drunk_walk.cuberigclip"; break;
	case CubeRigV2AmbientLocomotion::CarryCase: special = "Res/Gameplay/CubeRig/Clips/ambient/carry_case_walk.cuberigclip"; break;
	default: break;
	}
	return special ? AmbientStridePaths{special, special} : AmbientStridePaths{
		"Res/Gameplay/CubeRig/Clips/ambient/male_walking.cuberigclip",
		"Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/running.cuberigclip"};
}

LoadedDirectionalCycle LoadBattlefieldDirectionalCycle(CubeRigV2AnimationSet set, size_t direction) {
	using namespace isekai::character;
	DirectionalClipFamily family;
	switch (set) {
	case CubeRigV2AnimationSet::SwordShield: family = DirectionalClipFamily::SwordShield; break;
	case CubeRigV2AnimationSet::GreatSword: family = DirectionalClipFamily::GreatSword; break;
	case CubeRigV2AnimationSet::HandAxe: family = DirectionalClipFamily::HandAxe; break;
	case CubeRigV2AnimationSet::FrostInvoker:
	case CubeRigV2AnimationSet::Mage:
	case CubeRigV2AnimationSet::Priest:
	case CubeRigV2AnimationSet::ReedPriest: family = DirectionalClipFamily::Magic; break;
	case CubeRigV2AnimationSet::Archer: family = DirectionalClipFamily::Ranged; break;
	default: return {};
	}
	struct Entry { LoadedDirectionalCycle pair; bool loaded = false; };
	static Entry cache[static_cast<size_t>(DirectionalClipFamily::Count)][static_cast<size_t>(TravelDirection::Count)];
	auto& entry = cache[static_cast<size_t>(family)][direction];
	if (!entry.loaded) {
		const auto paths = DirectionalClips(family, static_cast<TravelDirection>(direction));
		entry.pair = { GetCubeRigClipV2(paths.walk), GetCubeRigClipV2(paths.run) };
		entry.loaded = true;
	}
	return entry.pair;
}

bool SampleBattlefieldStride(const CubeRigClipV2Asset& walk,const CubeRigClipV2Asset& run,
	float phase,float runWeight,CubeRigV1Pose& output,CubeRigBattlefieldCycleCache* cycles) {
	const float walkTime = CubeRigClipV2LocomotionPhaseTime(walk,phase);
	const float runTime = CubeRigClipV2LocomotionPhaseTime(run,phase);
	const auto sample = [&](CubeRigV1Pose& pose,bool uncached=false) {
		auto* clipCache = uncached ? nullptr : cycles;
		CubeRigV1Pose walkPose{}, runPose{};
		if (!SampleBattlefieldDisplayClip(walk,walkTime,walkPose,clipCache) ||
			!SampleBattlefieldDisplayClip(run,runTime,runPose,clipCache)) return false;
		BlendCubeRigV1LocalPoses(walkPose,runPose,runWeight,pose);
		return true;
	};
	return cycles ? cycles->FindOrSampleStride(walk,walkTime,run,runTime,runWeight,output,sample) : sample(output);
}

bool SampleBattlefieldDirectionalStride(const CubeRigV2BattlefieldPoseRequest& request,
	float phase, CubeRigV1Pose& output, const std::string*& dominantSource, CubeRigBattlefieldCycleCache* cycles) {
	float total = 0.0f;
	float largestWeight = 0.0f;
	for (size_t i = 0; i < request.travel.size(); ++i) {
		const float weight = request.travel[i];
		if (weight <= 0.0f) continue;
		const auto clips = LoadBattlefieldDirectionalCycle(request.animationSet, i);
		if (!clips.walk || !clips.run) return false;
		CubeRigV1Pose stride{};
		if (!SampleBattlefieldStride(*clips.walk,*clips.run,phase,request.runWeight,stride,cycles)) return false;
		if (weight > largestWeight) {
			largestWeight = weight;
			dominantSource = &(request.runWeight >= .5f ? clips.run : clips.walk)->path;
		}
		if (total <= 0.0f) output = stride;
		else BlendCubeRigV1LocalPoses(output, stride, weight / (total + weight), output);
		total += weight;
	}
	return total > 0.0f;
}
} // namespace

bool GetCubeRigAmbientLocomotionCycle(CubeRigV2AmbientLocomotion style, CubeRigDirectionalCycle& out) {
	const auto paths = AmbientStride(style);
	const auto* walk = GetCubeRigClipV2(paths.walk);
	const auto* run = GetCubeRigClipV2(paths.run);
	if (!walk || !run || !walk->looping || !run->looping ||
		walk->rootMotionDistance <= 0.001f || run->rootMotionDistance <= 0.001f) return false;
	out = {walk->rootMotionDistance, run->rootMotionDistance, walk->duration, run->duration};
	return true;
}

bool GetCubeRigDirectionalCycle(CubeRigV2AnimationSet set,
	const isekai::character::TravelWeights& weights, CubeRigDirectionalCycle& out) {
	CubeRigDirectionalCycle outCycle{};
	float total = 0.0f;
	for (size_t i = 0; i < weights.size(); ++i) {
		const float w = weights[i];
		if (w <= 0.0f) continue;
		const auto clips = LoadBattlefieldDirectionalCycle(set, i);
		if (!clips.walk || !clips.run || clips.walk->rootMotionDistance <= 0.001f ||
			clips.run->rootMotionDistance <= 0.001f) return false;
		outCycle.walkDistance += clips.walk->rootMotionDistance * w;
		outCycle.runDistance += clips.run->rootMotionDistance * w;
		outCycle.walkDuration += clips.walk->duration * w;
		outCycle.runDuration += clips.run->duration * w;
		total += w;
	}
	if (total <= 0.0f) return false;
	out = { outCycle.walkDistance / total, outCycle.runDistance / total,
		outCycle.walkDuration / total, outCycle.runDuration / total };
	return true;
}

static bool SampleCubeRigV2BattlefieldPoseInternal(
	const CubeRigV2BattlefieldPoseRequest& request,
	CubeRigV2BattlefieldPose& outPose,
	bool sampleDiscardedLocomotion,
	CubeRigV2AdventurerAnimationState* adventurer = nullptr,
	const isekai::character::AnimationPresentationIdentity& identity = {},
	double presentationSeconds = 0.0, bool equipmentBind = false,
	CubeRigBattlefieldCycleCache* cycles = nullptr) {
	using isekai::character::AnimationLane;
	using Clock = BattlefieldDisplayTiming::Clock;
	const bool timing = cycles && gBattlefieldDisplayTiming.enabled;
	const auto mixStart = timing ? Clock::now() : Clock::time_point{};
	outPose = {};
	const char* idlePath = nullptr;
	const char* walkPath = nullptr;
	const char* runPath = nullptr;
	const bool alternateClip = (request.clipVariant & 1u) != 0u;
	switch (request.animationSet) {
	case CubeRigV2AnimationSet::HandAxe:
		idlePath = alternateClip ? "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_idle_looking_ver_1.cuberigclip" :
			"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_idle.cuberigclip";
		walkPath = "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_forward.cuberigclip";
		runPath = "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_run_forward.cuberigclip";
		break;
	case CubeRigV2AnimationSet::Husk:
		idlePath = alternateClip ? "Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/zombie_idle_2.cuberigclip" :
			"Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/zombie_idle.cuberigclip";
		walkPath = "Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/walking.cuberigclip";
		runPath = "Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/zombie_running.cuberigclip";
		break;
	case CubeRigV2AnimationSet::FrostInvoker:
	case CubeRigV2AnimationSet::ReedPriest:
	case CubeRigV2AnimationSet::Priest:
	case CubeRigV2AnimationSet::Mage: {
		// Preserve the reference idle for equipment binds; LibraryIdle selects
		// the live staff role's idle only after the bind has been resolved.
		switch (request.animationSet) {
		case CubeRigV2AnimationSet::FrostInvoker:
			idlePath = "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_03.cuberigclip";
			break;
		case CubeRigV2AnimationSet::ReedPriest:
			idlePath = "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_04.cuberigclip";
			break;
		case CubeRigV2AnimationSet::Priest:
			idlePath = "Res/Gameplay/CubeRig/Clips/ambient/idle.cuberigclip";
			break;
		default:
			idlePath = alternateClip
				? "Res/Gameplay/CubeRig/Clips/archer/standing_idle_02_looking.cuberigclip"
				: "Res/Gameplay/CubeRig/Clips/archer/unarmed_idle_01.cuberigclip";
			break;
		}
		using namespace isekai::character;
		const auto stride = DirectionalClips(DirectionalClipFamily::Magic,TravelDirection::Forward);
		walkPath = stride.walk;
		runPath = stride.run;
		break;
	}
	case CubeRigV2AnimationSet::Ambient: {
		idlePath = "Res/Gameplay/CubeRig/Clips/ambient/idle.cuberigclip";
		const auto stride = AmbientStride(request.ambientLocomotion);
		walkPath = stride.walk;
		runPath = stride.run;
		break;
	}
	case CubeRigV2AnimationSet::GreatSword:
		idlePath = alternateClip
			? "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_idle_2.cuberigclip"
			: "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_idle.cuberigclip";
		// The source pack's walk_2 and run tracks travel along negative local Z.
		// Use the positive-root-motion pair for forward gameplay locomotion.
		walkPath = "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_walk.cuberigclip";
		runPath = "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_run_2.cuberigclip";
		break;
	case CubeRigV2AnimationSet::Archer:
		idlePath = alternateClip
			? "Res/Gameplay/CubeRig/Clips/archer/standing_idle_02_looking.cuberigclip"
			: "Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip";
		walkPath = "Res/Gameplay/CubeRig/Clips/archer/standing_walk_forward.cuberigclip";
		runPath = "Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip";
		break;
	case CubeRigV2AnimationSet::SwordShield:
	default:
		idlePath = alternateClip
			? "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle_2.cuberigclip"
			: "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle.cuberigclip";
		walkPath = "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk.cuberigclip";
		runPath = "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_run.cuberigclip";
		break;
	}
	if (!equipmentBind) if (const char* library=LibraryIdle(request)) idlePath=library;
	const CubeRigClipV2Asset* idleClip = GetCubeRigClipV2(idlePath);
	const CubeRigClipV2Asset* walkClip = GetCubeRigClipV2(walkPath);
	const CubeRigClipV2Asset* runClip = GetCubeRigClipV2(runPath);
	if (!idleClip || !walkClip || !runClip) {
		return false;
	}

	CubeRigV1Pose sampledPose = {};
	const bool persistentTwoHandCarry =
		request.animationSet == CubeRigV2AnimationSet::Ambient &&
		request.ambientLocomotion == CubeRigV2AmbientLocomotion::CarryCase &&
		request.action == EcsCombatActionId::None &&
		!IsCombatSupportCastActive(request.supportCast) &&
		!request.dead && !request.reviving;

	const char* overridePath = nullptr;
	isekai::character::WeaponReadyTake readyTake{};
	isekai::character::AirContactTake lowerAirTake{};
	isekai::character::AirContactPhase lowerAirPhase=isekai::character::AirContactPhase::None;
	const CubeRigClipV2Asset* lowerAirClip=nullptr;
	const CubeRigClipV2Asset* armedSettleClip=nullptr;
	isekai::character::RunSettleTake armedSettleTake{};
	bool cinderOperate=false;
	const CubeRigCombatClipBinding* combatBinding = nullptr;
	const CubeRigCombatClipBinding* supportBinding = nullptr;
	isekai::character::AnimationStateKey animationKey = {
		AnimationLane::Locomotion, static_cast<uint16_t>(request.animationSet), 0, 0 };
	float transitionSeconds = 0.13f;
	float authoritySeconds = request.actionTime;
	float exactPoseFromSeconds = request.actionStartup;
	float overrideProgress = CubeRigClamp01(request.actionProgress);
	if (request.dead || request.reviving) {
		animationKey.lane = request.dead ? AnimationLane::Death : AnimationLane::Revive;
		transitionSeconds = request.dead ? 0.10f : 0.12f;
		overrideProgress = request.dead
			? CubeRigClamp01(request.deathProgress)
			: 1.0f - CubeRigClamp01(request.reviveProgress);
		overridePath = isekai::character::AuthoredDefeatClip(request.animationSet, request.defeatPresentationSide,
			request.deathVariant);
		animationKey.clipSlot = static_cast<uint16_t>(request.defeatPresentationSide);
	}
	else if ((request.hitWeight > 0.01f && request.action == EcsCombatActionId::None) ||
		request.action == EcsCombatActionId::HitReact) {
		animationKey.lane = AnimationLane::Hit;
		animationKey.serial = request.actionSerial;
		const bool confirmedReaction = request.action == EcsCombatActionId::HitReact;
		const auto side = confirmedReaction ? request.hitPresentationSide : isekai::character::ImpactSide::Unknown;
		animationKey.clipSlot = static_cast<uint16_t>(side);
		// Hit holds are local to the fighter. A wall-clock crossfade or an
		// independent .52s reaction timer would visibly advance through the pause.
		transitionSeconds = confirmedReaction ? 0.f : 0.065f;
		overrideProgress = confirmedReaction
			? CharacterContactExecution::HitReactionClipProgress(request.actionTime, request.actionDuration)
			: request.hitWeight > 0.01f
			? CubeRigClamp01(request.hitProgress)
			: CubeRigClamp01(request.actionProgress);
		overridePath = isekai::character::AuthoredImpactClip(request.animationSet, side);
		if (!overridePath) switch (request.animationSet) {
		case CubeRigV2AnimationSet::Husk:
			overridePath = alternateClip ? "Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/zombie_reaction_hit_2.cuberigclip" :
				"Res/Gameplay/CubeRig/Library/Clips/not_so_scary_zombie_pack/zombie_reaction_hit.cuberigclip";
			break;
		case CubeRigV2AnimationSet::GreatSword:
			overridePath = alternateClip
				? "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_impact_2.cuberigclip"
				: "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_impact.cuberigclip";
			break;
		case CubeRigV2AnimationSet::SwordShield:
			overridePath = alternateClip
				? "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_impact_2.cuberigclip"
				: "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_impact.cuberigclip";
			break;
		default:
			overridePath = "Res/Gameplay/CubeRig/Clips/archer/standing_react_small_from_front.cuberigclip";
			break;
		}
	}
	else if (request.action != EcsCombatActionId::None) {
		combatBinding = FindCubeRigCombatClipBinding(request.animationSet, request.action, request.dodgeDirection);
		if (!combatBinding) return false;
		overridePath = combatBinding->clipPath.c_str();
		animationKey.lane = AnimationLane::Action;
		animationKey.clipSlot = static_cast<uint16_t>(request.action);
		animationKey.serial = request.actionSerial;
		transitionSeconds = combatBinding->blendSeconds;
	}
	else if (IsCombatSupportCastActive(request.supportCast)) {
		const auto& cast = request.supportCast;
		if ((cast.kind != CombatSupportCastKind::Heal && cast.kind != CombatSupportCastKind::Revive) ||
			!std::isfinite(cast.elapsedSeconds) || !std::isfinite(cast.durationSeconds) ||
			!std::isfinite(cast.releaseSeconds) || !std::isfinite(cast.contactDurationSeconds) ||
			cast.elapsedSeconds < 0.0f || cast.elapsedSeconds > cast.durationSeconds ||
			cast.contactDurationSeconds <= 0.0f || cast.releaseSeconds < cast.contactDurationSeconds * 0.5f ||
			cast.releaseSeconds + cast.contactDurationSeconds >= cast.durationSeconds || cast.serial == 0u) return false;
		const auto supportSet = request.animationSet == CubeRigV2AnimationSet::ReedPriest ||
			request.animationSet == CubeRigV2AnimationSet::Priest ? request.animationSet : CubeRigV2AnimationSet::Mage;
		supportBinding = FindCubeRigNamedClipBinding(supportSet,
			cast.kind == CombatSupportCastKind::Revive ? "SupportRevive" : "SupportHeal");
		if (!supportBinding || supportBinding->contactBegin < 0.0f) return false;
		overridePath = supportBinding->clipPath.c_str();
		animationKey.lane = AnimationLane::Support;
		animationKey.clipSlot = static_cast<uint16_t>(cast.kind);
		animationKey.serial = cast.serial;
		transitionSeconds = supportBinding->blendSeconds;
		authoritySeconds = cast.elapsedSeconds;
		exactPoseFromSeconds = cast.releaseSeconds - cast.contactDurationSeconds * 0.5f;
	}
	else if (request.contextAction != CubeRigV2ContextAction::None) {
		animationKey.lane = AnimationLane::Context;
		animationKey.clipSlot = static_cast<uint16_t>(request.contextAction);
		overrideProgress = CubeRigClamp01(request.contextActionProgress);
		switch (request.contextAction) {
		case CubeRigV2ContextAction::Greeting:
			overridePath = "Res/Gameplay/CubeRig/Clips/ambient/standing_greeting.cuberigclip";
			break;
		case CubeRigV2ContextAction::Dismissing:
			overridePath = kLibraryDismiss;
			break;
		case CubeRigV2ContextAction::Salute:
			overridePath = "Res/Gameplay/CubeRig/Clips/ambient/salute.cuberigclip";
			break;
		case CubeRigV2ContextAction::CarryStop:
			overridePath = "Res/Gameplay/CubeRig/Clips/ambient/carry_case_stop.cuberigclip";
			break;
		case CubeRigV2ContextAction::Victory:
			overridePath = "Res/Gameplay/CubeRig/Clips/ambient/victory.cuberigclip";
			break;
		case CubeRigV2ContextAction::RunSettle: {
			using namespace isekai::character;
			const auto family=RunSettleFor(request.animationSet,
				request.ambientLocomotion==CubeRigV2AmbientLocomotion::Standard);
			const auto take=RunSettleClip(family);
			const auto* clip=take.path ? GetCubeRigClipV2(take.path) : nullptr;
			if (clip && !clip->looping && std::fabs(clip->duration-take.duration)<.001f) {
				if (RunSettleKeepsWeaponStance(family)) {
					// The leg envelope eases itself; do not take a full-body
					// transition snapshot or change the digit source.
					animationKey.lane=AnimationLane::Locomotion;
					animationKey.clipSlot=0;
					if (!equipmentBind) { armedSettleTake=take; armedSettleClip=clip; }
				} else {
					overridePath=take.path;
					overrideProgress=RunSettleSourceTime(take,overrideProgress)/clip->duration;
					transitionSeconds=.07f;
				}
			}
			break;
		}
		case CubeRigV2ContextAction::AirFall:
		case CubeRigV2ContextAction::AirLand:
		case CubeRigV2ContextAction::AirRunLand: {
			using namespace isekai::character;
			const auto family=AirContactFor(request.animationSet,
				request.ambientLocomotion==CubeRigV2AmbientLocomotion::Standard);
			const auto phase=request.contextAction==CubeRigV2ContextAction::AirFall ? AirContactPhase::Fall :
				request.contextAction==CubeRigV2ContextAction::AirRunLand ? AirContactPhase::RunLand : AirContactPhase::Land;
			const auto take=AirContactClip(family,phase);
			const auto* clip=take.path ? GetCubeRigClipV2(take.path) : nullptr;
			if (clip && clip->looping==take.looping && std::fabs(clip->duration-take.duration)<.001f) {
				if (phase==AirContactPhase::RunLand || AirContactKeepsWeaponStance(family)) {
					if (!equipmentBind) { lowerAirClip=clip; lowerAirTake=take; lowerAirPhase=phase; transitionSeconds=.07f; }
				} else {
					overridePath=take.path;
					overrideProgress=take.Seconds(overrideProgress)/clip->duration;
					transitionSeconds=.07f;
				}
			}
			break;
		}
		case CubeRigV2ContextAction::SiegeWeaponReady:
			if (!equipmentBind) {
				readyTake=isekai::character::WeaponReadyClip(request.animationSet);
				transitionSeconds=.04f;
			}
			break;
		case CubeRigV2ContextAction::ShieldImpact:
			if (!equipmentBind) {
				readyTake=isekai::character::ShieldImpactClip(request.animationSet);
				transitionSeconds=.04f;
			}
			break;
		case CubeRigV2ContextAction::CinderOperate:
			cinderOperate=!equipmentBind;
			transitionSeconds=.04f;
			break;
		default:
			break;
		}
	}
	// Loaded clips have already validated every track and duration. Keep the
	// original asset-availability checks above, but do not sample/blend three
	// locomotion poses that a complete override will immediately discard.
	// The old work is retained only for opt-in, same-input equivalence diagnosis.
	if (!overridePath || sampleDiscardedLocomotion || request.mobileBowPose) {
		const float gaitNormalized = std::fmod((std::max)(0.0f, request.gaitPhase), 6.28318530f) / 6.28318530f;
		CubeRigV1Pose idlePose = {};
		if (!SampleBattlefieldDisplayClip(*idleClip, request.elapsedSeconds,idlePose,cycles)) return false;
		outPose.handSource=&idleClip->path; outPose.handDuration=idleClip->duration;
		outPose.handTime=CubeRigClipSampling::Seconds(request.elapsedSeconds,idleClip->duration,idleClip->looping,
			CubeRigClipSampling::Playback::AuthoredCycle);
		CubeRigV1Pose locomotionPose{};
		if ((overridePath && !request.mobileBowPose) || !isekai::character::HasDirectionalTravel(request.travel) ||
			!SampleBattlefieldDirectionalStride(request, gaitNormalized, locomotionPose, outPose.strideSource,cycles)) {
			if (!SampleBattlefieldStride(*walkClip,*runClip,gaitNormalized,request.runWeight,locomotionPose,cycles)) return false;
			outPose.strideSource = &(request.runWeight >= .5f ? runClip : walkClip)->path;
		}
		CubeRigV1Pose layeredLocomotionPose = {};
		const bool authoredWeaponLocomotion =
			request.animationSet == CubeRigV2AnimationSet::SwordShield ||
			request.animationSet == CubeRigV2AnimationSet::GreatSword ||
			request.animationSet == CubeRigV2AnimationSet::Archer ||
			request.animationSet == CubeRigV2AnimationSet::HandAxe ||
			request.animationSet == CubeRigV2AnimationSet::Husk ||
			request.animationSet == CubeRigV2AnimationSet::Mage ||
			request.animationSet == CubeRigV2AnimationSet::Priest ||
			request.animationSet == CubeRigV2AnimationSet::FrostInvoker ||
			request.animationSet == CubeRigV2AnimationSet::ReedPriest;
		const float movingStanceWeight = persistentTwoHandCarry
			? 0.0f
			: request.animationSet == CubeRigV2AnimationSet::Ambient
			? 0.04f
			: authoredWeaponLocomotion
			? CubeRigLerp(0.30f, 0.16f, request.runWeight)
			: CubeRigLerp(0.92f, 0.68f, request.runWeight);
		BlendCubeRigV1LocomotionStanceOverlay(
			locomotionPose,
			idlePose,
			movingStanceWeight,
			layeredLocomotionPose);
		StabilizeCubeRigV1LocomotionRoot(idlePose, 0.82f, layeredLocomotionPose);
		const float locomotionWeight = persistentTwoHandCarry ? 1.0f : request.movingWeight;
		BlendCubeRigV1LocalPoses(idlePose, layeredLocomotionPose, locomotionWeight, sampledPose);
		StraightenCubeRigV1LocomotionFacing(locomotionWeight, sampledPose);
		if (request.freeSwordArm && !overridePath && !equipmentBind &&
			request.animationSet==CubeRigV2AnimationSet::SwordShield && request.action==EcsCombatActionId::None &&
			(request.contextAction==CubeRigV2ContextAction::None || armedSettleClip) &&
			request.braceWeight<=.001f && request.hitWeight<=.01f &&
			!request.dead && !request.reviving && !IsCombatSupportCastActive(request.supportCast)) {
			using namespace isekai::character;
			// A neutral arm swing is compatible with forward travel only.
			// Side/back steps keep the same relaxed stance instead of pumping forward.
			const auto advance=CubeRigClamp01(request.movingWeight*request.travel[static_cast<size_t>(TravelDirection::Forward)]);
			const auto run=CubeRigClamp01(request.runWeight);
			if (const auto* idle=GetCubeRigClipV2(kFreeSwordIdle)) {
				if (ApplyFreeSwordArm(sampledPose,*idle,
					advance>0.f && run<1.f ? GetCubeRigClipV2(kFreeSwordWalk) : nullptr,
					advance>0.f && run>0.f ? GetCubeRigClipV2(kFreeSwordRun) : nullptr,
					request.elapsedSeconds,gaitNormalized,advance,run)) animationKey.clipSlot=1u;
			}
		}
		if (!overridePath && !equipmentBind && request.animationSet == CubeRigV2AnimationSet::Ambient &&
			request.ambientLocomotion == CubeRigV2AmbientLocomotion::Standard &&
			request.action == EcsCombatActionId::None && request.contextAction == CubeRigV2ContextAction::None &&
			request.braceWeight <= .001f && request.hitWeight <= .001f && !request.dead && !request.reviving) {
			AdaptNeutralLargeHeadPosture(sampledPose,request.runWeight);
		}
		if (!request.dead && request.action == EcsCombatActionId::None && request.braceWeight > 0.001f) {
			if (const CubeRigClipV2Asset* blockClip = GetCubeRigClipV2(
				"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip")) {
				CubeRigV1Pose blockPose = {};
				if (SampleBattlefieldDisplayClip(*blockClip,request.elapsedSeconds,blockPose,cycles)) {
					CubeRigV1Pose bracedPose = {};
					BlendCubeRigV1UpperBodyOverlay(sampledPose, blockPose, request.braceWeight, bracedPose);
					sampledPose = bracedPose;
					if (request.braceWeight>=.5f) {
						outPose.handSource=&blockClip->path; outPose.handDuration=blockClip->duration;
						outPose.handTime=CubeRigClipSampling::Seconds(request.elapsedSeconds,blockClip->duration,blockClip->looping,
							CubeRigClipSampling::Playback::AuthoredCycle);
					}
				}
			}
		}
	}
	if (overridePath) {
		const CubeRigClipV2Asset* overrideClip = GetCubeRigClipV2(overridePath);
		CubeRigV1Pose overridePose = {};
		const float sampleTime = overrideClip && supportBinding
			? MapCombatActionTimeToClipTime(overrideClip->duration, supportBinding->contactBegin,
				supportBinding->contactEnd, request.supportCast.elapsedSeconds,
				request.supportCast.durationSeconds, exactPoseFromSeconds, request.supportCast.contactDurationSeconds)
			: overrideClip && combatBinding
			? CubeRigCombatClipTime(*combatBinding, *overrideClip, request.action, overrideProgress,
				request.actionTime, request.actionDuration, request.actionStartup, request.actionActive)
			: overrideClip ? overrideProgress * overrideClip->duration : 0.0f;
		if (!overrideClip || !SampleBattlefieldDisplayClip(
			*overrideClip,
			sampleTime,
			overridePose,cycles,CubeRigClipSampling::Playback::Once)) {
			// Returning false lets the battlefield renderer use its explicit
			// procedural action/death pose instead of silently showing idle.
			return false;
		}
		if (request.mobileBowPose) {
			CubeRigV1Pose mobilePose{};
			BlendCubeRigV1UpperBodyOverlay(sampledPose, overridePose, 1.f, mobilePose);
			sampledPose = mobilePose;
		} else sampledPose = overridePose;
		outPose.handSource=&overrideClip->path; outPose.handDuration=overrideClip->duration; outPose.handTime=sampleTime;
		if (request.showBowDraw && combatBinding) {
			using namespace isekai::character;
			if (const auto draw = SampleBowDrawStartup(request.animationSet, request.action,
				request.actionTime, request.actionStartup)) {
				if (const auto* clip = GetCubeRigClipV2(kBowDrawClip); clip && MatchesBowDrawClip(*clip)) {
					CubeRigV1Pose arms{};
					if (SampleCubeRigClipV2Pose(*clip, draw->seconds, true, arms, CubeRigClipSampling::Playback::Once))
						BlendBowDrawArms(draw->weight, sampledPose, arms);
				}
			}
		}
	}
	// This is not a full override; keep the original locomotion and digit
	// source. A missing or replaced authoring take must not erase that pose.
	if (readyTake.path && isekai::character::WeaponReadyBlend(overrideProgress)>0.f) {
		if (const auto* clip=GetCubeRigClipV2(readyTake.path); clip && !clip->looping &&
			std::fabs(clip->duration-readyTake.duration)<.001f) {
			CubeRigV1Pose arm{};
			if (SampleCubeRigClipV2Pose(*clip,readyTake.Time(overrideProgress),true,arm,CubeRigClipSampling::Playback::Once))
				isekai::character::BlendWeaponReadyArm(request.animationSet,overrideProgress,sampledPose,arm);
		}
	}
	if (cinderOperate && isekai::character::CinderOperateWeight(overrideProgress)>0.f) {
		using namespace isekai::character;
		if (const auto* clip=GetCubeRigClipV2(kCinderOperatePath); clip && MatchesCinderOperateTake(*clip)) {
			CubeRigV1Pose cast{};
			if (SampleBattlefieldDisplayClip(*clip,CinderOperateTime(overrideProgress),cast,cycles,
				CubeRigClipSampling::Playback::Once))
				BlendCinderOperateArm(overrideProgress,sampledPose,cast);
		}
	}
	if (lowerAirClip) {
		CubeRigV1Pose contacts{};
		const auto seconds=lowerAirPhase==isekai::character::AirContactPhase::RunLand
			? isekai::character::BowRunLandSeconds(*lowerAirClip,overrideProgress)
			: std::optional<float>{lowerAirTake.Seconds(overrideProgress)};
		if (seconds && SampleBattlefieldDisplayClip(*lowerAirClip,*seconds,contacts,cycles,
			CubeRigClipSampling::Playback::Once)) {
			if (lowerAirPhase==isekai::character::AirContactPhase::RunLand)
				isekai::character::ApplyBowRunningLanding(overrideProgress,sampledPose,contacts);
			else isekai::character::ApplyAirContactLowerBody(lowerAirPhase,overrideProgress,sampledPose,contacts);
		}
	}
	if (armedSettleClip) {
		using namespace isekai::character;
		CubeRigV1Pose feet{};
		if (SampleCubeRigClipV2Pose(*armedSettleClip,RunSettleSourceTime(armedSettleTake,overrideProgress),true,feet,
			CubeRigClipSampling::Playback::Once))
			ApplyArmedRunSettleLegs(overrideProgress,sampledPose,feet);
	}
	if (request.groundedTurn.Active() && request.groundedTurn.family==isekai::character::AirContactFor(request.animationSet,false) &&
		request.contextAction==CubeRigV2ContextAction::None &&
		request.action==EcsCombatActionId::None && !request.dead && !request.reviving &&
		!IsCombatSupportCastActive(request.supportCast) && request.hitWeight<=.01f &&
		request.braceWeight<=.001f && request.movingWeight<.04f) {
		using namespace isekai::character;
		const auto take=GroundTurnClip(AirContactFor(request.animationSet,false),request.groundedTurn.side);
		const float duration=static_cast<float>(take.endFrame)/30.f;
		if (take.path) if (const auto* clip=GetCubeRigClipV2(take.path); clip && !clip->looping &&
			std::fabs(clip->duration-duration)<.001f) {
			constexpr auto once=CubeRigClipSampling::Playback::Once;
			CubeRigV1Pose authored{},start{},end{};
			if (SampleCubeRigClipV2Pose(*clip,take.Seconds(request.groundedTurn.sweep),true,authored,once) &&
				SampleCubeRigClipV2Pose(*clip,0.f,true,start,once) &&
				SampleCubeRigClipV2Pose(*clip,take.ReferenceEndSeconds(),true,end,once))
				ApplyGroundTurnPose(request.groundedTurn,sampledPose,authored,start,end);
		}
	}
	if (persistentTwoHandCarry) {
		ApplyCubeRigV1TwoHandCarryPose(sampledPose);
	}
	if (!overridePath && !equipmentBind && request.contextAction==CubeRigV2ContextAction::None &&
		!persistentTwoHandCarry && request.movingWeight<.04f && request.braceWeight<=.001f &&
		!request.groundedTurn.Active() && isekai::character::SiegeVictoryWeight(request.siegeVictoryProgress)>0.f) {
		using namespace isekai::character;
		if (const auto* clip=GetCubeRigClipV2(kSiegeVictoryClip); clip && !clip->looping &&
			std::fabs(clip->duration-kSiegeVictoryClipDuration)<.001f) {
			constexpr auto once=CubeRigClipSampling::Playback::Once;
			CubeRigV1Pose reference{}, gesture{};
			if (SampleCubeRigClipV2Pose(*clip,kSiegeVictoryClipFirst,true,reference,once) &&
				SampleCubeRigClipV2Pose(*clip,SiegeVictorySampleSeconds(request.siegeVictoryProgress),true,gesture,once))
				AddSiegeVictoryGesture(request.siegeVictoryProgress,request.freeSwordArm,sampledPose,reference,gesture);
		}
	}
	if (request.arrowResupplyProgress>0.f && !overridePath && !equipmentBind && !persistentTwoHandCarry &&
		!request.dead && !request.reviving && request.hitWeight<=.01f && request.braceWeight<=.001f &&
		request.action==EcsCombatActionId::None && !IsCombatSupportCastActive(request.supportCast) &&
		(request.animationSet==CubeRigV2AnimationSet::Archer || request.animationSet==CubeRigV2AnimationSet::Ambient) &&
		(request.contextAction==CubeRigV2ContextAction::None || armedSettleClip)) {
		using namespace isekai::character;
		if (const auto sample=SampleArrowResupply(request.arrowResupplyProgress))
			if (const auto* clip=GetCubeRigClipV2(kBowDrawClip); clip && MatchesBowDrawClip(*clip)) {
				CubeRigV1Pose arm{};
				if (SampleCubeRigClipV2Pose(*clip,sample->seconds,true,arm,CubeRigClipSampling::Playback::Once))
					BlendArrowResupplyArm(sample->weight,sampledPose,arm);
			}
	}
	if (adventurer) {
		const auto plan = adventurer->transition.Sample({ identity, animationKey,
			presentationSeconds, transitionSeconds, authoritySeconds, exactPoseFromSeconds });
		adventurer->poseBlendWeight = plan.targetWeight;
		adventurer->captureDigits=plan.capturePreviousOutput;
		if (plan.capturePreviousOutput) adventurer->entryPose = adventurer->previousOutput;
		if (plan.targetWeight < 1.0f) {
			CubeRigV1Pose blendedPose = {};
			BlendCubeRigV1LocalPoses(adventurer->entryPose, sampledPose, plan.targetWeight, blendedPose);
			sampledPose = blendedPose;
		}
	}
	// Only the siege display batch supplies a cycle cache. Weapon authority,
	// adventurer presentation and previews keep the original evaluator.
	const auto modelStart = timing ? Clock::now() : Clock::time_point{};
	const bool modelPoseReady=cycles ? EvaluateCubeRigV1DisplayModelPose(sampledPose)
		: EvaluateCubeRigV1ModelPose(sampledPose);
	if (!modelPoseReady || !ValidateCubeRigV1RuntimeModelPose(sampledPose)) {
		return false;
	}
	if (adventurer) adventurer->previousOutput = sampledPose;

	const bool published = CubeMesh::PublishSkin(sampledPose, outPose);
	if (timing) {
		gBattlefieldDisplayTiming.clipAndMix += modelStart - mixStart;
		gBattlefieldDisplayTiming.modelAndPublish += Clock::now() - modelStart;
	}
	return published;
}

bool SampleCubeRigV2AdventurerPose(
	const CubeRigV2BattlefieldPoseRequest& request,
	const isekai::character::AnimationPresentationIdentity& identity,
	double presentationSeconds,
	CubeRigV2AdventurerAnimationState& state,
	CubeRigV2BattlefieldPose& output) {
	return SampleCubeRigV2BattlefieldPoseInternal(request, output, false, &state, identity, presentationSeconds);
}

bool SampleIsekaiAmbientLocomotionClip(bool run, double seconds, CubeRigV2BattlefieldPose& output,
	CubeRigNearDigits& digits, float& sampleTime, float& duration, const char*& clipName,
	const char*& clipPath, const char*& sourceFbx) {
	const auto paths = AmbientStride(CubeRigV2AmbientLocomotion::Standard);
	clipPath = run ? paths.run : paths.walk;
	sourceFbx = run ? "Res/Model/AnimationAssetLibrary/Action Adventure Pack/running.fbx"
		: "Res/template/Ambient Life/male_walking.fbx";
	const auto* clip = GetCubeRigClipV2(clipPath);
	if (!clip || !std::isfinite(seconds) || seconds < 0. || clip->duration <= 0.f) return false;
	duration = clip->duration;
	clipName = clip->name.c_str();
	// The duration text is a decimal approximation of a 30 Hz source take.
	const auto cycleSteps = std::llround(static_cast<double>(duration) * 60.0);
	if (cycleSteps <= 0) return false;
	const auto testTick = std::llround(seconds * 60.0);
	sampleTime = static_cast<float>(static_cast<double>(testTick % cycleSteps) / 60.0);
	CubeRigV1Pose pose{};
	if (!SampleCubeRigClipV2Pose(*clip, sampleTime, true, pose, CubeRigClipSampling::Playback::Once) ||
		!EvaluateCubeRigV1ModelPose(pose) || !CubeMesh::PublishSkin(pose, output)) return false;
	output.handSource = &clip->path;
	output.handDuration = clip->duration;
	output.handTime = sampleTime;
	digits = ResolveCubeRigNearDigits(output);
	return true;
}

bool SampleCubeRigLibraryPreview(int selection, float seconds, CubeRigV2BattlefieldPose& output,
	CubeRigNearDigits& digits) {
	using namespace CubeRigLibrary;
	const auto& catalog=Catalog();
	if(selection<0 || static_cast<size_t>(selection)>=catalog.size() || !std::isfinite(seconds)) return false;
	// Scrubbing all 672 assets never retains 672 copies in the gameplay cache.
	static int active=-1;
	static ClipPair pair;
	if (selection!=active) {
		if (!pair.Load(catalog[selection])) return false;
		active=selection;
	}
	CubeRigV1Pose pose{};
	if (!SampleCubeRigClipV2Pose(pair.body,seconds,true,pose,CubeRigClipSampling::Playback::Once)||
		!EvaluateCubeRigV1ModelPose(pose)||!CubeMesh::PublishSkin(pose,output)) return false;
	digits={&pair.detail,seconds};
	return true;
}

CubeRigNearDigits ResolveCubeRigNearDigits(const CubeRigV2BattlefieldPose& sampled) {
	if(!sampled.handSource) return {};
	const auto& path=*sampled.handSource;
	// Old body/hit tracks stay authoritative. A detail-only alias requires
	// a proven identical source take, not a similar filename or profession.
	struct Cached {CubeRigLibrary::DetailClip clip; bool valid=false;};
	static std::unordered_map<std::string_view,Cached> cache;
	auto it=cache.find(path);
	if(it==cache.end()) {
		auto& c=cache[path];
		const auto target=CubeRigLibrary::DetailTarget(path);
		if (!target.empty()) {
			c.valid=CubeRigLibrary::ReadMatchingDetail(target,sampled.handDuration,c.clip);
			if(!c.valid) std::printf("[CubeRigLibrary] Missing or invalid paired skin: %s\n",target.c_str());
		}
		it=cache.find(path);
	}
	if (!it->second.valid) return {};
	return {&it->second.clip,sampled.handTime};
}

bool SampleCubeRigEquipmentBind(const CubeRigV2BattlefieldPoseRequest& request,CubeRigV2BattlefieldPose& out) {
	return SampleCubeRigV2BattlefieldPoseInternal(request,out,false,nullptr,{},0.,true);
}

void BeginCubeRigV2BattlefieldPresentationBatch(bool reuseCycles,bool trace,uint64_t worldEpoch,uint64_t roundId) {
	gBattlefieldDisplayTiming = {trace};
	if (!reuseCycles) {
		gBattlefieldDisplayCycleCache.reset();
		return;
	}
	if (!gBattlefieldDisplayCycleCache) {
		gBattlefieldDisplayCycleCache.reset(new (std::nothrow) CubeRigBattlefieldCycleCache);
	}
	if (gBattlefieldDisplayCycleCache) {
		static const bool reuseStride = GetEnvironmentFlag(L"DX12_ISEKAI_CUBERIG_BLEND_REUSE", false);
		gBattlefieldDisplayCycleCache->Begin(trace,{worldEpoch,roundId,GetEcsAnimationClipBindingsRevision()},
			reuseStride,AuditBattlefieldPoseEquivalence());
	}
}

void ReadCubeRigV2BattlefieldPresentationBatch(unsigned& cycleHits,unsigned& cycleMisses,unsigned& retainedCycleHits,
	unsigned& onceHits,unsigned& onceMisses,unsigned& retainedOnceHits) {
	const auto counts=gBattlefieldDisplayCycleCache ? gBattlefieldDisplayCycleCache->Tally() : CubeRigBattlefieldCycleCache::Counts{};
	cycleHits=counts.hits;
	cycleMisses=counts.misses;
	retainedCycleHits=counts.retainedHits;
	onceHits=counts.onceHits;
	onceMisses=counts.onceMisses;
	retainedOnceHits=counts.onceRetainedHits;
}

void ReadCubeRigV2BattlefieldBlendReuseCounts(unsigned& strideHits,unsigned& strideMisses,
	unsigned& strideAuditChecks,unsigned& strideAuditMismatches) {
	const auto counts = gBattlefieldDisplayCycleCache ? gBattlefieldDisplayCycleCache->Tally() : CubeRigBattlefieldCycleCache::Counts{};
	strideHits = counts.strideHits;
	strideMisses = counts.strideMisses;
	strideAuditChecks = counts.strideAuditChecks;
	strideAuditMismatches = counts.strideAuditMismatches;
}

void ReadCubeRigV2BattlefieldDisplayTiming(double& clipAndMixMs,double& modelAndPublishMs) {
	using Milliseconds = std::chrono::duration<double,std::milli>;
	clipAndMixMs = Milliseconds(gBattlefieldDisplayTiming.clipAndMix).count();
	modelAndPublishMs = Milliseconds(gBattlefieldDisplayTiming.modelAndPublish).count();
}

static bool SampleCubeRigV2BattlefieldPoseWithMode(
	const CubeRigV2BattlefieldPoseRequest& request,
	CubeRigV2BattlefieldPose& outPose,bool renderBatch) {
	const bool sampled = SampleCubeRigV2BattlefieldPoseInternal(request, outPose, false,nullptr,{},0.0,false,
		renderBatch ? gBattlefieldDisplayCycleCache.get() : nullptr);
	if (AuditBattlefieldPoseEquivalence()) {
		CubeRigV2BattlefieldPose legacyPose = {};
		const bool legacySampled = SampleCubeRigV2BattlefieldPoseInternal(request, legacyPose, true);
		CubeRigV2BattlefieldPoseRequest normalizedRequest = request;
		NormalizeCubeRigFullOverrideCacheRequest(normalizedRequest, IsCombatSupportCastActive(request.supportCast));
		CubeRigV2BattlefieldPose normalizedPose = {};
		const bool normalizedSampled = SampleCubeRigV2BattlefieldPoseInternal(normalizedRequest, normalizedPose, false);
		bool equivalent = sampled == legacySampled && sampled == normalizedSampled;
		float maxError = 0.0f;
		if (sampled && legacySampled && normalizedSampled) {
			for (size_t node = 0; node < static_cast<size_t>(CubeRigV2BattlefieldNode::Count); ++node) {
				equivalent = equivalent && outPose.nodes[node].valid == legacyPose.nodes[node].valid &&
					outPose.nodes[node].valid == normalizedPose.nodes[node].valid;
				for (size_t row = 0; row < 4u; ++row) {
					for (size_t column = 0; column < 4u; ++column) {
						const float value = outPose.nodes[node].modelMatrix.m[row][column];
						const float legacyValue = legacyPose.nodes[node].modelMatrix.m[row][column];
						const float normalizedValue = normalizedPose.nodes[node].modelMatrix.m[row][column];
						if (!std::isfinite(value) || !std::isfinite(legacyValue) || !std::isfinite(normalizedValue)) {
							equivalent = false;
						}
						else {
							maxError = (std::max)(maxError, (std::max)(std::abs(value - legacyValue), std::abs(value - normalizedValue)));
						}
					}
				}
			}
		}
		equivalent = equivalent && maxError <= 0.000001f;
		static uint64_t samples = 0u;
		static uint64_t failures = 0u;
		static uint64_t fullOverrideSamples = 0u;
		static float peakError = 0.0f;
		++samples;
		if (CubeRigPoseRequestFullyOverridesLocomotion(request)) ++fullOverrideSamples;
		if (!equivalent) ++failures;
		peakError = (std::max)(peakError, maxError);
		if (samples == 1u || samples % 1024u == 0u || (!equivalent && failures <= 32u)) {
			std::printf("[CubeRigV2Equivalence] samples=%llu failures=%llu maxError=%.9g fullOverrides=%llu set=%u action=%u sampled=%u legacy=%u normalized=%u\n",
				static_cast<unsigned long long>(samples), static_cast<unsigned long long>(failures), peakError,
				static_cast<unsigned long long>(fullOverrideSamples),
				static_cast<unsigned int>(request.animationSet), static_cast<unsigned int>(request.action),
				sampled ? 1u : 0u, legacySampled ? 1u : 0u, normalizedSampled ? 1u : 0u);
			std::fflush(stdout);
		}
	}
	return sampled;
}

bool SampleCubeRigV2BattlefieldPose(const CubeRigV2BattlefieldPoseRequest& request,CubeRigV2BattlefieldPose& out) {
	return SampleCubeRigV2BattlefieldPoseWithMode(request,out,false);
}

bool SampleCubeRigV2BattlefieldDisplayPose(const CubeRigV2BattlefieldPoseRequest& request,CubeRigV2BattlefieldPose& out) {
	return SampleCubeRigV2BattlefieldPoseWithMode(request,out,true);
}

bool ApplyCubeRigV1DebugPoseToPlayer(EcsWorld& world, EcsEntity player) {
	if (!UseCubeRigV1InternalPoseForPlayer() || !player.IsValid() || !world.IsAlive(player)) {
		return false;
	}
	if (!ValidateCubeRigV1Spec()) {
		return false;
	}
	gCubeRigV1RuntimeAnimationState.initialized = false;
	const CubeRigV1PoseMode poseMode = ResolveCubeRigV1PoseMode();
	CubeRigV1Pose pose = {};
	if (!BuildAndValidateCubeRigV1Pose(pose, poseMode)) {
		return false;
	}
	DumpCubeRigV1SpecOnce();
	DumpCubeRigV1ModelPoseOnce(pose, poseMode);
	return ApplyCubeRigV1PoseToEntityRecursive(world, player, "Player.Sandbox.CubeRig", pose);
}

bool ApplyCubeRigV1RuntimePoseToPlayer(EcsWorld& world, EcsEntity player, const CubeRigV1RuntimePoseInput& input) {
	if (!UseCubeRigV1InternalPoseForPlayer() || !player.IsValid() || !world.IsAlive(player)) {
		return false;
	}
	if (!ValidateCubeRigV1Spec()) {
		return false;
	}
	CubeRigV1RuntimeAnimationState& state = gCubeRigV1RuntimeAnimationState;
	const bool samePlayer = state.player.id == player.id && state.player.generation == player.generation;
	if (!samePlayer) {
		state = {};
		state.player = player;
	}
	const float deltaTime = std::isfinite(input.deltaTime)
		? (std::max)(0.0f, (std::min)(input.deltaTime, 0.10f))
		: 0.0f;
	const float desiredSpeed = input.alive ? CubeRigHorizontalSpeed(input.velocity) : 0.0f;
	if (!state.initialized) {
		state.filteredSpeed = desiredSpeed;
		state.gaitPhase = 0.0f;
	}
	else {
		const float speedResponse = desiredSpeed > state.filteredSpeed ? 12.0f : 8.0f;
		state.filteredSpeed = CubeRigLerp(
			state.filteredSpeed,
			desiredSpeed,
			CubeRigExponentialBlend(speedResponse, deltaTime));
	}
	const float runWeight = CubeRigClamp01((state.filteredSpeed - 1.65f) / 3.15f);
	const CubeRigClipV2Asset* walkClip = GetCubeRigClipV2(input.strategicTravel
		? kCubeRigV1StrategicWalkClipPath
		: kCubeRigV1PlayerWalkClipPath);
	const CubeRigClipV2Asset* runClip = GetCubeRigClipV2(input.strategicTravel
		? kCubeRigV1StrategicWalkClipPath
		: kCubeRigV1PlayerRunClipPath);
	const float walkDuration = walkClip ? walkClip->duration : 1.20f;
	const float runDuration = runClip ? runClip->duration : 0.8666666f;
	const float walkDistance = walkClip ? walkClip->rootMotionDistance : 1.3219124f;
	const float runDistance = runClip ? runClip->rootMotionDistance : 2.9986506f;
	const float gaitCycleDuration = CubeRigLerp(walkDuration, runDuration, runWeight);
	const float sourceCycleDistance = CubeRigLerp(walkDistance, runDistance, runWeight);
	const float sourceRootSpeed = gaitCycleDuration > 0.001f
		? sourceCycleDistance / gaitCycleDuration
		: 0.0f;
	// Preserve the authored clip cadence. A narrow play-rate correction keeps
	// planted feet near the gameplay velocity without turning a walk into a
	// fast-forwarded run when movement tuning changes.
	const float speedMatchRate = sourceRootSpeed > 0.001f
		? (std::max)(0.82f, (std::min)(1.18f, state.filteredSpeed / sourceRootSpeed))
		: 1.0f;
	const float gaitAngularSpeed = gaitCycleDuration > 0.001f
		? 6.28318530f / gaitCycleDuration * speedMatchRate
		: 0.0f;
	const float phaseAdvance = gaitAngularSpeed > 0.0f
		? gaitAngularSpeed * deltaTime * (input.grounded ? 1.0f : 0.25f)
		: 0.0f;
	state.gaitPhase = std::fmod(state.gaitPhase + phaseAdvance, 6.28318530f);
	if (state.gaitPhase < 0.0f) {
		state.gaitPhase += 6.28318530f;
	}

	const bool hitReacting = input.alive && input.hitStunRemaining > 0.001f;
	const bool newHitReaction = hitReacting && (
		state.previousHitStunRemaining <= 0.001f ||
		input.hitStunRemaining > state.previousHitStunRemaining + 0.02f);
	if (newHitReaction) {
		state.hitReactionElapsed = 0.0f;
		state.hitReactionRemaining = 0.52f;
	}
	else if (state.hitReactionRemaining > 0.0f) {
		state.hitReactionElapsed += deltaTime;
		state.hitReactionRemaining = (std::max)(0.0f, state.hitReactionRemaining - deltaTime);
	}
	state.previousHitStunRemaining = input.hitStunRemaining;
	const float hitReactionProgress = CubeRigClamp01(state.hitReactionElapsed / 0.52f);
	CubeRigV1RuntimePoseInput runtimeInput = input;
	if (state.hitReactionRemaining > 0.0f &&
		(input.combatAction == EcsCombatActionId::None || input.combatAction == EcsCombatActionId::HitReact)) {
		runtimeInput.hitStunRemaining = (std::max)(runtimeInput.hitStunRemaining, state.hitReactionRemaining);
	}
	const EcsCombatActionId resolvedAction = ResolveCubeRigV1RuntimeOverrideAction(runtimeInput);

	CubeRigV1Pose targetPose = {};
	if (!BuildCubeRigV1RuntimePose(targetPose, runtimeInput, state.filteredSpeed, state.gaitPhase, hitReactionProgress)) {
		return false;
	}
	if (!state.initialized) {
		state.outputPose = targetPose;
		state.previousOutputPose = targetPose;
		state.actionEntryPose = targetPose;
		state.previousAction = resolvedAction;
		state.initialized = true;
	}
	else {
		const bool actionRestarted = state.previousAction != resolvedAction ||
			(runtimeInput.combatActionTime + 0.0001f < state.previousActionTime);
		const CubeRigCombatClipBinding* attackBinding = FindCubeRigCombatClipBinding(
			CubeRigV2AnimationSet::SwordShield, resolvedAction);
		const bool authoredAttack = attackBinding && attackBinding->contactBegin >= 0.0f &&
			runtimeInput.combatActionActive > 0.0f;
		if (actionRestarted) {
			state.actionEntryPose = state.outputPose;
			state.inertialDuration = resolvedAction == EcsCombatActionId::HitReact
				? 0.10f
				: (resolvedAction == EcsCombatActionId::Dead
					? 0.28f
					: (CubeRigIsPlayerAttackAction(resolvedAction) ? 0.16f : 0.22f));
			state.inertialTimeRemaining = state.inertialDuration;
		}
		if (authoredAttack) {
			// Blend once from the captured entry pose; never chase the moving pose
			// with a low-pass filter during contact. The socket and blade must sample
			// the same authoritative action time as damage and trails.
			const float entryDuration = (std::min)(attackBinding->blendSeconds, runtimeInput.combatActionStartup);
			const float entryWeight = entryDuration > 0.0f
				? CubeRigSmoothStep(runtimeInput.combatActionTime / entryDuration) : 1.0f;
			state.previousOutputPose = state.outputPose;
			BlendCubeRigV1LocalPoses(state.actionEntryPose, targetPose, entryWeight, state.outputPose);
			state.inertialTimeRemaining = 0.0f;
		}
		else {
			BlendCubeRigV1RuntimePose(state, targetPose, runtimeInput, deltaTime);
		}
		state.previousAction = resolvedAction;
		if (!EvaluateCubeRigV1ModelPose(state.outputPose) || !ValidateCubeRigV1RuntimeModelPose(state.outputPose)) {
			state.outputPose = targetPose;
			state.previousOutputPose = targetPose;
			state.inertialTimeRemaining = 0.0f;
		}
	}
	state.previousActionTime = runtimeInput.combatActionTime;
	return ApplyCubeRigV1PoseToEntityRecursive(world, player, "Player.Sandbox.CubeRig", state.outputPose);
}

static bool SpawnGameplaySceneContentsInternal(EcsWorld& world, const GameplayTestLevelDesc& desc,
	GameplayTestLevelSpawnResult& result, EcsEntity& firstDoor, EcsEntity& firstPortal,
	std::vector<EcsEntity>* ownedRoots);

GameplayTestLevelSpawnResult SpawnGameplayTestLevel(EcsWorld& world, const GameplayTestLevelAssets& assets, const GameplayTestLevelDesc& desc) {
	GameplayTestLevelSpawnResult result = {};
	const bool spawnRuinTrial = ShouldSpawnRuinTrialRoute();

	const EcsSpawnResult playerSpawn = world.SpawnPrefab(desc.voxelSandboxPlayer
		? BuildVoxelSandboxPlayerPrefab(desc.playerStart)
		: (desc.sandboxMinimalPlayer
			? BuildSandboxPlayerPrefab(desc.playerStart, assets)
			: BuildGameplayPlayerPrefab(assets, desc.playerStart)));
	result.player = playerSpawn.root;
	if (!desc.voxelSandboxPlayer && assets.playerAsset.IsValid()) {
		result.gltfEntities.push_back(playerSpawn.root);
	}

	if (desc.spawnNpc && assets.npcAsset.IsValid()) {
		const EcsSpawnResult npcSpawn = world.SpawnPrefab(BuildGameplayNpcPrefab(assets, desc.npcStart));
		result.gltfEntities.push_back(npcSpawn.root);
	}
	const bool spawnGirlDisplay = desc.spawnGirlDisplay && assets.girlAsset.IsValid() && GetEnvironmentFlag(L"DX12_GAMEPLAY_SHOW_GIRL", true);
	if (spawnGirlDisplay) {
		const EcsSpawnResult girlSpawn = world.SpawnPrefab(BuildGameplayGirlDisplayPrefab(assets, desc.girlDisplayStart));
		result.gltfEntities.push_back(girlSpawn.root);
	}
	if (desc.spawnDefaultTrainingActors) {
		world.SpawnPrefab(BuildCombatTrainingDummyPrefab({ 2.2f, 0.0f, 4.0f }));
		++result.staticPropCount;
		const EcsSpawnResult encounterSpawn = world.SpawnPrefab(BuildCombatEncounterPrefab({ 0.0f, 0.0f, 6.4f }, 8.5f, 6.8f, "Encounter.Level01Training"));
		result.encounter = encounterSpawn.root;
	}

	if (desc.spawnDefaultGeometry && UsePrimitiveGameplayProps()) {
		if (ShouldSpawnGameplayFloor()) {
			world.SpawnPrefab(BuildGameplayFloorPrefab());
			++result.staticPropCount;
		}
		if (desc.spawnVerticalSliceGeometry) {
			SpawnVerticalSliceLevelGeometry(world, result);
			if (DebugSetting_PhysicsTestZoo()) {
				SpawnPhysicsTestZoo(world, result);
			}
			if (ShouldSpawnOpenFieldHuntTest()) {
				SpawnOpenFieldHuntTestArea(world, assets, result);
			}
			if (spawnRuinTrial) {
				result.levelFlow = SpawnRuinTrialRoute(world, desc, assets, result, result.player);
			}
		}
	}
	EcsEntity firstDoor = {};
	EcsEntity firstPortal = {};
	(void)SpawnGameplaySceneContentsInternal(world, desc, result, firstDoor, firstPortal, nullptr);
	if (desc.spawnLevelFlow && !spawnRuinTrial) {
		result.levelFlow = SpawnLevelFlowController(world, desc, result.player, result.encounter, firstDoor, firstPortal);
	}

	world.UpdateWorldTransforms();
	printf("[Scene] Gameplay level '%s' active: player=%u flow=%u ruinTrial=%d npc=%d girlDisplay=%d staticProps=%u staticVisuals=%u pointLights=%u interactables=%u voxelActors=%u voxelInteractableActors=%u voxelEnemyActors=%u doors=%u portals=%u triggers=%u zoo=%d fallbackFloor=%d. Controls: WASD/Shift/Space/E, LMB light, RMB heavy, Q dodge, Ctrl lock-on, Z/X switch target, F1 debug UI, Tab debug camera.\n",
		desc.name.c_str(),
		result.player.id,
		result.levelFlow.id,
		spawnRuinTrial ? 1 : 0,
		desc.spawnNpc && assets.npcAsset.IsValid() ? 1 : 0,
		spawnGirlDisplay ? 1 : 0,
		result.staticPropCount,
		result.staticVisualCount,
		result.pointLightCount,
		result.interactableCount,
		result.voxelActorCount,
		result.voxelInteractableActorCount,
		result.voxelEnemyActorCount,
		result.doorCount,
		result.portalCount,
		result.triggerCount,
		desc.spawnDefaultGeometry && DebugSetting_PhysicsTestZoo() ? 1 : 0,
		desc.spawnDefaultGeometry && ShouldSpawnGameplayFloor() ? 1 : 0);
	return result;
}

static bool SpawnGameplaySceneContentsInternal(EcsWorld& world, const GameplayTestLevelDesc& desc,
	GameplayTestLevelSpawnResult& result, EcsEntity& firstDoor, EcsEntity& firstPortal,
	std::vector<EcsEntity>* ownedRoots) {
	const float scale = GetEnvironmentFloat(L"DX12_GAMEPLAY_STATIC_SCALE", 0.75f);
	const float interactableRange = GetEnvironmentFloat(L"DX12_GAMEPLAY_INTERACTABLE_RANGE", 2.8f);
	const auto reject = [&desc](const char* reason, const std::string& name) {
		printf("[Scene] Scene content '%s' rejected (%s): '%s'.\n", desc.name.c_str(), reason, name.c_str());
		return false;
	};
	const auto trackRoot = [&world, ownedRoots, &reject](EcsEntity root, const std::string& name) {
		if (!ownedRoots) {
			return true; // Legacy startup retains best-effort content behavior.
		}
		if (!root.IsValid() || !world.IsAlive(root)) {
			return reject("failed to instantiate root", name);
		}
		ownedRoots->push_back(root);
		return true;
	};

	for (const GameplayLevelStaticPropDesc& prop : desc.staticProps) {
		const EcsEntity root = world.SpawnPrefab(BuildStaticPropPrefab(prop, scale, interactableRange)).root;
		if (!trackRoot(root, prop.name)) return false;
		if (ownedRoots && !world.GetInteractable(root)) return reject("missing prop interactable", prop.name);
		++result.staticPropCount;
		++result.interactableCount;
	}

	for (const GameplayLevelPrimitiveDesc& primitive : desc.primitives) {
		EcsPrefabDesc prefab = BuildGameplayLevelPrimitive(
			primitive.name.c_str(),
			primitive.kind,
			primitive.position,
			primitive.scale,
			primitive.color,
			primitive.colliderShape,
			primitive.colliderRole,
			primitive.hasCollider,
			primitive.hasRenderable,
			primitive.emissiveTexturePath);
		prefab.root.transform.rotationEulerRadians = primitive.rotationEulerRadians;
		const EcsEntity root = world.SpawnPrefab(prefab).root;
		if (!trackRoot(root, primitive.name)) return false;
		if (ownedRoots && primitive.hasCollider && !world.GetCollider(root)) return reject("missing primitive collider", primitive.name);
		++result.staticPropCount;
	}
	for (const GameplayLevelPointLightDesc& pointLight : desc.pointLights) {
		const EcsEntity root = world.SpawnPrefab(BuildGameplayLevelPointLight(pointLight)).root;
		if (!trackRoot(root, pointLight.name)) return false;
		if (ownedRoots && !world.GetPointLight(root)) return reject("missing point light component", pointLight.name);
		if (root.IsValid()) {
			++result.pointLightCount;
		}
	}
	result.staticVisualCount = static_cast<uint32_t>(desc.staticVisuals.size());

	for (const GameplayVoxelActorDesc& actor : desc.voxelActors) {
		const EcsSpawnResult actorSpawn = SpawnGameplayVoxelActorInternal(world, actor);
		if (!trackRoot(actorSpawn.root, actor.name)) return false;
		if (ownedRoots && actor.interactable && !world.GetInteractable(actorSpawn.root)) return reject("missing actor interactable", actor.name);
		if (actorSpawn.root.IsValid()) {
			++result.voxelActorCount;
			if (actor.interactable) {
				++result.voxelInteractableActorCount;
				++result.interactableCount;
			}
			if (actor.enemy) {
				++result.voxelEnemyActorCount;
			}
		}
	}

	std::unordered_map<std::string, EcsEntity> namedEntities;
	const auto registerTarget = [&namedEntities, ownedRoots, &reject](const std::string& name, EcsEntity root) {
		if (name.empty()) return true;
		if (!ownedRoots) {
			namedEntities[name] = root;
			return true;
		}
		if (!namedEntities.emplace(name, root).second) return reject("duplicate door or portal name", name);
		return true;
	};
	for (const GameplayLevelDoorDesc& doorDesc : desc.doors) {
		const EcsSpawnResult doorSpawn = world.SpawnPrefab(BuildDoorPrefab(doorDesc, scale, interactableRange));
		if (!trackRoot(doorSpawn.root, doorDesc.name)) return false;
		if (ownedRoots && (!world.GetDoor(doorSpawn.root) || !world.GetInteractable(doorSpawn.root))) return reject("missing door components", doorDesc.name);
		if (!firstDoor.IsValid()) {
			firstDoor = doorSpawn.root;
		}
		if (!registerTarget(doorDesc.name, doorSpawn.root)) return false;
		++result.staticPropCount;
		++result.interactableCount;
		++result.doorCount;
	}

	for (const GameplayLevelPortalDesc& portalDesc : desc.portals) {
		const EcsSpawnResult portalSpawn = world.SpawnPrefab(BuildPortalPrefab(portalDesc, scale, interactableRange));
		if (!trackRoot(portalSpawn.root, portalDesc.name)) return false;
		if (ownedRoots && (!world.GetPortal(portalSpawn.root) || !world.GetInteractable(portalSpawn.root))) return reject("missing portal components", portalDesc.name);
		if (!firstPortal.IsValid()) {
			firstPortal = portalSpawn.root;
		}
		if (!registerTarget(portalDesc.name, portalSpawn.root)) return false;
		++result.staticPropCount;
		++result.interactableCount;
		++result.portalCount;
	}

	for (const GameplayLevelTriggerDesc& triggerDesc : desc.triggers) {
		const EcsSpawnResult triggerSpawn = world.SpawnPrefab(BuildTriggerPrefab(triggerDesc, scale));
		if (!trackRoot(triggerSpawn.root, triggerDesc.name)) return false;
		EcsTriggerVolumeComponent* trigger = world.GetTriggerVolume(triggerSpawn.root);
		if (ownedRoots && !trigger) return reject("missing trigger volume component", triggerDesc.name);
		if (trigger) {
			const auto targetIt = namedEntities.find(triggerDesc.targetName);
			if (ownedRoots) {
				const bool requiresTarget = triggerDesc.action != EcsTriggerActionKind::None;
				const bool hasTarget = targetIt != namedEntities.end();
				if (!hasTarget && (requiresTarget || !triggerDesc.targetName.empty())) {
					return reject("missing scene-local trigger target", triggerDesc.name + " -> " + triggerDesc.targetName);
				}
				if (requiresTarget) {
					const bool compatible = triggerDesc.action == EcsTriggerActionKind::Teleport
						? world.GetPortal(targetIt->second) != nullptr
						: world.GetDoor(targetIt->second) != nullptr;
					if (!compatible) return reject("incompatible scene-local trigger target", triggerDesc.name + " -> " + triggerDesc.targetName);
				}
			}
			if (targetIt != namedEntities.end()) {
				trigger->targetEntity = targetIt->second;
			}
			else if (!triggerDesc.targetName.empty()) {
				printf("[Scene] Gameplay trigger '%s' target '%s' was not found; trigger stays safe-disabled.\n",
					triggerDesc.name.c_str(),
					triggerDesc.targetName.c_str());
				trigger->enabled = false;
			}
		}
		++result.staticPropCount;
		++result.triggerCount;
	}

	return true;
}

void RetireGameplaySceneContents(EcsWorld& world, std::vector<EcsEntity>& ownedRoots) {
	for (auto it = ownedRoots.rbegin(); it != ownedRoots.rend(); ++it) {
		if (world.IsAlive(*it)) world.DestroyEntityHierarchy(*it);
	}
	ownedRoots.clear();
}

bool SpawnGameplaySceneContents(EcsWorld& world, const GameplayTestLevelDesc& desc, std::vector<EcsEntity>& ownedRoots,
	std::vector<EcsEntity>* rejectedRoots) {
	if (!ownedRoots.empty()) {
		printf("[Scene] Cannot mount content '%s' into a nonempty root owner.\n", desc.name.c_str());
		return false;
	}
	const size_t expectedRoots = desc.staticProps.size() + desc.primitives.size() + desc.pointLights.size()
		+ desc.voxelActors.size() + desc.doors.size() + desc.portals.size() + desc.triggers.size();
	ownedRoots.reserve(expectedRoots);
	GameplayTestLevelSpawnResult result = {};
	EcsEntity firstDoor = {};
	EcsEntity firstPortal = {};
	const bool spawned = SpawnGameplaySceneContentsInternal(world, desc, result, firstDoor, firstPortal, &ownedRoots);
	if (!spawned || ownedRoots.size() != expectedRoots) {
		printf("[Scene] Rolling back content '%s': mounted=%zu expected=%zu.\n", desc.name.c_str(), ownedRoots.size(), expectedRoots);
		if (rejectedRoots) rejectedRoots->insert(rejectedRoots->end(),ownedRoots.begin(),ownedRoots.end());
		RetireGameplaySceneContents(world, ownedRoots);
		return false;
	}
	world.UpdateWorldTransforms();
	return true;
}
