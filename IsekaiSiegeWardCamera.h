#pragma once

#include "IsekaiSiegeTestMapId.h"

#include <optional>

namespace isekai::camera {

inline constexpr bool UsesSiegeWardCamera(IsekaiSiegeTestMaps::Map map) {
	return map==IsekaiSiegeTestMaps::Map::Castle || map==IsekaiSiegeTestMaps::Map::City;
}

// Per mounted visit, not a setting on the saved player. Keep the campaign
// rig's policy and force a new obstruction sample at both scene transitions.
struct SiegeWardCameraScope {
	template<class Rig>
	void Begin(IsekaiSiegeTestMaps::Map map,Rig& rig) {
		if (previous_.has_value() || !UsesSiegeWardCamera(map)) return;
		previous_=rig.collisionRecoverWithinClearSpan;
		rig.collisionRecoverWithinClearSpan=true;
		rig.collisionDistanceInitialized=false;
	}
	template<class Rig>
	void Restore(Rig& rig) const {
		if (!previous_.has_value()) return;
		rig.collisionRecoverWithinClearSpan=*previous_;
		rig.collisionDistanceInitialized=false;
	}
private:
	std::optional<bool> previous_;
};

template<class Rig>
bool AllowSiegeFollowedActorNearCoverage(IsekaiSiegeTestMaps::Map map,const Rig& rig) {
	return UsesSiegeWardCamera(map) && rig.collisionRecoverWithinClearSpan && rig.collisionDistanceInitialized &&
		(rig.collisionWasBlocked || rig.collisionResolvedDistance+.001f<rig.collisionAvailableDistance);
}

} // namespace isekai::camera
