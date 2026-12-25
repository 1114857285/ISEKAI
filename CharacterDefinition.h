#pragma once

#include "EcsWorld.h"
#include <cmath>

namespace isekai::character {

// AI_NAV_CHARACTER_DEFINITION: authoring-time combat module. Never retain this
// on an entity: after spawning, the ECS components are the only mutable state.
struct CharacterCombatDefinition {
	EcsCombatFaction faction;
	float maxHealth;
	float maxStamina;
	float staminaRegenPerSecond;

	static DirectX::XMFLOAT3 HumanoidHurtboxCenter() { return { 0.0f, 0.92f, 0.0f }; }
	DirectX::XMFLOAT3 hurtboxCenter = HumanoidHurtboxCenter();
	DirectX::XMFLOAT3 hurtboxHalfExtents = { 0.42f, 0.90f, 0.42f };

	CharacterCombatDefinition(EcsCombatFaction side, float health, float stamina,
		float staminaRegen = EcsCombatStatsComponent{}.staminaRegenPerSecond)
		: faction(side), maxHealth(health), maxStamina(stamina), staminaRegenPerSecond(staminaRegen) {}

	static CharacterCombatDefinition Player() {
		return { EcsCombatFaction::Player, 120.0f, 100.0f, 30.0f };
	}

	bool IsValid() const {
		const bool knownFaction = faction == EcsCombatFaction::Player ||
			faction == EcsCombatFaction::Enemy || faction == EcsCombatFaction::Neutral;
		return knownFaction && std::isfinite(maxHealth) && maxHealth > 0.0f &&
			std::isfinite(maxStamina) && maxStamina > 0.0f &&
			std::isfinite(staminaRegenPerSecond) && staminaRegenPerSecond >= 0.0f &&
			std::isfinite(hurtboxCenter.x) && std::isfinite(hurtboxCenter.y) && std::isfinite(hurtboxCenter.z) &&
			std::isfinite(hurtboxHalfExtents.x) && hurtboxHalfExtents.x > 0.0f &&
			std::isfinite(hurtboxHalfExtents.y) && hurtboxHalfExtents.y > 0.0f &&
			std::isfinite(hurtboxHalfExtents.z) && hurtboxHalfExtents.z > 0.0f;
	}
};

enum class CharacterSpawnParticipation { Active, AwaitingDeployment };

// Spawn-only: never use this to deploy, revive or change controller on a live
// character. Brains, locks, motor, ragdoll and presentation are independent.
inline bool ApplyCharacterCombatDefinition(EcsPrefabNodeDesc& node,
	const CharacterCombatDefinition& definition,
	CharacterSpawnParticipation participation = CharacterSpawnParticipation::Active) {
	if (!definition.IsValid() || (participation != CharacterSpawnParticipation::Active &&
		participation != CharacterSpawnParticipation::AwaitingDeployment)) return false;
	node.hasCombatStats = true;
	node.combatStats.faction = definition.faction;
	node.combatStats.health = node.combatStats.maxHealth = definition.maxHealth;
	node.combatStats.stamina = node.combatStats.maxStamina = definition.maxStamina;
	node.combatStats.staminaRegenPerSecond = definition.staminaRegenPerSecond;
	node.hasCombatActionState = true;
	node.hasHurtbox = true;
	node.hurtbox.localCenter = definition.hurtboxCenter;
	node.hurtbox.halfExtents = definition.hurtboxHalfExtents;
	node.combatStats.alive = true;
	node.combatStats.deployment = participation == CharacterSpawnParticipation::Active
		? EcsCharacterDeployment::Field : EcsCharacterDeployment::Reserve;
	node.combatStats.retainDefeatedFieldBody = participation == CharacterSpawnParticipation::AwaitingDeployment;
	// Local hurtbox policy is independent. The world rejects Reserve even when
	// its authored body is enabled; redeploying must not enable a disabled part.
	return true;
}

} // namespace isekai::character
