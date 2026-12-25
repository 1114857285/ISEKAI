#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace IsekaiCastleBattle {

inline bool ConfirmedFallen(bool alive,float health) {
	return !alive && std::isfinite(health) && health<=0.f;
}

enum class FallenExitCue { WatchOnly, ReleaseFirst, HoldToWithdraw };

constexpr FallenExitCue ReadFallenExitCue(bool ownsInput,bool armed) {
	if (!ownsInput) return FallenExitCue::WatchOnly;
	return armed ? FallenExitCue::HoldToWithdraw : FallenExitCue::ReleaseFirst;
}

// New input context: release after falling, or after the window loses input.
// The same hold cannot both withdraw and confirm the debrief.
class FallenExitHold {
public:
	bool Advance(bool ownsInput,bool down,bool pressed,float dt,float holdSeconds) {
		if (!ownsInput) { *this={}; return false; }
		if (!armed_) { armed_=!down && !pressed; return false; }
		if (!down) { elapsed_=0.f; return false; }
		if (!std::isfinite(dt) || dt<=0.f || !std::isfinite(holdSeconds) || holdSeconds<=0.f) return false;
		elapsed_ += (std::min)(.10f,dt);
		return elapsed_>=holdSeconds-.001f;
	}
	bool Armed() const { return armed_; }
	float Seconds() const { return elapsed_; }
private:
	bool armed_=false;
	float elapsed_=0.f;
};

// Prefer a nearby survivor on the same level; an invalid sample is never a
// candidate. The owner still requires an alive/deployed allied roster member.
inline float FallenSpectatorScore(float dx,float dy,float dz) {
	const float score=dx*dx+6.f*dy*dy+dz*dz;
	return std::isfinite(score) ? score : (std::numeric_limits<float>::infinity)();
}
}
