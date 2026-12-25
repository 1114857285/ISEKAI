/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#include "EcsSystems.h"
#include "AiNativeTestWorldPolicy.h"
#include "LegionNativePoseWitness.h"
#include <stdexcept>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

namespace {
	struct EcsStressChoice {
		bool gltf = false;
		RenderAssetHandle asset = {};
		int archetype = 0;
		const char* name = nullptr;
		int weight = 1;
		float unitScale = 1.0f;
	};

	float StressRand01(uint32_t& state) {
		state = state * 1664525u + 1013904223u;
		return static_cast<float>((state >> 8) & 0x00ffffffu) / static_cast<float>(0x01000000u);
	}

	EcsStressSpawnDesc BuildStressSpawnDesc(
		const EcsStressTestConfig& config,
		const EcsStressChoice& choice,
		uint32_t serial,
		uint32_t& rngState) {
		const int columns = (std::max)(1, config.gridColumns);
		const int col = static_cast<int>(serial % static_cast<uint32_t>(columns));
		const int row = static_cast<int>((serial / static_cast<uint32_t>(columns)) % static_cast<uint32_t>(columns));
		const int layer = static_cast<int>(serial / static_cast<uint32_t>(columns * columns));
		const float x = (static_cast<float>(col) - static_cast<float>(columns - 1) * 0.5f) * config.gridSpacing;
		const float z = static_cast<float>(row) * config.gridSpacing + static_cast<float>(layer) * config.gridSpacing * 0.75f;
		const float phase = StressRand01(rngState) * 6.2831853f;
		const float lifetimeRange = (std::max)(0.0f, config.lifetimeMax - config.lifetimeMin);
		const float lifetime = config.lifetimeMin + StressRand01(rngState) * lifetimeRange;
		const float axisSign = (serial & 1u) ? -1.0f : 1.0f;
		const float speedScale = 0.75f + StressRand01(rngState) * 0.5f;
		EcsStressSpawnDesc desc = {};
		desc.debugName = choice.name;
		desc.serial = serial;
		desc.archetype = choice.archetype;
		desc.gltf = choice.gltf;
		desc.gltfAsset = choice.asset;
		desc.origin = { x, 0.0f, z };
		desc.axis = { axisSign, 0.0f, 0.25f * -axisSign };
		const float scale = choice.gltf ? (config.gltfScale * choice.unitScale) : config.staticScale;
		desc.scale = { scale, scale, scale };
		desc.amplitude = config.amplitude;
		desc.speed = config.speed * speedScale;
		desc.phase = phase;
		desc.yawSpeed = config.yawSpeed * axisSign;
		desc.lifetime = lifetime;
		if (choice.gltf && config.animationBucketCount > 0) {
			const int bucketCount = (std::max)(1, config.animationBucketCount);
			const int bucketIndex = static_cast<int>(serial % static_cast<uint32_t>(bucketCount));
			desc.animationTime = (static_cast<float>(bucketIndex) / static_cast<float>(bucketCount)) * 6.2831853f;
		}
		else {
			desc.animationTime = phase;
		}
		if (choice.gltf && config.animationSpeedBucketCount > 0) {
			const int speedBucketCount = (std::max)(1, config.animationSpeedBucketCount);
			const int speedBucketIndex = static_cast<int>(serial % static_cast<uint32_t>(speedBucketCount));
			const float t = speedBucketCount == 1
				? 0.5f
				: static_cast<float>(speedBucketIndex) / static_cast<float>(speedBucketCount - 1);
			desc.animationSpeed = 0.85f + t * 0.3f;
		}
		else {
			desc.animationSpeed = 0.85f + StressRand01(rngState) * 0.3f;
		}
		return desc;
	}

	void EcsInputCameraSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateCameraControllers(context.deltaTime, context.input, context.camera);
	}

	void EcsAnimationSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateAnimationPlayers(context.deltaTime);
	}

	void EcsAnimationStateSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateAnimationStates(context.deltaTime);
	}

	void EcsVoxelRigAnimationSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateVoxelRigAnimations(context.deltaTime);
	}

	void EcsAnimationIkSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateCharacterIk(context.deltaTime, context.camera, context.physicsWorld, context.enableLog);
	}

	void EcsPhysicsBoundarySystem(EcsWorld& world, const EcsFrameContext&, EcsCommandBuffer&) {
		world.BeginPhysicsEventFrame();
		world.BeginGameplayEventFrame();
	}

	void EcsClosureDemoSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateClosureDemo(context.deltaTime);
	}

	void EcsThirdPersonPlayerSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateCharacterControllers(context.deltaTime, context.input, context.camera, context.physicsWorld, &context.rootMotion);
	}

	void EcsPlayerCombatActionSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		if (context.physicsWorld && context.deltaTime > 0.0f) world.BeginCharacterBodyStep();
		world.UpdatePlayerCombatActions(context.deltaTime, context.input, context.camera, context.enableLog, context.physicsWorld);
	}

	void EcsCombatLockOnSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateCombatLockOn(context.deltaTime, context.input, context.enableLog);
	}

	void EcsAmbientNpcSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateAmbientNpcs(context.deltaTime);
		// Ambient logic produces locomotion intent; the shared physics layer owns
		// gravity, Ground contact and wall-safe capsule movement.
		world.UpdatePassiveCharacterGrounding(context.deltaTime, context.physicsWorld);
	}

	void EcsSimpleEnemyCombatSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		if (context.deltaTime > 0.0f && context.input && context.input->weaponInputAvailable &&
			context.input->companionFollowupPressed && !context.input->debugCameraActive &&
			!context.input->aiInputIntentActive && !context.input->aiActionIntentActive)
			world.RequestNiaFollowup();
		auto* witness = LegionNativePoseWitness::For(world);
		if (witness) witness->SetPhase("enemy_combat_before_body");
		world.UpdateSimpleEnemyCombat(context.deltaTime, context.physicsWorld, context.enableLog);
		if (witness) {
			witness->Inspect(world, "enemy_combat_before_body");
			witness->SetPhase("character_body");
		}
		if (context.physicsWorld && context.deltaTime > 0.0f) world.ResolveCharacterBodyStep(*context.physicsWorld);
		if (witness) witness->Inspect(world, "character_body");
	}

	void EcsCombatHitboxSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		auto* witness = LegionNativePoseWitness::For(world);
		if (witness) witness->SetPhase("combat_hitboxes");
		world.UpdateCombatHitboxes(context.deltaTime, context.physicsWorld, context.enableLog);
		if (witness) {
			witness->Inspect(world, "combat_hitboxes");
			witness->SetPhase("combat_projectiles");
		}
		world.UpdateCombatProjectiles(context.deltaTime, context.physicsWorld, context.enableLog,
			context.projectilePhaseNativePlayer);
		if (witness) witness->Inspect(world, "combat_projectiles");
	}

	void EcsGameplayEncounterSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateGameplayEncounters(context.deltaTime, context.enableLog);
	}

	void EcsOpenFieldHuntSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateOpenFieldHunt(context.deltaTime, context.enableLog);
	}

	void EcsRouteProgressionSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateRouteProgression(context.deltaTime, context.enableLog);
	}

	void EcsLevelFlowSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateLevelFlow(context.deltaTime, context.enableLog);
	}

	void EcsCombatFeedbackSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateCombatFeedback(context.deltaTime, context.combatFeedbackSettings);
	}

	void EcsRagdollSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateRagdolls(context.deltaTime, context.physicsWorld, context.enableLog);
	}

	void EcsGameplayTriggerSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateGameplayTriggers(context.deltaTime, context.physicsWorld, context.enableLog);
	}

	void EcsAbilityCooldownSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateAbilityCooldowns(context.deltaTime);
	}

	void EcsInteractionQuerySystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateInteractionQueries(context.deltaTime, context.input, context.camera, context.physicsWorld, context.enableLog);
	}

	void EcsInteractionActivationSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer& commandBuffer) {
		world.ActivateInteractions(context.deltaTime, context.input, commandBuffer, context.enableLog);
	}

	void EcsThirdPersonCameraSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateThirdPersonCameras(context.deltaTime, context.input, context.camera, context.physicsWorld, context.enableLog);
	}

	void EcsStressTestSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer& commandBuffer) {
		const EcsStressTestConfig* config = context.stressTest;
		if (!config || !config->enabled || config->targetCount <= 0) {
			return;
		}

		std::vector<EcsEntity> expiredEntities;
		world.UpdateStressAgents(context.deltaTime, expiredEntities);
		for (const EcsEntity& entity : expiredEntities) {
			commandBuffer.DestroyEntity(entity);
		}

		EcsStressChoice choices[3] = {};
		int choiceCount = 0;
		if (config->enableGirl && config->girlAsset.IsValid()) {
			choices[choiceCount++] = { true, config->girlAsset, 0, "Stress.Girl", (std::max)(1, config->girlWeight), config->girlUnitScale };
		}
		if (config->enableMordred && config->mordredAsset.IsValid()) {
			choices[choiceCount++] = { true, config->mordredAsset, 1, "Stress.Mordred", (std::max)(1, config->mordredWeight), config->mordredUnitScale };
		}
		if (config->enableStaticPbr) {
			choices[choiceCount++] = { false, {}, 2, "Stress.DamagedHelmet", (std::max)(1, config->staticWeight), 1.0f };
		}
		if (choiceCount == 0) {
			return;
		}
		int totalWeight = 0;
		for (int choiceIndex = 0; choiceIndex < choiceCount; ++choiceIndex) {
			totalWeight += choices[choiceIndex].weight;
		}

		static uint32_t sNextSerial = 0;
		static uint32_t sRngState = 1;
		static bool sSeeded = false;
		static bool sLogged = false;
		if (!sSeeded) {
			sRngState = config->seed == 0 ? 1u : config->seed;
			sSeeded = true;
		}

		const size_t liveAfterQueuedDestroy = world.GetStressAgentCount() > expiredEntities.size()
			? world.GetStressAgentCount() - expiredEntities.size()
			: 0;
		const int desiredSpawn = config->targetCount - static_cast<int>(liveAfterQueuedDestroy);
		const int spawnCount = (std::max)(0, (std::min)(desiredSpawn, (std::max)(1, config->maxSpawnPerFrame)));
		for (int i = 0; i < spawnCount; ++i) {
			const uint32_t serial = sNextSerial++;
			int weightedIndex = static_cast<int>(serial % static_cast<uint32_t>((std::max)(1, totalWeight)));
			const EcsStressChoice* choice = &choices[0];
			for (int choiceIndex = 0; choiceIndex < choiceCount; ++choiceIndex) {
				if (weightedIndex < choices[choiceIndex].weight) {
					choice = &choices[choiceIndex];
					break;
				}
				weightedIndex -= choices[choiceIndex].weight;
			}
			world.SpawnStressRenderable(BuildStressSpawnDesc(*config, *choice, serial, sRngState));
		}

		if (context.enableLog && !sLogged) {
			printf("[ECS] Stress test active: target=%d spawnPerFrame=%d live=%zu choices(girl=%d mordred=%d static=%d) weights(girl=%d mordred=%d static=%d) animationBuckets=%d speedBuckets=%d spacing=%.2f lifetime=(%.1f,%.1f)\n",
				config->targetCount,
				config->maxSpawnPerFrame,
				world.GetStressAgentCount(),
				config->enableGirl && config->girlAsset.IsValid() ? 1 : 0,
				config->enableMordred && config->mordredAsset.IsValid() ? 1 : 0,
				config->enableStaticPbr ? 1 : 0,
				config->girlWeight,
				config->mordredWeight,
				config->staticWeight,
				config->animationBucketCount,
				config->animationSpeedBucketCount,
				config->gridSpacing,
				config->lifetimeMin,
				config->lifetimeMax);
			sLogged = true;
		}
	}

	void EcsTransformSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateWorldTransforms();
		world.UpdateRenderInterpolation(context.physicsRenderInterpolationAlpha, context.physicsRenderInterpolationEnabled);
	}

	void EcsRepresentationSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		world.UpdateRepresentationVisibility(context.cameraPosition);
	}

	void EcsRenderSubmitSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		if (context.renderScene) {
			world.SubmitRenderScene(*context.renderScene, context.renderSubmitFilter.enabled ? &context.renderSubmitFilter : nullptr);
		}
	}

	void EcsInspectorSystem(EcsWorld& world, const EcsFrameContext& context, EcsCommandBuffer&) {
		static bool sLoggedInspector = false;
		if (context.enableLog && !sLoggedInspector) {
			const std::string text = world.BuildInspectorDebugText();
			printf("%s\n", text.c_str());
			sLoggedInspector = true;
		}
	}
}

const char* EcsSystemPhaseName(EcsSystemPhase phase) {
	switch (phase) {
	case EcsSystemPhase::PreUpdate:
		return "PreUpdate";
	case EcsSystemPhase::Input:
		return "Input";
	case EcsSystemPhase::FixedGameplay:
		return "FixedGameplay";
	case EcsSystemPhase::Gameplay:
		return "Gameplay";
	case EcsSystemPhase::Animation:
		return "Animation";
	case EcsSystemPhase::Transform:
		return "Transform";
	case EcsSystemPhase::RenderSubmit:
		return "RenderSubmit";
	case EcsSystemPhase::PostUpdate:
		return "PostUpdate";
	default:
		return "Unknown";
	}
}

void EcsCommandBuffer::DestroyEntity(EcsEntity entity) {
	Command command = {};
	command.type = Command::Type::DestroyEntity;
	command.entity = entity;
	mCommands.push_back(command);
}

void EcsCommandBuffer::SpawnPrefab(const EcsPrefabDesc& prefab) {
	Command command = {};
	command.type = Command::Type::SpawnPrefab;
	command.prefab = prefab;
	mCommands.push_back(command);
}

void EcsCommandBuffer::Flush(EcsWorld& world) {
	for (const Command& command : mCommands) {
		switch (command.type) {
		case Command::Type::DestroyEntity:
			world.DestroyEntity(command.entity);
			break;
		case Command::Type::SpawnPrefab:
			world.SpawnPrefab(command.prefab);
			break;
		default:
			break;
		}
	}
	mCommands.clear();
}

void EcsCommandBuffer::Clear() {
	mCommands.clear();
}

size_t EcsCommandBuffer::GetPendingCommandCount() const {
	return mCommands.size();
}

void EcsSystemScheduler::Clear() {
	mIsolatedTestWorld = false;
	mSystems.clear();
	mLastProfile.clear();
}

void EcsSystemScheduler::RegisterSystem(EcsSystemPhase phase, const char* name, EcsSystemFn fn) {
	if (mIsolatedTestWorld && !AiNativeTestWorld::AllowsSystem(name)) {
		throw std::logic_error("test_world_forbidden_system");
	}
	if (!fn) {
		return;
	}
	SystemEntry entry = {};
	entry.phase = phase;
	entry.name = name ? name : "UnnamedEcsSystem";
	entry.fn = fn;
	mSystems.push_back(entry);
}

void EcsSystemScheduler::Run(EcsWorld& world, const EcsFrameContext& context) {
	RunRange(world, context, EcsSystemPhase::PreUpdate, static_cast<EcsSystemPhase>(static_cast<int>(EcsSystemPhase::Count) - 1), true);
}

void EcsSystemScheduler::RunRange(EcsWorld& world, const EcsFrameContext& context, EcsSystemPhase firstPhase, EcsSystemPhase lastPhase, bool resetProfile) {
	static bool sLoggedSummary = false;
	const bool shouldLogSummary = context.enableLog && !sLoggedSummary;
	if (shouldLogSummary) {
		printf("[ECS] Scheduler active: systems=%zu entities=%zu gltfRenderables=%zu phases=%d\n",
			mSystems.size(),
			world.GetAliveEntityCount(),
			world.GetGltfRenderableCount(),
			static_cast<int>(EcsSystemPhase::Count));
		printf("[ECS] Renderables: static=%zu gltf=%zu\n",
			world.GetStaticMeshRenderableCount(),
			world.GetGltfRenderableCount());
		for (int phaseIndex = 0; phaseIndex < static_cast<int>(EcsSystemPhase::Count); ++phaseIndex) {
			const EcsSystemPhase phase = static_cast<EcsSystemPhase>(phaseIndex);
			for (const SystemEntry& system : mSystems) {
				if (system.phase == phase) {
					printf("[ECS]   %s -> %s\n", EcsSystemPhaseName(phase), system.name);
				}
			}
		}
		sLoggedSummary = true;
	}

	EcsCommandBuffer commandBuffer;
	if (resetProfile) {
		mLastProfile.clear();
		mLastProfile.reserve(mSystems.size());
	}
	const int firstIndex = (std::max)(0, static_cast<int>(firstPhase));
	const int lastIndex = (std::min)(static_cast<int>(EcsSystemPhase::Count) - 1, static_cast<int>(lastPhase));
	if (firstIndex > lastIndex) {
		return;
	}
	for (int phaseIndex = firstIndex; phaseIndex <= lastIndex; ++phaseIndex) {
		const EcsSystemPhase phase = static_cast<EcsSystemPhase>(phaseIndex);
		for (const SystemEntry& system : mSystems) {
			if (system.phase == phase && system.fn) {
				auto* witness = LegionNativePoseWitness::For(world);
				if (witness) witness->SetPhase(system.name);
				const auto begin = std::chrono::high_resolution_clock::now();
				system.fn(world, context, commandBuffer);
				const auto end = std::chrono::high_resolution_clock::now();
				EcsSystemProfileEntry profile = {};
				profile.phase = phase;
				profile.name = system.name;
				profile.lastMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
				mLastProfile.push_back(profile);
				if (witness) witness->SetPhase(system.name);
				commandBuffer.Flush(world);
				if (witness) {
					witness->Inspect(world, system.name);
					witness->SetPhase(nullptr);
				}
			}
		}
	}
	commandBuffer.Flush(world);
	if (shouldLogSummary) {
		double totalMs = 0.0;
		for (const EcsSystemProfileEntry& entry : mLastProfile) {
			totalMs += entry.lastMilliseconds;
		}
		printf("[ECS] Profile first-frame total=%.3fms systems=%zu\n", totalMs, mLastProfile.size());
	}
}

std::vector<std::string> EcsSystemScheduler::GetRegisteredSystemNames() const {
	std::vector<std::string> result;
	for (const auto& s : mSystems) result.emplace_back(s.name);
	return result;
}

void RegisterAiNativeTestWorldSystems(EcsSystemScheduler& scheduler) {
	scheduler.BeginIsolatedTestWorld();
	scheduler.RegisterSystem(EcsSystemPhase::Input, "InputCameraSystem", EcsInputCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "PhysicsBoundarySystem", EcsPhysicsBoundarySystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "AnimationStateSystem", EcsAnimationStateSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "ThirdPersonPlayerSystem", EcsThirdPersonPlayerSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Animation, "AnimationSystem", EcsAnimationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Animation, "AnimationIkSystem", EcsAnimationIkSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "TransformSystem", EcsTransformSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "ThirdPersonCameraSystem", EcsThirdPersonCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RepresentationSystem", EcsRepresentationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RenderSubmitSystem", EcsRenderSubmitSystem);
}

void RegisterDefaultEcsSystems(EcsSystemScheduler& scheduler) {
	scheduler.RegisterSystem(EcsSystemPhase::Input, "InputCameraSystem", EcsInputCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "PhysicsBoundarySystem", EcsPhysicsBoundarySystem);
	// Lock-on and combat actions publish intent first; character movement is the single consumer.
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatLockOnSystem", EcsCombatLockOnSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "PlayerCombatActionSystem", EcsPlayerCombatActionSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "AnimationStateSystem", EcsAnimationStateSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "ThirdPersonPlayerSystem", EcsThirdPersonPlayerSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "OpenFieldHuntSystem", EcsOpenFieldHuntSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "AmbientNpcSystem", EcsAmbientNpcSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "SimpleEnemyCombatSystem", EcsSimpleEnemyCombatSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatHitboxSystem", EcsCombatHitboxSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "VoxelRigAnimationSystem", EcsVoxelRigAnimationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "GameplayEncounterSystem", EcsGameplayEncounterSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "RouteProgressionSystem", EcsRouteProgressionSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "LevelFlowSystem", EcsLevelFlowSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatFeedbackSystem", EcsCombatFeedbackSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "RagdollSystem", EcsRagdollSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "StressTestSystem", EcsStressTestSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "ClosureDemoSystem", EcsClosureDemoSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "AbilityCooldownSystem", EcsAbilityCooldownSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "GameplayTriggerSystem", EcsGameplayTriggerSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "InteractionQuerySystem", EcsInteractionQuerySystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "InteractionActivationSystem", EcsInteractionActivationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Animation, "AnimationSystem", EcsAnimationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Animation, "AnimationIkSystem", EcsAnimationIkSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "TransformSystem", EcsTransformSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "ThirdPersonCameraSystem", EcsThirdPersonCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RepresentationSystem", EcsRepresentationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RenderSubmitSystem", EcsRenderSubmitSystem);
	scheduler.RegisterSystem(EcsSystemPhase::PostUpdate, "InspectorSystem", EcsInspectorSystem);
}

void RegisterSandboxEcsSystems(EcsSystemScheduler& scheduler) {
	scheduler.RegisterSystem(EcsSystemPhase::Input, "InputCameraSystem", EcsInputCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "PhysicsBoundarySystem", EcsPhysicsBoundarySystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatLockOnSystem", EcsCombatLockOnSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "PlayerCombatActionSystem", EcsPlayerCombatActionSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "ThirdPersonPlayerSystem", EcsThirdPersonPlayerSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "AmbientNpcSystem", EcsAmbientNpcSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "SimpleEnemyCombatSystem", EcsSimpleEnemyCombatSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatHitboxSystem", EcsCombatHitboxSystem);
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "VoxelRigAnimationSystem", EcsVoxelRigAnimationSystem);
	// Sandbox is the shipping Isekai gameplay path as well, so combat lifetime
	// state cannot be omitted here. This advances deathTimer, expires feedback,
	// and lets non-looping death clips reach and hold their final grounded frame.
	scheduler.RegisterSystem(EcsSystemPhase::FixedGameplay, "CombatFeedbackSystem", EcsCombatFeedbackSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "AbilityCooldownSystem", EcsAbilityCooldownSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "GameplayTriggerSystem", EcsGameplayTriggerSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "InteractionQuerySystem", EcsInteractionQuerySystem);
	scheduler.RegisterSystem(EcsSystemPhase::Gameplay, "InteractionActivationSystem", EcsInteractionActivationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "TransformSystem", EcsTransformSystem);
	scheduler.RegisterSystem(EcsSystemPhase::Transform, "ThirdPersonCameraSystem", EcsThirdPersonCameraSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RepresentationSystem", EcsRepresentationSystem);
	scheduler.RegisterSystem(EcsSystemPhase::RenderSubmit, "RenderSubmitSystem", EcsRenderSubmitSystem);
	scheduler.RegisterSystem(EcsSystemPhase::PostUpdate, "InspectorSystem", EcsInspectorSystem);
}
