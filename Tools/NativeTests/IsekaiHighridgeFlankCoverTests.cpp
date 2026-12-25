#include "../../IsekaiSiegeTestMaps.h"

#include <cmath>
#include <iostream>
#include <string_view>
#include <vector>

using namespace IsekaiSiegeTestMaps;
namespace {
constexpr float walk=IsekaiCastleMap::kWallWalkY;
constexpr float pin=IsekaiCastleMap::kPlayerMeters;
constexpr float shoulder=pin*.90f;
bool Near(float a,float b) { return std::fabs(a-b)<.0002f; }
int checks=0,failures=0;
void Check(bool pass,std::string_view label) {
	++checks;
	if (!pass) { ++failures; std::cerr<<label<<'\n'; }
}
struct Part { std::string_view name; Bounds box; MasonryKind kind; bool solid; };
std::vector<Part> Section(PlanPoint a,PlanPoint b,bool detail) {
	std::vector<Part> parts;
	ForEachCurtainPart(a,b,detail,[&](const char* name,Bounds box,MasonryKind kind,bool solid) {
		parts.push_back({name,box,kind,solid});
	});
	return parts;
}
bool HitsOuterWall(const std::vector<Part>& parts,float midX,float z,float y) {
	// Cross just the outer edge, not the inner guard. Test the runtime
	// solid boxes from the recipe, not the outer bounds of the render mesh.
	const float endX=midX+(midX<0.f ? -3.f : 3.f);
	return std::any_of(parts.begin(),parts.end(),[&](const Part& p) {
		const auto& b=p.box;
		return p.solid && b.lower.x<=std::max(midX,endX) && b.upper.x>=std::min(midX,endX) &&
			z>b.lower.z && z<b.upper.z && y>b.lower.y && y<b.upper.y;
	});
}
void Flank(unsigned wallIndex,int side) {
	const auto a=CastleWalls[wallIndex-1],b=CastleWalls[wallIndex];
	Check(HighridgeFlankCurtain(a,b,true),"only authored Highridge long flank uses standing cover");
	Check(!HighridgeFlankCurtain(a,b,false),"no carryover to generic wall recipes");
	const auto current=Section(a,b,true);
	const auto legacy=Section(a,b,false);
	std::vector<Bounds> merlons;
	unsigned coping=0, stairs=0;
	for (const auto& p:current) {
		const auto& box=p.box;
		if (p.kind==MasonryKind::Merlon) {
			merlons.push_back(box);
			Check(p.solid && Near(box.lower.y-walk,.56f) && Near(box.upper.y-walk,1.86f),"new stone top and original sill");
			Check(Near(box.upper.x-box.lower.x,.38f) && Near(box.upper.z-box.lower.z,1.16f),"metric merlon thickness and width");
			const float centerZ=(box.lower.z+box.upper.z)*.5f;
			Check(HitsOuterWall(current,a.x,centerZ,walk+shoulder),"standing shoulder meets solid stone");
			Check(!HitsOuterWall(legacy,a.x,centerZ,walk+shoulder),"old 1.12m merlon did not cover standing shoulder");
		}
		if (p.kind==MasonryKind::Coping) {
			++coping;
			Check(p.solid && Near(box.upper.y-walk,1.97f),"visible stone cap participates in collision");
		}
		if (p.name.substr(0,10)==".InnerRail") {
			++stairs;
			const float innerFace=side<0 ? box.lower.x : box.upper.x;
			const float outerFace=a.x+side*(IsekaiSiegeCastleDetail::kDeckHalfWidth-.38f);
			Check(Near(std::fabs(outerFace-innerFace),3.07f),"clear deck width on both sides");
			for (auto stair:IsekaiSiegeCastleDetail::kStairs) {
				if (stair.side!=side) continue;
				Check(p.name==".InnerRailA" ? Near(box.upper.z,stair.z-1.68f) :
					Near(box.lower.z,stair.z+1.68f),"inner stair mouth stays 3.36m wide");
			}
		}
	}
	Check(merlons.size()>11 && coping==merlons.size() && stairs==2,"both flank guards, stair mouth and merlon caps emitted");
	const float z0=std::min(a.z,b.z);
	// Existing watch-post gaps; keep their authored center and width.
	for (unsigned gap : {5u,side<0 ? 10u : 11u}) {
		const float z=CurtainGapCenter(z0,gap);
		Check(!HitsOuterWall(current,a.x,z,walk+shoulder),"original firing anchor remains open");
		Check(HitsOuterWall(current,a.x,z,walk+.35f),"sill still blocks low trajectory at firing anchor");
		const auto left=std::find_if(merlons.rbegin(),merlons.rend(),[&](const Bounds& v){ return v.upper.z<z; });
		const auto right=std::find_if(merlons.begin(),merlons.end(),[&](const Bounds& v){ return v.lower.z>z; });
		const bool bracket=left!=merlons.rend() && right!=merlons.end();
		Check(bracket && Near(right->lower.z-left->upper.z,2.44f) &&
			Near((right->lower.z+left->upper.z)*.5f,z),"symmetric true opening at the authored station");
	}
}
template<std::size_t N>
void Legacy(const PlanPoint (&points)[N],bool detail) {
	for (std::size_t i=1;i<N;++i) {
		if (HighridgeFlankCurtain(points[i-1],points[i],detail)) continue;
		for (const auto& p:Section(points[i-1],points[i],detail)) {
			if (p.kind==MasonryKind::Merlon) Check(Near(p.box.upper.y-walk,1.12f),"other curtains retain their original merlon height");
			if (p.kind==MasonryKind::Coping) Check(!p.solid,"other curtains retain decorative caps");
		}
	}
}
}
int main() {
	static_assert(pin==1.80f);
	Flank(2,-1);
	Flank(8,1);
	Legacy(CastleWalls,true);
	Legacy(CityWalls,false);
	std::cout<<"Highridge flank cover: "<<checks-failures<<'/'<<checks<<" deterministic source checks\n";
	return failures ? 1 : 0;
}
