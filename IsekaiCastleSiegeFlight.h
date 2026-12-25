#pragma once

#include "IsekaiCastleMapLayout.h"

namespace IsekaiCastleMap {

enum class SiegeFlightKind { Cinder, Bolt };
inline constexpr Point kBoltBatteryOrigin{7.82f,kWallWalkY,-1.78f};
// Tall fixed parapet stand. Authoring, base art, aiming and physical
// footprint all share the lift; neither the parapet nor the operator moves up.
inline constexpr float kBoltStandLift=.62f;
inline constexpr Point kBoltBatteryCenter{0,.64f+kBoltStandLift*.5f,0}, kBoltBatteryHalf{1.136f,.64f+kBoltStandLift*.5f,.72f};
inline constexpr float SiegeMuzzleHeight(SiegeFlightKind kind) { return kind==SiegeFlightKind::Cinder ? 1.90f : 1.60f+kBoltStandLift; }

struct SiegeFlight {
	Point origin, velocity;
	float seconds, gravity;
	unsigned previewSegments;

	constexpr Point At(float time) const {
		return {origin.x+velocity.x*time,origin.y+velocity.y*time-.5f*gravity*time*time,origin.z+velocity.z*time};
	}
};

// Shared by AI's read-only trajectory check and the normal native projectile
// launch. The ECS flight step still owns hits, obstruction, and damage.
inline constexpr SiegeFlight BuildSiegeFlight(SiegeFlightKind kind, Point origin, Point aim) {
	const bool arc=kind==SiegeFlightKind::Cinder;
	const float time=arc ? 1.38f : .78f;
	const float crown=arc ? 5.f : 0.f;
	return {origin,{(aim.x-origin.x)/time,(aim.y-origin.y+4.f*crown)/time,(aim.z-origin.z)/time},
		time,8.f*crown/(time*time),arc ? 24u : 1u};
}

template<class FirstSolid,class Match>
bool SiegeFlightMatchesFirstSolid(const SiegeFlight& flight,FirstSolid&& firstSolid,Match&& match) {
	auto from=flight.origin;
	for (unsigned i=1;i<=flight.previewSegments;++i) {
		const auto to=flight.At(flight.seconds*static_cast<float>(i)/static_cast<float>(flight.previewSegments));
		if (const auto contact=firstSolid(from,to)) return match(contact);
		from=to;
	}
	return false;
}

template<class FirstSolid>
bool SiegeFlightSeesTarget(const SiegeFlight& flight, std::uint64_t expected, FirstSolid&& firstSolid) {
	return expected!=0 && SiegeFlightMatchesFirstSolid(flight,firstSolid,
		[expected](std::uint64_t owner) { return owner==expected; });
}
}
