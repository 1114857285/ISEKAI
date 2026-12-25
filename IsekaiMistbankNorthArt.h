#pragma once

#include <array>
#include <string_view>

namespace IsekaiMistbankNorthArt {
inline constexpr char kAsset[]="Res/IsekaiSandbox/AssetCandidates/MistbankNorthWard20261127/mistbank-north-ward.glb";
inline constexpr std::array<std::string_view,2> kBuildings{"Mistbank.NorthGranary","Mistbank.NorthWatch"};

inline constexpr bool ReplacesPrimitive(std::string_view name) {
	for (const auto id:kBuildings)
		if (name.size()>id.size() && name.substr(0,id.size())==id && name[id.size()]=='.')
			return true;
	return false;
}
}
