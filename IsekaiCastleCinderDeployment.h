#pragma once

#include "IsekaiCastleFixedStation.h"
#include "IsekaiCastleWorkMarch.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleMap {
inline constexpr WorkTrack kCinderTrack{.86f,-1.12f,1.02f};
inline constexpr float kCinderMarchMetersPerSecond=1.45f;

// Each map owns its campaign track, not a physics-query-derived route. Both
// current maps deliberately share these coordinates through the south apron.
using CinderRoute=SiegeTowRoute;
inline constexpr CinderRoute kHighridgeCinderRoute{
	kCinderTrackX,kCinderCampZ,kGateArc.origin.z,-63.f,-1.25f,-31.f,kCourtY};
inline constexpr CinderRoute kMistbankCinderRoute{
	kCinderTrackX,kCinderCampZ,kGateArc.origin.z,-63.f,-1.25f,-31.f,kCourtY};
inline constexpr const CinderRoute* CinderRouteFor(IsekaiSiegeTestMaps::Map map) {
	using IsekaiSiegeTestMaps::Map;
	return map==Map::Castle ? &kHighridgeCinderRoute : map==Map::City ? &kMistbankCinderRoute : nullptr;
}
static_assert(kHighridgeCinderRoute.Length()>0.f && kMistbankCinderRoute.Length()>0.f);

enum class CinderDeployment { OriginalPost, March, Ready };
inline constexpr bool CinderCanFire(CinderDeployment state) {
	return state==CinderDeployment::OriginalPost || state==CinderDeployment::Ready;
}
inline bool CinderAtDock(Point p,float pitch) {
	const auto o=kFixedCinderSite.body.origin;
	return std::fabs(p.x-o.x)<=.002f && p.z==o.z && std::fabs(p.y-o.y)<=.024f && std::fabs(pitch)<=.002f;
}
struct CinderAdvance {
	float meters;
	WorkTrackPose pose;
	CinderDeployment state;
};
inline std::optional<CinderAdvance> AdvanceCinder(const CinderRoute& route,CinderDeployment state,
	float meters,bool activeDevice,bool hasTowCrew,float dt) {
	if (state!=CinderDeployment::March) return {};
	const auto next=AdvanceSiegeTow(route,meters,kCinderMarchMetersPerSecond,activeDevice,hasTowCrew,dt);
	if (!next) return {};
	return CinderAdvance{next->meters,next->pose,next->arrived ? CinderDeployment::Ready : CinderDeployment::March};
}

// Authoring/export audit only: this may flag route geometry but is never
// called by the battle's device motor or admission.
template<class Grounded,class FirstSolid>
RamRouteCheck InspectCinderTrack(const CinderRoute& track,Grounded&& grounded,FirstSolid&& firstSolid) {
	RamRouteCheck status{};
	std::optional<WorkTrackPose> previous;
	constexpr float step=kFieldSpacing*.25f;
	for (float z=track.startZ;;z=(std::min)(z+step,track.dockZ)) {
		status.z=z;
		const auto pose=track.Pose(z-track.startZ);
		if (!std::isfinite(pose.feet.y) || (z==track.dockZ && !CinderAtDock(pose.feet,pose.pitch))) {
			status.failure=RamRouteFault::AuthoredPose;
			return status;
		}
		if (!grounded(pose)) { status.failure=RamRouteFault::Ground; return status; }
		++status.supported;
		if (previous && (status.owner=firstSolid(*previous,pose))) {
			status.failure=RamRouteFault::Solid;
			return status;
		}
		if (z==track.dockZ) return status;
		previous=pose;
	}
}
inline bool CinderTrackPassed(const RamRouteCheck& status) {
	return status.failure==RamRouteFault::None && status.z==kGateArc.origin.z && status.supported>1;
}
}
