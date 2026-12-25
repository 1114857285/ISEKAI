#include "IsekaiCastleRiftProbe.h"
#include "EcsWorld.h"
#include "PhysicsWorld.h"
#include "IsekaiHighridgeCourtyard.h"
#include "IsekaiMistbankDistrict.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

// 2026-12-16: bounded invalidation after publication, as in dtTileCache::update
// https://github.com/recastnavigation/recastnavigation/blob/v1.6.0/DetourTileCache/Source/DetourTileCache.cpp#L502
// (zlib, reference only). The actual proof uses the game's own signed terrain
// and bidirectional capsule contract from IsekaiCastleBreach::Inspect.
namespace IsekaiCastleRift {
namespace {
using IsekaiCastleMap::Point;
using IsekaiSiegeTestMaps::Map;
constexpr float radius=kRiftProbeDiameter*.5f;
constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
constexpr float skin=.035f;
constexpr unsigned editedBayWall=0;
static_assert(radius>=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+skin);

bool Interior(Map map,Point p) {
	return map==Map::Castle ? IsekaiHighridgeCourtyard::Inside(p) :
		map==Map::City ? IsekaiMistbankDistrict::Inside(p) : IsekaiCastleMap::InsideCourtGuardLine(p);
}
float Floor(Map map,Point p) {
	return map==Map::Original ? IsekaiCastleMap::SampleTerrainTriangle(p.x,p.z) :
		IsekaiSiegeTestMaps::TriangleHeight(map,p.x,p.z);
}

// A wall is axis aligned. The two cross coordinates already include
// both staging margins; there is no extrapolation past a certified line.
struct Wall {
	bool across;
	float lo,hi,out,in;
	Point At(float along,float cross) const {
		return across ? Point{along,0.f,cross} : Point{cross,0.f,along};
	}
};
template<class Emit>
void EnumerateWallSpans(Map map,Emit emit) {
	using namespace IsekaiCastleMap;
	using namespace IsekaiSiegeTestMaps;
	constexpr float margin=1.55f;
	constexpr float half=IsekaiSiegeCastleDetail::kDeckHalfWidth;
	const auto* ring=map==Map::City ? CityWalls : CastleWalls;
	const auto count=map==Map::City ? std::size(CityWalls) : std::size(CastleWalls);
	const bool extended=map!=Map::Original;
	// Merge the collinear extensions into the south spans. The gate is
	// excluded. The west bay additionally needs an explicit ownership switch.
	const float south=kFrontOuterZ-margin-(map==Map::City ? .80f : extended ? .31f : 0.f);
	for (unsigned i:{0u,8u,1u}) {
		const auto b=kCurtainSolids[i];
		emit(Wall{true,extended && i==0 ? ring[1].x : b.lower.x,
			extended && i==1 ? ring[count-2].x : b.upper.x,south,kFrontInnerZ+margin});
	}
	if (!extended) {
		const auto left=kCurtainSolids[3],right=kCurtainSolids[4],back=kCurtainSolids[5];
		emit(Wall{false,left.lower.z,left.upper.z,left.lower.x-margin,left.upper.x+margin});
		emit(Wall{false,right.lower.z,right.upper.z,right.upper.x+margin,right.lower.x-margin});
		emit(Wall{true,back.lower.x,back.upper.x,back.upper.z+margin,back.lower.z-margin});
		return;
	}
	for (std::size_t i=2;i+1<count;++i) {
		const auto a=ring[i-1],b=ring[i];
		const bool across=a.z==b.z;
		const float first=across ? a.x : a.z,last=across ? b.x : b.z,axis=across ? a.z : a.x;
		const float side=(across ? a.x>b.x : a.z<b.z) ? -1.f : 1.f;
		emit(Wall{across,(std::min)(first,last),(std::max)(first,last),
			axis+side*(half+margin+(map==Map::Castle ? .31f : 0.f)),axis-side*(half+margin)});
	}
}

enum class Result { Clear, Unsupported, Blocked };
Result Inspect(const PhysicsWorld& physics,Map map,Point outside,Point inside,ProbeStats& stats) {
	using namespace IsekaiCastleMap;
	PhysicsQueryFilter filter{};
	filter.includeTriggers=filter.includeCharacters=false;
	const auto fail=[&](const char* reason,std::uint64_t owner) {
		if (!stats.firstFailure) { stats.firstFailure=reason; stats.firstOwner=owner; }
		return owner && owner!=kTerrainOwner ? Result::Blocked : Result::Unsupported;
	};
	++stats.tested;
	const float dx=inside.x-outside.x,dz=inside.z-outside.z,dy=inside.y-outside.y;
	const float span=std::hypot(dx,dz),length=std::hypot(span,dy);
	const auto start=ToWorld(outside);
	PhysicsRaycastRequest ray{};
	ray.filter=filter;
	ray.origin={start.x,start.y+height*.5f,start.z};
	ray.maxDistance=length;
	ray.direction={dx/length,dy/length,dz/length};
	const auto wall=physics.Raycast(ray);
	if (wall.hit) return fail("rift_middle_blocked",wall.ownerKey);
	// The central ray is a cheap rejection, never clearance. Both shoulders
	// must have terrain support at entry, under the wall and beyond the exit.
	const auto steps=static_cast<unsigned>(std::ceil(span/kRiftProbeSpacing));
	ray.direction={0.f,-1.f,0.f};
	ray.maxDistance=.50f;
	auto previous=start;
	for (unsigned i=0;i<=steps;++i) {
		const float t=static_cast<float>(i)/steps;
		Point foot{outside.x+t*dx,0.f,outside.z+t*dz};
		for (float offset:{0.f,-.30f,.30f}) {
			const Point sample{foot.x+offset*dz/span,0.f,foot.z-offset*dx/span};
			const float y=Floor(map,sample);
			if (offset==0.f) foot.y=y;
			const auto p=ToWorld(sample);
			ray.origin={p.x,y+.26f,p.z};
			const auto h=physics.Raycast(ray);
			if (!h.hit || h.ownerKey!=kTerrainOwner || h.role!=PhysicsColliderRole::Ground ||
				!(h.normal.y>=.8f && std::fabs(h.position.y-y)<=.04f && std::fabs(y-foot.y)<=.18f))
				return fail("rift_ground_support",h.ownerKey);
		}
		const auto next=ToWorld(foot);
		if (i) {
			if (std::fabs(next.y-previous.y)>.23f) return fail("rift_floor_step",kTerrainOwner);
			const auto sweep=[&](Point a,Point b) {
				return physics.SweepCapsule({a.x,a.y+.5f*height+2.f*skin,a.z},radius,height,
					{b.x-a.x,b.y-a.y,b.z-a.z},filter,skin);
			};
			const auto f=sweep(previous,next);
			if (f.startPenetrating || f.hit) return fail("rift_inbound_capsule",f.ownerKey);
			const auto r=sweep(next,previous);
			if (r.startPenetrating || r.hit) return fail("rift_outbound_capsule",r.ownerKey);
		}
		previous=next;
	}
	return Result::Clear;
}
} // namespace

void Probe::Invalidate(const std::vector<Fracture::Box>& boxes,bool bayEdited) {
	unsigned wall=0;
	const auto touch=[&](Wall w) {
		for (const auto& b:boxes) {
			if (!b.Valid()) continue;
			const float a=w.across ? b.lo.z : b.lo.x, z=w.across ? b.hi.z : b.hi.x;
			if (a>(std::max)(w.out,w.in)+radius || z<(std::min)(w.out,w.in)-radius) continue;
			const float lo=(std::max)(w.lo+radius,(w.across ? b.lo.x : b.lo.z)-radius);
			const float hi=(std::min)(w.hi-radius,(w.across ? b.hi.x : b.hi.z)+radius);
			if (hi<lo) continue;
			const int begin=static_cast<int>(std::ceil(lo/kRiftProbeSpacing));
			const int end=static_cast<int>(std::floor(hi/kRiftProbeSpacing));
			auto it=std::lower_bound(columns_.begin(),columns_.end(),std::pair{wall,begin},
				[](const Column& c,auto key){ return std::pair{c.wall,c.index}<key; });
			for (int index=begin;index<=end;++index) {
				const auto overlapsBody=[&](Point a,Point bFoot) {
					return b.lo.y<=(std::max)(a.y,bFoot.y)+height+.5f &&
						b.hi.y>=(std::min)(a.y,bFoot.y)-.5f;
				};
				if (it!=columns_.end() && it->wall==wall && it->index==index) {
					if (!overlapsBody(it->outside,it->inside)) { ++it; continue; }
					// Never retain an old permission while waiting for a fresh proof.
					it->open=false;
					it->due=it->retries=0;
					++it;
					continue;
				}
				const float along=index*kRiftProbeSpacing;
				auto outside=w.At(along,w.out),inside=w.At(along,w.in);
				if (Interior(map_,outside) || !Interior(map_,inside) ||
					!IsekaiSiegeTestMaps::InPlayArea(map_,outside.x,outside.z,radius) ||
					!IsekaiSiegeTestMaps::InPlayArea(map_,inside.x,inside.z,radius)) continue;
				outside.y=Floor(map_,outside);
				inside.y=Floor(map_,inside);
				if (!overlapsBody(outside,inside)) continue;
				it=columns_.insert(it,{wall,index,outside,inside});
				++it;
			}
		}
	};
	if (bayEdited) {
		constexpr auto bay=IsekaiCastleMap::kBreachBay;
		touch({true,bay.lower.x,bay.upper.x,bay.lower.z-1.55f,bay.upper.z+1.55f});
	}
	EnumerateWallSpans(map_,[&](Wall w){ ++wall; touch(w); });
}

bool Probe::Publish() {
	std::vector<Passage> next;
	for (std::size_t i=0;i<columns_.size();) {
		const auto& first=columns_[i];
		if (!first.open) { ++i; continue; }
		std::size_t last=i;
		while (last+1<columns_.size() && columns_[last+1].open &&
			columns_[last+1].wall==first.wall && columns_[last+1].index==columns_[last].index+1) ++last;
		// An odd number of tested centres guarantees a real centre line.
		// Keep the old id with its actual position on widening or splitting.
		const bool across=first.outside.x==first.inside.x;
		const auto along=[&](Point p){ return across ? p.x : p.z; };
		const auto cross=[&](Point p){ return across ? p.z : p.x; };
		const auto old=std::find_if(passages_.begin(),passages_.end(),[&](const Passage& p) {
			return cross(p.outside)==cross(first.outside) && cross(p.inside)==cross(first.inside) &&
				along(p.outside)>=along(first.outside) && along(p.outside)<=along(columns_[last].outside);
		});
		const auto half=(last-i)/2;
		std::size_t centre=i+half;
		if (old!=passages_.end() && centre<last-half && along(old->outside)>along(columns_[centre].outside)) ++centre;
		const auto& line=columns_[centre];
		// The first frame of a complete blockage revokes the public id.
		// If its anchor passes again before expiry, restore that identity.
		auto id=old==passages_.end() ? 0u : old->id;
		for (std::size_t c=i;c<=last;++c) {
			if (!id) id=columns_[c].anchor;
			columns_[c].anchor=0;
		}
		if (!id) id=nextId_++;
		columns_[centre].anchor=id;
		next.push_back({id,line.outside,line.inside,kRiftProbeDiameter+2.f*half*kRiftProbeSpacing});
		i=last+1;
	}
	const auto same=[](const Passage& a,const Passage& b) {
		return a.id==b.id && a.width==b.width && a.outside.x==b.outside.x && a.outside.z==b.outside.z &&
			a.inside.x==b.inside.x && a.inside.z==b.inside.z;
	};
	if (std::equal(next.begin(),next.end(),passages_.begin(),passages_.end(),same)) return false;
	passages_=std::move(next);
	return true;
}

bool Probe::Update(const EcsWorld& world,const PhysicsWorld& physics,Map map,std::uint64_t step,
	const std::vector<Fracture::Box>& changedLocal,bool bayEdited) {
	const bool known=IsekaiSiegeTestMaps::IsKnown(map);
	const auto epoch=world.GetWorldLifetimeEpoch();
	const bool reset=!known || world_!=&world || epoch!=epoch_ || map!=map_ || step<stats_.step;
	const bool revoked=reset && !passages_.empty();
	if (reset) {
		Reset();
		if (!known) return revoked;
		world_=&world;
		epoch_=epoch;
		map_=map;
	}
	const bool ready=step && physics.IsQueryAvailable();
	const bool lostBay=!bayEdited && !columns_.empty() && columns_.front().wall==editedBayWall;
	if (step==stats_.step && changedLocal.empty() && ready && !lostBay) return revoked;
	stats_={step};
	if (lostBay) columns_.erase(columns_.begin(),std::find_if(columns_.begin(),columns_.end(),
		[](const Column& c){ return c.wall!=editedBayWall; }));
	bool dirty=lostBay || !changedLocal.empty();
	if (!changedLocal.empty()) Invalidate(changedLocal,bayEdited);
	if (columns_.empty()) return (lostBay && Publish()) || revoked;
	if (!ready) {
		stats_.firstFailure="rift_no_native_step";
		stats_.pending=static_cast<unsigned>(columns_.size());
		for (auto& c:columns_) { c.open=false; c.due=0; c.retries=0; }
		const bool removed=!passages_.empty();
		passages_.clear();
		return removed || revoked;
	}
	// Short-lived obstructions are not proof of a permanent wall. Never
	// skip that owner: a retry repeats the complete native inspection.
	constexpr unsigned retrySteps[]={12,30,60,120,240,480,960};
	constexpr unsigned budget=16;
	unsigned reviews=0;
	const auto begin=reviewCursor_%columns_.size();
	for (std::size_t n=0;n<columns_.size() && stats_.tested<budget;++n) {
		const auto slot=(begin+n)%columns_.size();
		auto& c=columns_[slot];
		if (c.due>step || (c.open && reviews>=2)) continue;
		if (c.open) ++reviews;
		reviewCursor_=slot+1;
		const auto status=Inspect(physics,map,c.outside,c.inside,stats_);
		const bool clear=status==Result::Clear;
		dirty|=clear!=c.open;
		c.open=clear;
		if (clear) {
			c.due=step+18;
			c.retries=0;
		} else if (status==Result::Blocked && c.retries<std::size(retrySteps)) {
			c.due=step+retrySteps[c.retries++];
		} else {
			c.due=0;
			c.retries=1; // retired; distinct from untested columns waiting for budget
		}
	}
	columns_.erase(std::remove_if(columns_.begin(),columns_.end(),[](const Column& c) {
		return !c.due && c.retries>0 && !c.open;
	}),columns_.end());
	for (const auto& c:columns_) if (!c.open) ++stats_.pending;
	return (dirty && Publish()) || revoked;
}
} // namespace IsekaiCastleRift
