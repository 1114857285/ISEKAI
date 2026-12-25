#pragma once

#include "CombatArrowQuiver.h"
#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleInterior.h"
#include "IsekaiWorldUnits.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace IsekaiCastleMap {
struct WallSupplySite {
	IsekaiCastleInterior::Prop bin;
	Point mouth, take, fallbackPost;
};
inline constexpr std::array<WallSupplySite,2> kWallSupplySites{{
	{{"Cloudbreak.Arrows.West",IsekaiCastleInterior::Art::Crib,{-21.4f,kWallWalkY,4.05f},0,IsekaiCastleInterior::NoRoom,true},
	 {-21.4f,kWallWalkY,.18f},{-21.4f,kWallWalkY,3.15f},{-21.4f,kWallWalkY,-2.12f}},
	{{"Cloudbreak.Arrows.East",IsekaiCastleInterior::Art::Crib,{21.4f,kWallWalkY,4.05f},0,IsekaiCastleInterior::NoRoom,true},
	 {21.4f,kWallWalkY,.18f},{21.4f,kWallWalkY,3.15f},{21.4f,kWallWalkY,-2.12f}},
}};
inline constexpr unsigned kWallArrowCapacity=12;
inline constexpr unsigned kWallArrowRequest=4;
inline constexpr unsigned kWallArrowBatch=8;
inline constexpr unsigned kWallArrowStock=96;
inline constexpr float kWallArrowPickupSeconds=.62f;
inline constexpr float kWallSupplySweepSkin=.035f;
// Gatehouse archers can have about twice a flank archer's round trip.
// Live no-progress detection retains a much shorter bound than this lease.
inline constexpr float kWallArrowVisitSeconds=44.f;

inline bool WallSupplyAt(Point p,Point goal) {
	const float x=p.x-goal.x,z=p.z-goal.z;
	return std::fabs(p.y-goal.y)<=.14f && x*x+z*z<=.32f*.32f;
}
// Reservation covers the narrow trip from the mouth to the rack, not the
// whole walk to a firing post. Include the standing capsule and the next
// calibrated archer. A remaining return leg that recrosses it cannot release.
inline bool WallSupplyReturnClearsLane(const WallSupplySite& site,Point feet,Point post,float radius) {
	if (!(std::isfinite(radius) && radius>0.f) || !std::isfinite(feet.x) || !std::isfinite(feet.z) ||
		!std::isfinite(post.x) || !std::isfinite(post.z)) return false;
	const Bounds lane{{(std::min)(site.mouth.x,site.take.x),site.mouth.y,(std::min)(site.mouth.z,site.take.z)},
		{(std::max)(site.mouth.x,site.take.x),site.take.y,(std::max)(site.mouth.z,site.take.z)}};
	return !GatePathHits(feet,post,lane,radius+IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kWallSupplySweepSkin);
}
inline std::size_t WallSupplyPreferredWing(Point p,bool breached) {
	return p.x<(breached ? kBreachX : 0.f) ? 0u : 1u;
}
inline bool WallSupplyReachableSide(std::size_t wing,Point p,bool breached) {
	if (wing>=kWallSupplySites.size() || !(std::fabs(p.y-kWallWalkY)<=.18f) ||
		!std::isfinite(p.x) || !std::isfinite(p.z)) return false;
	const auto& landing=kCurtainSolids[6+wing];
	if (p.z>kFrontInnerZ-.25f)
		return p.x>=landing.lower.x+.34f && p.x<=landing.upper.x-.34f && p.z<=landing.upper.z-.34f;
	return p.z>=kFrontOuterZ+.34f && (wing==0 ?
		p.x>=-31.65f && p.x<=(breached ? kBreachBay.lower.x-.34f : 0.f) :
		p.x>=(breached ? kBreachBay.upper.x+.34f : 0.f) && p.x<=31.65f);
}
// Player-facing inspection is not pickup permission. Keep the reserve label
// local to the bin on its actual landing, never on the courtyard below it.
inline std::size_t WallSupplyInspectionSite(Point foothold,bool breached) {
	for (std::size_t wing=0;wing<kWallSupplySites.size();++wing) {
		const auto bin=kWallSupplySites[wing].bin.base;
		const float dx=foothold.x-bin.x,dz=foothold.z-bin.z;
		if (dx*dx+dz*dz<=1.60f*1.60f && WallSupplyReachableSide(wing,foothold,breached)) return wing;
	}
	return kWallSupplySites.size();
}
inline bool WallArcherRequestsSupply(const CombatArrowQuiver& arrows) {
	return arrows.Limited() && arrows.Remaining()<=kWallArrowRequest && arrows.Remaining()<arrows.Capacity();
}

enum class ManualWallSupplyCue { Hidden, Approach, FinishAction, Reserved, Empty, Full, Ready, WrongFooting };
struct WallSupplyUser {
	std::uint32_t id=0,generation=0;
	constexpr bool Valid() const { return id!=0 && generation!=0; }
	constexpr bool operator==(const WallSupplyUser& other) const {
		return id==other.id && generation==other.generation;
	}
};
class WallArrowSupply {
public:
	WallArrowSupply()=default;
	explicit WallArrowSupply(unsigned stock):stock_(stock) {}
	unsigned Stock() const { return stock_; }
	WallSupplyUser Holder() const { return holder_; }
	bool Taken() const { return taken_; }
	ManualWallSupplyCue ManualCue(bool atPickup,bool ready,const CombatArrowQuiver& arrows,bool validFooting=true) const {
		if (!atPickup || !arrows.Limited()) return ManualWallSupplyCue::Hidden;
		if (!validFooting) return ManualWallSupplyCue::WrongFooting;
		if (arrows.Remaining()==arrows.Capacity()) return ManualWallSupplyCue::Full;
		if (stock_==0) return ManualWallSupplyCue::Empty;
		if (holder_.Valid()) return ManualWallSupplyCue::Reserved;
		return ready ? ManualWallSupplyCue::Ready : ManualWallSupplyCue::FinishAction;
	}
	unsigned TakeManually(bool atPickup,bool ready,CombatArrowQuiver& arrows) {
		return ManualCue(atPickup,ready,arrows)==ManualWallSupplyCue::Ready ? arrows.TakeFrom(stock_,kWallArrowBatch) : 0u;
	}
	bool CanClaim(WallSupplyUser user,const CombatArrowQuiver& arrows) const {
		return user.Valid() && !holder_.Valid() && stock_>0 && WallArcherRequestsSupply(arrows);
	}
	bool Claim(WallSupplyUser user,const CombatArrowQuiver& arrows) {
		if (!CanClaim(user,arrows)) return false;
		holder_=user; remainingLease_=kWallArrowVisitSeconds; settled_=0;
		taken_=false;
		return true;
	}
	void Release(WallSupplyUser user) {
		if (user==holder_) { holder_={}; taken_=false; settled_=remainingLease_=0; }
	}
	float ReleaseForReturn(WallSupplyUser user) {
		if (!user.Valid() || !(user==holder_) || !taken_ || !(remainingLease_>0.f)) return 0.f;
		const float remaining=remainingLease_;
		Release(user);
		return remaining;
	}
	bool Advance(WallSupplyUser user,float dt) {
		if (!user.Valid() || !(user==holder_) || !(std::isfinite(dt) && dt>0)) return false;
		remainingLease_-=dt;
		if (remainingLease_>0) return true;
		Release(user);
		return false;
	}
	unsigned Collect(WallSupplyUser user,bool atRackAndSafe,float dt,CombatArrowQuiver& arrows) {
		if (!user.Valid() || !(user==holder_) || taken_ || !(std::isfinite(dt) && dt>0)) return 0;
		if (!atRackAndSafe) { settled_=0; return 0; }
		settled_+=dt;
		if (settled_<kWallArrowPickupSeconds) return 0;
		taken_=true;
		return arrows.TakeFrom(stock_,kWallArrowBatch);
	}
private:
	WallSupplyUser holder_{};
	unsigned stock_=kWallArrowStock;
	float settled_=0,remainingLease_=0;
	bool taken_=false;
};

enum class WallSupplyClock { Ordinary, DetachedOuterCombat };
// The aisle lease always runs while it is held. A validated Highridge outer
// return may yield to combat after releasing the aisle; no new holder's
// clock, stock or claim is controlled by that archer.
inline bool AdvanceWallSupplyVisit(WallArrowSupply& rack,WallSupplyUser user,bool detached,float& remaining,float dt,
	WallSupplyClock clock=WallSupplyClock::Ordinary) {
	if (!detached) return rack.Advance(user,dt);
	if (!user.Valid() || !std::isfinite(dt) || !(dt>0.f) || !std::isfinite(remaining) || !(remaining>0.f)) return false;
	if (clock==WallSupplyClock::DetachedOuterCombat) return true;
	return (remaining-=dt)>0.f;
}
inline bool CanSuspendWallSupplyReturn(bool collected,bool assignedDeck,bool grounded,std::size_t wing,Point feet,bool breached) {
	return collected && assignedDeck && grounded && WallSupplyReachableSide(wing,feet,breached);
}
}
