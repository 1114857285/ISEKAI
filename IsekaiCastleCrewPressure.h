#pragma once

#include <algorithm>
#include <cmath>

namespace IsekaiCastleBattle {

// Game-only work priority. It produces no combat hit or navigation order.
inline bool InCrewThreatRange(float dx,float dy,float dz) {
	return std::isfinite(dy) && std::fabs(dy)<=.64f && dx*dx+dz*dz<=2.65f*2.65f;
}

struct CrewPressureWindow {
	float nextSample=0.f, combatRemaining=0.f;
	bool Active() const { return combatRemaining>0.f; }

	template<class ConfirmHostile>
	bool Tick(float dt,ConfirmHostile&& confirm) {
		if (!std::isfinite(dt) || dt<=0.f) return Active();
		dt=(std::min)(dt,.10f);
		combatRemaining=(std::max)(0.f,combatRemaining-dt);
		nextSample-=dt;
		if (nextSample<=0.f) {
			nextSample=.12f;
			if (confirm()) combatRemaining=.58f;
		}
		return Active();
	}
};
}
