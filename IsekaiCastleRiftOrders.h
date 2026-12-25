#pragma once

#include "IsekaiCastleRiftPassage.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiCastleRoomClosing.h"
#include "IsekaiMistbankExteriorRecovery.h"
#include "IsekaiMistbankStreetOrders.h"
#include "IsekaiSiegeHighridgeWardRoute.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace IsekaiCastleRift {
using IsekaiCastleMap::Point;
using IsekaiCastleMap::Bounds;
using IsekaiCastleMap::LadderApronRoute;
using IsekaiSiegeTestMaps::Map;
using IsekaiCastleBattle::kRosterSize;
using IsekaiCastleBattle::kAttackerCount;

// A route outside the walls must never go through another open entrance.
// Use the existing exterior map and reach the outside point first. The
// published corridor, not this planar graph, owns the crossing.
struct ExteriorDomain {
	Map map;
	static constexpr bool AllowOverlapRetreat=false;
	bool Contains(Point p,float inset) const {
		return IsekaiSiegeTestMaps::InPlayArea(map,p.x,p.z,inset);
	}
};
using CityExterior=IsekaiMistbankExteriorRecovery::Guide;
constexpr std::size_t TowerSlots=std::size(IsekaiSiegeTestMaps::CityWalls)-2;
using Towers=std::array<std::optional<Bounds>,TowerSlots>;
using Exterior=IsekaiCastleMap::CastlePlanarRoute<ExteriorDomain,
	std::tuple_size_v<CityExterior::Obstacles>+TowerSlots,4>;

inline Exterior::Obstacles ExteriorSolids(Map map,const Towers& towers) {
	using namespace IsekaiSiegeTestMaps;
	using namespace IsekaiCastleMap;
	Exterior::Obstacles boxes{};
	if (map==Map::City) {
		const auto city=IsekaiMistbankExteriorRecovery::Obstacles({});
		std::copy(city.begin(),city.end(),boxes.begin());
	} else if (map==Map::Original) {
		// The original enclosure really is a rectangle. Its exterior guide
		// must not see the Highridge perimeter or the open gate as shortcuts.
		boxes[0]=Bounds{kCurtainSolids[0].lower,kCurtainSolids[5].upper};
	} else {
		std::size_t count=0;
		for (std::size_t i=1;i<std::size(CastleWalls);++i) {
			ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,
				[&](std::string_view name,Bounds b,MasonryKind kind,bool solid) {
					if (solid && (name==".Stone" || kind==MasonryKind::Footing)) boxes[count++]=b;
				});
			if (i+1<std::size(CastleWalls)) boxes[count++]=CurtainCorner(CastleWalls[i],false);
		}
		boxes[count++]=Bounds{{kCurtainSolids[0].lower.x,kCourtY,kFrontOuterZ},
			{kCurtainSolids[1].upper.x,kWallWalkY,kFrontInnerZ}};
		for (int side:{-1,1}) boxes[count++]=IsekaiSiegeCastleDetail::SouthWallPier(side,
			TriangleHeight(Map::Castle,side*36.8f,-3.18f));
	}
	std::copy(towers.begin(),towers.end(),boxes.end()-TowerSlots);
	return boxes;
}
// A snapshot from the roster, not a second population or motion authority.
// The same local feet, standing and reservations can come from a GPU roster.
struct Walker {
	IsekaiSiege::EntityRef owner{};
	Point feet{};
	bool outside=false, court=false, freeToStart=false;
	bool airborne=false;
};
using Walkers=std::array<Walker,kRosterSize>;

inline float Along(const Passage& p,Point from) {
	const float x=p.inside.x-p.outside.x,z=p.inside.z-p.outside.z;
	return ((from.x-p.outside.x)*x+(from.z-p.outside.z)*z)/std::hypot(x,z);
}
inline bool SamePassage(const Passage& a,const Passage& b) {
	const auto same=[](Point x,Point y) { return x.x==y.x && x.y==y.y && x.z==y.z; };
	return a.id==b.id && a.width==b.width && same(a.outside,b.outside) && same(a.inside,b.inside);
}
inline bool Usable(Map map,const Passage& p) {
	const auto legal=[&](Point a) {
		return std::isfinite(a.y) && IsekaiSiegeTestMaps::InPlayArea(map,a.x,a.z,Exterior::Clearance);
	};
	const auto court=[&](Point a) {
		return map==Map::City ? IsekaiMistbankDistrict::Inside(a) : map==Map::Castle ?
			IsekaiHighridgeCourtyard::Inside(a) : IsekaiCastleMap::InsideCourtGuardLine(a);
	};
	return std::isfinite(p.width) && p.width>=kRiftProbeDiameter &&
		legal(p.outside) && legal(p.inside) && !court(p.outside) && court(p.inside) &&
		std::hypot(p.inside.x-p.outside.x,p.inside.z-p.outside.z)>2.f*Exterior::Clearance;
}
// Keep one metre between files. A two-sided strip 1.8 m wide has
// validated offsets -0.5 and +0.5, not two arbitrary edge waypoints.
inline unsigned FileCount(const Passage& p) {
	return p.width>=kRiftProbeDiameter+4.f*kRiftProbeSpacing ? 3u :
		p.width>=kRiftProbeDiameter+2.f*kRiftProbeSpacing ? 2u : 1u;
}
inline Passage File(const Passage& p,unsigned lane) {
	const auto files=FileCount(p);
	if (files==1u) return p;
	const float offset=(2.f*static_cast<float>(lane)-static_cast<float>(files-1u))*kRiftProbeSpacing;
	const float dx=p.inside.x-p.outside.x,dz=p.inside.z-p.outside.z;
	const float scale=offset/std::hypot(dx,dz);
	const auto shift=[&](Point a) { return Point{a.x+dz*scale,a.y,a.z-dx*scale}; };
	auto outside=shift(p.outside),inside=shift(p.inside);
	return {p.id,outside,inside,p.width};
}
inline bool Aligned(const Passage& p,Point feet) {
	const float dx=p.inside.x-p.outside.x,dz=p.inside.z-p.outside.z;
	constexpr float arrival=IsekaiLocalStationArrival::StopMeters(IsekaiLocalStationArrival::Mode::FinalAlignment);
	return std::fabs((feet.x-p.outside.x)*dz-(feet.z-p.outside.z)*dx)<=(arrival+.01f)*std::hypot(dx,dz);
}
// A wider (or split) opening need not have its centre in the same place.
// Only an already crossing file can retain its old line, and only if the
// replacement strip still certifies that exact pair of stations.
inline bool IncludesFile(const Passage& active,const Passage& file) {
	const bool across=active.outside.x==active.inside.x;
	const auto cross=[&](Point p){ return across ? p.z : p.x; };
	const auto along=[&](Point p){ return across ? p.x : p.z; };
	const float delta=along(file.outside)-along(active.outside);
	return cross(file.outside)==cross(active.outside) && cross(file.inside)==cross(active.inside) &&
		along(file.inside)-along(active.inside)==delta &&
		std::fabs(delta)<=.5f*(active.width-kRiftProbeDiameter)+.001f &&
		std::fabs(std::remainder(delta,kRiftProbeSpacing))<.001f;
}
// Only for a same-generation guard who actually dropped from a deck.
// Join the closest certified line, never another wall across the city.
// The caller checks the short diagonal from the real landing before use.
inline std::optional<Point> LandingStep(Map map,Point feet,const std::vector<Passage>& openings) {
	float best=(std::numeric_limits<float>::infinity)();
	std::optional<Point> goal;
	for (const auto& p:openings) {
		if (!Usable(map,p)) continue;
		const float length=Along(p,p.inside),at=Along(p,feet);
		if (at < -IsekaiCastleMap::kPlayerMeters || at>=length-Exterior::Reached) continue;
		const float dx=(p.inside.x-p.outside.x)/length,dz=(p.inside.z-p.outside.z)/length;
		const float lateral=(feet.x-p.outside.x)*dz-(feet.z-p.outside.z)*dx;
		const float half=(p.width-kRiftProbeDiameter)*.5f;
		const float line=std::clamp(std::round(lateral/kRiftProbeSpacing)*kRiftProbeSpacing,-half,half);
		const float off=std::fabs(lateral-line);
		if (off>IsekaiCastleMap::kPlayerMeters) continue;
		const float next=std::clamp(at+.70f,0.f,length);
		const float cost=off+std::fabs(next-at);
		if (!(cost<best)) continue;
		best=cost;
		goal=Point{p.outside.x+dx*next+dz*line,feet.y,p.outside.z+dz*next-dx*line};
	}
	return goal;
}
class Orders {
	using CityRouter=IsekaiMistbankDistrict::Router;
	using CastleRouter=IsekaiSiegeHighridgeWard::Navigation;
	struct Assignment {
		IsekaiSiege::EntityRef owner{};
		Passage passage{};
		bool crossing=false;
		unsigned lane=0;
	};
public:
	Orders(Map map,const Towers& towers) : map_(map),solids_(ExteriorSolids(map,towers)),outside_(solids_,{map}) {
		if (map_==Map::Original) original_.emplace(IsekaiCastleMap::CourtExteriorSolids());
	}
	void RefreshTowers(const Towers& towers) {
		// Advance publishes this with the new work hulls, without dropping
		// the live passage queue or any in-flight crossing.
		std::copy(towers.begin(),towers.end(),solids_.end()-TowerSlots);
	}
	bool Assigned(std::size_t index) const {
		return index<orders_.size() && orders_[index].owner.Valid();
	}
	const Passage* Route(std::size_t index) const {
		return Assigned(index) ? &orders_[index].passage : nullptr;
	}
	IsekaiSiege::EntityRef Owner(std::size_t index) const { return orders_[index].owner; }
	// Goals in map-local space. The consumer must still check actual contact,
	// locomotion permission and authority before issuing a station order.
	std::optional<Point> Goal(std::size_t index) const { return goals_[index]; }

	void Advance(const Walkers& walkers,const std::vector<Passage>& published,
		const LadderApronRoute::Obstacles& works,CityRouter* city,CastleRouter* castle,float dt) {
		constexpr auto apronOffset=std::tuple_size_v<CityExterior::Obstacles>-std::tuple_size_v<LadderApronRoute::Obstacles>;
		static_assert(apronOffset>=3*std::size(IsekaiSiegeTestMaps::CastleWalls)-1);
		std::copy(works.begin(),works.end(),solids_.begin()+apronOffset);
		outside_.UpdateObstacles(solids_);
		if (!std::equal(published.begin(),published.end(),live_.begin(),live_.end(),SamePassage)) {
			// Keep the next surviving opening's turn. Repeated edits of the
			// last span must not monopolise the search or restart its timer.
			std::size_t next=0;
			for (std::size_t n=0;n<live_.size();++n) {
				const auto id=live_[(cursor_+n)%live_.size()].id;
				const auto found=std::find_if(published.begin(),published.end(),
					[id](const Passage& p){ return p.id==id; });
				if (found==published.end()) continue;
				next=static_cast<std::size_t>(found-published.begin());
				break;
			}
			if (live_.empty()) dispatch_=0.f;
			live_=published;
			cursor_=next;
		}
		goals_.fill(std::nullopt);
		for (std::size_t i=0;i<orders_.size();++i) if (Assigned(i)) {
			auto& order=orders_[i];
			const auto& w=walkers[i];
			const auto& p=order.passage;
			const auto active=std::find_if(live_.begin(),live_.end(),[&](const Passage& current) {
				return SamePassage(p,current) || (order.crossing && Usable(map_,current) &&
					IncludesFile(current,File(p,order.lane)));
			});
			if (w.owner!=order.owner || active==live_.end()) {
				order={};
				continue;
			}
			order.passage.id=active->id;
			if (i>=kAttackerCount) {
				if (!w.court || !Approaching(p,order.lane)) order={};
				continue;
			}
			if (w.airborne && !order.crossing) { order={}; continue; }
			// The city polygon changes sides at the centre of a side wall.
			// Don't hand a soldier to street AI until clear of the far face.
			if (w.court && (!order.crossing || Along(p,w.feet)>=Along(p,p.inside)-Exterior::Reached))
				order={};
		}
		dispatch_-=dt;
		if (!live_.empty() && dispatch_<=0.f) {
			// Bound reverse searches even when several openings change together.
			dispatch_=(std::max)(.06f,.18f/static_cast<float>(live_.size()));
			const auto& p=live_[cursor_];
			cursor_=(cursor_+1)%live_.size();
			if (Usable(map_,p)) Dispatch(walkers,p,city,castle);
		}
		for (std::size_t i=0;i<orders_.size();++i) if (Assigned(i)) {
			if (walkers[i].airborne) continue;
			const auto feet=walkers[i].feet;
			if (i<kAttackerCount) goals_[i]=AttackStep(i,feet);
			else if (city) {
				auto& path=cityPaths_[i-kAttackerCount];
				if (!path) path=std::make_unique<CityRouter::RoutePlan>();
				if (const auto turn=city->Next(feet,AssignedFile(i).inside,path.get()))
					goals_[i]=IsekaiMistbankDistrict::FloorWaypoint(feet,*turn);
			} else if (castle) goals_[i]=castle->NextFloor(feet,AssignedFile(i).inside,courtPaths_[i-kAttackerCount]);
			else if (original_) goals_[i]=original_->Next(feet,AssignedFile(i).inside);
			if (!goals_[i]) orders_[i]={};
		}
	}
private:
	Passage AssignedFile(std::size_t index) const {
		const auto& order=orders_[index];
		auto p=File(order.passage,order.lane);
		if (map_==Map::Castle) p.inside.y=IsekaiHighridgeCourtyard::SupportHeight(p.inside);
		return p;
	}
	void Dispatch(const Walkers& walkers,const Passage& p,CityRouter* city,CastleRouter* castle) {
		const auto files=FileCount(p);
		std::array<std::size_t,3> attackers{},guards{};
		for (std::size_t i=0;i<orders_.size();++i)
			if (Assigned(i) && orders_[i].passage.id==p.id)
				for (unsigned lane=0;lane<files;++lane) if (InFile(orders_[i],p,lane))
					++(i<kAttackerCount ? attackers : guards)[lane];
		const auto fill=[&](unsigned lane,bool assault,std::size_t vacancies,auto cost) {
			const auto file=File(p,lane);
			const std::size_t first=assault ? 0 : kAttackerCount;
			const std::size_t end=assault ? kAttackerCount : kRosterSize;
			std::array<std::pair<float,std::size_t>,kAttackerCount> rank{};
			std::size_t count=0;
			for (auto i=first;i<end;++i) {
				if (Assigned(i)) continue;
				const auto& walker=walkers[i];
				if (!walker.owner.Valid() || !walker.freeToStart || !(assault ? walker.outside : walker.court)) continue;
				// After a transient closure the exterior planner quite rightly
				// rejects anyone between the faces of the nominally solid wall.
				// Only a currently signed line can complete such a crossing.
				const auto along=Along(file,walker.feet);
				const bool resume=assault && along>=0.f && along<Along(file,file.inside) &&
					Aligned(file,walker.feet);
				const float d=resume ? -along : cost(walker.feet)[0];
				if (std::isfinite(d)) rank[count++]={d,i};
			}
			static_assert(kRosterSize-kAttackerCount<=kAttackerCount);
			std::sort(rank.begin(),rank.begin()+count);
			for (std::size_t j=0;j<count && j<vacancies;++j) {
				const auto i=rank[j].second;
				orders_[i]={walkers[i].owner,p,false,lane};
				if (assault) paths_[i]={};
				else if (city) cityPaths_[i-kAttackerCount].reset();
				else courtPaths_[i-kAttackerCount]={};
			}
		};
		for (unsigned lane=0;lane<files;++lane) {
			const auto file=File(p,lane);
			if (!Usable(map_,file)) continue;
			// Stop looking for candidates once the file is full. Each
			// remaining place uses its own reachable, published centre.
			if (attackers[lane]<3) outside_.WithApproachCosts({file.outside,std::nullopt},
				[&](auto cost) { fill(lane,true,3-attackers[lane],cost); });
			if (guards[lane] || !Approaching(p,lane)) continue;
			const auto defend=[&](auto cost) { fill(lane,false,1,cost); };
			if (city) city->WithApproachCosts({file.inside,std::nullopt},defend);
			else if (castle) castle->WithFloorCosts({file.inside,std::nullopt},defend);
			else if (original_) original_->WithApproachCosts({file.inside,std::nullopt},defend);
		}
	}
	static bool InFile(const Assignment& old,const Passage& p,unsigned lane) {
		if (old.passage.id!=p.id) return false;
		if (SamePassage(old.passage,p)) return old.lane==lane;
		// A retained crossing may now be between two newly centred files.
		const auto a=File(old.passage,old.lane).outside,b=File(p,lane).outside;
		return std::hypot(a.x-b.x,a.z-b.z)<kRiftProbeDiameter;
	}
	bool Approaching(const Passage& passage,unsigned lane) const {
		for (std::size_t i=0;i<kAttackerCount;++i)
			if (Assigned(i) && InFile(orders_[i],passage,lane)) return true;
		return false;
	}
	std::optional<Point> AttackStep(std::size_t index,Point feet) {
		auto& order=orders_[index];
		const auto p=File(order.passage,order.lane);
		const float dx=p.inside.x-p.outside.x,dz=p.inside.z-p.outside.z;
		const float length=std::hypot(dx,dz);
		const float along=Along(p,feet);
		const float lateral=std::fabs((feet.x-p.outside.x)*dz-(feet.z-p.outside.z)*dx)/length;
		if (along<-Exterior::Reached) order.crossing=false;
		else if (Aligned(p,feet) && along<=length)
			order.crossing=true;
		if (!order.crossing) {
			auto next=outside_.Next(feet,p.outside,&paths_[index]);
			if (!next) next=outside_.RetreatFromPlanningMargin(feet,IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
			return next;
		}
		// Follow the assigned probe line only, without widening the published
		// corridor. A station may stop 7 cm short. Aim at a short section of
		// the tested line first so a lateral error is taken out in the apron
		// (>=1.5 m), rather than gradually over the entire wall thickness.
		constexpr float tolerance=kRiftProbeDiameter*.5f-Exterior::Clearance;
		if (lateral>tolerance && along+.60f<length) {
			const float t=((std::max)(0.f,along)+.60f)/length;
			return Point{p.outside.x+dx*t,feet.y,p.outside.z+dz*t};
		}
		return Point{p.inside.x,feet.y,p.inside.z};
	}
	Map map_;
	Exterior::Obstacles solids_;
	Exterior outside_;
	std::optional<IsekaiCastleMap::CourtExteriorRoute> original_;
	std::array<Assignment,kRosterSize> orders_{};
	std::array<std::optional<Point>,kRosterSize> goals_{};
	std::array<Exterior::RoutePlan,kAttackerCount> paths_{};
	std::array<std::unique_ptr<CityRouter::RoutePlan>,kRosterSize-kAttackerCount> cityPaths_{};
	std::array<IsekaiSiegeHighridgeWard::Router::RoutePlan,kRosterSize-kAttackerCount> courtPaths_{};
	std::vector<Passage> live_;
	std::size_t cursor_=0;
	float dispatch_=0.f;
};
} // namespace IsekaiCastleRift
