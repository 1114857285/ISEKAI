#pragma once

#include <cstdint>
#include <string_view>

namespace isekai::character::longhaft {

// Project-owned main-hand identities. Do not alias the legacy one-handed
// focus or infer a weapon from profession, map mode, or a visual variant.
inline constexpr uint32_t PatrolSpearBit = 0x01000000u;
inline constexpr uint32_t MoonStaffBit   = 0x02000000u;
inline constexpr uint32_t Mask = PatrolSpearBit | MoonStaffBit;
enum class Family : uint8_t { None, Spear, Conductor };
enum class Intent : uint8_t { None, SpearJab, SpearAdvance, StaffBolt, StaffScreen };

constexpr Family ReadFamily(uint32_t mainHandMask) noexcept {
    switch (mainHandMask & Mask) {
    case PatrolSpearBit: return Family::Spear;
    case MoonStaffBit: return Family::Conductor;
    default: return Family::None;
    }
}
constexpr Intent MapOrdinaryIntent(Family family, bool heavy) noexcept {
    switch (family) {
    case Family::Spear: return heavy ? Intent::SpearAdvance : Intent::SpearJab;
    case Family::Conductor: return heavy ? Intent::StaffScreen : Intent::StaffBolt;
    default: return Intent::None;
    }
}

struct Point { float x, y, z; };
struct RigidAsset {
    std::string_view item;
    const wchar_t* path;
    Point minMeters, maxMeters;
    float rearGripY, leadGripY;
};
// Native GLB metres and unscaled grip positions on the real shaft. The blade
// attaches above the ferrule; changing the asset requires re-reading its named
// head primitive, not blindly changing the combat sweep's range.
inline constexpr RigidAsset PatrolSpear = {"whiteash_patrol_spear",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Travel/trail-leaf-spear.glb",
    {-.067f, -.828f, -.039f}, {.067f, 1.230f, .039f}, -.32f, .14f};
inline constexpr RigidAsset MoonStaff = {"splitmoon_conductor_staff",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Travel/trail-split-moon-staff.glb",
    {-.11822507f, -.704f, -.049f}, {.19330562f, .89428971f, .049f}, -.08f, .17f};
inline constexpr float SpearEdgeBaseY = .837f;
inline constexpr float SpearEdgeTipY = 1.230f;
inline constexpr float SpearEdgeSweepRadius = .045f;
inline constexpr Point StaffEmitter = {.0735f, .640f, 0.f};

// One width/height for both the rendered veil and the arrow sweep.
struct ScreenSpec {
    float depth, halfWidth, height, halfThickness, seconds, supportTolerance;
};
inline constexpr ScreenSpec ConductorScreen{2.05f, 1.10f, 1.82f, .050f, 3.80f, .20f};

struct ActionSpec {
    float duration, startup, active, returnWindow, stamina;
    float committedSpeed, committedMoveEnd, movementScale;
};
constexpr ActionSpec OrdinaryAction(Intent intent) noexcept {
    switch (intent) {
    case Intent::SpearJab:     return {.59f, .20f, .12f, .46f,  9.f, 0.f,  0.f, .54f};
    case Intent::SpearAdvance: return {.99f, .32f, .15f, .84f, 18.f, 2.7f, .30f, 0.f};
    case Intent::StaffBolt:    return {.57f, .22f, .04f, .48f, 10.f, 0.f,  0.f, .64f};
    case Intent::StaffScreen:  return {1.23f,.72f, .04f, 1.06f,23.f, 0.f,  0.f, 0.f};
    default: return {};
    }
}
} // namespace isekai::character::longhaft
