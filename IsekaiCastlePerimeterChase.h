#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace IsekaiCastleMap {

inline constexpr float kPerimeterRouteFootprint = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters + .035f;

inline bool AtPerimeterWalkHeight(Point feet) {
	return std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z) &&
		std::fabs(feet.y-kWallWalkY)<=.18f;
}

inline constexpr bool InPerimeterStrip(Point p,const Bounds& strip,float margin=0.f) {
	return p.x>=strip.lower.x+margin && p.x<=strip.upper.x-margin &&
		p.z>=strip.lower.z+margin && p.z<=strip.upper.z-margin;
}

inline bool OnSideOrRearCurtain(Point feet) {
	return AtPerimeterWalkHeight(feet) && (InPerimeterStrip(feet,kCurtainSolids[3]) ||
		InPerimeterStrip(feet,kCurtainSolids[4]) || InPerimeterStrip(feet,kCurtainSolids[5]));
}

// Order of a horseshoe: west front, west side, rear, east side, east front.
// Side strips extend only over their overlap with the real front/rear decks.
inline constexpr std::array<Bounds,5> PerimeterWalkStrips(bool breachOpen) {
	const auto& west=kCurtainSolids[3];
	const auto& east=kCurtainSolids[4];
	const auto& rear=kCurtainSolids[5];
	constexpr float frontSafeZ=kFrontOuterZ+kFrontParapetDepth;
	return {{
		{{west.lower.x,kWallWalkY,frontSafeZ},{breachOpen ? kBreachBay.lower.x : .65f,kWallWalkY,kFrontInnerZ}},
		{{west.lower.x,kWallWalkY,frontSafeZ},{west.upper.x,kWallWalkY,rear.upper.z}},
		rear,
		{{east.lower.x,kWallWalkY,frontSafeZ},{east.upper.x,kWallWalkY,rear.upper.z}},
		{{breachOpen ? kBreachBay.upper.x : -.65f,kWallWalkY,frontSafeZ},{east.upper.x,kWallWalkY,kFrontInnerZ}}
	}};
}

// Shared one-segment route between connected wall strips. A null step on
// the same strip means the caller can use its own approach to the goal.
inline std::optional<Point> PerimeterWalkCorner(Point feet,Point target,bool breachOpen) {
	if (!AtPerimeterWalkHeight(feet) || !AtPerimeterWalkHeight(target)) return std::nullopt;
	const auto strips=PerimeterWalkStrips(breachOpen);
	int from=-1,to=-1;
	int best=static_cast<int>(strips.size());
	for (const float margin : {kPerimeterRouteFootprint,0.f}) {
		for (int i=0;i<static_cast<int>(strips.size());++i) {
			if (!InPerimeterStrip(feet,strips[i],margin)) continue;
			for (int j=0;j<static_cast<int>(strips.size());++j) {
				if (!InPerimeterStrip(target,strips[j])) continue;
				const int distance=std::abs(j-i);
				if (distance<best) { from=i; to=j; best=distance; }
			}
		}
		if (from>=0) break; // Prefer overlapping strips with room for the capsule.
	}
	if (from<0 || from==to) return std::nullopt;
	const auto& a=strips[from];
	const auto& b=strips[from+(to>from ? 1 : -1)];
	const float x0=(std::max)(a.lower.x,b.lower.x),x1=(std::min)(a.upper.x,b.upper.x);
	const float z0=(std::max)(a.lower.z,b.lower.z),z1=(std::min)(a.upper.z,b.upper.z);
	if (x1-x0<2.f*kPerimeterRouteFootprint || z1-z0<2.f*kPerimeterRouteFootprint) return std::nullopt;
	return Point{(x0+x1)*.5f,kWallWalkY,(z0+z1)*.5f};
}

// Keep closing-combat pursuit restricted to side/rear defenders.
inline std::optional<Point> PerimeterChaseCorner(Point feet,Point target,bool breachOpen) {
	if (!OnSideOrRearCurtain(target)) return std::nullopt;
	return PerimeterWalkCorner(feet,target,breachOpen);
}

} // namespace IsekaiCastleMap
