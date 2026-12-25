#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace CombatScopedGroundBurst {

struct Permit {
	float radius=0.f;
	std::uint32_t maxTargets=0;
	explicit operator bool() const { return std::isfinite(radius) && radius>0.f && maxTargets!=0; }
};
inline constexpr float kDefenseBatteryRadius=2.50f;

// An authored battle may authorize splash only on the registered release's
// verified first ground contact. This does not authorize a new world hit.
inline constexpr Permit DefenseBatteryLanding(bool registeredDefenderRelease,bool verifiedFirstContact,bool groundSurface) {
	return registeredDefenderRelease && verifiedFirstContact && groundSurface ? Permit{kDefenseBatteryRadius,6u} : Permit{};
}

template<class Entity>
bool Contains(const Entity* actors,std::size_t count,Entity target) {
	if (!actors || !target.id || !target.generation) return false;
	for (std::size_t i=0;i<count;++i)
		if (actors[i].id==target.id && actors[i].generation==target.generation) return true;
	return false;
}

}
