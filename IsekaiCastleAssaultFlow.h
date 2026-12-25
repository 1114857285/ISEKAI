#pragma once

#include "IsekaiCastleClosingOrders.h"
#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleLadderApproach.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace IsekaiCastleBattle {

struct AttackEngineeringWork {
	// Fail closed when the active works owner has not supplied a reading.
	bool ram=true, arc=true;
	std::array<bool,2> ladders{true,true};
};

enum class DefenseWorkState { Unknown, Reserved, Retired };

constexpr DefenseWorkState ObserveDefenseWork(bool registered,bool destroyed,bool targetable,
	unsigned ammo,bool winding,bool finishing) {
	if (!registered) return DefenseWorkState::Unknown;
	if (destroyed) return DefenseWorkState::Retired;
	if (!targetable) return DefenseWorkState::Unknown;
	return ammo || winding || finishing ? DefenseWorkState::Reserved : DefenseWorkState::Retired;
}

struct DefenseEngineeringWork {
	struct Post { Zone zone=Zone::Gate; DefenseWorkState state=DefenseWorkState::Unknown; };
	bool current=false;
	std::array<Post,2> posts{};
};

constexpr bool ReleasedDefenseEngineer(const Slot& slot,const DefenseEngineeringWork& work) {
	if (!work.current || slot.side!=Side::Defenders || slot.player || slot.role!=Role::EngineCrew ||
		(slot.zone!=Zone::Gate && slot.zone!=Zone::West && slot.zone!=Zone::East) ||
		work.posts[0].zone==work.posts[1].zone) return false;
	for (const auto& post:work.posts)
		if (post.zone==slot.zone) return post.state==DefenseWorkState::Retired;
	// No device in this zone is useful information only once both observed
	// posts belong to this round. A missing post is never a free reserve.
	return work.posts[0].state!=DefenseWorkState::Unknown && work.posts[1].state!=DefenseWorkState::Unknown;
}

struct AttackWorkCapacityFacts {
	bool signedLiveRam=false, ramCrew=false;
	bool liveArcWithAmmo=false, arcCrew=false, humanOperator=false;
	bool arcAtPost=false, arcHasRoute=false;
};
struct AttackWorkCapacity {
	bool ram=false, arcFire=false, arcDeploy=false;
};
// This is the ability to resume engineering, not a traversable route or
// authorization to abandon an open route and wait at a closed gate.
constexpr AttackWorkCapacity ReadAttackWorkCapacity(AttackWorkCapacityFacts facts) {
	const bool rangedOperator=facts.arcCrew || facts.humanOperator;
	return {facts.signedLiveRam && facts.ramCrew,
		facts.liveArcWithAmmo && facts.arcAtPost && rangedOperator,
		facts.liveArcWithAmmo && !facts.arcAtPost && facts.arcHasRoute && facts.arcCrew};
}

struct AssaultRoutes {
	Approaches planned;   // working crew/equipment; still not traversable
	Approaches verified;  // actual native link or same-round open structure
	bool ramCanKeepGateOrder=false;
	bool supportDispatched=false;
	AttackEngineeringWork engineering{};
	bool gateOpeningPending=false; // Stage only; not a route until verified.
	std::array<bool,2> stalledLadders{}; // Confirmed pre-opening holds, not an occupied open channel.
	bool supportProbe=false; // Existing bow ranks lead the first short-handed follow-up.
};

class LadderWorkStall {
public:
	static constexpr float ConfirmSeconds=1.25f;
	bool Observe(float fixedDt,bool held,bool routeOpen) {
		if (routeOpen || !held || !std::isfinite(fixedDt) || !(fixedDt>0.f)) elapsed_=0.f;
		else if (elapsed_<ConfirmSeconds) elapsed_+=fixedDt;
		return elapsed_>=ConfirmSeconds;
	}
private:
	float elapsed_=0.f;
};

constexpr bool ReleasedAttackEngineer(const Slot& slot,const AttackEngineeringWork& work) {
	if (slot.side!=Side::Attackers || slot.player || slot.role!=Role::EngineCrew) return false;
	switch (slot.zone) {
	case Zone::Gate: return !work.ram && !work.arc;
	case Zone::West: return !work.ladders[0];
	case Zone::East: return !work.ladders[1];
	default: return false;
	}
}

constexpr bool CanFollowSupportOrders(const Slot& slot,const AssaultRoutes& routes) {
	if (slot.side!=Side::Attackers || slot.player) return false;
	if (routes.supportDispatched) return true;
	if (routes.supportProbe && (routes.verified.gateOpen || routes.verified.rubbleOpen) &&
		slot.role==Role::Archer && slot.formation==Formation::CoverLine &&
		slot.formationIndex%2u==0u) return true;
	return ReleasedAttackEngineer(slot,routes.engineering);
}

// An intact ram is not a promised gate route. In this battle both an NPC
// start and the player's interaction ask the signed crew member to operate it.
// A replacement can restore the plan once actually assigned, even en route.
constexpr bool CanAwaitGateRam(bool liveGate,bool usableRam,bool signedRamTargetsGate,bool livingAssignedCrew) {
	return liveGate && usableRam && signedRamTargetsGate && livingAssignedCrew;
}

constexpr unsigned EntryFactsKey(const AssaultRoutes& r) {
	return (r.planned.ladderGear[0] ? 1u : 0u) | (r.planned.ladderGear[1] ? 2u : 0u) |
		(r.verified.ladderGear[0] ? 4u : 0u) | (r.verified.ladderGear[1] ? 8u : 0u) |
		(r.verified.gateOpen ? 16u : 0u) | (r.verified.rubbleOpen ? 32u : 0u) |
		(r.ramCanKeepGateOrder ? 64u : 0u) | (r.supportDispatched ? 128u : 0u) |
		(r.engineering.ram ? 256u : 0u) | (r.engineering.arc ? 512u : 0u) |
		(r.engineering.ladders[0] ? 1024u : 0u) | (r.engineering.ladders[1] ? 2048u : 0u) |
		(r.gateOpeningPending ? 4096u : 0u) | (r.stalledLadders[0] ? 8192u : 0u) |
		(r.stalledLadders[1] ? 16384u : 0u) | (r.supportProbe ? 32768u : 0u);
}

constexpr bool IsOpenGroundEntry(Approach route,const Approaches& verified) {
	return (route==Approach::Gate && verified.gateOpen) || (route==Approach::Rubble && verified.rubbleOpen);
}

constexpr bool IsOpenLadderEntry(Approach route,const AssaultRoutes& routes) {
	const auto i=static_cast<unsigned>(route);
	return i<2 && routes.planned.ladderGear[i] && routes.verified.ladderGear[i];
}

constexpr std::optional<Approach> StalledLadderDiversion(const Slot& slot,const AssaultRoutes& routes) {
	if (slot.player || slot.side!=Side::Attackers || slot.role!=Role::Assault ||
		routes.verified.gateOpen || routes.verified.rubbleOpen) return {};
	const auto planned=SelectApproach(slot,{routes.planned.ladderGear,false,false});
	const auto i=static_cast<unsigned>(planned);
	if (i>=2 || !routes.stalledLadders[i] || IsOpenLadderEntry(planned,routes)) return {};
	const auto alternate=static_cast<Approach>(1u-i);
	return IsOpenLadderEntry(alternate,routes) ? std::optional<Approach>{alternate} : std::nullopt;
}

constexpr std::optional<Approach> AssignOutsideEntry(const Slot& slot,const AssaultRoutes& routes,
	std::optional<Approach> marchingGround={},std::optional<Approach> divertedLadder={}) {
	if (slot.side!=Side::Attackers || slot.player) return std::nullopt;
	const Approaches verified{{routes.verified.ladderGear[0] && routes.planned.ladderGear[0],
		routes.verified.ladderGear[1] && routes.planned.ladderGear[1]},routes.verified.gateOpen,routes.verified.rubbleOpen};
	const bool support=CanFollowSupportOrders(slot,routes);
	if (marchingGround && (support || slot.role==Role::Assault) && IsOpenGroundEntry(*marchingGround,verified))
		return marchingGround;
	if (slot.role==Role::Assault && !verified.gateOpen && !verified.rubbleOpen &&
		divertedLadder && IsOpenLadderEntry(*divertedLadder,routes)) return divertedLadder;
	if (support) {
		if (const auto ready=SelectOpenApproach(slot,verified)) return ready;
	}
	if (slot.role!=Role::Assault) return std::nullopt;
	// Once a ground route exists, an unraised ladder is no longer a useful
	// place to wait. Still honor the home wing's actually open ladder.
	if (verified.gateOpen || verified.rubbleOpen) return SelectApproach(slot,verified);
	if (const auto diversion=StalledLadderDiversion(slot,routes)) return diversion;
	const Approaches available{routes.planned.ladderGear,verified.gateOpen,verified.rubbleOpen};
	const auto original=SelectApproach(slot,available);
	if (original!=Approach::Gate || routes.ramCanKeepGateOrder || routes.gateOpeningPending) return original;
	// A closed, abandoned gate is not a useful fallback order. Spend this
	// push on a route already earned, or stage beside real surviving gear.
	if (const auto ready=SelectOpenApproach(slot,verified)) return ready;
	if (routes.planned.ladderGear[0] && routes.planned.ladderGear[1])
		return slot.sideIndex%2 ? Approach::EastLadder : Approach::WestLadder;
	if (routes.planned.ladderGear[0]) return Approach::WestLadder;
	if (routes.planned.ladderGear[1]) return Approach::EastLadder;
	return std::nullopt;
}

// Six columns. Each company from the signed roster owns 48 distinct ranks;
// switching roles, losing an actor, or arriving late never claims an already
// reserved slot. Only the native mouth planner grants access to the ladder.
constexpr unsigned LadderQueueRank(const Slot& slot,unsigned lane) {
	const Zone own=lane==0 ? Zone::West : Zone::East;
	const unsigned bank=slot.zone==own ? 0u : slot.zone==Zone::Gate ? 1u : 2u;
	return bank*48u+slot.sideIndex%48u;
}

enum class CounterTarget : unsigned char { Ram, Arc, WestLadder, EastLadder, Bolt, Gate, WestWall, DefenseArc, None };
enum class LadderThreat : unsigned char { Unavailable, Staged, Moving, Ready };

struct CounterThreats {
	std::array<LadderThreat,2> ladders{};
	bool attackersHaveGateOrBreach=false;
	bool ramCanAdvance=false;
};
// This is ordering, not line of sight, ownership, hit permission or damage.
// Native selection still rejects dead, protected and occluded devices.
constexpr std::array<CounterTarget,4> CounterTargetOrder(Side side,const CounterThreats& facts) {
	using T=CounterTarget;
	if (side==Side::Attackers)
		return !facts.attackersHaveGateOrBreach && !facts.ramCanAdvance
			? std::array<T,4>{T::WestWall,T::Gate,T::Bolt,T::DefenseArc}
			: std::array<T,4>{T::Bolt,T::DefenseArc,T::WestWall,T::Gate};
	const unsigned first=facts.ladders[0]>facts.ladders[1] ? 0u : 1u;
	const T a=first==0 ? T::WestLadder : T::EastLadder;
	const T b=first==0 ? T::EastLadder : T::WestLadder;
	if (facts.ladders[first]==LadderThreat::Ready && facts.ladders[1-first]==LadderThreat::Ready)
		return {a,b,T::Arc,T::Ram};
	if (facts.ladders[first]>=LadderThreat::Moving) return {a,T::Arc,b,T::Ram};
	return {T::Arc,a,b,T::Ram};
}
} // namespace IsekaiCastleBattle

namespace IsekaiCastleMap {
inline constexpr float kBreachMarshalZ=-8.0f,kBreachRendezvousTolerance=.18f;

inline constexpr float BreachLaneX(unsigned rank) { return kBreachX+kVerifiedBreachLanes[rank%kVerifiedBreachLanes.size()]; }

// Use the same three lateral samples as the intact/replacement native test.
// Do not cut through the jamb when an order changes beside the closed wall.
inline constexpr Point BreachTarget(unsigned rank,Point feet,float clearance,bool useAuthoredArcBypass=true) {
	const auto x=BreachLaneX(rank);
	const auto at=[&](float px,float pz) { return Point{px,feet.y,pz}; };
	const auto abs=[](float v) { return v<0.f ? -v : v; };
	const auto exit=at(x,kBreachInsideExitZ);
	const auto mouth=at(x,kBreachMarshalZ);
	const bool inBreach=abs(feet.x-kBreachX)<kBreachWidth*.5f-clearance &&
		feet.z>=kFrontOuterZ-.39f;
	if (inBreach || abs(feet.x-x)<=kBreachRendezvousTolerance) return exit;
	if (feet.z>kBreachMarshalZ+kBreachRendezvousTolerance) return at(feet.x,kBreachMarshalZ);
	if (!useAuthoredArcBypass) return mouth; // caller will steer on the current collision boxes

	// Any company diverted from the east can cross the still-live arc
	// engine. Use the existing solid footprint and near-end clearance.
	const auto arc=kGateArc.Footprint();
	if (!GatePathHits(feet,mouth,arc,clearance)) return mouth;
	const bool fromSouth=feet.z<=kGateArc.origin.z;
	const float safeZ=fromSouth ? kGateArcSeat.z-2*clearance-.34f : arc.upper.z+clearance+.42f;
	if (fromSouth ? feet.z>safeZ+kBreachRendezvousTolerance : feet.z<safeZ-kBreachRendezvousTolerance)
		return at(feet.x,safeZ);
	return at(arc.lower.x-clearance-.42f,feet.z);
}

struct CarriageOnApproach { Point feet{}; bool blocking=false; };
inline constexpr Point BypassCarriages(Point from,Point target,const std::array<CarriageOnApproach,2>& carriages,
	float clearance) {
	const auto abs=[](float v) { return v<0.f ? -v : v; };
	const unsigned nearestLane=abs(from.x-carriages[0].feet.x)<=abs(from.x-carriages[1].feet.x) ? 0u : 1u;
	for (const auto index:{nearestLane,1u-nearestLane}) {
		const auto& c=carriages[index];
		if (!c.blocking) continue;
		const auto p=c.feet;
		constexpr float crewWidth=kLadderCrewX+.34f;
		const Bounds keepClear{{p.x-crewWidth,p.y,p.z+kLadderCarryCenterZ-kLadderCarryHalfZ},
			{p.x+crewWidth,p.y+2.f,p.z+kLadderCarryCenterZ+kLadderCarryHalfZ}};
		if (GatePathHits(from,target,keepClear,clearance)) {
			auto step=LadderQueueStep(p,from,target);
			// A lateral crossing behind the carriage only needs to reach its
			// other flank. Continuing the whole way sideways can cut through
			// the arc engine near center even when the original path did not.
			constexpr float flank=kLadderCrewX+.90f+.35f;
			if (step.z==from.z && step.x==target.x && abs(target.x-p.x)>flank)
				step.x=p.x+(target.x<p.x ? -flank : flank);
			return step;
		}
	}
	return target;
}
} // namespace IsekaiCastleMap
