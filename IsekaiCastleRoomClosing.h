#pragma once

#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiCastleStairs.h"

namespace IsekaiCastleMap {

struct CourtExteriorDomain {
	static constexpr bool AllowOverlapRetreat=false;
	constexpr bool Contains(Point p,float pad) const {
		return p.x>=kCurtainSolids[3].upper.x+pad && p.x<=kCurtainSolids[4].lower.x-pad &&
			p.z>=kFrontInnerZ+pad && p.z<=kNorthZ-pad;
	}
};
struct CourtRoomDomain {
	static constexpr bool AllowOverlapRetreat=false;
	Bounds room{};
	constexpr bool Contains(Point p,float pad) const {
		const float inset=IsekaiCastleRoomArchitecture::kWallHalfThickness+pad;
		return p.x>=room.lower.x+inset && p.x<=room.upper.x-inset &&
			p.z>=room.lower.z+inset && p.z<=room.upper.z-inset;
	}
};
using CourtExteriorRoute=CastlePlanarRoute<CourtExteriorDomain,kRooms.size()+2>;
using CourtRoomRoute=CastlePlanarRoute<CourtRoomDomain,4>; // At most four solid props in each furnished room.

inline std::optional<std::size_t> GroundedClosingRoom(Point feet,bool grounded) {
	if (!OnCourtyardResponseFloor(feet,grounded)) return {};
	for (std::size_t i=0;i<kRooms.size();++i)
		if (CourtRoomDomain{kRooms[i].inside}.Contains(feet,CourtRoomRoute::Clearance)) return i;
	return {};
}

inline CourtExteriorRoute::Obstacles CourtExteriorSolids() {
	CourtExteriorRoute::Obstacles boxes{};
	for (std::size_t i=0;i<kRooms.size();++i) boxes[i]=CourtStairRoomHull(kRooms[i]);
	for (unsigned lane:{1u,2u}) {
		const float axis=StairAxisX(lane);
		boxes[kRooms.size()+lane-1]=Bounds{{axis-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
			{axis+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairTread*kCourtStairSteps}};
	}
	return boxes;
}

inline CourtRoomRoute::Obstacles CourtRoomSolids(std::size_t room) {
	CourtRoomRoute::Obstacles boxes{};
	std::size_t count=0;
	for (const auto& prop:IsekaiCastleInterior::kProps) if (prop.room==room && prop.solid) {
		if (count==boxes.size()) {
			// Fail closed if the authored room ever grows beyond the planning budget.
			boxes[0]=Bounds{};
			break;
		}
		boxes[count++]=IsekaiCastleInterior::Footprint(prop);
	}
	return boxes;
}

inline bool AlignedForCourtRoomDoor(Point feet,const Room& room) {
	const Point door=room.door;
	const bool south=door.z==room.inside.lower.z;
	const float depth=south ? feet.z-door.z : (feet.x-door.x)*(door.x==room.inside.lower.x ? 1.f : -1.f);
	const float across=south ? feet.x-door.x : feet.z-door.z;
	// Use the already authored centre lane and its two certified offsets, not
	// an exception that removes collision or widens the real room opening.
	return depth>=-1.43f && depth<=.65f && std::fabs(across)<=.38f;
}

inline std::optional<Point> PlanClosingRoomStep(Point feet,Point target,bool grounded,std::size_t room,
	CourtExteriorRoute& outside,CourtRoomRoute& inside) {
	if (room>=kRooms.size() || !OnCourtyardResponseFloor(feet,grounded) || GroundedClosingRoom(target,true)!=room) return {};
	if (const auto occupied=GroundedClosingRoom(feet,true)) {
		if (*occupied!=room) return {};
		if (const auto step=inside.Next(feet,target)) return step;
		// The opponent can be closer to a cabinet than the planning capsule
		// permits. Try reachable standing points without a cabinet in between.
		const auto boxes=CourtRoomSolids(room);
		constexpr std::array<std::array<float,2>,8> offsets{{{{1,0}},{{-1,0}},{{0,1}},{{0,-1}},
			{{.71f,.71f}},{{-.71f,.71f}},{{.71f,-.71f}},{{-.71f,-.71f}}}};
		for (const auto offset:offsets) {
			const Point p{target.x+.90f*offset[0],feet.y,target.z+.90f*offset[1]};
			bool screened=false;
			for (const auto& box:boxes) if (box && GatePathHits(p,target,*box,.025f)) { screened=true; break; }
			if (!screened) if (const auto step=inside.Next(feet,p)) return step;
		}
		return {};
	}
	const auto passage=IsekaiCastleInterior::RoomPassage(kRooms[room],0.f);
	if (AlignedForCourtRoomDoor(feet,kRooms[room])) return Point{passage.inside.x,feet.y,passage.inside.z};
	return outside.Next(feet,passage.outside);
}
}
