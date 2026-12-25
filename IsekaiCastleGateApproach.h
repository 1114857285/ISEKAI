#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiWorldUnits.h"

namespace IsekaiCastleMap {

struct GateApproachWork {
	Point origin, offset, half;
	constexpr Bounds Footprint() const {
		return {{origin.x+offset.x-half.x,origin.y+offset.y-half.y,origin.z+offset.z-half.z},
			{origin.x+offset.x+half.x,origin.y+offset.y+half.y,origin.z+offset.z+half.z}};
	}
};
inline constexpr Point kRamTransportCenter{0,1.21f,-.10f}, kRamTransportHalf{kRamBodyHalfWidth,1.21f,1.39f};
// The canopy is wider than the gate aperture on the right. Dock with the
// transport body outside the wall; only the animated ram head reaches in.
inline constexpr float kRamDockHullGap=.115f;
inline constexpr float kRamGateDockZ=kFrontOuterZ-kRamTransportCenter.z-kRamTransportHalf.z-kRamDockHullGap;
inline constexpr float kRamStrikeOriginZ=1.48f, kRamStrikeReach=1.84f, kRamStrikeGatePointZ=.016f;
inline constexpr GateApproachWork kGateRam{{kRamLaneX,kCourtY,kRamGateDockZ},kRamTransportCenter,kRamTransportHalf};
inline constexpr Point kGateRamSeat{kRamLaneX,kCourtY,kGateRam.origin.z+kRamCrewOffsetZ};
inline constexpr GateApproachWork kGateArc{{kCinderTrackX,kCourtY,-25.0f},{0,.71f,-.075f},{1.045f,.71f,1.315f}};
inline constexpr Point kGateArcSeat{kGateArc.origin.x,kCourtY,-27.12f};
inline constexpr std::array<float,4> kGateApproachLanes{{-2.45f,-1.65f,-.85f,-.05f}};
inline constexpr std::array<float,3> kGateMouthProbeOffsets{{-1.10f,0.f,1.10f}};
inline constexpr float kGateMergeZ = -7.15f, kGateClearMouthZ = -2.28f, kGateCourtExitZ = 3.20f;
inline constexpr float kBreachInsideExitZ = 2.20f;
inline constexpr float kBreachProbeOutsideZ=kFrontOuterZ-1.20f, kBreachProbeCourtZ=kFrontInnerZ+1.20f;
inline constexpr float kGateApproachSkin = .035f, kGateLaneEntrySlack = .18f;
enum class WorkSweepOccupancy { Unknown, InSweep, OutsideSweeps };
inline constexpr bool WorkLeftPassageSweeps(bool wasInSweep,WorkSweepOccupancy current) {
	return wasInSweep && current==WorkSweepOccupancy::OutsideSweeps;
}

// Coarse change detection only. This is the XZ envelope of the same
// bidirectional capsule lanes, not a substitute for their world queries.
template<class ScanLanes>
inline WorkSweepOccupancy ClassifyWorkPassage(const Bounds& box,float pad,ScanLanes scan) {
	const auto finite=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (!std::isfinite(pad) || !(pad>0.f) || !finite(box.lower) || !finite(box.upper) || !(box.lower.x<box.upper.x) ||
		!(box.lower.y<box.upper.y) || !(box.lower.z<box.upper.z)) return WorkSweepOccupancy::Unknown;
	return scan([&](float x,float fromZ,float toZ) {
		return box.lower.x<=x+pad && box.upper.x>=x-pad &&
			box.lower.z<=toZ+pad && box.upper.z>=fromZ-pad;
	}) ? WorkSweepOccupancy::InSweep : WorkSweepOccupancy::OutsideSweeps;
}
inline WorkSweepOccupancy ClassifyGateWorkPassage(const Bounds& box) {
	constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	return ClassifyWorkPassage(box,pad,[](auto intersects) {
		for (float x:kGateApproachLanes) if (intersects(x,kGateMergeZ,kGateCourtExitZ)) return true;
		for (float x:kGateMouthProbeOffsets) if (intersects(kGateX+x,kGateClearMouthZ,kGateCourtExitZ)) return true;
		return false;
	});
}
inline WorkSweepOccupancy ClassifyBreachWorkPassage(const Bounds& box,float radius,float skin) {
	if (!(radius>0.f) || !(skin>0.f)) return WorkSweepOccupancy::Unknown;
	return ClassifyWorkPassage(box,radius+skin,[](auto intersects) {
		// Inspect() uses these same axes for the floor rays, wall rays
		// and both capsule directions. Adjacent wall failures never arm a retry.
		for (float x:kVerifiedBreachLanes) if (intersects(kBreachX+x,kBreachProbeOutsideZ,kBreachProbeCourtZ)) return true;
		return false;
	});
}
static_assert(kBreachInsideExitZ-kGateLaneEntrySlack<=kBreachProbeCourtZ);
// The west-most marching lane and the east ground probe both clear the
// fully open leaves and curtain on the actual gate's bidirectional check.
inline constexpr float kGateCourtLaneMinX = kGateApproachLanes.front();
inline constexpr float kGateCourtLaneMaxX = kGateX+kGateMouthProbeOffsets.back();
inline constexpr bool InGateShoulder(Point feet) {
	return feet.x>kGateOpening.lower.x && feet.x<kGateOpening.upper.x &&
		(feet.x<kGateCourtLaneMinX || feet.x>kGateCourtLaneMaxX);
}
inline constexpr bool InCertifiedGateMouthColumn(Point feet) {
	return feet.z>=kGateClearMouthZ && feet.z<kGateCourtExitZ-kGateLaneEntrySlack &&
		feet.x>=kGateX+kGateMouthProbeOffsets.front() && feet.x<=kGateCourtLaneMaxX;
}
inline constexpr bool InBreachMouthColumn(Point feet) {
	// Use the rails of the existing bidirectional rubble probes. The
	// caller must still own a verified ground route and use its motor.
	return feet.z>=kBreachProbeOutsideZ && feet.z<kBreachInsideExitZ-kGateLaneEntrySlack &&
		feet.x>=kBreachX+kVerifiedBreachLanes.front() && feet.x<=kBreachX+kVerifiedBreachLanes.back() &&
		feet.y>=kCourtY-.18f && feet.y<=kCourtY+.18f;
}
inline constexpr Point ClearGateShoulder(Point feet) {
	// Target beyond the threshold: the ordinary motor stops .14 m
	// short and must still put the actual capsule inside the safe strip.
	constexpr float inset=.25f;
	const float x=feet.x<kGateCourtLaneMinX ? kGateCourtLaneMinX+inset : kGateCourtLaneMaxX-inset;
	return {x,feet.y,feet.z};
}

// A cheap conservative test for the authored fixed boxes only. The actual
// actor and transient obstacles are still handled by the normal capsule motor.
inline constexpr bool GatePathHits(Point from, Point to, Bounds box, float pad) {
	float lo = 0.f, hi = 1.f;
	const auto clip = [&](float start,float end,float lower,float upper) {
		const float delta = end-start;
		if (delta == 0.f) return start >= lower && start <= upper;
		float enter = (lower-start)/delta, leave = (upper-start)/delta;
		if (enter > leave) { const float swap=enter; enter=leave; leave=swap; }
		if (enter > lo) lo=enter;
		if (leave < hi) hi=leave;
		return lo <= hi;
	};
	return clip(from.x,to.x,box.lower.x-pad,box.upper.x+pad) &&
		clip(from.z,to.z,box.lower.z-pad,box.upper.z+pad);
}

inline constexpr Point GateTarget(unsigned column, Point feet, bool open, float clearance,bool useAuthoredArcBypass=true,
	bool preserveMouthColumn=false) {
	const float lane = kGateApproachLanes[column % kGateApproachLanes.size()];
	const auto target = [&](float x,float z) { return Point{x,feet.y,z}; };
	const bool inWestStrip = feet.x >= kGateApproachLanes.front()-kGateLaneEntrySlack &&
		feet.x <= kGateApproachLanes.back()+kGateLaneEntrySlack;
	// Past the ram, an actor already inside the clear mouth need not turn
	// back around it. The margin also excludes the fully swung open leaves.
	const float jambMargin = clearance+.20f;
	if (open) {
		// Once already at the cleared mouth, the old exterior formation is
		// no longer steering authority. Keep this actor's forward column
		// between the published center-sweep rails instead of cutting it
		// sideways across companions. This is still a normal motor target.
		if (preserveMouthColumn && InCertifiedGateMouthColumn(feet)) {
			const auto straight=target(feet.x,kGateCourtExitZ);
			if (!GatePathHits(feet,straight,kGateRam.Footprint(),clearance)) return straight;
		}
		// Just inside the portal, a shoulder pushed towards a leaf must
		// regain a tested lane before resuming forward travel. Do not
		// send it back out around the ram or cut diagonally across the leaf.
		if (feet.z>=kFrontZ && feet.z<kGateCourtExitZ-kGateLaneEntrySlack && InGateShoulder(feet))
			return ClearGateShoulder(feet);
		const auto exit = target(lane,kGateCourtExitZ);
		const auto ram = kGateRam.Footprint();
		const bool inMouth = feet.z >= ram.upper.z && feet.x > kGateOpening.lower.x+jambMargin &&
			feet.x < kGateOpening.upper.x-jambMargin && !GatePathHits(feet,exit,ram,clearance);
		if (inWestStrip || inMouth) return exit;
	}

	// Change sides behind the vehicle instead of cutting inward through its
	// hull. The merge is also south of the operating crew's standing position.
	if (feet.z > kGateMergeZ+kGateLaneEntrySlack)
		return target(feet.x,kGateMergeZ-.20f);
	const auto merge = target(lane,kGateMergeZ-(open ? 0.f : static_cast<float>(column/4)*1.10f));
	if (!useAuthoredArcBypass) return merge; // caller will steer on the current collision boxes
	const auto arc = kGateArc.Footprint();
	if (!GatePathHits(feet,merge,arc,clearance)) return merge;

	// The far-right columns or a diverted wing can also run into the arc
	// station on their way from the field. Route around its nearer end first.
	const bool fromSouth = feet.z <= kGateArc.origin.z;
	const float safeZ = fromSouth ? kGateArcSeat.z-2.f*clearance-.34f : arc.upper.z+clearance+.42f;
	// Shift laterally only once the whole capsule is beyond the end.
	if (fromSouth ? feet.z > safeZ+kGateLaneEntrySlack : feet.z < safeZ-kGateLaneEntrySlack)
		return target(feet.x,safeZ);
	return target(arc.lower.x-clearance-.42f,feet.z);
}

static_assert(GateTarget(0,{.40f,kCourtY,-1.5f},true,.375f,false,true).x==.40f);
static_assert(GateTarget(0,{.40f,kCourtY,-1.5f},true,.375f,false,false).x==kGateApproachLanes[0]);
static_assert(GateTarget(0,{.40f,kCourtY,-1.5f},false,.375f,false,true).z<kGateMergeZ);
static_assert(GateTarget(0,{.40f,kCourtY,-3.6f},true,.375f,false,true).z<kGateMergeZ);
static_assert(GateTarget(0,{.90f,kCourtY,-1.5f},true,.375f,false,true).x!=.90f);
}
