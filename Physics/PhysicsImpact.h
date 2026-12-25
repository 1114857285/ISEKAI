#pragma once
// AI_NAV_PHYSICS_IMPULSE_BATCH. A structural contact has two independent
// consequences: work at ONE point and a short lived compressive load.
#include "PhysicsMaterials.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Phys::Impact {
// Game estimate pending material review. Integrate linear stress to the
// compressive limit (or yield on a ductile material), then divide by density.
constexpr double ElasticJPerKg(const Material& m) {
    const double limit = m.yieldStrength > 0 ? m.yieldStrength : m.compressiveStrength;
    return m.youngModulus > 0 && m.density > 0 ? limit * limit / (2 * m.youngModulus * m.density) : 0;
}

// Specific work delivered to a moving member by the normal impulse.
// Unlike v^2/2 this accounts for the small participating mass of a corner.
inline double WorkPerKg(double closing, double deltaV) {
    if (!(closing > 0 && deltaV > 0)) return 0;
    return .5 * closing * std::min(closing,deltaV);
}
// Fraction of velocity that may be lost to a bounded impulse.
inline float LimitedLoss(float desired,float speed,float budget) {
    return std::min(std::clamp(desired,0.f,1.f),
        std::max(0.f,budget)/std::max(.0001f,speed));
}

// Lateral size for the contact ellipsoid in fracture_skin.hlsl, metres.
// A contact window delivers a fraction of its peak work to the target.
// Use a triangular stress/closure curve over an effective rubble closure
// of 8% of a bulk cell. This is a game calibration, not brick elastic strain.
// cbrt(.64*.64*.4914) ~ .586 converts the kernel to equivalent radius.
inline double LocalReach(const Material& m, double peakJ, double pitch) {
    const double strength = m.yieldStrength > 0 ? m.yieldStrength : m.compressiveStrength;
    if (!(peakJ > 0 && strength > 0 && std::isfinite(peakJ))) return 0;
    const double volume = .42 * peakJ / (.5 * strength * .08);
    const double size = std::cbrt(volume * .238732414637843);
    // Keep one resolvable contact, even on a coarse receiving tile.
    return std::min(16., std::max(pitch, (size - .6) / .586));
}

struct Window {
    double peakJ = 0;
    double downwardNs = 0;
    std::uint32_t hits = 0;

    // Closing speed along the contact normal only. measuredNs bounds the
    // participating mass at one point when a slab lands on several tiles.
    // A true return selects the position, normal and source of the new peak.
    bool Add(const Material& target, double massKg, double closing, double measuredNs, double normalY) {
        const double specific = 0.5 * closing * closing;
        if (!(closing > 0 && measuredNs > 0 && massKg > 0 && specific > ElasticJPerKg(target))) return false;
        const double impulse = std::min(measuredNs, massKg * closing);
        const double work = 0.5 * impulse * closing;
        if (!std::isfinite(work)) return false;
        ++hits;
        downwardNs += impulse * std::clamp(-normalY, 0.0, 1.0);
        if (work <= peakJ) return false;
        peakJ = work;
        return true;
    }
    double CompressionN(double seconds) const { return seconds > 0 ? downwardNs / seconds : 0; }
};

// Quantized physics steps are 1, 2 or 3 ticks at 120 Hz. Flushing at four
// guarantees a window of 4..6 ticks (33..50 ms), including dense piles.
struct Clock {
    std::uint32_t ticks = 0;
    std::uint32_t Advance(std::uint32_t quanta) {
        ticks += quanta;
        if (ticks < 4) return 0;
        const auto duration = ticks;
        ticks = 0;
        return duration;
    }
};
} // namespace Phys::Impact
