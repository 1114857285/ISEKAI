#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiSiegeTestMaps.h"

// Render continuation of the same field. The original 129-sample field is
// still the sole collision, traversal and visit-bounds authority.
namespace IsekaiCastleVista {
using namespace IsekaiCastleMap;
inline constexpr unsigned kResolution = 2*kTerrainResolution-1;
inline constexpr unsigned kCoreOffset = (kResolution-kTerrainResolution)/2;
inline constexpr float kHalfSpan = (kResolution-1)*kFieldSpacing*.5f;
inline constexpr float kUvTilingScale = kHalfSpan/kFieldHalfSpan;
static_assert(kResolution==257 && kHalfSpan==144.f && kUvTilingScale==2.f);
static_assert(kCoreOffset*kFieldSpacing==kHalfSpan-kFieldHalfSpan);

inline float RingDistance(float x, float z) {
	return (std::max)(std::fabs(x),std::fabs(z));
}

inline bool WarnNearCombatEdge(float worldX,float worldZ,bool alreadyActive) {
	if (!OwnsWorldPoint(worldX,worldZ)) return false;
	const float warnAt=kFieldHalfSpan-(alreadyActive ? 10.f : 7.f);
	return RingDistance(worldX-kWorldOriginX,worldZ-kWorldOriginZ)>=warnAt;
}

inline float Height(float x,float z) {
	const auto distance=RingDistance(x,z);
	const auto core=AuthoredHeight(x,z);
	if (distance<=kFieldHalfSpan) return core;

	// Two near ridges and longer slopes beyond their crests carry the green
	// skyline past the signed border. Fade both ends; avoid making a raised
	// rectangular lip or lifting any collision support in the actual arena.
	const float east=Smooth(-40.f,40.f,x);
	const float north=Smooth(-36.f,45.f,z);
	const float ridgeDistance=110.f+7.5f*std::sin(x*.025f-z*.031f);
	const float shoulder=Smooth(73.f,ridgeDistance,distance)*(1.f-Smooth(ridgeDistance,144.f,distance));
	const float folds=std::sin(x*.071f+z*.024f)*2.4f+std::cos(z*.086f-x*.027f)*1.9f;
	const float baseline=3.8f+5.1f*north-1.8f*east+folds;
	const float crest=baseline+(19.f+4.f*north-1.1f*east)*shoulder;
	return Blend(core,crest,Smooth(kFieldHalfSpan,94.f,distance));
}

inline MaterialWeights Weights(float x,float z) {
	const auto w=SurfaceWeights(x,z);
	const float distance=RingDistance(x,z);
	if (distance<=kFieldHalfSpan) return w;
	const auto outside=Smooth(kFieldHalfSpan,112.f,distance);
	const float grove=Smooth(-.10f,.80f,std::sin(x*.068f)+std::cos(z*.084f)*.66f);
	const float exposed=(.09f+.17f*grove)*Smooth(82.f,111.f,distance);
	return {Blend(w.grass,1.f-exposed,outside),w.compactedTrack*(1.f-outside),
		Blend(w.exposedStone,exposed,outside),w.courtSetts*(1.f-outside)};
}

inline constexpr const char* kWoodlandArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakWoodland20261126/cloudbreak_ridge_woodland.glb";
struct WoodlandSite { int col,row; float height; unsigned silhouette; };
// Unequal groups on the far shoulders. Index units are exactly one render
// grid cell, so the tree height is sampled at the same vertex as Terrain.
// There is deliberately no southern central group across the approach.
inline constexpr std::array<WoodlandSite,40> kWoodland{{
	{-75,10,7.4f,0},{-80,14,8.4f,1},{-77,19,6.8f,0},{-84,20,8.9f,0},{-84,26,7.0f,1},
	{-70,26,5.3f,0},{-79,29,6.2f,0},{-86,32,7.9f,1},
	{-74,-24,6.2f,1},{-80,-29,8.0f,0},{-83,-34,6.4f,1},{-78,-35,8.4f,0},{-87,-39,8.8f,0},
	{-76,-48,5.6f,1},{-84,-47,8.1f,1},
	{72,-12,7.4f,0},{76,-17,7.2f,1},{81,-19,8.7f,0},{84,-24,7.6f,1},{78,-26,5.9f,1},
	{85,-31,8.2f,0},{90,-33,6.8f,1},
	{76,27,6.2f,1},{81,29,8.2f,0},{84,33,7.2f,1},{79,36,7.1f,0},{89,38,8.1f,0},
	{75,49,5.7f,0},{84,52,6.4f,1},
	{-38,74,7.7f,0},{-34,79,8.1f,1},{-28,84,7.3f,0},{-22,79,6.0f,1},{-16,86,8.2f,0},
	{30,77,6.0f,1},{34,83,8.8f,0},{41,86,7.8f,1},
	{-48,-77,6.1f,1},{-53,-82,7.8f,0},{51,-84,6.9f,0},
}};

inline Point WoodlandBase(WoodlandSite s) {
	const auto x=static_cast<float>(s.col)*kFieldSpacing,z=static_cast<float>(s.row)*kFieldSpacing;
	return {x,Height(x,z),z};
}
inline constexpr const char* kHighridgeWoodlandArt =
	"Res/IsekaiSandbox/AssetCandidates/HighridgeVista20261126/highridge_ridge_woodland.glb";
inline Point HighridgeWoodlandBase(WoodlandSite s) {
	// Reuse the established grouping plan, but reseat every stem on the
	// expanded map's own render grid. It is not a scaled/raised shared GLB.
	const auto x=static_cast<float>(s.col*3/2)*kFieldSpacing;
	const auto z=static_cast<float>(s.row*3/2)*kFieldSpacing;
	return {x,IsekaiSiegeTestMaps::VistaHeight(IsekaiSiegeTestMaps::Map::Castle,x,z),z};
}
}
