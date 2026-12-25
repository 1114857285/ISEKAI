#pragma once

#include "EcsWorld.h"
#include "CharacterCloseArms.h"

namespace isekai::character::closearms {
constexpr Move FromAction(EcsCombatActionId id) noexcept {
    switch (id) {
    case EcsCombatActionId::FreeCut: return Move::FreeCut;
    case EcsCombatActionId::FreePoint: return Move::FreePoint;
    case EcsCombatActionId::KnifePoint: return Move::KnifePoint;
    case EcsCombatActionId::KnifeRepeat: return Move::KnifeRepeat;
    case EcsCombatActionId::KnifeOffBeat: return Move::KnifeOffBeat;
    case EcsCombatActionId::AxeShort: return Move::AxeShort;
    case EcsCombatActionId::AxeLong: return Move::AxeLong;
    default: return Move::None;
    }
}
constexpr EcsCombatActionId ToAction(Move move) noexcept {
    switch (move) {
    case Move::FreeCut: return EcsCombatActionId::FreeCut;
    case Move::FreePoint: return EcsCombatActionId::FreePoint;
    case Move::KnifePoint: return EcsCombatActionId::KnifePoint;
    case Move::KnifeRepeat: return EcsCombatActionId::KnifeRepeat;
    case Move::KnifeOffBeat: return EcsCombatActionId::KnifeOffBeat;
    case Move::AxeShort: return EcsCombatActionId::AxeShort;
    case Move::AxeLong: return EcsCombatActionId::AxeLong;
    default: return EcsCombatActionId::None;
    }
}
}
