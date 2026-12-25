#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "CombatRosterEquipment.h"

// Pure contact policy shared by visible pose selection and combat reach. The
// caller decides whether an action is melee; this does not turn casts or shots
// into sword swings merely because a sword is equipped.
enum class CombatMeleePoseFamily {
	Preserve,
	SwordShield,
	GreatSword
};

inline CombatMeleePoseFamily ResolveCombatMeleePoseFamily(uint32_t equipmentMask) {
	constexpr uint32_t swordFamily = 0x3C00u | 0x1u | 0x100u;
	if ((equipmentMask & 0x10u) != 0u) return CombatMeleePoseFamily::GreatSword;
	if ((equipmentMask & swordFamily) != 0u) return CombatMeleePoseFamily::SwordShield;
	return CombatMeleePoseFamily::Preserve;
}

inline bool HasExplicitCombatWeapon(uint32_t equipmentMask) {
	// Main-hand weapons/foci only. A shield, armour or load frame must not
	// suppress the caller's unarmed/default weapon policy.
	return (equipmentMask & (0x7DFDu | kCombatHandAxe | kCombatBareHusk)) != 0u;
}

inline float ClampCombatContactRange(float authored, float forwardReach, float targetSupport) {
	if (!std::isfinite(authored) || !std::isfinite(forwardReach) || !std::isfinite(targetSupport) ||
		authored <= 0.0f || forwardReach < 0.0f) return 0.0f;
	const float supportedReach = forwardReach + targetSupport - 0.08f;
	if (!std::isfinite(supportedReach)) return 0.0f;
	return (std::min)(authored, (std::max)(0.0f, supportedReach));
}
