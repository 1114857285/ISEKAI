#pragma once

#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastlePerimeterChase.h"
#include "IsekaiCastleSiegeFlight.h"
#include "IsekaiCastleWorkApproach.h"

#include <optional>

namespace IsekaiCastleMap {

// Local metres: this is the same post contract for the fixture, its operator
// and admission measurements. Do not let an old floor or a decorative proxy
// substitute for the terrace which the selected visit actually published.
struct FixedStationSite {
	GateApproachWork body;
	Point operatorFeet;
	const char* deckName;
};
inline constexpr FixedStationSite kFixedCinderSite{kGateArc,kGateArcSeat,nullptr};
inline constexpr FixedStationSite kFixedBoltSite{
	{kBoltBatteryOrigin,kBoltBatteryCenter,kBoltBatteryHalf},
	{kBoltBatteryOrigin.x,kWallWalkY,.22f},"Cloudbreak.Curtain.1.Deck"};

inline constexpr char kHighridgeDefenseArcDeck[]="Highridge.DefenseArc.Deck";
inline constexpr FixedStationSite kHighridgeDefenseArc{
	{{-26.30f,kWallWalkY,2.36f},{0,.71f,0},{1.045f,.71f,1.315f}},
	{-26.30f,kWallWalkY,4.40f},kHighridgeDefenseArcDeck};
inline constexpr Bounds kHighridgeDefenseArcDeckBounds{{-30.80f,kWallWalkY-.18f,kFrontInnerZ},
	{-22.64f,kWallWalkY,5.52f}};
inline constexpr Bounds kHighridgeDefenseArcMasonry{{-30.80f,kCourtY-.30f,kFrontInnerZ},
	{-22.64f,kWallWalkY-.18f,5.52f}};
inline constexpr Point kDefenseArcDock{-29.15f,kWallWalkY,kFrontZ};
inline constexpr Point kDefenseArcService{kDefenseArcDock.x,kWallWalkY,kHighridgeDefenseArc.operatorFeet.z};
inline constexpr float kDefenseArcReach=42.f;

inline constexpr bool UsesMobileCinder(bool arc,bool attacker) { return arc && attacker; }

inline bool OnHighridgeDefenseArcDeck(Point p) {
	const auto b=kHighridgeDefenseArcDeckBounds;
	return std::fabs(p.y-b.upper.y)<=.18f && p.x>=b.lower.x && p.x<=b.upper.x && p.z>b.lower.z && p.z<=b.upper.z;
}

inline std::optional<Point> DefenseArcNextOperatorPoint(Point feet) {
	if (!AtPerimeterWalkHeight(feet)) return {};
	const auto b=kHighridgeDefenseArcDeckBounds;
	if (!OnHighridgeDefenseArcDeck(feet)) {
		if (feet.z<kFrontOuterZ || feet.z>kFrontInnerZ || feet.x<-32.f || feet.x>-20.14f) return {};
		if (std::fabs(feet.x-kDefenseArcDock.x)>.28f) return kDefenseArcDock;
		return kDefenseArcService;
	}
	return ApproachWorkSeat(feet,kHighridgeDefenseArc.operatorFeet,kHighridgeDefenseArc.body.Footprint(),
		kPerimeterRouteFootprint,WorkApproachStrip{b.lower.z+kPerimeterRouteFootprint,b.upper.z-.17f-kPerimeterRouteFootprint});
}

inline Point DefenseArcExitPoint(Point feet) {
	constexpr float tolerance=.28f;
	if (std::fabs(feet.x-kDefenseArcDock.x)<=tolerance) return kDefenseArcDock;
	if (feet.z>=kDefenseArcService.z-tolerance) return kDefenseArcService;
	const auto deck=kHighridgeDefenseArcDeckBounds;
	return ApproachWorkSeat(feet,kDefenseArcService,kHighridgeDefenseArc.body.Footprint(),kPerimeterRouteFootprint,
		WorkApproachStrip{deck.lower.z+kPerimeterRouteFootprint,deck.upper.z-.17f-kPerimeterRouteFootprint}).value_or(feet);
}

inline constexpr bool HighridgeDefenseArcCrew(const Slot& slot) {
	using namespace IsekaiCastleBattle;
	return !slot.player && slot.side==Side::Defenders && slot.zone==Zone::West &&
		slot.role==Role::EngineCrew && slot.formation==Formation::EngineDetail && slot.formationIndex==0;
}

constexpr std::array<Point,5> FixedStationFooting(const FixedStationSite& site) {
	const auto b=site.body.Footprint();
	const float x=(b.lower.x+b.upper.x)*.5f,z=(b.lower.z+b.upper.z)*.5f;
	const float dx=site.body.half.x*.72f,dz=site.body.half.z*.72f,y=b.lower.y;
	return {{{x,y,z},{x-dx,y,z-dz},{x+dx,y,z-dz},{x-dx,y,z+dz},{x+dx,y,z+dz}}};
}

inline bool FixedStationFirstSurface(std::uint64_t expectedOwner,std::uint64_t firstOwner,
	bool hit,bool expectedRole,float expectedY,float hitY,float normalY) {
	return hit && expectedRole && expectedOwner && expectedOwner==firstOwner &&
		std::isfinite(expectedY) && std::isfinite(hitY) && std::isfinite(normalY) &&
		std::fabs(hitY-expectedY)<=.024f && normalY>=.80f && normalY<=1.001f;
}

} // namespace IsekaiCastleMap
