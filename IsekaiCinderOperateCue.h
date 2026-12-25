#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace IsekaiCinderOperateCue {

// The gesture is a read of the signed launcher clock. It neither schedules
// a projectile nor grants use to a nearby actor.
inline constexpr float kReleaseProgress=.75f;
inline constexpr float kFollowThroughSeconds=.34f;

inline std::optional<float> Progress(bool ownsCharge,bool ownsActualRelease,float remaining,
	float windup,float recovery) {
	if (!std::isfinite(remaining) || !std::isfinite(windup) || !std::isfinite(recovery) ||
		remaining<0.f || !(windup>0.f) || recovery<kFollowThroughSeconds) return {};
	if (ownsCharge && !ownsActualRelease && remaining>0.f && remaining<=windup) {
		// Even an extremely small remainder must stay on the pre-release take.
		return (std::min)(kReleaseProgress*(1.f-remaining/windup),
			std::nextafter(kReleaseProgress,0.f));
	}
	if (ownsCharge || !ownsActualRelease || remaining>recovery) return {};
	const float elapsed=recovery-remaining;
	if (!(elapsed<kFollowThroughSeconds)) return {};
	return kReleaseProgress+(1.f-kReleaseProgress)*elapsed/kFollowThroughSeconds;
}

inline bool FacesDevice(float yaw,float dx,float dz) {
	const float distance=std::hypot(dx,dz);
	return std::isfinite(yaw) && std::isfinite(distance) && distance>.001f &&
		(std::sin(yaw)*dx+std::cos(yaw)*dz)>=.50f*distance;
}

} // namespace IsekaiCinderOperateCue
