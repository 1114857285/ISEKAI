#pragma once

#include <cmath>
#include <cstdint>

namespace CombatScopedProjectileOrder {
struct VisitStamp {
	std::uint64_t worldEpoch=0;
	std::uint64_t visit=0;
};
struct ReleaseStamp {
	VisitStamp owner{};
	std::uint64_t round=0;
	constexpr bool Scoped() const { return owner.worldEpoch || owner.visit || round; }
};

inline constexpr bool FlightBelongsToVisit(ReleaseStamp shot,VisitStamp active) {
	return !shot.Scoped() ||
		(shot.owner.worldEpoch && shot.owner.visit && shot.round &&
			shot.owner.worldEpoch==active.worldEpoch && shot.owner.visit==active.visit);
}

inline constexpr bool AuthorizesWorldCommit(ReleaseStamp shot,VisitStamp active,std::uint64_t approvedRound,
	bool publishedPhysics) {
	return publishedPhysics && shot.Scoped() && FlightBelongsToVisit(shot,active) && approvedRound==shot.round;
}

enum class Splash { Legacy, None, VisitOnly };
inline constexpr Splash SelectSplash(bool scopedContact,bool approvedBurst) {
	return !scopedContact ? Splash::Legacy : approvedBurst ? Splash::VisitOnly : Splash::None;
}

// The canonical, real world solid wins near ties. Scoped geometry may only
// contribute a closer sample inside this projectile's existing segment.
inline bool ExtraIsFirst(float extraMeters,float segmentMeters,bool nativeHit,float nativeMeters) {
	return std::isfinite(extraMeters) && std::isfinite(segmentMeters) && extraMeters>1.e-5f &&
		extraMeters<=segmentMeters && (!nativeHit || (std::isfinite(nativeMeters) && extraMeters+.002f<nativeMeters));
}
}
