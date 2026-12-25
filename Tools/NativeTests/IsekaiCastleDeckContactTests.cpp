#include "../../IsekaiCastleDeckContact.h"
#include "../../IsekaiCastleMapLayout.h"

#include <cstdio>
#include <limits>

namespace {
using namespace IsekaiCastleBattle;
using CharacterBodyContact::Point;
using CharacterBodyContact::Body;
unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("Deck contact failure line %d: %s\n",__LINE__,#x); return false; } } while (false)

bool SupportGateIsLocalToPairCorrection() {
	CHECK(IsStandingContactFloor(8.4f,true,41,8.4f,1));
	CHECK(!IsStandingContactFloor(8.4f,false,41,8.4f,1));
	CHECK(!IsStandingContactFloor(8.4f,true,0,8.4f,1));
	CHECK(!IsStandingContactFloor(8.4f,true,41,2.40f,1));
	CHECK(!IsStandingContactFloor(8.4f,true,41,8.70f,1)); // pair solver is not a stair motor
	CHECK(!IsStandingContactFloor(8.4f,true,41,8.4f,.40f));
	CHECK(!IsStandingContactFloor(8.4f,true,41,std::numeric_limits<float>::quiet_NaN(),1));
	const auto supported=[](Point p) { return p.x>=0 && std::fabs(p.y-8.4f)<.001f; };
	CHECK(SupportedContactShare({0,2.4f,0},1,0,.5f,supported)==.5f); // already off the deck
	CHECK(SupportedContactShare({1,8.4f,0},1,0,.50f,supported)==.50f);
	CHECK(SupportedContactShare({1,8.4f,0},1,0,0.f,supported)==0.f);
	CHECK(SupportedContactShare({1,8.4f,0},1,0,std::numeric_limits<float>::infinity(),supported)==0.f);
	return true;
}

bool RealWingEdgesGiveContactToTheFreeNeighbor() {
	using namespace IsekaiCastleMap;
	for (unsigned i=6;i<=7;++i) {
		const auto& wing=kCurtainSolids[i];
		const float x=(wing.lower.x+wing.upper.x)*.5f, edge=wing.upper.z;
		const auto atEdge=[](Point p,const Bounds& deck) {
			// This test exercises author geometry, not a runtime floor ray.
			return p.x>=deck.lower.x && p.x<=deck.upper.x && p.z>=deck.lower.z && p.z<=deck.upper.z &&
				IsStandingContactFloor(p.y,true,6,deck.upper.y,1);
		};
		for (float gutter : {.001f,.020f,.070f,.150f}) {
			const Point aAt{x,wing.upper.y,edge-gutter}, bAt{x,wing.upper.y,edge-gutter-.35f};
			Body a{aAt,aAt,.34f,1.8f,42},b{bAt,bAt,.34f,1.8f,7};
			const auto c=CharacterBodyContact::Detect(a,b);
			CHECK(c.correction>.32f && c.nz>.99f);
			CHECK(aAt.z+c.correction*.5f>edge); // old unconstrained split leaves support
			CharacterBodyContact::Separate(a,b,c,[&](Body& body,float nx,float nz,float share) {
				const float n=SupportedContactShare(body.end,nx,nz,share,[&](Point p){ return atEdge(p,wing); });
				body.end.x+=nx*n; body.end.z+=nz*n;
				return n;
			});
			CHECK(atEdge(a.end,wing) && atEdge(b.end,wing));
			CHECK(a.end.y==aAt.y && b.end.y==bAt.y);
			CHECK(CharacterBodyContact::Depth(a,b)<.00001f);
			CHECK(bAt.z-b.end.z>c.correction*.5f);
		}
	}
	return true;
}

bool IntermediateHoleAndLongCorrectionAreBounded() {
	const auto planks=[](Point p) { return p.x<.215f || p.x>.51f; };
	float beforeHole=SupportedContactShare({},1,0,.72f,planks);
	CHECK(beforeHole>.14f && beforeHole<.215f);
	unsigned rays=0;
	const float limit=SupportedContactShare({},1,0,20.f,[&](Point){ ++rays; return true; });
	CHECK(limit==kContactRouteSampleMeters*kContactRouteSamples && rays==kContactRouteSamples+1);
	rays=0;
	const auto none=SupportedContactShare({},1,0,20.f,[&](Point p){ ++rays; return p.x<.004f; });
	CHECK(none==0.f && rays<=kContactRouteSamples+kContactEdgeRefinements+2);
	return true;
}

bool RealBodiesBlockTheLadderWithoutReachingAcrossLanes() {
	const Point enemy{0,8.40f,0};
	const Body guard{enemy,enemy,.34f,1.80f,7};
	const auto clear=[&](Point a,Point b){ return LadderActorSegmentClear({a,b,.37f,1.80f,8},guard); };
	CHECK(!clear({.73f,8.4f,0},{.69f,8.4f,0})); // defender at the dismount
	CHECK(clear({.73f,8.4f,0},{.78f,8.4f,0}));
	CHECK(!clear({.60f,8.4f,0},{.60f,8.4f,0})); // blocked reservation or landing
	CHECK(!clear({.60f,8.4f,0},{.58f,8.4f,0}));
	CHECK(clear({.60f,8.4f,0},{.63f,8.4f,0})); // escape an existing legal knockback overlap
	CHECK(clear({1.32f,8.39f,0},{1.32f,8.42f,0})); // 2 actual lanes; no cross lane interference
	CHECK(clear({0,2.4f,0},{0,2.42f,0})); // a floor below the defender
	CHECK(!clear({0,6.59f,0},{0,6.63f,0})); // crown rises into feet of the defender
	CHECK(!clear({-1.2f,8.4f,.69f},{1.2f,8.4f,.69f})); // even an endpoint-clear graze blocks
	return true;
}
}

int main() {
	if (!SupportGateIsLocalToPairCorrection() || !RealWingEdgesGiveContactToTheFreeNeighbor() ||
		!IntermediateHoleAndLongCorrectionAreBounded() || !RealBodiesBlockTheLadderWithoutReachingAcrossLanes()) return 1;
	std::printf("Cloudbreak supported crowd contact: %u pure author/rule checks; no scene or physics backend.\n",checks);
	return 0;
}
