#pragma once

#include "EcsWorld.h"

namespace isekai::character::compactarms {
using Action = EcsCombatActionId;
constexpr Family ActionFamily(Action action) {
    if (action == Action::CrossbowLoad || action == Action::CrossbowFire) return Family::Crossbow;
    return action == Action::FocusSpark ? Family::Focus : Family::None;
}
constexpr Action Select(Family family, bool secondary) {
    if (family == Family::Crossbow) return secondary ? Action::CrossbowLoad : Action::CrossbowFire;
    return family == Family::Focus && !secondary ? Action::FocusSpark : Action::None;
}
struct Timing { const char* name; float duration, commit, active, cancel, damage, push, stun, stamina, walking; };
constexpr Timing Describe(Action action) {
    switch (action) {
    case Action::CrossbowLoad: return {"CrossbowLoad", 1.22f,.86f,.04f,1.22f,0.f,0.f,0.f,8.f,0.f};
    case Action::CrossbowFire: return {"CrossbowFire", .58f,.15f,.04f,.46f,23.f,.60f,.21f,5.f,.38f};
    case Action::FocusSpark: return {"FocusSpark", .48f,.15f,.04f,.39f,13.f,.20f,.14f,7.f,.64f};
    default: return {};
    }
}
}
