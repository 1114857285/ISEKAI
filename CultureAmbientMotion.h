#pragma once

#include <cstdint>

namespace isekai::culture {
inline constexpr char kAmbientIdle[]=
    "Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/idle.cuberigclip";
inline constexpr const char* AmbientIdle(bool standard, uint32_t variant) noexcept {
    return standard && (variant&1u)!=0 ? kAmbientIdle : nullptr;
}
inline constexpr const char* PriestIdle(uint32_t variant) noexcept {
    return (variant&1u)!=0
        ? "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_04.cuberigclip"
        : "Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle.cuberigclip";
}
}
