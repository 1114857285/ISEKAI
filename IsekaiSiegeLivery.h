#pragma once

#include "IsekaiSiegeRound.h"

namespace IsekaiSiegeLivery {

// Presentation only. A side remains the same when human control or combat
// faction flips; a crew member keeps their uniform when reassigned to fight.
enum class Uniform : std::uint8_t { None, Attacker, AttackerCrew, Defender, DefenderCrew };

inline constexpr Uniform ForSlot(IsekaiSiege::Side side,bool crew,bool human,bool enabled) {
	if (!enabled || human) return Uniform::None;
	switch (side) {
	case IsekaiSiege::Side::Attackers: return crew ? Uniform::AttackerCrew : Uniform::Attacker;
	case IsekaiSiege::Side::Defenders: return crew ? Uniform::DefenderCrew : Uniform::Defender;
	default: return Uniform::None;
	}
}

// The same existing cloth, sleeve, and shield channels are present on every
// distance representation. No profession changes or extra body parts.
template<class Palette>
bool Apply(Uniform uniform,Palette& palette) {
	const bool attack=uniform==Uniform::Attacker || uniform==Uniform::AttackerCrew;
	const bool defend=uniform==Uniform::Defender || uniform==Uniform::DefenderCrew;
	if (!attack && !defend) return false;
	if (attack) {
		palette.tunic={.72f,.40f,.16f,1.f};
		palette.sleeve={.57f,.29f,.14f,1.f};
		palette.shield={.72f,.40f,.16f,1.f};
	} else {
		palette.tunic={.16f,.25f,.53f,1.f};
		palette.sleeve={.13f,.20f,.38f,1.f};
		palette.shield={.16f,.25f,.53f,1.f};
	}
	if (uniform==Uniform::AttackerCrew || uniform==Uniform::DefenderCrew)
		palette.sleeve={.77f,.70f,.53f,1.f}; // pale work sleeves; keep the actual team's outer cloth
	return true;
}
}
