#pragma once

#include "IsekaiHighridgeSideStairs.h"

namespace IsekaiHighridgeSideAssault {
using IsekaiCastleMap::Point;
using IsekaiHighridgePerimeter::Course;
using IsekaiHighridgeSideStairs::Traffic;

// Only bodies that can continue the floor fight count towards coverage.
// A side approach spends one of those commitments before it uses the tread.
struct CourtCoverage {
	bool contested=false;
	std::size_t ground=0,assignedToAscent=0;
	constexpr std::size_t Remaining() const { return ground>assignedToAscent ? ground-assignedToAscent : 0; }
	constexpr bool KeepApproach() const { return !contested || Remaining()>0; }
	constexpr bool ClaimApproach() const { return !contested || Remaining()>1; }
	constexpr bool LastSpare() const { return contested && Remaining()==2; }
	constexpr void Release() { if (assignedToAscent) --assignedToAscent; }
};

inline std::optional<std::size_t> TargetMouth(const Course& walls,Point enemy,bool mixedFronts) {
	using namespace IsekaiHighridgeSideStairs;
	if (!mixedFronts) return NearestDeckMouth(walls,enemy);
	if (const auto route=PlanDeckAccess(walls,enemy)) return route->lane;
	return {};
}

constexpr bool CanBorrowCourtAttacker(bool availableOnFloor,bool pursuitClaimed,bool actionFree) {
	return availableOnFloor && !pursuitClaimed && actionFree;
}

inline float RankLastSpare(float distance,float otherDistance) {
	return otherDistance<distance ? (std::numeric_limits<float>::infinity)() : distance;
}

// An unresolved actor in transit isn't enough to redirect the final push.
// Every remaining opponent must be grounded on an identified side tread.
constexpr bool CloseHeldSideTread(unsigned living,unsigned inTransit,unsigned confirmed,
	bool hostileOnLane,bool friendlyOnLane) {
	return living && living==inTransit && living==confirmed && hostileOnLane && !friendlyOnLane;
}

inline float SideTreadContactCost(std::size_t lane,bool ascend,float approachMeters,
	const IsekaiHighridgeSideStairs::TreadSpan& hostiles) {
	using namespace IsekaiHighridgeSideStairs;
	if (lane>=kCount || !hostiles.Occupied() || !std::isfinite(approachMeters) || approachMeters<0.f)
		return (std::numeric_limits<float>::infinity)();
	const auto entry=ascend ? Foot(lane) : Deck(lane);
	const float first=ascend ? hostiles.towardFoot : hostiles.towardDeck;
	return approachMeters+std::fabs(first-kStairs[lane].side*entry.x);
}
}
