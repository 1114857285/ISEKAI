#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleMap {

inline constexpr const char* kCurtainMasonryArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakCurtain20261126/cloudbreak_curtain_masonry.glb";
inline constexpr const char* kHighridgeSouthCurtainArt =
	"Res/IsekaiSandbox/AssetCandidates/HighridgeSouthCurtain20261126/highridge_south_curtain.glb";
inline constexpr const char* kIntactBreachMasonryArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakCurtain20261126/cloudbreak_curtain_breach_intact.glb";
inline constexpr const char* kHighridgeIntactBreachArt =
	"Res/IsekaiSandbox/AssetCandidates/HighridgeSouthCurtain20261126/highridge_breach_intact.glb";
inline constexpr const char* kHighridgeOpenBreachArt =
	"Res/IsekaiSandbox/AssetCandidates/HighridgeSouthCurtain20261126/highridge_breach_open.glb";
// Both expanded maps use the same authored south sections and inner flights,
// not the original stronghold's complete (including side/rear) curtain.
inline constexpr const char* CurtainMasonryArtFor(IsekaiSiegeTestMaps::Map map) {
	return map==IsekaiSiegeTestMaps::Map::Original ? kCurtainMasonryArt : kHighridgeSouthCurtainArt;
}
inline constexpr Point kCurtainArtAnchor{0.f,kCourtY,kFrontOuterZ};
inline constexpr float kCurtainDeckThickness = .16f;
// Presentation limits, not an alternate support layer. The host proves
// the relief height is at or below the existing rubble support plane.
inline constexpr float kHighridgeRubbleArtMaxRelief=.043f;
inline constexpr float kHighridgeFractureArtMaxProjection=.019f;

struct CurtainSection { Bounds masonry, deck; };

// Preserve the original physical partition, identity and registration order.
// The metre-authored mesh exporter consumes the same pair, not another layout.
constexpr CurtainSection PartitionCurtain(Bounds b) {
	const float deckY=b.upper.y-kCurtainDeckThickness;
	return {{b.lower,{b.upper.x,deckY,b.upper.z}},{{b.lower.x,deckY,b.lower.z},b.upper}};
}
constexpr CurtainSection CurtainSectionAt(std::size_t span) { return PartitionCurtain(kCurtainSolids[span]); }
constexpr bool IsSharedSouthCurtainSpan(std::size_t span) {
	// Four southern wall/lintel sections and the two working ladder decks.
	return span<kCurtainSolids.size() && (span<3 || span>5);
}
inline constexpr auto kIntactBreachSection=PartitionCurtain(kBreachBay);

} // namespace IsekaiCastleMap
