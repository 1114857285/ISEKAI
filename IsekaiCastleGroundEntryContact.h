#pragma once

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleFrontContact.h"

#include <cstdint>

namespace IsekaiCastleBattle {

// This is intent selection, not damage permission. A blocked old contact
// may trigger one immediate replacement scan; an empty doorway has its own
// short retry budget, independent of the outer formation/ladder scheduler.
class GroundEntryContactScan {
public:
	static constexpr float EmptyRetrySeconds=.12f;
	static constexpr std::size_t None=FrontContact::None;

	template<class Score,class Clear>
	std::size_t Select(std::uint64_t step,float dt,IsekaiCastleMap::CourtFront front,bool finishingExit,bool verifiedOpen,
		std::size_t first,std::size_t last,Score score,Clear clear) {
		if (!verifiedOpen || !step || !std::isfinite(dt) || !(dt>0.f) || first>=last || last>None) { *this={}; return None; }
		if (step==lastStep_) return None; // don't duplicate the probe within a single physics step
		if (!lastStep_ || step-lastStep_!=1 || front!=front_ || finishingExit!=finishingExit_) {
			*this={};
			front_=front;
			finishingExit_=finishingExit;
		}
		lastStep_=step;
		retry_-=dt;
		const auto current=contact_.Current(score);
		if (current!=None && clear(current)) { offered_=true; return current; }
		const bool lost=offered_;
		offered_=false;
		if (!lost && retry_>0.f) return None;
		retry_=EmptyRetrySeconds;
		// If the old candidate's ray failed above, don't fire it twice.
		// FrontContact tests one closest and one rotating candidate instead.
		contact_.Refresh(first,last,score,[&](std::size_t i) { return i!=current && clear(i); });
		const auto replacement=contact_.Current(score);
		offered_=replacement!=None;
		return replacement;
	}

private:
	FrontContact contact_{};
	IsekaiCastleMap::CourtFront front_=IsekaiCastleMap::CourtFront::Gate;
	std::uint64_t lastStep_=0;
	float retry_=0.f;
	bool finishingExit_=false,offered_=false;
};

} // namespace IsekaiCastleBattle
