#pragma once

#include "IsekaiCastleStairs.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiSiegeTestMaps.h"
#include "IsekaiHighridgeBastionRoute.h"

#include <limits>

namespace IsekaiHighridgePerimeter {
using IsekaiCastleMap::Point;
using IsekaiSiegeTestMaps::CastleWalls;
using IsekaiSiegeTestMaps::PlanPoint;
inline constexpr std::size_t kVertices=std::size(CastleWalls)+2;

struct Location {
	std::size_t strip;
	float distance;
};

// The same ordered, axis-aligned walk as the physical curtain and corner
// decks. Its two ends overlap only while the front breach deck exists.
class Course {
public:
	constexpr explicit Course(bool breached): breached_(breached) {
		using namespace IsekaiCastleMap;
		vertices_[0]={breached ? kBreachBay.lower.x : 0.f,kFrontZ};
		for (std::size_t i=0;i<std::size(CastleWalls);++i) vertices_[i+1]=CastleWalls[i];
		vertices_.back()={breached ? kBreachBay.upper.x : 0.f,kFrontZ};
		for (std::size_t i=1;i<kVertices;++i)
			distance_[i]=distance_[i-1]+IsekaiSiegeTestMaps::Abs(vertices_[i].x-vertices_[i-1].x)+
				IsekaiSiegeTestMaps::Abs(vertices_[i].z-vertices_[i-1].z);
	}

	std::optional<Location> Locate(Point p) const {
		using namespace IsekaiCastleMap;
		if (!AtPerimeterWalkHeight(p)) return {};
		if (OnHighridgeDefenseArcDeck(p)) p=kDefenseArcDock;
		std::optional<Location> best;
		float bestSq=(std::numeric_limits<float>::infinity)();
		constexpr float w=IsekaiSiegeCastleDetail::kDeckHalfWidth;
		for (std::size_t i=0;i+1<kVertices;++i) {
			const auto a=vertices_[i],b=vertices_[i+1];
			const bool xAxis=a.z==b.z;
			const float along=xAxis ? p.x : p.z, lateral=xAxis ? p.z-a.z : p.x-a.x;
			const float start=xAxis ? a.x : a.z,end=xAxis ? b.x : b.z;
			// Actual corner decks reach one half-width beyond a segment end.
			// Do not extend the first/last segments across a removed breach.
			const auto before=i>1 ? w : 0.f;
			const auto after=i+3<kVertices ? w : 0.f;
			const float lo=(std::min)(start,end)-(start<end ? before : after);
			const float hi=(std::max)(start,end)+(start<end ? after : before);
			if (along<lo || along>hi || std::fabs(lateral)>w) continue;
			const float projected=std::clamp(along,(std::min)(start,end),(std::max)(start,end));
			const float offset=along-projected;
			const float sq=offset*offset+lateral*lateral;
			if (sq<bestSq) {
				bestSq=sq;
				best=Location{i,distance_[i]+std::fabs(projected-start)};
			}
		}
		return best;
	}

	bool OnExtendedDeck(Point p) const {
		if (IsekaiCastleMap::OnHighridgeDefenseArcDeck(p)) return true;
		if (const auto loc=Locate(p))
			return (loc->strip>0 && loc->strip+2<kVertices) || std::fabs(p.x)>32.f;
		return false;
	}

	std::optional<float> Distance(Point from,Point to) const {
		const auto a=Locate(from),b=Locate(to);
		if (!a || !b) return {};
		const auto lead=[](Point p) { return IsekaiCastleMap::OnHighridgeDefenseArcDeck(p) ?
			std::fabs(p.x-IsekaiCastleMap::kDefenseArcDock.x)+std::fabs(p.z-IsekaiCastleMap::kDefenseArcDock.z) : 0.f; };
		return std::fabs(DirectedGap(*a,*b))+lead(from)+lead(to);
	}

	// Return the next supported lead point, or the final post if already
	// on the same corridor. Closed south frontage permits the shorter way;
	// an open breach requires continuing around the other walls.
	std::optional<Point> Next(Point feet,Point goal) const {
		using namespace IsekaiCastleMap;
		const bool fromBattery=OnHighridgeDefenseArcDeck(feet), toBattery=OnHighridgeDefenseArcDeck(goal);
		if (fromBattery && toBattery) {
			const auto deck=kHighridgeDefenseArcDeckBounds;
			return ApproachWorkSeat(feet,goal,kHighridgeDefenseArc.body.Footprint(),kPerimeterRouteFootprint,
				WorkApproachStrip{deck.lower.z+kPerimeterRouteFootprint,deck.upper.z-.17f-kPerimeterRouteFootprint});
		}
		if (fromBattery) return DefenseArcExitPoint(feet);
		if (toBattery) {
			if (std::hypot(feet.x-kDefenseArcDock.x,feet.z-kDefenseArcDock.z)<.30f)
				return kDefenseArcService;
			return Next(feet,kDefenseArcDock);
		}
		const auto from=Locate(feet),to=Locate(goal);
		if (!from || !to) return {};
		const float circumference=distance_.back();
		const float remaining=DirectedGap(*from,*to);
		const bool forwards=remaining>0.f;
		float nearest=std::fabs(remaining);
		std::optional<Point> result;
		for (std::size_t i=0;i<kVertices;++i) {
			float distance=forwards ? distance_[i]-from->distance : from->distance-distance_[i];
			if (!breached_ && distance<0.f) distance+=circumference;
			if (distance<0.f || distance>=nearest) continue;
			const auto v=vertices_[i];
			if (std::hypot(v.x-feet.x,v.z-feet.z)<=.22f) continue;
			nearest=distance;
			result=Point{v.x,kWallWalkY,v.z};
		}
		return IsekaiHighridgeBastion::WalkAround(feet,result.value_or(goal),
			vertices_[from->strip],vertices_[from->strip+1]);
	}

	// Cross the continuous wall first, then join the existing court stair
	// turn on supported frontage. Do not steer directly from a rear strip
	// to the inward stair mouth over open air.
	std::optional<Point> ToFrontStair(Point feet,unsigned lane) const {
		using namespace IsekaiCastleMap;
		if (!OnExtendedDeck(feet) || lane<1 || lane>2) return {};
		return Next(feet,{StairAxisX(lane),kWallWalkY,kFrontZ});
	}

	bool DirectContact(Point a,Point b) const {
		const float dx=a.x-b.x,dz=a.z-b.z;
		// Same normal contact envelope as the shared curtain. Native LOS and
		// actual attack reach are evaluated by the existing combat pipeline.
		if (dx*dx+dz*dz>36.f || std::fabs(a.y-b.y)>=.55f ||
			(!OnExtendedDeck(a) && !OnExtendedDeck(b))) return false;
		const auto step=Next(a,b);
		return step && step->x==b.x && step->z==b.z;
	}

private:
	float DirectedGap(Location a,Location b) const {
		const float extent=distance_.back();
		float gap=b.distance-a.distance;
		if (!breached_) {
			if (gap>extent*.5f) gap-=extent;
			if (gap<-extent*.5f) gap+=extent;
		}
		return gap;
	}
	bool breached_;
	std::array<PlanPoint,kVertices> vertices_{};
	std::array<float,kVertices> distance_{};
};

inline constexpr Course kIntact{false}, kBreached{true};
inline constexpr const Course& For(bool breached) { return breached ? kBreached : kIntact; }

// Do not count a grounded actor mid-flight as a courtyard or outside target.
// These are the optional side stairs, not lanes in the front-stair queue.
inline std::optional<std::size_t> GroundedSideTreadLane(Point p) {
	using namespace IsekaiCastleMap;
	using namespace IsekaiSiegeCastleDetail;
	for (std::size_t lane=0;lane<std::size(kStairs);++lane) {
		const auto stair=kStairs[lane];
		const auto x=stair.side*p.x;
		if (!(x>=stair.xInward && x<=kStairDeckJoint) || std::fabs(p.z-stair.z)>kStairHalfWidth) continue;
		const auto grade=IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,
			stair.side*stair.xInward,stair.z);
		bool onTread=false;
		ForEachTread(stair,grade,[&](unsigned,Bounds b) {
			if (InPerimeterStrip(p,b) && std::fabs(p.y-b.upper.y)<=.12f) onTread=true;
		});
		if (onTread) return lane;
	}
	return {};
}
inline bool GroundedSideTread(Point p) { return GroundedSideTreadLane(p).has_value(); }
}
