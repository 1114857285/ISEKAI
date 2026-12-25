#pragma once

#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastlePerimeterChase.h"
#include "IsekaiHighridgeBastionArt.h"
#include "LocalStationArrival.h"

namespace IsekaiHighridgeBastion {

inline constexpr auto kSolidOutlines=[] {
	std::array<Bounds,std::size(CastleWalls)-2> bodies{};
	for (std::size_t i=0;i<bodies.size();++i) bodies[i]=At(i+1).body;
	return bodies;
}();

inline bool BlocksWalk(IsekaiCastleMap::Point from,IsekaiCastleMap::Point to) {
	using namespace IsekaiCastleMap;
	for (const auto& body:kSolidOutlines)
		if (GatePathHits(from,to,body,kPerimeterRouteFootprint)) return true;
	return false;
}

// A deck strip is convex; the tower clipping its edge isn't. Keep the ordinary
// lead point if it clears the tower bodies. Otherwise join the clear spine of
// this same strip, then return to the edge at a checked transverse crossing.
inline std::optional<IsekaiCastleMap::Point> WalkAround(
	IsekaiCastleMap::Point from,IsekaiCastleMap::Point proposed,PlanPoint a,PlanPoint b) {
	using namespace IsekaiCastleMap;
	if (!BlocksWalk(from,proposed)) return proposed;
	const bool across=a.z==b.z;
	const float first=across ? a.x : a.z, last=across ? b.x : b.z;
	const float lo=(std::min)(first,last),hi=(std::max)(first,last);
	const auto inside=[&](Point p) {
		const float along=across ? p.x : p.z;
		const float lateral=across ? p.z-a.z : p.x-a.x;
		return along>=lo && along<=hi &&
			std::fabs(lateral)<=IsekaiSiegeCastleDetail::kDeckHalfWidth-kPerimeterRouteFootprint;
	};
	if (lo==hi || !inside(from) || !inside(proposed)) return {};
	const auto onSpine=[&](Point p) { return across ? Point{p.x,kWallWalkY,a.z} : Point{a.x,kWallWalkY,p.z}; };
	const auto entry=onSpine(from),exit=onSpine(proposed);
	const auto canStep=[&](Point waypoint) {
		return IsekaiLocalStationArrival::RemainingTravel(std::hypot(waypoint.x-from.x,waypoint.z-from.z),
			IsekaiLocalStationArrival::Mode::Standard)>0.f && !BlocksWalk(from,waypoint);
	};
	if (canStep(exit) && !BlocksWalk(exit,proposed)) return exit;
	if (canStep(entry) && (!BlocksWalk(entry,proposed) ||
		(!BlocksWalk(entry,exit) && !BlocksWalk(exit,proposed)))) return entry;
	return {};
}
}
