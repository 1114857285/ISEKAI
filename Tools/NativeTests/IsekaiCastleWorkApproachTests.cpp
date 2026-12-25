#include "../../IsekaiCastleWorkApproach.h"
#include "../../IsekaiCastleLadderApproach.h"
#include "../../IsekaiCastleSiegeFlight.h"

#include <cstdio>

namespace {
using namespace IsekaiCastleMap;
constexpr float pad=.34f+kGateApproachSkin;
unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("Work approach failure line %d: %s\n",__LINE__,#x); return false; } } while(false)

bool Walk(Point at,Point seat,Bounds hull,std::optional<WorkApproachStrip> strip={}) {
	for (unsigned step=0;step<360;++step) {
		if (std::hypot(at.x-seat.x,at.z-seat.z)<.32f) return true;
		const auto target=ApproachWorkSeat(at,seat,hull,pad,strip);
		CHECK(target && target->y==at.y);
		CHECK(!GatePathHits(at,*target,hull,pad));
		if (strip) CHECK(target->z>=strip->minZ && target->z<=strip->maxZ);
		const float d=std::hypot(at.x-target->x,at.z-target->z);
		CHECK(d>.14f);
		const float f=(std::min)(.14f,(std::max)(0.f,d-.14f))/d;
		at.x=Blend(at.x,target->x,f); at.z=Blend(at.z,target->z,f);
	}
	std::printf("Stalled at %.3f,%.3f for seat %.3f,%.3f\n",at.x,at.z,seat.x,seat.z);
	CHECK(false);
}

bool BothCrewCanGetAroundTheCarriage() {
	for (unsigned lane=0;lane<2;++lane) for (float z:{kLadderStagingZ,-20.f,-16.f,-10.f,-6.40f}) {
		const float x=kClimbingRoutes[lane].foot.x;
		const Bounds hull=WorkFootprint({x,kCourtY,z},{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ});
		for (float side:{-1.f,1.f}) {
			const Point seat{x+side*kLadderCrewX,kCourtY,z+kLadderCrewZ};
			const Point wrongSide{x-side*2.1f,kCourtY,seat.z};
			CHECK(GatePathHits(wrongSide,seat,hull,pad));
			CHECK(Walk(wrongSide,seat,hull));
			CHECK(Walk({x-.03f,kCourtY,hull.lower.z-1.6f},seat,hull));
			CHECK(Walk({x-.02f,kCourtY,hull.upper.z+1.2f},seat,hull));
			CHECK(Walk({x+side*1.78f,kCourtY+.1f,hull.lower.z-1.4f},seat,hull));
		}
	}
	return true;
}

bool FixedWorkAndWallSafety() {
	const Bounds ram=kGateRam.Footprint(), arc=kGateArc.Footprint();
	for (const auto& authored:{kGateRam,kGateArc}) {
		const bool isRam=authored.origin.z==kGateRam.origin.z;
		const auto seat=isRam ? kGateRamSeat : kGateArcSeat;
		const auto hull=isRam ? ram : arc;
		CHECK(Walk({authored.origin.x,kCourtY-.8f,hull.upper.z+2.f},seat,hull));
		CHECK(Walk({hull.upper.x+1.f,kCourtY,(hull.upper.z+hull.lower.z)*.5f},seat,hull));
		CHECK(Walk({hull.lower.x-1.f,kCourtY,(hull.upper.z+hull.lower.z)*.5f},seat,hull));
	}
	const Bounds bolt=WorkFootprint(kBoltBatteryOrigin,kBoltBatteryCenter,kBoltBatteryHalf);
	const Point seat{kBoltBatteryOrigin.x,kWallWalkY,.22f};
	const WorkApproachStrip strip{kFrontOuterZ+kFrontParapetDepth+pad,kFrontInnerZ-pad};
	CHECK(Walk({bolt.lower.x-1.f,kWallWalkY,-1.6f},seat,bolt,strip));
	CHECK(Walk({bolt.upper.x+1.f,kWallWalkY,-1.8f},seat,bolt,strip));
	CHECK(!ApproachWorkSeat({8,kWallWalkY,0},seat,bolt,pad,WorkApproachStrip{-.4f,.05f}));
	return true;
}

bool RejectInvalidPostButCanBackOutOfPartialOverlap() {
	const auto hull=kGateArc.Footprint();
	CHECK(!ApproachWorkSeat({0,2.4f,0},kGateArc.origin,hull,pad));
	const auto p=Point{hull.upper.x+.12f,kCourtY,-25.f};
	CHECK(GatePathHits(p,p,hull,pad));
	const auto exit=ApproachWorkSeat(p,kGateArcSeat,hull,pad);
	CHECK(exit && exit->x>p.x && exit->z==p.z);
	CHECK(!GatePathHits(*exit,*exit,hull,pad));
	CHECK(!ApproachWorkSeat(p,kGateArcSeat,{{},{1,1,0}},pad));
	return true;
}
}

int main() {
	if (!BothCrewCanGetAroundTheCarriage() || !FixedWorkAndWallSafety() || !RejectInvalidPostButCanBackOutOfPartialOverlap()) return 1;
	std::printf("Cloudbreak work approach: %u pure authored checks, no game or engine.\n",checks);
	return 0;
}
