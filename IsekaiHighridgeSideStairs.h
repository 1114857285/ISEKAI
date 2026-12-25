#pragma once

#include "IsekaiHighridgePerimeter.h"

#include <string_view>

namespace IsekaiHighridgeSideStairs {
using namespace IsekaiSiegeCastleDetail;
using IsekaiCastleMap::Point;
using IsekaiHighridgePerimeter::Course;
inline constexpr auto kCount=std::size(kStairs);
inline constexpr float kDeckOffset=.90f,kApproachTolerance=.22f;

inline Point Foot(std::size_t lane) {
	const auto stair=kStairs[lane];
	const auto x=StairFootX(stair);
	return {x,IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,x,stair.z),stair.z};
}
inline constexpr Point Deck(std::size_t lane) {
	const auto stair=kStairs[lane];
	return {stair.side*(kStairDeckJoint+kDeckOffset),IsekaiCastleMap::kWallWalkY,stair.z};
}
inline constexpr std::string_view DeckName(std::size_t lane) {
	return lane==0 ? "SiegeTest.Curtain.2.Walk" : "SiegeTest.Curtain.8.Walk";
}
inline constexpr std::string_view TreadPrefix(std::size_t lane) {
	return lane==0 ? "SiegeTest.WallStair.West.Tread." : "SiegeTest.WallStair.East.Tread.";
}
enum class Surface { None, Foot, Tread, Deck };
inline Surface IdentifySupport(std::size_t lane,std::uint64_t owner,std::string_view name) {
	if (lane>=kCount || !owner) return Surface::None;
	if (owner==IsekaiCastleMap::kTerrainOwner) return Surface::Foot;
	if (name==DeckName(lane)) return Surface::Deck;
	return IsekaiCastleMap::IsIndexedStairTread(name,TreadPrefix(lane),kStairTreads) ? Surface::Tread : Surface::None;
}

struct Climb { bool ascend=true,committed=false; };
enum class State { Approach, Walk, AwaitSupport, Clear, Lost };
struct Result { State state; Point next{}; };

// Keep both ends; a unit in the middle may not be sent through someone
// nearer an exit, regardless of that person's faction or input ownership.
struct TreadSpan {
	float towardFoot=(std::numeric_limits<float>::infinity)();
	float towardDeck=-(std::numeric_limits<float>::infinity)();
	std::optional<std::size_t> footActor{},deckActor{};
	void Observe(float along,std::optional<std::size_t> actor={}) {
		if (!std::isfinite(along)) return;
		if (along<towardFoot) { towardFoot=along; footActor=actor; }
		if (along>towardDeck) { towardDeck=along; deckActor=actor; }
	}
	bool Occupied() const { return towardFoot<=towardDeck; }
	std::optional<std::size_t> LeadingActor(bool ascend) const { return ascend ? deckActor : footActor; }
};
struct Recovery { Climb order; float distance; };
inline std::optional<Recovery> RecoverTread(std::size_t lane,Point feet,bool grounded,Surface support,
	const TreadSpan& occupants,bool committedOwner,std::optional<bool> priorDirection={}) {
	if (lane>=kCount || !grounded || support!=Surface::Tread || committedOwner || !occupants.Occupied() ||
		IsekaiHighridgePerimeter::GroundedSideTreadLane(feet)!=lane) return {};
	const auto stair=kStairs[lane];
	if (std::fabs(feet.z-stair.z)>kStairHalfWidth-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters) return {};
	const float along=stair.side*feet.x;
	const bool clearToFoot=along==occupants.towardFoot,clearToDeck=along==occupants.towardDeck;
	if (!clearToFoot && !clearToDeck) return {};
	const float down=std::fabs(feet.x-Foot(lane).x),up=std::fabs(feet.x-Deck(lane).x);
	const bool preferPrior=priorDirection && (*priorDirection ? clearToDeck : clearToFoot);
	const bool ascend=preferPrior ? *priorDirection : clearToDeck && (!clearToFoot || up<down);
	return Recovery{{ascend,true},ascend ? up : down};
}

// Contact category is supplied by the native first exposed Ground hit.
// Only actual endpoints transfer ownership back to ordinary floor orders.
inline Result Advance(std::size_t lane,Climb& order,Point feet,bool grounded,Surface support) {
	if (lane>=kCount || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) return {State::Lost};
	if (!grounded) return {State::AwaitSupport};
	const auto stair=kStairs[lane];
	const auto entry=order.ascend ? Foot(lane) : Deck(lane);
	const auto exit=order.ascend ? Deck(lane) : Foot(lane);
	const auto ingress=order.ascend ? Surface::Foot : Surface::Deck;
	const auto egress=order.ascend ? Surface::Deck : Surface::Foot;
	const float along=stair.side*feet.x;
	const auto close=[&](Point goal) { return std::hypot(feet.x-goal.x,feet.z-goal.z)<=kApproachTolerance; };
	if (!order.committed) {
		if (!close(entry)) return {State::Approach,entry};
		if (support!=ingress || std::fabs(feet.y-entry.y)>.18f) return {State::Lost};
		order.committed=true;
	}
	if (std::fabs(feet.z-stair.z)>kStairHalfWidth-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters ||
		along<stair.xInward-kStairFootSetback-.30f || along>kStairDeckJoint+kDeckOffset+.30f ||
		support==Surface::None) return {State::Lost};
	if (close(exit) && support==egress && std::fabs(feet.y-exit.y)<=.18f) return {State::Clear};
	if (support==Surface::Tread && (along<stair.xInward-.025f || along>kStairDeckJoint+.025f)) return {State::Lost};
	if (support==Surface::Foot && along>stair.xInward+.025f) return {State::Lost};
	if (support==Surface::Deck && along<kStairDeckJoint-.025f) return {State::Lost};
	const float sign=order.ascend ? 1.f : -1.f;
	const float remaining=sign*(exit.x-feet.x)*stair.side;
	// Keep the goal ahead of the motor's ordinary stopping radius, but on
	// the authenticated route. y is the current height, never a forced rise.
	const float pace=(std::min)(.62f,(std::max)(0.f,remaining));
	return {State::Walk,{feet.x+stair.side*sign*pace,feet.y,stair.z}};
}

// The normal crossing retains its reservation. Only an already grounded
// tread occupant at the leading end can drain toward that same exit.
inline bool IsLeadingTreadOccupant(std::size_t lane,const Climb& owner,Point ownerFeet,Point candidate,
	const TreadSpan& span) {
	if (lane>=kCount || !owner.committed || !span.Occupied() ||
		IsekaiHighridgePerimeter::GroundedSideTreadLane(ownerFeet)!=lane ||
		IsekaiHighridgePerimeter::GroundedSideTreadLane(candidate)!=lane) return false;
	const auto side=kStairs[lane].side;
	const float along=side*candidate.x,holder=side*ownerFeet.x;
	return owner.ascend ? along==span.towardDeck && along>holder : along==span.towardFoot && along<holder;
}
inline std::optional<Climb> LeadingTreadEgress(std::size_t lane,const Climb& owner,Point ownerFeet,
	Point candidate,bool grounded,Surface support,const TreadSpan& span) {
	if (!IsLeadingTreadOccupant(lane,owner,ownerFeet,candidate,span)) return {};
	const auto recovery=RecoverTread(lane,candidate,grounded,support,span,false,owner.ascend);
	if (!recovery || recovery->order.ascend!=owner.ascend) return {};
	return recovery->order;
}

using SideRejections=std::array<bool,kCount>;
inline std::optional<std::size_t> NearestDeckMouth(const Course& walls,Point onDeck,const SideRejections& rejected={}) {
	std::optional<std::size_t> result;
	float best=(std::numeric_limits<float>::infinity)();
	for (std::size_t i=0;i<kCount;++i) {
		if (rejected[i]) continue;
		if (const auto length=walls.Distance(onDeck,Deck(i)); length && *length<best) {
			best=*length;
			result=i;
		}
	}
	return result;
}

struct FrontDeckAccess { unsigned lane; float deckMeters; };
inline std::optional<FrontDeckAccess> PlanFrontDeckAccess(const Course& walls,Point feet) {
	using namespace IsekaiCastleMap;
	std::optional<FrontDeckAccess> best;
	for (const unsigned lane:{1u,2u}) {
		const auto d=walls.Distance(feet,{StairAxisX(lane),kWallWalkY,kFrontZ});
		if (d && (!best || *d<best->deckMeters)) best=FrontDeckAccess{lane,*d};
	}
	return best;
}
inline unsigned FrontStairForWithdrawal(const Course& walls,Point feet,bool breached) {
	using namespace IsekaiCastleMap;
	if (const auto front=PlanFrontDeckAccess(walls,feet)) return front->lane;
	// The attached south shelves are not part of the outer ring. Their
	// original local handoff still applies, but never on a roof or the gap.
	return OnSharedSouthUpperDeck(feet,breached) ? StairForDeckX(feet.x,breached) : 0u;
}

// The same deck route binds both withdrawal from and return to a watch post.
// Ordinary front stairs remain preferable for the south frontage. Compare on
// the live curtain (including the breach), not across the open ward.
struct DeckAccess { std::size_t lane; float deckMeters; };
inline std::optional<DeckAccess> PlanDeckAccess(const Course& walls,Point feet,const SideRejections& rejected={}) {
	if (!walls.OnExtendedDeck(feet)) return {};
	const auto side=NearestDeckMouth(walls,feet,rejected);
	if (!side) return {};
	const auto sideDistance=walls.Distance(feet,Deck(*side));
	if (!sideDistance) return {};
	if (const auto front=PlanFrontDeckAccess(walls,feet); front && front->deckMeters<=*sideDistance) return {};
	return DeckAccess{*side,*sideDistance};
}

enum class Traffic { None, AttackUp, AttackDown, DefendDown, DefendUp, Recover };
constexpr Traffic RequestTraffic(bool defendersWithdraw,bool attackUp,bool attackDown,bool restaff=false) {
	if (defendersWithdraw) return Traffic::DefendDown;
	if (restaff) return Traffic::DefendUp;
	if (attackDown) return Traffic::AttackDown;
	return attackUp ? Traffic::AttackUp : Traffic::None;
}
constexpr bool IsDefender(Traffic traffic) { return traffic==Traffic::DefendDown || traffic==Traffic::DefendUp; }
constexpr bool Ascends(Traffic traffic) { return traffic==Traffic::AttackUp || traffic==Traffic::DefendUp; }
constexpr bool CanRestaffWatch(bool withdrawing,bool enemiesInCourt,bool enemiesOnLinks,bool enemiesOutside) {
	return !withdrawing && !enemiesInCourt && !enemiesOnLinks && enemiesOutside;
}
constexpr bool KeepTraffic(Traffic assigned,Traffic requested,bool committed,bool actorAvailable) {
	return actorAvailable && assigned!=Traffic::None && (committed || assigned==requested);
}
constexpr bool CanEnterLane(bool committed,bool treadOccupied,bool confirmedContact=false) {
	return committed || !treadOccupied || confirmedContact;
}
}
