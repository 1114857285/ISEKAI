#pragma once

#include "IsekaiCastleMapLayout.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace IsekaiSiegeCastleDetail {
using IsekaiCastleMap::Bounds;
using IsekaiCastleMap::Point;

// Authoring, renderer, collision and route checks all use these same metres.
// South is the approach, +Z is into the ward.
enum class Edge { South, North, West, East };
enum class Layout { Barracks, Forge, Kitchen, GreatHall, Armoury };
struct Opening { Edge edge; float axis,width; };
struct Site {
	const char* name; Layout layout;
	float left,right,south,north,floor,eaves;
	std::array<Opening,3> doors;
	std::size_t doorCount;
};
inline constexpr float kMasonry=.47f,kClearDoorHeight=2.68f,kFloorCap=.065f,kFloorInset=.11f;
inline constexpr char kWardShellAsset[]="Res/IsekaiSandbox/AssetCandidates/HighridgeWard20261127Flank/highridge-ward-shells.glb";
inline constexpr auto kSites=std::array<Site,5>{{
	{"WestBarracks",Layout::Barracks,-47.f,-35.f,21.f,37.f,2.75f,4.45f,
		{{{Edge::South,-41.f,2.60f},{Edge::East,33.f,2.40f},{}}},2},
	{"EastForge",Layout::Forge,37.f,48.f,30.f,42.f,2.32f,4.20f,
		{{{Edge::South,42.f,2.70f},{Edge::West,36.f,2.40f},{}}},2},
	{"KitchenAndLarder",Layout::Kitchen,-34.f,-20.f,56.f,67.f,3.20f,4.25f,
		{{{Edge::South,-29.f,2.50f},{Edge::East,62.f,2.35f},{}}},2},
	{"GreatHall",Layout::GreatHall,-8.5f,12.5f,58.f,70.f,3.15f,6.20f,
		{{{Edge::South,2.f,2.90f},{Edge::West,62.2f,2.40f},{Edge::East,65.f,2.45f}}},3},
	{"EastArmoury",Layout::Armoury,19.5f,31.5f,53.f,64.f,3.12f,4.60f,
		{{{Edge::South,26.f,2.55f},{Edge::West,58.f,2.35f},{}}},2},
}};
constexpr bool AlongX(Edge edge) { return edge==Edge::South || edge==Edge::North; }
constexpr float DoorBoundary(const Site& site,Edge edge) {
	return edge==Edge::South ? site.south : edge==Edge::North ? site.north :
		edge==Edge::West ? site.left : site.right;
}
constexpr float Inward(Edge edge) { return edge==Edge::South || edge==Edge::West ? 1.f : -1.f; }
constexpr Point DoorPoint(const Site& site,const Opening& door,float inward) {
	const float v=DoorBoundary(site,door.edge)+inward*Inward(door.edge);
	return AlongX(door.edge) ? Point{door.axis,site.floor+kFloorCap,v} : Point{v,site.floor+kFloorCap,door.axis};
}

namespace RearService {
inline constexpr auto& kHall=kSites[3];
inline constexpr auto& kArmoury=kSites[4];
inline constexpr auto kHallDoor=DoorPoint(kHall,kHall.doors[2],0.f);
inline constexpr auto kWestDoor=DoorPoint(kArmoury,kArmoury.doors[1],0.f);
inline constexpr auto kSouthDoor=DoorPoint(kArmoury,kArmoury.doors[0],0.f);
static_assert(kHall.layout==Layout::GreatHall && kHall.doors[2].edge==Edge::East);
static_assert(kArmoury.layout==Layout::Armoury && kArmoury.doors[1].edge==Edge::West &&
	kArmoury.doors[0].edge==Edge::South);
inline constexpr float kCrossStreetZ=47.f,kWidth=3.6f;
inline constexpr float kLaneX=(kHallDoor.x+kWestDoor.x)*.5f;

inline float Seat(float base,float x,float z) {
	using namespace IsekaiCastleMap;
	// Regrade the yard only, before the existing building apron seats.
	// Hold both door thresholds and the lower cross street at their own levels.
	const auto ramp=[&](float ground,float laneX,float top,float riseFrom,float riseTo,float end) {
		const float grade=Blend(kCourtY,top,Smooth(riseFrom,riseTo,z));
		const float blend=(1.f-Smooth(kWidth*.5f,kWidth*.5f+1.65f,std::fabs(x-laneX)))*
			Smooth(kCrossStreetZ-3.25f,kCrossStreetZ,z)*
			(1.f-Smooth(end+.55f,end+3.45f,z));
		return Blend(ground,grade,blend);
	};
	const auto lane=ramp(base,kLaneX,(kHall.floor+kArmoury.floor)*.5f,
		kCrossStreetZ+1.5f,kWestDoor.z-1.f,kHallDoor.z);
	// The second exit must meet the same street, not end at the steep front apron.
	return ramp(lane,kSouthDoor.x,kArmoury.floor,kCrossStreetZ-.55f,kSouthDoor.z-2.15f,kSouthDoor.z);
}
}

inline float SiteWeight(const Site& site,float x,float z) {
	const float edge=std::max(std::max(site.left-x,x-site.right),std::max(site.south-z,z-site.north));
	float level=1.f-IsekaiCastleMap::Smooth(1.12f,4.1f,edge);
	for (std::size_t i=0;i<site.doorCount;++i) {
		const auto door=site.doors[i];
		const auto signedIn=((AlongX(door.edge) ? z : x)-DoorBoundary(site,door.edge))*Inward(door.edge);
		if (signedIn>=0.f) continue;
		const float lateral=std::fabs((AlongX(door.edge) ? x : z)-door.axis);
		const float apron=(1.f-IsekaiCastleMap::Smooth(2.18f,4.1f,-signedIn))*
			(1.f-IsekaiCastleMap::Smooth(door.width*.5f+.7f,door.width*.5f+1.5f,lateral));
		level=std::max(level,apron);
	}
	return level;
}
inline float SeatInteriorTerrain(float height,float x,float z) {
	// East service walk runs between forge masonry and the inner curtain.
	// Seat the whole walking strip, not just the point at the test actor.
	// The ends taper out into the existing forecourt and side-stair yard.
	const auto yard=IsekaiCastleMap::Smooth(46.5f,48.25f,x)*
		(1.f-IsekaiCastleMap::Smooth(54.25f,59.f,x))*
		IsekaiCastleMap::Smooth(19.f,28.f,z)*(1.f-IsekaiCastleMap::Smooth(43.75f,51.f,z));
	height=IsekaiCastleMap::Blend(height,kSites[1].floor,yard);
	height=RearService::Seat(height,x,z);
	for (const auto& site:kSites) {
		const float weight=SiteWeight(site,x,z);
		if (weight==1.f) return site.floor;
		height=IsekaiCastleMap::Blend(height,site.floor,weight);
	}
	return height;
}

// Every emitted section is simultaneously an exterior, a collider and an
// interior face. Door openings are omitted geometry, not decorative textures.
template<class Add>
void ForEachWall(const Site& site,Add&& add) {
	for (auto edge:{Edge::South,Edge::North,Edge::West,Edge::East}) {
		const float face=DoorBoundary(site,edge), inner=face+kMasonry*Inward(edge);
		const float first=AlongX(edge) ? site.left : site.south+kMasonry;
		const float last=AlongX(edge) ? site.right : site.north-kMasonry;
		const auto shape=[&](float a,float b,float y0,float y1) {
			const auto v0=std::min(face,inner),v1=std::max(face,inner);
			return AlongX(edge) ? Bounds{{a,y0,v0},{b,y1,v1}} : Bounds{{v0,y0,a},{v1,y1,b}};
		};
		const auto lo=site.floor-.95f,hi=site.floor+site.eaves;
		bool hasDoor=false;
		for (std::size_t i=0;i<site.doorCount;++i) {
			const auto d=site.doors[i];
			if (d.edge!=edge) continue;
			const auto left=d.axis-d.width*.5f,right=d.axis+d.width*.5f;
			add(edge,0u,shape(first,left,lo,hi));
			add(edge,1u,shape(right,last,lo,hi));
			add(edge,2u,shape(left,right,site.floor+kFloorCap+kClearDoorHeight,hi));
			hasDoor=true;
		}
		if (!hasDoor) add(edge,0u,shape(first,last,lo,hi));
	}
}

enum class Item { Partition, Bench, Bunk, Table, Rack, Hearth, WorkTop, Chest, Dais };
struct Furnishing { const char* name; Item item; float left,right,south,north,height; };
inline constexpr Furnishing Barracks[] {
	{"WestBunks",Item::Bunk,-46.f,-44.5f,24.f,29.f,.92f},
	{"NorthBunks",Item::Bunk,-45.8f,-42.4f,34.5f,36.3f,.92f},
	{"Footlocker",Item::Chest,-39.f,-37.f,22.f,23.f,.69f},
	{"KitBench",Item::Bench,-38.f,-36.f,26.f,27.f,.52f},
};
inline constexpr Furnishing Forge[]{
	{"ForgeHearth",Item::Hearth,43.5f,46.8f,38.8f,41.3f,2.65f},
	{"AnvilBench",Item::WorkTop,39.1f,40.5f,38.4f,39.6f,.97f},
	{"QuenchTrough",Item::Chest,45.1f,47.1f,33.5f,34.7f,.77f},
	{"TimberRack",Item::Rack,44.5f,47.2f,30.8f,31.7f,1.65f},
};
inline constexpr Furnishing Kitchen[]{
	{"Oven",Item::Hearth,-33.3f,-30.8f,63.8f,66.4f,2.80f},
	{"PrepTable",Item::Table,-32.7f,-30.4f,59.1f,60.2f,.88f},
	{"StoreWallSouth",Item::Partition,-25.3f,-24.9f,56.47f,60.5f,3.45f},
	{"StoreWallNorth",Item::Partition,-25.3f,-24.9f,63.6f,66.53f,3.45f},
	{"DryRack",Item::Rack,-24.1f,-21.3f,64.7f,66.f,1.82f},
	{"GrainChest",Item::Chest,-23.7f,-20.9f,57.2f,58.5f,.82f},
};
inline constexpr Furnishing Hall[]{
	{"EntryBench",Item::Bench,-7.5f,-5.6f,58.7f,59.8f,.52f},
	{"DiningWest",Item::Table,-6.7f,-1.65f,64.1f,65.45f,.78f},
	{"DiningEast",Item::Table,.1f,4.7f,66.6f,68.10f,.78f},
	{"ServiceScreenSouth",Item::Partition,6.15f,6.57f,58.47f,62.6f,3.60f},
	{"ServiceScreenNorth",Item::Partition,6.15f,6.57f,67.f,69.53f,3.60f},
	{"ServiceChest",Item::Chest,8.7f,11.6f,59.6f,61.2f,.71f},
	{"Dais",Item::Dais,-6.f,4.4f,68.4f,69.45f,.16f},
};
inline constexpr Furnishing Armoury[]{
	{"NorthRack",Item::Rack,21.3f,29.6f,61.6f,63.1f,1.92f},
	{"EastRack",Item::Rack,29.4f,30.7f,55.3f,60.8f,1.84f},
	{"RepairTable",Item::WorkTop,20.5f,23.1f,54.2f,55.5f,.91f},
	{"SpareChest",Item::Chest,27.4f,29.1f,59.f,60.25f,.72f},
};
template<class Visit>
void ForEachFurnishing(Layout layout,Visit&& visit) {
	const auto each=[&](const auto& list){for (const auto& item:list) visit(item);};
	switch(layout) {
	case Layout::Barracks: each(Barracks); break;
	case Layout::Forge: each(Forge); break;
	case Layout::Kitchen: each(Kitchen); break;
	case Layout::GreatHall: each(Hall); break;
	case Layout::Armoury: each(Armoury); break;
	}
}
constexpr Bounds FurnishingBounds(const Site& site,const Furnishing& item) {
	const float y=site.floor+kFloorCap;
	return {{item.left,y,item.south},{item.right,y+item.height,item.north}};
}

struct WallStair { int side; float xInward,z; };
inline constexpr WallStair kStairs[]{{-1,43.35f,45.f},{1,43.35f,48.f}};
inline constexpr float kStairHalfWidth=1.54f,kRailOpening=1.68f,kDeckHalfWidth=1.85f;
inline constexpr float kStairFootSetback=.82f;
constexpr float StairFootX(WallStair stair) { return stair.side*(stair.xInward-kStairFootSetback); }
inline constexpr unsigned kStairTreads=30;
inline constexpr float kStairDeckJoint=56.f-kDeckHalfWidth;
template<class Emit>
void ForEachTread(WallStair stair,float grade,Emit&& emit) {
	const float distance=kStairDeckJoint-stair.xInward;
	for (unsigned i=0;i<kStairTreads;++i) {
		const float from=i/static_cast<float>(kStairTreads),to=(i+1)/static_cast<float>(kStairTreads);
		const auto a=stair.side*(stair.xInward+from*distance);
		const auto b=stair.side*(stair.xInward+to*distance);
		const float y=i+1==kStairTreads ? IsekaiCastleMap::kWallWalkY :
			IsekaiCastleMap::Blend(grade,IsekaiCastleMap::kWallWalkY,to);
		emit(i,Bounds{{std::min(a,b),-2.2f,stair.z-kStairHalfWidth},
			{std::max(a,b),y,stair.z+kStairHalfWidth}});
	}
}
template<class Emit>
void ForEachStairPart(WallStair stair,float grade,Emit&& emit) {
	ForEachTread(stair,grade,[&](unsigned index,Bounds box) {
		emit(index,0,box);
		if (index<2u) return;
		for (int edge:{-1,1}) {
			auto cheek=box;
			const float from=stair.z+edge*kStairHalfWidth,to=from+edge*.16f;
			cheek.lower.z=std::min(from,to); cheek.upper.z=std::max(from,to);
			cheek.upper.y+=.62f;
			emit(index,edge,cheek);
		}
	});
}
inline constexpr Bounds kWellNorth{{-14.4f,-.8f,50.25f},{-12.2f,3.93f,52.55f}};
inline constexpr Bounds kWellSouth{{-14.4f,-.8f,48.6f},{-12.2f,3.89f,49.15f}};

// The existing obstacle footprints also define the authored asset placement.
constexpr Bounds WellUpright(bool east) {
	const float x=east ? kWellNorth.upper.x-.15f : kWellNorth.lower.x+.15f;
	return {{x-.09f,kWellNorth.upper.y,51.35f},{x+.09f,kWellNorth.upper.y+1.40f,51.53f}};
}

constexpr Bounds SouthWallPier(int side,float grade) {
	const float x=side*36.8f,z=-3.18f;
	return {{x-1.38f,grade-.58f,z-1.08f},{x+1.38f,8.05f,z+.66f}};
}
constexpr Bounds SouthWallPierCap(int side) {
	const float x=side*36.8f,z=-3.18f;
	return {{x-1.43f,8.05f,z-1.14f},{x+1.43f,8.25f,z+.67f}};
}
inline constexpr float kGateClearWest=-11.60f,kGateClearEast=6.75f;
static_assert(kGateClearWest<IsekaiCastleMap::kBreachBay.lower.x &&
	kGateClearEast>IsekaiCastleMap::kGateOpening.upper.x);
}
