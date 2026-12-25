#include "../../IsekaiHighridgePerimeter.h"
#include "../../IsekaiHighridgeWallJoints.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace IsekaiCastleMap;
using namespace IsekaiSiegeTestMaps;

static unsigned checks=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { std::fprintf(stderr,"Bastion route line %d: %s\n",__LINE__,#expr); std::exit(1); } } while (false)

// Keep the fixed straight-axis fixtures from folding the already-guarded
// division in GatePathHits (MSVC /WX C4723 on compile-time deltas).
__declspec(noinline) static bool FixtureHits(Point a,Point b,Bounds solid) {
	return GatePathHits(a,b,solid,kPerimeterRouteFootprint);
}

int main() {
	// Reconstruct actual collider footprints independently of WalkAround.
	std::vector<Bounds> decks,walls;
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,[&](const char*,Bounds b,MasonryKind kind,bool solid) {
			if (kind==MasonryKind::Deck) decks.push_back(b);
			if (solid && b.upper.y>kWallWalkY &&
				b.lower.y<kWallWalkY+IsekaiWorldUnits::GameplayHumanoidHeightMeters) walls.push_back(b);
		});
		if (i+1<std::size(CastleWalls)) {
			decks.push_back(CurtainCorner(CastleWalls[i],true));
			walls.push_back(IsekaiHighridgeBastion::At(i).body);
			for (const auto b:IsekaiHighridgeWallJoints::At(i).guards) walls.push_back(b);
		}
	}
	const auto clear=[&](Point a,Point b) {
		return std::none_of(walls.begin(),walls.end(),[&](Bounds solid) {
			return FixtureHits(a,b,solid);
		});
	};
	const auto supported=[&](Point a,Point b) {
		constexpr float pad=kPerimeterRouteFootprint;
		const auto steps=static_cast<unsigned>(std::ceil(std::hypot(b.x-a.x,b.z-a.z)/.05f))+1;
		for (unsigned i=0;i<=steps;++i) {
			const auto t=static_cast<float>(i)/static_cast<float>(steps);
			const float x=Blend(a.x,b.x,t),z=Blend(a.z,b.z,t);
			for (float dx:{-pad,0.f,pad}) for (float dz:{-pad,0.f,pad})
				if (std::none_of(decks.begin(),decks.end(),[&](Bounds d) { return InPerimeterStrip({x+dx,kWallWalkY,z+dz},d); }))
					return false;
		}
		return true;
	};
	const auto fromXZ=[](float x,float z) { return Point{x,kWallWalkY,z}; };
	const auto coincide=[](Point a,Point b) { return a.x==b.x && a.z==b.z; };
	const auto north=fromXZ(43.855f,71.290f);
	const auto aroundStop=IsekaiLocalStationArrival::StopMeters(IsekaiLocalStationArrival::Mode::Standard);
	for (const auto low:{fromXZ(43.285f,69.865f),fromXZ(43.570f,69.865f),
		fromXZ(43.570f,70.150f),fromXZ(43.570f,70.435f)}) {
		CHECK(supported(low,north) && clear(low,low) && clear(north,north));
		CHECK(!clear(low,north) && !clear(north,low)); // previous Next published this blocked diagonal
		for (const bool breached:{false,true}) for (const bool northward:{false,true}) for (const bool stopShort:{false,true}) {
			const auto& route=IsekaiHighridgePerimeter::For(breached);
			auto feet=northward ? low : north;
			const auto goal=northward ? north : low;
			CHECK(!route.DirectContact(feet,goal));
			unsigned detourLegs=0;
			for (;detourLegs<4 && !coincide(feet,goal);++detourLegs) {
				const auto next=route.Next(feet,goal);
				CHECK(next && clear(feet,*next) && supported(feet,*next));
				const float length=std::hypot(next->x-feet.x,next->z-feet.z);
				CHECK(length>aroundStop || coincide(*next,goal));
				if (stopShort && !coincide(*next,goal)) {
					const float portion=1.f-(aroundStop-.002f)/length;
					feet=fromXZ(Blend(feet.x,next->x,portion),Blend(feet.z,next->z,portion));
				} else feet=*next;
			}
			CHECK(detourLegs>=2 && coincide(feet,goal));
		}
	}
	for (const bool breached:{false,true}) {
		const auto& route=IsekaiHighridgePerimeter::For(breached);
		const auto center=fromXZ(43.f,68.f),nextOnCenter=fromXZ(43.f,71.4f);
		CHECK(route.DirectContact(center,nextOnCenter));
		const auto next=route.Next(center,nextOnCenter);
		CHECK(next && coincide(*next,nextOnCenter));
		const auto inner=fromXZ(44.f,70.50f);
		CHECK(route.Locate(inner) && !clear(inner,inner) && !route.Next(center,inner));
	}
	std::printf("Highridge bastion route: %u static clearance and handoff checks.\n",checks);
}
