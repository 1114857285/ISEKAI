#pragma once

#include "IsekaiSiegeTestMaps.h"

#include <limits>
#include <string_view>

namespace IsekaiMistbankStreetArt {
inline constexpr const char* kAsset=
	"Res/IsekaiSandbox/AssetCandidates/MistbankStreetFrontages20261127/mistbank-street-frontages.glb";
inline constexpr std::string_view kPrefix="SiegeTest.";

inline constexpr bool ReplacesPrimitive(std::string_view name) {
	if (name.substr(0,kPrefix.size())!=kPrefix) return false;
	name.remove_prefix(kPrefix.size());
	const auto endsDistrict=name.find('.');
	if (endsDistrict==std::string_view::npos) return false;
	const auto district=name.substr(0,endsDistrict);
	name.remove_prefix(endsDistrict+1);
	// Match a complete house id and a known visual, not unrelated level
	// or collider names. Counts come from the native parcel recipe.
	const auto endsSlot=name.find('.');
	if (!endsSlot || endsSlot==std::string_view::npos || (endsSlot>1 && name[0]=='0')) return false;
	const auto part=name.substr(endsSlot+1);
	if (part!="Body" && part!="Threshold" && part!="RoofWest" && part!="RoofEast" &&
		part!="Eaves" && part!="Plinth" && part!="Window.0" && part!="Window.2" &&
		part!="UpperWindow.0" && part!="UpperWindow.1" && part!="UpperWindow.2") return false;
	for (const auto& parcel:IsekaiSiegeTestMaps::CityParcels) {
		if (district!=parcel.district) continue;
		unsigned slot=0;
		for (const char digit:name.substr(0,endsSlot)) {
			if (digit<'0' || digit>'9' || slot>(std::numeric_limits<unsigned>::max()-9u)/10u) return false;
			slot=slot*10u+static_cast<unsigned>(digit-'0');
			if (slot>=parcel.count) return false;
		}
		return true;
	}
	return false;
}
}
