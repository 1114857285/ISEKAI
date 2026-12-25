#pragma once

#include "IsekaiCastleBattlements.h"
#include "IsekaiCastleCamp.h"
#include "IsekaiCastleCurtainArt.h"
#include "IsekaiCastleFieldCover.h"
#include "IsekaiCastleGatehouseArt.h"
#include "IsekaiCastleRoomArchitecture.h"
#include "IsekaiCastleVista.h"
#include "IsekaiCastleWallSupplyArt.h"
#include "IsekaiCastleWorkAssets.h"
#include "IsekaiSiegeTestMaps.h"
#include "IsekaiMistbankServiceArt.h"

namespace IsekaiSiegeAdmissionAssets {
enum class Kind { Gatehouse, Room, Work, Interior, FieldScreen, Battlements, Curtain, IntactBreach, Camp,
	WallSupply, Woodland, WardShells, OpenBreach };
struct Model {
	Kind kind=Kind::Gatehouse;
	std::size_t slot=0;
	const char* path=nullptr;
};
struct Plan {
	static constexpr auto Capacity=9+IsekaiCastleRoomArchitecture::kArt.size()+IsekaiCastleWorkAssets::Paths.size()+
		IsekaiCastleInterior::kAssets.size()+IsekaiCastleMap::kWallSupplyArt.size();
	std::array<Model,Capacity> models{};
	std::size_t count=0;
};
// The normal entry and offline dependency audit consume this same list in
// the same order. Slots retain their original runtime semantics.
constexpr Plan Compose(IsekaiSiegeTestMaps::Map map) {
	using namespace IsekaiCastleMap;
	const bool highridge=map==IsekaiSiegeTestMaps::Map::Castle;
	Plan plan{};
	const auto add=[&](Kind kind,const char* path,std::size_t slot=0) { plan.models[plan.count++]={kind,slot,path}; };
	add(Kind::Gatehouse,IsekaiCastleGatehouseArt::kAsset);
	for (std::size_t i=0;i<IsekaiCastleRoomArchitecture::kArt.size();++i)
		add(Kind::Room,IsekaiCastleRoomArchitecture::AssetFor(i,highridge).path,i);
	for (std::size_t i=0;i<IsekaiCastleWorkAssets::BaseCount;++i)
		add(Kind::Work,IsekaiCastleWorkAssets::Path(i,map),i);
	for (std::size_t i=0;i<IsekaiCastleInterior::kAssets.size();++i)
		add(Kind::Interior,IsekaiCastleInterior::kAssets[i].path,i);
	add(Kind::FieldScreen,kFieldScreenArt);
	add(Kind::Battlements,kFrontBattlementArt);
	add(Kind::Curtain,CurtainMasonryArtFor(map));
	add(Kind::IntactBreach,highridge ? kHighridgeIntactBreachArt : kIntactBreachMasonryArt);
	add(Kind::Camp,highridge ? kHighridgeCampArt : kCampArt);
	for (std::size_t i=0;i<kWallSupplyArt.size();++i) add(Kind::WallSupply,kWallSupplyArt[i],i);
	// The city uses its own ward meshes, not the castle woodland render layer.
	if (map!=IsekaiSiegeTestMaps::Map::City)
		add(Kind::Woodland,highridge ? IsekaiCastleVista::kHighridgeWoodlandArt : IsekaiCastleVista::kWoodlandArt);
	if (highridge) {
		add(Kind::WardShells,IsekaiSiegeCastleDetail::kWardShellAsset);
		add(Kind::OpenBreach,kHighridgeOpenBreachArt);
	}
	for (auto i=IsekaiCastleWorkAssets::BaseCount;i<IsekaiCastleWorkAssets::CountFor(map);++i)
		add(Kind::Work,IsekaiCastleWorkAssets::Path(i,map),i);
	if (map==IsekaiSiegeTestMaps::Map::City) {
		add(Kind::WardShells,IsekaiMistbankNorthArt::kAsset,IsekaiMistbankServiceArt::kNorthSlot);
		add(Kind::WardShells,IsekaiMistbankServiceArt::kAsset,IsekaiMistbankServiceArt::kServiceSlot);
		add(Kind::WardShells,IsekaiMistbankStreetArt::kAsset,IsekaiMistbankServiceArt::kStreetSlot);
	}
	return plan;
}
inline constexpr auto kStandard=Compose(IsekaiSiegeTestMaps::Map::Original),
	kHighridge=Compose(IsekaiSiegeTestMaps::Map::Castle),kMistbank=Compose(IsekaiSiegeTestMaps::Map::City);
static_assert(kHighridge.count==Plan::Capacity && kMistbank.count==Plan::Capacity &&
	kStandard.count+4==kHighridge.count);
inline constexpr const Plan& For(IsekaiSiegeTestMaps::Map map) {
	return map==IsekaiSiegeTestMaps::Map::Castle ? kHighridge :
		map==IsekaiSiegeTestMaps::Map::City ? kMistbank : kStandard;
}
inline constexpr const char* WardLabel(IsekaiSiegeTestMaps::Map map,std::size_t slot=0u) {
	using namespace IsekaiMistbankServiceArt;
	if (map==IsekaiSiegeTestMaps::Map::City)
		return slot==kNorthSlot ? "Mistbank.NorthWard.Art" : slot==kServiceSlot ? "Mistbank.ServiceHalls.Art" :
			slot==kStreetSlot ? "Mistbank.StreetFrontages.Art" : nullptr;
	return map==IsekaiSiegeTestMaps::Map::Castle && slot==kNorthSlot ? "Highridge.Ward.Shells" : nullptr;
}
}
