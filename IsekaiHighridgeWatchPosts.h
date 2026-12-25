#pragma once

#include "IsekaiCastlePerimeterChase.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiSiegeTestMaps.h"
#include "IsekaiMistbankDefenseBattery.h"
#include "IsekaiMistbankBowSupply.h"

#include <optional>

namespace IsekaiHighridgeWatchPosts {
using IsekaiCastleMap::Point;
using IsekaiCastleBattle::Slot;
using IsekaiSiegeTestMaps::Map;

struct Post {
	Point feet;
	float outwardX;
	float FacingYaw() const { return outwardX*1.57079632679f; } // actor forward is local +Z
};

// Author two stations in the gaps of each long side curtain, south of the
// side stair landings. These are ordinary deck positions, not combat triggers.
// Reassign the outermost pair in each wing; keep the entry and gate companies.
inline std::optional<Post> Assigned(Map map,const Slot& slot) {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiSiegeTestMaps;
	if (map!=Map::Castle || slot.player || slot.side!=Side::Defenders ||
		slot.role!=Role::Archer || slot.formation!=Formation::WallWalk ||
		(slot.zone!=Zone::West && slot.zone!=Zone::East) ||
		(slot.formationIndex!=10u && slot.formationIndex!=11u)) return {};
	const bool west=slot.zone==Zone::West;
	const auto a=CastleWalls[west ? 1 : 7],b=CastleWalls[west ? 2 : 8];
	const unsigned gap=slot.formationIndex==10u ? 5u : west ? 10u : 11u;
	const float z=CurtainGapCenter((std::min)(a.z,b.z),gap);
	return Post{{a.x,IsekaiCastleMap::kWallWalkY,z},west ? -1.f : 1.f};
}

inline Point DeploymentFeet(Map map,const Slot& slot) {
	if (const auto post=Assigned(map,slot)) return post->feet;
	if (map==Map::City)
		if (const auto post=IsekaiMistbankBowSupply::Assigned(slot)) return post->feet;
	if (IsekaiCastleMap::HighridgeDefenseArcCrew(slot))
		if (const auto* site=IsekaiMistbankDefenseBattery::Site(map)) return site->operatorFeet;
	return IsekaiCastleMap::SpawnFeet(slot,IsekaiSiegeTestMaps::UsesCampCinder(map));
}

inline bool AtPost(Point p,const Post& post) {
	const float x=p.x-post.feet.x,z=p.z-post.feet.z;
	return IsekaiCastleMap::AtPerimeterWalkHeight(p) && x*x+z*z<=.28f*.28f;
}
}
