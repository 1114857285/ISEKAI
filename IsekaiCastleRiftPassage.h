#pragma once

#include "IsekaiCastleMapLayout.h"

#include <cstdint>
#include <vector>

namespace IsekaiCastleRift {
inline constexpr float kRiftProbeDiameter=.80f;
inline constexpr float kRiftProbeSpacing=.50f;
// Per-visit, physically published openings only. Both feet are in the
// castle's local frame, past the corresponding face of the curtain.
struct Passage {
	std::uint32_t id;
	IsekaiCastleMap::Point outside, inside;
	float width;
};
} // namespace IsekaiCastleRift
