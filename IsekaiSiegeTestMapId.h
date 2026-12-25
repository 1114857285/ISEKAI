#pragma once

#include <array>
#include <string_view>

// Menu/admission identity must not depend on terrain or world ownership.
namespace IsekaiSiegeTestMaps {
enum class Map { Original, Castle, City };
inline constexpr std::array kMenuMaps{Map::Original,Map::Castle,Map::City};
// Full battlefields supply the arc engine in camp; the original drill
// retains its already emplaced fixture.
inline constexpr bool UsesCampCinder(Map map) { return map==Map::Castle || map==Map::City; }

inline constexpr bool IsKnown(Map map) {
	const auto index=static_cast<unsigned>(map);
	return index<kMenuMaps.size() && kMenuMaps[index]==map;
}

inline constexpr Map Cycle(Map map,int direction) {
	if (!IsKnown(map)) return kMenuMaps.front();
	const auto count=kMenuMaps.size();
	return kMenuMaps[(static_cast<unsigned>(map)+(direction<0 ? count-1 : 1))%count];
}
static_assert(Cycle(Map::Original,1)==Map::Castle && Cycle(Map::Castle,1)==Map::City &&
	Cycle(Map::City,1)==Map::Original && Cycle(Map::Original,-1)==Map::City);

inline constexpr Map Parse(std::wstring_view key) {
	return key == L"castle" ? Map::Castle : key == L"city" ? Map::City : Map::Original;
}

template<typename Choose>
auto Name(Map map,Choose&& choose) {
	switch (map) {
	case Map::Castle: return choose("高岭堡","Highridge Castle","高嶺砦");
#ifdef ISEKAI_GY31_ARENA
	case Map::City: return choose("雾堤城","Mistbank City","霧堤城");
#else
	case Map::City: return choose("雾堤城","Mistbank City","霧堤市");
#endif
	default: return choose("断云堡","Cloudbreak Castle","断雲砦");
	}
}
}
