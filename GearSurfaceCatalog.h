#pragma once

#include "RoadwornEquipment.h"

namespace isekai::gear {
using namespace isekai::equipment;
enum class Form { Inner, Outer, Main, Off, Pack };
struct Entry {
    std::string_view id;
    const char* name;
    Form form;
    uint32_t mask;
    float roughness, metallic, height, cavity;
};
inline constexpr Entry Entries[] = {
#define GEAR(id,en,zh,ja,icon,slot,kg,coins,mask,rough,metal,height,ao) {#id,en,Form::slot,(mask),rough,metal,height,ao},
#include "GearMaterialCatalog.inc"
#undef GEAR
};
inline constexpr size_t Count = sizeof(Entries)/sizeof(Entries[0]);
static_assert(Count==30u);
constexpr uint32_t Index(std::string_view id) {
    for (uint32_t i=0;i<Count;++i) if(Entries[i].id==id) return i+1;
    return 0;
}
constexpr uint32_t StarterFallback(std::string_view id) {
    if(id == VestId) return Index("olive_quilted_vest");
    if(id == HideId) return Index("barktanned_jerkin");
    if(id == SwordId) return Index("filemarked_iron_sword");
    if(id == BucklerId) return Index("oak_plank_buckler");
    if(id == BowId) return Index("willowfield_bow");
    if(id == FocusId) return Index("ashwood_walking_focus");
    return 0;
}
constexpr uint32_t MaterialForItem(std::string_view id) {
    const auto index=Index(id);
    return index ? index : StarterFallback(id);
}
constexpr const char* SlotLabel(Form form) {
    return form==Form::Inner?"Inner Layer":form==Form::Outer?"Body":form==Form::Main?"Main Hand":form==Form::Off?"Off Hand":"";
}
constexpr const char* Category(Form form, uint32_t mask) {
    return form==Form::Pack?"Tool":form==Form::Off?"Shield":form!=Form::Main?"Armor":(mask&8u)?"Focus":"Weapon";
}
// Same shelf count as a normal starter, but shaped by prior trade. Browsing the
// kit finds distinct spare equipment/utility objects; nothing auto-attaches.
struct OriginSet { std::string_view id; std::array<uint8_t,4> indexes; };
inline constexpr auto StartingStock = std::array{
    OriginSet{"overworked_coordinator",{1,6,19,27}},
    OriginSet{"repair_shop_tinkerer",{2,13,20,28}},
    OriginSet{"night_shift_cook",{4,9,24,25}},
    OriginSet{"archaeology_dropout",{10,18,22,30}},
    OriginSet{"beast_clinic_assistant",{3,7,11,26}},
    OriginSet{"camping_gear_tester",{8,12,23,0}},
    OriginSet{"dojo_sparring_partner",{14,16,17,0}},
    OriginSet{"raid_party_leader",{5,15,21,29}},
};
constexpr bool CompleteAndUnique() {
    uint32_t mask=0;
    for(const auto& set:StartingStock)for(const uint8_t index:set.indexes){
        if(!index)continue;
        if(index>Count||(mask&(1u<<(index-1))))return false;
        mask|=1u<<(index-1);
    }
    return mask==((1u<<Count)-1u);
}
static_assert(CompleteAndUnique());

// Direct-instance float payload: 21 = library branch; 18 = tile high bit;
// 10..13 = tile low bits. PaintPiece occupies 18 only in the legacy branch.
constexpr uint32_t SurfaceBits(uint32_t index) {
    return index && index<=Count ? (1u<<21) | ((index&15u)<<10u) | ((index&16u)<<14u) : 0;
}
}
