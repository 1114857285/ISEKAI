#pragma once

#include "EcsWorld.h"

namespace isekai::character {

enum class ActionStartResult { Started, StaleEntity, MissingModule, Dead, InvalidAction, InvalidTiming, ActionConflict, NotDeployed };

// Plain values at the boundary: callers never pass a component to another brain.
struct CharacterActionSnapshot {
    EcsCombatActionId current = EcsCombatActionId::None;
    uint32_t serial = 0;
};

// The input buffer and the admission transaction must agree on closed windows.
inline bool IsInVoluntaryCancelWindow(const EcsCombatActionStateComponent& state) {
    return state.current != EcsCombatActionId::None && state.current != EcsCombatActionId::HitReact &&
        state.current != EcsCombatActionId::Dead && state.cancelWindowEnd > state.cancelWindowStart &&
        state.time >= state.cancelWindowStart && state.time <= state.cancelWindowEnd;
}

class ActionStartFrom final {
public:
    constexpr ActionStartFrom() = default; // ordinary start requires idle
private:
    friend class CharacterBase;
    ActionStartFrom(const EcsWorld* world, uint64_t epoch, EcsEntity entity,
        uint64_t deploymentRevision, EcsCombatActionId action, uint32_t serial)
        : world_(world), epoch_(epoch), entity_(entity), deploymentRevision_(deploymentRevision),
          action_(action), serial_(serial), observed_(true) {}
    bool Allows(const EcsWorld* world, uint64_t epoch, EcsEntity entity, uint64_t deploymentRevision,
        const EcsCombatActionStateComponent& state) const;
    const EcsWorld* world_ = nullptr;
    uint64_t epoch_ = 0;
    EcsEntity entity_{};
    uint64_t deploymentRevision_ = 0;
    EcsCombatActionId action_ = EcsCombatActionId::None;
    uint32_t serial_ = 0;
    bool observed_ = false;
};

// Independent of clip paths, hitbox tuning, or who issued the command.
struct CharacterActionTiming {
    float duration = 0, startup = 0, active = 0, recovery = 0;
    float cancelStart = 0, cancelEnd = 0, committedMoveDistance = 0;

    template<class Definition>
    static CharacterActionTiming From(const Definition& d) {
        return {d.duration, d.startup, d.active, d.recovery, d.cancelStart, d.cancelEnd, d.committedMoveDistance};
    }
    [[nodiscard]] bool Valid() const;
};
} // namespace isekai::character
