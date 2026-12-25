#pragma once

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleLadderApronRoute.h"

namespace IsekaiCastleMap {

inline constexpr float kGuardReentryAlignZ=kFrontOuterZ-.80f;

inline bool OnGuardRecoveryFrontage(Point feet) {
	return std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z) &&
		feet.x>=kCurtainSolids[0].lower.x-.20f && feet.x<=kCurtainSolids[1].upper.x+.20f &&
		feet.z>=kClimbingRoutes[0].staging.z-6.f && feet.z<kCourtGuardFront &&
		std::fabs(feet.y-kCourtY)<=.65f;
}

struct GuardReentryStep {
	CourtFront front;
	Point goal;
};
struct GuardReentryLane { CourtFront front; float x; };

// Once in a verified opening, shoulder contact can displace a soldier
// between staging lanes. Keep its actual X only in the clear passage;
// the apron waypoints and the native capsule motor still own navigation.
inline bool GuardThroatColumnFits(Point feet,CourtFront front) {
	constexpr float clearance=LadderApronRoute::Clearance;
	if (!(std::fabs(feet.y-kCourtY)<=.40f &&
		std::fabs(feet.x-CourtFrontX(front))<CourtOpeningHalf(front)-clearance)) return false;
	// Retain the existing west lane's arrival tolerance, without opening
	// the east shoulder occupied by the swung gate leaf.
	return front!=CourtFront::Gate ||
		(feet.x>=kGateCourtLaneMinX-kGateLaneEntrySlack && feet.x<=kGateCourtLaneMaxX);
}

inline bool GuardThroatTravelClear(Point feet,float goalZ,CourtFront front,
	const LadderApronRoute::Obstacles& liveWorks) {
	if (!GuardThroatColumnFits(feet,front)) return false;
	const Point goal{feet.x,feet.y,goalZ};
	for (const auto& box:liveWorks) if (box && GatePathHits(feet,goal,*box,LadderApronRoute::Clearance)) return false;
	return true;
}

// This is an inward intent for an already displaced defender, not a sortie
// route. The native capsule motor still owns the move and every contact.
inline std::optional<GuardReentryStep> PlanGuardReentry(Point feet,bool grounded,bool gateOpen,bool breachOpen,
	const LadderApronRoute::Obstacles& liveWorks,LadderApronRoute& apron,
	std::optional<GuardReentryLane> preferred={}) {
	if (!grounded || !OnGuardRecoveryFrontage(feet) || (!gateOpen && !breachOpen)) return std::nullopt;
	constexpr float clearance=LadderApronRoute::Clearance;
	constexpr float laneSlack=.18f; // Stock local station stops .14 m from the goal.
	const auto clear=[&](Point goal) {
		for (const auto& box:liveWorks) if (box && GatePathHits(feet,goal,*box,clearance)) return false;
		return true;
	};
	const auto lanes=[&](auto visit) {
		if (gateOpen) for (const auto x:kGateApproachLanes) visit(CourtFront::Gate,x,kGateCourtExitZ);
		if (breachOpen) for (const auto offset:kVerifiedBreachLanes)
			visit(CourtFront::WestBreach,kBreachX+offset,kBreachInsideExitZ);
	};
	std::optional<GuardReentryStep> next;
	if (feet.z>=kFrontOuterZ) {
		// It is too late to choose a column or an alternative opening here.
		for (const auto front:{CourtFront::Gate,CourtFront::WestBreach}) {
			const bool open=front==CourtFront::Gate ? gateOpen : breachOpen;
			const float exit=GroundEntryExitZ(front);
			if (open && GuardThroatTravelClear(feet,exit,front,liveWorks))
				return GuardReentryStep{front,{feet.x,feet.y,exit}};
		}
		return {};
	}
	if (feet.z>=kGuardReentryAlignZ-laneSlack) {
		lanes([&](CourtFront front,float x,float exitZ) {
			if (next || std::fabs(feet.x-x)>laneSlack) return;
			const Point exit{feet.x,feet.y,exitZ};
			if (GuardThroatTravelClear(feet,exitZ,front,liveWorks)) next=GuardReentryStep{front,exit};
		});
		if (next) return next;
	}
	if (!LadderApronRoute::OnApron(feet)) {
		// Beside the outside face but not aligned: back into the open apron
		// first. Inside a throat, never move sideways through its jamb.
		const Point retreat{feet.x,feet.y,kGuardReentryAlignZ};
		if (feet.z<kFrontOuterZ && clear(retreat)) {
			const auto dx=std::fabs(feet.x-kGateX),bx=std::fabs(feet.x-kBreachX);
			return GuardReentryStep{gateOpen && (!breachOpen || dx<=bx) ? CourtFront::Gate : CourtFront::WestBreach,retreat};
		}
		return std::nullopt;
	}
	const auto approach=[&](CourtFront front,float x,float exitZ)->std::optional<GuardReentryStep> {
		const Point alignment{x,feet.y,kGuardReentryAlignZ};
		const Point exit{x,feet.y,exitZ};
		for (const auto& box:liveWorks) if (box && GatePathHits(alignment,exit,*box,clearance)) return {};
		if (const auto step=apron.Next(feet,alignment)) return GuardReentryStep{front,*step};
		return {};
	};
	// A formed reserve has a lane to fall back through. Keep that lane
	// while verified and reachable, but not at the cost of stranding it.
	// The continuity rule above still wins once it is inside any throat.
	if (preferred) {
		lanes([&](CourtFront front,float x,float exitZ) {
			if (front==preferred->front && x==preferred->x) next=approach(front,x,exitZ);
		});
		if (next) return next;
	}
	float best=(std::numeric_limits<float>::infinity)();
	lanes([&](CourtFront front,float x,float exitZ) {
		const float distance=std::fabs(x-feet.x);
		if (distance>=best) return;
		if (const auto step=approach(front,x,exitZ)) {
			next=step;
			best=distance;
		}
	});
	return next;
}

} // namespace IsekaiCastleMap
