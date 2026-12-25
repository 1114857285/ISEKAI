#pragma once

#include "IsekaiCastleClosingOrders.h"
#include "IsekaiCastleGuardReentry.h"
#include "IsekaiCastleBattleHud.h"

namespace IsekaiCastleMap {

inline constexpr unsigned kCounterpushMax=6, kCounterpushGarrison=10, kCounterpushGuardMinimum=3;
inline constexpr float kCounterpushOuterZ=kFrontOuterZ-7.5f;
inline constexpr float kCounterpushFrontHalfWidth=4.75f;
inline constexpr float kCounterpushRallyDepth=14.0f;

struct CounterpushFacts {
	IsekaiCastleBattle::FrontPopulation front{};
	struct Opening { bool usable=false; unsigned outsideThreats=0, postedGuards=0, availableGuards=0, readyReserves=0; };
	std::array<Opening,2> openings{};
	bool attackerInGroundPassage=false;
};

inline void ObserveCounterpushGuard(CounterpushFacts& facts,CourtGuardDuty duty,Point feet,
	bool grounded,bool readyToHold) {
	// A position can confirm arrival only for a guard who can still hold it.
	// Both staging and active-sortie recall consume the same garrison sample.
	if (!readyToHold || !OnCourtyardResponseFloor(feet,grounded)) return;
	auto& opening=facts.openings[static_cast<unsigned>(duty.front)];
	++opening.availableGuards;
	const auto post=CourtGuardPost(duty);
	if (std::hypot(feet.x-post.x,feet.z-post.z)<1.05f) ++opening.postedGuards;
}

inline constexpr unsigned kCounterpushReserveMinimum=3;
inline bool CounterpushHasLaunchContext(const IsekaiCastleBattle::FrontPopulation& n) {
	return !n.courtAttackers && !n.wallAttackers && !n.transitingAttackers &&
		n.attackers>0 && n.outsideAttackers==n.attackers && n.defenders>=20 && n.defenders*5u>=n.attackers*8u &&
		n.courtDefenders+n.wallDefenders>=kCounterpushGarrison+kCounterpushMax && n.wallDefenders>=2;
}
inline bool CounterpushHasContact(const CounterpushFacts::Opening& a) {
	return a.usable && a.outsideThreats>0 && a.outsideThreats<=kCounterpushMax;
}
inline bool CounterpushGroundPassageOccupied(Point feet,bool grounded,bool gateVerified,bool breachVerified) {
	return grounded && (OnGroundEntryThroat(feet,CourtFront::Gate,gateVerified) ||
		OnGroundEntryThroat(feet,CourtFront::WestBreach,breachVerified));
}
inline bool CounterpushHomeThreatened(const CounterpushFacts& facts) {
	const auto& n=facts.front;
	return facts.attackerInGroundPassage || n.courtAttackers || n.wallAttackers || n.transitingAttackers;
}
inline bool CounterpushCanPrepare(const CounterpushFacts& facts) {
	return !CounterpushHomeThreatened(facts) && CounterpushHasLaunchContext(facts.front);
}

// Each of the three lanes accepts two members. Allow a later lane to move
// an earlier, flexible member to a second choice so the same few reserves
// cannot produce a false "no file" on narrow or uneven approaches.
template<std::size_t N>
std::array<std::size_t,kCounterpushMax> MatchCounterpushFile(const std::array<std::array<float,3>,N>& costs) {
	std::array<std::size_t,kCounterpushMax> result{};
	result.fill(N);
	std::array<std::array<std::size_t,N>,3> ranked{};
	std::array<std::size_t,3> counts{};
	for (std::size_t lane=0;lane<counts.size();++lane) {
		for (std::size_t actor=0;actor<N;++actor)
			if (std::isfinite(costs[actor][lane])) ranked[lane][counts[lane]++]=actor;
		std::sort(ranked[lane].begin(),ranked[lane].begin()+counts[lane],[&](auto a,auto b) {
			return costs[a][lane]!=costs[b][lane] ? costs[a][lane]<costs[b][lane] : a<b;
		});
	}
	std::array<std::size_t,N> actorRank{};
	actorRank.fill(kCounterpushMax);
	for (std::size_t rank=0;rank<result.size();++rank) {
		std::array<bool,kCounterpushMax> seen{};
		const auto augment=[&](auto&& self,std::size_t slot)->bool {
			if (seen[slot]) return false;
			seen[slot]=true;
			const auto lane=slot%counts.size();
			for (std::size_t i=0;i<counts[lane];++i) {
				const auto actor=ranked[lane][i];
				if (actorRank[actor]!=kCounterpushMax) continue;
				actorRank[actor]=slot;
				result[slot]=actor;
				return true;
			}
			for (std::size_t i=0;i<counts[lane];++i) {
				const auto actor=ranked[lane][i],prior=actorRank[actor];
				if (!self(self,prior)) continue;
				actorRank[actor]=slot;
				result[slot]=actor;
				return true;
			}
			return false;
		};
		augment(augment,rank);
	}
	return result;
}

// Hysteresis for the castle's reserve only; individual movement/combat stays
// with the ordinary ECS. The same open front must remain favorable for 3 s.
class CounterpushDecision {
public:
	// Also called before the sparse decision cadence, so nobody receives
	// another outward order on the step when a real entry becomes occupied.
	void ProtectOccupiedHome(const CounterpushFacts& facts) {
		if (!CounterpushHomeThreatened(facts)) return;
		if (front_) Recall();
		else {
			guardFront_.reset();
			candidate_.reset();
			favorable_=0.f;
		}
	}
	void Advance(const CounterpushFacts& f,float dt,bool detachmentHome) {
		if (!std::isfinite(dt) || dt<=0.f) return;
		ProtectOccupiedHome(f);
		const auto& n=f.front;
		if (front_) {
			const auto& own=f.openings[static_cast<unsigned>(*front_)];
			activeSeconds_+=dt;
			if (!recalling_ && (!own.usable || !own.outsideThreats || own.outsideThreats>kCounterpushMax ||
				own.postedGuards<2 || n.courtDefenders+n.wallDefenders<kCounterpushGarrison ||
				n.defenders*4u<n.attackers*5u || activeSeconds_>18.f)) recalling_=true;
			if (recalling_ && detachmentHome) EndSortie();
			return;
		}
		cooldown_=(std::max)(0.f,cooldown_-dt);
		std::optional<CourtFront> next, assemble;
		if (cooldown_<=0.f && CounterpushCanPrepare(f)) {
			for (std::size_t i=0;i<2;++i) {
				const auto& a=f.openings[i];
				if (!CounterpushHasContact(a) || a.readyReserves<kCounterpushReserveMinimum) continue;
				const auto front=static_cast<CourtFront>(i);
				if (a.postedGuards>=kCounterpushGuardMinimum &&
					(!next || f.openings[static_cast<unsigned>(*next)].outsideThreats>a.outsideThreats)) next=front;
				if (a.availableGuards>=kCounterpushGuardMinimum &&
					(!assemble || f.openings[static_cast<unsigned>(*assemble)].outsideThreats>a.outsideThreats)) assemble=front;
			}
		}
		// Preparation keeps only the assigned gate guards inside. An opening
		// never accumulates dispatch time until those guards actually arrive.
		guardFront_=next ? next : assemble;
		if (!next || candidate_!=next) { favorable_=0.f; candidate_=next; }
		if (next && (favorable_+=dt)>=3.f) {
			front_=next; activeSeconds_=0.f; recalling_=false;
		}
	}
	void Recall() { if (front_) recalling_=true; }
	bool EndIfDetachmentLost(bool hasLivingMember) {
		if (!front_ || hasLivingMember) return false;
		EndSortie();
		return true;
	}
	std::optional<CourtFront> Front() const { return front_; }
	std::optional<CourtFront> GuardFront() const { return front_ ? front_ : guardFront_; }
	bool Recalling() const { return recalling_; }
	IsekaiCastleBattle::CounterpushNotice Notice() const {
		using N=IsekaiCastleBattle::CounterpushNotice;
		if (front_) {
			if (recalling_) return N::Recall; // the actual return may use the other opening
			return *front_==CourtFront::Gate ? N::PushFromGate : N::PushFromBreach;
		}
		if (guardFront_) return *guardFront_==CourtFront::Gate ? N::RallyAtGate : N::RallyAtBreach;
		return N::None;
	}
private:
	void EndSortie() {
		front_.reset(); candidate_.reset(); guardFront_.reset();
		favorable_=activeSeconds_=0.f; cooldown_=5.f; recalling_=false;
	}
	std::optional<CourtFront> candidate_,front_,guardFront_;
	float favorable_=0.f,activeSeconds_=0.f,cooldown_=0.f;
	bool recalling_=false;
};

inline bool CounterpushThreat(Point target,CourtFront front) {
	return std::fabs(target.y-kCourtY)<=.40f && target.z>=kCounterpushOuterZ &&
		target.z<kFrontOuterZ && std::fabs(target.x-CourtFrontX(front))<=kCounterpushFrontHalfWidth;
}
inline std::optional<CourtFront> CounterpushUnclearedPassage(Point feet,bool grounded,
	std::optional<CourtFront> inbound={}) {
	if (!OnCourtyardResponseFloor(feet,grounded)) return {};
	const auto beforeExit=[&](CourtFront f) { return feet.z<GroundEntryExitZ(f)-kGateLaneEntrySlack; };
	if (inbound) return beforeExit(*inbound) ? inbound : std::nullopt;
	// Recall can interrupt an outbound file between the court boundary and
	// the mouth's exit, before any inward approach has been recorded.
	for (const auto f:{CourtFront::Gate,CourtFront::WestBreach})
		if (beforeExit(f) && GuardThroatColumnFits(feet,f)) return f;
	return {};
}
inline bool CounterpushReturnedToCourt(Point feet,bool grounded,std::optional<CourtFront> inbound={}) {
	// Counting toward the court population is not clearing the throat. A
	// grounded actor on the wall deck isn't a completed recall either.
	return OnCourtyardResponseFloor(feet,grounded) && !CounterpushUnclearedPassage(feet,grounded,inbound);
}
inline bool ObservedCounterpushExit(Point from,Point to,CourtFront front) {
	if (!std::isfinite(from.x) || !std::isfinite(from.y) || !std::isfinite(from.z) ||
		!std::isfinite(to.x) || !std::isfinite(to.y) || !std::isfinite(to.z) ||
		std::fabs(from.y-kCourtY)>.40f || from.z<kFrontOuterZ || !CounterpushThreat(to,front)) return false;
	if (std::hypot(to.x-from.x,to.z-from.z)>.85f) return false; // no discontinuous travel witness
	const auto& aperture=front==CourtFront::Gate ? kGateOpening : kBreachBay;
	const float t=(kFrontOuterZ-from.z)/(to.z-from.z);
	const float x=from.x+(to.x-from.x)*t;
	return x>=aperture.lower.x && x<=aperture.upper.x;
}
inline std::optional<CourtFront> ObservedCounterpushReentry(Point from,Point to) {
	for (const auto front:{CourtFront::Gate,CourtFront::WestBreach})
		if (ObservedCounterpushExit(to,from,front)) return front;
	return {};
}
inline MeleeDefenseTargetLimit CounterpushMeleeLimit(CourtFront front) {
	const float x=kWorldOriginX+CourtFrontX(front);
	return {true,x-kCounterpushFrontHalfWidth,x+kCounterpushFrontHalfWidth,kWorldOriginZ+kCounterpushOuterZ,
		kWorldOriginZ+kCourtGuardFront,kWallWalkY-.45f};
}

using CounterpushLane=GuardReentryLane;
inline std::optional<GuardReentryStep> PlanCounterpushRecall(Point feet,bool grounded,bool gateOpen,bool breachOpen,
	const LadderApronRoute::Obstacles& live,LadderApronRoute& apron,CounterpushLane preferred,
	std::optional<CourtFront> inbound={}) {
	if (const auto passage=CounterpushUnclearedPassage(feet,grounded,inbound)) {
		// Past the wall, finish inward in the current column rather than
		// walking back out to switch lanes or steering across the gate jamb.
		// The opening behind us may no longer qualify for new crossings.
		const Point exit{feet.x,feet.y,GroundEntryExitZ(*passage)};
		for (const auto& box:live)
			if (box && GatePathHits(feet,exit,*box,LadderApronRoute::Clearance)) return {};
		return GuardReentryStep{*passage,exit};
	}
	if (CounterpushReturnedToCourt(feet,grounded,inbound)) return {};
	return PlanGuardReentry(feet,grounded,gateOpen,breachOpen,live,apron,preferred);
}
inline constexpr std::array<CounterpushLane,3> CounterpushLanes(CourtFront front) {
	return front==CourtFront::Gate ? std::array<CounterpushLane,3>{{
		{front,kGateApproachLanes[0]},{front,kGateApproachLanes[1]},{front,kGateApproachLanes[2]}}}
		: std::array<CounterpushLane,3>{{
		{front,kBreachX+kVerifiedBreachLanes[0]},{front,kBreachX+kVerifiedBreachLanes[1]},{front,kBreachX+kVerifiedBreachLanes[2]}}};
}
inline bool CounterpushReserveCanRally(const Slot& slot,Point feet,CounterpushLane lane,bool grounded) {
	return grounded && CourtWallResponseEligible(slot) && InsideCourtGuardLine(feet) &&
		std::fabs(feet.y-kCourtY)<=.40f && std::fabs(feet.x-lane.x)<=7.f &&
		feet.z<=GroundEntryExitZ(lane.front)+kCounterpushRallyDepth;
}
inline bool CounterpushLaneClear(CounterpushLane lane,const LadderApronRoute::Obstacles& live) {
	const Point inside{lane.x,kCourtY,GroundEntryExitZ(lane.front)};
	const Point outside{lane.x,kCourtY,kGuardReentryAlignZ};
	for (const auto& box:live)
		if (box && GatePathHits(inside,outside,*box,LadderApronRoute::Clearance)) return false;
	return true;
}
inline std::optional<Point> PlanCounterpushStep(Point feet,CounterpushLane lane,bool verifiedOpen,
	const LadderApronRoute::Obstacles& live,LadderApronRoute& apron,std::optional<Point> pressure={}) {
	if (!verifiedOpen || !CounterpushLaneClear(lane,live) ||
		(!OnGuardRecoveryFrontage(feet) && !InsideCourtGuardLine(feet))) return {};
	if (std::fabs(feet.y-kCourtY)>.40f || feet.z<kCounterpushOuterZ-.25f) return {};
	const Point exit{lane.x,feet.y,GroundEntryExitZ(lane.front)};
	const Point alignment{lane.x,feet.y,kGuardReentryAlignZ};
	if (feet.z>exit.z+.16f || (feet.z>=kCourtGuardFront && (std::fabs(feet.x-lane.x)>.17f ||
		!GuardThroatColumnFits(feet,lane.front)))) return exit;
	if (feet.z>alignment.z+.20f) {
		if (!GuardThroatTravelClear(feet,alignment.z,lane.front,live)) return {};
		return Point{feet.x,feet.y,alignment.z};
	}
	Point rally{lane.x,feet.y,kCounterpushOuterZ};
	if (pressure && CounterpushThreat(*pressure,lane.front)) {
		const float center=CourtFrontX(lane.front);
		const float offset=std::clamp(lane.x-center,-1.05f,1.05f);
		rally.x=std::clamp(pressure->x+offset,center-kCounterpushFrontHalfWidth,center+kCounterpushFrontHalfWidth);
		rally.z=std::clamp(pressure->z,kCounterpushOuterZ,kGuardReentryAlignZ);
	}
	const auto step=apron.Next(feet,rally);
	// The apron is wider than the sortie sector. If reaching the exterior
	// contact would require a wide detour, do not follow that detour.
	if (!step || step->z<kCounterpushOuterZ || step->z>kGuardReentryAlignZ+.16f ||
		std::fabs(step->x-CourtFrontX(lane.front))>kCounterpushFrontHalfWidth) return {};
	return step;
}

} // namespace IsekaiCastleMap
