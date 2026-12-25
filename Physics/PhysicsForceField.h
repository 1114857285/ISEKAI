#pragma once
// AI_NAV_PHYSICS_GPU_FORCES. A spell as data (architecture spec 2026-12-19):
// one descriptor acts on everything inside it, wherever that is solved. The
// rigid bodies (physics_rigid.hlsl fieldDelta, fieldHand) and the particle
// water (physics_flip.hlsl fieldPush) read the same 64 bytes each step.
// Types 1 to 4 fall off as smoothstep(R, 0, r).
#include <cstdint>

namespace Phys {
struct ForceField {
    enum Type : std::uint32_t {
        Radial = 1, Directional = 2, Shear = 3, Vortex = 4,
        // These two look at the speed that the thing has already, so they
        // cannot heap it up.
        Stream = 5,   // wind: from `center` along `direction` at `strength` m/s for `thickness` m, one in seven wider
        Gather = 6,   // a hand: brings what is within `radius` to `center`, at up to `strength` m/s,
                      // with up to `thickness` m/s^2, turning about `direction`; the hand itself moves at `normal` m/s
    };
    Type type = Radial;
    float center[3] = {};
    float radius = 1.f;
    float direction[3] = {0, 1, 0};  // Directional / Shear: push direction; Vortex: axis (unit)
    float strength = 0.f;            // m/s^2 when perMass, else kN. Radial: negative pulls in
    float normal[3] = {0, 1, 0};     // Shear: blade plane normal (unit)
    float thickness = 1.f;           // Shear: half thickness of the slab
    bool perMass = true;             // true: same acceleration for every body (magic); false: force
    float start = 0.f, duration = 0.f;   // seconds from now
};
} // namespace Phys
