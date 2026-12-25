#pragma once
#include "CharacterAdventurerDefinition.h"
#include <optional>

namespace isekai::character {
// Authored company composition, not a flag on every Bandit or Adventurer.
// An unassigned slot keeps that party's existing fighter (including its leader).
enum class FrontierCompany { None, SunmarketScouts, DuskwoodPoachers, Dawnseekers };

inline constexpr std::optional<FrontierRole> FrontierCompanySlot(FrontierCompany company, int slot) {
    switch (company) {
    case FrontierCompany::SunmarketScouts:
        if (slot == 1) return FrontierRole::Woodcutter;
        if (slot == 3) return FrontierRole::LevyBow;
        break;
    case FrontierCompany::DuskwoodPoachers:
        if (slot == 1 || slot == 3) return FrontierRole::LevyBow;
        if (slot == 2) return FrontierRole::Woodcutter;
        break;
    case FrontierCompany::Dawnseekers:
        if (slot == 0) return FrontierRole::AxeWarden;
        if (slot == 1) return FrontierRole::ReedPriest;
        if (slot == 2) return FrontierRole::FrostInvoker;
        break;
    default: break;
    }
    return std::nullopt;
}

inline bool ConfigureCompanyCombatant(GameplayVoxelActorDesc& actor, FrontierRole role, EcsCombatFaction faction) {
    if (!ConfigureFrontierCombatBody(actor, role, faction)) return false;
    // These named companies have no per-member growth record. Use the
    // movement ceiling only for adventurers, on either side. No HP/XP grant.
    if (FrontierKits[static_cast<size_t>(role)].adventurer)
        actor.adventurerMobilityLevel = kMobilityLevelCap;
    return true;
}
} // namespace isekai::character
