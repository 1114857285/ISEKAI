#pragma once

#include "IsekaiSiegeTestMaps.h"

// Keep the tactical outline (fixed original bodies) separate from authored
// tower appearance. These outboard towers are not another walkable level.
namespace IsekaiHighridgeBastion {
using IsekaiSiegeTestMaps::CastleWalls;
using IsekaiSiegeTestMaps::PlanPoint;
using IsekaiCastleMap::Bounds;

struct Plan {
	Bounds body;
	float roofTop;
};

constexpr Plan At(std::size_t i) {
	const auto a=CastleWalls[i-1],b=CastleWalls[i],c=CastleWalls[i+1];
	const float dx=b.z!=a.z ? (b.z>a.z ? -1.f : 1.f) : (c.z>b.z ? -1.f : 1.f);
	const float dz=b.x!=a.x ? (b.x>a.x ? 1.f : -1.f) : (c.x>b.x ? 1.f : -1.f);
	constexpr float r=7.6f*.5f,d=r+1.15f;
	const float x=b.x+dx*d,z=b.z+dz*d;
	return {{{x-r,-5.f,z-r},{x+r,11.4f,z+r}},14.2f};
}
}
