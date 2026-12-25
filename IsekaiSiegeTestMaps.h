#pragma once

#include "IsekaiCastleCamp.h"

#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleCourtStairGeometry.h"
#include "IsekaiCastleInterior.h"
#include "IsekaiSiegeCastleDetail.h"
#include "IsekaiSiegeTestMapId.h"
#include "IsekaiMistbankWard.h"
#include "IsekaiMistbankSouthFront.h"
#include "IsekaiMistbankRampartLayout.h"

#include <algorithm>
#include <string>
#include <string_view>

// Original game test layouts, metres, Y up. Both preserve the live 64 m
// assault frontage and place it in a larger, independently walkable map.
namespace IsekaiSiegeTestMaps {
using IsekaiCastleMap::Bounds;
using IsekaiCastleMap::Point;
using IsekaiCastleMap::MaterialWeights;
using IsekaiCastleMap::Smooth;
using IsekaiCastleMap::Blend;

struct Profile { const char* id; unsigned core, vista; float centerZ; };
inline constexpr Profile ProfileFor(Map map) {
	return map == Map::City ? Profile{"mistbank-city",385,513,144.f} :
		map == Map::Castle ? Profile{"highridge-castle",193,321,0.f} : Profile{"cloudbreak",129,257,0.f};
}
inline constexpr float HalfSpan(unsigned n) { return (n-1)*IsekaiCastleMap::kFieldSpacing*.5f; }
inline constexpr bool InPlayArea(Map map,float x,float z,float margin=0.f) {
	const auto p=ProfileFor(map);
	const auto r=HalfSpan(p.core)-margin;
	if (r<0.f) return false;
	return x>=-r && x<=r && z>=p.centerZ-r && z<=p.centerZ+r;
}

struct PlanPoint { float x,z; };
inline constexpr float Front=IsekaiCastleMap::kFrontZ;
// These are the actual curtain centerlines, not bounding boxes for the terrain.
// Each outline starts and ends at the joints to the existing gatehouse wing.
inline constexpr PlanPoint CastleWalls[] {
	{-32,Front},{-56,Front},{-56,55},{-43,55},{-43,73},{43,73},{43,62},{56,62},{56,Front},{32,Front}
};
inline constexpr PlanPoint CityWalls[] {
	{-32,Front},{-138,Front},{-138,19},{-182,19},{-182,237},{-159,237},{-159,310},
	{105,310},{105,302},{153,302},{153,263},{184,263},{184,30},{141,30},{141,Front},{32,Front}
};
inline constexpr float Abs(float v) { return v<0.f ? -v : v; }
template<std::size_t N>
constexpr float WallCircuit(const PlanPoint (&p)[N]) {
	float total=64.f;
	for (std::size_t i=1;i<N;++i) total+=Abs(p[i].x-p[i-1].x)+Abs(p[i].z-p[i-1].z);
	return total;
}
static_assert(WallCircuit(CityWalls)>1300.f && WallCircuit(CityWalls)<1500.f);

// The authored fortification and its collision proxies share this exact
// section recipe. The city still uses its own existing visual submission.
enum class MasonryKind { Wall, Deck, Coping, Footing, Drip, Merlon };
inline constexpr float kMerlonEndReserve=1.2f,kMerlonWidth=.72f,kMerlonPitch=3.6f;
inline constexpr float kWallWalkOuterSill=.56f,kStandardMerlonTop=1.12f;
inline constexpr float kFlankMerlonWidth=1.16f,kFlankMerlonTop=1.86f;
inline constexpr float kMerlonCopingLip=.045f,kMerlonCopingHeight=.11f;
inline constexpr bool HighridgeFlankCurtain(PlanPoint a,PlanPoint b,bool detail) {
	constexpr float axis=IsekaiSiegeCastleDetail::kStairDeckJoint+IsekaiSiegeCastleDetail::kDeckHalfWidth;
	return detail && a.x==b.x && a.z!=b.z && Abs(a.x)==axis;
}
inline constexpr float CurtainGapCenter(float start,unsigned gap) {
	return start+kMerlonEndReserve+static_cast<float>(gap)*kMerlonPitch+(kMerlonPitch+kMerlonWidth)*.5f;
}
constexpr Bounds CurtainCorner(PlanPoint p,bool deck) {
	constexpr float t=1.85f,y=IsekaiCastleMap::kWallWalkY;
	return {{p.x-t,deck ? y-.16f : -5.f,p.z-t},{p.x+t,deck ? y : y-.16f,p.z+t}};
}
// The guard on the outside of a turn wraps on the corner deck. The
// opposite guard joins where the two offset lines cross, not at the wall
// axes themselves (which would leave two wall-width fingers across the walk).
inline float InsideTurnRailTrim(PlanPoint a,PlanPoint b,PlanPoint end,bool outer,float thickness) {
	const auto same=[](PlanPoint p,PlanPoint q) { return p.x==q.x && p.z==q.z; };
	for (std::size_t i=1;i+1<std::size(CastleWalls);++i) {
		const auto p=CastleWalls[i-1],q=CastleWalls[i],r=CastleWalls[i+1];
		if (!same(end,q) || !(same(a,p) && same(b,q) || same(a,q) && same(b,r))) continue;
		const float turn=(q.x-p.x)*(r.z-q.z)-(q.z-p.z)*(r.x-q.x);
		if (!turn || outer==(turn<0)) return 0.f;
		// Horizontal leg covers the corner thickness; vertical leg butts in.
		return IsekaiSiegeCastleDetail::kDeckHalfWidth-(a.z==b.z ? thickness : 0.f);
	}
	return 0.f;
}
template<class Emit>
void ForEachCurtainPart(PlanPoint a,PlanPoint b,bool detail,Emit&& emit) {
	const bool across=a.z==b.z;
	const float start=across ? std::min(a.x,b.x) : std::min(a.z,b.z);
	const float end=across ? std::max(a.x,b.x) : std::max(a.z,b.z);
	const float axis=across ? a.z : a.x;
	const auto section=[&](float first,float last,float crossFrom,float crossTo,float bottom,float top) {
		return across ? Bounds{{first,bottom,axis+crossFrom},{last,top,axis+crossTo}} :
			Bounds{{axis+crossFrom,bottom,first},{axis+crossTo,top,last}};
	};
	constexpr float t=1.85f,y=IsekaiCastleMap::kWallWalkY;
	using Kind=MasonryKind;
	emit(".Stone",section(start,end,-t,t,-5.f,y-.16f),Kind::Wall,true);
	emit(".Walk",section(start,end,-t,t,y-.16f,y),Kind::Deck,true);
	const float side=(across ? a.x>b.x : a.z<b.z) ? -1.f : 1.f;
	const float edge=side*t;
	const float lo=std::min(edge,edge-side*.38f),hi=std::max(edge,edge-side*.38f);
	const bool aFirst=across ? a.x<b.x : a.z<b.z;
	const auto first=aFirst ? a : b, last=aFirst ? b : a;
	const float parapetFrom=start+(detail ? InsideTurnRailTrim(a,b,first,true,.38f) : 0.f);
	const float parapetTo=end-(detail ? InsideTurnRailTrim(a,b,last,true,.38f) : 0.f);
	emit(".Parapet",section(parapetFrom,parapetTo,lo,hi,y,y+kWallWalkOuterSill),Kind::Wall,true);
	const bool flank=HighridgeFlankCurtain(a,b,detail);
	const float extraHalfWidth=flank ? (kFlankMerlonWidth-kMerlonWidth)*.5f : 0.f;
	const float top=y+(flank ? kFlankMerlonTop : kStandardMerlonTop);
	for(float p=start+kMerlonEndReserve;p+kMerlonWidth<end-kMerlonEndReserve;p+=kMerlonPitch) {
		// Widen around the old centre: assigned archer stations, approach
		// lanes and the crenel centre stay where they were authored.
		const float from=p-extraHalfWidth,to=p+kMerlonWidth+extraHalfWidth;
		if (from<parapetFrom || to>parapetTo) continue;
		emit(".Merlon",section(from,to,lo,hi,y+kWallWalkOuterSill,top),Kind::Merlon,true);
		if (detail) emit(".Coping",section(from-kMerlonCopingLip,to+kMerlonCopingLip,lo-.07f,hi+.07f,
			top,flank ? top+kMerlonCopingHeight : y+1.23f),Kind::Coping,flank);
	}
	if (!detail) return;
	const auto outerLo=std::min(side*t,side*(t+.31f)),outerHi=std::max(side*t,side*(t+.31f));
	emit(".BasalCourse",section(start+.06f,end-.06f,outerLo,outerHi,-3.6f,3.22f),Kind::Footing,true);
	emit(".DripCourse",section(start+.09f,end-.09f,outerLo,outerHi,7.58f,7.76f),Kind::Drip,false);
	const auto lipEdge=-side*t;
	const auto lipLo=std::min(lipEdge,lipEdge+side*.25f), lipHi=std::max(lipEdge,lipEdge+side*.25f);
	const float guardFrom=start+InsideTurnRailTrim(a,b,first,false,.25f);
	const float guardTo=end-InsideTurnRailTrim(a,b,last,false,.25f);
	const auto guard=[&](float from,float to,const char* tag) {
		if (to-from>0.10f) emit(tag,section(from,to,lipLo,lipHi,y,y+.98f),Kind::Wall,true);
	};
	for (auto stair:IsekaiSiegeCastleDetail::kStairs) {
		if (across || axis!=stair.side*56.f || stair.z<=start || stair.z>=end) continue;
		guard(guardFrom,stair.z-IsekaiSiegeCastleDetail::kRailOpening,".InnerRailA");
		guard(stair.z+IsekaiSiegeCastleDetail::kRailOpening,guardTo,".InnerRailB");
		return;
	}
	guard(guardFrom,guardTo,".InnerRail");
}

struct Road { PlanPoint a,b; float width; };
inline constexpr float kHighridgeRearCrossStreetZ=IsekaiSiegeCastleDetail::RearService::kCrossStreetZ;
inline constexpr auto HighridgeRearServiceLinks=[] {
	using namespace IsekaiSiegeCastleDetail::RearService;
	return std::array{
		Road{{kLaneX,kCrossStreetZ},{kLaneX,kWestDoor.z},kWidth},
		Road{{kLaneX,kWestDoor.z},{kLaneX,kHallDoor.z},kWidth},
		Road{{kLaneX,kHallDoor.z},{kHallDoor.x,kHallDoor.z},kWidth},
		Road{{kLaneX,kWestDoor.z},{kWestDoor.x,kWestDoor.z},kWidth},
		Road{{kSouthDoor.x,kCrossStreetZ},{kSouthDoor.x,kSouthDoor.z},kWidth},
	};
}();
inline constexpr PlanPoint HighridgeStairRoadEnd(std::size_t lane) {
	const auto stair=IsekaiSiegeCastleDetail::kStairs[lane];
	return {IsekaiSiegeCastleDetail::StairFootX(stair),stair.z};
}
inline constexpr Road CastleRoads[] {
	{{9,21},{9,kHighridgeRearCrossStreetZ},4.8f},{{-30,kHighridgeRearCrossStreetZ},{37,kHighridgeRearCrossStreetZ},5.6f},
	{{2,kHighridgeRearCrossStreetZ},{2,58},4.2f},{{-30,kHighridgeRearCrossStreetZ},{-29,56},4.2f},
	{{-30,kHighridgeRearCrossStreetZ},HighridgeStairRoadEnd(0),3.7f},
	{{37,kHighridgeRearCrossStreetZ},HighridgeStairRoadEnd(1),3.7f},
	{{-41,15},{-41,21},3.8f},{{-35,33},{-31,33},3.7f},
	{{33,36},{37,36},3.7f},{{42,22},{42,30},3.8f},
	{{43,25},{51,25},3.7f},{{51,25},{51,44},3.7f},{{43,44},{51,44},3.7f},
	{{-20,62},{-8.5f,62.2f},3.65f}
};
// Authored over the existing courtyard floor. The west connection passes
// behind the inner treads and forks outside the barracks, not through it.
inline constexpr float kHighridgeCourtCrossZ=24.6f;
inline constexpr Road HighridgeWardLinks[] {
	{{IsekaiCastleMap::kGateX,6.2f},{3.f,13.f},4.1f},{{3.f,13.f},{9.f,21.f},4.1f},
	{{9.f,kHighridgeCourtCrossZ},{-20.5f,kHighridgeCourtCrossZ},3.4f},
	{{-20.5f,kHighridgeCourtCrossZ},{-31.2f,23.f},3.4f},
	{{-31.2f,23.f},{-36.5f,17.25f},3.4f},{{-36.5f,17.25f},{-41.f,17.25f},3.4f},
	{{-31.2f,23.f},{-31.f,33.f},3.4f},{{-31.f,33.f},{-30.f,47.f},3.4f},
	{{43.f,44.f},{40.1f,45.2f},3.7f},{{40.1f,45.2f},{40.1f,47.5f},3.7f}
};
inline constexpr auto kKeepServiceEntry=IsekaiCastleInterior::kHighridgeKeepNorthDoor;
inline constexpr Road HighridgeKeepLinks[] {
	{{kKeepServiceEntry.x,kKeepServiceEntry.z},{kKeepServiceEntry.x,39.2f},3.0f},
	{{kKeepServiceEntry.x,39.2f},{9.f,42.2f},3.2f},
};
inline constexpr auto kDutyApronEntry=IsekaiCastleInterior::kHighridgeDutySouthDoor;
inline constexpr Road HighridgeDutyLinks[] {
	{{IsekaiCastleMap::kBreachX,3.4f},{-19.8f,3.4f},2.8f},
	{{-19.8f,3.4f},{-19.8f,7.1f},2.8f},
	{{-19.8f,7.1f},{kDutyApronEntry.x,8.5f},2.8f},
	{{kDutyApronEntry.x,8.5f},{kDutyApronEntry.x,kDutyApronEntry.z},IsekaiCastleInterior::kHighridgeDutySouthWidth},
};
inline constexpr std::size_t kCitySpineSegments=3;
inline constexpr Road CityRoads[] {
	{{9,21},{9,106},8.0f},{{9,106},{21,106},8.0f},{{21,106},{21,288},8.0f},
	{{-164,72},{168,72},7.2f},{{-164,146},{168,146},6.4f},{{-159,216},{164,216},7.4f},
	{{-133,268},{137,268},6.2f},{{-104,63},{-104,284},5.8f},{{106,64},{106,287},6.0f},
	{{-47,79},{-47,283},4.4f},{{66,81},{66,282},4.4f}
};
// Door approaches stop at the real wall face; the floor proxy owns the
// remainder. The public spine is preserved, including the city wall joins.
inline constexpr Road MistbankWardLinks[] {
	{{9.f,54.5f},{-23.f,54.5f},3.4f},{{-23.f,54.5f},{-23.f,57.f},3.4f},{{-16.f,66.f},{-16.f,72.f},3.6f},
	{{21.f,106.f},{38.5f,106.f},4.0f},{{38.5f,106.f},{38.5f,123.f},4.0f},{{44.5f,135.f},{44.5f,146.f},3.8f},
	{{42.f,146.f},{42.f,158.f},3.8f},{{48.f,177.f},{48.f,180.5f},3.4f},{{48.f,180.5f},{66.f,180.5f},3.4f},
	{{-23.f,268.f},{-23.f,273.5f},4.0f},{{-15.f,286.5f},{-15.f,289.5f},3.6f},{{-15.f,289.5f},{21.f,289.5f},3.6f},
	{{21.f,288.f},{21.f,289.5f},4.0f},
	{{-124.5f,268.f},{-124.5f,274.f},4.6f},
	{{-122.f,292.f},{-122.f,296.f},3.8f},{{-122.f,296.f},{-104.f,296.f},3.8f},
	{{-104.f,284.f},{-104.f,296.f},4.5f},
	{{120.5f,268.f},{120.5f,275.f},3.8f},
	{{126.5f,291.f},{126.5f,295.f},3.4f},{{126.5f,295.f},{106.f,295.f},3.4f},
	{{106.f,287.f},{106.f,295.f},4.5f}
};
struct Parcel { const char* district; float left,right,front,back; unsigned count; };
// Each row starts behind the street frontage. Blocks and the large central
// openings are deliberate — no fill-randomly-until-it-looks-like-a-city pass.
inline constexpr Parcel CityParcels[] {
	{"south-west", -128,-44,29,50,6}, {"south-east",43,130,35,55,6},
	{"grain-south",-155,-114,84,105,3}, {"grain-north",-155,-114,119,135,3},
	{"craft-south",-94,-59,84,104,3}, {"craft-north",-94,-59,118,135,3},
	{"market-west",-36,-11,83,99,2}, {"market-west-end",-36,-12,119,135,2},
	{"dye-south",77,94,83,105,1}, {"dye-north",77,94,118,135,1},
	{"east-makers-south",117,165,83,105,4},{"east-makers-north",117,165,118,135,4},
	{"west-residential-a",-157,-116,158,176,3}, {"west-residential-b",-157,-116,186,204,3},
	{"west-inns-a",-93,-59,159,175,3}, {"west-inns-b",-93,-59,187,204,3},
	{"west-guild",-34,-10,157,180,2}, {"east-guild",33,56,183,203,2},
	{"east-residential-a",77,95,158,177,1}, {"east-residential-b",77,95,188,204,1},
	{"east-warehouses-a",117,165,157,176,3}, {"east-warehouses-b",117,162,187,204,3},
	{"garden-homes",-92,-58,229,249,3}, {"north-market-west",-36,2,231,253,3},
	{"north-market-east",32,55,231,253,2}, {"canal-stores",77,95,231,251,1},
	{"water-warehouses",118,158,229,249,3}, {"hall-close",-93,-54,280,295,3},
	{"north-terrace-west",33,61,281,298,2}, {"north-terrace-east",72,88,281,298,1}
};
struct HouseFootprint { float x,z,width,depth,eaves; unsigned variation; };
inline constexpr HouseFootprint ParcelHouse(const Parcel& parcel,unsigned band,unsigned i) {
	const float width=(parcel.right-parcel.left)/parcel.count;
	const unsigned variation=(band*13u+i*19u)%7u;
	const float setback=.35f*static_cast<float>(variation%3);
	return {parcel.left+width*(i+.5f),(parcel.front+parcel.back)*.5f+setback,
		width-2.75f,(parcel.back-parcel.front)-3.f-setback*2.f,4.5f+.58f*variation,variation};
}

inline float Height(Map map,float x,float z) {
	using namespace IsekaiCastleMap;
	// No change to any spawn, aim, ram or ladder sample. Keep the exact old
	// ridge through the gate ward, and soften the join to the wider landform.
	const float preserve=(1.f-Smooth(54.f,80.f,std::fabs(x)))*
		(1.f-Smooth(37.f,63.f,z))*Smooth(-105.f,-72.f,z);
	if (preserve==1.f) {
		const auto old=AuthoredHeight(x,z);
		if (map==Map::Castle) return IsekaiSiegeCastleDetail::SeatInteriorTerrain(old,x,z);
		return map==Map::City ? IsekaiMistbankSouthFront::SeatTerrain(old,x,z) : old;
	}
	const float farGround=kCourtY + .74f*std::sin(x*.031f+z*.012f)+
		.45f*std::sin(z*.039f-x*.014f);
	const float urban=map==Map::City ? 2.0f*Smooth(115.f,290.f,z) : .40f*Smooth(52.f,79.f,z);
	const float distance=std::max(std::fabs(x),std::fabs(z-ProfileFor(map).centerZ));
	const float horizon=8.f*Smooth(HalfSpan(ProfileFor(map).core)-5.f,
		HalfSpan(ProfileFor(map).vista)-17.f,distance);
	const float height=Blend(farGround+urban+horizon,AuthoredHeight(x,z),preserve);
	if (map==Map::Castle) return IsekaiSiegeCastleDetail::SeatInteriorTerrain(height,x,z);
	return map==Map::City ? IsekaiMistbankWard::SeatTerrain(IsekaiMistbankRampart::SeatAccess(
		IsekaiMistbankSouthFront::SeatTerrain(height,x,z),x,z),x,z) : height;
}
// Visual continuation only. All rendered combat vertices and their nearest
// two neighbour samples use the signed ground; the physics core never calls this.
inline constexpr float kHighridgeVistaBlendStart=HalfSpan(ProfileFor(Map::Castle).core)+2.f*IsekaiCastleMap::kFieldSpacing;
inline float VistaHeight(Map map,float x,float z) {
	const float core=Height(map,x,z);
	const float extent=std::max(Abs(x),Abs(z));
	if (map!=Map::Castle || extent<=kHighridgeVistaBlendStart) return core;
	// The two long shoulders curve in opposite directions. Their saddles and
	// the shorter end hills overlap instead of using a square terrain lip.
	const auto hill=[](float meters,float crestRadius,float footRadius) {
		return 1.f-Smooth(crestRadius,footRadius,Abs(meters));
	};
	const float west=hill(x+145.f-7.f*std::sin(z*.019f),4.f,35.f)*
		hill(z+8.f,111.f,218.f)*(24.f+4.5f*std::cos(z*.037f+.4f));
	const float east=hill(x-147.f-8.f*std::sin(z*.021f+.63f),3.5f,34.f)*
		hill(z-12.f,102.f,218.f)*(25.5f+4.5f*std::sin(z*.030f+.88f));
	const float north=hill(z-146.f-7.f*std::sin(x*.018f-.5f),3.8f,32.f)*
		hill(x-17.f,104.f,215.f)*(23.5f+5.f*std::cos(x*.037f+.48f));
	const float south=hill(z+147.f-7.f*std::sin(x*.020f),3.0f,33.f)*
		hill(x+13.f,95.f,217.f)*(19.5f+4.6f*std::sin(x*.032f-.55f));
	const float highest=std::max(std::max(east,west),std::max(north,south));
	// Smooth confluences, with a restrained contribution from neighbouring
	// hill spurs. Sum is never more than 14% taller than the main shoulder.
	const float skirt=highest+.046f*(east+west+north+south-highest);
	const float base=3.75f+1.5f*std::sin(x*.026f+z*.029f)+1.15f*std::cos(z*.043f-x*.026f);
	return Blend(core,base+skirt,Smooth(kHighridgeVistaBlendStart,145.f,extent));
}
template<class Sample>
inline float InterpolateTerrainTriangle(float x,float z,Sample sample) {
	using namespace IsekaiCastleMap;
	const auto x0=std::floor(x/kFieldSpacing)*kFieldSpacing;
	const auto z0=std::floor(z/kFieldSpacing)*kFieldSpacing;
	const auto u=(x-x0)/kFieldSpacing,v=(z-z0)/kFieldSpacing;
	const auto h00=sample(x0,z0),h11=sample(x0+kFieldSpacing,z0+kFieldSpacing);
	if (u>=v) {
		const auto h10=sample(x0+kFieldSpacing,z0);
		return h00+(h10-h00)*u+(h11-h10)*v;
	}
	const auto h01=sample(x0,z0+kFieldSpacing);
	return h00+(h11-h01)*u+(h01-h00)*v;
}
inline float TriangleHeight(Map map,float x,float z) {
	return InterpolateTerrainTriangle(x,z,[map](float u,float v){return Height(map,u,v);});
}
inline float RoadWeight(Road road,float x,float z) {
	const float dx=road.b.x-road.a.x,dz=road.b.z-road.a.z;
	const float f=std::clamp(((x-road.a.x)*dx+(z-road.a.z)*dz)/(dx*dx+dz*dz),0.f,1.f);
	const float ox=x-(road.a.x+dx*f),oz=z-(road.a.z+dz*f);
	return 1.f-Smooth(road.width*.5f-.7f,road.width*.5f+.5f,std::sqrt(ox*ox+oz*oz));
}
inline MaterialWeights Weights(Map map,float x,float z) {
	const auto source=IsekaiCastleMap::SurfaceWeights(x,z);
	const float keep=(1.f-Smooth(35.f,58.f,std::fabs(x)))*(1.f-Smooth(31.f,53.f,z))*
		Smooth(-90.f,-65.f,z);
	float setts=0.f;
	if (map==Map::City) {
		for (const auto& road:CityRoads) setts=std::max(setts,RoadWeight(road,x,z));
		for (const auto& road:MistbankWardLinks) setts=std::max(setts,RoadWeight(road,x,z));
		for (const auto& stair:IsekaiMistbankRampart::kAccess) {
			constexpr float junction=IsekaiMistbankRampart::kStairFootZ+3.7f;
			setts=std::max({setts,RoadWeight({{stair.stairX,IsekaiMistbankRampart::kStairFootZ},
				{stair.stairX,junction},3.1f},x,z),RoadWeight({{stair.stairX,junction},{9.f,junction},3.3f},x,z)});
		}
		setts=std::max(setts,(1.f-Smooth(15.f,26.f,Abs(x-23.f)))*(1.f-Smooth(9.f,16.f,Abs(z-110.f))));
		constexpr Road gateBeds[]={
			{{IsekaiCastleMap::kRamLaneX,-38.f},{IsekaiCastleMap::kGateX,-5.f},6.2f},
			{{IsekaiCastleMap::kGateX,-5.f},{IsekaiCastleMap::kGateX,6.f},5.1f},
			{{IsekaiCastleMap::kGateX,6.f},{9.f,21.f},6.6f}
		};
		float roadStone=0.f;
		for (const auto& leg:gateBeds) roadStone=std::max(roadStone,RoadWeight(leg,x,z));
		const float walk=std::max(IsekaiMistbankSouthFront::FootWalk(x,z),IsekaiMistbankSouthFront::CrossingRamp(x,z));
		const float cut=IsekaiMistbankSouthFront::DitchCut(x,z);
		const float roadWear=std::max(.89f*roadStone,.61f*walk);
		const auto existing=MaterialWeights{Blend(1.f-setts,source.grass,keep),source.compactedTrack*keep,
			source.exposedStone*keep,Blend(setts,source.courtSetts,keep)};
		const float rubble=.46f*cut*(1.f-roadWear);
		const auto dry=[&](float v,float gravel) {return Blend(v,gravel,rubble);};
		return {Blend(dry(existing.grass,0.f),.02f,roadWear),
			Blend(dry(existing.compactedTrack,.21f),.23f,roadWear),
			Blend(dry(existing.exposedStone,.79f),.10f,roadWear),
			Blend(dry(existing.courtSetts,0.f),.65f,roadWear)};
	} else for (const auto& road:CastleRoads) setts=std::max(setts,RoadWeight(road,x,z));
	if (map==Map::Castle) {
		for (const auto& road:HighridgeWardLinks) setts=std::max(setts,RoadWeight(road,x,z));
		for (const auto& road:HighridgeRearServiceLinks) setts=std::max(setts,RoadWeight(road,x,z));
		// Carry the real north service opening to the existing paved court.
		// This is material continuity on the original terrain, not a platform.
		constexpr auto service=IsekaiCastleInterior::kHighridgeStoreNorthDoor;
		constexpr float courtLink=IsekaiCastleMap::kCourtStairFront+
			IsekaiCastleMap::kCourtStairSteps*IsekaiCastleMap::kCourtStairTread+2.10f;
		constexpr Road storeLink[]{
			{{service.x,service.z},{service.x,17.2f},IsekaiCastleInterior::kHighridgeStoreNorthWidth},
			{{service.x,17.2f},{21.f,courtLink},3.0f},
			{{21.f,courtLink},{9.f,courtLink},3.0f}};
		float storeStones=0.f;
		for (const auto& link:storeLink) storeStones=std::max(storeStones,RoadWeight(link,x,z));
		setts=std::max(setts,storeStones*Smooth(service.z-.42f,service.z+.28f,z));
		float keepStones=0.f;
		for (const auto& link:HighridgeKeepLinks) keepStones=std::max(keepStones,RoadWeight(link,x,z));
		setts=std::max(setts,keepStones*Smooth(kKeepServiceEntry.z-.42f,kKeepServiceEntry.z+.28f,z));
		float dutyStones=0.f;
		for (const auto& link:HighridgeDutyLinks) dutyStones=std::max(dutyStones,RoadWeight(link,x,z));
		setts=std::max(setts,dutyStones*(1.f-Smooth(kDutyApronEntry.z-.14f,kDutyApronEntry.z+.53f,z)));
		// Worn setts under the visible gate throat, widening only in the
		// yard. Extra paint never becomes another floor or collision owner.
		const float gateStone=IsekaiCastleMap::Smooth(-15.f,-5.f,z)*(1.f-IsekaiCastleMap::Smooth(6.f,16.f,z))*
			(1.f-IsekaiCastleMap::Smooth(2.20f,4.40f,Abs(x-IsekaiCastleMap::kGateX)));
		setts=std::max(setts,.84f*gateStone);
		const float exposedWallToe=(1.f-Smooth(2.5f,7.2f,Abs(Abs(x)-56.f)))*
			Smooth(0.f,8.f,z)*(1.f-Smooth(50.f,59.f,z));
		const float wear=std::min(.68f,std::max(setts,.55f*exposedWallToe));
		const float mix=keep*(1.f-wear);
		const float gravel=.55f*exposedWallToe*(1.f-setts);
		float camp=0.f;
		for (const auto& leg:IsekaiCastleMap::kHighridgeCampWalks)
			camp=std::max(camp,RoadWeight({{leg.from.x,leg.from.z},{leg.to.x,leg.to.z},leg.width},x,z));
		const float campWear=.78f*camp;
		return {Blend(1.f-setts-gravel,source.grass,mix)*(1.f-campWear),Blend(source.compactedTrack*mix,1.f,campWear),
			Blend(gravel,source.exposedStone,mix)*(1.f-campWear),Blend(setts,source.courtSetts,mix)*(1.f-campWear)};
	}
	return {Blend(1.f-setts,source.grass,keep),source.compactedTrack*keep,source.exposedStone*keep,
		Blend(setts,source.courtSetts,keep)};
}
inline MaterialWeights VistaWeights(Map map,float x,float z) {
	const auto core=Weights(map,x,z);
	const float extent=std::max(Abs(x),Abs(z));
	if (map!=Map::Castle || extent<=kHighridgeVistaBlendStart) return core;
	const float rim=Smooth(kHighridgeVistaBlendStart,133.f,extent);
	const float grade=std::hypot(VistaHeight(map,x+1.f,z)-VistaHeight(map,x-1.f,z),
		VistaHeight(map,x,z+1.f)-VistaHeight(map,x,z-1.f))*.5f;
	const float patches=Smooth(-.3f,.8f,std::sin(x*.052f+z*.019f)+std::cos(z*.060f-x*.024f)*.65f);
	const float stone=Smooth(.23f,.85f,grade)*(.22f+.24f*patches);
	const float duff=.36f*patches*(1.f-stone);
	return {Blend(core.grass,1.f-duff-stone,rim),Blend(core.compactedTrack,duff,rim),
		Blend(core.exposedStone,stone,rim),core.courtSetts*(1.f-rim)};
}
}
