#pragma once

// Host-owned stable gameplay IDs. These routines prepare an adopted scene
// description; they do NOT adopt a draft or authorize movement. The ordinary
// scene must not use a layout until the matching world handoff is accepted.
#include "GameplayTestLevel.h"
#include <array>
#include <cmath>
#include <string_view>

namespace IsekaiDoubleBridge {

inline constexpr std::string_view EntryPortal = "Isekai.Portal.EnterGreenfall";
inline constexpr std::string_view ReturnPortal = "Isekai.Portal.ReturnOverworld";
inline constexpr std::string_view Clerk = "Isekai.Greenfall.Npc.RitualClerk";
inline constexpr std::string_view Notice = "Isekai.Greenfall.Interact.NoticeBoard";
inline constexpr std::string_view Merchant = "Isekai.Greenfall.Npc.Merchant";
inline constexpr std::string_view MerchantLivingId = "Greenfall_Merchant_Herbs";
inline constexpr std::string_view Reception = "Isekai.Greenfall.Guild.Interact.Reception";
inline constexpr std::string_view Receptionist = "Isekai.Greenfall.Guild.Npc.Receptionist";
inline constexpr std::string_view Report = "Isekai.Greenfall.Guild.Interact.ReportBoard";

struct StreetServicePose {
    DirectX::XMFLOAT3 point;
    float yaw;
};

struct StreetServiceLayout {
    StreetServicePose arrival, returnTrigger, clerk, notice, merchant, reception, receptionist, report;
};

namespace Detail {
template<class Row>
Row* UniqueNamed(std::vector<Row>& rows, std::string_view name) {
    Row* found = nullptr;
    for (auto& row : rows) {
        if (row.name != name) continue;
        if (found) return nullptr;
        found = &row;
    }
    return found;
}

inline bool FiniteLocalPose(const StreetServicePose& pose) {
    const auto& p = pose.point;
    // Consumer map partition, not a traversal or physical-range decision.
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::isfinite(pose.yaw) &&
        p.x >= 480 && p.x <= 546 && p.y >= 0 && p.y <= 5 && p.z >= -64.5f && p.z <= 79.5f;
}
inline float DistanceXZSquared(const StreetServicePose& a, const StreetServicePose& b) {
    const float dx = a.point.x - b.point.x, dz = a.point.z - b.point.z;
    return dx * dx + dz * dz;
}
} // namespace Detail

enum class StreetServiceBindingResult {
    ReadyToMergeDescription, InvalidAuthoredPose, MissingOrDuplicateTarget, ChangedLegacyRole
};

// All-or-nothing: validate the complete set first. The only writes are local
// poses; strategic origin, ID, labels, roles, cooldowns and all data/save state
// remain where the original game owns them. No check here is an SDK gate.
inline StreetServiceBindingResult BindAdoptedStreetServices(
    GameplayTestLevelDesc& level, const StreetServiceLayout& next, GameplayTestLevelDesc* entryScene = nullptr) {
    using Result = StreetServiceBindingResult;
    using Detail::UniqueNamed;
    const std::array<const StreetServicePose*, 8> all = {
        &next.arrival, &next.returnTrigger, &next.clerk, &next.notice, &next.merchant,
        &next.reception, &next.receptionist, &next.report
    };
    for (auto* pose : all) if (!Detail::FiniteLocalPose(*pose)) return Result::InvalidAuthoredPose;
    if (Detail::DistanceXZSquared(next.arrival, next.returnTrigger) < 9.0f ||
        Detail::DistanceXZSquared(next.reception, next.receptionist) < 1.0f)
        return Result::InvalidAuthoredPose;

    auto* entry = UniqueNamed(entryScene ? entryScene->portals : level.portals, EntryPortal);
    auto* exit = UniqueNamed(level.portals, ReturnPortal);
    auto* clerk = UniqueNamed(level.voxelActors, Clerk);
    auto* merchant = UniqueNamed(level.voxelActors, Merchant);
    auto* receptionist = UniqueNamed(level.voxelActors, Receptionist);
    auto* notice = UniqueNamed(level.staticProps, Notice);
    auto* reception = UniqueNamed(level.staticProps, Reception);
    auto* report = UniqueNamed(level.staticProps, Report);
    if (!entry || !exit || !clerk || !merchant || !receptionist || !notice || !reception || !report)
        return Result::MissingOrDuplicateTarget;
    if (!clerk->interactable || !merchant->interactable || !receptionist->interactable ||
        clerk->role != GameplayVoxelActorRole::Villager ||
        merchant->role != GameplayVoxelActorRole::Merchant ||
        receptionist->role != GameplayVoxelActorRole::Villager ||
        notice->kind != EcsInteractableKind::Pickup || reception->kind != EcsInteractableKind::Pickup ||
        report->kind != EcsInteractableKind::Pickup)
        return Result::ChangedLegacyRole;

    entry->destination = next.arrival.point;
    entry->destinationYaw = next.arrival.yaw;
    exit->position = next.returnTrigger.point;
    exit->yaw = next.returnTrigger.yaw;
    const auto place = [](auto& target, const StreetServicePose& pose) {
        target.position = pose.point;
        target.yaw = pose.yaw;
    };
    place(*clerk, next.clerk);
    place(*merchant, next.merchant);
    place(*receptionist, next.receptionist);
    place(*notice, next.notice);
    place(*reception, next.reception);
    place(*report, next.report);
    return Result::ReadyToMergeDescription;
}

// The living-world projection rewrites the authored merchant pose every tick.
// Feed this at that projection once the same street is adopted. Translate the
// existing actor's local offset, rather than despawning it or pinning it in a
// second independent NPC system. Other residents keep their authored homes.
inline bool TryMapAdoptedStreetMerchant(std::string_view livingId,
    const DirectX::XMFLOAT3& actorPos, const DirectX::XMFLOAT3& originalAnchor,
    const StreetServiceLayout& street, DirectX::XMFLOAT3& result) {
    if (livingId != MerchantLivingId || !Detail::FiniteLocalPose(street.merchant)) return false;
    const DirectX::XMFLOAT3 measuredScenePosition{
        street.merchant.point.x + actorPos.x - originalAnchor.x,
        street.merchant.point.y + actorPos.y - originalAnchor.y,
        street.merchant.point.z + actorPos.z - originalAnchor.z
    };
    if (!Detail::FiniteLocalPose({ measuredScenePosition, street.merchant.yaw })) return false;
    result = measuredScenePosition;
    return true;
}

} // namespace IsekaiDoubleBridge
