#pragma once

#include "IsekaiCastleBattleRules.h"

#include <cmath>
#include <cstddef>
#include <limits>

namespace IsekaiCastleBattle {

// Roster-local choice of a nearby opponent before giving up a specific
// scripted post. Native cover, ordinary combat and actual hits stay separate.
class FrontContact {
public:
	static constexpr std::size_t None=kRosterSize;
	static constexpr float kKeepValidContact=(std::numeric_limits<float>::infinity)();

	template<class Score, class Clear>
	void Refresh(std::size_t first,std::size_t last,Score score,Clear clear,float preferContactWithin=kKeepValidContact) {
		const auto old=opponent_;
		opponent_=None;
		if (first>=last || last>None) return;
		const float oldScore=old>=first && old<last ? score(old) : kKeepValidContact;
		const bool oldClear=Eligible(oldScore) && clear(old);
		if (oldClear && oldScore<=preferContactWithin) {
			opponent_=old;
			return;
		}
		std::size_t closest=None, alternate=None;
		float best=kKeepValidContact;
		std::size_t order=None;
		for (std::size_t i=first;i<last;++i) {
			if (i==old) continue; // Already tested, or not a valid target this time.
			const float cost=score(i);
			// Keep a clear old contact for ordinary duty. Only a candidate in
			// the urgent band may take over, and still needs real clearance.
			if (!Eligible(cost) || (oldClear && cost>preferContactWithin)) continue;
			if (cost<best) { closest=i; best=cost; }
			const auto rank=(i+None-cursor_)%None;
			if (rank<order) { alternate=i; order=rank; }
		}
		if (alternate!=None) cursor_=(alternate+1)%None;
		if (closest!=None && clear(closest)) opponent_=closest;
		else if (alternate!=None && alternate!=closest && clear(alternate)) opponent_=alternate;
		else if (oldClear) opponent_=old;
	}

	// The short tactics refresh owns the cover sample; live actor, floor and
	// separation are checked on every use in case the sampled target moved/died.
	template<class Score>
	std::size_t Current(Score score) const {
		return opponent_<None && Eligible(score(opponent_)) ? opponent_ : None;
	}

private:
	static bool Eligible(float cost) { return cost>=0.f && std::isfinite(cost); }
	std::size_t opponent_=None, cursor_=0;
};

} // namespace IsekaiCastleBattle
