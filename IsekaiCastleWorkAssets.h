#pragma once

#include "IsekaiHighridgeSiegeWheels.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleWorkAssets {
inline constexpr std::size_t BaseCount=8;
inline constexpr std::array<const char*,BaseCount+2> Paths{{
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/gate_leaf_left.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeStructureKit20261124/gate_leaf_right.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/ram_carriage.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeGateMechanism20261124/ram_plunger.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeArcCatapult20261124/arc_catapult_frame.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeArcCatapult20261124/arc_catapult_arm.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeDefenseBallista20261124/defense_ballista_base.glb",
	"Res/IsekaiSandbox/AssetCandidates/SiegeDefenseBallista20261124/defense_ballista_head.glb",
	IsekaiHighridgeSiegeWheels::kAssets[1], // shared by both axles of the ram
	IsekaiHighridgeSiegeWheels::kAssets[3],
}};
constexpr bool UsesSeparatedAxles(IsekaiSiegeTestMaps::Map map) {
	using IsekaiSiegeTestMaps::Map;
	return map==Map::Castle || map==Map::City;
}
constexpr std::size_t CountFor(IsekaiSiegeTestMaps::Map map) {
	return UsesSeparatedAxles(map) ? Paths.size() : BaseCount;
}
constexpr const char* Path(std::size_t index,IsekaiSiegeTestMaps::Map map) {
	if (UsesSeparatedAxles(map) && index==2) return IsekaiHighridgeSiegeWheels::kAssets[0];
	if (UsesSeparatedAxles(map) && index==4) return IsekaiHighridgeSiegeWheels::kAssets[2];
	return Paths[index];
}
}
