#pragma once

#include "GameplayEventDomain.h"

enum class SurfaceMarkDestination { Regular, Cloudbreak, Discard };

// Match emission ownership before resolving any actor or applying a stain.
// A late event from a previous visit must not follow a reused numeric entity.
constexpr SurfaceMarkDestination ResolveSurfaceMarkDestination(EcsGameplayEventDomain domain,
	std::uint64_t eventVisit, std::uint64_t activeCloudbreakVisit) {
	if (domain != EcsGameplayEventDomain::CloudbreakPractice) return SurfaceMarkDestination::Regular;
	return eventVisit != 0 && eventVisit == activeCloudbreakVisit
		? SurfaceMarkDestination::Cloudbreak : SurfaceMarkDestination::Discard;
}

struct SurfaceMarkHistoryCursors {
	std::uint64_t epoch = 0, blood = 0, presentation = 0;

	constexpr bool Rebind(std::uint64_t newEpoch) {
		if (epoch == newEpoch) return false;
		epoch = newEpoch;
		blood = presentation = 0;
		return true;
	}
};
