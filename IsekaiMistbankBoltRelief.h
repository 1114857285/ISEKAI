#pragma once

#include "IsekaiCastleCrewRelief.h"
#include "IsekaiCastleCurtainArt.h"
#include "IsekaiMistbankDefenseBattery.h"

namespace IsekaiMistbankBoltRelief {
using namespace IsekaiCastleMap;
using IsekaiHighridgeBatteryRelief::Approach;
using IsekaiHighridgeBatteryRelief::Connection;
namespace Wall=IsekaiMistbankRampart;

constexpr bool UsesRoute(IsekaiSiegeTestMaps::Map map,bool boltEngine) {
	return map==IsekaiSiegeTestMaps::Map::City && boltEngine;
}

inline constexpr auto kOperatingDeck=CurtainSectionAt(1).deck;
inline constexpr auto kHull=kFixedBoltSite.body.Footprint();
inline constexpr auto kSeat=kFixedBoltSite.operatorFeet;
inline constexpr float kClear=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
inline constexpr WorkApproachStrip kAisle{kOperatingDeck.lower.z+kFrontParapetDepth+kClear,kOperatingDeck.upper.z-kClear};
inline constexpr std::array<Point,2> kEntries{{
	{kOperatingDeck.lower.x+kClear+kWorkCornerMargin,kWallWalkY,kFrontZ},
	{kOperatingDeck.upper.x-kClear-kWorkCornerMargin,kWallWalkY,kFrontZ}
}};

inline bool OnOperatingSpan(Point point) {
	return std::fabs(point.y-kWallWalkY)<=.18f &&
		point.x>=kOperatingDeck.lower.x && point.x<=kOperatingDeck.upper.x &&
		point.z>=kOperatingDeck.lower.z && point.z<=kOperatingDeck.upper.z;
}

inline float Meters(Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z); }

// Reuse the work-seat corner solver, including its final strip. Price the
// actual legs it generates instead of the straight distance through the gun.
inline Approach OnSpan(Point feet) {
	constexpr float cap=IsekaiCastleBattle::kMaxReplacementTravel;
	if (!OnOperatingSpan(feet)) return {}; // signed floor and authored bounds disagree
	if (!(Meters(feet,kSeat)<=cap)) return {Connection::NoLocalRoute};
	Approach route{Connection::Connected,kSeat,0.f};
	for (unsigned i=0;i<6;++i) { // one padded rectangle: four corners, escape and seat
		const auto next=ApproachWorkSeat(feet,kSeat,kHull,kClear,kAisle);
		if (!next || !OnOperatingSpan(*next)) break;
		const float leg=Meters(feet,*next);
		if (i==0) route.next=*next;
		route.meters+=leg;
		if (!(route.meters<=cap)) return {Connection::NoLocalRoute};
		if (Meters(*next,kSeat)<.001f) return route;
		if (leg<.001f) break;
		feet=*next;
	}
	return {}; // corner search could not establish a route; not proof of disconnection
}

inline Approach Plan(const Wall::WalkCourse& course,Point feet,IsekaiCastleBattle::StationOperatorFooting support,
	bool onWall,bool onOperatingDeck) {
	if (!IsekaiCastleBattle::CanUseStationFooting(support)) return {};
	if (!onWall) return {Connection::OffDeck};
	if (onOperatingDeck) return OnSpan(feet);
	Approach best{Connection::NoLocalRoute};
	bool measured=false, unresolved=false;
	for (const auto entry:kEntries) {
		const auto distance=course.Distance(feet,entry);
		if (!distance) continue;
		measured=true;
		if (!(*distance<=IsekaiCastleBattle::kMaxReplacementTravel)) continue;
		const auto next=course.Next(feet,entry);
		const auto local=OnSpan(entry);
		if (!next || local.connection==Connection::Unobserved) { unresolved=true; continue; }
		const float total=*distance+local.meters;
		if (local.connection==Connection::Connected && total<=IsekaiCastleBattle::kMaxReplacementTravel &&
			(best.connection!=Connection::Connected || total<best.meters))
			best={Connection::Connected,*next,total};
	}
	return best.connection==Connection::Connected || (measured && !unresolved) ? best : Approach{};
}
}
