#pragma once

#include "EcsWorld.h"
#include "CharacterHeavyArms.h"

namespace isekai::character::heavyarms {
constexpr Move FromAction(EcsCombatActionId action) noexcept {
    if (action < EcsCombatActionId::SwordReturn || action > EcsCombatActionId::MaulDrop) return Move::None;
    return static_cast<Move>(static_cast<unsigned>(action) -
        static_cast<unsigned>(EcsCombatActionId::SwordReturn) + 1);
}
constexpr EcsCombatActionId ToAction(Move move) noexcept {
    if (move == Move::None || move > Move::MaulDrop) return EcsCombatActionId::None;
    return static_cast<EcsCombatActionId>(static_cast<unsigned>(EcsCombatActionId::SwordReturn) +
        static_cast<unsigned>(move) - 1);
}
constexpr bool IsAction(EcsCombatActionId action) noexcept { return FromAction(action) != Move::None; }
static_assert(ToAction(Move::MaulDrop)==EcsCombatActionId::MaulDrop);
static_assert(FromAction(EcsCombatActionId::AxeLong)==Move::None);
}
