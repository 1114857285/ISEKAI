#pragma once

#include "IsekaiCastleStairs.h"
#include "IsekaiMistbankDistrict.h"
#include "IsekaiMistbankRampart.h"

#include <optional>
#include <string_view>

namespace IsekaiMistbankLocation {
using IsekaiCastleMap::Point;

enum class Venue {
	Unknown, SouthApproach, OutsideWalls, GateCourt, SouthStreet, MarketStreet, NorthStreet, WestLane, EastLane,
	Toll, Market, Textile, Civic, Granary, Watch, Guardroom, Stores, Command,
	Rampart, WestStair, EastStair, WestArrowBay, EastArrowBay, DefenseBattery, Breach
};
enum class Support { Unverified, Terrain, OwnedStructure, BreachDeck, BreachRubble };
struct Observation {
	Point feet{};
	float supportY=0.f, normalY=0.f;
	bool grounded=false, transferring=false;
	Support support=Support::Unverified;
	std::string_view part{};
};

// Same short single-foot witness as the city stair handoff. The caller
// performs a first-hit query; filtering for the expected floor would allow
// a roof or overlapping facade to masquerade as the surface under the player.
inline constexpr float kFootTolerance=.12f, kProbeLift=.12f, kProbeLength=.27f, kNormalMin=.80f;
inline constexpr bool Prefix(std::string_view name,std::string_view prefix) {
	return name.size()>=prefix.size() && name.substr(0,prefix.size())==prefix;
}
inline constexpr bool Numbered(std::string_view name,std::string_view prefix,std::string_view suffix={}) {
	if (!Prefix(name,prefix) || name.size()<=prefix.size()+suffix.size() ||
		name.substr(name.size()-suffix.size())!=suffix) return false;
	for (const auto ch:name.substr(prefix.size(),name.size()-prefix.size()-suffix.size()))
		if (ch<'0' || ch>'9') return false;
	return true;
}
inline constexpr bool Within(Point p,IsekaiCastleMap::Bounds b) {
	return p.x>=b.lower.x && p.x<=b.upper.x && p.z>=b.lower.z && p.z<=b.upper.z;
}
inline constexpr std::array kWardRooms{Venue::Toll,Venue::Market,Venue::Textile,Venue::Civic,Venue::Granary,Venue::Watch};

inline Venue Resolve(const Observation& sample) {
	using namespace IsekaiCastleMap;
	using namespace IsekaiMistbankWard;
	const auto p=sample.feet;
	if (!sample.grounded || sample.transferring || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
		!std::isfinite(sample.supportY) || !std::isfinite(sample.normalY) ||
		sample.normalY<kNormalMin || std::fabs(p.y-sample.supportY)>kFootTolerance ||
		!IsekaiSiegeTestMaps::InPlayArea(IsekaiSiegeTestMaps::Map::City,p.x,p.z)) return Venue::Unknown;
	if (sample.support==Support::BreachDeck) return Venue::Rampart;
	if (sample.support==Support::BreachRubble) return Venue::Breach;
	if (sample.support==Support::OwnedStructure) {
		if (sample.part==IsekaiMistbankRampart::kBatteryDeckName) return Venue::DefenseBattery;
		for (std::size_t i=0;i<IsekaiMistbankRampart::kAccess.size();++i) {
			const auto& site=IsekaiMistbankRampart::kAccess[i];
			if (sample.part==site.supplyDeck) return i==0 ? Venue::WestArrowBay : Venue::EastArrowBay;
			const std::string_view id=site.id;
			if (Prefix(sample.part,id) && Numbered(sample.part.substr(id.size()),".Stair.Tread."))
				return i==0 ? Venue::WestStair : Venue::EastStair;
		}
		for (const unsigned side:{1u,2u}) if (IsCourtTreadSupport(side,sample.part))
			return side==1u ? Venue::WestStair : Venue::EastStair;
		if (Numbered(sample.part,"SiegeTest.Curtain.",".Walk") ||
			Numbered(sample.part,"SiegeTest.Corner.",".Walk") ||
			Numbered(sample.part,"Cloudbreak.Curtain.",".Deck")) return Venue::Rampart;
		for (std::size_t i=0;i<kBuildings.size();++i) {
			const auto& building=kBuildings[i];
			const std::string_view stem=building.shell.name;
			if (!Prefix(sample.part,stem) || sample.part.size()<=stem.size() || sample.part[stem.size()]!='.' ||
				!Within(p,FloorBox(building.shell))) continue;
			const auto part=sample.part.substr(stem.size()+1u);
			if (part=="Floor") return kWardRooms[i];
			bool dais=false;
			ForEachFurnishing(building.use,[&](const IsekaiMistbankWard::Furnishing& item) {
				dais|=item.kind==FurnishingKind::Dais && part==item.name && Within(p,FurnishingBox(building.shell,item));
			});
			if (dais) return kWardRooms[i];
		}
		return Venue::Unknown;
	}
	if (sample.support!=Support::Terrain) return Venue::Unknown;
	// These three shared rooms have terrain, not a synthetic room floor.
	// New city interiors are named only after their live floor was hit.
	constexpr std::array shared{Venue::Guardroom,Venue::Stores,Venue::Command};
	static_assert(shared.size()==IsekaiCastleMap::kRooms.size() && kWardRooms.size()==kBuildings.size());
	for (std::size_t i=0;i<shared.size();++i)
		if (Within(p,IsekaiCastleMap::kRooms[i].inside)) return shared[i];
	for (const auto& building:kBuildings)
		if (Within(p,FloorBox(building.shell))) return Venue::Unknown;
	if (!IsekaiMistbankDistrict::Inside(p)) return p.z<kFrontOuterZ ? Venue::SouthApproach : Venue::OutsideWalls;
	if (p.z<kCourtGuardRear) return Venue::GateCourt;
	constexpr std::array streets{Venue::SouthStreet,Venue::MarketStreet,Venue::NorthStreet,Venue::WestLane,Venue::EastLane};
	return streets[IsekaiMistbankDistrict::StreetVenue(p)-IsekaiMistbankDistrict::kRooms];
}

inline constexpr std::optional<std::size_t> ArrowBay(Venue venue) {
	if (venue==Venue::WestArrowBay) return 0u;
	if (venue==Venue::EastArrowBay) return 1u;
	return std::nullopt;
}

template<class Text>
auto Name(Venue venue,Text&& text) {
	switch (venue) {
	case Venue::SouthApproach: return text("南侧来路","South Approach","南の進入路");
	case Venue::OutsideWalls: return text("城墙外","Outside Walls","城壁の外");
	case Venue::GateCourt: return text("南门内院","South Gate Court","南門の中庭");
	case Venue::SouthStreet: return text("南城街","South Street","南通り");
	case Venue::MarketStreet: return text("市集街","Market Street","市場通り");
	case Venue::NorthStreet: return text("北横街","North Street","北横街");
	case Venue::WestLane: return text("西仓巷","West Store Lane","西の倉庫路地");
	case Venue::EastLane: return text("东水仓巷","East Water Lane","東の水倉路地");
	case Venue::Toll: return text("货检屋","Toll House","荷の検査所");
	case Venue::Market: return text("市场厅","Market Hall","市場広間");
	case Venue::Textile: return text("布业工坊","Textile Workshop","織物工房");
	case Venue::Civic: return text("市政厅","Civic Hall","市庁舎");
	case Venue::Granary: return text("北粮仓","North Granary","北の穀倉");
	case Venue::Watch: return text("北值更所","North Watch","北の詰所");
	case Venue::Guardroom: return text("门楼卫室","Gate Guardroom","門の衛兵室");
	case Venue::Stores: return text("门楼库房","Gate Stores","門の物置");
	case Venue::Command: return text("内院指挥室","Court Command Room","中庭の指揮室");
	case Venue::Rampart: return text("城墙步道","Rampart","城壁歩廊");
	case Venue::WestStair: return text("西侧城阶","West Wall Stairs","西の城壁階段");
	case Venue::EastStair: return text("东侧城阶","East Wall Stairs","東の城壁階段");
	case Venue::WestArrowBay: return text("西墙箭台","West Arrow Bay","西壁の矢台");
	case Venue::EastArrowBay: return text("东墙箭台","East Arrow Bay","東壁の矢台");
	case Venue::DefenseBattery: return text("西墙守城台","West Defense Battery","西壁の投石台");
	case Venue::Breach: return text("西墙破口","West Breach","西壁の破口");
	default: return text("","","");
	}
}
}
