#pragma once

#include <cstdint>

// User-facing dungeon rules, with ECS handles supplied by the authored host.
// These facts use the existing save fields; entity bindings are never saved.
namespace IsekaiOldRuins {
inline constexpr char ScoutEntity[] = "Isekai.OldRuins.Enemy.BanditScout";
inline constexpr char ChestEntity[] = "Isekai.OldRuins.Interact.SealedChest";
inline constexpr char SanctumGateEntity[] = "Isekai.OldRuins.Shortcut.SanctumSeal";
inline constexpr char ShortcutPortalEntity[] = "Isekai.Portal.OldRuinsShortcutToEntry";
// Keeps the capsule on the corridor side of the entrance's permanent solid
// grate. The interaction intentionally crosses it in one direction only.
inline constexpr float InnerGrateMinLocalX = 6.87f;

struct EntityIdentity {
    uint32_t id = 0;
    uint32_t generation = 0;
};
constexpr bool Matches(EntityIdentity registered, EntityIdentity eventTarget) {
    return registered.id != 0 && registered.id == eventTarget.id && registered.generation == eventTarget.generation;
}

struct Facts {
    bool accepted = false;
    bool scoutDefeated = false;
    bool chestOpened = false;
    bool relicReported = false;
};
enum class Chest { RequiresContract, GuardAlive, Open, AlreadyOpened };
constexpr bool HasEvidence(Facts facts) { return facts.chestOpened || facts.relicReported; }
constexpr Chest InspectChest(Facts facts) {
    if (HasEvidence(facts)) return Chest::AlreadyOpened;
    if (!facts.accepted) return Chest::RequiresContract;
    return facts.scoutDefeated ? Chest::Open : Chest::GuardAlive;
}
constexpr bool CanReport(Facts facts) { return facts.accepted && HasEvidence(facts) && !facts.relicReported; }
constexpr bool CanUseShortcut(Facts facts, bool playerInRuins, float localX) {
    return HasEvidence(facts) && playerInRuins && localX >= InnerGrateMinLocalX;
}
constexpr bool SanctumGateSolid(Facts facts) { return !HasEvidence(facts); }

// Old saves that omit the inventory field still get their legacy item
// migration. Explicit zero (researched/transferred) is not missing data.
constexpr uint32_t LoadRelicCount(Facts facts, bool recordedCount, uint32_t count) {
    return !recordedCount && facts.chestOpened && count == 0 ? 1u : count;
}
} // namespace IsekaiOldRuins
