#pragma once

#include "IsekaiCastleBriefing.h"
#include "IsekaiCastleCamp.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiCastleRoomArchitecture.h"
#include "IsekaiHighridgeArmourySupply.h"
#include "IsekaiHighridgeBastionArt.h"
#include "IsekaiHighridgeSideStairs.h"

namespace IsekaiHighridgeBriefing {
using namespace IsekaiCastleMap;
using IsekaiCastleBattle::BriefingExtent;
using IsekaiCastleBattle::BriefingPoint;
inline constexpr BriefingExtent kExtent{-70.f,70.f,-72.f,86.f};
inline constexpr float kMinimumHeight=132.f;
inline constexpr float kLegendTitleHeight=24.f,kLegendRowHeight=15.f;
inline constexpr Point kNorthLabel{60.f,0.f,77.f},kRulerStart{38.f,0.f,-61.f},kRulerEnd{58.f,0.f,-61.f};

enum class Region { Curtain, MasonryTarget, RoomFloor, RoomWall, CourtStair, SideStair, AssaultLadder, CampWalk, ServiceWalk, CampSolid };
struct Shape { Region kind; Bounds bounds; };

// Only a reference drawing. Strip roofs and lintels so the exact ground
// openings remain readable; do not project a high wall's shadow as a room.
template<class Emit>
void ForEachShape(Emit&& emit) {
	using namespace IsekaiSiegeTestMaps;
	using namespace IsekaiSiegeCastleDetail;
	// The enlarged fortification replaces the original three return walls.
	for (const std::size_t i:{0u,1u,8u}) emit(Shape{Region::Curtain,kCurtainSolids[i]});
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		const auto a=CurtainCorner(CastleWalls[i-1],false),b=CurtainCorner(CastleWalls[i],false);
		emit(Shape{Region::Curtain,{{(std::min)(a.lower.x,b.lower.x),0.f,(std::min)(a.lower.z,b.lower.z)},
			{(std::max)(a.upper.x,b.upper.x),0.f,(std::max)(a.upper.z,b.upper.z)}}});
		if (i+1<std::size(CastleWalls))
			emit(Shape{Region::Curtain,IsekaiHighridgeBastion::At(i).body});
	}
	emit(Shape{Region::MasonryTarget,kBreachBay});
	emit(Shape{Region::Curtain,kHighridgeDefenseArcMasonry});
	for (std::size_t i=0;i<kRooms.size();++i) {
		emit(Shape{Region::RoomFloor,kRooms[i].inside});
		const auto shell=IsekaiCastleRoomArchitecture::Describe(i,true);
		for (std::size_t j=0;j<shell.count;++j) {
			const auto& part=shell.parts[j];
			if (part.kind==IsekaiCastleRoomArchitecture::Kind::Stone && part.bounds.lower.y<=0.f)
				emit(Shape{Region::RoomWall,IsekaiCastleRoomArchitecture::At(shell.anchor,part.bounds)});
		}
	}
	// Show the two ways between the rear street and the armoury without
	// revealing soldiers or hinting that the closed curtain is passable.
	for (const auto& leg:HighridgeRearServiceLinks) {
		const float px=leg.a.x==leg.b.x ? leg.width*.5f : 0.f;
		const float pz=leg.a.z==leg.b.z ? leg.width*.5f : 0.f;
		emit(Shape{Region::ServiceWalk,{{(std::min)(leg.a.x,leg.b.x)-px,0.f,(std::min)(leg.a.z,leg.b.z)-pz},
			{(std::max)(leg.a.x,leg.b.x)+px,0.f,(std::max)(leg.a.z,leg.b.z)+pz}}});
	}
	for (const auto& site:kSites) {
		emit(Shape{Region::RoomFloor,{{site.left,0.f,site.south},{site.right,0.f,site.north}}});
		ForEachWall(site,[&](Edge,unsigned,const Bounds& b) {
			if (b.lower.y<site.floor) emit(Shape{Region::RoomWall,b});
		});
		// Architectural screens divide real fighting rooms. Show their
		// collision footprints, not the furniture or a solid line across
		// the inner doorway.
		ForEachFurnishing(site.layout,[&](const Furnishing& item) {
			if (item.item==Item::Partition) emit(Shape{Region::RoomWall,FurnishingBounds(site,item)});
		});
	}
	for (const unsigned lane:{1u,2u}) {
		const auto first=CourtStairTreadBounds(lane,0),last=CourtStairTreadBounds(lane,kCourtStairSteps-1);
		emit(Shape{Region::CourtStair,{first.lower,last.upper}});
	}
	for (const auto& stair:kStairs) {
		const float from=stair.side*stair.xInward,to=stair.side*kStairDeckJoint;
		emit(Shape{Region::SideStair,{{(std::min)(from,to),0.f,stair.z-kStairHalfWidth},
			{(std::max)(from,to),0.f,stair.z+kStairHalfWidth}}});
	}
	// Draw the authored lane as a potential attack route, not a deployed ladder.
	for (const auto& climb:kClimbingRoutes)
		emit(Shape{Region::AssaultLadder,{{climb.foot.x-.65f,0.f,climb.foot.z},{climb.crest.x+.65f,0.f,climb.crest.z}}});
	for (const auto& leg:kHighridgeCampWalks) {
		const float px=leg.from.x==leg.to.x ? leg.width*.5f : 0.f;
		const float pz=leg.from.z==leg.to.z ? leg.width*.5f : 0.f;
		emit(Shape{Region::CampWalk,{{(std::min)(leg.from.x,leg.to.x)-px,0.f,(std::min)(leg.from.z,leg.to.z)-pz},
			{(std::max)(leg.from.x,leg.to.x)+px,0.f,(std::max)(leg.from.z,leg.to.z)+pz}}});
	}
	// Project ground occupation, not the canopy that the route passes under.
	for (const auto& part:kCampSolids) if (part.local.lower.y<0.f)
		emit(Shape{Region::CampSolid,CampSolidBounds(part)});
	for (const auto& part:kHighridgeCampSupplySolids)
		emit(Shape{Region::CampSolid,CampSolidBounds(part)});
}

struct Marker { Point world; unsigned index; BriefingPoint offset; };
inline std::array<Marker,8> Markers() {
	const auto& front=IsekaiCastleBattle::kBriefingRoutes;
	return {{{front[0],1,{2,13}},{front[1],2,{-4,-12}},
		{front[2],3,{-8,10}},{front[3],4,{6,10}},
		{IsekaiHighridgeSideStairs::Foot(0),5,{-5,-10}},{IsekaiHighridgeSideStairs::Foot(1),5,{5,10}},
		{IsekaiHighridgeArmourySupply::kPickup,6,{1,-10}},
		{kHighridgeDefenseArc.operatorFeet,7,{-7,-11}}}};
}
}
