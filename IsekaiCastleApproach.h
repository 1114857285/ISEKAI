#pragma once

#include "IsekaiCastleBattleRules.h"

#include <array>

namespace IsekaiCastleBattle {
enum class Approach { WestLadder, EastLadder, Gate, Rubble };

// A ladder may be staged without being climbable. The caller must queue
// outside until its link opens. Gate/rubble require an open native route.
struct Approaches {
	std::array<bool,2> ladderGear{};
	bool gateOpen = false;
	bool rubbleOpen = false;
};

constexpr Approach SelectApproach(const Slot& actor, Approaches available) {
	const bool west = available.ladderGear[0], east = available.ladderGear[1];
	if (actor.zone == Zone::West) {
		// Give the western split a ground approach without abandoning its
		// ready ladder. If its ladder is lost, the whole flank can reroute.
		if (available.rubbleOpen && (!west || actor.formationIndex % 2 == 0)) return Approach::Rubble;
		if (west) return Approach::WestLadder;
		if (available.gateOpen) return Approach::Gate;
		if (east) return Approach::EastLadder;
	}
	if (actor.zone == Zone::East) {
		if (east) return Approach::EastLadder;
		if (available.gateOpen) return Approach::Gate;
		if (available.rubbleOpen) return Approach::Rubble;
		if (west) return Approach::WestLadder;
	}
	if (available.gateOpen) return Approach::Gate;
	if (available.rubbleOpen) return Approach::Rubble;
	if (actor.formationIndex >= 12) {
		if (west && (!east || actor.formationIndex%2 == 0)) return Approach::WestLadder;
		if (east) return Approach::EastLadder;
	}
	return Approach::Gate; // marshal outside if no physical route is open
}
}
