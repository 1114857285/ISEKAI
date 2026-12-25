#pragma once

#include "IsekaiSiegeTestMapId.h"

#include <cmath>

namespace IsekaiCastleBattle {

enum class GateOpeningResult { NoChange, Opened, Blocked };

// Real-scale fields share visit-owned dynamic works near the gate and west
// breach. The old staged drill keeps its original no-recovery behavior.
inline constexpr bool SupportsPassageWorkRecovery(IsekaiSiegeTestMaps::Map map) {
	using M=IsekaiSiegeTestMaps::Map;
	return map==M::Castle || map==M::City;
}

// A recorded work can disappear, or remain as scenery after its signed
// destruction. A disabled collider on an otherwise live work is not proof.
inline constexpr bool GateBlockerRetired(bool recorded,bool entityAlive,bool solid,bool destroyed) {
	return recorded && (!entityAlive || (destroyed && !solid));
}

// Only a synchronous publish -> native measure -> keep or restore operation
// may remove the closed slab. No motor or game simulation runs in Publish.
class GatePublication {
public:
	bool ClosedSlab() const { return phase_==Phase::Locked || phase_==Phase::Blocked; }
	bool Open() const { return phase_==Phase::Open; }
	bool Failed() const { return phase_==Phase::Blocked; }

	template<class Publish,class Measure>
	GateOpeningResult TryOpen(float curveProgress,bool signedDestruction,bool queriesAvailable,
		Publish publish,Measure measure,bool mayRecheck=false) {
		if ((phase_!=Phase::Locked && !(phase_==Phase::Blocked && mayRecheck)) || !signedDestruction || !queriesAvailable ||
			!std::isfinite(curveProgress) || curveProgress!=1.f) return GateOpeningResult::NoChange;
		phase_=Phase::Candidate;
		publish();
		if (measure()) {
			phase_=Phase::Open;
			return GateOpeningResult::Opened;
		}
		phase_=Phase::Blocked;
		publish();
		return GateOpeningResult::Blocked;
	}

private:
	enum class Phase { Locked, Candidate, Open, Blocked };
	Phase phase_=Phase::Locked;
};

} // namespace IsekaiCastleBattle
