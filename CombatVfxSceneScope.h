#pragma once

#include "GameplayEventDomain.h"

struct CombatVfxSceneScope {
	std::uint64_t worldEpoch = 0;
	std::uint64_t cloudbreakVisit = 0;

	constexpr bool operator==(const CombatVfxSceneScope& other) const {
		return worldEpoch == other.worldEpoch && cloudbreakVisit == other.cloudbreakVisit;
	}
};

constexpr bool CombatVfxEventIsVisible(CombatVfxSceneScope scene, EcsGameplayEventDomain domain,
	std::uint64_t eventVisit) {
	if (domain == EcsGameplayEventDomain::CloudbreakPractice) {
		return eventVisit != 0 && eventVisit == scene.cloudbreakVisit;
	}
	return scene.cloudbreakVisit == 0;
}

// Visits change the visible owner but not the world history cursor. Advance
// even on an ignored event, so re-entry cannot replay it on the next frame.
class CombatVfxHistoryCursor {
public:
	constexpr void RebindWorld(std::uint64_t worldEpoch) {
		if (worldEpoch == worldEpoch_) return;
		worldEpoch_ = worldEpoch;
		sequence_ = 0;
	}
	constexpr std::uint64_t Sequence() const { return sequence_; }
	constexpr bool Consume(CombatVfxSceneScope scene, std::uint64_t sequence,
		EcsGameplayEventDomain domain, std::uint64_t eventVisit) {
		if (scene.worldEpoch != worldEpoch_ || sequence <= sequence_) return false;
		sequence_ = sequence;
		return CombatVfxEventIsVisible(scene,domain,eventVisit);
	}

private:
	std::uint64_t worldEpoch_ = 0;
	std::uint64_t sequence_ = 0;
};
