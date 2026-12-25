#pragma once

#include "CharacterActionModule.h"
#include <optional>

namespace isekai::character {

struct CharacterVitals {
    EcsCombatFaction faction;
    float health, maxHealth, stamina, maxStamina;
    bool alive;
    bool IsLiving() const { return alive && health > 0.0f; }
};

// A non-owning capability view, not another simulated object. The owner world
// must outlive every use; its Clear() invalidates all previously bound views.
// Simulation thread only. Do not persist this in a save or send it across worlds.
class CharacterBase final {
public:
    [[nodiscard]] static CharacterBase Bind(EcsWorld& owningWorld, EcsEntity entity) {
        return CharacterBase(owningWorld, entity);
    }
    [[nodiscard]] bool Valid() const {
        return epoch_ == world_->GetWorldLifetimeEpoch() && world_->IsAlive(entity_);
    }
    [[nodiscard]] bool SameInstance(const CharacterBase& other) const {
        return world_ == other.world_ && epoch_ == other.epoch_ &&
            entity_.id == other.entity_.id && entity_.generation == other.entity_.generation;
    }
    [[nodiscard]] std::optional<CharacterVitals> ReadVitals() const {
        if (!Valid()) return std::nullopt;
        const auto* stats = world_->GetCombatStats(entity_);
        if (!stats) return std::nullopt;
        return CharacterVitals{stats->faction, stats->health, stats->maxHealth,
            stats->stamina, stats->maxStamina, stats->alive};
    }
    [[nodiscard]] std::optional<CharacterActionSnapshot> ReadAction() const {
        if (!Valid()) return std::nullopt;
        const auto* state = world_->GetCombatActionState(entity_);
        if (!state) return std::nullopt;
        return CharacterActionSnapshot{state->current, state->actionSerial};
    }
    [[nodiscard]] ActionStartFrom ObserveActionStart() const {
        const auto action = ReadAction();
        const auto* stats = action ? world_->GetCombatStats(entity_) : nullptr;
        // A failed observation must never turn into permission to start from idle.
        return stats && world_->IsCharacterDeployed(entity_)
            ? ActionStartFrom(world_, epoch_, entity_, stats->deploymentRevision, action->current, action->serial)
            : ActionStartFrom(nullptr, 0, {}, 0, EcsCombatActionId::None, 0);
    }

    [[nodiscard]] bool SetDeployment(EcsCharacterDeployment next) const;
    // Cancel only the current command; do not unequip, heal, or restart cooldowns.
    void CancelTransientAction() const;

    // Caller first checks its tactical/access/resource policy. Commit has no
    // external effects and never installs missing modules or changes a failed request.
    [[nodiscard]] ActionStartResult TryBeginAction(EcsCombatActionId id, const CharacterActionTiming& timing,
        ActionStartFrom from = {}) const;
    template<class Definition>
    [[nodiscard]] ActionStartResult TryBeginAction(EcsCombatActionId id, const Definition& definition,
        ActionStartFrom from = {}) const {
        return TryBeginAction(id, CharacterActionTiming::From(definition), from);
    }
private:
    void ReleaseFieldState(EcsCombatStatsComponent& stats) const;
    CharacterBase(EcsWorld& world, EcsEntity entity)
        : world_(&world), epoch_(world.GetWorldLifetimeEpoch()), entity_(entity) {}
    EcsWorld* world_;
    uint64_t epoch_;
    EcsEntity entity_;
};
} // namespace isekai::character
