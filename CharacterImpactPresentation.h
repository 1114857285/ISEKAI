#pragma once

#include <cmath>
#include <cstdint>

namespace isekai::character {

// Side of the source, not the direction the body moves after the impact.
enum class ImpactSide : uint8_t { Unknown, Front, Right, Back, Left };

inline ImpactSide SourceSideFromImpact(float forwardX, float forwardZ,
    float awayX, float awayZ) noexcept {
    if (!std::isfinite(forwardX) || !std::isfinite(forwardZ) ||
        !std::isfinite(awayX) || !std::isfinite(awayZ) ||
        std::hypot(forwardX, forwardZ) <= 1.e-3f || std::hypot(awayX, awayZ) <= 1.e-3f)
        return ImpactSide::Unknown;
    const double front = -static_cast<double>(forwardX) * awayX - static_cast<double>(forwardZ) * awayZ;
    // For a +Z forward vector, the rig's right side is +X.
    const double right = -static_cast<double>(forwardZ) * awayX + static_cast<double>(forwardX) * awayZ;
    if (std::abs(front) >= std::abs(right))
        return front >= 0.0 ? ImpactSide::Front : ImpactSide::Back;
    return right > 0.0 ? ImpactSide::Right : ImpactSide::Left;
}

} // namespace isekai::character
