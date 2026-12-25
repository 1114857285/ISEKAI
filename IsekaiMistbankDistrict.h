#pragma once

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiSiegeTestMaps.h"

namespace IsekaiMistbankDistrict {
using IsekaiCastleMap::Point;
using IsekaiSiegeTestMaps::CityWalls;

// Close the actual curtain polygon across the shared southern frontage.
// The old gate, rubble throat and stairs still own passage into this area.
inline constexpr bool Inside(Point p,float inset=0.f) {
	if (!(p.z>=IsekaiCastleMap::kCourtGuardFront+inset)) return false;
	bool inside=false;
	for (std::size_t i=0;i<std::size(CityWalls);++i) {
		const auto a=CityWalls[i],b=CityWalls[(i+1)%std::size(CityWalls)];
		if ((a.z>p.z)!=(b.z>p.z) && p.x<a.x) inside=!inside;
	}
	return inside;
}

inline float FloorY(Point p) {
	using namespace IsekaiMistbankWard;
	for (const auto& building:kBuildings) {
		const auto& site=building.shell;
		const auto floor=FloorBox(site);
		if (p.x<floor.lower.x || p.x>floor.upper.x || p.z<floor.lower.z || p.z>floor.upper.z) continue;
		float top=floor.upper.y;
		ForEachFurnishing(building.use,[&](const IsekaiMistbankWard::Furnishing& item) {
			if (item.kind!=FurnishingKind::Dais) return;
			const auto b=FurnishingBox(site,item);
			if (p.x>=b.lower.x && p.x<=b.upper.x && p.z>=b.lower.z && p.z<=b.upper.z) top=b.upper.y;
		});
		return top;
	}
	return IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::City,p.x,p.z);
}

inline bool OnFloor(Point p) {
	return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
		Inside(p) && std::fabs(p.y-FloorY(p))<=.18f;
}

inline bool ContainsDefenseTarget(float x,float y,float z) {
	return OnFloor({x-IsekaiCastleMap::kWorldOriginX,y,z-IsekaiCastleMap::kWorldOriginZ});
}

inline constexpr std::size_t kRooms=IsekaiMistbankWard::kBuildings.size();
// Keep the six service-post and five street IDs stable. The shared
// single-door gate rooms may accept contact orders, never flank posts.
inline constexpr std::size_t kGateRoomVenueBegin=kRooms+5;
inline constexpr std::size_t kVenueCount=kGateRoomVenueBegin+IsekaiCastleMap::kRooms.size();
inline constexpr bool IsStreetVenue(std::size_t venue) { return venue>=kRooms && venue<kGateRoomVenueBegin; }
inline constexpr std::size_t StreetVenue(Point p) {
	using IsekaiSiegeTestMaps::CityRoads;
	if (p.z<CityRoads[4].a.z) return kRooms;
	if (p.z<CityRoads[5].a.z) return kRooms+1;
	if (p.x<CityRoads[7].a.x) return kRooms+3;
	if (p.x>CityRoads[8].a.x) return kRooms+4;
	return kRooms+2;
}
// A separate contact in each building or outdoor ward. The two cross-streets
// already bound the market and civic neighbourhoods in the authored layout.
inline std::optional<std::size_t> Venue(Point p) {
	if (!OnFloor(p)) return {};
	if (p.z<IsekaiCastleMap::kCourtGuardRear) {
		for (std::size_t i=0;i<IsekaiCastleMap::kRooms.size();++i) {
			const auto& room=IsekaiCastleMap::kRooms[i].inside;
			if (p.x>room.lower.x && p.x<room.upper.x && p.z>room.lower.z && p.z<room.upper.z)
				return kGateRoomVenueBegin+i;
		}
		return {}; // open forecourt still belongs to the original gate defense
	}
	for (std::size_t i=0;i<kRooms;++i) {
		const auto& site=IsekaiMistbankWard::kBuildings[i].shell;
		if (p.x>site.left && p.x<site.right && p.z>site.south && p.z<site.north) return i;
	}
	return StreetVenue(p);
}
}
