#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace isekai::character::closearms {
inline constexpr uint32_t FordSwordBit = 0x04000000u;
inline constexpr uint32_t MainKnifeBit = 0x08000000u;
inline constexpr uint32_t OffKnifeBit = 0x10000000u;
inline constexpr uint32_t TrailAxeBit = 0x20000000u;
inline constexpr uint32_t MainBits = FordSwordBit | MainKnifeBit | TrailAxeBit;
inline constexpr uint32_t Mask = MainBits | OffKnifeBit;

enum class Family : uint8_t { None, FreeSword, Knife, Ax };
enum class Move : uint8_t { None, FreeCut, FreePoint, KnifePoint, KnifeRepeat, KnifeOffBeat, AxeShort, AxeLong };
constexpr const char* MoveName(Move move) noexcept {
    switch (move) {
    case Move::FreeCut: return "FreeCut";
    case Move::FreePoint: return "FreePoint";
    case Move::KnifePoint: return "KnifePoint";
    case Move::KnifeRepeat: return "KnifeRepeat";
    case Move::KnifeOffBeat: return "KnifeOffBeat";
    case Move::AxeShort: return "AxeShort";
    case Move::AxeLong: return "AxeLong";
    default: return "None";
    }
}

// held is the actual presented main/off hand mask, not the inventory slots or
// profession. The Ford mark changes the model but leaves it a real sword.
constexpr Family ReadFamily(uint32_t held) noexcept {
    if (held == 1u || held == (1u | FordSwordBit)) return Family::FreeSword;
    if (held == MainKnifeBit || held == (MainKnifeBit | OffKnifeBit)) return Family::Knife;
    if (held == TrailAxeBit) return Family::Ax;
    return Family::None;
}
constexpr Move Press(Family family, bool secondary, Move current, bool hasSecondKnife) noexcept {
    switch (family) {
    case Family::FreeSword: return secondary ? Move::FreePoint : Move::FreeCut;
    case Family::Knife:
        if (!secondary) return Move::KnifePoint;
        if (current == Move::KnifePoint) return hasSecondKnife ? Move::KnifeOffBeat : Move::KnifeRepeat;
        return Move::None; // An optional second cut, never an automatic neutral double-strike.
    case Family::Ax: return secondary ? Move::AxeLong : Move::AxeShort;
    default: return Move::None;
    }
}
constexpr bool IsPoint(Move move) noexcept {
    return move == Move::FreePoint || move == Move::KnifePoint || move == Move::KnifeRepeat;
}
constexpr bool UsesOffHand(Move move) noexcept { return move == Move::KnifeOffBeat; }
constexpr Family MoveFamily(Move move) noexcept {
    switch (move) {
    case Move::FreeCut: case Move::FreePoint: return Family::FreeSword;
    case Move::KnifePoint: case Move::KnifeRepeat: case Move::KnifeOffBeat: return Family::Knife;
    case Move::AxeShort: case Move::AxeLong: return Family::Ax;
    default: return Family::None;
    }
}

struct Tempo {
    float seconds, startup, active, chain, stamina, damage, push, reaction;
    float stepMeters, stepEnd, recoverWalk;
};
constexpr Tempo Timing(Move move) noexcept {
    switch (move) {
    case Move::FreeCut:       return {.62f,.21f,.105f,.43f, 9.f,13.f,.65f,.18f,0.f,0.f,.78f};
    case Move::FreePoint:     return {.94f,.30f,.12f,.94f,17.f,22.f,1.50f,.28f,.35f,.31f,.00f};
    case Move::KnifePoint:    return {.47f,.15f,.09f,.29f, 7.f, 9.f,.30f,.15f,0.f,0.f,.95f};
    case Move::KnifeRepeat:   return {.67f,.22f,.10f,.67f,12.f,12.f,.46f,.20f,0.f,0.f,.00f};
    case Move::KnifeOffBeat:  return {.67f,.19f,.12f,.67f,12.f,12.f,.46f,.20f,0.f,0.f,.00f};
    case Move::AxeShort:      return {.72f,.25f,.11f,.55f,11.f,16.f,1.0f,.21f,0.f,0.f,.45f};
    case Move::AxeLong:       return {1.10f,.47f,.15f,1.10f,21.f,26.f,2.5f,.34f,0.f,0.f,.00f};
    default: return {};
    }
}

struct Vec { float x,y,z; };
struct Edge { Vec base, tip; float radius; };
struct Prop {
    std::string_view item;
    const wchar_t* path;
    float gripY;
    Edge edge;
};
// These endpoints describe actual cutting steel from the named GLB primitives
// and are transformed by the same unscaled frame used to draw the weapon.
inline constexpr Prop FordSword{"ford_guard_sword",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/ford-guard-sword.glb", -.018f,
    {{0,.141f,0},{0,.860f,0},.038f}};
inline constexpr Prop Wayknife{"wayfarer_wayknife",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/wayfarer-knife.glb", -.017f,
    {{0,.116f,0},{0,.310f,0},.026f}};
inline constexpr Prop TrailAxe{"wayside_carver_hatchet",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Travel/trail-carver-axe.glb", 0.f,
    {{.207f,.328f,0},{.207f,.506f,0},.041f}};
inline constexpr std::string_view OffKnifeItem = "wayfarer_wayknife_left";
inline constexpr std::array<std::string_view,4> ItemIds{FordSword.item,Wayknife.item,OffKnifeItem,TrailAxe.item};

static_assert((Mask & 0x03ffffffu) == 0u);
static_assert(Press(Family::Knife,true,Move::None,true)==Move::None);
static_assert(UsesOffHand(Press(Family::Knife,true,Move::KnifePoint,true)));
}
