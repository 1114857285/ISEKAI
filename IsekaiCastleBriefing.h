#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleWallSupply.h"

namespace IsekaiCastleBattle {

// Pure menu projection. Authored plans are reference, not simulation input.
struct BriefingRect { float x=0,y=0,w=0,h=0; };
struct BriefingLayout {
	BriefingRect frame,map,notes;
	bool Ready() const { return map.w>0.f; }
};
struct BriefingExtent {
	float left,right,south,north;
	constexpr float Width() const { return right-left; }
	constexpr float Depth() const { return north-south; }
};
inline constexpr BriefingExtent kOpeningExtent{-37.f,37.f,IsekaiCastleMap::kRamCampZ-6.9f,44.f};

inline BriefingLayout LayoutBriefing(float panelW,float top,float bottom,BriefingExtent extent=kOpeningExtent,
	float minimumHeight=112.f) {
	if (!(std::isfinite(panelW) && std::isfinite(top) && std::isfinite(bottom))) return {};
	const float height=bottom-top;
	if (panelW<560.f || height<minimumHeight || !(extent.Width()>0.f && extent.Depth()>0.f)) return {};
	const auto mapHeight=height-20.f;
	const float mapWidth=mapHeight*extent.Width()/extent.Depth();
	if (panelW-116.f-mapWidth<200.f) return {};
	return {{30.f,top,panelW-60.f,height},{48.f,top+10.f,mapWidth,mapHeight},
		{48.f+mapWidth+20.f,top+9.f,panelW-116.f-mapWidth,height-18.f}};
}

struct BriefingPoint { float x,y; };
inline constexpr BriefingPoint ProjectBriefing(BriefingRect map,IsekaiCastleMap::Point p,BriefingExtent extent=kOpeningExtent) {
	return {map.x+(p.x-extent.left)/extent.Width()*map.w,
		map.y+(extent.north-p.z)/extent.Depth()*map.h};
}

inline constexpr std::array<IsekaiCastleMap::Point,4> kBriefingRoutes{{
	{IsekaiCastleMap::kGateX,0.f,IsekaiCastleMap::kFrontOuterZ},
	{IsekaiCastleMap::kBreachX,0.f,IsekaiCastleMap::kFrontOuterZ},
	IsekaiCastleMap::kClimbingRoutes[0].foot,
	IsekaiCastleMap::kClimbingRoutes[1].foot,
}};

inline IsekaiCastleMap::Point BriefingSideEntry(Side side,bool highridge=false) {
	const auto find=[](Side entry,bool castle) {
		for (const auto& slot:BuildRoster(entry)) if (slot.player) return IsekaiCastleMap::SpawnFeet(slot,castle);
		return IsekaiCastleMap::Point{};
	};
	static const std::array starts{find(Side::Attackers,false),find(Side::Defenders,false),
		find(Side::Attackers,true),find(Side::Defenders,true)};
	return starts[(highridge ? 2u : 0u)+(side==Side::Defenders ? 1u : 0u)];
}

}
