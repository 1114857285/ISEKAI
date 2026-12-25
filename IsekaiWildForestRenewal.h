#pragma once

// Local metres about WildForestOriginX/Z. Keep the original core and its
// gameplay anchors flat; the renewal gains actual terrain beyond that core.
namespace IsekaiWildForestRenewal {
// R1 source geometry (kept to reproduce the rejected comparison build).
inline constexpr float HalfFloor = 37.5f;
inline constexpr float FloorY = .13f;
inline constexpr float InnerBarrier = 36.95f;
inline constexpr float BarrierDepth = .80f;
inline constexpr float BarrierHeight = 2.40f;
// R2: the visible mesh and the native heightfield are exported from this grid.
inline constexpr float HalfField = 56.0f;
inline constexpr float SampleSpacing = 1.0f;
inline constexpr float OuterGuard = 52.0f;
// Clearance above the highest terrain under the guard: the calibrated 1.8 m
// standing capsule plus 0.4 m for the step/jump transition at the crest.
inline constexpr float OuterGuardHeadroom = 2.20f;
inline constexpr unsigned Samples = static_cast<unsigned>(2 * HalfField / SampleSpacing) + 1;
}
