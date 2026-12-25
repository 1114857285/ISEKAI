#pragma once

#include "CharacterShieldDefense.h"
#include "CubeRigWeaponReady.h"

#include <optional>

namespace isekai::character {
inline std::optional<float> ReadShieldImpactProgress(const CharacterShieldDefense::State& shield,
	bool raised,bool grounded) {
	const float pulse=shield.contactPulse;
	if (!grounded || !raised || !(shield.maximum>0.f && shield.remaining>0.f) ||
		!(pulse>0.f && pulse<=CharacterShieldDefense::kContactPulseSeconds)) return {};
	return 1.f-pulse/CharacterShieldDefense::kContactPulseSeconds;
}

constexpr WeaponReadyTake ShieldImpactClip(CubeRigV2AnimationSet set) {
	// Start at the original Impact marker. Render a short reaction in the
	// free sword arm, not the shield's shared native defensive pose.
	return set==CubeRigV2AnimationSet::SwordShield ? WeaponReadyTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_impact.cuberigclip",
		23.f/30.f,2.f/30.f,10.f/30.f} : WeaponReadyTake{};
}
}
