#pragma once

#include "IsekaiCastleLadderApproach.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace IsekaiCastleMap {

// A walking turn is not a TraversalLink ticket. This scheduler can only
// hand out local approach orders; actual riders remain owned by the link.
template<std::size_t ActorCount>
class LadderApproachTurns {
public:
	static constexpr auto None=LadderHeadPlanner::None;
	static constexpr float AdvanceMeters=.20f, StallSeconds=1.40f, YieldSeconds=1.65f;

	std::size_t Head(std::size_t channel) const { return turns_[channel].actor; }
	unsigned StalledHandoffs() const { return stalledHandoffs_; }
	unsigned UnreachableHandoffs() const { return unreachableHandoffs_; }

	// Only the current walking head may release its own turn. The next
	// assignment will check live reachability again, so no cooldown is needed.
	bool ReleaseUnreachable(std::size_t channel,std::size_t actor) {
		if (channel>=turns_.size() || actor>=ActorCount || Head(channel)!=actor) return false;
		turns_[channel]={};
		++unreachableHandoffs_;
		return true;
	}

	template<class Inspect>
	bool Advance(float dt,const std::array<bool,2>& ready,Inspect inspect) {
		if (!std::isfinite(dt) || dt<=0.f) return false;
		clock_+=dt;
		bool changed=false;
		for (std::size_t c=0;c<turns_.size();++c) {
			auto& turn=turns_[c];
			if (turn.actor==None) continue;
			const auto feet=ready[c] ? inspect(turn.actor) : std::nullopt;
			if (!feet || !FiniteXZ(*feet)) {
				turn={}; changed=true;
				continue;
			}
			if (turn.heldAtStandby) {
				// Require a fresh grounded arrival sample for each interval.
				turn.heldAtStandby=false;
				turn.still=turn.progress=0.f;
				continue;
			}
			turn.still+=dt;
			if (turn.aim) {
				const float step=turn.remaining-Distance(*feet,*turn.aim);
				turn.progress=(std::max)(-AdvanceMeters,turn.progress+step);
				turn.aim.reset();
			}
			if (turn.progress>=AdvanceMeters) turn.still=turn.progress=0.f;
			if (turn.still<StallSeconds) continue;
			// Yield only a walking order. The actor must be eligible again
			// after this interval; no new actor or seat is fabricated.
			retryAt_[turn.actor]=clock_+YieldSeconds;
			turn={}; changed=true;
			++stalledHandoffs_;
		}
		return changed;
	}

	template<class Score>
	void Fill(const std::array<bool,2>& ready,Score score) {
		const std::array vacant{ready[0] && Head(0)==None,ready[1] && Head(1)==None};
		if (!vacant[0] && !vacant[1]) return;
		LadderHeadPlanner match(vacant);
		for (std::size_t i=0;i<ActorCount;++i) {
			if (i==Head(0) || i==Head(1) || retryAt_[i]>clock_) continue;
			if (const auto distance=score(i)) match.Consider(i,*distance);
		}
		const auto assigned=match.Assign();
		for (std::size_t c=0;c<assigned.size();++c)
			if (assigned[c]!=None) turns_[c].actor=assigned[c];
	}

	void RecordWalkingIntent(std::size_t channel,Point feet,Point aim) {
		auto& turn=turns_[channel];
		if (turn.actor==None || !FiniteXZ(feet) || !FiniteXZ(aim)) return;
		turn.aim=aim;
		turn.remaining=Distance(feet,aim);
	}
	bool RecordStandby(std::size_t channel,std::size_t actor) {
		if (channel>=turns_.size() || actor>=ActorCount || Head(channel)!=actor) return false;
		auto& turn=turns_[channel];
		turn.aim.reset();
		turn.heldAtStandby=true;
		return true;
	}

	void Finish(std::size_t channel) { turns_[channel]={}; }

private:
	struct Turn {
		std::size_t actor=None;
		std::optional<Point> aim;
		float still=0.f,progress=0.f,remaining=0.f;
		bool heldAtStandby=false;
	};
	static bool FiniteXZ(Point p) { return std::isfinite(p.x) && std::isfinite(p.z); }
	static float Distance(Point a,Point b) {
		const float dx=a.x-b.x,dz=a.z-b.z;
		return std::sqrt(dx*dx+dz*dz);
	}
	std::array<Turn,2> turns_{};
	std::array<double,ActorCount> retryAt_{};
	double clock_=0.0;
	unsigned stalledHandoffs_=0,unreachableHandoffs_=0;
};

} // namespace IsekaiCastleMap
