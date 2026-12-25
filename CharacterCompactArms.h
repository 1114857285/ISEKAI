#pragma once

#include <array>
#include "CharacterLonghaftWeapons.h"

namespace isekai::character::compactarms {

// Both longhaft bits together were explicitly unassigned. Reserve this tag
// for the extended ranged family; the old polearm identities remain intact.
inline constexpr uint32_t CrossbowCode = longhaft::Mask;
inline constexpr uint32_t FocusCode = longhaft::Mask | 0x08u;
enum class Family : uint8_t { None, Crossbow, Focus };
constexpr Family ReadFamily(uint32_t mask) noexcept {
    switch (mask & (longhaft::Mask | 0x08u)) {
    case CrossbowCode: return Family::Crossbow;
    case FocusCode: return Family::Focus;
    default: return Family::None;
    }
}

struct Gear { std::string_view id, name; const wchar_t* path; float span; uint32_t mask; };
inline constexpr Gear Crossbow{"trail_crystal_crossbow", "Waypost Crystal Crossbow",
    L"Res/IsekaiSandbox/AssetCandidates/CompactArms20261129/waypost-crystal-crossbow-live.glb", .863f, CrossbowCode};
inline constexpr Gear Focus{"leafseal_short_wand", "Leafseal Wand",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Civic/civic-leaf-seal-staff.glb", .982f, FocusCode};
inline constexpr std::array<Gear,2> Items{Crossbow,Focus};
constexpr const Gear* Find(Family family) noexcept {
    return family == Family::Crossbow ? &Crossbow : family == Family::Focus ? &Focus : nullptr;
}
using Point = longhaft::Point;
inline constexpr Point BowMainGrip{0, -.023f, -.005f};
inline constexpr Point BowSupportGrip{0, .067f, .210f};
inline constexpr Point BowMuzzle{0, .160f, .401f};
inline constexpr Point FocusEmitter{0, .573f, 0};
inline constexpr float BoltVisualScale = .56f;

// The action clock owns time. A chamber stores one completed load; changing
// equipment/withdrawing resets it. No press/animation notification can spend
// ammunition: the real projectile publisher commits the chamber + reserve.
struct Chamber {
    bool loaded = false;
    constexpr bool Load(bool hasReserve) noexcept {
        if (loaded || !hasReserve) return false;
        return loaded = true;
    }
    constexpr bool Spend() noexcept {
        if (!loaded) return false;
        loaded = false;
        return true;
    }
};
static_assert(longhaft::ReadFamily(CrossbowCode)==longhaft::Family::None);
static_assert(longhaft::ReadFamily(FocusCode)==longhaft::Family::None);
static_assert(ReadFamily(FocusCode|2u)==Family::Focus);
static_assert(ReadFamily(longhaft::MoonStaffBit|8u)==Family::None);
}
