#pragma once

#include <cmath>

// Optional acquisition limits for a defensive volume and an interrupted deck.
// It does not affect a player's input or an already committed action/hit.
struct MeleeDefenseTargetLimit {
	bool enabled=false;
	float left=0.f, right=0.f, front=0.f, rear=0.f, underY=0.f;
	struct UpperGap {
		bool enabled=false;
		float westEdge=0.f, eastEdge=0.f, deckMinY=0.f, front=0.f, rear=0.f;
	} upperGap{};
	// Optional authored floor domain, in world coordinates. Keeps concave
	// extensions and upper floors out of the old rectangular fallback.
	bool (*floorTarget)(float x,float y,float z)=nullptr;

	bool Allows(float selfY,float targetX,float targetZ) const {
		if (!enabled) return true;
		if (!std::isfinite(selfY)) return false;
		if (selfY >= underY) return true;
		return targetX>=left && targetX<=right && targetZ>=front && targetZ<=rear;
	}

	bool AllowsFrom(float selfX,float selfY,float selfZ,float targetX,float targetY,float targetZ) const {
		if (enabled && floorTarget) {
			if (!std::isfinite(selfY) || (selfY<underY && !floorTarget(targetX,targetY,targetZ))) return false;
		} else if (!Allows(selfY,targetX,targetZ)) return false;
		if (!upperGap.enabled) return true;
		if (!std::isfinite(selfX) || !std::isfinite(selfY) || !std::isfinite(selfZ) ||
			!std::isfinite(targetX) || !std::isfinite(targetY) || !std::isfinite(targetZ)) return false;
		if (selfY<upperGap.deckMinY || targetY<upperGap.deckMinY || selfZ<upperGap.front ||
			selfZ>upperGap.rear || targetZ<upperGap.front || targetZ>upperGap.rear) return true;
		return (selfX<=upperGap.westEdge && targetX<=upperGap.westEdge) ||
			(selfX>=upperGap.eastEdge && targetX>=upperGap.eastEdge);
	}
};
