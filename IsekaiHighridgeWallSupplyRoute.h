#pragma once

#include "IsekaiCastleWallSupply.h"
#include "IsekaiHighridgePerimeter.h"

namespace IsekaiHighridgeWallSupplyRoute {
using IsekaiCastleMap::Point;
using IsekaiHighridgePerimeter::Course;
using IsekaiCastleMap::kWallSupplySites;

// Set back from the narrow rack lane: a rear archer can arrive here without
// occupying either a collecting archer's seat or the supply aisle.
inline constexpr Point Connector(std::size_t wing) {
	const auto mouth=kWallSupplySites[wing].mouth;
	return {mouth.x+(wing==0 ? -2.20f : 2.20f),mouth.y,IsekaiCastleMap::kFrontZ};
}
inline std::optional<std::size_t> ChooseRack(const Course& course,Point feet,const std::array<bool,2>& available) {
	if (!course.OnExtendedDeck(feet)) return {};
	std::optional<std::size_t> best;
	float cost=(std::numeric_limits<float>::infinity)();
	for (std::size_t wing=0;wing<available.size();++wing) if (available[wing])
		if (const auto distance=course.Distance(feet,Connector(wing)); distance && *distance<cost) {
			cost=*distance;
			best=wing;
		}
	return best;
}
inline std::optional<Point> ReturnPost(const Course& course,std::optional<Point> departure,
	std::optional<Point> assignedWatch) {
	// An actor rerouted to a different crate or knocked into the front
	// lane did not change its authored watch assignment.
	if (assignedWatch && course.OnExtendedDeck(*assignedWatch)) return assignedWatch;
	if (departure && course.OnExtendedDeck(*departure)) return departure;
	return {};
}
inline std::optional<Point> ReturnStep(const Course& course,std::size_t wing,Point feet,Point post,bool joined) {
	if (wing>=kWallSupplySites.size() || !course.OnExtendedDeck(post)) return {};
	return course.Next(feet,joined ? post : Connector(wing));
}
inline float IndependentReturnBudget(const Course& course,Point feet,Point post,float speed) {
	if (!(speed>0.f) || !std::isfinite(speed)) return 0.f;
	const auto length=course.Distance(feet,post);
	// This budget belongs to travel AFTER releasing the box. The 44 s
	// boxed lane lease is unchanged, not renewed by an external patrol.
	return length ? (*length+4.f)/speed+6.f : 0.f;
}
}
