#pragma once

#include "CombatScopedGroundBurst.h"

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiHighridgeBatteryRelief.h"
#include "IsekaiMistbankRampart.h"

namespace IsekaiMistbankDefenseBattery {
namespace Wall=IsekaiMistbankRampart;
using namespace IsekaiCastleMap;
using IsekaiSiegeTestMaps::Map;
using IsekaiHighridgeBatteryRelief::Approach;
using IsekaiHighridgeBatteryRelief::Connection;
inline constexpr FixedStationSite kSite{Wall::kBatteryBody,{-36.45f,kWallWalkY,4.46f},Wall::kBatteryDeckName};

inline constexpr const FixedStationSite* Site(Map map) {
	return map==Map::Castle ? &kHighridgeDefenseArc : map==Map::City ? &kSite : nullptr;
}
inline bool NamedDeck(std::string_view name) {
	return name==Wall::kBatteryDeckName ||
		(name!=kHighridgeDefenseArcDeck && IsekaiHighridgeBatteryRelief::NamedWallWalk(name));
}

// Both the body and operator rail are mounted at the same site as the
// geometry. Distance is along the wall, never over the lower courtyard.
inline Approach Plan(const Wall::WalkCourse& course,Point feet,IsekaiCastleBattle::StationOperatorFooting support,
	bool onWall) {
	if (!IsekaiCastleBattle::CanUseStationFooting(support)) return {};
	if (!onWall) return {Connection::OffDeck};
	const auto meters=[](Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z); };
	const auto seat=kSite.operatorFeet;
	if (Wall::OnBatteryDeck(feet)) {
		constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
		const auto next=ApproachWorkSeat(feet,seat,Wall::kBatteryBodyFootprint,pad,
			WorkApproachStrip{Wall::kBatteryDeck.lower.z+pad,Wall::kBatteryDeck.upper.z-.28f-pad});
		return next ? Approach{Connection::Connected,*next,meters(feet,*next)+meters(*next,seat)} : Approach{};
	}
	const auto along=course.Distance(feet,Wall::kBatteryDock);
	const auto next=meters(feet,Wall::kBatteryDock)<=.26f ? std::optional{Wall::kBatteryService} :
		course.Next(feet,Wall::kBatteryDock);
	if (!along || !next) return {};
	// The available West detail only serves its own frontage. A route
	// which would circle the whole city after the breach is measured, but
	// outside this duty. Keep missing support and unmapped paths Unobserved:
	// only positive evidence may free a live incumbent's assignment.
	const float total=*along+meters(Wall::kBatteryDock,Wall::kBatteryService)+meters(Wall::kBatteryService,seat);
	if (*along>std::fabs(Wall::kAccess[0].stairX-kBreachBay.upper.x)+Wall::kDeckHalf)
		return {Connection::NoLocalRoute,{},total};
	return {Connection::Connected,*next,total};
}

inline constexpr std::array<IsekaiCastleBattle::CounterTarget,4> TargetOrder(
	const IsekaiCastleBattle::CounterThreats& facts) {
	using T=IsekaiCastleBattle::CounterTarget;
	// The straight-shot ballista keeps the usual ladder/arc order. This
	// battery favours the active west approach. The selector still checks
	// the real firing envelope and first solid for every candidate.
	return facts.ladders[0]<IsekaiCastleBattle::LadderThreat::Moving &&
		facts.ramCanAdvance && !facts.attackersHaveGateOrBreach ?
		std::array<T,4>{T::Ram,T::WestLadder,T::Arc,T::EastLadder} :
		std::array<T,4>{T::WestLadder,T::Ram,T::Arc,T::EastLadder};
}

// This is a target-selection policy, not a grant of any projectile damage.
// Keep a full existing burst footprint outside the curtain when the NPC selects it.
inline constexpr float kPressureRadius=CombatScopedGroundBurst::kDefenseBatteryRadius;
inline constexpr float kPressureAimSink=kGateApproachSkin;
inline constexpr std::size_t kPressureProbeBudget=3;
inline bool PressureGroundCandidate(Point feet,bool grounded,bool traversing) {
	return grounded && !traversing && std::isfinite(feet.x) && std::isfinite(feet.y) &&
		std::isfinite(feet.z) && feet.z+kPressureRadius<kFrontOuterZ;
}
inline float PressureDistanceSq(Point a,Point b) {
	const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
	return x*x+y*y+z*z;
}
template<class Friends,class Opponents>
unsigned ReadPressureCount(Point center,const Friends& friends,const Opponents& enemies) {
	constexpr float radiusSq=kPressureRadius*kPressureRadius;
	if (std::any_of(friends.begin(),friends.end(),[&](const auto& p) {
		return p && PressureDistanceSq(center,*p)<=radiusSq;
	})) return 0;
	const auto count=std::count_if(enemies.begin(),enemies.end(),[&](const auto& p) {
		return p && PressureDistanceSq(center,*p)<=radiusSq;
	});
	return count>1 ? static_cast<unsigned>(count) : 0;
}
inline bool PressureLandingMatches(Point intended,Point actual,bool currentTerrainGround) {
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	const auto dx=actual.x-intended.x,dz=actual.z-intended.z;
	return currentTerrainGround && dx*dx+dz*dz<=radius*radius && std::fabs(actual.y-intended.y)<=.075f;
}
}
