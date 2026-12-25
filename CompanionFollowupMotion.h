#pragma once

#include "CompanionFollowup.h"
#include <algorithm>
#include <cmath>

namespace isekai::companion {

inline constexpr int kNoFollowupMotionFrame = -1;

// Compact four-by-two strip. This only chooses a presentation tile. Neither a
// pose nor the presence of the texture can produce an action, arrow or impact.
inline int FollowupMotionFrame(const FollowupWindow& window, float nativeDrawProgress) {
	switch (window.phase) {
	case FollowupPhase::Drawing:
		if (!window.actionSerial || !std::isfinite(nativeDrawProgress) ||
			nativeDrawProgress < 0.f || nativeDrawProgress > 1.f) return kNoFollowupMotionFrame;
		return std::clamp(static_cast<int>(nativeDrawProgress * 3.f + .5f), 0, 3);
	case FollowupPhase::Released:
	case FollowupPhase::Hit: {
		if (!window.projectileSerial || !(window.releaseCue > 0.f)) return kNoFollowupMotionFrame;
		const float elapsed = FollowupWindow::kCueSeconds - window.releaseCue;
		// Four recoil poses at 0.00, 0.10, 0.20 and 0.30 seconds.
		if (!std::isfinite(elapsed) || elapsed < 0.f || elapsed > .34f) return kNoFollowupMotionFrame;
		return 4 + std::clamp(static_cast<int>(elapsed * 10.f + .5f), 0, 3);
	}
	default:
		return kNoFollowupMotionFrame;
	}
}

} // namespace isekai::companion
