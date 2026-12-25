#pragma once

#include "CubeRigImpactClips.h"

namespace isekai::culture {

enum class StaffReaction { Hit, Fall };

// Choose the asset only. Hit windows, health, fall/revival progress and
// once-vs-loop playback remain owned by the existing state machine.
inline constexpr const char* StaffReactionClip(CubeRigV2AnimationSet set,
    StaffReaction reaction, uint32_t existingFallVariant = 0) noexcept {
    switch (set) {
    case CubeRigV2AnimationSet::Mage:
    case CubeRigV2AnimationSet::Priest:
    case CubeRigV2AnimationSet::FrostInvoker:
    case CubeRigV2AnimationSet::ReedPriest:
        if (reaction == StaffReaction::Hit)
            return isekai::character::AuthoredImpactClip(set, isekai::character::ImpactSide::Unknown);
        return isekai::character::AuthoredDefeatClip(set, isekai::character::ImpactSide::Unknown,
            existingFallVariant);
    default:
        return nullptr;
    }
}

} // namespace isekai::culture
