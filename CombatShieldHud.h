#pragma once

#include "CharacterShieldDefense.h"

namespace CombatShieldHud {

enum class Stance : std::uint8_t { Hidden, Raised, Lowered, Broken };
struct Readout {
	Stance stance = Stance::Hidden;
	float durability = 0.0f;
	bool hasDurability = false;
	bool recentPlayerBlock = false;
	bool Visible() const { return stance != Stance::Hidden; }
};

inline constexpr float kBlockSparkSeconds = 0.18f;
inline constexpr float kBreakSparkSeconds = 0.28f;
inline constexpr float kCardExtraHeight = 72.0f;

inline Readout Project(const CharacterShieldDefense::State& shield, bool showLockedTarget,
	bool equipped, bool raised, bool recentPlayerContact) {
	if (!showLockedTarget || !equipped) return {};
	Readout result{};
	result.hasDurability = std::isfinite(shield.maximum) &&
		std::isfinite(shield.remaining) && shield.maximum > 0.0f;
	if (result.hasDurability)
		result.durability = std::clamp(shield.remaining / shield.maximum, 0.0f, 1.0f);
	const bool broken = result.hasDurability && CharacterShieldDefense::Broken(shield);
	result.stance = broken ? Stance::Broken : result.hasDurability && raised ? Stance::Raised : Stance::Lowered;
	// After breaking, the persistent explicit state takes priority over a
	// stale "BLOCKED" cue, and doesn't attribute a third party hit to the player.
	result.recentPlayerBlock = result.hasDurability && !broken && recentPlayerContact;
	return result;
}

inline float CardExtension(const Readout& readout) {
	return readout.Visible() ? kCardExtraHeight : 0.0f;
}
}
