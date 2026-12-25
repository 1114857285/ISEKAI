#pragma once

#include "IsekaiCastleWallSupplyArt.h"
#include "IsekaiSiegeHighridgeWardRoute.h"

namespace IsekaiHighridgeArmourySupply {
using IsekaiCastleMap::Point;
using namespace IsekaiSiegeCastleDetail;

inline constexpr std::size_t kRoom=4,kRack=IsekaiCastleMap::kWallSupplySites.size();
inline constexpr auto kChest=FurnishingBounds(kSites[kRoom],Armoury[3]); // authored SpareChest, not a second collider
static_assert(kSites[kRoom].layout==Layout::Armoury && Armoury[3].item==Item::Chest);
inline constexpr std::string_view kSupportName="SiegeTest.EastArmoury.Floor";
inline constexpr unsigned kForwardShare=IsekaiCastleMap::kWallArrowStock*3u/4u;
inline constexpr unsigned kRearShare=2u*(IsekaiCastleMap::kWallArrowStock-kForwardShare);
inline constexpr Point kPickup{kChest.lower.x-.80f,kChest.lower.y,(kChest.lower.z+kChest.upper.z)*.5f};

inline bool InRoom(Point feet) { return IsekaiSiegeHighridgeWard::RoomAt(feet)==kRoom; }
inline bool CanStartFromRearWard(Point feet) {
	// The authored cross-ward road marks the end of the gate frontage.
	// Do not pull wall or gate guards out of their front positions.
	return IsekaiSiegeHighridgeWard::OnFloor(feet) &&
		(feet.z>=IsekaiSiegeTestMaps::kHighridgeCourtCrossZ || InRoom(feet));
}
inline constexpr bool CanHoldRangedContact(const CombatArrowQuiver& arrows,bool onSupplyRun) {
	return !onSupplyRun && arrows.HasArrow();
}

template<class CostAt>
std::optional<std::size_t> NearestSupplyRequest(std::size_t count,CostAt costAt) {
	float best=(std::numeric_limits<float>::infinity)();
	std::optional<std::size_t> chosen;
	for (std::size_t i=0;i<count;++i) {
		const auto cost=costAt(i);
		if (cost && std::isfinite(*cost) && *cost>=0.f && *cost<best) {
			best=*cost;
			chosen=i;
		}
	}
	return chosen;
}
inline bool Inspect(Point feet) {
	if (!InRoom(feet)) return false;
	const float dx=feet.x-std::clamp(feet.x,kChest.lower.x,kChest.upper.x);
	const float dz=feet.z-std::clamp(feet.z,kChest.lower.z,kChest.upper.z);
	return dx*dx+dz*dz<=1.60f*1.60f;
}
inline bool AtPickup(Point feet) { return Inspect(feet) && IsekaiCastleMap::WallSupplyAt(feet,kPickup); }
inline bool CorrectFloor(bool visitOwned,bool ground,std::string_view name,float y,float normalY) {
	return visitOwned && ground && name==kSupportName && std::isfinite(y) && std::isfinite(normalY) &&
		std::fabs(y-kPickup.y)<=.075f && normalY>=.78f && normalY<=1.001f;
}
inline constexpr unsigned Bundles(unsigned stock) {
	return ((std::min)(stock,kRearShare)*IsekaiCastleMap::kSupplyArtSlots+kRearShare-1u)/kRearShare;
}
}
