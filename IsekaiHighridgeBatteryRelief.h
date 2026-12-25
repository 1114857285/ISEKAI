#pragma once

#include "IsekaiCastleStationHandoff.h"
#include "IsekaiHighridgePerimeter.h"

#include <string_view>

namespace IsekaiHighridgeBatteryRelief {
using IsekaiCastleMap::Point;
using IsekaiHighridgePerimeter::Course;

enum class Connection { Unobserved, Connected, OffDeck, NoLocalRoute };
struct Approach {
	Connection connection=Connection::Unobserved;
	Point next{};
	float meters=0.f;
};

// Only the known wall-walk family is eligible; room floors and stair treads
// are not perimeter links, even if they have the same Y or collider role.
inline bool NamedWallWalk(std::string_view name) {
	const auto indexed=[&](std::string_view prefix,std::string_view suffix) {
		if (name.size()<=prefix.size()+suffix.size() || name.substr(0,prefix.size())!=prefix ||
			name.substr(name.size()-suffix.size())!=suffix) return false;
		for (char c:name.substr(prefix.size(),name.size()-prefix.size()-suffix.size()))
			if (c<'0' || c>'9') return false;
		return true;
	};
	return name==IsekaiCastleMap::kHighridgeDefenseArcDeck || indexed("Cloudbreak.Curtain.",".Deck") ||
		indexed("SiegeTest.Curtain.",".Walk") || indexed("SiegeTest.Corner.",".Walk");
}

inline Approach Plan(const Course& course,Point feet,IsekaiCastleBattle::StationOperatorFooting support,bool onWallWalk) {
	using namespace IsekaiCastleMap;
	if (!IsekaiCastleBattle::CanUseStationFooting(support)) return {};
	if (!onWallWalk) return {Connection::OffDeck};
	const auto seat=kHighridgeDefenseArc.operatorFeet;
	// The shared fort route brings the crew to the real dock. Once on that
	// frontage, reuse the local pilot that stays clear of the machine body.
	if (const auto next=DefenseArcNextOperatorPoint(feet)) {
		const auto floorCost=[](Point a,Point b) { return std::fabs(a.x-b.x)+std::fabs(a.z-b.z); };
		const auto meters=floorCost(feet,*next)+floorCost(*next,seat);
		return {Connection::Connected,*next,meters};
	}
	const auto meters=course.Distance(feet,kDefenseArcDock);
	const auto next=course.Next(feet,kDefenseArcDock);
	const auto terrace=std::fabs(kDefenseArcDock.z-kDefenseArcService.z)+std::fabs(kDefenseArcService.x-seat.x);
	if (meters && next) return {Connection::Connected,*next,*meters+terrace};
	return {}; // a known wall collider outside the route is not evidence of a fall
}

constexpr bool VacatesStation(Approach approach,bool aliveAndEnabled,bool winding) {
	return !winding && (!aliveAndEnabled || approach.connection==Connection::OffDeck ||
		approach.connection==Connection::NoLocalRoute);
}
}
