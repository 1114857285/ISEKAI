#pragma once

#include "IsekaiMistbankRampart.h"

namespace IsekaiMistbankBowSupply {
using namespace IsekaiCastleMap;

struct Post {
	std::size_t wing;
	Point feet;
	std::size_t file;
};
// Keep the original outside post last in each file. The other two archers
// use separate gaps in the very same authored crenellation pitch.
inline constexpr std::array<std::array<unsigned,3>,2> kWingGaps{{{25,27,28},{4,2,1}}};
inline constexpr unsigned kFirstWallFile=9u;
inline constexpr std::size_t kPostsPerWing=kWingGaps.front().size();

inline std::optional<Post> Assigned(const IsekaiCastleBattle::Slot& slot) {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiSiegeTestMaps;
	if (slot.player || slot.side!=Side::Defenders || slot.role!=Role::Archer ||
		slot.formation!=Formation::WallWalk || slot.formationIndex<kFirstWallFile ||
		slot.formationIndex-kFirstWallFile>=kPostsPerWing ||
		(slot.zone!=Zone::West && slot.zone!=Zone::East)) return {};
	const bool west=slot.zone==Zone::West;
	const std::size_t wing=west ? 0u : 1u;
	const auto file=slot.formationIndex-kFirstWallFile;
	const std::size_t leg=west ? 1u : std::size(CityWalls)-1;
	const auto a=IsekaiMistbankRampart::GuardJoint(leg-1,IsekaiMistbankRampart::kDeckHalf);
	const auto b=IsekaiMistbankRampart::GuardJoint(leg,IsekaiMistbankRampart::kDeckHalf);
	constexpr float walkLane=2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kWallSupplySweepSkin;
	const float z=file+1u==kPostsPerWing ? kFrontZ : kFrontZ-walkLane;
	return Post{wing,{CurtainGapCenter((std::min)(a.x,b.x),kWingGaps[wing][file]),kWallWalkY,z},file};
}

enum class Footing { None, Curtain, Alcove };
inline Footing Support(std::size_t wing,bool owned,bool ground,std::string_view name,float y,float normalY) {
	using namespace IsekaiMistbankRampart;
	if (MatchesSupplyGround(wing,owned,ground,name,y,normalY)) return Footing::Alcove;
	if (!owned || !ground || !(std::fabs(y-kWallWalkY)<=.045f) || !(normalY>=.80f)) return Footing::None;
	constexpr std::array<std::string_view,2> deck{"SiegeTest.Curtain.1.Walk","SiegeTest.Curtain.15.Walk"};
	static_assert(std::size(CityWalls)-1==15,"Update the east curtain's matching native floor");
	return wing<deck.size() && name==deck[wing] ? Footing::Curtain : Footing::None;
}
inline Point Mouth(Post post) {
	return {IsekaiMistbankRampart::kAccess[post.wing].bayX,kWallWalkY,kFrontZ};
}
inline Point CurtainLeg(Point feet,Point destination) {
	const Point align{feet.x,kWallWalkY,kFrontZ}, turn{destination.x,kWallWalkY,kFrontZ};
	// Leave the firing line before walking lengthwise past the other posts.
	if (std::fabs(feet.x-destination.x)>.32f)
		return WallSupplyAt(feet,align) ? turn : align;
	return destination;
}
enum class Status { Yield, Move, HoldPost, UseRack };
struct Command {
	Status status=Status::Yield;
	Point point{};
};

// A travelling archer owns this approach from departure until back at post.
// The rack still owns stock and its separate player-facing reservation.
class ApproachLane {
public:
	bool TryEnter(WallSupplyUser who) {
		if (!who.Valid() || (owner_.Valid() && !(owner_==who))) return false;
		owner_=who;
		return true;
	}
	void Leave(WallSupplyUser who) {
		if (owner_==who) owner_={};
	}
private:
	WallSupplyUser owner_{};
};

// The stock is owned by the rack (and visible to player interaction). This
// task owns only a trip and a short lease through the alcove.
class Trip {
	enum class Leg { Idle, Approach, Collect, Exit, Return };
public:
	void Cancel(WallArrowSupply& rack,ApproachLane& lane) {
		if (user_.Valid()) {
			rack.Release(user_);
			lane.Leave(user_);
		}
		user_={};
		leg_=Leg::Idle;
		legLeft_=0.f;
	}
	Command Step(Post post,WallArrowSupply& rack,ApproachLane& lane,WallSupplyUser user,CombatArrowQuiver& arrows,
		Point feet,Footing footing,bool mayUse,bool threatened,float dt,bool exitOccupied=false) {
		if (!std::isfinite(dt) || !(dt>0.f)) return {};
		if (retry_>0.f) retry_=(std::max)(0.f,retry_-dt);
		if (!user.Valid() || (user_.Valid() && !(user_==user)) || threatened || footing==Footing::None) {
			Cancel(rack,lane);
			return {};
		}
		const auto mouth=Mouth(post);
		const auto pickup=IsekaiMistbankRampart::Pickup(IsekaiMistbankRampart::kAccess[post.wing]);
		const auto move=[](Point p) { return Command{Status::Move,p}; };
		const auto leaveBay=[&] {
			// First align in the protected alcove; never cut the rail corner.
			return std::fabs(feet.x-mouth.x)>.24f ? move({mouth.x,kWallWalkY,feet.z}) : move(mouth);
		};
		if (leg_==Leg::Collect) {
			if (!rack.Advance(user,dt)) { Cancel(rack,lane); retry_=kWallArrowVisitSeconds; }
			else if (footing!=Footing::Alcove || !WallSupplyAt(feet,pickup)) {
				rack.Collect(user,false,dt,arrows);
				return move(pickup);
			} else {
				rack.Collect(user,mayUse,dt,arrows);
				if (!rack.Taken()) return {Status::UseRack,pickup};
				leg_=Leg::Exit;
			}
		}
		if (leg_==Leg::Exit) {
			if (footing!=Footing::Curtain || !WallSupplyAt(feet,mouth)) {
				if (!rack.Advance(user,dt)) { Cancel(rack,lane); retry_=kWallArrowVisitSeconds; }
				return leaveBay();
			}
			rack.Release(user); // free the player's rack before the archer walks back
			leg_=Leg::Return;
			legLeft_=kWallArrowVisitSeconds;
		}
		if (leg_==Leg::Return) {
			if (WallSupplyAt(feet,post.feet) || (legLeft_-=dt)<=0.f) Cancel(rack,lane);
			else if (footing==Footing::Alcove) return leaveBay();
			else return move(CurtainLeg(feet,post.feet));
		}
		if (footing==Footing::Alcove) return leaveBay();
		// Curtain support is continuous on this wing; line up at the mouth
		// before turning into the narrow alcove.
		if (leg_==Leg::Approach) {
			if ((legLeft_-=dt)>0.f && rack.CanClaim(user,arrows)) {
				if (!WallSupplyAt(feet,mouth)) return move(CurtainLeg(feet,mouth));
				if (exitOccupied) return move(mouth); // let a displaced defender clear the alcove first
				if (mayUse && rack.Claim(user,arrows)) {
					leg_=Leg::Collect;
					return move(pickup);
				}
			}
			Cancel(rack,lane);
			retry_=kWallArrowVisitSeconds;
		}
		if (!WallSupplyAt(feet,post.feet)) return move(CurtainLeg(feet,post.feet));
		if (mayUse && retry_<=0.f && !exitOccupied && rack.CanClaim(user,arrows) && lane.TryEnter(user)) {
			user_=user;
			leg_=Leg::Approach;
			legLeft_=kWallArrowVisitSeconds;
			return move(CurtainLeg(feet,mouth));
		}
		return {Status::HoldPost,post.feet};
	}
private:
	Leg leg_=Leg::Idle;
	WallSupplyUser user_{};
	float legLeft_=0.f,retry_=0.f;
};
}
