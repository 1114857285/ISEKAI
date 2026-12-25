#pragma once

#include "IsekaiSiegeTestMaps.h"

namespace IsekaiHighridgeWallJoints {
using IsekaiSiegeTestMaps::CastleWalls;
using IsekaiSiegeTestMaps::PlanPoint;
using IsekaiCastleMap::Bounds;

constexpr float Sign(float x) { return x>0.f ? 1.f : x<0.f ? -1.f : 0.f; }
struct Joint {
	PlanPoint from, corner, to;
	bool outer;
	std::array<Bounds,2> guards;
};

constexpr Joint At(std::size_t i) {
	const auto a=CastleWalls[i-1],b=CastleWalls[i],c=CastleWalls[i+1];
	const PlanPoint u{Sign(b.x-a.x),Sign(b.z-a.z)},v{Sign(c.x-b.x),Sign(c.z-b.z)};
	const bool outer=u.x*v.z-u.z*v.x<0.f;
	constexpr float t=IsekaiSiegeCastleDetail::kDeckHalfWidth,y=IsekaiCastleMap::kWallWalkY;
	const float w=outer ? .38f : .25f, h=y+(outer ? .56f : .98f);
	// On the outside of the turn, each rail continues in the direction of
	// its own wall. A flush joint meets the opposite rail without overlap.
	const auto leg=[&](PlanPoint along,PlanPoint side,float length) {
		const PlanPoint p{b.x+side.x*(t-w),b.z+side.z*(t-w)};
		const PlanPoint q{b.x+side.x*t+length*along.x,b.z+side.z*t+length*along.z};
		return Bounds{{std::min(p.x,q.x),y,std::min(p.z,q.z)},
					  {std::max(p.x,q.x),h,std::max(p.z,q.z)}};
	};
	return {u,b,v,outer,{leg(u,{-v.x,-v.z},t),leg({-v.x,-v.z},u,t-w)}};
}

constexpr bool ValidateAuthoredJoints() {
	constexpr float t=IsekaiSiegeCastleDetail::kDeckHalfWidth,kTol=.0001f;
	for (std::size_t i=1;i+1<std::size(CastleWalls);++i) {
		const auto p=At(i);
		const auto& a=p.guards[0];
		const auto& b=p.guards[1];
		// Both legs stay on the native deck and outside the center clearance.
		// Adjacent plan boxes meet flush, staying out of existing straight guards.
		for (const auto& leg:p.guards) {
			if (leg.lower.x<p.corner.x-t-kTol || leg.upper.x>p.corner.x+t+kTol ||
				leg.lower.z<p.corner.z-t-kTol || leg.upper.z>p.corner.z+t+kTol) return false;
			if (leg.lower.x<p.corner.x+1.35f && leg.upper.x>p.corner.x-1.35f &&
				leg.lower.z<p.corner.z+1.35f && leg.upper.z>p.corner.z-1.35f) return false;
		}
		const float x=std::min(a.upper.x,b.upper.x)-std::max(a.lower.x,b.lower.x);
		const float z=std::min(a.upper.z,b.upper.z)-std::max(a.lower.z,b.lower.z);
		if (x<-kTol || z<-kTol || (x>kTol && z>kTol) || (x<kTol && z<kTol)) return false;
	}
	return true;
}
static_assert(ValidateAuthoredJoints());
}
