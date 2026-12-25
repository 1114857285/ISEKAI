#pragma once

#include "IsekaiCastleWallSupply.h"
#include "IsekaiMistbankStreetOrders.h"

namespace IsekaiMistbankRearSupply {
using IsekaiCastleMap::Point;
using IsekaiMistbankDistrict::Router;
namespace City=IsekaiMistbankDistrict;
namespace Ward=IsekaiMistbankWard;

inline constexpr auto kRoom=static_cast<std::size_t>(Ward::Use::Watch);
static_assert(Ward::kBuildings[kRoom].use==Ward::Use::Watch);
inline constexpr auto& kSite=Ward::kBuildings[kRoom].shell;
inline constexpr auto& kSpareKit=Ward::kWatch[2];
static_assert(std::string_view(kSpareKit.name)=="SpareKit" && kSpareKit.kind==Ward::FurnishingKind::Stock);
inline constexpr std::string_view kSupportName="Mistbank.NorthWatch.Floor";
inline constexpr auto kChest=Ward::FurnishingBox(kSite,kSpareKit);
inline constexpr Point kPickup{kChest.lower.x-.80f,kChest.lower.y,(kChest.lower.z+kChest.upper.z)*.5f};
inline constexpr unsigned kLongWallShare=IsekaiCastleMap::kWallArrowStock*3u/4u;
inline constexpr unsigned kRearShare=static_cast<unsigned>(IsekaiMistbankRampart::kAccess.size())*
	(IsekaiCastleMap::kWallArrowStock-kLongWallShare);
static_assert(kRearShare>0);

inline bool InRoom(Point feet) { return City::Venue(feet)==kRoom; }
inline bool CanStartFromRearWard(Point feet) {
	const auto venue=City::Venue(feet);
	if (venue==kRoom) return true;
	// The real north cross-street and eastern distributor bound this duty.
	// A retreating archer on the gate approach must not abandon it for ammo.
	return venue && *venue>=City::kRooms && feet.z>=IsekaiSiegeTestMaps::CityRoads[6].a.z &&
		feet.x>=IsekaiSiegeTestMaps::CityRoads[8].a.x;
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
inline std::optional<Point> Next(Router* router,Point feet,Router::RoutePlan& path) {
	if (!router || !CanStartFromRearWard(feet)) return {};
	if (const auto next=router->Next(feet,kPickup,&path))
		return City::FloorWaypoint(feet,*next,IsekaiLocalStationArrival::Mode::Standard);
	return {};
}
}
