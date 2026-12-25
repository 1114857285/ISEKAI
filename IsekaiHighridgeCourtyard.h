#pragma once

#include "IsekaiSiegeTestMaps.h"
#include "MeleeDefenseTargetLimit.h"

namespace IsekaiHighridgeCourtyard {
using IsekaiCastleMap::Point;
using IsekaiSiegeTestMaps::CastleWalls;

// Test the interior of the actual axis-aligned curtain, not a bounding
// rectangle. The south opening still changes place only past its threshold.
inline constexpr bool Inside(Point feet,float clearance=0.f) {
	using namespace IsekaiCastleMap;
	using IsekaiSiegeCastleDetail::kDeckHalfWidth;
	if (!(feet.z>=kFrontInnerZ+(std::max)(.15f,clearance))) return false;
	bool within=false;
	for (std::size_t i=0;i<std::size(CastleWalls);++i) {
		const auto a=CastleWalls[i],b=CastleWalls[(i+1)%std::size(CastleWalls)];
		if ((a.z>feet.z)!=(b.z>feet.z) && feet.x<a.x) within=!within;
		if (i+1==std::size(CastleWalls)) continue; // virtual closure of the shared south gate
		const float margin=kDeckHalfWidth+clearance;
		if (feet.x>=(std::min)(a.x,b.x)-margin && feet.x<=(std::max)(a.x,b.x)+margin &&
			feet.z>=(std::min)(a.z,b.z)-margin && feet.z<=(std::max)(a.z,b.z)+margin) return false;
	}
	return within;
}

inline float SupportHeight(Point feet) {
	using namespace IsekaiSiegeCastleDetail;
	for (const auto& site:kSites)
		if (feet.x>=site.left+kFloorInset && feet.x<=site.right-kFloorInset &&
			feet.z>=site.south+kFloorInset && feet.z<=site.north-kFloorInset)
			return site.floor+kFloorCap; // same registered support as the interior slab
	return IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,feet.x,feet.z);
}

inline bool OnFloor(Point feet,float clearance=0.f) {
	return std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z) &&
		Inside(feet,clearance) && std::fabs(feet.y-SupportHeight(feet))<=.18f;
}

inline bool ContainsDefenseTarget(float x,float y,float z) {
	return OnFloor({x-IsekaiCastleMap::kWorldOriginX,y,z-IsekaiCastleMap::kWorldOriginZ});
}

inline MeleeDefenseTargetLimit DefenseLimit(MeleeDefenseTargetLimit base) {
	base.floorTarget=ContainsDefenseTarget;
	return base;
}
}
