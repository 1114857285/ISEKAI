#pragma once

#include "IsekaiSiegeHighridgeWardRoute.h"

namespace IsekaiHighridgeWardTrial {
using IsekaiCastleMap::Point;
enum class Case { Off, SameRoom, AroundWall };
inline constexpr Case Parse(std::wstring_view key) {
	return key==L"same-room" ? Case::SameRoom : key==L"around-wall" ? Case::AroundWall : Case::Off;
}
inline constexpr const char* Name(Case test) {
	return test==Case::SameRoom ? "same-room" : test==Case::AroundWall ? "around-wall" : "off";
}
inline constexpr std::size_t Forge=1;
inline Point ActorStart(Case test) {
	using namespace IsekaiSiegeCastleDetail;
	using namespace IsekaiSiegeTestMaps;
	if (test==Case::SameRoom) return {40.0f,kSites[Forge].floor+kFloorCap,35.3f};
	constexpr float x=51.f,z=36.6f;
	return {x,TriangleHeight(Map::Castle,x,z),z};
}
inline constexpr Point DefenderStart() {
	using namespace IsekaiSiegeCastleDetail;
	return {44.1f,kSites[Forge].floor+kFloorCap,36.15f};
}

// Cross the real door plane with the agreed standing capsule. A move from
// outside to inside somewhere else is not credited as a door traversal.
inline std::optional<std::size_t> CrossedForgeDoor(Point before,Point after) {
	using namespace IsekaiSiegeCastleDetail;
	const auto& forge=kSites[Forge];
	for (std::size_t i=0;i<forge.doorCount;++i) {
		const auto door=forge.doors[i];
		const float boundary=DoorBoundary(forge,door.edge);
		const bool along=AlongX(door.edge);
		const auto depth=[&](Point p){return ((along ? p.z : p.x)-boundary)*Inward(door.edge);};
		const auto u=depth(before),v=depth(after);
		if (!(u<=0.f && v>0.f)) continue;
		const auto axis=[&](Point p){return along ? p.x : p.z;};
		const float cross=IsekaiCastleMap::Blend(axis(before),axis(after),-u/(v-u));
		if (std::fabs(cross-door.axis)<=door.width*.5f-IsekaiSiegeHighridgeWard::Router::Clearance) return i;
	}
	return {};
}
}
