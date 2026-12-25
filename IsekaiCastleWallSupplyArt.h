#pragma once

#include "IsekaiCastleWallSupply.h"

namespace IsekaiCastleMap {

inline constexpr std::array<const char*,2> kWallSupplyArt{{
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakArrowReserve20261126/wall_arrow_trough.glb",
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakArrowReserve20261126/wall_arrow_bundle.glb",
}};
inline constexpr unsigned kSupplyArtSlots=4;
inline constexpr std::array<Point,kSupplyArtSlots> kSupplyVisualSlots{{
	{0,.349f,-.181f},{0,.349f,-.066f},{0,.349f,.049f},{0,.349f,.164f},
}};
inline constexpr unsigned VisibleSupplyBundles(unsigned arrows,unsigned capacity=kWallArrowStock) {
	// Clamp before arithmetic so a bad value cannot wrap the art count or
	// address past the four separators. The HUD retains the actual stock.
	if (!capacity) return 0;
	const auto usable=arrows>capacity ? capacity : arrows;
	return static_cast<unsigned>((std::uint64_t{usable}*kSupplyArtSlots+capacity-1u)/capacity);
}

// The existing bundle GLB has a .008 m clearance above its author origin.
// On a flat crate the bottom binding lays on the existing lid, not at the
// origin used by the older recessed trough. Slots keep the source scale.
inline constexpr float kSupplyBundleMinimumY=.008f;
struct SupplyLidArt {
	std::array<Point,kSupplyArtSlots> origins{};
	unsigned count=0;
};
inline constexpr SupplyLidArt PlanSupplyLidArt(Bounds crate,unsigned arrows,unsigned capacity=kWallArrowStock) {
	SupplyLidArt out{};
	out.count=VisibleSupplyBundles(arrows,capacity);
	const Point lid{(crate.lower.x+crate.upper.x)*.5f,crate.upper.y-kSupplyBundleMinimumY,
		(crate.lower.z+crate.upper.z)*.5f};
	for (unsigned row=0;row<out.count;++row)
		out.origins[row]={lid.x+kSupplyVisualSlots[row].x,lid.y,lid.z+kSupplyVisualSlots[row].z};
	return out;
}

}
