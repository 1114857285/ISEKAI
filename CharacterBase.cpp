#include "CharacterBase.h"
#include "CharacterContactExecution.h"
#include "CharacterSwordShieldControl.h"
#include "CombatWeaponGeometry.h"
#include "EcsCloseArms.h"
#include "EcsHeavyArms.h"
#include "EcsCompactArms.h"
#include <cmath>
#include <vector>

namespace isekai::character {
namespace {
bool IsVoluntaryAction(EcsCombatActionId id) {
    using Id = EcsCombatActionId;
    if (closearms::FromAction(id) != closearms::Move::None || heavyarms::IsAction(id) ||
        compactarms::ActionFamily(id) != compactarms::Family::None) return true;
    switch (id) {
    case Id::Light1: case Id::Light2: case Id::Light3: case Id::Light4:
    case Id::Heavy: case Id::SwordThrust: case Id::ShieldShove:
    case Id::SpearJab: case Id::SpearAdvance: case Id::StaffBolt: case Id::StaffScreen:
    case Id::Dodge: case Id::PlayerShoot: case Id::EnemyAttack:
    case Id::EnemySweep: case Id::EnemyPunch: case Id::EnemyJumpAttack: case Id::EnemyShoot:
    case Id::EnemyDashSlash: case Id::EnemyGroundSlam: case Id::EnemyWhirlwind: case Id::EnemyRetreatSlash:
        return true;
    default:
        return false;
    }
}
}

bool ActionStartFrom::Allows(const EcsWorld* world, uint64_t epoch, EcsEntity entity, uint64_t deploymentRevision,
    const EcsCombatActionStateComponent& state) const {
    if (!observed_) return state.current == EcsCombatActionId::None;
    if (!world_ || world_ != world || epoch_ != epoch || deploymentRevision_ != deploymentRevision ||
        entity_.id != entity.id || entity_.generation != entity.generation) return false;
    if (state.current != action_ || state.actionSerial != serial_) return false;
    if (state.current == EcsCombatActionId::None) return true;
    // Damage/recovery owns forced reactions, not either controller.
    return IsInVoluntaryCancelWindow(state);
}

bool CharacterActionTiming::Valid() const {
    constexpr double tolerance = 1.0e-4; // rounding of authored seconds
    return std::isfinite(duration) && duration > 0 && std::isfinite(startup) && startup >= 0 &&
        std::isfinite(active) && active >= 0 && std::isfinite(recovery) && recovery >= 0 &&
        std::abs(static_cast<double>(startup) + active + recovery - duration) <= tolerance &&
        std::isfinite(cancelStart) && std::isfinite(cancelEnd) && cancelStart >= 0 &&
        cancelStart <= cancelEnd && cancelEnd <= static_cast<double>(duration) + tolerance &&
        std::isfinite(committedMoveDistance) && committedMoveDistance >= 0;
}

void CharacterBase::CancelTransientAction() const {
    if (!Valid()) return;
    const auto* stats = world_->GetCombatStats(entity_);
    auto* action = world_->GetCombatActionState(entity_);
    if (!stats || !action) return;
    if (world_->IsCharacterDeployed(entity_) &&
        action->current == EcsCombatActionId::HitReact && stats->hitStunRemaining > 0.0f) return;
    EcsCombatActionStateComponent next{};
    next.actionSerial = action->actionSerial;
    next.equippedWeaponSlot = action->equippedWeaponSlot;
    next.combatArtSlots = action->combatArtSlots;
    next.combatArtCooldownRemaining = action->combatArtCooldownRemaining;
    next.rangedCooldownRemaining = action->rangedCooldownRemaining;
    if (!stats->alive || stats->health <= 0.0f || action->current == EcsCombatActionId::Dead) {
        next.current = EcsCombatActionId::Dead;
    }
    *action = next;
}

bool CharacterBase::SetDeployment(EcsCharacterDeployment next) const {
    if (!Valid() || (next != EcsCharacterDeployment::Field && next != EcsCharacterDeployment::Reserve))
        return false;
    auto* stats = world_->GetCombatStats(entity_);
    if (!stats) return false;
    if (stats->deployment == next) return true;
    stats->deployment = next;
    ++stats->deploymentRevision;
    if (next == EcsCharacterDeployment::Field) return true;

    // SetParent rejects cycles. Visit this subtree only at a real withdrawal,
    // not each simulation tick. A mounted/passenger actor keeps its own choice
    // of deployment but its old commands cannot survive the ancestor's exit.
    std::vector<EcsEntity> owners{entity_};
    std::vector<EcsEntity> pending;
    const auto collectChildren = [&](EcsEntity parent) {
        if (const auto* links = world_->GetChildren(parent)) {
            pending.insert(pending.end(), links->children.begin(), links->children.end());
        }
    };
    ReleaseFieldState(*stats);
    collectChildren(entity_);
    while (!pending.empty()) {
        const auto child = pending.back();
        pending.pop_back();
        if (!world_->IsAlive(child)) continue;
        if (auto* childStats = world_->GetCombatStats(child)) {
            if (childStats->deployment == EcsCharacterDeployment::Reserve) continue;
            ++childStats->deploymentRevision;
            Bind(*world_, child).ReleaseFieldState(*childStats);
            owners.push_back(child);
        }
        collectChildren(child);
    }
    world_->CancelCombatTransientsOwnedBy(owners);
    return true;
}

void CharacterBase::ReleaseFieldState(EcsCombatStatsComponent& stats) const {
    // Keep authored enable flags, skills and injuries; drop the old fight.
    CancelTransientAction();
    if (auto* tactic = world_->GetBattlefieldTactic(entity_)) {
        // A support cast has its own simulation clock. A same-frame recall
        // and redeploy must not revive a pending heal from the prior visit.
        CancelCombatSupportCast(tactic->medicalCast);
        tactic->medicalCaster = tactic->medicalTarget = {};
        tactic->medicalTargetPosition = {};
    }
    stats.hitStunRemaining = stats.invulnerableRemaining = stats.hitFlashRemaining = 0.0f;
    if (auto* ai = world_->GetSimpleEnemyAi(entity_)) {
        ai->cachedTarget = ai->explicitWorldTarget = ai->actionTarget = {};
        ai->actionTargetSerial = 0;
        ai->actionRecoveryOnly = false;
        ai->footworkKind = Footwork::None;
        ai->footworkRemaining = ai->footworkCooldown = 0.0f;
        ai->footworkTarget = {};
        ai->state = stats.alive && stats.health > 0 ? EcsSimpleEnemyAiState::Idle : EcsSimpleEnemyAiState::Dead;
        ai->moveIntent = EcsSimpleEnemyMoveIntent::Hold;
        ai->stateTimer = ai->targetRefreshTimer = ai->moveIntentHoldRemaining = 0;
        ai->targetDistance = ai->targetDistanceSq = 0;
        ai->locomotionVelocity = ai->desiredLocomotionVelocity = {};
        ai->obstacleSteering = {};
    }
    if (auto* lock = world_->GetCombatLockOn(entity_)) {
        lock->target = {};
        lock->locked = false;
        lock->candidateCount = 0;
        lock->targetDistance = lock->targetHealth = lock->targetMaxHealth = lock->targetLostGraceRemaining = 0;
    }
    if (auto* motor = world_->GetCharacterMotor(entity_)) motor->velocity = {};
    if (auto* grounding = world_->GetGrounding(entity_)) {
        grounding->verticalVelocity = grounding->jumpBufferTimer = grounding->groundedGraceTimer = 0;
    }
    if (auto* intent = world_->GetCharacterIntent(entity_)) *intent = {};
}

ActionStartResult CharacterBase::TryBeginAction(EcsCombatActionId id, const CharacterActionTiming& timing,
    ActionStartFrom from) const {
    if (!Valid()) return ActionStartResult::StaleEntity;
    const auto* stats = world_->GetCombatStats(entity_);
    auto* state = world_->GetCombatActionState(entity_);
    if (!stats || !state) return ActionStartResult::MissingModule;
    if (!world_->IsCharacterDeployed(entity_)) return ActionStartResult::NotDeployed;
    if (!stats->alive || !(stats->health > 0.0f) || state->current == EcsCombatActionId::Dead)
        return ActionStartResult::Dead;
    if (const auto* tactic = world_->GetBattlefieldTactic(entity_);
        tactic && IsCombatSupportCastActive(tactic->medicalCast)) return ActionStartResult::ActionConflict;
    if (!IsVoluntaryAction(id)) return ActionStartResult::InvalidAction;
    if (id == EcsCombatActionId::SwordThrust || id == EcsCombatActionId::ShieldShove) {
        const auto* carried = world_->GetBattlefieldVoxelVisual(entity_);
        if (!carried || !swordShield::CarriesPair(carried->enabled, carried->equipmentMask, state->equippedWeaponSlot) ||
            (id == EcsCombatActionId::ShieldShove && !(stats->shield.remaining > 0.f)))
            return ActionStartResult::InvalidAction;
    }
    const bool spear = id == EcsCombatActionId::SpearJab || id == EcsCombatActionId::SpearAdvance;
    const bool staff = id == EcsCombatActionId::StaffBolt || id == EcsCombatActionId::StaffScreen;
    if (spear || staff) {
        const auto* carried = world_->GetBattlefieldVoxelVisual(entity_);
        if (!carried || !carried->enabled || state->equippedWeaponSlot != 1 ||
            longhaft::ReadFamily(carried->equipmentMask) != (spear ? longhaft::Family::Spear : longhaft::Family::Conductor))
            return ActionStartResult::InvalidAction;
    }
    const auto closeMove = closearms::FromAction(id);
    if (closeMove != closearms::Move::None) {
        const auto* carried = world_->GetBattlefieldVoxelVisual(entity_);
        const auto held = carried && carried->enabled ? carried->equipmentMask & kCombatHeldEquipmentMask : 0u;
        if (state->equippedWeaponSlot != 1 || closearms::ReadFamily(held) != closearms::MoveFamily(closeMove) ||
            (closearms::UsesOffHand(closeMove) && !(held & closearms::OffKnifeBit)) ||
            ((closeMove == closearms::Move::KnifeRepeat || closeMove == closearms::Move::KnifeOffBeat) &&
                state->current != EcsCombatActionId::KnifePoint)) return ActionStartResult::InvalidAction;
    }
    if (heavyarms::IsAction(id)) {
        const auto* carried = world_->GetBattlefieldVoxelVisual(entity_);
        const auto held = carried && carried->enabled ? carried->equipmentMask & kCombatHeldEquipmentMask : 0u;
        if (state->equippedWeaponSlot != 1 ||
            heavyarms::ReadFamily(held) != heavyarms::Describe(heavyarms::FromAction(id)).family)
            return ActionStartResult::InvalidAction;
    }
    if (const auto family = compactarms::ActionFamily(id); family != compactarms::Family::None) {
        const auto* carried = world_->GetBattlefieldVoxelVisual(entity_);
        if (!carried || !carried->enabled || state->equippedWeaponSlot != 1 ||
            compactarms::ReadFamily(carried->equipmentMask) != family ||
            (family == compactarms::Family::Crossbow &&
                (!stats->arrows.HasArrow() ||
                 state->crossbow.loaded != (id == EcsCombatActionId::CrossbowFire))))
            return ActionStartResult::InvalidAction;
    }
    if (!timing.Valid()) return ActionStartResult::InvalidTiming;
    if (!from.Allows(world_, epoch_, entity_, stats->deploymentRevision, *state)) return ActionStartResult::ActionConflict;
    CharacterContactExecution::BeginCharacterAction(*state, id, timing);
    return ActionStartResult::Started;
}
} // namespace isekai::character
