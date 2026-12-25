#pragma once

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiHighridgeCourtyard.h"

// The two expanded maps have the same certified south entry fixtures and
// the first shared forecourt. The consumer supplies its own floor support.
namespace IsekaiCastleGroundDispersal {
using IsekaiCastleMap::Point;
using IsekaiCastleMap::kGateX;
using IsekaiCastleMap::kGateWidth;
using IsekaiCastleMap::kGateCourtExitZ;
using IsekaiCastleMap::kGateLaneEntrySlack;

// Two exits on the existing forecourt. The branch begins only after the
// already certified straight pass; there is no new entry into the castle.
inline constexpr float kBranchStartZ=kGateCourtExitZ-kGateLaneEntrySlack;
inline constexpr float kBranchEndZ=6.60f;
inline constexpr unsigned kLanesPerBranch=4;
inline constexpr float kFirstLaneOffset=kGateWidth*.5f+.65f,kLaneSpacing=.80f;
inline constexpr float kBranchOuterEdge=kFirstLaneOffset+kLaneSpacing*(kLanesPerBranch-1)+.65f;
static_assert(kLaneSpacing>=2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
struct CourtDischarge {
	float axis,startZ,endZ,firstLane,outerEdge;
	unsigned lanes;
};
inline constexpr CourtDischarge kGateDischarge{
	kGateX,kBranchStartZ,kBranchEndZ,kFirstLaneOffset,kBranchOuterEdge,kLanesPerBranch};
// The rubble lane meets the lower apron before the west court stair.
// Keep the east shoulder out of the main gate's westmost destination
// column even if both openings are in use at once.
inline constexpr unsigned kBreachDischargeLanes=static_cast<unsigned>(IsekaiCastleMap::kVerifiedBreachLanes.size());
inline constexpr float kBreachFirstLane=.65f;
inline constexpr float kBreachOutboard=kBreachFirstLane+kLaneSpacing*(kBreachDischargeLanes-1u);
inline constexpr CourtDischarge kBreachDischarge{IsekaiCastleMap::kBreachX,
	IsekaiCastleMap::GroundEntryExitZ(IsekaiCastleMap::CourtFront::WestBreach)-kGateLaneEntrySlack,
	IsekaiCastleMap::kCourtStairFront-.75f,kBreachFirstLane,kBreachOutboard,kBreachDischargeLanes};
static_assert(kGateX-(kFirstLaneOffset+kLaneSpacing*(kLanesPerBranch-1u))-
	(kBreachDischarge.axis+kBreachDischarge.outerEdge)>=2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
inline constexpr Point Landing(const CourtDischarge& plan,bool east,unsigned lane) {
	const float offset=plan.firstLane+kLaneSpacing*static_cast<float>(lane%plan.lanes);
	return {plan.axis+(east ? offset : -offset),IsekaiCastleMap::kCourtY,plan.endZ};
}
inline constexpr Point Landing(bool east,unsigned lane) {
	return Landing(kGateDischarge,east,lane);
}

template<class OnFloor,class Height>
std::optional<Point> ContinueOnVerifiedFloor(Point feet,bool committedEntry,bool verifiedOpen,bool grounded,
	unsigned stableRank,IsekaiCastleMap::CourtFront front,OnFloor onFloor,Height height) {
	const auto& plan=front==IsekaiCastleMap::CourtFront::Gate ? kGateDischarge : kBreachDischarge;
	if (!committedEntry || !verifiedOpen || !grounded ||
		!(feet.z>=plan.startZ && feet.z<plan.endZ-kGateLaneEntrySlack) ||
		!(std::fabs(feet.x-plan.axis)<=plan.outerEdge) || !onFloor(feet))
		return {};
	const bool east=feet.x==plan.axis ? (stableRank%2u)!=0u : feet.x>plan.axis;
	// Several spaced landings, not a single point for an entire half.
	auto target=Landing(plan,east,stableRank/2u);
	// If contact already carried the body outboard, do not funnel it
	// back into the middle. It can finish at its actual x.
	target.x=east ? std::max(target.x,feet.x) : std::min(target.x,feet.x);
	target.y=height(target);
	return onFloor(target) ? std::optional<Point>{target} : std::nullopt;
}

template<class OnFloor>
float ContactSqOnVerifiedFloor(Point feet,Point enemy,float range,OnFloor onFloor) {
	constexpr auto rejected=(std::numeric_limits<float>::infinity)();
	if (!onFloor(enemy) || !(range>0.f) || !std::isfinite(range) ||
		!(std::fabs(feet.y-enemy.y)<=.55f)) return rejected;
	const float dx=feet.x-enemy.x,dz=feet.z-enemy.z,sq=dx*dx+dz*dz;
	return sq<=range*range ? sq : rejected;
}
}

namespace IsekaiHighridgeGateDispersal {
using namespace IsekaiCastleGroundDispersal;
inline bool OnDischargeFloor(Point feet) { return IsekaiHighridgeCourtyard::OnFloor(feet); }
inline std::optional<Point> ContinueInside(Point feet,bool committedEntry,bool verifiedOpen,bool grounded,
	unsigned stableRank,IsekaiCastleMap::CourtFront front=IsekaiCastleMap::CourtFront::Gate) {
	return ContinueOnVerifiedFloor(feet,committedEntry,verifiedOpen,grounded,stableRank,front,
		OnDischargeFloor,IsekaiHighridgeCourtyard::SupportHeight);
}
inline float ContactSq(Point feet,Point enemy,float range) {
	return ContactSqOnVerifiedFloor(feet,enemy,range,OnDischargeFloor);
}
}
