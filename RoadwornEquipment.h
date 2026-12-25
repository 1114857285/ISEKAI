#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include "CharacterLonghaftWeapons.h"
#include "CharacterCloseArms.h"
#include "CharacterHeavyArms.h"
#include "CharacterCompactArms.h"

namespace isekai::equipment {
enum class Slot { Inner, Outer, Main, Off, Count };
inline constexpr std::array<std::string_view, 4> SlotLabels = {"Inner Layer", "Body", "Main Hand", "Off Hand"};
constexpr Slot ParseSlot(std::string_view label) {
    for (size_t i = 0; i < SlotLabels.size(); ++i)
        if (SlotLabels[i] == label) return static_cast<Slot>(i);
    return Slot::Count;
}

inline constexpr uint32_t InnerLinen = 0x40000u;
inline constexpr uint32_t RoadVest = 0x80000u;
inline constexpr uint32_t HideVest = 0x100000u;
inline constexpr uint32_t RoadIronFinish = 0x200000u;
inline constexpr uint32_t RoadWoodFinish = 0x400000u;
inline constexpr uint32_t RoadFocusFinish = 0x800000u;
inline constexpr uint32_t Bow = 0x24u;
inline constexpr uint32_t MainWeapons = 0x01u | Bow | 0x08u | 0x10u | 0x40u | 0x80u | 0x100u | 0x7c00u | character::longhaft::Mask |
    character::closearms::MainKnifeBit | character::closearms::TrailAxeBit | character::heavyarms::Selector;
inline constexpr uint32_t Shield = 0x02u;
constexpr bool UsesBothHands(uint32_t mask) {
    switch (character::compactarms::ReadFamily(mask)) {
    case character::compactarms::Family::Crossbow: return true;
    case character::compactarms::Family::Focus: return false;
    default: break;
    }
    return (mask & (Bow | 0x10u | character::longhaft::Mask | character::heavyarms::Selector)) != 0u;
}
constexpr uint32_t ActiveMask(uint32_t main, uint32_t off, uint32_t inner, uint32_t outer) {
    using namespace character::closearms;
    const uint32_t carriedOff = UsesBothHands(main) || (main & TrailAxeBit) ? 0u :
        (main & MainKnifeBit) ? (off & OffKnifeBit) : (off & ~OffKnifeBit);
    return main | carriedOff | inner | outer;
}
constexpr int GuardPercent(uint32_t mask) {
    return ((mask & InnerLinen) ? 3 : 0) + ((mask & HideVest) ? 11 : (mask & RoadVest) ? 7 : 0);
}
constexpr float DamageAfterArmor(float damage, uint32_t mask) {
    return damage * (100 - GuardPercent(mask)) / 100.f;
}

inline constexpr std::string_view LinenId = "roadworn_flax_lining";
inline constexpr std::string_view VestId = "roadworn_patch_vest";
inline constexpr std::string_view HideId = "roadworn_hide_vest";
inline constexpr std::string_view SwordId = "roadworn_iron_sword";
inline constexpr std::string_view BucklerId = "roadworn_wood_buckler";
inline constexpr std::string_view BowId = "roadworn_willow_bow";
inline constexpr std::string_view FocusId = "roadworn_ash_focus";
inline constexpr size_t LegacyItemCount = 7;
// Append only; the existing roadworn "owned" mask stores these indexes.
inline constexpr std::array<std::string_view, 9> ItemIds = { LinenId, VestId, HideId, SwordId, BucklerId, BowId, FocusId,
    character::longhaft::PatrolSpear.item, character::longhaft::MoonStaff.item };
inline constexpr uint32_t LonghaftOwnershipRecorded = 1u << ItemIds.size();
inline constexpr uint32_t LegacyOwnershipMask = (1u << LegacyItemCount) - 1u;
inline constexpr uint32_t LonghaftOwnershipMask = (1u << (ItemIds.size() - LegacyItemCount)) - 1u;
constexpr uint32_t EncodeLonghaftOwnership(uint32_t owned) { return (owned >> LegacyItemCount) & LonghaftOwnershipMask; }
constexpr uint32_t AppendLonghaftOwnership(uint32_t oldOwned, uint32_t longhaftOwned) {
    return (oldOwned & LegacyOwnershipMask) | LonghaftOwnershipRecorded | ((longhaftOwned & LonghaftOwnershipMask) << LegacyItemCount);
}

struct Kit {
    std::string_view outer = VestId;
    std::string_view main = SwordId;
    bool buckler = false;
};
constexpr Kit ForOrigin(std::string_view origin) {
    if (origin == "camping_gear_tester") return {HideId, BowId, false};
    if (origin == "beast_clinic_assistant") return {HideId, SwordId, false};
    if (origin == "night_shift_cook" || origin == "dojo_sparring_partner") return {VestId, SwordId, true};
    if (origin == "archaeology_dropout" || origin == "raid_party_leader") return {VestId, FocusId, false};
    return {};
}
}
