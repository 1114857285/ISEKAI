#pragma once

#include <algorithm>
#include <cmath>

namespace isekai::camera {

struct BoomRecovery {
	float distance;
	float holdSeconds;
};

// The caller has already swept the full boom and subtracted skin. A hit at
// the full requested arm need not be a hit on the arm we are actually using.
// Never interpolate through a new obstruction; only interpolate outward
// within the current proven-safe segment.
inline BoomRecovery RecoverToSweptLimit(BoomRecovery state, float available,
	float holdOnRetraction, float damping, float dt) {
	if (available < state.distance) return {available, (std::max)(0.f,holdOnRetraction)};
	const float elapsed=(std::max)(0.f,dt);
	const float hold=(std::max)(0.f,state.holdSeconds);
	state.holdSeconds=(std::max)(0.f,hold-elapsed);
	const float recoveryTime=(std::max)(0.f,elapsed-hold);
	if (recoveryTime>0.f && available>state.distance) {
		const float alpha=damping>0.f ? 1.f-std::exp(-damping*recoveryTime) : 1.f;
		state.distance=(std::min)(available,state.distance+(available-state.distance)*alpha);
	}
	return state;
}

} // namespace isekai::camera
