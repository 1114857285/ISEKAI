#pragma once

#include "IsekaiSiegeTestMaps.h"
#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiCastleRoomArchitecture.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiHighridgeCourtyard.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiHighridgeWardFeedback.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

// Highridge floor only. The open foreground gate, wall deck, stair
// traversal and field formations remain the existing battlefield's orders.
namespace IsekaiSiegeHighridgeWard {
using IsekaiCastleMap::Bounds;
using IsekaiCastleMap::Point;
// Keep the expanded buildings' existing identities (e.g. armoury stock and
// the ward fixtures). The additional interiors follow the three legacy rooms.
inline constexpr std::size_t kLegacyRoomBegin=std::size(IsekaiSiegeCastleDetail::kSites);
inline constexpr std::size_t kLarderVenue=kLegacyRoomBegin+IsekaiCastleMap::kRooms.size();
inline constexpr std::size_t kHallServiceVenue=kLarderVenue+1;
inline constexpr std::size_t kOpenCourtVenue=kHallServiceVenue+1;
inline constexpr std::size_t kWestWardVenue=kOpenCourtVenue+1;
inline constexpr std::size_t kEastWardVenue=kWestWardVenue+1;
inline constexpr std::size_t kRearWardVenue=kEastWardVenue+1;
inline constexpr std::size_t kMaxPursuits=kRearWardVenue+1;
inline constexpr std::size_t kTotalPursuits=2*kMaxPursuits;
struct FloorDomain {
	static constexpr bool AllowOverlapRetreat=false;
	constexpr bool Contains(Point p,float pad) const {
		return IsekaiHighridgeCourtyard::Inside(p,pad);
	}
};
using Router=IsekaiCastleMap::CastlePlanarRoute<FloorDomain,128,kTotalPursuits+2>; // both companies and both stair feet

inline bool OnFloor(Point p) {
	return IsekaiHighridgeCourtyard::OnFloor(p,Router::Clearance);
}
inline std::optional<std::size_t> RoomAt(Point p) {
	using namespace IsekaiSiegeCastleDetail;
	if (!OnFloor(p)) return {};
	for (std::size_t i=0;i<kSites.size();++i) {
		const auto& site=kSites[i];
		constexpr float inset=kMasonry+.05f;
		if (p.x>site.left+inset && p.x<site.right-inset &&
			p.z>site.south+inset && p.z<site.north-inset) return i;
	}
	for (std::size_t i=0;i<IsekaiCastleMap::kRooms.size();++i) {
		const auto& room=IsekaiCastleMap::kRooms[i].inside;
		constexpr float inset=IsekaiCastleRoomArchitecture::kWallHalfThickness+.05f;
		if (p.x>room.lower.x+inset && p.x<room.upper.x-inset &&
			p.z>room.lower.z+inset && p.z<room.upper.z-inset) return kLegacyRoomBegin+i;
	}
	return {};
}

struct InteriorDivision {
	std::size_t building=0,sideRoom=0;
	float axisX=0.f,openingSouth=0.f,openingNorth=0.f;
	constexpr bool Valid() const { return openingSouth<openingNorth; }
};
// Both wall pieces are taken from the source for actual furniture collision.
// A divider with a shifted wall, no doorway or additional partition must
// declare its new layout rather than silently keep the old engagement split.
template<std::size_t N>
constexpr InteriorDivision DivideAlongX(std::size_t building,std::size_t sideRoom,
	const IsekaiSiegeCastleDetail::Furnishing (&items)[N]) {
	using namespace IsekaiSiegeCastleDetail;
	const Furnishing* a=nullptr;
	const Furnishing* b=nullptr;
	for (const auto& item:items) if (item.item==Item::Partition) {
		if (!a) a=&item;
		else if (!b) b=&item;
		else return {};
	}
	if (building>=kSites.size() || !a || !b || a->left!=b->left || a->right!=b->right || a->left>=a->right) return {};
	if (b->south<a->south) { const auto* first=a; a=b; b=first; }
	const auto& site=kSites[building];
	if (a->left<=site.left+kMasonry || a->right>=site.right-kMasonry ||
		a->south>site.south+kMasonry || b->north<site.north-kMasonry) return {};
	return {building,sideRoom,(a->left+a->right)*.5f,a->north,b->south};
}
inline constexpr std::array kInteriorDivisions{
	DivideAlongX(2,kLarderVenue,IsekaiSiegeCastleDetail::Kitchen),
	DivideAlongX(3,kHallServiceVenue,IsekaiSiegeCastleDetail::Hall)
};
static_assert(IsekaiSiegeCastleDetail::kSites[kInteriorDivisions[0].building].layout==IsekaiSiegeCastleDetail::Layout::Kitchen &&
	IsekaiSiegeCastleDetail::kSites[kInteriorDivisions[1].building].layout==IsekaiSiegeCastleDetail::Layout::GreatHall);
static_assert(kInteriorDivisions[0].Valid() && kInteriorDivisions[1].Valid());

inline std::optional<std::size_t> RoomEngagementAt(Point feet) {
	const auto room=RoomAt(feet);
	if (!room) return {};
	for (const auto division:kInteriorDivisions)
		if (*room==division.building && feet.x>=division.axisX) return division.sideRoom;
	return room;
}

inline std::optional<std::size_t> WardFloorVenue(Point feet) {
	if (const auto room=RoomEngagementAt(feet)) return room;
	if (!OnFloor(feet)) return {};
	if (IsekaiCastleMap::InsideCourtGuardLine(feet)) return kOpenCourtVenue;
	if (feet.z>=IsekaiSiegeTestMaps::kHighridgeRearCrossStreetZ) return kRearWardVenue;
	return feet.x<IsekaiCastleMap::kGateX ? kWestWardVenue : kEastWardVenue;
}

// Keep an existing contact coming through a door, but don't recruit new
// contacts from the forecourt: its gate and breach own that fight.
inline std::optional<std::size_t> FloorContactVenue(Point feet,bool alreadyTracked) {
	const auto venue=WardFloorVenue(feet);
	return venue==kOpenCourtVenue && !alreadyTracked ? std::nullopt : venue;
}

inline constexpr std::optional<std::size_t> PursuitRoom(std::size_t venue) {
	return venue<kOpenCourtVenue ? std::optional{venue} : std::nullopt;
}

// A launched combatant can retain an existing engagement but is not a
// walking endpoint until grounded again. Do not keep actors on traversal,
// beneath the local floor, or outside the authored ward.
inline bool HoldPursuitDuringHit(Point feet,bool alive,bool grounded,bool traversing,float hitStun) {
	return alive && !grounded && !traversing && std::isfinite(hitStun) && hitStun>0.f &&
		std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z) && IsekaiHighridgeCourtyard::Inside(feet) &&
		feet.y>=IsekaiHighridgeCourtyard::SupportHeight(feet);
}

inline std::optional<std::size_t> ReadPursuitTargetVenue(Point feet,bool groundedInWard,bool allowNewContact,
	std::optional<std::size_t> previous,bool held) {
	if (held) return previous;
	if (!groundedInWard || (!previous && !allowNewContact)) return {};
	return FloorContactVenue(feet,previous.has_value());
}

inline std::optional<IsekaiHighridgeWardFeedback::Street> StreetAt(Point feet) {
	using IsekaiHighridgeWardFeedback::Street;
	const auto venue=WardFloorVenue(feet);
	if (venue==kWestWardVenue) return Street::West;
	if (venue==kEastWardVenue) return Street::East;
	if (venue==kRearWardVenue) return Street::Rear;
	return {};
}

// Present the player's own floor using the same rooms and street names as
// the fight director, without turning AI contact reservations into HUD data.
template<class Choose>
constexpr auto LocationName(std::optional<std::size_t> venue,Choose choose) {
	using namespace IsekaiSiegeCastleDetail;
	if (venue && *venue<kSites.size()) switch (kSites[*venue].layout) {
	case Layout::Barracks: return choose("西营房","West Barracks","西兵舎");
	case Layout::Forge: return choose("东锻房","East Forge","東の鍛冶場");
	case Layout::Kitchen: return choose("厨房","Kitchen","厨房");
	case Layout::GreatHall: return choose("礼堂","Great Hall","大広間");
	case Layout::Armoury: return choose("军械库","Armoury","武器庫");
	}
	using namespace IsekaiCastleInterior;
	using IsekaiHighridgeWardFeedback::Street;
	if (venue==kLegacyRoomBegin+kDuty) return choose("值守室","Guardroom","詰所");
	if (venue==kLegacyRoomBegin+kStore) return choose("器械仓","Works Store","器材庫");
	if (venue==kLegacyRoomBegin+kKeep) return choose("指挥厅","Command Hall","指揮室");
	if (venue==kLarderVenue) return choose("储藏间","Larder","食料庫");
	if (venue==kHallServiceVenue) return choose("备勤室","Service Room","控え室");
	if (venue==kOpenCourtVenue) return choose("前院","Forecourt","前庭");
	if (venue==kWestWardVenue) return IsekaiHighridgeWardFeedback::Name(Street::West,choose);
	if (venue==kEastWardVenue) return IsekaiHighridgeWardFeedback::Name(Street::East,choose);
	if (venue==kRearWardVenue) return IsekaiHighridgeWardFeedback::Name(Street::Rear,choose);
	return choose("","","");
}

// One directed contact per occupied ward, not one path search per soldier.
// A surviving contact retains its slot across door thresholds; a second
// actor at the same venue does not request a second guide.
inline constexpr std::size_t kNoPursuit=IsekaiCastleBattle::kRosterSize;

inline constexpr bool CanUseWardBowReserve(bool ordinaryVisit,bool settledCourt,bool movementOwned,
	bool ranged,bool hasArrow,bool sidearmDrawn) {
	return ordinaryVisit && settledCourt && !movementOwned && (ranged ? hasArrow : sidearmDrawn);
}

// Rank only complete routes. A nearer bow reserve does not displace a
// reachable regular pursuer; an unreachable regular must not block relief.
struct WardSeekerChoice {
	std::size_t actor=kNoPursuit;
	float costSq=(std::numeric_limits<float>::infinity)();
	bool bowReserve=false;
	void Consider(std::size_t candidate,float cost,bool reserve) {
		if (candidate>=kNoPursuit || !std::isfinite(cost) || cost<0.f) return;
		if (actor==kNoPursuit || (reserve!=bowReserve ? !reserve : cost<costSq)) {
			actor=candidate;
			costSq=cost;
			bowReserve=reserve;
		}
	}
};

using PursuitTargets=std::array<std::size_t,kMaxPursuits>;
using PursuitVenues=std::array<std::optional<std::size_t>,kMaxPursuits>;
using PursuitRejections=std::array<std::optional<std::size_t>,kMaxPursuits>; // last failed target per venue and side
template<IsekaiCastleBattle::Side Side>
inline constexpr std::size_t kSideBegin=Side==IsekaiCastleBattle::Side::Attackers ? 0 : IsekaiCastleBattle::kAttackerCount;
template<IsekaiCastleBattle::Side Side>
using Venues=std::array<std::optional<std::size_t>,Side==IsekaiCastleBattle::Side::Attackers ?
	IsekaiCastleBattle::kAttackerCount : IsekaiCastleBattle::kDefenderCount>;
using DefenderVenues=Venues<IsekaiCastleBattle::Side::Defenders>;

constexpr PursuitTargets EmptyPursuitTargets() {
	PursuitTargets result{};
	for (auto& target:result) target=kNoPursuit;
	return result;
}

template<IsekaiCastleBattle::Side Side=IsekaiCastleBattle::Side::Defenders>
constexpr PursuitTargets SelectPursuitTargets(PursuitTargets previous,const Venues<Side>& venues,
	const PursuitRejections& failed={},const PursuitVenues& previousVenues={}) {
	constexpr auto first=kSideBegin<Side>;
	auto result=EmptyPursuitTargets();
	std::array<bool,kMaxPursuits> assigned{};
	const auto claim=[&](std::size_t slot,std::size_t actor) {
		if (actor<first || actor-first>=venues.size()) return;
		const auto venue=venues[actor-first];
		if (!venue || *venue>=assigned.size() || assigned[*venue]) return;
		result[slot]=actor;
		assigned[*venue]=true;
	};
	const auto venueOf=[&](std::size_t actor) -> std::optional<std::size_t> {
		if (actor<first || actor-first>=venues.size()) return {};
		const auto venue=venues[actor-first];
		return venue && *venue<kMaxPursuits ? venue : std::nullopt;
	};
	const auto nextInVenue=[&](std::size_t venue) {
		// Start after the last negative route result. A sole candidate is
		// retried on the existing cadence; failures never blacklist actors.
		std::size_t local=0;
		if (failed[venue] && *failed[venue]>=first && *failed[venue]-first<venues.size())
			local=(*failed[venue]-first+1)%venues.size();
		for (std::size_t n=0;n<venues.size();++n) {
			if (venues[local]==venue) return first+local;
			if (++local==venues.size()) local=0;
		}
		return kNoPursuit;
	};
	// Keep the valid contact already in the receiving street rather than
	// allowing an earlier array entry to displace it on a seam crossing.
	for (std::size_t i=0;i<result.size();++i) {
		const auto venue=venueOf(previous[i]);
		if (venue && venue==previousVenues[i] && failed[*venue]!=previous[i]) claim(i,previous[i]);
	}
	for (std::size_t i=0;i<result.size();++i) {
		if (result[i]!=kNoPursuit) continue;
		const auto venue=venueOf(previous[i]);
		if (venue && failed[*venue]!=previous[i]) claim(i,previous[i]);
	}
	// A promoted contact inherits the same venue's slot while other viable
	// tracks (including targets that walked through a door) keep their slots.
	for (std::size_t i=0;i<result.size();++i) {
		if (result[i]!=kNoPursuit) continue;
		const auto venue=venueOf(previous[i]);
		if (venue && !assigned[*venue]) claim(i,nextInVenue(*venue));
	}
	for (std::size_t venue=0;venue<assigned.size();++venue) {
		if (assigned[venue]) continue;
		std::size_t slot=0;
		while (slot<result.size() && result[slot]!=kNoPursuit) ++slot;
		if (slot==result.size()) break;
		claim(slot,nextInVenue(venue));
	}
	return result;
}

inline Router::Obstacles ReadSolids() {
	using namespace IsekaiSiegeCastleDetail;
	using namespace IsekaiCastleMap;
	Router::Obstacles out{};
	std::size_t count=0;
	const auto push=[&](Bounds b) {
		if (count<out.size()) out[count]=b;
		++count;
	};
	for (const auto& site:kSites) {
		ForEachWall(site,[&](Edge,unsigned split,Bounds b){
			if (split!=2u) push(b); // actual open doorway; overhead lintels aren't XZ walls
		});
		ForEachFurnishing(site.layout,[&](const Furnishing& item){
			if (item.item!=Item::Dais) push(FurnishingBounds(site,item));
		});
	}
	// Submit the same floor-level parts used by the real scene. The old room
	// hulls closed every doorway in the shared graph, even where collision and
	// the player already allowed entry. Leave overhead pieces to native height.
	for (std::size_t i=0;i<kRooms.size();++i) {
		const auto shell=IsekaiCastleRoomArchitecture::Describe(i,true);
		for (std::size_t j=0;j<shell.count;++j) {
			const auto& part=shell.parts[j];
			if (part.solid && part.bounds.lower.y<kPlayerMeters)
				push(IsekaiCastleRoomArchitecture::At(shell.anchor,part.bounds));
		}
	}
	for (const auto& prop:IsekaiCastleInterior::Props(true))
		if (prop.solid) push(IsekaiCastleInterior::Footprint(prop));
	for (unsigned lane:{1u,2u}) {
		const float axis=StairAxisX(lane);
		push({{axis-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
			{axis+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairTread*kCourtStairSteps}});
	}
	for (const auto stair:kStairs) {
		const float outside=stair.side*kStairDeckJoint,inside=stair.side*stair.xInward;
		push({{std::min(outside,inside),-2.2f,stair.z-kRailOpening},
			{std::max(outside,inside),kWallWalkY,stair.z+kRailOpening}});
	}
	push(kWellNorth); push(kWellSouth);
	push(kHighridgeDefenseArcMasonry);
	// Even if both endpoints are in the courtyard a straight leg may
	// leave a concave perimeter. Block it with the real curtain and
	// corner foundations, not a separately drawn pair of exterior boxes.
	using namespace IsekaiSiegeTestMaps;
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,[&](std::string_view name,Bounds b,MasonryKind,bool) {
			if (name==".Stone") push(b);
		});
		if (i+1<std::size(CastleWalls)) push(CurtainCorner(CastleWalls[i],false));
	}
	if (count>out.size()) out[0]=Bounds{}; // overflow refuses routing rather than omitting physical walls
	return out;
}

// A released visit owns one graph; a guide only owns a target and its own
// path cursor. Calls to this shared search are sequential on the game tick.
class Navigation {
public:
	Navigation():solids_(ReadSolids()),route_(solids_) {}
	Navigation(const Navigation&)=delete;
	Navigation& operator=(const Navigation&)=delete;
	std::size_t GoalFieldsBuilt() const { return route_.GoalFieldBuildCount(); }
	std::optional<Point> NextFloor(Point from,Point to,Router::RoutePlan& path) {
		return OnFloor(from) && OnFloor(to) ? route_.Next(from,to,&path) : std::nullopt;
	}
	template<class Pick>
	void WithFloorCosts(const std::array<std::optional<Point>,2>& goals,Pick&& pick) {
		route_.WithApproachCosts(goals,[&](auto cost) {
			pick([&](Point feet) {
				constexpr auto inf=(std::numeric_limits<float>::infinity)();
				return OnFloor(feet) ? cost(feet) : std::array<float,2>{inf,inf};
			});
		});
	}
private:
	friend class Guide;
	const Router::Obstacles solids_;
	Router route_;
};

class Guide {
public:
	explicit Guide(Navigation& navigation):nav_(navigation) {}

	bool SetTarget(Point enemy,std::optional<std::size_t> room) {
		if (!OnFloor(enemy) || RoomEngagementAt(enemy)!=room) { Reset(); return false; }
		if (room_==room && target_ && target_->x==enemy.x && target_->y==enemy.y && target_->z==enemy.z) return count_!=0;
		const auto sight=[&](Point from) {
			return std::none_of(nav_.solids_.begin(),nav_.solids_.end(),[&](const auto& b) {
				return b && IsekaiCastleMap::GatePathHits(from,enemy,*b,.025f);
			});
		};
		const auto available=[&](Point p) {
			if (!OnFloor(p) || RoomEngagementAt(p)!=room) return false;
			return std::none_of(nav_.solids_.begin(),nav_.solids_.end(),[&](const auto& b) {
				return b && IsekaiCastleMap::GatePathHits(p,p,*b,Router::Clearance);
			});
		};
		if (room_!=room || !goal_ || std::hypot(goal_->x-enemy.x,goal_->z-enemy.z)>.76f || !sight(*goal_))
			ResetActorPath();
		room_=room;
		target_=enemy;
		options_={}; count_=0;
		if (available(enemy)) { options_[count_++]=enemy; return true; }
		// A body hugging furniture may be reachable from a fighting spot
		// even though routing a fully padded capsule to its centre isn't.
		constexpr std::array<std::array<float,2>,8> around{{
			{{1,0}},{{0,1}},{{-1,0}},{{0,-1}},{{.707f,.707f}},{{-.707f,.707f}},{{-.707f,-.707f}},{{.707f,-.707f}}
		}};
		for (const auto& v:around) {
			Point p{enemy.x+v[0]*.70f,enemy.y,enemy.z+v[1]*.70f};
			p.y=IsekaiHighridgeCourtyard::SupportHeight(p);
			if (available(p) && sight(p)) options_[count_++]=p;
		}
		if (count_==0 && goal_) options_[count_++]=goal_; // last verified stand still faces this opponent
		return count_!=0;
	}
	void Reset() { ResetActorPath(); room_={}; target_={}; options_={}; count_=0; }
	void ResetActorPath() { plan_={}; goal_={}; }

	template<class Pick>
	void WithCosts(Pick&& pick) {
		if (count_<=1) {
			nav_.route_.WithApproachCosts({options_[0],std::nullopt},[&](auto cost) {
				pick([&](Point feet) { return OnFloor(feet) ? cost(feet)[0] : (std::numeric_limits<float>::infinity)(); });
			});
			return;
		}
		nav_.route_.WithApproachOptions(options_,[&](auto choice) {
			pick([&](Point feet) { return OnFloor(feet) ? choice(feet).costSq : (std::numeric_limits<float>::infinity)(); });
		});
	}
	std::optional<Point> Next(Point feet) {
		if (!count_ || !OnFloor(feet)) return {};
		if (goal_) {
			if (const auto next=nav_.route_.Next(feet,*goal_,&plan_)) return next;
			ResetActorPath();
		}
		if (count_==1) goal_=options_[0];
		else nav_.route_.WithApproachOptions(options_,[&](auto choice) {
			const auto best=choice(feet);
			if (best.index<options_.size()) goal_=options_[best.index];
		});
		return goal_ ? nav_.route_.Next(feet,*goal_,&plan_) : std::nullopt;
	}
	std::optional<Point> ResumeFromMargin(Point feet,float bodyRadius) {
		if (!count_ || !OnFloor(feet)) return {};
		const auto next=nav_.route_.RetreatFromPlanningMargin(feet,bodyRadius);
		if (!next) return {};
		auto supported=*next;
		supported.y=IsekaiHighridgeCourtyard::SupportHeight(supported);
		if (!OnFloor(supported)) return {};
		// Never remember an escape as a completed leg of the pursuit.
		ResetActorPath();
		return supported;
	}
private:
	Navigation& nav_;
	Router::RoutePlan plan_;
	std::optional<Point> goal_;
	std::array<std::optional<Point>,8> options_{};
	std::size_t count_=0;
	std::optional<Point> target_;
	std::optional<std::size_t> room_;
};
}
