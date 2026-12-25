#pragma once

#include "IsekaiMistbankNorthArt.h"
#include "IsekaiMistbankStreetArt.h"

namespace IsekaiMistbankServiceArt {
inline constexpr const char* kAsset=
	"Res/IsekaiSandbox/AssetCandidates/MistbankServiceHalls20261127/mistbank-service-halls.glb";
inline constexpr std::array<std::string_view,4> kBuildings{
	"Mistbank.TollHouse","Mistbank.MarketHall","Mistbank.TextileWorkshop","Mistbank.CivicHall"};
inline constexpr std::size_t kNorthSlot=0u,kServiceSlot=1u,kStreetSlot=2u,kSlotCount=3u;
using WardArtReadiness=std::array<bool,kSlotCount>;

inline constexpr bool IsBuildingPart(std::string_view name) {
	for (const auto key:kBuildings)
		if (name.size()>key.size() && name.substr(0,key.size())==key && name[key.size()]=='.') return true;
	return false;
}
inline constexpr bool ReplacePrimitive(WardArtReadiness ready,std::string_view part) {
	return (ready[kNorthSlot] && IsekaiMistbankNorthArt::ReplacesPrimitive(part)) ||
		(ready[kServiceSlot] && IsBuildingPart(part)) ||
		(ready[kStreetSlot] && IsekaiMistbankStreetArt::ReplacesPrimitive(part));
}
}
