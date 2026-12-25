#pragma once

#include "IsekaiSiegeCastleDetail.h"

// Original Mistbank service district, in the existing city map's metres.
// The same site describes the padded terrain, wall openings and floor proxy.
namespace IsekaiMistbankWard {
using namespace IsekaiSiegeCastleDetail;
using IsekaiCastleMap::Smooth;

enum class Use { Toll, Market, Textile, Civic, Granary, Watch };
struct Building { Use use; std::uint16_t reserveIndex; Site shell; };
inline constexpr std::array kBuildings{
	Building{Use::Toll,8,{"Mistbank.TollHouse",Layout::Armoury,-28.f,-11.f,57.f,66.f,2.48f,4.55f,
		{{{Edge::South,-23.f,2.80f},{Edge::North,-16.f,3.00f},{}}},2}},
	Building{Use::Market,10,{"Mistbank.MarketHall",Layout::GreatHall,33.f,49.f,123.f,135.f,2.36f,6.20f,
		{{{Edge::South,38.5f,3.80f},{Edge::North,44.5f,3.40f},{}}},2}},
	Building{Use::Textile,14,{"Mistbank.TextileWorkshop",Layout::Forge,33.f,53.f,158.f,177.f,2.60f,5.05f,
		{{{Edge::South,42.f,2.90f},{Edge::North,48.f,3.00f},{}}},2}},
	Building{Use::Civic,17,{"Mistbank.CivicHall",Layout::GreatHall,-32.f,-8.f,273.5f,286.5f,4.28f,7.10f,
		{{{Edge::South,-23.f,3.60f},{Edge::North,-15.f,2.60f},{}}},2}},
	Building{Use::Granary,18,{"Mistbank.NorthGranary",Layout::Kitchen,-135.f,-115.f,274.f,292.f,4.14f,5.50f,
		{{{Edge::South,-124.5f,4.f},{Edge::North,-122.f,3.40f},{}}},2}},
	Building{Use::Watch,21,{"Mistbank.NorthWatch",Layout::Barracks,112.f,132.f,275.f,291.f,5.03f,4.70f,
		{{{Edge::South,120.5f,3.25f},{Edge::North,126.5f,2.80f},{}}},2}},
};

enum class FurnishingKind { Counter, Stock, Table, Loom, Bench, Dais, Partition };
struct Furnishing { const char* name; FurnishingKind kind; float left,right,south,north,height; };
inline constexpr Furnishing kToll[] {
	{"GoodsCounter",FurnishingKind::Counter,-21.f,-17.2f,59.6f,60.55f,1.06f},
	{"InspectorDesk",FurnishingKind::Table,-25.9f,-23.9f,63.1f,64.1f,.88f},
	{"BondedStock",FurnishingKind::Stock,-13.55f,-12.05f,59.05f,61.2f,1.25f}};
inline constexpr Furnishing kMarket[] {
	{"ProduceStand",FurnishingKind::Counter,34.35f,37.3f,126.5f,127.55f,1.04f},
	{"ClothStand",FurnishingKind::Counter,44.35f,47.55f,126.6f,127.65f,1.04f},
	{"MerchantTable",FurnishingKind::Table,39.35f,41.65f,128.75f,130.0f,.94f},
	{"MarketStock",FurnishingKind::Stock,34.6f,36.7f,132.6f,133.9f,1.36f}};
inline constexpr Furnishing kTextile[] {
	{"EastLoom",FurnishingKind::Loom,48.05f,50.6f,161.15f,164.65f,2.10f},
	{"WestLoom",FurnishingKind::Loom,35.35f,38.0f,167.3f,170.8f,2.10f},
	{"CuttingTable",FurnishingKind::Table,41.2f,45.6f,165.75f,167.2f,.92f},
	{"FinishedStock",FurnishingKind::Stock,49.85f,51.9f,171.2f,174.3f,1.12f}};
inline constexpr Furnishing kCivic[] {
	{"HearingDais",FurnishingKind::Dais,-28.9f,-21.35f,283.f,285.45f,.18f},
	{"CouncilTable",FurnishingKind::Table,-28.f,-22.f,281.4f,282.42f,.93f},
	{"PetitionBench",FurnishingKind::Bench,-16.65f,-10.7f,278.3f,279.1f,.49f},
	{"ClerkDesk",FurnishingKind::Table,-30.15f,-29.f,276.3f,278.7f,.94f}};
inline constexpr Furnishing kGranary[] {
	{"WestGrainBins",FurnishingKind::Stock,-133.2f,-129.1f,278.f,287.3f,1.45f},
	{"EastGrainBins",FurnishingKind::Stock,-119.7f,-116.6f,279.f,288.3f,1.34f},
	{"WeighingBench",FurnishingKind::Table,-127.6f,-125.8f,280.1f,282.75f,.96f},
	{"NorthPallets",FurnishingKind::Stock,-130.f,-126.6f,288.5f,290.2f,.53f}};
inline constexpr Furnishing kWatch[] {
	{"ReportDesk",FurnishingKind::Table,114.2f,117.3f,277.2f,278.6f,.96f},
	{"BrickScreen",FurnishingKind::Partition,112.35f,125.1f,282.2f,282.70f,2.36f},
	{"SpareKit",FurnishingKind::Stock,128.55f,130.55f,279.1f,281.15f,1.62f},
	{"DutyBench",FurnishingKind::Bench,115.f,119.4f,286.6f,287.32f,.53f}};

// Two-door rooms contribute four solid door shoulders and two side walls
// to the planar route. Lintels and roofs are above the 1.80 m movement band.
inline constexpr std::size_t kGranaryButtressCount=4;
inline constexpr std::size_t kWardFloorObstacleBudget=6*kBuildings.size()+
	std::size(kToll)+std::size(kMarket)+std::size(kTextile)+std::size(kCivic)+
	std::size(kGranary)+std::size(kWatch)+kGranaryButtressCount;

template<class Emit>
void ForEachFurnishing(Use use,Emit emit) {
	const auto send=[&](const auto& items) { for (const auto& item:items) emit(item); };
	switch (use) {
	case Use::Toll: send(kToll); break;
	case Use::Market: send(kMarket); break;
	case Use::Textile: send(kTextile); break;
	case Use::Civic: send(kCivic); break;
	case Use::Granary: send(kGranary); break;
	case Use::Watch: send(kWatch); break;
	}
}
constexpr Bounds FloorBox(const Site& site) {
	return {{site.left+kFloorInset,site.floor-.28f,site.south+kFloorInset},
		{site.right-kFloorInset,site.floor+kFloorCap,site.north-kFloorInset}};
}

struct DoorApproach { std::size_t door; float sideways; Point outside,inside; };

// Use the same authored openings as the walls, floor and indoor routing.
// The street end is supported by the sampled city terrain; the indoor end
// must be on this building's actual floor. A roof or prop is not support.
template<class GroundHeight,class Visit>
void ForEachDoorApproach(const Site& site,GroundHeight groundHeight,Visit visit) {
	for (std::size_t i=0;i<site.doorCount;++i) {
		const auto& door=site.doors[i];
		for (const float sideways:{-.64f,0.f,.64f}) {
			auto outside=DoorPoint(site,door,-1.10f),inside=DoorPoint(site,door,1.45f);
			if (AlongX(door.edge)) { outside.x+=sideways; inside.x+=sideways; }
			else { outside.z+=sideways; inside.z+=sideways; }
			outside.y=groundHeight(outside.x,outside.z);
			visit(DoorApproach{i,sideways,outside,inside});
		}
	}
}

constexpr Bounds FurnishingBox(const Site& site,const Furnishing& item) {
	return {{item.left,site.floor+kFloorCap,item.south},
		{item.right,site.floor+kFloorCap+item.height,item.north}};
}

inline float SeatTerrain(float height,float x,float z) {
	for (const auto& building:kBuildings) {
		const auto& s=building.shell;
		const float outside=std::max({0.f,s.left-x,x-s.right,s.south-z,z-s.north});
		if (outside>=5.5f) continue;
		const float pad=1.f-Smooth(1.75f,5.5f,outside);
		height+=(s.floor-.025f-height)*pad;
	}
	return height;
}
}
