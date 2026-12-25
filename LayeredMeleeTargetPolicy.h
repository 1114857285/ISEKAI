#pragma once

#include <cmath>

namespace LayeredMeleeTargetPolicy {
inline constexpr float kDisabled = 0.f;

// Candidate selection only. A creature who committed to an attack keeps
// that target and uses the existing hit/obstruction checks.
inline bool Allows(float selfFeetY, float targetFeetY, float maxFootDeltaMeters) {
	if (maxFootDeltaMeters == kDisabled) return true;
	return std::isfinite(maxFootDeltaMeters) && maxFootDeltaMeters > 0.f &&
		std::isfinite(selfFeetY) && std::isfinite(targetFeetY) &&
		std::fabs(targetFeetY-selfFeetY) <= maxFootDeltaMeters;
}
}
