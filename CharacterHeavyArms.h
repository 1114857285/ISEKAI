#pragma once

#include "CharacterCloseArms.h"

namespace isekai::character::heavyarms {
using closearms::Edge;
using closearms::Tempo;
enum class Family : uint8_t { None, GreatSword, Halberd, WarMaul };
enum class Move : uint8_t { None, SwordReturn, SwordWide, SwordDrop, HalberdPoint, HalberdEdge, MaulTap, MaulDrop };
enum class ContactPart : uint8_t { None, SwordEdge, HalberdTip, HalberdBlade, MaulHead };

// Encoded selector owned by the main hand only, never additive item flags.
inline constexpr uint32_t Selector = 0xc0000000u;
inline constexpr uint32_t GreatSwordCode = 0x40000000u;
inline constexpr uint32_t HalberdCode = 0x80000000u;
inline constexpr uint32_t WarMaulCode = Selector;
constexpr Family ReadFamily(uint32_t held) noexcept {
    switch (held) {
    case GreatSwordCode: return Family::GreatSword;
    case HalberdCode: return Family::Halberd;
    case WarMaulCode: return Family::WarMaul;
    default: return Family::None;
    }
}

constexpr const char* MoveName(Move move) noexcept {
    switch (move) {
    case Move::SwordReturn: return "SwordReturn";
    case Move::SwordWide: return "SwordWide";
    case Move::SwordDrop: return "SwordDrop";
    case Move::HalberdPoint: return "HalberdPoint";
    case Move::HalberdEdge: return "HalberdEdge";
    case Move::MaulTap: return "MaulTap";
    case Move::MaulDrop: return "MaulDrop";
    default: return "None";
    }
}

struct Gear {
    Family family;
    std::string_view item;
    const wchar_t* mesh;
    float span;
    float mainGrip;
    float supportGrip;
    uint32_t code;
};

// Grip coordinates are authored Y values of the model, not separation
// guessed from the character's bind pose. The rig must meet both handles.
inline constexpr Gear GreatSword{Family::GreatSword,"ash_watch_greatsword",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124/ash-watch-greatsword.glb",1.567f,0.f,-.153f,GreatSwordCode};
inline constexpr Gear Halberd{Family::Halberd,"trail_watch_halberd",
    L"Res/IsekaiSandbox/AssetCandidates/CultureKit20261124Travel/trail-watch-halberd.glb",2.014f,.08f,-.28f,HalberdCode};
inline constexpr Gear WarMaul{Family::WarMaul,"furnace_vow_war_maul",
    L"Res/IsekaiSandbox/AssetCandidates/HeavyWeaponBatch20261129/furnace-vow-war-maul.glb",1.035f,0.f,-.215f,WarMaulCode};
inline constexpr std::array<Gear,3> Loadouts{GreatSword,Halberd,WarMaul};
constexpr const Gear* ForFamily(Family family) noexcept {
    for (const auto& item : Loadouts) if (item.family == family) return &item;
    return nullptr;
}

// The input consumer takes this choice at the ordinary edge, then preserves
// it through buffering. No repeat, substitution or post-release aim change.
constexpr Move Press(Family family, bool heavy, bool lateralHeavy) noexcept {
    switch (family) {
    case Family::GreatSword: return !heavy ? Move::SwordReturn : lateralHeavy ? Move::SwordWide : Move::SwordDrop;
    case Family::Halberd: return heavy ? Move::HalberdEdge : Move::HalberdPoint;
    case Family::WarMaul: return heavy ? Move::MaulDrop : Move::MaulTap;
    default: return Move::None;
    }
}

struct Strike {
    Family family{};
    ContactPart contact{};
    Tempo tempo{};
    bool heavyImpact{};
};
constexpr Strike Describe(Move move) noexcept {
    switch (move) {
    case Move::SwordReturn:  return {Family::GreatSword,ContactPart::SwordEdge,{.72f,.26f,.10f,.54f,12.f,17.f,.9f,.19f,0.f,0.f,.53f},false};
    case Move::SwordWide:    return {Family::GreatSword,ContactPart::SwordEdge,{1.17f,.49f,.18f,1.17f,22.f,26.f,1.8f,.31f,0.f,0.f,0.f},true};
    case Move::SwordDrop:    return {Family::GreatSword,ContactPart::SwordEdge,{1.02f,.41f,.12f,1.02f,18.f,26.f,1.6f,.28f,0.f,0.f,0.f},true};
    case Move::HalberdPoint: return {Family::Halberd,ContactPart::HalberdTip,{.85f,.32f,.09f,.73f,13.f,18.f,1.0f,.20f,0.f,0.f,.25f},false};
    case Move::HalberdEdge:  return {Family::Halberd,ContactPart::HalberdBlade,{1.21f,.47f,.15f,1.21f,23.f,27.f,1.7f,.32f,0.f,0.f,0.f},true};
    case Move::MaulTap:      return {Family::WarMaul,ContactPart::MaulHead,{.79f,.25f,.105f,.57f,13.f,16.f,.88f,.23f,0.f,0.f,.45f},false};
    case Move::MaulDrop:     return {Family::WarMaul,ContactPart::MaulHead,{1.26f,.55f,.14f,1.26f,22.f,27.f,2.7f,.36f,0.f,0.f,0.f},true};
    default: return {};
    }
}
constexpr Edge LocalContact(ContactPart part) noexcept {
    switch(part) {
    case ContactPart::SwordEdge:    return {{0,.267f,0},{0,1.228f,0},.045f};
    case ContactPart::HalberdTip:   return {{0,1.096f,0},{0,1.179f,0},.025f};
    case ContactPart::HalberdBlade: return {{.184f,.914f,0},{.216f,1.048f,0},.033f};
    case ContactPart::MaulHead:    return {{.112f,.583f,0},{.112f,.614f,0},.045f};
    default: return {};
    }
}
static_assert(Describe(Press(Family::GreatSword,true,true)).tempo.seconds >
    Describe(Press(Family::GreatSword,true,false)).tempo.seconds);
static_assert(Describe(Press(Family::Halberd,false,false)).contact !=
    Describe(Press(Family::Halberd,true,false)).contact);
static_assert(Describe(Press(Family::WarMaul,true,false)).heavyImpact &&
    !Describe(Press(Family::WarMaul,false,false)).heavyImpact);
static_assert(Describe(Move::None).contact==ContactPart::None &&
    LocalContact(ContactPart::None).radius==0.f);
static_assert((Selector & closearms::Mask)==0u && ReadFamily(WarMaulCode | 2u)==Family::None);
}
