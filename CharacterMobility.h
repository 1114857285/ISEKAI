#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace isekai::character {
// Level is an input from character growth (or the arena's ceiling loadout);
// zero means an ordinary unit, not an adventurer with its level missing.
inline constexpr int kMobilityLevelCap = 12;
inline constexpr int ClampMobilityLevel(int level) {
    return level < 0 ? 0 : level > kMobilityLevelCap ? kMobilityLevelCap : level;
}
struct MobilityProfile {
    float accelerationScale, brakingScale, turnScale, strafeScale;
    float closeSpeed, slipSpeed, releaseSpeed, burstSeconds, resetSeconds;
};
inline constexpr MobilityProfile MobilityForLevel(int level) {
    const int rank = ClampMobilityLevel(level);
    if (rank == 0) return {1, 1, 1, 1, 0, 0, 0, 0, 0};
    const float t = float(rank - 1) / float(kMobilityLevelCap - 1);
    return {1.08f + .65f*t, 1.10f + .65f*t, 1.05f + .44f*t, 1.04f + .32f*t,
            3.60f + 3.00f*t, 2.90f + 2.65f*t, 3.25f + 2.75f*t,
            .24f + .09f*t, 2.40f - 1.05f*t};
}

inline constexpr float DodgeTravelScale(int level) {
    return 1.f + .24f * ClampMobilityLevel(level) / kMobilityLevelCap;
}
// Never turn a straight rush into a speed boost. Blend retreat/strafe from
// the actual world direction relative to the target, including controller input.
inline float LockFootworkSpeed(const MobilityProfile& p, float forwardDot) {
    const float along = std::clamp(forwardDot, -1.f, 1.f);
    return 1.f + (p.strafeScale - 1.f) * (1.f - (std::max)(0.f, along));
}
enum class Footwork : uint8_t { None, Close, Slip, Release };
inline constexpr const char* FootworkName(Footwork kind) {
    return kind == Footwork::Close ? "close" : kind == Footwork::Slip ? "slip" :
           kind == Footwork::Release ? "release" : "none";
}
struct FootworkChoice { Footwork kind; float forward, side, speed, seconds; };
// Caller only offers choices in a free, grounded combat decision. No dash
// animation, immunity, attack cancel, damage event, or teleport is granted.
inline FootworkChoice ChooseFootwork(int level, bool ranged, float distance, float reach,
                                     float preferred, float attackCooldown, bool exposedSwing) {
    level = ClampMobilityLevel(level);
    const auto p = MobilityForLevel(level);
    if (!level || !(reach > 0) || !(preferred >= 0) || !(distance >= 0) ||
        !std::isfinite(distance) || !std::isfinite(reach) || !std::isfinite(preferred) ||
        !std::isfinite(attackCooldown)) return {};
    if (ranged && distance < preferred*.61f)
        return {Footwork::Release, -.92f, .40f, p.releaseSpeed, p.burstSeconds};
    if (level >= 5 && exposedSwing && distance <= (std::max)(2.55f, reach*1.30f) && !ranged)
        return {Footwork::Slip, -.24f, .97f, p.slipSpeed, p.burstSeconds*.82f};
    // Close to an attack opportunity, the correct decision is to strike.
    if (distance > reach*1.26f && distance < (std::max)(10.5f, reach+6.f))
        return {Footwork::Close, .96f, .27f, p.closeSpeed, p.burstSeconds};
    if (level >= 3 && attackCooldown > .24f && distance <= reach*1.18f)
        return {Footwork::Slip, ranged ? -.30f : .04f, .96f, p.slipSpeed, p.burstSeconds*.76f};
    return {};
}
}
