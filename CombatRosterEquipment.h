#pragma once
#include <cstdint>

// Transient encounter loadouts; the husk marker explicitly forbids a default
// sword, it is not a weapon and does not create a blade sweep or slash trail.
inline constexpr uint32_t kCombatHandAxe = 0x10000u;
inline constexpr uint32_t kCombatBareHusk = 0x20000u;
