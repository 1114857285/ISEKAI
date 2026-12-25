#pragma once

#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiMistbankDistrict.h"
#include "IsekaiMistbankRampart.h"
#include "LocalStationArrival.h"

namespace IsekaiMistbankDistrict {
struct Domain {
	static constexpr bool AllowOverlapRetreat=false;
	constexpr bool Contains(Point p,float inset) const { return Inside(p,inset); }
};
// Reuse the original curtain/parcel allowance; each access contributes a
// flight and two piers, plus the single battery. Room data pays for its
// own furniture and wall shoulders, including the granary's buttresses.
inline constexpr std::size_t kFloorObstacles=152+IsekaiMistbankWard::kWardFloorObstacleBudget+
	3*IsekaiMistbankRampart::kAccess.size()+1u;
using Router=IsekaiCastleMap::CastlePlanarRoute<Domain,kFloorObstacles,2>;
using StreetRouter=IsekaiCastleMap::CastlePlanarRoute<Domain,kFloorObstacles+kRooms,2>;
using IsekaiCastleMap::Bounds;

// Consume the same boxes as the ordinary game, not visual roofs or a second
// copy of the streets. Returning no graph on invalid capacity fails closed.
template<class Primitives,class IsWall>
std::optional<Router::Obstacles> CollectWalls(const Primitives& map,IsWall isWall) {
	using namespace IsekaiCastleMap;
	Router::Obstacles boxes{};
	std::size_t count=0;
	for (const auto& p:map) {
		if (!isWall(p)) continue;
		const auto name=std::string_view(p.name);
		if (name.rfind(IsekaiMistbankRampart::kRampartPrefix,0)==0 &&
			(name.find(".Stair.Wall")!=std::string_view::npos || name.find(".Rail.")!=std::string_view::npos))
			continue; // the wider flight/wall below bounds the city-floor search
		const Point center{p.position.x-kWorldOriginX,p.position.y,p.position.z-kWorldOriginZ};
		const Point half{p.scale.x*.5f,p.scale.y*.5f,p.scale.z*.5f};
		const Bounds b{{center.x-half.x,center.y-half.y,center.z-half.z},
			{center.x+half.x,center.y+half.y,center.z+half.z}};
		if (b.upper.z<kCourtGuardFront-Router::Clearance) continue;
		const float floor=FloorY(center);
		if (b.upper.y<floor-.03f || b.lower.y>=floor+IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters) continue;
		if (count==boxes.size()) return {};
		boxes[count++]=b;
	}
	// Upper stair flights are Ground, but climbing still belongs to the
	// original stair controller. Floor pursuit must go around those treads.
	for (unsigned lane:{1u,2u}) {
		if (count==boxes.size()) return {};
		const float x=StairAxisX(lane);
		boxes[count++]=Bounds{{x-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
			{x+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairTread*kCourtStairSteps}};
	}
	for (const auto& site:IsekaiMistbankRampart::kAccess) {
		if (count==boxes.size()) return {};
		boxes[count++]=IsekaiMistbankRampart::StairFootprint(site);
	}
	return boxes;
}

inline Point FloorPoint(float x,float z) {
	return {x,FloorY({x,0.f,z}),z};
}

// The router has certified the XZ leg, not one jump from the start to the
// far corner's elevation. Stream a prefix on the authored floor. A terrain
// cell of look-ahead also handles a ridge where both far endpoints have the
// same height. The ordinary motor still owns real support and step clearance.
inline std::optional<Point> FloorWaypoint(Point feet,Point clearLeg,
	IsekaiLocalStationArrival::Mode arrival=IsekaiLocalStationArrival::Mode::FinalAlignment) {
	using namespace IsekaiLocalStationArrival;
	if (!std::isfinite(feet.y) || !Inside(feet) || !Inside(clearLeg)) return {};
	const float dx=clearLeg.x-feet.x,dz=clearLeg.z-feet.z;
	const float length=std::hypot(dx,dz);
	if (!std::isfinite(length)) return {};
	for (float advance=(std::min)(length,IsekaiCastleMap::kFieldSpacing);;) {
		const auto fraction=length>advance ? advance/length : 1.f;
		const auto point=fraction==1.f ? FloorPoint(clearLeg.x,clearLeg.z) :
			FloorPoint(feet.x+fraction*dx,feet.z+fraction*dz);
		if (Inside(point) && AcceptsWaypointHeight(point.y-feet.y)) return point;
		advance*=.5f;
		if (!(advance>StopMeters(arrival))) return {};
	}
}

inline StreetRouter::Obstacles StreetOnlyObstacles(const Router::Obstacles& walls) {
	StreetRouter::Obstacles result{};
	std::copy(walls.begin(),walls.end(),result.begin());
	// The street detail cannot save time by walking through this or another
	// hall. Reserve whole floor footprints for this query only; native
	// colliders, player paths and the primary assault graph remain untouched.
	for (std::size_t room=0;room<kRooms;++room) {
		const auto& site=IsekaiMistbankWard::kBuildings[room].shell;
		result[kFloorObstacles+room]=Bounds{{site.left,site.floor,site.south},
			{site.right,site.floor+site.eaves,site.north}};
	}
	return result;
}

struct RoomDoorPlane {
	bool alongX;
	float boundary,inward,axis,clearHalfWidth;
	float Depth(Point p) const { return ((alongX ? p.z : p.x)-boundary)*inward; }
	float Tangent(Point p) const { return alongX ? p.x : p.z; }
	bool ClearsJambs(float tangent) const { return std::fabs(tangent-axis)<=clearHalfWidth; }
};

inline RoomDoorPlane AuthoredDoorPlane(const IsekaiSiegeCastleDetail::Site& room,const IsekaiSiegeCastleDetail::Opening& door) {
	using namespace IsekaiMistbankWard;
	return {AlongX(door.edge),DoorBoundary(room,door.edge),Inward(door.edge),door.axis,
		door.width*.5f-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters};
}

inline std::optional<std::size_t> DoorAtThreshold(std::size_t room,Point feet) {
	using namespace IsekaiMistbankWard;
	if (room>=kRooms) return {};
	const auto& shell=kBuildings[room].shell;
	for (std::size_t i=0;i<shell.doorCount;++i) {
		const auto plane=AuthoredDoorPlane(shell,shell.doors[i]);
		if (plane.Depth(feet)==0.f && plane.ClearsJambs(plane.Tangent(feet))) return i;
	}
	return {};
}

enum class RoomDoorDirection { Entering, Leaving };

// Inputs are consecutive supported samples of one actor. Only a sample
// strictly on the destination side proves traversal; a door plane is neutral.
inline std::optional<std::size_t> CrossedRoomDoor(std::size_t room,Point before,Point after,
	RoomDoorDirection direction=RoomDoorDirection::Entering) {
	using namespace IsekaiMistbankWard;
	if (room>=kRooms) return {};
	const auto& shell=kBuildings[room].shell;
	const float orientation=direction==RoomDoorDirection::Entering ? 1.f : -1.f;
	for (std::size_t i=0;i<shell.doorCount;++i) {
		const auto plane=AuthoredDoorPlane(shell,shell.doors[i]);
		const float from=plane.Depth(before)*orientation,to=plane.Depth(after)*orientation;
		if (!(from<=0.f && to>0.f)) continue;
		const float t=-from/(to-from);
		const float a=plane.Tangent(before),b=plane.Tangent(after);
		if (plane.ClearsJambs(a+(b-a)*t)) return i;
	}
	return {};
}

class RoomIngressHistory {
public:
	void Observe(Point feet,std::optional<std::size_t> venue) {
		if (!venue) { // airborne, on the wrong floor, or unavailable
			previousStreet_.reset();
			return;
		}
		if (*venue>=kRooms) {
			previousStreet_=IsStreetVenue(*venue) ? std::optional{feet} : std::nullopt;
			entry_.reset();
			return;
		}
		if (previousStreet_) {
			const auto door=CrossedRoomDoor(*venue,*previousStreet_,feet);
			entry_=door ? std::optional<Entry>{Entry{*venue,*door}} : std::nullopt;
		} else if (entry_ && entry_->room!=*venue) entry_.reset();
		previousStreet_.reset();
	}

	std::optional<std::size_t> DoorFor(std::size_t room) const {
		if (!entry_ || entry_->room!=room) return {};
		return entry_->door;
	}
private:
	struct Entry { std::size_t room,door; };
	std::optional<Point> previousStreet_;
	std::optional<Entry> entry_;
};

// An exit is an edge, not a remembered goal. Require consecutive supported
// room/street observations and use the same jamb-clearance test in reverse.
class RoomEgressHistory {
public:
	struct Crossing { std::size_t room,door,street; };
	std::optional<std::size_t> Observe(Point feet,std::optional<std::size_t> venue) {
		crossing_.reset();
		if (venue && IsStreetVenue(*venue) && previous_) {
			const auto sameThreshold=[&](std::size_t door) {
				return !previous_->threshold || *previous_->threshold==door;
			};
			if (const auto door=DoorAtThreshold(previous_->room,feet); door && sameThreshold(*door)) {
				// Keep the previous room assignment while supported on its real
				// doorway. Standing still and stepping back are not a new venue.
				previous_->feet=feet;
				previous_->threshold=door;
				return previous_->room;
			}
			if (const auto door=CrossedRoomDoor(previous_->room,previous_->feet,feet,RoomDoorDirection::Leaving);
				door && sameThreshold(*door))
				crossing_=Crossing{previous_->room,*door,*venue};
		}
		if (venue && *venue<kRooms) previous_=Sample{*venue,feet,{}};
		else previous_.reset();
		return venue;
	}
	const std::optional<Crossing>& Now() const { return crossing_; }
private:
	struct Sample { std::size_t room; Point feet; std::optional<std::size_t> threshold; };
	std::optional<Sample> previous_;
	std::optional<Crossing> crossing_;
};

inline std::array<std::optional<Point>,2> OtherDoorPosts(std::size_t room,std::size_t enteredThrough) {
	using namespace IsekaiMistbankWard;
	std::array<std::optional<Point>,2> result{};
	if (room>=kRooms) return result;
	const auto& site=kBuildings[room].shell;
	if (site.doorCount!=2 || enteredThrough>=site.doorCount) return result;
	const auto& door=site.doors[1u-enteredThrough];
	const float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	const auto center=DoorPoint(site,door,-(StreetRouter::Clearance+2.f*radius));
	for (std::size_t i=0;i<result.size();++i) {
		auto p=center;
		const float tangent=(i==0 ? -1.f : 1.f)*(door.width*.5f+StreetRouter::Clearance+radius);
		if (AlongX(door.edge)) p.x+=tangent; else p.z+=tangent;
		p=FloorPoint(p.x,p.z);
		if (const auto where=Venue(p); where && IsStreetVenue(*where)) result[i]=p;
	}
	return result;
}

// Bow cover is farther back than an infantry post, with the central doorway
// strip left free. Use each real opening, not a point inside the enemy's room.
inline std::array<std::optional<Point>,4> DoorFiringAngles(std::size_t room) {
	using namespace IsekaiMistbankWard;
	std::array<std::optional<Point>,4> result{};
	if (room>=kRooms) return result;
	const auto& shell=kBuildings[room].shell;
	for (std::size_t i=0;i<shell.doorCount;++i) {
		const auto& door=shell.doors[i];
		const float sidestep=door.width*.5f+StreetRouter::Clearance;
		const auto center=DoorPoint(shell,door,-2.f*sidestep);
		for (std::size_t j=0;j<2;++j) {
			const auto offset=j==0 ? -sidestep : sidestep;
			const auto p=AlongX(door.edge) ? FloorPoint(center.x+offset,center.z) : FloorPoint(center.x,center.z+offset);
			const auto where=Venue(p);
			if (where && IsStreetVenue(*where)) result[2u*i+j]=p;
		}
	}
	return result;
}

// A transient hit may keep an existing intent, but is never a floor
// opportunity. Reuse the actual city envelope and floor below the feet.
inline bool HoldContactDuringHit(Point feet,bool alive,bool grounded,bool traversing,float hitStun) {
	if (!alive || grounded || traversing || !std::isfinite(hitStun) || !(hitStun>0.f) ||
		!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) || !Inside(feet)) return false;
	const auto floor=FloorPoint(feet.x,feet.z);
	return feet.y>=floor.y && Venue(floor).has_value();
}

inline constexpr float kContactSpacing=3.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
inline constexpr float kMinContactSpacing=2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
inline constexpr float kContactFootDelta=.32f;

enum class ContactDuty { Unavailable, Infantry, BowReserve };

inline bool PreferContactRoute(ContactDuty candidate,float cost,ContactDuty incumbent,float incumbentCost) {
	if (candidate==ContactDuty::Unavailable || !std::isfinite(cost) || cost<0.f) return false;
	if (incumbent==ContactDuty::Unavailable) return true;
	if (candidate!=incumbent) return candidate==ContactDuty::Infantry;
	return cost<incumbentCost;
}

inline bool WithinContactReach(Point at,Point enemy,float reach) {
	const float x=at.x-enemy.x,z=at.z-enemy.z;
	const float separation=x*x+z*z;
	return std::isfinite(reach) && reach>0.f && std::fabs(at.y-enemy.y)<=kContactFootDelta &&
		separation>=kMinContactSpacing*kMinContactSpacing && separation<=reach*reach;
}

inline bool ClearContactLine(Point at,Point enemy,const Router::Obstacles& walls) {
	return Inside(at) && std::fabs(at.y-enemy.y)<=kContactFootDelta &&
		std::none_of(walls.begin(),walls.end(),[&](const auto& box) {
			return box && IsekaiCastleMap::GatePathHits(at,enemy,*box,.04f);
		});
}

inline bool StandingContactIsClear(Point at,const Router::Obstacles& walls) {
	return Inside(at,Router::Clearance) &&
		std::none_of(walls.begin(),walls.end(),[&](const auto& box) {
			return box && IsekaiCastleMap::GatePathHits(at,at,*box,Router::Clearance);
		});
}

inline constexpr float kTightContactSpacing=kMinContactSpacing+IsekaiCastleMap::kGateApproachSkin;
inline constexpr std::size_t kNominalContactDirections=8;
inline constexpr float kContactTurnRadians=6.28318530718f;
// Subdivide the same eight sectors so adjacent near samples are at most
// half a capsule radius apart. No room-specific distances or approach slots.
inline constexpr auto kTightContactSubdivisions=1u+static_cast<unsigned>(
	kContactTurnRadians*kTightContactSpacing/kNominalContactDirections /
	(.5f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters));
inline constexpr auto kTightContactDirections=kNominalContactDirections*kTightContactSubdivisions;

struct ContactApproachGoals {
	std::array<std::optional<Point>,kTightContactDirections> positions{};
	bool tight=false;
};

inline ContactApproachGoals PlanContactGoals(Point enemy,const Router::Obstacles& walls,bool tightOnly=false) {
	ContactApproachGoals goals{};
	auto& result=goals.positions;
	if (!OnFloor(enemy)) { goals.tight=true; return goals; }
	const auto accept=[&](std::size_t i,float dx,float dz,float spacing) {
		const auto p=FloorPoint(enemy.x+dx*spacing,enemy.z+dz*spacing);
		if (StandingContactIsClear(p,walls) && ClearContactLine(p,enemy,walls)) result[i]=p;
	};
	constexpr std::array<std::array<float,2>,kNominalContactDirections> directions{{{1,0},{-1,0},{0,1},{0,-1},
		{.7071f,.7071f},{-.7071f,.7071f},{.7071f,-.7071f},{-.7071f,-.7071f}}};
	if (!tightOnly) {
		for (std::size_t i=0;i<directions.size();++i)
			accept(i,directions[i][0],directions[i][1],kContactSpacing);
		if (std::any_of(result.begin(),result.end(),[](const auto& p){return p.has_value();})) return goals;
	}

	// Tighter ring when the comfortable stand-off has no legal foothold or
	// the director has exhausted its reachable, in-range choices. The router
	// still picks a connected path
	// and the native motor and hit solver still authorize travel and attacks.
	static const auto tight=[] {
		std::array<std::array<float,2>,kTightContactDirections> ring{};
		for (std::size_t i=0;i<ring.size();++i) {
			const auto angle=kContactTurnRadians*static_cast<float>(i)/static_cast<float>(ring.size());
			ring[i]={std::cos(angle),std::sin(angle)};
		}
		return ring;
	}();
	for (std::size_t i=0;i<tight.size();++i)
		accept(i,tight[i][0],tight[i][1],kTightContactSpacing);
	goals.tight=true;
	return goals;
}

inline auto ContactGoals(Point enemy,const Router::Obstacles& walls) {
	return PlanContactGoals(enemy,walls).positions;
}

template<std::size_t Count>
class ContactSlots {
public:
	struct Claim {
		std::size_t actor=Count,target=Count;
		Point goal{}, observedTarget{};
		Router::RoutePlan path{};
		bool endpointLive=false;
		bool suspendedByHit=false;
		bool retryTight=false;
	};
	static constexpr std::size_t Size=2*kVenueCount; // one detail per side and active venue
	std::array<Claim,Size> slots{};

	void Reset() { for (auto& slot:slots) slot={}; cursor_=repairCursor_=0; }
	std::size_t NextReview() { const auto result=cursor_; cursor_=(cursor_+1)%Size; return result; }
	std::size_t NextRepair() { const auto result=repairCursor_; repairCursor_=(repairCursor_+1)%Size; return result; }
	bool AssignedElsewhere(std::size_t actor,std::size_t index) const {
		for (std::size_t i=0;i<Size;++i) if (i!=index && slots[i].actor==actor) return true;
		return false;
	}
private:
	std::size_t cursor_=0,repairCursor_=0;
};

// Mobile court reserves only; the existing front guards/dispatched stair
// response and player never get reassigned to these indoor holding posts.
struct Post { std::size_t index; Point feet; std::size_t adjoiningStreet; };
inline std::optional<Post> ReservePost(const IsekaiCastleBattle::Slot& slot) {
	if (!IsekaiCastleMap::CourtWallResponseEligible(slot)) return {};
	using namespace IsekaiMistbankWard;
	// Existing mobile reserves, ordered by increasing depth from the gate.
	// Keep slots held by the gate, breach, engineers and the player.
	const auto key=std::find_if(kBuildings.begin(),kBuildings.end(),
		[&](const auto& building){return building.reserveIndex==slot.formationIndex;});
	if (key==kBuildings.end()) return {};
	const auto i=static_cast<std::size_t>(key-kBuildings.begin());
	const auto& room=key->shell;
	const auto rear=DoorPoint(room,room.doors[1],2.75f);
	const auto main=DoorPoint(room,room.doors[0],-1.f);
	return Post{i,FloorPoint(rear.x,rear.z),StreetVenue(main)};
}
// A sortie borrows only free reserves. A room posting belongs to the local
// defender; a committed flight keeps ownership through both stair landings.
inline bool CanLendToCounterpush(const IsekaiCastleBattle::Slot& slot,bool hasCityTransit) {
	return !hasCityTransit && !ReservePost(slot).has_value();
}
inline bool MayRespondTo(const std::optional<Post>& post,std::size_t targetVenue,bool homeThreatened=false) {
	// Street patrol is borrowed from the local post, never the reverse.
	return !post || post->index==targetVenue || (!homeThreatened && post->adjoiningStreet==targetVenue);
}
}
