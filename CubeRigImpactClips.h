#pragma once

#include "CharacterImpactPresentation.h"
#include "CubeRigAnimationSet.h"

namespace isekai::character {

// Only families with suitable authored clips use these presentation bindings.
// A missing direction uses the same weapon's generic reaction, never a headshot.
constexpr const char* AuthoredImpactClip(CubeRigV2AnimationSet set, ImpactSide side) noexcept {
    switch (set) {
    case CubeRigV2AnimationSet::Mage:
    case CubeRigV2AnimationSet::Priest:
    case CubeRigV2AnimationSet::FrostInvoker:
    case CubeRigV2AnimationSet::ReedPriest:
        switch (side) {
        case ImpactSide::Back: return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_small_from_back.cuberigclip";
        case ImpactSide::Left: return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_small_from_left.cuberigclip";
        case ImpactSide::Right: return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_small_from_right.cuberigclip";
        default: return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_small_from_front.cuberigclip";
        }
    case CubeRigV2AnimationSet::HandAxe:
        if (side == ImpactSide::Left)
            return "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_react_large_from_left.cuberigclip";
        if (side == ImpactSide::Right)
            return "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_react_large_from_right.cuberigclip";
        return "Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_react_large_gut.cuberigclip";
    case CubeRigV2AnimationSet::Archer:
        return "Res/Gameplay/CubeRig/Clips/archer/standing_react_small_from_front.cuberigclip";
    default:
        return nullptr;
    }
}

// Source side and fall direction are opposite. Use the baked trajectory,
// not a clip's ordinal or a mesh-space yaw adjustment. Side falls exist only
// for staff here; other families retain their old variant where no take fits.
constexpr const char* AuthoredDefeatClip(CubeRigV2AnimationSet set, ImpactSide side, uint32_t fallbackVariant) noexcept {
    const bool alternate = (fallbackVariant & 1u) != 0u;
    const bool fallBack = side == ImpactSide::Front;
    const bool fallForward = side == ImpactSide::Back;
    switch (set) {
    case CubeRigV2AnimationSet::Mage:
    case CubeRigV2AnimationSet::Priest:
    case CubeRigV2AnimationSet::FrostInvoker:
    case CubeRigV2AnimationSet::ReedPriest:
        if (side == ImpactSide::Left)
            return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_death_right.cuberigclip";
        if (side == ImpactSide::Right)
            return "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_death_left.cuberigclip";
        return fallBack || (!fallForward && alternate)
            ? "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_death_backward.cuberigclip"
            : "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_react_death_forward.cuberigclip";
    case CubeRigV2AnimationSet::HandAxe:
    case CubeRigV2AnimationSet::Husk:
        return "Res/Gameplay/CubeRig/Clips/archer/standing_death_backward_01.cuberigclip";
    case CubeRigV2AnimationSet::Archer:
        return fallBack || (!fallForward && alternate)
            ? "Res/Gameplay/CubeRig/Clips/archer/standing_death_backward_01.cuberigclip"
            : "Res/Gameplay/CubeRig/Clips/archer/standing_death_forward_01.cuberigclip";
    case CubeRigV2AnimationSet::GreatSword:
        return fallForward || (!fallBack && alternate)
            ? "Res/Gameplay/CubeRig/Clips/great_sword/two_handed_sword_death_2.cuberigclip"
            : "Res/Gameplay/CubeRig/Clips/great_sword/two_handed_sword_death.cuberigclip";
    default:
        return (set == CubeRigV2AnimationSet::SwordShield && fallForward) ||
            (!(set == CubeRigV2AnimationSet::SwordShield && (fallForward || fallBack)) && alternate)
            ? "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_death_2.cuberigclip"
            : "Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_death.cuberigclip";
    }
}

} // namespace isekai::character
