#pragma once

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleMap {

inline constexpr float kAssaultApronAlignmentZ=kFrontOuterZ-.80f;

inline constexpr bool UsesCertifiedGroundCrossing(IsekaiSiegeTestMaps::Map map) {
	return map==IsekaiSiegeTestMaps::Map::Castle || map==IsekaiSiegeTestMaps::Map::City;
}

struct GroundAssaultIntent {
	std::optional<IsekaiCastleBattle::Approach> route;
	bool open=false;
	std::optional<Point> resumeWaypoint;
	LadderApronIntent apron{};
};

struct GroundAssaultGuideContext {
	bool preserveMouthColumn=false;
	bool committedCrossing=false;
};

inline bool AtCertifiedGroundMouth(Point feet,CourtFront front) {
	return front==CourtFront::Gate ? std::fabs(feet.y-kCourtY)<=.40f && InCertifiedGateMouthColumn(feet) :
		InBreachMouthColumn(feet);
}

// A tactical assignment authorizes an approach, not interruption of an
// already occupied crossing. The host supplies its own grounded occupancy
// and inner-exit leg; loss of the verified link still cancels either leg.
inline std::optional<IsekaiCastleBattle::Approach> CommittedGroundAssaultOrder(
	std::optional<IsekaiCastleBattle::Approach> prior,const IsekaiCastleBattle::Approaches& verified,
	Point feet,bool grounded,bool finishingCourtExit) {
	using namespace IsekaiCastleBattle;
	if (!grounded || !prior || !IsOpenGroundEntry(*prior,verified)) return {};
	const auto front=*prior==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
	return finishingCourtExit || AtCertifiedGroundMouth(feet,front) || OnGroundEntryThroat(feet,front,true) ? prior : std::nullopt;
}

// Release an exterior route selection, not an engaged crossing. The caller
// supplies the real verified-opening edge and settled floor classification.
inline bool MayRefreshGroundAssaultOrder(IsekaiCastleBattle::Approach prior,bool secondGroundApproachOpened,
	bool groundedOutside,Point feet,bool preserveCertifiedMouth=false) {
	using IsekaiCastleBattle::Approach;
	if (!secondGroundApproachOpened || !groundedOutside ||
		(prior!=Approach::Gate && prior!=Approach::Rubble)) return false;
	const auto front=prior==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
	return !OnGroundEntryThroat(feet,front,true) && !(preserveCertifiedMouth && AtCertifiedGroundMouth(feet,front));
}

// The assault file can wait to either side of the closed gate. Reserve the
// transport lane for planning only; there is no new physical box or immunity.
inline constexpr float kRamPlannerLateralBuffer=.50f;
inline constexpr float RamCrossingRail(bool startsEast) { return startsEast ? -31.60f : -33.30f; }
inline constexpr float kRamCrossingTailMargin=1.10f;
inline constexpr bool RamCrossingReleased(float certifiedRear,bool east) {
	return certifiedRear>RamCrossingRail(east)+kRamCrossingTailMargin;
}

class GateRamMusterRoute : public CastlePlanarRoute<LadderApronDomain,
	std::tuple_size_v<LadderApronRoute::Obstacles>+1> {
public:
	GateRamMusterRoute() : CastlePlanarRoute(Obstacles{}) {}
	static constexpr Bounds TransportLane(float rear=kRamCampZ-2.f) {
		const auto body=kGateRam.Footprint();
		return {{body.lower.x-kRamPlannerLateralBuffer,kCourtY,rear},{body.upper.x+kRamPlannerLateralBuffer,kCourtY+1.80f,kFrontOuterZ}};
	}
	bool Update(const LadderApronRoute::Obstacles& live,float rear=kRamCampZ-2.f) {
		Obstacles input{};
		std::copy(live.begin(),live.end(),input.begin());
		rear_=rear;
		lane_=TransportLane(rear);
		input.back()=lane_;
		return UpdateObstacles(input);
	}
	// The dedicated columns are formation tasks. This layer schedules only a
	// shared transverse passage; the locomotion solver still owns the motion.
	std::optional<Point> TrafficLeg(Point from,Point desired,unsigned stableSlot) {
		if (!LadderApronRoute::OnApron(from)) return desired;
		const bool east=from.x>=kRamLaneX;
		const bool destinationEast=desired.x>=kRamLaneX;
		const auto shoulder=[&](bool side,float extra=0.f) {
			return kRamLaneX+(side ? 1.f : -1.f)*(kRamTrafficShoulderOffset+extra);
		};
		const bool wantsOwnLane=destinationEast==east ||
			std::fabs(desired.x-kRamLaneX)<=kRamBodyHalfWidth+kRamPlannerLateralBuffer+Clearance;
		if (wantsOwnLane) {
			const float arrivingRail=RamCrossingRail(!east);
			if (destinationEast==east && RamCrossingReleased(rear_,!east) && std::fabs(from.z-arrivingRail)<=.28f &&
				std::fabs(from.x-kRamLaneX)<kRamTrafficShoulderOffset-.15f)
				return Next(from,{shoulder(east),from.y,arrivingRail});
			if (!LadderApronRoute::OnApron(desired)) return desired;
			if (!GatePathHits(from,desired,lane_,Clearance)) return Next(from,desired);
			desired.x=east ? (std::max)(desired.x,shoulder(east)) : (std::min)(desired.x,shoulder(east));
			return Next(from,desired);
		}
		const float rail=RamCrossingRail(east);
		if (!RamCrossingReleased(rear_,east)) {
			// Stable wide staging rows are on the originating side, never on the
			// vehicle center. Larger groups extend away from the crossover.
			const unsigned bay=stableSlot%6u, row=(stableSlot/6u)%12u;
			const Point wait{shoulder(east,1.42f+1.06f*static_cast<float>(bay)),from.y,
				rail-2.10f-1.05f*static_cast<float>(row)};
			return Next(from,wait);
		}
		const Point entry{shoulder(east),from.y,rail};
		const Point exit{shoulder(!east),from.y,rail};
		if (std::fabs(from.z-rail)<=.27f &&
			std::fabs(from.x-kRamLaneX)<=kRamTrafficShoulderOffset+.55f) return Next(from,exit);
		return Next(from,entry);
	}
private:
	Bounds lane_=TransportLane();
	float rear_=kRamCampZ-2.f;
};

inline std::optional<Point> GateRamMusterPost(const IsekaiCastleBattle::Slot& slot) {
	using namespace IsekaiCastleBattle;
	if (slot.player || slot.side!=Side::Attackers || slot.zone!=Zone::Gate || slot.role!=Role::Assault ||
		slot.formation!=Formation::AdvanceLine || slot.formationIndex>=36u) return {};
	const float x=RamMusterColumn(slot.formationIndex%6u);
	const float z=kGateMergeZ-.78f-static_cast<float>(slot.formationIndex/6u)*1.23f;
	return Point{x,SampleTerrainTriangle(x,z),z};
}

inline std::optional<Point> GateRamReserveCrewPost(const IsekaiCastleBattle::Slot& slot) {
	using namespace IsekaiCastleBattle;
	if (slot.player || slot.side!=Side::Attackers || slot.zone!=Zone::Gate || slot.role!=Role::EngineCrew ||
		slot.formation!=Formation::EngineDetail || slot.formationIndex>=4u) return {};
	// Off-duty sappers have signed waiting posts. The works system still
	// owns appointed operators and preempts these orders when assigning one.
	const float east=static_cast<float>(slot.formationIndex%2u);
	const float x=kRamLaneX+(east ? 1.f : -1.f)*(kRamTrafficShoulderOffset+1.40f);
	const float z=-19.6f-static_cast<float>(slot.formationIndex/2u)*1.25f;
	return Point{x,SampleTerrainTriangle(x,z),z};
}

// This is only the walking leg to an authored gate or breach. The caller's
// route receipt, seam checks and physical motor still own access to the court.
inline std::optional<Point> GuideGroundAssault(IsekaiCastleBattle::Approach entry,const IsekaiCastleBattle::Slot& slot,Point feet,
	bool gateOpen,bool breachOpen,const LadderApronRoute::Obstacles& liveWorks,LadderApronRoute& apron,GroundAssaultIntent& intent,
	GroundAssaultGuideContext context={}) {
	using IsekaiCastleBattle::Approach;
	if ((entry!=Approach::Gate && entry!=Approach::Rubble) || (entry==Approach::Rubble && !breachOpen) ||
		!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) || !InField(feet.x,feet.z)) { intent={}; return {}; }
	const bool open=entry==Approach::Gate ? gateOpen : breachOpen;
	if (intent.route!=entry || intent.open!=open) { intent={}; intent.route=entry; intent.open=open; }
	constexpr float pad=LadderApronRoute::Clearance;
	const bool outside=LadderApronRoute::OnApron(feet);
	const bool keepBreachColumn=context.preserveMouthColumn && entry==Approach::Rubble && InBreachMouthColumn(feet);
	if (!keepBreachColumn && outside && intent.resumeWaypoint) {
		const auto p=*intent.resumeWaypoint;
		const float dx=p.x-feet.x,dz=p.z-feet.z;
		// Completing a detour can temporarily cross the merge plane. Keep
		// its true waypoint instead of reissuing a retreat from the corner.
		if (dx*dx+dz*dz>kGateLaneEntrySlack*kGateLaneEntrySlack)
			if (const auto step=intent.apron.Step(apron,feet,p)) return step;
	}
	intent.resumeWaypoint.reset();
	const auto onApron=[&](Point destination) {
		const auto step=intent.apron.Step(apron,feet,destination);
		if (step && (step->x!=destination.x || step->z!=destination.z)) intent.resumeWaypoint=destination;
		return step;
	};
	// The approach's formation is no longer the steering authority once
	// contact shifts this grounded attacker against a jamb inside the opening.
	// Beyond the dock-clear marker, reuse the inner gate's shoulder correction
	// before ordinary forward steering, without reentering the apron queue.
	const bool recoverGateShoulder=entry==Approach::Gate && context.committedCrossing &&
		feet.z>=kGateClearMouthZ && feet.z<kFrontZ && InGateShoulder(feet) &&
		OnGroundEntryThroat(feet,CourtFront::Gate,gateOpen);
	const auto goal=entry==Approach::Gate ? (recoverGateShoulder ? ClearGateShoulder(feet) :
		GateTarget(slot.formationIndex,feet,gateOpen,pad,false,context.preserveMouthColumn)) :
		keepBreachColumn ? Point{feet.x,feet.y,kBreachInsideExitZ} : BreachTarget(slot.sideIndex,feet,pad,false);
	if (outside && LadderApronRoute::OnApron(goal)) return onApron(goal);

	// The corner solver never runs inside a throat. A clear, authorized
	// straight line retains its current clear column and exit rule.
	bool obstructed=false;
	for (const auto& solid:liveWorks) if (solid && GatePathHits(feet,goal,*solid,pad)) { obstructed=true; break; }
	if (!obstructed) { intent.apron={}; return goal; }
	// A local blockage never instructs someone already at the breach to
	// reverse into the apron detour. Contact and the normal motor still win.
	if (keepBreachColumn || !outside || goal.z<kFrontInnerZ || !open) return {};
	// Approach an already open lane from its outside end; never let a detour
	// create a lateral leg through the curtain or its jamb.
	const Point align{goal.x,feet.y,kAssaultApronAlignmentZ};
	for (const auto& solid:liveWorks) if (solid && GatePathHits(align,goal,*solid,pad)) return {};
	return onApron(align);
}

} // namespace IsekaiCastleMap
