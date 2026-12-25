#pragma once

#include "CubeRigDirectionalMotion.h"
#include <cstdint>

namespace isekai::character {

enum class DirectionalClipFamily : uint8_t { SwordShield, GreatSword, Ranged, HandAxe, Magic, Count };

struct DirectionalClipPair {
	const char* walk = nullptr;
	const char* run = nullptr;
};

// Repository-root-relative cooked clips. In CubeRig space +Z is forward and
// +X is right. Classify pairs by the baked Root track, not by source filenames:
// the sword families differ on which numbered walk/run/strafe takes are used.
namespace directional_clips_detail {
	inline constexpr DirectionalClipPair clips[][4] = {
		{ // SwordShield: forward, right, back, left.
			{ "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_run.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_strafe.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_strafe_4.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk_2.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_run_2.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_strafe_2.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_strafe_3.cuberigclip" }
		},
		{ // GreatSword: forward, right, back, left.
			{ "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_walk.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_run_2.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_strafe_2.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_strafe_4.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_walk_2.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_run.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_strafe.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/great_sword/great_sword_strafe_3.cuberigclip" }
		},
		{ // Ranged: forward, right, back, left.
			{ "Res/Gameplay/CubeRig/Clips/archer/standing_walk_forward.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/archer/standing_walk_right.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/archer/standing_run_right.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/archer/standing_walk_back.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/archer/standing_run_back.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Clips/archer/standing_walk_left.cuberigclip",
			  "Res/Gameplay/CubeRig/Clips/archer/standing_run_left.cuberigclip" }
		},
		{ // The axe pack has no lateral run; cadence follows its measured sidestep.
			{ "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_forward.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_run_forward.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_right.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_right.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_back.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_run_back.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_left.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_walk_left.cuberigclip" }
		},
		{
			{ "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_walk_forward.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_run_forward.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_walk_right.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_run_right.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_walk_back.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_run_back.cuberigclip" },
			{ "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_walk_left.cuberigclip",
			  "Res/Gameplay/CubeRig/Library/Clips/magic_locomotion_pack/standing_run_left.cuberigclip" }
		}
	};
} // namespace directional_clips_detail

[[nodiscard]] inline constexpr DirectionalClipPair DirectionalClips(
	DirectionalClipFamily family, TravelDirection direction) {
	static_assert(sizeof(directional_clips_detail::clips) / sizeof(directional_clips_detail::clips[0]) ==
		static_cast<unsigned>(DirectionalClipFamily::Count));
	static_assert(static_cast<unsigned>(TravelDirection::Forward) == 0u &&
		static_cast<unsigned>(TravelDirection::Right) == 1u &&
		static_cast<unsigned>(TravelDirection::Back) == 2u &&
		static_cast<unsigned>(TravelDirection::Left) == 3u &&
		static_cast<unsigned>(TravelDirection::Count) == 4u);
	const auto familyIndex = static_cast<unsigned>(family);
	const auto directionIndex = static_cast<unsigned>(direction);
	return familyIndex < static_cast<unsigned>(DirectionalClipFamily::Count) &&
		directionIndex < static_cast<unsigned>(TravelDirection::Count)
		? directional_clips_detail::clips[familyIndex][directionIndex] : DirectionalClipPair{};
}

} // namespace isekai::character
