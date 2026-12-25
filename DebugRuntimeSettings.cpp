/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
AI_NAV: AI_NAV_DEBUG_SETTINGS AI_NAV_CUBERIG_PANEL AI_NAV_ROOT_MOTION AI_NAV_EFFECTS
*/

#include "DebugRuntimeSettings.h"

#include "IsekaiSandboxRuntime.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {
	DebugRuntimeSettings gSettings;
	bool gInitialized = false;

	float ClampFinite(float value, float fallback, float minValue, float maxValue) {
		if (!std::isfinite(value)) {
			return fallback;
		}
		return (std::max)(minValue, (std::min)(value, maxValue));
	}

	bool EqualsNoCaseAscii(const std::wstring& value, const wchar_t* expected) {
		if (!expected) {
			return false;
		}
		size_t index = 0;
		for (; index < value.size() && expected[index] != 0; ++index) {
			wchar_t a = value[index];
			wchar_t b = expected[index];
			if (a >= L'A' && a <= L'Z') {
				a = a - L'A' + L'a';
			}
			if (b >= L'A' && b <= L'Z') {
				b = b - L'A' + L'a';
			}
			if (a != b) {
				return false;
			}
		}
		return index == value.size() && expected[index] == 0;
	}

	PhysicsBackendPreference ParsePhysicsBackendPreference() {
		const std::wstring backend = GetEnvironmentPath(L"DX12_PHYSICS_BACKEND");
		if (!backend.empty()) {
			if (EqualsNoCaseAscii(backend, L"fallback") ||
				EqualsNoCaseAscii(backend, L"kinematic") ||
				EqualsNoCaseAscii(backend, L"kinematicfallback")) {
				return PhysicsBackendPreference::KinematicFallback;
			}
			if (EqualsNoCaseAscii(backend, L"joltstub") ||
				EqualsNoCaseAscii(backend, L"stub")) {
				return PhysicsBackendPreference::JoltStub;
			}
			if (EqualsNoCaseAscii(backend, L"jolt")) {
				return PhysicsBackendPreference::Jolt;
			}
			printf("[Physics] DX12_PHYSICS_BACKEND='%ls' is not recognized; using KinematicFallback.\n", backend.c_str());
			return PhysicsBackendPreference::KinematicFallback;
		}
		return GetEnvironmentFlag(L"DX12_PHYSICS_JOLT_STUB", false)
			? PhysicsBackendPreference::JoltStub
			: PhysicsBackendPreference::KinematicFallback;
	}

	struct LookProfileDefaults {
		PostLookProfile profile = PostLookProfile::Natural;
		float bloomThreshold = 1.10f;
		float bloomSoftKnee = 0.65f;
		float bloomStrength = 0.25f;
		float bloomRadius = 0.80f;
		float exposure = 1.03f;
		float contrast = 1.07f;
		float saturation = 1.07f;
		float vibrance = 0.04f;
		float blackPoint = 0.003f;
		float gamma = 2.2f;
	};

	PostLookProfile ParseLookProfile() {
		const std::wstring profile = GetEnvironmentPath(L"DX12_LOOK_PROFILE");
		if (profile.empty() || EqualsNoCaseAscii(profile, L"studio")) {
			return PostLookProfile::Studio;
		}
		if (EqualsNoCaseAscii(profile, L"natural")) {
			return PostLookProfile::Natural;
		}
		if (EqualsNoCaseAscii(profile, L"debugneutral") ||
			EqualsNoCaseAscii(profile, L"debug") ||
			EqualsNoCaseAscii(profile, L"neutral")) {
			return PostLookProfile::DebugNeutral;
		}
		if (EqualsNoCaseAscii(profile, L"cinematic") ||
			EqualsNoCaseAscii(profile, L"film") ||
			EqualsNoCaseAscii(profile, L"filmic")) {
			return PostLookProfile::Cinematic;
		}
		if (EqualsNoCaseAscii(profile, L"contrast") ||
			EqualsNoCaseAscii(profile, L"punchy")) {
			return PostLookProfile::Contrast;
		}
		printf("[Scene] DX12_LOOK_PROFILE='%ls' is not recognized; using Natural.\n", profile.c_str());
		return PostLookProfile::Natural;
	}

	int ParseCombatBossTuningProfile() {
		const std::wstring profile = GetEnvironmentPath(L"DX12_COMBAT_BOSS_TUNING_PROFILE");
		if (profile.empty() ||
			EqualsNoCaseAscii(profile, L"none") ||
			EqualsNoCaseAscii(profile, L"off") ||
			EqualsNoCaseAscii(profile, L"0")) {
			return 0;
		}
		if (EqualsNoCaseAscii(profile, L"P9H_SWEEP_PUNCH_READABILITY_V1") ||
			EqualsNoCaseAscii(profile, L"p9h_sweep_punch_readability_v1") ||
			EqualsNoCaseAscii(profile, L"readability_v1")) {
			return 1;
		}
		printf("[Combat] DX12_COMBAT_BOSS_TUNING_PROFILE='%ls' is not recognized; no temporary Boss tuning applied.\n", profile.c_str());
		return 0;
	}

	LookProfileDefaults GetLookProfileDefaults(PostLookProfile profile) {
		LookProfileDefaults defaults = {};
		defaults.profile = profile;
		switch (profile) {
		case PostLookProfile::DebugNeutral:
			defaults.bloomThreshold = 1.10f;
			defaults.bloomSoftKnee = 0.65f;
			defaults.bloomStrength = 0.20f;
			defaults.bloomRadius = 0.70f;
			defaults.exposure = 1.00f;
			defaults.contrast = 1.00f;
			defaults.saturation = 1.00f;
			defaults.vibrance = 0.00f;
			defaults.blackPoint = 0.00f;
			break;
		case PostLookProfile::Cinematic:
			defaults.bloomThreshold = 1.05f;
			defaults.bloomSoftKnee = 0.75f;
			defaults.bloomStrength = 0.30f;
			defaults.bloomRadius = 1.00f;
			defaults.exposure = 1.02f;
			defaults.contrast = 1.10f;
			defaults.saturation = 1.03f;
			defaults.vibrance = 0.05f;
			defaults.blackPoint = 0.006f;
			break;
		case PostLookProfile::Contrast:
			defaults.bloomThreshold = 1.08f;
			defaults.bloomSoftKnee = 0.65f;
			defaults.bloomStrength = 0.24f;
			defaults.bloomRadius = 0.80f;
			defaults.exposure = 1.02f;
			defaults.contrast = 1.14f;
			defaults.saturation = 1.10f;
			defaults.vibrance = 0.05f;
			defaults.blackPoint = 0.008f;
			break;
		case PostLookProfile::Natural:
		default:
			defaults.bloomThreshold = 1.10f;
			defaults.bloomSoftKnee = 0.65f;
			defaults.bloomStrength = 0.25f;
			defaults.bloomRadius = 0.80f;
			defaults.exposure = 1.03f;
			defaults.contrast = 1.07f;
			defaults.saturation = 1.07f;
			defaults.vibrance = 0.04f;
			defaults.blackPoint = 0.003f;
			break;
		case PostLookProfile::Studio:
			defaults.bloomThreshold = 1.08f;
			defaults.bloomSoftKnee = 0.70f;
			defaults.bloomStrength = 0.14f;
			defaults.bloomRadius = 1.10f;
			defaults.exposure = 1.23f;
			defaults.contrast = 1.0f;
			defaults.saturation = 1.0f;
			defaults.vibrance = 0.0f;
			defaults.blackPoint = 0.0f;
			break;
		}
		return defaults;
	}
}

void ApplyPostLookProfile(PostLookProfile profile) {
	auto& settings = GetDebugRuntimeSettings();
	const LookProfileDefaults defaults = GetLookProfileDefaults(profile);
	settings.postLookProfile = profile;
	settings.postBloomThreshold = defaults.bloomThreshold;
	settings.postBloomSoftKnee = defaults.bloomSoftKnee;
	settings.postBloomStrength = defaults.bloomStrength;
	settings.postBloomRadius = defaults.bloomRadius;
	settings.postToneExposure = defaults.exposure;
	settings.postColorContrast = defaults.contrast;
	settings.postColorSaturation = defaults.saturation;
	settings.postColorVibrance = defaults.vibrance;
	settings.postColorBlackPoint = defaults.blackPoint;
	settings.postOutputGamma = defaults.gamma;
}

void InitializeDebugRuntimeSettingsFromEnvironment() {
	if (gInitialized) {
		return;
	}
	gInitialized = true;
	gSettings.renderStateCache = GetEnvironmentFlag(L"DX12_RENDER_STATE_CACHE", true);
	gSettings.profileMode = GetEnvironmentFlag(L"DX12_PROFILE_MODE", false);
	gSettings.profileConsoleLog = GetEnvironmentFlag(L"DX12_PROFILE_LOG", false);
	gSettings.perfTitle = GetEnvironmentFlag(L"DX12_PERF_TITLE", true);
	gSettings.perfFrameLog = GetEnvironmentFlag(L"DX12_PERF_LOG", false);
	gSettings.perfLogEveryFrame = GetEnvironmentFlag(L"DX12_PERF_LOG_EVERY_FRAME", false);
	gSettings.perfFrameBreakdown = GetEnvironmentFlag(L"DX12_PERF_BREAKDOWN", false);
	gSettings.perfIntervalSeconds = ClampFinite(GetEnvironmentFloat(L"DX12_PERF_INTERVAL_SECONDS", 1.0f), 1.0f, 0.1f, 60.0f);
	gSettings.perfRenderBreakdown =
		GetEnvironmentFlag(L"DX12_PERF_RENDER_BREAKDOWN", false) ||
		GetEnvironmentFlag(L"DX12_PERF_GLTF_BREAKDOWN", false);
	gSettings.perfPassLog = GetEnvironmentFlag(L"DX12_PERF_PASS_LOG", gSettings.profileConsoleLog);
	gSettings.frameCapFps = ClampFinite(GetEnvironmentFloat(L"DX12_FRAME_CAP_FPS", 200.0f), 200.0f, 0.0f, 1000.0f);
	gSettings.ecsLog = GetEnvironmentFlag(L"DX12_ECS_LOG", false);
	gSettings.gltfBatchAudit = GetEnvironmentFlag(L"DX12_GLTF_BATCH_AUDIT", false);
	gSettings.gltfPaletteInstancing = GetEnvironmentFlag(L"DX12_GLTF_PALETTE_INSTANCING", true);
	gSettings.gltfPaletteInstancedAlpha = GetEnvironmentFlag(L"DX12_GLTF_PALETTE_INSTANCED_ALPHA", false);
	gSettings.gltfPaletteInstancingLog = GetEnvironmentFlag(L"DX12_GLTF_PALETTE_INSTANCING_LOG", false);
	gSettings.gltfAlphaLod = GetEnvironmentFlag(L"DX12_GLTF_ALPHA_LOD", true);
	gSettings.gltfAlphaLodDistance = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_ALPHA_LOD_DISTANCE", 28.0f), 28.0f, 0.0f, 1000.0f);
	gSettings.gltfShadowPaletteCache = GetEnvironmentFlag(L"DX12_GLTF_SHADOW_PALETTE_CACHE", true);
	gSettings.gltfMaterialBindCache = GetEnvironmentFlag(L"DX12_GLTF_MATERIAL_BIND_CACHE", true);
	gSettings.gltfHairSecondaryMotion = GetEnvironmentFlag(L"DX12_GLTF_HAIR_SECONDARY_MOTION", false);
	gSettings.gltfHairSecondaryStrength = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_HAIR_SECONDARY_STRENGTH", 0.008f), 0.008f, 0.0f, 0.08f);
	gSettings.gltfHairSecondaryFrequency = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_HAIR_SECONDARY_FREQUENCY", 2.4f), 2.4f, 0.0f, 12.0f);
	gSettings.gltfClothSecondaryMotion = GetEnvironmentFlag(L"DX12_GLTF_CLOTH_SECONDARY_MOTION", GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false));
	gSettings.gltfClothSecondaryStrength = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_CLOTH_SECONDARY_STRENGTH", 0.028f), 0.028f, 0.0f, 0.20f);
	gSettings.gltfClothSecondaryVelocityInfluence = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_CLOTH_SECONDARY_VELOCITY_INFLUENCE", 1.0f), 1.0f, 0.0f, 8.0f);
	gSettings.gltfClothSecondarySwayInfluence = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_CLOTH_SECONDARY_SWAY_INFLUENCE", 0.75f), 0.75f, 0.0f, 8.0f);
	gSettings.gltfClothSecondaryMaxAngle = ClampFinite(GetEnvironmentFloat(L"DX12_GLTF_CLOTH_SECONDARY_MAX_ANGLE", 0.22f), 0.22f, 0.0f, 1.0f);
	gSettings.animationDeltaSmoothing = GetEnvironmentFlag(L"DX12_ECS_ANIMATION_DELTA_SMOOTHING", false);
	gSettings.animationPoseCacheFps = ClampFinite(GetEnvironmentFloat(L"DX12_ANIMATION_POSE_CACHE_FPS", 60.0f), 60.0f, 0.0f, 240.0f);
	gSettings.animationMaxDeltaSeconds = ClampFinite(GetEnvironmentFloat(L"DX12_ECS_ANIMATION_MAX_DELTA_SECONDS", 0.05f), 0.05f, 0.001f, 0.5f);
	gSettings.animationDeltaDamping = ClampFinite(GetEnvironmentFloat(L"DX12_ECS_ANIMATION_DELTA_DAMPING", 18.0f), 18.0f, 0.0f, 120.0f);
	gSettings.animationStateLog = GetEnvironmentFlag(L"DX12_ANIMATION_STATE_LOG", false);
	gSettings.rootMotion = GetEnvironmentFlag(L"DX12_ROOT_MOTION", GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false));
	gSettings.rootMotionRemoveFromPose = GetEnvironmentFlag(L"DX12_ROOT_MOTION_REMOVE_FROM_POSE", true);
	gSettings.rootMotionLockY = GetEnvironmentFlag(L"DX12_ROOT_MOTION_LOCK_Y", true);
	gSettings.rootMotionScale = ClampFinite(GetEnvironmentFloat(L"DX12_ROOT_MOTION_SCALE", 1.0f), 1.0f, 0.0f, 8.0f);
	gSettings.rootMotionMinDistance = ClampFinite(GetEnvironmentFloat(L"DX12_ROOT_MOTION_MIN_DISTANCE", 0.00005f), 0.00005f, 0.0f, 1.0f);
	gSettings.ikEnabled = GetEnvironmentFlag(L"DX12_IK", GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false));
	gSettings.ikLog = GetEnvironmentFlag(L"DX12_IK_LOG", false);
	gSettings.ikManualManipulator = GetEnvironmentFlag(L"DX12_IK_MANUAL_MANIPULATOR", false);
	gSettings.ikManualAffectsAllGltf = GetEnvironmentFlag(L"DX12_IK_MANUAL_ALL_GLTF", true);
	gSettings.ikManualStrength = ClampFinite(GetEnvironmentFloat(L"DX12_IK_MANUAL_STRENGTH", 1.0f), 1.0f, 0.0f, 8.0f);
	const bool isekaiSandbox = IsekaiSandboxProfileEnabled();
	const bool legacyGameplayDemo = GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false);
	const bool gameplayDemo = legacyGameplayDemo || isekaiSandbox;
	const bool legacyActionGameplay = legacyGameplayDemo;
	gSettings.gameplayPromptOverlay = GetEnvironmentFlag(L"DX12_GAMEPLAY_PROMPT_OVERLAY", legacyActionGameplay);
	gSettings.gameplayHud = GetEnvironmentFlag(L"DX12_GAMEPLAY_HUD", legacyActionGameplay);
#if defined(_DEBUG)
	const bool cubeRigV1GameplayPanelDefault = true;
#else
	const bool cubeRigV1GameplayPanelDefault = false;
#endif
	gSettings.cubeRigV1GameplayPanel = GetEnvironmentFlag(L"DX12_CUBE_RIG_V1_PANEL", cubeRigV1GameplayPanelDefault);
	const std::wstring cubeRigV1Pose = GetEnvironmentPath(L"DX12_CUBE_RIG_V1_POSE");
	gSettings.cubeRigV1PoseMode =
		EqualsNoCaseAscii(cubeRigV1Pose, L"sword_guard") ||
		EqualsNoCaseAscii(cubeRigV1Pose, L"sword")
			? 1
			: EqualsNoCaseAscii(cubeRigV1Pose, L"slash_preview") ||
				EqualsNoCaseAscii(cubeRigV1Pose, L"slash") ||
				EqualsNoCaseAscii(cubeRigV1Pose, L"light_attack")
					? 2
			: 0;
	gSettings.cubeRigV1Dump = GetEnvironmentFlag(L"DX12_CUBE_RIG_V1_DUMP", false);
	gSettings.routeGuideVfx = GetEnvironmentFlag(L"DX12_ROUTE_GUIDE_VFX", legacyActionGameplay);
	gSettings.effectsEnabled = GetEnvironmentFlag(L"DX12_EFFECTS", gameplayDemo);
	gSettings.effectsDebug = GetEnvironmentFlag(L"DX12_EFFECTS_DEBUG", false);
	gSettings.effectsRouteGuide = GetEnvironmentFlag(L"DX12_EFFECTS_ROUTE_GUIDE", legacyActionGameplay);
	gSettings.effectsHitSparks = GetEnvironmentFlag(L"DX12_EFFECTS_HIT_SPARKS", true);
	gSettings.effectsAttackTrails = GetEnvironmentFlag(L"DX12_EFFECTS_ATTACK_TRAILS", true);
	gSettings.effectsDodgeDust = GetEnvironmentFlag(L"DX12_EFFECTS_DODGE_DUST", true);
	gSettings.effectsLockOnMarker = GetEnvironmentFlag(L"DX12_EFFECTS_LOCK_ON", true);
	gSettings.effectsEnemyTelegraph = GetEnvironmentFlag(L"DX12_EFFECTS_ENEMY_TELEGRAPH", true);
	gSettings.effectsEncounterPulse = GetEnvironmentFlag(L"DX12_EFFECTS_ENCOUNTER", true);
	gSettings.effectsFullFidelity = GetEnvironmentFlag(L"DX12_EFFECTS_FULL_FIDELITY", true);
	// The persistent GPU pool is preallocated at startup. Use the renderer's 131K
	// presentation capacity by default so a 500v500 compound-spell volley does not
	// silently lose later graph layers after the live pool reaches the old 65K cap.
	gSettings.effectsMaxParticles = (std::max)(128, (std::min)(GetEnvironmentInt(L"DX12_EFFECTS_MAX_PARTICLES", 131072), 131072));
	gSettings.effectsHdrBoost = ClampFinite(GetEnvironmentFloat(L"DX12_EFFECTS_HDR_BOOST", 3.0f), 3.0f, 0.25f, 12.0f);
	gSettings.effectsCountScale = ClampFinite(GetEnvironmentFloat(L"DX12_EFFECTS_COUNT_SCALE", 3.0f), 3.0f, 1.0f, 12.0f);
	gSettings.effectsParticleSizeScale = ClampFinite(GetEnvironmentFloat(L"DX12_EFFECTS_PARTICLE_SIZE_SCALE", 3.0f), 3.0f, 1.0f, 6.0f);
	gSettings.effectsAlphaBoost = ClampFinite(GetEnvironmentFloat(L"DX12_EFFECTS_ALPHA_BOOST", 3.0f), 3.0f, 0.25f, 6.0f);
	gSettings.effectsSoftParticles = GetEnvironmentFlag(L"DX12_EFFECTS_SOFT_PARTICLES", true);
	// Three GBuffer reads for every transparent particle pixel are too expensive
	// during battlefield explosions. The authored HDR color remains the default;
	// contact lighting is still available as an explicit diagnostic override.
	gSettings.effectsGBufferLighting = GetEnvironmentFlag(L"DX12_EFFECTS_GBUFFER_LIGHTING", false);
	gSettings.effectsGBufferLightingStrength = ClampFinite(GetEnvironmentFloat(L"DX12_EFFECTS_GBUFFER_LIGHTING_STRENGTH", 1.0f), 1.0f, 0.0f, 2.0f);
	gSettings.combatHitboxOverride = GetEnvironmentFlag(L"DX12_COMBAT_HITBOX_OVERRIDE", false);
	gSettings.combatHitboxOverrideAction = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_COMBAT_HITBOX_OVERRIDE_ACTION", 1), 9));
	gSettings.combatHitboxOverrideStartup = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_STARTUP", gSettings.combatHitboxOverrideStartup), gSettings.combatHitboxOverrideStartup, 0.0f, 5.0f);
	gSettings.combatHitboxOverrideActive = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_ACTIVE", gSettings.combatHitboxOverrideActive), gSettings.combatHitboxOverrideActive, 0.0f, 5.0f);
	gSettings.combatHitboxOverrideCancelStart = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_CANCEL_START", gSettings.combatHitboxOverrideCancelStart), gSettings.combatHitboxOverrideCancelStart, 0.0f, 5.0f);
	gSettings.combatHitboxOverrideCancelEnd = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_CANCEL_END", gSettings.combatHitboxOverrideCancelEnd), gSettings.combatHitboxOverrideCancelEnd, 0.0f, 5.0f);
	gSettings.combatHitboxOverrideCenter[0] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_CENTER_X", gSettings.combatHitboxOverrideCenter[0]), gSettings.combatHitboxOverrideCenter[0], -5.0f, 5.0f);
	gSettings.combatHitboxOverrideCenter[1] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_CENTER_Y", gSettings.combatHitboxOverrideCenter[1]), gSettings.combatHitboxOverrideCenter[1], -5.0f, 5.0f);
	gSettings.combatHitboxOverrideCenter[2] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_CENTER_Z", gSettings.combatHitboxOverrideCenter[2]), gSettings.combatHitboxOverrideCenter[2], -5.0f, 5.0f);
	gSettings.combatHitboxOverrideHalfExtents[0] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_HALF_X", gSettings.combatHitboxOverrideHalfExtents[0]), gSettings.combatHitboxOverrideHalfExtents[0], 0.0f, 5.0f);
	gSettings.combatHitboxOverrideHalfExtents[1] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_HALF_Y", gSettings.combatHitboxOverrideHalfExtents[1]), gSettings.combatHitboxOverrideHalfExtents[1], 0.0f, 5.0f);
	gSettings.combatHitboxOverrideHalfExtents[2] = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_HITBOX_HALF_Z", gSettings.combatHitboxOverrideHalfExtents[2]), gSettings.combatHitboxOverrideHalfExtents[2], 0.0f, 5.0f);
	gSettings.combatHitboxOverrideCommittedMoveDistance = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_COMMITTED_MOVE", gSettings.combatHitboxOverrideCommittedMoveDistance), gSettings.combatHitboxOverrideCommittedMoveDistance, 0.0f, 5.0f);
	gSettings.combatHitboxOverrideCommittedMoveEnd = ClampFinite(GetEnvironmentFloat(L"DX12_COMBAT_COMMITTED_MOVE_END", gSettings.combatHitboxOverrideCommittedMoveEnd), gSettings.combatHitboxOverrideCommittedMoveEnd, 0.0f, 5.0f);
	gSettings.combatBossTuningProfile = ParseCombatBossTuningProfile();
	gSettings.combatCollisionPoseOverride = GetEnvironmentFlag(L"DX12_COMBAT_COLLISION_POSE_OVERRIDE", false);
	gSettings.combatCollisionPoseOverrideAction = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_COMBAT_COLLISION_POSE_ACTION", gSettings.combatCollisionPoseOverrideAction), 9));
	gSettings.combatCollisionPoseOverrideKeyCount = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_COMBAT_COLLISION_POSE_KEYS", gSettings.combatCollisionPoseOverrideKeyCount), 4));
	for (int i = 0; i < 4; ++i) {
		wchar_t name[96] = {};
		swprintf_s(name, L"DX12_COMBAT_COLLISION_POSE_TIME_%d", i);
		gSettings.combatCollisionPoseKeyTime[i] = ClampFinite(GetEnvironmentFloat(name, gSettings.combatCollisionPoseKeyTime[i]), gSettings.combatCollisionPoseKeyTime[i], 0.0f, 10.0f);
		swprintf_s(name, L"DX12_COMBAT_COLLISION_POSE_HEIGHT_%d", i);
		gSettings.combatCollisionPoseHeightScale[i] = ClampFinite(GetEnvironmentFloat(name, gSettings.combatCollisionPoseHeightScale[i]), gSettings.combatCollisionPoseHeightScale[i], 0.35f, 1.25f);
		swprintf_s(name, L"DX12_COMBAT_COLLISION_POSE_CENTER_Y_%d", i);
		gSettings.combatCollisionPoseCenterYOffset[i] = ClampFinite(GetEnvironmentFloat(name, gSettings.combatCollisionPoseCenterYOffset[i]), gSettings.combatCollisionPoseCenterYOffset[i], -0.5f, 0.5f);
		swprintf_s(name, L"DX12_COMBAT_COLLISION_POSE_MESH_Y_%d", i);
		gSettings.combatCollisionPoseMeshYOffset[i] = ClampFinite(GetEnvironmentFloat(name, gSettings.combatCollisionPoseMeshYOffset[i]), gSettings.combatCollisionPoseMeshYOffset[i], -0.75f, 0.75f);
	}
	gSettings.ragdollPoseProfile = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_RAGDOLL_POSE_PROFILE", 0), 6));
	gSettings.ragdollDrawAssetPreview = GetEnvironmentFlag(L"DX12_RAGDOLL_DRAW_ASSET_PREVIEW", true);
	gSettings.postLookProfile = ParseLookProfile();
	const LookProfileDefaults lookDefaults = GetLookProfileDefaults(gSettings.postLookProfile);
	gSettings.postBloomEnabled = !GetEnvironmentFlag(L"DX12_DISABLE_BLOOM", false);
	gSettings.postBloomPyramid = GetEnvironmentFlag(L"DX12_BLOOM_PYRAMID", true);
	gSettings.postBloomQuality = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_BLOOM_QUALITY", 2), 3));
	gSettings.postBloomThreshold = ClampFinite(GetEnvironmentFloat(L"DX12_BLOOM_THRESHOLD", lookDefaults.bloomThreshold), lookDefaults.bloomThreshold, 0.0f, 64.0f);
	gSettings.postBloomSoftKnee = ClampFinite(GetEnvironmentFloat(L"DX12_BLOOM_SOFT_KNEE", lookDefaults.bloomSoftKnee), lookDefaults.bloomSoftKnee, 0.0f, 1.0f);
	gSettings.postBloomStrength = ClampFinite(GetEnvironmentFloat(L"DX12_BLOOM_STRENGTH", lookDefaults.bloomStrength), lookDefaults.bloomStrength, 0.0f, 16.0f);
	gSettings.postBloomRadius = ClampFinite(GetEnvironmentFloat(L"DX12_BLOOM_RADIUS", lookDefaults.bloomRadius), lookDefaults.bloomRadius, 0.1f, 8.0f);
	gSettings.postToneExposure = ClampFinite(GetEnvironmentFloat(L"DX12_TONE_EXPOSURE", lookDefaults.exposure), lookDefaults.exposure, 0.01f, 16.0f);
	gSettings.postToneAces = GetEnvironmentFlag(L"DX12_TONEMAP_ACES", true);
	gSettings.postColorContrast = ClampFinite(GetEnvironmentFloat(L"DX12_COLOR_CONTRAST", lookDefaults.contrast), lookDefaults.contrast, 0.0f, 4.0f);
	gSettings.postColorSaturation = ClampFinite(GetEnvironmentFloat(L"DX12_COLOR_SATURATION", lookDefaults.saturation), lookDefaults.saturation, 0.0f, 4.0f);
	gSettings.postColorVibrance = ClampFinite(GetEnvironmentFloat(L"DX12_COLOR_VIBRANCE", lookDefaults.vibrance), lookDefaults.vibrance, -1.0f, 1.0f);
	gSettings.postColorBlackPoint = ClampFinite(GetEnvironmentFloat(L"DX12_COLOR_BLACK_POINT", lookDefaults.blackPoint), lookDefaults.blackPoint, 0.0f, 0.5f);
	gSettings.postOutputGamma = ClampFinite(GetEnvironmentFloat(L"DX12_COLOR_GAMMA", lookDefaults.gamma), lookDefaults.gamma, 0.5f, 4.0f);
	gSettings.postStudioExposureEV = ClampFinite(GetEnvironmentFloat(L"DX12_STUDIO_EXPOSURE_EV", 0.0f), 0.0f, -4.0f, 4.0f);
	gSettings.postStudioWhiteBalanceKelvin = ClampFinite(GetEnvironmentFloat(L"DX12_STUDIO_WHITE_BALANCE", 6500.0f), 6500.0f, 4000.0f, 10000.0f);
	gSettings.reflectionProbes = GetEnvironmentFlag(L"DX12_REFLECTION_PROBES", true);
	gSettings.reflectionBoxProjection = GetEnvironmentFlag(L"DX12_REFLECTION_BOX_PROJECT", true);
	gSettings.reflectionProbeIntensity = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_INTENSITY", 0.65f), 0.65f, 0.0f, 1.0f);
	gSettings.reflectionProbeCenterX = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_CENTER_X", 0.0f), 0.0f, -10000.0f, 10000.0f);
	gSettings.reflectionProbeCenterY = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_CENTER_Y", 1.5f), 1.5f, -10000.0f, 10000.0f);
	gSettings.reflectionProbeCenterZ = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_CENTER_Z", 0.0f), 0.0f, -10000.0f, 10000.0f);
	gSettings.reflectionProbeExtentX = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_EXTENT_X", 18.0f), 18.0f, 0.1f, 10000.0f);
	gSettings.reflectionProbeExtentY = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_EXTENT_Y", 8.0f), 8.0f, 0.1f, 10000.0f);
	gSettings.reflectionProbeExtentZ = ClampFinite(GetEnvironmentFloat(L"DX12_REFLECTION_PROBE_EXTENT_Z", 18.0f), 18.0f, 0.1f, 10000.0f);
	gSettings.skylightDiffuseScale = ClampFinite(GetEnvironmentFloat(L"DX12_SKYLIGHT_DIFFUSE", 0.92f), 0.92f, 0.0f, 4.0f);
	gSettings.skylightSpecularScale = ClampFinite(GetEnvironmentFloat(L"DX12_SKYLIGHT_SPECULAR", 0.72f), 0.72f, 0.0f, 4.0f);
	gSettings.envSpecularOcclusionStrength = ClampFinite(GetEnvironmentFloat(L"DX12_ENV_SPECULAR_OCCLUSION", 0.90f), 0.90f, 0.0f, 1.0f);
	gSettings.envShadowOcclusionStrength = ClampFinite(GetEnvironmentFloat(L"DX12_ENV_SHADOW_OCCLUSION", 0.68f), 0.68f, 0.0f, 1.0f);
	gSettings.pointLights = GetEnvironmentFlag(L"DX12_POINT_LIGHTS", gameplayDemo);
	gSettings.pointLightDebug = GetEnvironmentFlag(L"DX12_POINT_LIGHT_DEBUG", false);
	gSettings.pointLightCameraTest = GetEnvironmentFlag(L"DX12_POINT_LIGHT_CAMERA_TEST", false);
	gSettings.pointLightVfx = GetEnvironmentFlag(L"DX12_POINT_LIGHT_VFX", true);
	gSettings.pointLightVfxIntensityScale = ClampFinite(GetEnvironmentFloat(L"DX12_POINT_LIGHT_VFX_INTENSITY_SCALE", 1.0f), 1.0f, 0.0f, 8.0f);
	gSettings.pointLightAuthorCount = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_POINT_LIGHT_AUTHOR_COUNT", 3), 3));
	gSettings.pointLightIntensityScale = ClampFinite(GetEnvironmentFloat(L"DX12_POINT_LIGHT_INTENSITY_SCALE", 1.0f), 1.0f, 0.0f, 8.0f);
	gSettings.debugDrawEnabled = GetEnvironmentFlag(L"DX12_DEBUG_DRAW", legacyActionGameplay);
	gSettings.debugDrawDepth = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_DEPTH", true);
	gSettings.debugDrawXRay = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_XRAY", true);
	gSettings.debugDrawGrid = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_GRID", legacyActionGameplay);
	gSettings.debugDrawCollision = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_COLLISION", legacyActionGameplay);
	gSettings.debugDrawTriggers = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_TRIGGERS", legacyActionGameplay);
	gSettings.debugDrawInteraction = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_INTERACTION", legacyActionGameplay);
	gSettings.debugDrawCamera = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_CAMERA", legacyActionGameplay);
	gSettings.debugDrawIk = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_IK", legacyActionGameplay);
	gSettings.debugDrawGameplay = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_GAMEPLAY", legacyActionGameplay);
	gSettings.debugDrawPhysics = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_PHYSICS", legacyActionGameplay);
	gSettings.debugDrawSpatialSemantics = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_SPATIAL_SEMANTICS", true);
	gSettings.debugDrawAnimation = GetEnvironmentFlag(L"DX12_DEBUG_DRAW_ANIMATION", false);
	gSettings.primitiveRenderer = GetEnvironmentFlag(L"DX12_PRIMITIVE_RENDERER", true);
	gSettings.gameplayPrimitiveProps = GetEnvironmentFlag(L"DX12_GAMEPLAY_PRIMITIVE_PROPS", gameplayDemo);
	gSettings.primitiveDebugLog = GetEnvironmentFlag(L"DX12_PRIMITIVE_DEBUG_LOG", false);
	gSettings.primitiveInstancing = GetEnvironmentFlag(L"DX12_PRIMITIVE_INSTANCING", true);
	// Isekai authors all playable ground through its flat-colour Static World
	// layer and bounded Physics Ground proxies. The legacy editable heightfield
	// carries a separate textured/foliage surface and must not return merely
	// because the formal game also enables legacy gameplay input plumbing.
	const bool terrainDefault = legacyActionGameplay && !isekaiSandbox;
	gSettings.terrain = GetEnvironmentFlag(L"DX12_TERRAIN", terrainDefault);
	gSettings.terrainCollision = GetEnvironmentFlag(L"DX12_TERRAIN_COLLISION", gSettings.terrain);
	gSettings.terrainDebugLog = GetEnvironmentFlag(L"DX12_TERRAIN_DEBUG_LOG", false);
	gSettings.terrainLod = GetEnvironmentFlag(L"DX12_TERRAIN_LOD", true);
	gSettings.terrainChunkCulling = GetEnvironmentFlag(L"DX12_TERRAIN_CHUNK_CULLING", true);
	gSettings.terrainChunkDebug = GetEnvironmentFlag(L"DX12_TERRAIN_CHUNK_DEBUG", false);
	gSettings.terrainTextures = GetEnvironmentFlag(L"DX12_TERRAIN_TEXTURES", gSettings.terrain);
	gSettings.terrainGpuMips = GetEnvironmentFlag(L"DX12_TERRAIN_GPU_MIPS", true);
	gSettings.terrainParallax = GetEnvironmentFlag(L"DX12_TERRAIN_PARALLAX", gSettings.terrain && gSettings.terrainTextures);
	gSettings.terrainParallaxStrength = ClampFinite(GetEnvironmentFloat(L"DX12_TERRAIN_PARALLAX_STRENGTH", 1.0f), 1.0f, 0.0f, 3.0f);
	gSettings.terrainParallaxDistance = ClampFinite(GetEnvironmentFloat(L"DX12_TERRAIN_PARALLAX_DISTANCE", 45.0f), 45.0f, 1.0f, 240.0f);
	gSettings.terrainParallaxMinSteps = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_TERRAIN_PARALLAX_MIN_STEPS", 5), 32));
	gSettings.terrainParallaxMaxSteps = (std::max)(gSettings.terrainParallaxMinSteps, (std::min)(GetEnvironmentInt(L"DX12_TERRAIN_PARALLAX_MAX_STEPS", 14), 64));
	gSettings.shadows = GetEnvironmentFlag(L"DX12_SHADOWS", true);
	gSettings.roomDxrShadows = GetEnvironmentFlag(L"DX12_ROOM_DXR_SHADOWS", true);
	gSettings.shadowResolution = (std::max)(512, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_RESOLUTION", 2048), 8192));
	gSettings.shadowCascades = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_CASCADES", 3), 4));
	gSettings.shadowPcf = GetEnvironmentFlag(L"DX12_SHADOW_PCF", true);
	gSettings.shadowDebug = GetEnvironmentFlag(L"DX12_SHADOW_DEBUG", false);
	gSettings.shadowViewer = GetEnvironmentFlag(L"DX12_SHADOW_VIEWER", false);
	gSettings.shadowViewerCascade = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_VIEWER_CASCADE", 0), 3));
	gSettings.shadowViewerContrast = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_VIEWER_CONTRAST", 8.0f), 8.0f, 0.1f, 64.0f);
	gSettings.shadowFreeze = GetEnvironmentFlag(L"DX12_SHADOW_FREEZE", false);
	gSettings.shadowTerrain = GetEnvironmentFlag(L"DX12_SHADOW_TERRAIN", true);
	gSettings.shadowTerrainCast = GetEnvironmentFlag(L"DX12_SHADOW_TERRAIN_CAST", gSettings.shadowTerrain);
	gSettings.shadowFoliage = GetEnvironmentFlag(L"DX12_SHADOW_FOLIAGE", gSettings.shadowTerrain);
	gSettings.shadowFoliageCascadeLimit = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_FOLIAGE_CASCADE_LIMIT", 2), 4));
	gSettings.shadowTerrainCulling = GetEnvironmentFlag(L"DX12_SHADOW_TERRAIN_CULLING", false);
	gSettings.shadowTerrainLod = GetEnvironmentFlag(L"DX12_SHADOW_TERRAIN_LOD", false);
	gSettings.shadowSkinned = GetEnvironmentFlag(L"DX12_SHADOW_SKINNED", true);
	gSettings.shadowGltfAlphaCasters = GetEnvironmentFlag(L"DX12_SHADOW_GLTF_ALPHA_CASTERS", false);
	gSettings.shadowCasterCulling = GetEnvironmentFlag(L"DX12_SHADOW_CASTER_CULLING", true);
	gSettings.shadowCascadeDecimation = GetEnvironmentFlag(L"DX12_SHADOW_CASCADE_DECIMATION", false);
	gSettings.shadowCascadeInterval1 = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_CASCADE1_INTERVAL", 2), 16));
	gSettings.shadowCascadeInterval2 = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_CASCADE2_INTERVAL", 3), 16));
	gSettings.shadowCascadeInterval3 = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_CASCADE3_INTERVAL", 4), 16));
	gSettings.shadowSkinnedCascadeLimit = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_SKINNED_CASCADE_LIMIT", gSettings.shadowCascades), 4));
	gSettings.shadowDistance = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_DISTANCE", 160.0f), 160.0f, 8.0f, 1000.0f);
	gSettings.shadowLightDirX = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_LIGHT_DIR_X", 0.378f), 0.378f, -1.0f, 1.0f);
	gSettings.shadowLightDirY = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_LIGHT_DIR_Y", 0.895f), 0.895f, 0.05f, 1.0f);
	gSettings.shadowLightDirZ = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_LIGHT_DIR_Z", -0.239f), -0.239f, -1.0f, 1.0f);
	gSettings.shadowDepthBias = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_DEPTH_BIAS", 350), 100000));
	gSettings.shadowSlopeScaledDepthBias = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_SLOPE_BIAS", 0.8f), 0.8f, 0.0f, 16.0f);
	gSettings.shadowReceiverDepthBias = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_RECEIVER_BIAS", 0.0006f), 0.0006f, 0.0f, 0.05f);
	const int defaultTerrainDepthBias = (std::max)(32, gSettings.shadowDepthBias / 4);
	const float defaultTerrainSlopeBias = (std::max)(0.20f, gSettings.shadowSlopeScaledDepthBias * 0.45f);
	gSettings.shadowTerrainDepthBias = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SHADOW_TERRAIN_DEPTH_BIAS", defaultTerrainDepthBias), 100000));
	gSettings.shadowTerrainSlopeScaledDepthBias = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_TERRAIN_SLOPE_BIAS", defaultTerrainSlopeBias), defaultTerrainSlopeBias, 0.0f, 16.0f);
	gSettings.shadowTerrainReceiverBiasScale = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_TERRAIN_RECEIVER_BIAS_SCALE", 1.8f), 1.8f, 0.25f, 16.0f);
	gSettings.shadowTerrainNormalBias = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_TERRAIN_NORMAL_BIAS", 0.028f), 0.028f, 0.0f, 0.25f);
	gSettings.shadowStrength = ClampFinite(GetEnvironmentFloat(L"DX12_SHADOW_STRENGTH", 0.85f), 0.85f, 0.0f, 1.0f);
	gSettings.ssaoEnabled = GetEnvironmentFlag(L"DX12_SSAO", false);
	gSettings.ssaoHalfRes = GetEnvironmentFlag(L"DX12_SSAO_HALF_RES", false);
	gSettings.ssaoUseNormalBuffer = GetEnvironmentFlag(L"DX12_SSAO_USE_NORMAL_BUFFER", true);
	// The gameplay camera spans a fairly large side-on world scale, so the
	// default SSAO has to start a bit stronger than a close-up third-person setup.
	gSettings.ssaoRadius = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_RADIUS", 2.0f), 2.0f, 0.05f, 32.0f);
	gSettings.ssaoIntensity = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_INTENSITY", 0.95f), 0.95f, 0.0f, 4.0f);
	gSettings.ssaoPower = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_POWER", 1.5f), 1.5f, 0.5f, 6.0f);
	gSettings.ssaoThickness = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_THICKNESS", 0.2f), 0.2f, 0.01f, 1.0f);
	gSettings.ssaoMinAO = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_MIN_AO", 0.25f), 0.25f, 0.0f, 0.95f);
	gSettings.ssaoDebug = GetEnvironmentInt(L"DX12_SSAO_DEBUG", 0);
	gSettings.ssaoDebugOverride = (std::max)(0, (std::min)(GetEnvironmentInt(L"DX12_SSAO_DEBUG_OVERRIDE", 0), 4));
	gSettings.ssaoDepthDebugRange = ClampFinite(GetEnvironmentFloat(L"DX12_SSAO_DEPTH_DEBUG_RANGE", 64.0f), 64.0f, 0.25f, 4096.0f);
	gSettings.physicsDebugLog = GetEnvironmentFlag(L"DX12_PHYSICS_DEBUG_LOG", false);
	gSettings.physicsTestZoo = GetEnvironmentFlag(L"DX12_PHYSICS_TEST_ZOO", false);
	gSettings.physicsBackend = ParsePhysicsBackendPreference();
	gSettings.physicsJoltStub = gSettings.physicsBackend != PhysicsBackendPreference::KinematicFallback;
	gSettings.physicsFixedStep = GetEnvironmentFlag(L"DX12_PHYSICS_FIXED_STEP", gSettings.physicsBackend == PhysicsBackendPreference::Jolt);
	gSettings.physicsFixedHz = ClampFinite(GetEnvironmentFloat(L"DX12_PHYSICS_FIXED_HZ", 60.0f), 60.0f, 10.0f, 240.0f);
	gSettings.physicsMaxSubsteps = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_PHYSICS_MAX_SUBSTEPS", 5), 16));
	gSettings.physicsMaxAccumulatedSeconds = ClampFinite(GetEnvironmentFloat(L"DX12_PHYSICS_MAX_ACCUMULATED", 0.25f), 0.25f, 0.02f, 2.0f);
	gSettings.physicsRenderInterpolation = GetEnvironmentFlag(L"DX12_PHYSICS_RENDER_INTERPOLATION", gSettings.physicsFixedStep);
	gSettings.physicsCharacterVirtual = GetEnvironmentFlag(L"DX12_PHYSICS_CHARACTER_VIRTUAL", gSettings.physicsBackend == PhysicsBackendPreference::Jolt);
	gSettings.physicsCharacterInnerBody = GetEnvironmentFlag(L"DX12_PHYSICS_CHARACTER_INNER_BODY", true);
	gSettings.playerMaxSlopeDeg = ClampFinite(GetEnvironmentFloat(L"DX12_PLAYER_MAX_SLOPE_DEG", 50.0f), 50.0f, 0.0f, 89.0f);
	gSettings.playerPushStrength = ClampFinite(GetEnvironmentFloat(L"DX12_PLAYER_PUSH_STRENGTH", 600.0f), 600.0f, 0.0f, 5000.0f);
	gSettings.showAdvancedDebugUi = GetEnvironmentFlag(L"DX12_IMGUI_ADVANCED", false);
	gSettings.showStartupOnlySettings = GetEnvironmentFlag(L"DX12_IMGUI_STARTUP_SETTINGS", false);
	gSettings.stutterLog = GetEnvironmentFlag(L"DX12_STUTTER_LOG", true);
	gSettings.longRunDiag = GetEnvironmentFlag(L"DX12_LONG_RUN_DIAG", gSettings.perfFrameLog);
	gSettings.longRunDiagIntervalSeconds = ClampFinite(GetEnvironmentFloat(L"DX12_LONG_RUN_DIAG_INTERVAL_SECONDS", 10.0f), 10.0f, 1.0f, 300.0f);
	gSettings.longRunVerboseSnapshot = GetEnvironmentFlag(L"DX12_LONG_RUN_VERBOSE_SNAPSHOT", false);
	gSettings.stutterFrameThresholdMs = ClampFinite(GetEnvironmentFloat(L"DX12_STUTTER_FRAME_MS", 80.0f), 80.0f, 8.0f, 5000.0f);
	gSettings.stutterCooldownSeconds = ClampFinite(GetEnvironmentFloat(L"DX12_STUTTER_COOLDOWN_SECONDS", 5.0f), 5.0f, 0.0f, 60.0f);
	gSettings.stutterVerboseSnapshot = GetEnvironmentFlag(L"DX12_STUTTER_VERBOSE_SNAPSHOT", true);
	gSettings.messagePumpBudgetMs = ClampFinite(GetEnvironmentFloat(L"DX12_MESSAGE_PUMP_BUDGET_MS", 2.0f), 2.0f, 0.0f, 16.0f);
	gSettings.messagePumpMaxMessages = (std::max)(1, (std::min)(GetEnvironmentInt(L"DX12_MESSAGE_PUMP_MAX_MESSAGES", 64), 1024));
}

DebugRuntimeSettings& GetDebugRuntimeSettings() {
	InitializeDebugRuntimeSettingsFromEnvironment();
	return gSettings;
}

bool DebugSetting_RenderStateCache() {
	return GetDebugRuntimeSettings().renderStateCache;
}

bool DebugSetting_ProfileMode() {
	return GetDebugRuntimeSettings().profileMode;
}

bool DebugSetting_ProfileConsoleLog() {
	return GetDebugRuntimeSettings().profileConsoleLog;
}

bool DebugSetting_PerfTitle() {
	return GetDebugRuntimeSettings().perfTitle;
}

bool DebugSetting_PerfFrameLog() {
	return GetDebugRuntimeSettings().perfFrameLog;
}

bool DebugSetting_PerfLogEveryFrame() {
	return GetDebugRuntimeSettings().perfLogEveryFrame;
}

bool DebugSetting_PerfFrameBreakdown() {
	return GetDebugRuntimeSettings().perfFrameBreakdown;
}

float DebugSetting_PerfIntervalSeconds() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.perfIntervalSeconds = ClampFinite(settings.perfIntervalSeconds, 1.0f, 0.1f, 60.0f);
	return settings.perfIntervalSeconds;
}

bool DebugSetting_PerfRenderBreakdown() {
	return GetDebugRuntimeSettings().perfRenderBreakdown;
}

bool DebugSetting_PerfPassLog() {
	return GetDebugRuntimeSettings().perfPassLog;
}

float DebugSetting_FrameCapFps() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.frameCapFps = ClampFinite(settings.frameCapFps, 200.0f, 0.0f, 1000.0f);
	return settings.frameCapFps;
}

bool DebugSetting_EcsLog() {
	return GetDebugRuntimeSettings().ecsLog;
}

bool DebugSetting_GltfBatchAudit() {
	return GetDebugRuntimeSettings().gltfBatchAudit;
}

bool DebugSetting_GltfPaletteInstancing() {
	return GetDebugRuntimeSettings().gltfPaletteInstancing;
}

bool DebugSetting_GltfPaletteInstancedAlpha() {
	return GetDebugRuntimeSettings().gltfPaletteInstancedAlpha;
}

bool DebugSetting_GltfPaletteInstancingLog() {
	return GetDebugRuntimeSettings().gltfPaletteInstancingLog;
}

bool DebugSetting_GltfAlphaLod() {
	return GetDebugRuntimeSettings().gltfAlphaLod;
}

float DebugSetting_GltfAlphaLodDistance() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.gltfAlphaLodDistance = ClampFinite(settings.gltfAlphaLodDistance, 28.0f, 0.0f, 1000.0f);
	return settings.gltfAlphaLodDistance;
}

bool DebugSetting_GltfShadowPaletteCache() {
	return GetDebugRuntimeSettings().gltfShadowPaletteCache;
}

bool DebugSetting_GltfMaterialBindCache() {
	return GetDebugRuntimeSettings().gltfMaterialBindCache;
}

bool DebugSetting_AnimationDeltaSmoothing() {
	return GetDebugRuntimeSettings().animationDeltaSmoothing;
}

float DebugSetting_AnimationPoseCacheFps() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.animationPoseCacheFps = ClampFinite(settings.animationPoseCacheFps, 60.0f, 0.0f, 240.0f);
	return settings.animationPoseCacheFps;
}

float DebugSetting_AnimationMaxDeltaSeconds() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.animationMaxDeltaSeconds = ClampFinite(settings.animationMaxDeltaSeconds, 0.05f, 0.001f, 0.5f);
	return settings.animationMaxDeltaSeconds;
}

float DebugSetting_AnimationDeltaDamping() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.animationDeltaDamping = ClampFinite(settings.animationDeltaDamping, 18.0f, 0.0f, 120.0f);
	return settings.animationDeltaDamping;
}

bool DebugSetting_AnimationStateLog() {
	return GetDebugRuntimeSettings().animationStateLog;
}

bool DebugSetting_RootMotion() {
	return GetDebugRuntimeSettings().rootMotion;
}

bool DebugSetting_RootMotionRemoveFromPose() {
	return GetDebugRuntimeSettings().rootMotionRemoveFromPose;
}

bool DebugSetting_RootMotionLockY() {
	return GetDebugRuntimeSettings().rootMotionLockY;
}

float DebugSetting_RootMotionScale() {
	return GetDebugRuntimeSettings().rootMotionScale;
}

float DebugSetting_RootMotionMinDistance() {
	return GetDebugRuntimeSettings().rootMotionMinDistance;
}

bool DebugSetting_GltfClothSecondaryMotion() {
	return GetDebugRuntimeSettings().gltfClothSecondaryMotion;
}

float DebugSetting_GltfClothSecondaryStrength() {
	return GetDebugRuntimeSettings().gltfClothSecondaryStrength;
}

float DebugSetting_GltfClothSecondaryVelocityInfluence() {
	return GetDebugRuntimeSettings().gltfClothSecondaryVelocityInfluence;
}

float DebugSetting_GltfClothSecondarySwayInfluence() {
	return GetDebugRuntimeSettings().gltfClothSecondarySwayInfluence;
}

float DebugSetting_GltfClothSecondaryMaxAngle() {
	return GetDebugRuntimeSettings().gltfClothSecondaryMaxAngle;
}

bool DebugSetting_IkEnabled() {
	return GetDebugRuntimeSettings().ikEnabled;
}

bool DebugSetting_IkLog() {
	return GetDebugRuntimeSettings().ikLog;
}

bool DebugSetting_IkManualManipulator() {
	return GetDebugRuntimeSettings().ikManualManipulator;
}

bool DebugSetting_IkManualAffectsAllGltf() {
	return GetDebugRuntimeSettings().ikManualAffectsAllGltf;
}

bool DebugSetting_GameplayPromptOverlay() {
	return GetDebugRuntimeSettings().gameplayPromptOverlay;
}

bool DebugSetting_GameplayHud() {
	return GetDebugRuntimeSettings().gameplayHud;
}

bool DebugSetting_CubeRigV1GameplayPanel() {
	return GetDebugRuntimeSettings().cubeRigV1GameplayPanel;
}

int DebugSetting_CubeRigV1PoseMode() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.cubeRigV1PoseMode = (std::max)(0, (std::min)(settings.cubeRigV1PoseMode, 2));
	return settings.cubeRigV1PoseMode;
}

bool DebugSetting_CubeRigV1Dump() {
	return GetDebugRuntimeSettings().cubeRigV1Dump;
}

bool DebugSetting_RouteGuideVfx() {
	return GetDebugRuntimeSettings().routeGuideVfx;
}

bool DebugSetting_EffectsEnabled() {
	return GetDebugRuntimeSettings().effectsEnabled;
}

bool DebugSetting_EffectsDebug() {
	return GetDebugRuntimeSettings().effectsDebug;
}

bool DebugSetting_EffectsRouteGuide() {
	return GetDebugRuntimeSettings().effectsRouteGuide;
}

bool DebugSetting_EffectsHitSparks() {
	return GetDebugRuntimeSettings().effectsHitSparks;
}

bool DebugSetting_EffectsAttackTrails() {
	return GetDebugRuntimeSettings().effectsAttackTrails;
}

bool DebugSetting_EffectsDodgeDust() {
	return GetDebugRuntimeSettings().effectsDodgeDust;
}

bool DebugSetting_EffectsLockOnMarker() {
	return GetDebugRuntimeSettings().effectsLockOnMarker;
}

bool DebugSetting_EffectsEnemyTelegraph() {
	return GetDebugRuntimeSettings().effectsEnemyTelegraph;
}

bool DebugSetting_EffectsEncounterPulse() {
	return GetDebugRuntimeSettings().effectsEncounterPulse;
}

int DebugSetting_EffectsMaxParticles() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.effectsMaxParticles = (std::max)(128, (std::min)(settings.effectsMaxParticles, 131072));
	return settings.effectsMaxParticles;
}

bool DebugSetting_DebugDrawEnabled() {
	return GetDebugRuntimeSettings().debugDrawEnabled;
}

bool DebugSetting_DebugDrawDepth() {
	return GetDebugRuntimeSettings().debugDrawDepth;
}

bool DebugSetting_DebugDrawXRay() {
	return GetDebugRuntimeSettings().debugDrawXRay;
}

bool DebugSetting_PrimitiveRenderer() {
	return GetDebugRuntimeSettings().primitiveRenderer;
}

bool DebugSetting_GameplayPrimitiveProps() {
	return GetDebugRuntimeSettings().gameplayPrimitiveProps;
}

bool DebugSetting_PrimitiveDebugLog() {
	return GetDebugRuntimeSettings().primitiveDebugLog;
}

bool DebugSetting_PrimitiveInstancing() {
	return GetDebugRuntimeSettings().primitiveInstancing;
}

bool DebugSetting_Terrain() {
	return GetDebugRuntimeSettings().terrain;
}

bool DebugSetting_TerrainCollision() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	return settings.terrain && settings.terrainCollision;
}

bool DebugSetting_TerrainDebugLog() {
	return GetDebugRuntimeSettings().terrainDebugLog;
}

bool DebugSetting_TerrainLod() {
	return GetDebugRuntimeSettings().terrainLod;
}

bool DebugSetting_TerrainChunkCulling() {
	return GetDebugRuntimeSettings().terrainChunkCulling;
}

bool DebugSetting_TerrainChunkDebug() {
	return GetDebugRuntimeSettings().terrainChunkDebug;
}

bool DebugSetting_TerrainTextures() {
	return GetDebugRuntimeSettings().terrainTextures;
}

bool DebugSetting_TerrainGpuMips() {
	return GetDebugRuntimeSettings().terrainGpuMips;
}

bool DebugSetting_TerrainParallax() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	return settings.terrain && settings.terrainTextures && settings.terrainParallax;
}

float DebugSetting_TerrainParallaxStrength() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.terrainParallaxStrength = ClampFinite(settings.terrainParallaxStrength, 1.0f, 0.0f, 3.0f);
	return settings.terrainParallaxStrength;
}

float DebugSetting_TerrainParallaxDistance() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.terrainParallaxDistance = ClampFinite(settings.terrainParallaxDistance, 45.0f, 1.0f, 240.0f);
	return settings.terrainParallaxDistance;
}

int DebugSetting_TerrainParallaxMinSteps() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.terrainParallaxMinSteps = (std::max)(1, (std::min)(settings.terrainParallaxMinSteps, 32));
	return settings.terrainParallaxMinSteps;
}

int DebugSetting_TerrainParallaxMaxSteps() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.terrainParallaxMaxSteps = (std::max)(DebugSetting_TerrainParallaxMinSteps(), (std::min)(settings.terrainParallaxMaxSteps, 64));
	return settings.terrainParallaxMaxSteps;
}

bool DebugSetting_Shadows() {
	return GetDebugRuntimeSettings().shadows;
}

int DebugSetting_ShadowResolution() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowResolution = (std::max)(512, (std::min)(settings.shadowResolution, 8192));
	return settings.shadowResolution;
}

int DebugSetting_ShadowCascades() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowCascades = (std::max)(1, (std::min)(settings.shadowCascades, 4));
	return settings.shadowCascades;
}

bool DebugSetting_ShadowPcf() {
	return GetDebugRuntimeSettings().shadowPcf;
}

bool DebugSetting_ShadowDebug() {
	return GetDebugRuntimeSettings().shadowDebug;
}

bool DebugSetting_ShadowViewer() {
	return GetDebugRuntimeSettings().shadowViewer;
}

int DebugSetting_ShadowViewerCascade() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowViewerCascade = (std::max)(0, (std::min)(settings.shadowViewerCascade, 3));
	return settings.shadowViewerCascade;
}

float DebugSetting_ShadowViewerContrast() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowViewerContrast = ClampFinite(settings.shadowViewerContrast, 8.0f, 0.1f, 64.0f);
	return settings.shadowViewerContrast;
}

bool DebugSetting_ShadowFreeze() {
	return GetDebugRuntimeSettings().shadowFreeze;
}

bool DebugSetting_ShadowTerrain() {
	return GetDebugRuntimeSettings().shadowTerrain;
}

bool DebugSetting_ShadowTerrainCast() {
	return GetDebugRuntimeSettings().shadowTerrainCast;
}

bool DebugSetting_ShadowFoliage() {
	return GetDebugRuntimeSettings().shadowFoliage;
}

int DebugSetting_ShadowFoliageCascadeLimit() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowFoliageCascadeLimit = (std::max)(0, (std::min)(settings.shadowFoliageCascadeLimit, 4));
	return settings.shadowFoliageCascadeLimit;
}

bool DebugSetting_ShadowTerrainCulling() {
	return GetDebugRuntimeSettings().shadowTerrainCulling;
}

bool DebugSetting_ShadowTerrainLod() {
	return GetDebugRuntimeSettings().shadowTerrainLod;
}

bool DebugSetting_ShadowSkinned() {
	return GetDebugRuntimeSettings().shadowSkinned;
}

bool DebugSetting_ShadowGltfAlphaCasters() {
	return GetDebugRuntimeSettings().shadowGltfAlphaCasters;
}

bool DebugSetting_ShadowCasterCulling() {
	return GetDebugRuntimeSettings().shadowCasterCulling;
}

bool DebugSetting_ShadowCascadeDecimation() {
	return GetDebugRuntimeSettings().shadowCascadeDecimation;
}

int DebugSetting_ShadowCascadeInterval1() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowCascadeInterval1 = (std::max)(1, (std::min)(settings.shadowCascadeInterval1, 16));
	return settings.shadowCascadeInterval1;
}

int DebugSetting_ShadowCascadeInterval2() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowCascadeInterval2 = (std::max)(1, (std::min)(settings.shadowCascadeInterval2, 16));
	return settings.shadowCascadeInterval2;
}

int DebugSetting_ShadowCascadeInterval3() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowCascadeInterval3 = (std::max)(1, (std::min)(settings.shadowCascadeInterval3, 16));
	return settings.shadowCascadeInterval3;
}

int DebugSetting_ShadowSkinnedCascadeLimit() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowSkinnedCascadeLimit = (std::max)(0, (std::min)(settings.shadowSkinnedCascadeLimit, 4));
	return settings.shadowSkinnedCascadeLimit;
}

float DebugSetting_ShadowDistance() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowDistance = ClampFinite(settings.shadowDistance, 160.0f, 8.0f, 1000.0f);
	return settings.shadowDistance;
}

float DebugSetting_ShadowLightDirX() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowLightDirX = ClampFinite(settings.shadowLightDirX, 0.378f, -1.0f, 1.0f);
	return settings.shadowLightDirX;
}

float DebugSetting_ShadowLightDirY() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowLightDirY = ClampFinite(settings.shadowLightDirY, 0.895f, 0.05f, 1.0f);
	return settings.shadowLightDirY;
}

float DebugSetting_ShadowLightDirZ() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowLightDirZ = ClampFinite(settings.shadowLightDirZ, -0.239f, -1.0f, 1.0f);
	return settings.shadowLightDirZ;
}

int DebugSetting_ShadowDepthBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowDepthBias = (std::max)(0, (std::min)(settings.shadowDepthBias, 100000));
	return settings.shadowDepthBias;
}

float DebugSetting_ShadowSlopeScaledDepthBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowSlopeScaledDepthBias = ClampFinite(settings.shadowSlopeScaledDepthBias, 0.8f, 0.0f, 16.0f);
	return settings.shadowSlopeScaledDepthBias;
}

float DebugSetting_ShadowReceiverDepthBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowReceiverDepthBias = ClampFinite(settings.shadowReceiverDepthBias, 0.0006f, 0.0f, 0.05f);
	return settings.shadowReceiverDepthBias;
}

int DebugSetting_ShadowTerrainDepthBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowTerrainDepthBias = (std::max)(0, (std::min)(settings.shadowTerrainDepthBias, 100000));
	return settings.shadowTerrainDepthBias;
}

float DebugSetting_ShadowTerrainSlopeScaledDepthBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowTerrainSlopeScaledDepthBias = ClampFinite(settings.shadowTerrainSlopeScaledDepthBias, 0.35f, 0.0f, 16.0f);
	return settings.shadowTerrainSlopeScaledDepthBias;
}

float DebugSetting_ShadowTerrainReceiverBiasScale() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowTerrainReceiverBiasScale = ClampFinite(settings.shadowTerrainReceiverBiasScale, 1.8f, 0.25f, 16.0f);
	return settings.shadowTerrainReceiverBiasScale;
}

float DebugSetting_ShadowTerrainNormalBias() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowTerrainNormalBias = ClampFinite(settings.shadowTerrainNormalBias, 0.028f, 0.0f, 0.25f);
	return settings.shadowTerrainNormalBias;
}

float DebugSetting_ShadowStrength() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.shadowStrength = ClampFinite(settings.shadowStrength, 0.85f, 0.0f, 1.0f);
	return settings.shadowStrength;
}

bool DebugSetting_PhysicsDebugLog() {
	return GetDebugRuntimeSettings().physicsDebugLog;
}

bool DebugSetting_PhysicsTestZoo() {
	return GetDebugRuntimeSettings().physicsTestZoo;
}

bool DebugSetting_PhysicsJoltStub() {
	return DebugSetting_PhysicsBackendPreference() != PhysicsBackendPreference::KinematicFallback;
}

PhysicsBackendPreference DebugSetting_PhysicsBackendPreference() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	if (settings.physicsJoltStub && settings.physicsBackend == PhysicsBackendPreference::KinematicFallback) {
		settings.physicsBackend = PhysicsBackendPreference::JoltStub;
	}
	settings.physicsJoltStub = settings.physicsBackend != PhysicsBackendPreference::KinematicFallback;
	return settings.physicsBackend;
}

bool DebugSetting_PhysicsFixedStep() {
	return GetDebugRuntimeSettings().physicsFixedStep;
}

float DebugSetting_PhysicsFixedHz() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.physicsFixedHz = ClampFinite(settings.physicsFixedHz, 60.0f, 10.0f, 240.0f);
	return settings.physicsFixedHz;
}

int DebugSetting_PhysicsMaxSubsteps() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.physicsMaxSubsteps = (std::max)(1, (std::min)(settings.physicsMaxSubsteps, 16));
	return settings.physicsMaxSubsteps;
}

float DebugSetting_PhysicsMaxAccumulatedSeconds() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.physicsMaxAccumulatedSeconds = ClampFinite(settings.physicsMaxAccumulatedSeconds, 0.25f, 0.02f, 2.0f);
	return settings.physicsMaxAccumulatedSeconds;
}

bool DebugSetting_PhysicsRenderInterpolation() {
	return GetDebugRuntimeSettings().physicsRenderInterpolation;
}

bool DebugSetting_PhysicsCharacterVirtual() {
	return GetDebugRuntimeSettings().physicsCharacterVirtual;
}

bool DebugSetting_PhysicsCharacterInnerBody() {
	return GetDebugRuntimeSettings().physicsCharacterInnerBody;
}

float DebugSetting_PlayerMaxSlopeDeg() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.playerMaxSlopeDeg = ClampFinite(settings.playerMaxSlopeDeg, 50.0f, 0.0f, 89.0f);
	return settings.playerMaxSlopeDeg;
}

float DebugSetting_PlayerPushStrength() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.playerPushStrength = ClampFinite(settings.playerPushStrength, 600.0f, 0.0f, 5000.0f);
	return settings.playerPushStrength;
}

bool DebugSetting_StutterLog() {
	return GetDebugRuntimeSettings().stutterLog;
}

bool DebugSetting_LongRunDiag() {
	return GetDebugRuntimeSettings().longRunDiag;
}

float DebugSetting_LongRunDiagIntervalSeconds() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.longRunDiagIntervalSeconds = ClampFinite(settings.longRunDiagIntervalSeconds, 10.0f, 1.0f, 300.0f);
	return settings.longRunDiagIntervalSeconds;
}

bool DebugSetting_LongRunVerboseSnapshot() {
	return GetDebugRuntimeSettings().longRunVerboseSnapshot;
}

float DebugSetting_StutterFrameThresholdMs() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.stutterFrameThresholdMs = ClampFinite(settings.stutterFrameThresholdMs, 80.0f, 8.0f, 5000.0f);
	return settings.stutterFrameThresholdMs;
}

float DebugSetting_StutterCooldownSeconds() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.stutterCooldownSeconds = ClampFinite(settings.stutterCooldownSeconds, 5.0f, 0.0f, 60.0f);
	return settings.stutterCooldownSeconds;
}

bool DebugSetting_StutterVerboseSnapshot() {
	return GetDebugRuntimeSettings().stutterVerboseSnapshot;
}

float DebugSetting_MessagePumpBudgetMs() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.messagePumpBudgetMs = ClampFinite(settings.messagePumpBudgetMs, 2.0f, 0.0f, 16.0f);
	return settings.messagePumpBudgetMs;
}

int DebugSetting_MessagePumpMaxMessages() {
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	settings.messagePumpMaxMessages = (std::max)(1, (std::min)(settings.messagePumpMaxMessages, 1024));
	return settings.messagePumpMaxMessages;
}

bool DebugSetting_SSAOEnabled() {
	return GetDebugRuntimeSettings().ssaoEnabled;
}
bool DebugSetting_SSAOHalfRes() {
	return false;
}
bool DebugSetting_SSAOUseNormalBuffer() {
	return GetDebugRuntimeSettings().ssaoUseNormalBuffer;
}
float DebugSetting_SSAORadius() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoRadius = ClampFinite(s.ssaoRadius, 2.0f, 0.05f, 32.0f);
	return s.ssaoRadius;
}
float DebugSetting_SSAOIntensity() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoIntensity = ClampFinite(s.ssaoIntensity, 0.95f, 0.0f, 4.0f);
	return s.ssaoIntensity;
}
float DebugSetting_SSAOPower() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoPower = ClampFinite(s.ssaoPower, 1.5f, 0.5f, 6.0f);
	return s.ssaoPower;
}
float DebugSetting_SSAOThickness() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoThickness = ClampFinite(s.ssaoThickness, 0.2f, 0.01f, 1.0f);
	return s.ssaoThickness;
}
float DebugSetting_SSAOMinAO() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoMinAO = ClampFinite(s.ssaoMinAO, 0.25f, 0.0f, 0.95f);
	return s.ssaoMinAO;
}
int DebugSetting_SSAODebug() {
	int v = GetDebugRuntimeSettings().ssaoDebug;
	return (std::max)(0, (std::min)(v, 5));
}
int DebugSetting_SSAODebugOverride() {
	int v = GetDebugRuntimeSettings().ssaoDebugOverride;
	return (std::max)(0, (std::min)(v, 4));
}

float DebugSetting_SSAODepthDebugRange() {
	DebugRuntimeSettings& s = GetDebugRuntimeSettings();
	s.ssaoDepthDebugRange = ClampFinite(s.ssaoDepthDebugRange, 64.0f, 0.25f, 4096.0f);
	return s.ssaoDepthDebugRange;
}
