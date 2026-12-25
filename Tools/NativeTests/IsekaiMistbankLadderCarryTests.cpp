#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiMistbankLadderCarry.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace IsekaiCastleMap;
using IsekaiSiegeTestMaps::Map;
namespace Carry=IsekaiMistbankLadderCarry;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"Mistbank ladder carry line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); } } while(false)
bool Overlap(Bounds a,Bounds b) {
	return a.lower.x<b.upper.x && b.lower.x<a.upper.x && a.lower.y<b.upper.y && b.lower.y<a.upper.y &&
		a.lower.z<b.upper.z && b.lower.z<a.upper.z;
}
std::uint64_t FirstSolid(const GameplayTestLevelDesc& city,const WorkTrackPose& a,const WorkTrackPose& b) {
	const auto aBox=Carry::Hull(a),bBox=Carry::Hull(b);
	const Bounds swept{{aBox.lower.x,(std::min)(aBox.lower.y,bBox.lower.y),(std::min)(aBox.lower.z,bBox.lower.z)},
		{aBox.upper.x,(std::max)(aBox.upper.y,bBox.upper.y),(std::max)(aBox.upper.z,bBox.upper.z)}};
	for (std::size_t i=0;i<city.primitives.size();++i) {
		const auto& p=city.primitives[i];
		const Point at{p.position.x-kWorldOriginX,p.position.y,p.position.z-kWorldOriginZ};
		const Point half{p.scale.x*.5f,p.scale.y*.5f,p.scale.z*.5f};
		const Bounds box{{at.x-half.x,at.y-half.y,at.z-half.z},{at.x+half.x,at.y+half.y,at.z+half.z}};
		if (Overlap(swept,box)) {
			std::fprintf(stderr,"Authored overlap at %.2f: %s\n",b.feet.z,p.name.c_str());
			return i+1;
		}
	}
	return 0;
}
}

int main() {
	const auto city=Geometry::Describe(Map::City);
	const auto valid=[](const WorkTrackPose& pose) {
		for (const auto& site:WorkTrackGroundSites(pose.feet,kLadderTrack)) {
			CHECK(InField(site.x,site.z));
			CHECK(std::fabs(SampleTerrainTriangle(site.x,site.z)-
				IsekaiSiegeTestMaps::TriangleHeight(Map::City,site.x,site.z))<.0001f);
		}
		return true;
	};
	for (std::size_t lane=0;lane<kClimbingRoutes.size();++lane) {
		const auto clear=Carry::Inspect(lane,valid,[&](const auto& a,const auto& b) {return FirstSolid(city,a,b);});
		const auto foot=kClimbingRoutes[lane].foot;
		CHECK(clear.state==Carry::State::Ready && clear.supported>2 && clear.firstZ==foot.z);
		const auto badFloor=Carry::Inspect(lane,[](const auto& p) {return p.feet.z<-32.f;},
			[](const auto&,const auto&){return 0u;});
		CHECK(badFloor.state==Carry::State::Blocked && badFloor.fault==RamRouteFault::Ground &&
			badFloor.firstZ>=-32.f && !badFloor.owner);
		const auto badWall=Carry::Inspect(lane,[](const auto&){return true;},[](const auto&,const auto& p) {
			return p.feet.z>=-40.f ? 42u : 0u;
		});
		CHECK(badWall.state==Carry::State::Blocked && badWall.fault==RamRouteFault::Solid && badWall.owner==42u);
		const auto camp=Carry::CarryPose(lane,kLadderStagingZ);
		CHECK(camp && !Carry::NextCarryPose(1-lane,camp->feet,.1f) && !Carry::NextCarryPose(lane,camp->feet,0.f));
		auto at=camp->feet;
		unsigned steps=0;
		while (const auto next=Carry::NextCarryPose(lane,at,.1f)) {
			CHECK(next->feet.x==at.x && next->feet.z>at.z && next->feet.z<=foot.z && ++steps<500u);
			at=next->feet;
		}
		CHECK(at.z==foot.z);
	}
	CHECK(!Carry::CarryPose(2,-32.f));
	std::printf("Mistbank ladder carry: %u descriptor and route-rule checks passed (no simulation)\n",checks);
}
