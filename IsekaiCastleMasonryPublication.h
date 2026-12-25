#pragma once

#include "GameplayEventDomain.h"
#include "IsekaiCastleBattleRules.h"
#include "IsekaiCastleGateApproach.h"

#include <cmath>

namespace IsekaiCastleBreach {

struct MasonryHitEvidence {
	std::uint64_t sequence=0, visit=0, creation=0;
	EcsGameplayEventDomain domain=EcsGameplayEventDomain::Campaign;
	IsekaiCastleBattle::EntityRef target{};
	bool scopedContact=false, hasContact=false, hasDelta=false;
	float durabilityBefore=0, durabilityAfter=0, damage=0;
};

inline bool IsCurrentMasonryLethalHit(MasonryHitEvidence hit,std::uint64_t visit,std::uint64_t consumedSequence,
	IsekaiCastleBattle::EntityRef wall) {
	return visit && wall.Valid() && hit.sequence>consumedSequence && hit.visit==visit && hit.creation &&
		hit.domain==EcsGameplayEventDomain::CloudbreakPractice && hit.target==wall &&
		hit.scopedContact && hit.hasContact && hit.hasDelta &&
		std::isfinite(hit.durabilityBefore) && hit.durabilityBefore>0.f && hit.durabilityAfter==0.f &&
		hit.damage==hit.durabilityBefore; // native damage is the committed difference, not attempted damage
}

enum class MasonryOpening { NoChange, Opened, Blocked };

// Every negative probe must be attributable to the same hit. A missing
// support or multi-owner failure cannot arm a retry.
class MasonryProbeBlocker {
public:
	constexpr void Observe(bool passed,bool mayBeObstruction,std::uint64_t owner) {
		if (passed) return;
		if (!mayBeObstruction || !owner || (owner_ && owner_!=owner)) ambiguous_=true;
		else owner_=owner;
	}
	constexpr std::uint64_t SingleOwner() const { return ambiguous_ ? 0 : owner_; }
private:
	std::uint64_t owner_=0;
	bool ambiguous_=false;
};

struct MasonryRetryWork {
	IsekaiCastleBattle::EntityRef work{};
	std::uint64_t failedStep=0;
	bool wasInSweep=false;
	constexpr bool Pending() const { return work.Valid() && failedStep!=0; }
	constexpr bool Ready(std::uint64_t step,bool retired,bool queriesAvailable,
		IsekaiCastleMap::WorkSweepOccupancy current=IsekaiCastleMap::WorkSweepOccupancy::Unknown) const {
		return Pending() && step>failedStep && queriesAvailable &&
			(retired || IsekaiCastleMap::WorkLeftPassageSweeps(wasInSweep,current));
	}
};

// A native probe identifies only an owner key; that key is not an entity
// reference until the current visit's work registry supplies its generation.
inline constexpr MasonryRetryWork ObserveMasonryWorkFailure(std::uint64_t owner,
	IsekaiCastleBattle::EntityRef liveWork,std::uint64_t step,IsekaiCastleMap::WorkSweepOccupancy occupancy) {
	if (!owner || !liveWork.Valid() || liveWork.id!=owner || !step) return {};
	return {liveWork,step,occupancy==IsekaiCastleMap::WorkSweepOccupancy::InSweep};
}

// The supplied native inspector restores the old shape on a negative result;
// publish again before returning to simulation. Without a signed hit there
// is no candidate to publish, just a terminal explanation for this visit.
template<class Claim,class Publish,class Verify,class Reject>
MasonryOpening ResolveMasonryOpening(bool pending,Claim claim,Publish publish,Verify verify,Reject reject) {
	if (!pending) return MasonryOpening::NoChange;
	if (!claim()) {
		reject();
		return MasonryOpening::Blocked;
	}
	publish();
	if (verify()) return MasonryOpening::Opened;
	publish();
	return MasonryOpening::Blocked;
}
}
