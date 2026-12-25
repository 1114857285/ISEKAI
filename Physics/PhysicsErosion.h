#pragma once
// AI_NAV_PHYSICS_EROSION. Dual-threshold thermal erosion on a heightfield.
//
// Thermal erosion moves material downhill wherever a slope exceeds a
// talus limit (Musgrave, Kolb & Mace 1989). Real soil has two limits: a
// slope at rest holds up to its static angle, plus cohesion that lets a
// short cut stand nearly vertical (Culmann: critical height ~ 4c/gamma);
// once it fails it keeps moving until it is below the lower dynamic angle
// of repose, with the cohesion lost (Bagnold 1966: the angle of maximum
// stability versus the angle of repose). One bit per column records
// "failing". Dry sand has almost no gap; a cohesive soil has a large one,
// which is what makes a clay bank stand, then slump far.
//
// AllowedDrop is the single rule; CrownSoil.inl (Soil::Relax) applies it to
// the live ground, and Step is a reference stepper for the tests.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Phys::Erosion {

struct Soil {
    const char* name;
    float holdDeg;       // static friction angle: a slope at rest holds up to this
    float restDeg;       // dynamic angle of repose: a failing slope runs down to this
    float cohesionKPa;   // only while at rest
    float unitWeight;    // kN/m^3
};
// Magnitudes from soil-mechanics handbooks (Das, Principles of Geotechnical
// Engineering; accessed 2026-12-20): dry sand phi 30-35 deg, c ~ 0; firm clay
// phi 20-30 deg, c 10-50 kPa; loam in between.
inline constexpr Soil kDrySand{"dry_sand", 34.f, 32.f, 0.f, 16.f};
inline constexpr Soil kLoam{"loam", 34.4f, 30.7f, 1.7f, 17.5f};   // Crown City's valley soil (CrownSoil.inl)
inline constexpr Soil kClay{"cohesive_clay", 30.f, 24.f, 20.f, 18.f};
// Settled new snow, 200 kg/m^3. It piles steeper than sand; the strength of
// new snow goes with the square of its density (Perla 1977, Abe 2004).
inline constexpr Soil kSnow{"snow", 45.f, 38.f, .6f, 2.f};

enum class SoilKind : unsigned char { DrySand, Loam, Clay, Snow };
inline constexpr unsigned kSoilKinds = 4;
// Finite, exposed bank over a hard bed. Bounds in world metres, inclusive
// at terrain samples. A map without layers keeps its normal soil profile.
struct Layer {
    float x0,z0,x1,z1,thickness;
    SoilKind material;
    bool breaches=false;  // AI_NAV_PHYSICS_BREACH: overtopping may cut through it
};
// Height of a vertical cut that still stands (Culmann, with the friction
// term): 4 c / gamma tan(45 + phi/2). Dry sand has none, firm clay 7.7 m.
inline float StandingFace(const Soil& s) {
    return 4.f * s.cohesionKPa / s.unitWeight * std::tan((45.f + .5f * s.holdDeg) * 0.01745329252f);
}
inline constexpr const Soil& Get(SoilKind k) {
    return k == SoilKind::DrySand ? kDrySand : k == SoilKind::Clay ? kClay : k == SoilKind::Snow ? kSnow : kLoam;
}

inline float Tan(float deg) { return std::tan(deg * 0.01745329252f); }

// The largest drop (m) a column may keep over a horizontal `length` (m) to a
// neighbour. `thickness` is the material that would move (m): the cohesive
// term c / (gamma h) shrinks as the failing mass gets deeper.
struct Slopes { float hold,rest; };
inline Slopes Angles(const Soil& s){return {Tan(s.holdDeg),Tan(s.restDeg)};}
inline float AllowedDrop(const Soil& s, Slopes slopes, bool failing, float thickness, float length) {
    if (failing) return slopes.rest * length;
    const float normal = s.unitWeight * std::clamp(thickness, 0.3f, 4.f);
    return (slopes.hold + s.cohesionKPa / normal) * length;
}
inline float AllowedDrop(const Soil& s, bool failing, float thickness, float length) {
    return AllowedDrop(s,Angles(s),failing,thickness,length);
}
inline float AllowedDrop(SoilKind kind, bool failing, float thickness, float length) {
    static const Slopes slopes[kSoilKinds]={Angles(kDrySand),Angles(kLoam),Angles(kClay),Angles(kSnow)};
    return AllowedDrop(Get(kind),slopes[unsigned(kind)],failing,thickness,length);
}

struct Grid {
    unsigned nx = 0, nz = 0;
    float pitch = 1.f;
    std::vector<float> height;
    std::vector<std::uint8_t> failing;
    void Resize(unsigned x, unsigned z, float l) {
        nx = x; nz = z; pitch = l;
        height.assign(size_t(x) * z, 0.f);
        failing.assign(size_t(x) * z, 0);
    }
    size_t At(unsigned x, unsigned z) const { return x + size_t(nx) * z; }
    double Volume() const { double v = 0; for (float h : height) v += h; return v * pitch * pitch; }
};

// One simultaneous step: each column sends at most `rate` of its excess over
// the limit, split among the eight neighbours in proportion to their excess
// (every donor is judged against the same pre-step surface, so the step is
// conservative and goes downhill). A column that sends is failing; a failing
// column that sends nothing comes to rest. Returns the volume moved (m^3).
inline double Step(Grid& g, const Soil& s, float rate = 0.25f) {
    const int nx = int(g.nx), nz = int(g.nz);
    const float l = g.pitch;
    std::vector<float> delta(g.height.size(), 0.f);
    std::vector<std::uint8_t> sent(g.height.size(), 0);
    const int dx[8] = {1, -1, 0, 0, 1, -1, 1, -1}, dz[8] = {0, 0, 1, -1, 1, 1, -1, -1};
    double moved = 0;
    for (int z = 0; z < nz; ++z)
        for (int x = 0; x < nx; ++x) {
            const size_t i = g.At(x, z);
            const float h = g.height[i];
            float excess[8] = {}, sum = 0, largest = 0;
            for (int k = 0; k < 8; ++k) {
                const int xx = x + dx[k], zz = z + dz[k];
                if (xx < 0 || zz < 0 || xx >= nx || zz >= nz) continue;
                const float length = k < 4 ? l : l * 1.41421356f;
                const float drop = h - g.height[g.At(xx, zz)];
                const float e = drop - AllowedDrop(s, g.failing[i] != 0, drop * 0.5f, length);
                if (e > 0) { excess[k] = e; sum += e; largest = std::max(largest, e); }
            }
            if (sum <= 0) continue;
            // Half the largest excess restores that edge exactly; `rate`
            // of it keeps eight donors from overshooting together.
            const float amount = rate * 0.5f * largest;
            sent[i] = 1;
            delta[i] -= amount;
            for (int k = 0; k < 8; ++k)
                if (excess[k] > 0) delta[g.At(x + dx[k], z + dz[k])] += amount * excess[k] / sum;
            moved += double(amount) * l * l;
        }
    for (size_t i = 0; i < g.height.size(); ++i) {
        g.height[i] += delta[i];
        g.failing[i] = sent[i];
    }
    return moved;
}

// Start a failure at one column (an impact, an undercut, a footstep).
inline void Disturb(Grid& g, unsigned x, unsigned z) { g.failing[g.At(x, z)] = 1; }

} // namespace Phys::Erosion
