#pragma once

#include "IsekaiSiegeTestMaps.h"
#include "IsekaiCastleWallSupply.h"
#include "IsekaiCastleWorkApproach.h"
#include "IsekaiCastleStairs.h"

#include <optional>
#include <limits>
#include <string_view>

namespace IsekaiMistbankRampart {
using namespace IsekaiCastleMap;
using IsekaiSiegeTestMaps::PlanPoint;
using IsekaiSiegeTestMaps::CityWalls;
using IsekaiSiegeTestMaps::Map;

inline constexpr std::string_view kRampartPrefix="Mistbank.Rampart.";
inline constexpr float kSupplyMouthHalf=kBayHalfWidth-.10f;
inline constexpr std::array kSharedLadderLandingSpans{6u,7u};

inline constexpr PlanPoint Outward(std::size_t leg) {
	const auto a=CityWalls[leg-1],b=CityWalls[leg];
	return a.x==b.x ? PlanPoint{a.z<b.z ? -1.f : 1.f,0.f} : PlanPoint{0.f,a.x<b.x ? 1.f : -1.f};
}
inline constexpr PlanPoint GuardJoint(std::size_t corner,float lateral) {
	const auto p=CityWalls[corner];
	const auto first=corner ? Outward(corner) : Outward(1);
	const auto next=corner+1<std::size(CityWalls) ? Outward(corner+1) : first;
	return {p.x+lateral*(corner && corner+1<std::size(CityWalls) ? first.x+next.x : first.x),
		p.z+lateral*(corner && corner+1<std::size(CityWalls) ? first.z+next.z : first.z)};
}

// Offset both sides through each miter; spanning independently to the raw
// centerline endpoints leaves an open edge at convex corners.
template<class Emit>
void ForEachRail(std::size_t leg,Emit emit) {
	const auto out=Outward(leg);
	const bool across=out.x==0.f;
	using namespace IsekaiSiegeTestMaps;
	for (int side:{-1,1}) {
		const auto a=GuardJoint(leg-1,side*kDeckHalf),b=GuardJoint(leg,side*kDeckHalf);
		const float runA=across ? a.x : a.z,runB=across ? b.x : b.z;
		const float lo=(std::min)(runA,runB),hi=(std::max)(runA,runB);
		const float border=across ? a.z : a.x,inner=border-side*kRailThickness*(across ? out.z : out.x);
		const auto rail=[&](float start,float end,float bottom,float top,bool teeth) {
			if (end<=start) return;
			const auto u=(std::min)(border,inner),v=(std::max)(border,inner);
			const auto box=across ? Bounds{{start,bottom,u},{end,top,v}} : Bounds{{u,bottom,start},{v,top,end}};
			emit(box,teeth);
		};
		if (side==1) {
			rail(lo,hi,kWallWalkY,kWallWalkY+kWallWalkOuterSill,false);
			for (float p=lo+kMerlonEndReserve;p+kMerlonWidth<hi-kMerlonEndReserve;p+=kMerlonPitch)
				rail(p,p+kMerlonWidth,kWallWalkY+kWallWalkOuterSill,kWallWalkY+kStandardMerlonTop,true);
			continue;
		}
		if (leg!=1 && leg+1!=std::size(CityWalls)) { rail(lo,hi,kWallWalkY,kWallWalkY+.96f,false); continue; }
		const auto site=kAccess[leg==1 ? 0u : 1u];
		constexpr float stairGap=kStairHalfWidth+.16f;
		struct Opening { float x,half; };
		std::array<Opening,3> openings{{{site.stairX,stairGap},{site.bayX,kSupplyMouthHalf},
			{kBatteryMouthX,kBatteryMouthHalf}}};
		const auto count=leg==1 ? openings.size() : openings.size()-1u;
		std::sort(openings.begin(),openings.begin()+count,[](auto a,auto b){return a.x<b.x;});
		float from=lo;
		for (std::size_t i=0;i<count;++i) {
			const auto opening=openings[i];
			rail(from,opening.x-opening.half,kWallWalkY,kWallWalkY+.96f,false);
			from=opening.x+opening.half;
		}
		rail(from,hi,kWallWalkY,kWallWalkY+.96f,false);
	}
}

inline float FootY(const Access& site) {
	return IsekaiSiegeTestMaps::TriangleHeight(Map::City,site.stairX,kStairFootZ);
}
inline constexpr Point DeckMouth(const Access& site) { return {site.stairX,kWallWalkY,kFrontZ}; }
inline constexpr Bounds StairFootprint(const Access& site) {
	return {{site.stairX-kStairHalfWidth-.16f,-5.f,kInnerEdgeZ},
		{site.stairX+kStairHalfWidth+.16f,kWallWalkY,kStairFootZ}};
}
template<class Emit>
void ForEachTread(const Access& site,Emit emit) {
	const float foot=FootY(site);
	const auto count=static_cast<unsigned>((std::max)(24.f,std::ceil((kWallWalkY-foot)/kMaxRiser)));
	for (unsigned i=0;i<count;++i) {
		const float a=i/static_cast<float>(count),b=(i+1u)/static_cast<float>(count);
		const float end=i+1u==count ? kInnerEdgeZ : Blend(kStairFootZ,kInnerEdgeZ,b);
		const float top=i+1u==count ? kWallWalkY : Blend(foot,kWallWalkY,b);
		emit(i,Bounds{{site.stairX-kStairHalfWidth,-5.f,end},
			{site.stairX+kStairHalfWidth,top,Blend(kStairFootZ,kInnerEdgeZ,a)}});
	}
}
template<class Emit>
void ForEachCheek(const Access& site,Emit emit) {
	for (int side:{-1,1}) {
		std::optional<Bounds> part;
		unsigned last=0;
		ForEachTread(site,[&](unsigned i,Bounds b) {
			if (!i) return; // no wall in front of the first step
			if (!part) {
				const float edge=site.stairX+side*kStairHalfWidth;
				part=Bounds{{(std::min)(edge,edge+side*.16f),b.lower.y,b.lower.z},
					{(std::max)(edge,edge+side*.16f),b.upper.y+.72f,b.upper.z}};
			}
			part->lower.z=b.lower.z;
			part->upper.y=b.upper.y+.72f;
			last=i;
			if (i%4u==0) { emit(side,i,*part); part.reset(); }
		});
		if (part) emit(side,last,*part);
	}
}

inline constexpr Bounds SupplyDeck(const Access& site) {
	return {{site.bayX-kBayHalfWidth,kWallWalkY-.19f,kInnerEdgeZ},{site.bayX+kBayHalfWidth,kWallWalkY,kBayRearZ}};
}
inline constexpr Point Pickup(const Access& site) { return {site.bayX,kWallWalkY,1.63f}; }
inline constexpr Point Crate(const Access& site) { return {site.bayX,kWallWalkY,2.78f}; }
inline constexpr Bounds CrateBounds(const Access& site) {
	const auto p=Crate(site);
	return {{p.x-.71f,p.y,p.z-.39f},{p.x+.71f,p.y+1.07f,p.z+.39f}};
}
inline std::optional<std::size_t> InspectSupply(Point feet) {
	if (!std::isfinite(feet.y) || std::fabs(feet.y-kWallWalkY)>.14f) return {};
	for (std::size_t i=0;i<kAccess.size();++i) {
		const auto bay=SupplyDeck(kAccess[i]);
		if (feet.x>bay.lower.x+.15f && feet.x<bay.upper.x-.15f && feet.z>bay.lower.z && feet.z<bay.upper.z)
			return i;
	}
	return {};
}
inline bool MatchesSupplyGround(std::size_t site,bool owned,bool ground,std::string_view name,float y,float normalY) {
	return site<kAccess.size() && owned && ground && name==kAccess[site].supplyDeck &&
		std::fabs(y-kWallWalkY)<=.045f && normalY>=.80f;
}
inline bool OnBatteryDeck(Point p) {
	const auto& b=kBatteryDeck;
	return std::fabs(p.y-kWallWalkY)<=.17f && p.x>=b.lower.x && p.x<=b.upper.x && p.z>b.lower.z && p.z<=b.upper.z;
}
inline bool OnDeck(Point feet) {
	if (!std::isfinite(feet.y) || std::fabs(feet.y-kWallWalkY)>.17f) return false;
	if (InspectSupply(feet) || OnBatteryDeck(feet)) return true;
	for (std::size_t i=1;i<std::size(CityWalls);++i) {
		const auto a=CityWalls[i-1],b=CityWalls[i];
		const float ax=(std::min)(a.x,b.x),bx=(std::max)(a.x,b.x),az=(std::min)(a.z,b.z),bz=(std::max)(a.z,b.z);
		if (feet.x>=ax-kDeckHalf && feet.x<=bx+kDeckHalf && feet.z>=az-kDeckHalf && feet.z<=bz+kDeckHalf &&
			(std::fabs(feet.x)>=32.f || feet.z>kFrontInnerZ+kDeckHalf)) return true;
	}
	return false;
}
inline bool OnStair(Point feet) {
	for (const auto& site:kAccess) {
		const auto b=StairFootprint(site);
		if (!(feet.x>=b.lower.x && feet.x<=b.upper.x && feet.z>=b.lower.z && feet.z<=b.upper.z)) continue;
		bool top=false;
		ForEachTread(site,[&](unsigned,Bounds tread) {
			if (feet.z>=tread.lower.z && feet.z<=tread.upper.z && std::fabs(feet.y-tread.upper.y)<=.16f) top=true;
		});
		if (top) return true;
	}
	return false;
}

// Signed curvilinear distance along the same centerline as the published
// deck. New long-wall pursuits never steer in XZ across an open corner.
class WalkCourse {
	static constexpr std::size_t kCount=std::size(CityWalls)+2u;
	struct Location { float station,offset; std::size_t leg; PlanPoint projection; };
public:
	constexpr explicit WalkCourse(bool breached):breached_(breached) {
		route_[0]={breached ? kBreachBay.lower.x : 0.f,kFrontZ};
		for (std::size_t i=0;i<std::size(CityWalls);++i) route_[i+1]=CityWalls[i];
		route_.back()={breached ? kBreachBay.upper.x : 0.f,kFrontZ};
		for (std::size_t i=1;i<kCount;++i)
			length_[i]=length_[i-1]+IsekaiSiegeTestMaps::Abs(route_[i].x-route_[i-1].x)+
				IsekaiSiegeTestMaps::Abs(route_[i].z-route_[i-1].z);
	}

	std::optional<Point> Next(Point feet,Point target) const {
		const auto valid=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
		if (!valid(feet) || !valid(target)) return {};
		const bool fromBattery=OnBatteryDeck(feet),toBattery=OnBatteryDeck(target);
		if (fromBattery && toBattery) return {}; // walk inside the bay with physical clearance and local orders
		if (fromBattery) {
			constexpr float clear=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
			const auto aisle=ApproachWorkSeat(feet,kBatteryService,kBatteryBodyFootprint,clear,
				WorkApproachStrip{kBatteryDeck.lower.z+clear,kBatteryDeck.upper.z-.28f-clear});
			if (!aisle) return {};
			return std::hypot(feet.x-kBatteryService.x,feet.z-kBatteryService.z)<=.24f ? kBatteryDock : *aisle;
		}
		if (toBattery && std::hypot(feet.x-kBatteryDock.x,feet.z-kBatteryDock.z)<=.24f) return kBatteryService;
		if (const auto bay=InspectSupply(feet)) {
			if (InspectSupply(target)==bay) return {}; // crate and nearby contact remain native
			const auto p=Pickup(kAccess[*bay]);
			if (std::fabs(feet.x-p.x)>.24f) return Point{p.x,kWallWalkY,feet.z};
			return Point{p.x,kWallWalkY,kFrontZ};
		}
		const auto targetBay=InspectSupply(target);
		const auto goal=toBattery ? kBatteryDock :
			targetBay ? Point{kAccess[*targetBay].bayX,kWallWalkY,kFrontZ} : target;
		const auto from=Locate(feet),to=Locate(goal);
		if (!from || !to) return {};
		if (targetBay && std::hypot(goal.x-feet.x,goal.z-feet.z)<=.26f)
			return Pickup(kAccess[*targetBay]);
		const float span=length_.back();
		float gap=to->station-from->station;
		if (!breached_) {
			if (gap>span*.5f) gap-=span;
			if (gap<-span*.5f) gap+=span;
		}
		if (std::fabs(gap-(to->station-from->station))<.001f && from->leg==to->leg)
			return goal;
		if (from->offset>.34f)
			return Point{from->projection.x,kWallWalkY,from->projection.z};
		float nearest=std::fabs(gap);
		Point result=goal;
		for (std::size_t i=0;i<kCount;++i) {
			float delta=gap>=0.f ? length_[i]-from->station : from->station-length_[i];
			if (!breached_ && delta<0.f) delta+=span;
			if (delta<0.f || delta>=nearest ||
				std::hypot(feet.x-route_[i].x,feet.z-route_[i].z)<=.24f) continue;
			nearest=delta;
			result={route_[i].x,kWallWalkY,route_[i].z};
		}
		return result;
	}
	std::optional<float> Distance(Point a,Point b) const {
		const auto from=Locate(a),to=Locate(b);
		if (!from || !to) return {};
		const auto along=std::fabs(to->station-from->station);
		return (breached_ ? along : (std::min)(along,length_.back()-along))+from->offset+to->offset;
	}
	struct PursuitPosition { float station, approach; std::size_t branch; };
	std::optional<PursuitPosition> ProjectForPursuit(Point feet) const {
		if (!OnDeck(feet) && !OnSharedSouthUpperDeck(feet,breached_)) return {};
		// Branches join the main walk at their actual portals. Do not
		// project a deep bay across its rail or classify a roof as a walk.
		const auto bay=InspectSupply(feet);
		const bool battery=OnBatteryDeck(feet);
		const auto entry=battery ? kBatteryDock :
			bay ? Point{kAccess[*bay].bayX,kWallWalkY,kFrontZ} : feet;
		const auto along=Locate(entry);
		if (!along) return {};
		return PursuitPosition{along->station,along->offset+std::hypot(feet.x-entry.x,feet.z-entry.z),
			battery ? kAccess.size()+1u : bay ? *bay+1u : 0u};
	}
	float PursuitDistance(PursuitPosition a,PursuitPosition b) const {
		// Both already in the same annex: no graph edge inside a battery or
		// rack; its close engagements belong to native obstacle checks.
		if (a.branch && a.branch==b.branch) return (std::numeric_limits<float>::infinity)();
		const float gap=std::fabs(a.station-b.station);
		return (breached_ ? gap : (std::min)(gap,length_.back()-gap))+a.approach+b.approach;
	}
	// Contact on one stretch is measured across its walkable width, not
	// via the centerline. Distinct stretches still need the short connected
	// route; use the native obstruction query after this support test.
	bool LocalContact(Point a,Point b,float maxDistance) const {
		if (!(maxDistance>0.f && std::fabs(a.y-kWallWalkY)<=.18f && std::fabs(b.y-kWallWalkY)<=.18f) ||
			!(std::hypot(a.x-b.x,a.z-b.z)<=maxDistance)) return false;
		struct Mouth { std::size_t deck; float x,half; };
		const auto mouth=[](Point p)->std::optional<Mouth> {
			if (OnBatteryDeck(p)) return Mouth{kAccess.size(),kBatteryMouthX,kBatteryMouthHalf};
			if (const auto bay=InspectSupply(p)) return Mouth{*bay,kAccess[*bay].bayX,kSupplyMouthHalf};
			// The map also mounts both common ladder-head landings.
			// Their inside edges are authored by the same south curtain boxes.
			if (p.z>kInnerEdgeZ)
				for (const auto i:kSharedLadderLandingSpans) {
					const auto& deck=kCurtainSolids[i];
					if (p.x>=deck.lower.x && p.x<=deck.upper.x && p.z<=deck.upper.z)
						return Mouth{kAccess.size()+1u+i,(deck.lower.x+deck.upper.x)*.5f,
							(deck.upper.x-deck.lower.x)*.5f};
				}
			return {};
		};
		const auto aSide=mouth(a),bSide=mouth(b);
		if (aSide || bSide) {
			if (aSide && bSide) return aSide->deck==bSide->deck;
			const auto opening=aSide ? *aSide : *bSide;
			const auto alcove=aSide ? a : b,wall=aSide ? b : a;
			if (wall.z<kFrontZ-kDeckHalf || wall.z>kInnerEdgeZ || !Locate(wall)) return false;
			// Crossing from a side platform is only a local contact through
			// its actual cut in the inner parapet, not through its shoulders.
			const auto span=alcove.z-wall.z;
			if (!(span>0.f)) return false;
			const auto across=(kInnerEdgeZ-wall.z)/span;
			const auto x=wall.x+(alcove.x-wall.x)*across;
			return std::fabs(x-opening.x)<=opening.half;
		}
		const auto from=Locate(a),to=Locate(b);
		if (!from || !to) return false;
		if (from->leg==to->leg) return true;
		const auto along=std::fabs(to->station-from->station);
		return (breached_ ? along : (std::min)(along,length_.back()-along))+from->offset+to->offset<=maxDistance;
	}
private:
	std::optional<Location> Locate(Point p) const {
		if (std::fabs(p.y-kWallWalkY)>.18f ||
			(breached_ && p.z>=kFrontOuterZ && p.z<=kFrontInnerZ && p.x>kBreachBay.lower.x && p.x<kBreachBay.upper.x)) return {};
		std::optional<Location> best;
		for (std::size_t i=1;i<kCount;++i) {
			const auto a=route_[i-1],b=route_[i];
			const auto clampAxis=[](float t,float x,float y){return std::clamp(t,(std::min)(x,y),(std::max)(x,y));};
			const PlanPoint c{clampAxis(p.x,a.x,b.x),clampAxis(p.z,a.z,b.z)};
			const auto meters=std::hypot(c.x-p.x,c.z-p.z);
			if (meters>kDeckHalf || (best && meters>=best->offset)) continue;
			best=Location{length_[i-1]+std::fabs(c.x-a.x)+std::fabs(c.z-a.z),meters,i,c};
		}
		return best;
	}
	bool breached_;
	std::array<PlanPoint,kCount> route_{};
	std::array<float,kCount> length_{};
};
inline constexpr WalkCourse kOpenRampart{true},kUnbrokenRampart{false};
inline constexpr const WalkCourse& Course(bool breached) { return breached ? kOpenRampart : kUnbrokenRampart; }
}
