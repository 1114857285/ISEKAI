#pragma once

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleFrontPresence.h"

namespace IsekaiMistbankStairTransit {
using namespace IsekaiMistbankRampart;
using IsekaiCastleBattle::FrontPlace;
using IsekaiCastleBattle::Side;
inline constexpr std::size_t kCount=kAccess.size();
inline constexpr float kArrival=.22f;
inline constexpr float kFootClearance=1.35f; // beyond the footprint and expanded court routing obstacles

enum class Surface { None, Court, Tread, Deck };
enum class Duty { None, AssaultDown, AssaultUp, ReliefUp, RetreatDown, RecoverUp, RecoverDown };
enum class Admission { FreshOrder, RecoverOnTread, RetainOrder };
inline constexpr bool AllowsLoadout(Admission admission,bool archerSlot,bool bowEquipped) {
	// A sidearm is not a change of role. Physical recovery and an existing
	// crossing may outlive either loadout, but neither grants a fresh job.
	return archerSlot ? admission!=Admission::FreshOrder : !bowEquipped;
}
inline constexpr bool ShareTread(std::optional<std::size_t> self,std::optional<std::size_t> peer) {
	return self && *self<kCount && peer==self;
}
inline constexpr bool Ascending(Duty d) {
	return d==Duty::AssaultUp || d==Duty::ReliefUp || d==Duty::RecoverUp;
}
inline constexpr bool AssignedDuty(Duty d) {
	return d==Duty::AssaultDown || d==Duty::AssaultUp || d==Duty::ReliefUp || d==Duty::RetreatDown;
}
inline constexpr std::size_t Wing(Point p) { return p.x<0.f ? 0u : 1u; }
inline Point Foot(std::size_t lane) {
	const float x=kAccess[lane].stairX,z=kStairFootZ+kFootClearance;
	return {x,IsekaiSiegeTestMaps::TriangleHeight(Map::City,x,z),z};
}
inline Point End(std::size_t lane,bool deck) { return deck ? DeckMouth(kAccess[lane]) : Foot(lane); }
inline bool Near(Point a,Point b) {
	return std::fabs(a.y-b.y)<=.16f && std::hypot(a.x-b.x,a.z-b.z)<=kArrival;
}
inline bool InLane(std::size_t lane,Point p) {
	return lane<kCount && std::fabs(p.x-kAccess[lane].stairX)<=
		kStairHalfWidth-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters &&
		p.z>=kFrontZ-kArrival && p.z<=kStairFootZ+kFootClearance+kArrival;
}

// Only an already validated native first support is accepted. Geometry
// membership is paired with the indexed tread, not inferred from altitude.
inline Surface Identify(std::size_t lane,Point feet,std::uint64_t owner,std::string_view name,float height) {
	if (!owner || !InLane(lane,feet) || !(std::fabs(feet.y-height)<=.12f)) return Surface::None;
	if (owner==kTerrainOwner) return feet.z>=kStairFootZ-.02f &&
		IsekaiMistbankDistrict::OnFloor(feet) ? Surface::Court : Surface::None;
	constexpr std::array<std::string_view,kCount> deck{"SiegeTest.Curtain.1.Walk","SiegeTest.Curtain.15.Walk"};
	static_assert(std::size(CityWalls)-1==15,"Update the east stair landing name");
	if (name==deck[lane] && feet.z<=kInnerEdgeZ+.002f && std::fabs(height-kWallWalkY)<=.045f) return Surface::Deck;
	constexpr std::array<std::string_view,kCount> prefix{"Mistbank.Rampart.West.Stair.Tread.","Mistbank.Rampart.East.Stair.Tread."};
	if (feet.z<kInnerEdgeZ-.002f || feet.z>kStairFootZ+.002f ||
		name.size()<=prefix[lane].size() || name.substr(0,prefix[lane].size())!=prefix[lane]) return Surface::None;
	unsigned index=0;
	for (const char c:name.substr(prefix[lane].size())) {
		if (c<'0' || c>'9' || index>=100u) return Surface::None;
		index=index*10+static_cast<unsigned>(c-'0');
	}
	bool matches=false;
	ForEachTread(kAccess[lane],[&](unsigned i,Bounds b) {
		if (i==index && feet.z>=b.lower.z-.002f && feet.z<=b.upper.z+.002f &&
			std::fabs(height-b.upper.y)<=.045f) matches=true;
	});
	return matches ? Surface::Tread : Surface::None;
}

struct Demand {
	bool courtDefenders=false, wallAttackers=false, wallDefenders=false,
		treadDefenders=false,treadAttackers=false, retreat=false;
};

// City entry, street contacts and stair hand-offs use the same released
// engineer policy. A staged reserve order is not proof that a useful local
// device has released its crew; original orders and native support also gate
// each caller before it may claim one actor.
constexpr bool CityAttackInfantry(const IsekaiCastleBattle::Slot& slot,
	const IsekaiCastleBattle::AttackEngineeringWork& works) {
	using IsekaiCastleBattle::Role;
	return slot.side==Side::Attackers && !slot.player &&
		(slot.role==Role::Assault || IsekaiCastleBattle::ReleasedAttackEngineer(slot,works));
}

constexpr bool CityDefenseInfantry(const IsekaiCastleBattle::Slot& slot,
	const IsekaiCastleBattle::DefenseEngineeringWork& works) {
	using IsekaiCastleBattle::Role;
	return slot.side==Side::Defenders && !slot.player &&
		(slot.role==Role::WallGuard || slot.role==Role::Reserve || IsekaiCastleBattle::ReleasedDefenseEngineer(slot,works));
}

inline Duty Request(Side side,FrontPlace standing,const Demand& d) {
	if (side==Side::Attackers) {
		if (standing==FrontPlace::Wall && (d.courtDefenders || d.treadDefenders)) return Duty::AssaultDown;
		if (standing==FrontPlace::Court && !d.courtDefenders && (d.wallDefenders || d.treadDefenders)) return Duty::AssaultUp;
	} else {
		if (standing==FrontPlace::Court && !d.retreat && (d.wallAttackers || d.treadAttackers)) return Duty::ReliefUp;
		if (standing==FrontPlace::Wall && d.retreat) return Duty::RetreatDown;
	}
	return Duty::None;
}

// Both ends of the route must join. Court cost is squared by the existing
// room router; wall distance is in metres along the current rampart graph.
inline std::optional<float> ClosingDeckCost(const WalkCourse& course,std::size_t lane,Point target) {
	if (lane>=kCount || !OnDeck(target)) return {};
	// Small decks branch off the main course. Use the same entrances as
	// WalkCourse::Next, rather than projecting the far edge through the wall.
	auto terminal=target;
	if (OnBatteryDeck(target)) terminal=kBatteryDock;
	else if (const auto bay=InspectSupply(target)) terminal={kAccess[*bay].bayX,kWallWalkY,kFrontZ};
	const auto run=course.Distance(End(lane,true),terminal);
	if (!run || !std::isfinite(*run)) return {};
	return *run+std::hypot(terminal.x-target.x,terminal.z-target.z);
}

inline float ClosingAscentCost(float courtCostSq,std::optional<float> wallMetres) {
	constexpr float unavailable=(std::numeric_limits<float>::infinity)();
	if (!wallMetres || !std::isfinite(*wallMetres) || *wallMetres<0.f ||
		!std::isfinite(courtCostSq) || courtCostSq<0.f) return unavailable;
	return std::sqrt(courtCostSq)+*wallMetres;
}

inline bool CanBorrowWallRelief(const Demand& demand,bool laneFree,bool reliefAlreadyOrdered) {
	return laneFree && !reliefAlreadyOrdered && demand.wallAttackers && !demand.treadDefenders &&
		Request(Side::Defenders,FrontPlace::Court,demand)==Duty::ReliefUp;
}

struct CrossWingReliefChoice {
	std::size_t actor=IsekaiCastleBattle::kRosterSize,lane=kCount;
	float metres=(std::numeric_limits<float>::infinity)();
	void Consider(std::size_t candidate,Point feet,std::size_t wanted,float courtCost,
		std::optional<float> wallCost) {
		if (candidate<IsekaiCastleBattle::kAttackerCount || candidate>=IsekaiCastleBattle::kRosterSize ||
			wanted>=kCount || Wing(feet)==wanted || !IsekaiMistbankDistrict::OnFloor(feet)) return;
		const auto length=ClosingAscentCost(courtCost,wallCost);
		if (length<metres) { actor=candidate; lane=wanted; metres=length; }
	}
};

struct Crossing {
	Duty duty=Duty::None;
	bool committed=false;
};
inline bool RetainApproach(const Crossing& order,Duty demand,bool alliedTreadOccupied) {
	return order.committed || (order.duty==demand && !alliedTreadOccupied);
}
enum class State { Approach, Walk, Pause, Clear, Lost };
struct Step { State state; Point goal{}; };
inline Step Advance(std::size_t lane,Crossing& order,Point feet,bool grounded,Surface support,bool alliedTreadOccupied) {
	if (lane>=kCount || order.duty==Duty::None || !std::isfinite(feet.x) ||
		!std::isfinite(feet.y) || !std::isfinite(feet.z)) return {State::Lost};
	if (!grounded) return {State::Pause};
	const bool up=Ascending(order.duty);
	const auto start=End(lane,!up),finish=End(lane,up);
	const auto entering=up ? Surface::Court : Surface::Deck;
	const auto leaving=up ? Surface::Deck : Surface::Court;
	if (!order.committed) {
		if (!Near(feet,start)) return {State::Approach,start};
		if (support!=entering) return {State::Lost};
		if (alliedTreadOccupied) return {State::Pause};
		order.committed=true;
	}
	if (!InLane(lane,feet) || support==Surface::None) return {State::Lost};
	if (Near(feet,finish) && support==leaving) return {State::Clear};
	// Steer along the actual stair axis. Current height is preserved in the
	// intent; the already-existing step motor and its collision determine Y.
	constexpr float lookAhead=.62f;
	const float advance=std::clamp(finish.z-feet.z,-lookAhead,lookAhead);
	return {State::Walk,{kAccess[lane].stairX,feet.y,feet.z+advance}};
}
inline Crossing Recover(std::size_t lane,Point feet) {
	return {std::fabs(feet.z-End(lane,true).z)<std::fabs(feet.z-End(lane,false).z) ?
		Duty::RecoverUp : Duty::RecoverDown,true};
}
inline bool DefensiveTarget(float x,float y,float z) {
	const Point p{x-kWorldOriginX,y,z-kWorldOriginZ};
	return IsekaiMistbankDistrict::OnFloor(p) || OnStair(p);
}
}
