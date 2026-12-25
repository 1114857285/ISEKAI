#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiSiegeTestMapId.h"

#include <cstddef>

namespace IsekaiCastleMap {

// Fixed field screens, not portable shields or siege weapons. X/Z are metres
// on the authored plateau; the mount uses the same triangle as actor support.
struct FieldScreen { const char* id; float x,z; };
inline constexpr const char* kFieldScreenArt =
	"Res/IsekaiSandbox/AssetCandidates/CloudbreakFieldScreen20261126/cloudbreak_field_screen.glb";
inline constexpr std::array<FieldScreen,2> kFieldScreens{{
	{"Cloudbreak.FieldScreen.West",-12.5f,-29.6f},
	{"Cloudbreak.FieldScreen.East",12.5f,-27.6f},
}};
// The second stopping line is outside the two moving ladder/crew lanes.
// It supplements the existing approach screens only in the larger castle.
inline constexpr std::array<FieldScreen,2> kHighridgeFootScreens{{
	{"Highridge.FieldScreen.WestFoot",-24.f,-14.6f},
	{"Highridge.FieldScreen.EastFoot",24.f,-14.6f},
}};
inline constexpr std::array<FieldScreen,2> kMistbankFootScreens{{
	{"Mistbank.FieldScreen.WestFoot",-26.8f,-16.80f},
	{"Mistbank.FieldScreen.EastFoot",28.2f,-15.80f},
}};
inline constexpr std::size_t kMaxFieldScreens=kFieldScreens.size()+kHighridgeFootScreens.size();
inline constexpr std::size_t FieldScreenCount(bool highridge) {
	return highridge ? kMaxFieldScreens : kFieldScreens.size();
}
inline constexpr const FieldScreen& FieldScreenSite(std::size_t slot) {
	return slot<kFieldScreens.size() ? kFieldScreens[slot] : kHighridgeFootScreens[slot-kFieldScreens.size()];
}
inline constexpr std::size_t FieldScreenCount(IsekaiSiegeTestMaps::Map map) {
	return FieldScreenCount(map!=IsekaiSiegeTestMaps::Map::Original);
}
inline constexpr const FieldScreen& FieldScreenSite(std::size_t slot,IsekaiSiegeTestMaps::Map map) {
	return map==IsekaiSiegeTestMaps::Map::City && slot>=kFieldScreens.size() ?
		kMistbankFootScreens[slot-kFieldScreens.size()] : FieldScreenSite(slot);
}
inline constexpr float kFieldScreenWidthMeters=2.60f;
inline constexpr float kFieldScreenHeightMeters=2.14f;
inline constexpr float kFieldScreenShoulderMeters=1.72f;
inline constexpr float kFieldScreenFaceDepthMeters=.14f;
inline constexpr float kFieldScreenRearFootMeters=.93f;
inline constexpr float kFieldScreenFootSinkMeters=.035f;

inline Point FieldScreenBase(const FieldScreen& screen) {
	return {screen.x,SampleTerrainTriangle(screen.x,screen.z),screen.z};
}
inline Bounds FieldScreenAt(Point base,Bounds local) {
	return {{local.lower.x+base.x,local.lower.y+base.y,local.lower.z+base.z},
		{local.upper.x+base.x,local.upper.y+base.y,local.upper.z+base.z}};
}
inline constexpr float FieldScreenColumnX(unsigned edge) {
	return kFieldScreenWidthMeters*(static_cast<float>(edge)*.10f-.50f);
}
inline constexpr float FieldScreenColumnHeight(unsigned column) {
	return column>=2u && column<8u ? kFieldScreenHeightMeters : kFieldScreenShoulderMeters;
}

template<class Emit>
void ForEachFieldScreenSolid(const FieldScreen& screen,Emit&& emit) {
	const auto base=FieldScreenBase(screen);
	constexpr float face=kFieldScreenFaceDepthMeters*.5f;
	for (unsigned n=0;n<3;++n) {
		constexpr unsigned edges[]{0,2,8,10};
		emit(true,n,FieldScreenAt(base,{{FieldScreenColumnX(edges[n]),-kFieldScreenFootSinkMeters,-face},
			{FieldScreenColumnX(edges[n+1]),FieldScreenColumnHeight(edges[n]),face}}));
	}
	for (unsigned n=0;n<2;++n) {
		const float edge=n==0 ? -.99f : .99f;
		emit(false,n,FieldScreenAt(base,{{edge-.11f,-kFieldScreenFootSinkMeters,-kFieldScreenRearFootMeters},
			{edge+.11f,.16f,.07f}}));
	}
}

// Only the apron guide uses this conservative footprint. Physics uses the
// actual panel bands and the two separated feet; no phantom envelope is cast.
inline Bounds FieldScreenFootprint(const FieldScreen& screen) {
	return FieldScreenAt(FieldScreenBase(screen),{{FieldScreenColumnX(0),-kFieldScreenFootSinkMeters,-kFieldScreenRearFootMeters},
		{FieldScreenColumnX(10),kFieldScreenHeightMeters,kFieldScreenFaceDepthMeters*.5f}});
}

inline Point FieldScreenShelter(const FieldScreen& screen) {
	const float z=screen.z-1.35f;
	return {screen.x,SampleTerrainTriangle(screen.x,z),z};
}

// Optional observation only: pick an already flying virtual arrow that can
// reach an exposed actor and then the face. This does not authorize damage or
// report interception; the ordinary projectile sweep owns the first impact.
struct FieldScreenFlightEstimate { float secondsToActor,secondsToBoard; Point throughActor,throughBoard; };
inline bool ForecastFieldScreenFlight(Point base,Point feet,Point from,Point velocity,float gravity,
	FieldScreenFlightEstimate& result) {
	const auto finite=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (!finite(base) || !finite(feet) || !finite(from) || !finite(velocity) || !std::isfinite(gravity) ||
		!(velocity.z < -1.f) || !(gravity>=0.f) ||
		std::fabs(feet.x-base.x)>.39f || feet.z<base.z+.65f || feet.z>base.z+1.60f) return false;
	const float z=base.z+kFieldScreenFaceDepthMeters*.5f;
	const float t=(feet.z-from.z)/velocity.z, after=(z-from.z)/velocity.z;
	if (!(t>=.53f && t<=1.32f && after>t && after-t<.22f)) return false;
	const auto at=[&](float sec,float plane) {
		return Point{from.x+velocity.x*sec,from.y+velocity.y*sec-.5f*gravity*sec*sec,plane};
	};
	const auto actor=at(t,feet.z), panel=at(after,z);
	if (std::fabs(actor.x-feet.x)>.40f || !(actor.y>feet.y+.54f && actor.y<feet.y+1.82f) ||
		std::fabs(panel.x-base.x)>.68f || !(panel.y>base.y+.24f && panel.y<base.y+kFieldScreenHeightMeters-.21f))
		return false;
	result={t,after,actor,panel};
	return true;
}

struct FieldScreenShot { Point from,to; bool panel; };
inline std::array<FieldScreenShot,3> FieldScreenShotWitness(const FieldScreen& screen) {
	const auto base=FieldScreenBase(screen);
	const auto at=[&](float x,float y,float z) { return Point{base.x+x,base.y+y,base.z+z}; };
	return {{
		{at(0,1.92f,1.65f),at(0,1.10f,-1.35f),true},
		{at(2.40f,1.10f,-1.35f),at(0,1.10f,-1.35f),false},
		{at(0,2.48f,1.65f),at(0,2.38f,-1.35f),false},
	}};
}

inline std::array<Point,2> FieldScreenBypass(const FieldScreen& screen,int side) {
	const float x=screen.x+static_cast<float>(side)*(kFieldScreenWidthMeters*.5f+.62f);
	const float rear=screen.z-1.48f,front=screen.z+1.10f;
	return {{{x,SampleTerrainTriangle(x,rear),rear},{x,SampleTerrainTriangle(x,front),front}}};
}
}
