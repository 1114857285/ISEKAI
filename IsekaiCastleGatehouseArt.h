#pragma once

#include "IsekaiCastleMapLayout.h"

namespace IsekaiCastleGatehouseArt {
inline constexpr const char* kAsset =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakGatehouse20261125/cloudbreak_gatehouse_frontage.glb";
inline constexpr auto kAnchor = IsekaiCastleMap::ToWorld({
	IsekaiCastleMap::kGateX, IsekaiCastleMap::kCourtY, IsekaiCastleMap::kFrontZ});

// The metre-authored mesh and the ordinary play aperture must be revised
// together. Never autoscale a facade against the actor or against the opening.
constexpr bool Near(float a, float b) { return a-b < .0001f && b-a < .0001f; }
static_assert(Near(IsekaiCastleMap::kGateWidth, 5.60f) && Near(IsekaiCastleMap::kGateHeight, 4.80f));
static_assert(Near(IsekaiCastleMap::kFrontZ-IsekaiCastleMap::kFrontOuterZ, 1.85f) &&
	Near(IsekaiCastleMap::kFrontInnerZ-IsekaiCastleMap::kFrontZ, 1.85f));
static_assert(Near(IsekaiCastleMap::kWallWalkY-IsekaiCastleMap::kCourtY, 6.0f));
static_assert(IsekaiCastleMap::kGateX-4.98f > IsekaiCastleMap::kBreachBay.upper.x);
static_assert(IsekaiCastleMap::kGateX+4.98f < IsekaiCastleMap::kCurtainX);
}
