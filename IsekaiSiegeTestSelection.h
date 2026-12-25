#pragma once

#include "IsekaiSiegeTestMaps.h"
#include "IsekaiSiegeTestPreference.h"

#include <cstdint>
#include <optional>

namespace IsekaiSiegeTestMaps {
struct VisitMapBinding {
	std::uint64_t visit;
	Map map;
};
constexpr std::optional<VisitMapBinding> BindVisitMap(std::uint64_t visit,std::uint64_t visitEpoch,
	std::uint64_t worldEpoch,Map map) {
	if (!visit || visitEpoch!=worldEpoch || !IsKnown(map)) return std::nullopt;
	return VisitMapBinding{visit,map};
}
static_assert(!BindVisitMap(0,3,3,Map::Castle)); // return or cancelled preparation
static_assert(!BindVisitMap(20,3,4,Map::Castle)); // retired world
static_assert(!BindVisitMap(21,4,4,static_cast<Map>(99)));
static_assert(BindVisitMap(22,4,4,Map::City)->map==Map::City);
static_assert(BindVisitMap(23,4,4,Map::Castle)->visit==23); // same map, new visit

// Read the scene-owned travel transaction. The selector's preference cannot
// reserve a world, and finishing a visit leaves no second state to clear.
std::optional<VisitMapBinding> ActiveVisit();
inline Map Selected() { const auto bound=ActiveVisit(); return bound ? bound->map : Preferred(); }
inline bool Expanded() { return Selected()!=Map::Original; }
}
