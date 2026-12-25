#pragma once

#include "CharacterVisualModel.h"
#include "RenderScene.h"
#include "RoadwornEquipment.h"

namespace isekai::character {
// Slots match Tools/AuthorCharacterSurfaceAtlas.mjs and the 4x4 shader atlas.
enum class Surface : uint32_t {
    Flat, Homespun, Wool, Leather, Steel, Wood, Skin, Hair, Fur, Scales,
    IceGlass, Gel, Horn, Apron, Brocade, Blade
};
inline constexpr wchar_t kCharacterAlbedo[] = L"Res/Gameplay/IsekaiSandbox/CharacterSurfaces/PbrLibrary/albedo-srgb.png";
inline constexpr wchar_t kCharacterNormalRoughness[] = L"Res/Gameplay/IsekaiSandbox/CharacterSurfaces/PbrLibrary/normal-linear.png";
inline constexpr wchar_t kCharacterOrm[] = L"Res/Gameplay/IsekaiSandbox/CharacterSurfaces/PbrLibrary/orm-linear.png";

inline PrimitiveRenderDesc CharacterAtlasMaterial() {
    PrimitiveRenderDesc material{};
    material.materialFlags = PrimitiveMaterialFlag_CharacterAtlas;
    material.baseColorTexturePath = kCharacterAlbedo;
    material.normalTexturePath = kCharacterNormalRoughness;
    material.roughnessTexturePath = kCharacterOrm; // t5 carries packed RGB for this family only
    return material;
}
constexpr uint32_t SurfaceFlags(Surface s) noexcept {
    return static_cast<uint32_t>(s) << PrimitiveMaterialFlag_CharacterSurfaceShift;
}
static_assert(SurfaceFlags(Surface::Blade)==PrimitiveMaterialFlag_CharacterSurfaceMask);

constexpr bool IsAuthoredClothPanel(Surface s, uint32_t id) noexcept {
    return id==2 && s==Surface::Homespun;
}

// These are actual base-garment meshes. Hinges, skin and equipment never
// sample a painted cuff, trouser leg, or boot panel by accident.
enum class PaintPiece : uint32_t { None, Sleeve, PantUpper, PantLower, Boot, PantWaist };
constexpr PaintPiece BaseGarmentPaint(Surface s, uint32_t id) noexcept {
    if (s==Surface::Wool) {
        if (id==6||id==9) return PaintPiece::Sleeve;
        if (id==12||id==15) return PaintPiece::PantUpper;
        if (id==13||id==16) return PaintPiece::PantLower;
        if (id==1) return PaintPiece::PantWaist;
    }
    if (s==Surface::Leather && (id==14||id==17||id==64||id==65)) return PaintPiece::Boot;
    return PaintPiece::None;
}
constexpr uint32_t PaintPieceFlags(PaintPiece paint) noexcept {
    return static_cast<uint32_t>(paint)<<PrimitiveMaterialFlag_CharacterPaintPieceShift;
}
static_assert((PaintPieceFlags(PaintPiece::PantWaist)&~PrimitiveMaterialFlag_CharacterPaintPieceMask)==0);

constexpr Surface ExposedSurface(EcsVoxelSpecies species) noexcept {
    if (RetainsActorFur(species)) return Surface::Fur;
    if (species == EcsVoxelSpecies::Lizardfolk) return Surface::Scales;
    if (species == EcsVoxelSpecies::FrostSpirit) return Surface::IceGlass;
    return Surface::Skin;
}
constexpr Surface CharacterPartSurface(ModelPart mesh, uint32_t id,
    EcsVoxelSpecies species, uint32_t equipment, bool compact,
    float authoredRoughness=.78f) noexcept {
    if (mesh==ModelPart::Plane) return Surface::Flat; // ink, face and intentional overlays
    if (mesh==ModelPart::HeroSkull || id==386u) return Surface::Skin;
    if (mesh==ModelPart::HeroHairSweep || mesh==ModelPart::HeroHairNia || mesh==ModelPart::HeroHairLock) return Surface::Hair;
    if (species==EcsVoxelSpecies::Slime) return id==1u ? Surface::Gel : Surface::Flat;
    if (compact) { // far silhouette uses its own part namespace
        if (id==1) return Surface::Homespun;
        if (id==2) return ExposedSurface(species);
        if (id>=3&&id<=6) return Surface::Wool;
        if (id>=7&&id<=9) return (equipment&(4u|0x20u)) ? Surface::Wood : Surface::Steel;
        if (id==10) return Surface::Leather;
        return Surface::Flat;
    }
    if (id>=100&&id<=104) {
        using S=EcsVoxelSpecies;
        switch(species){
        case S::Beastfolk: case S::Foxfolk: return Surface::Fur;
        case S::Lizardfolk: return Surface::Scales;
        case S::FrostSpirit: return Surface::IceGlass;
        case S::Demon: return id==102 ? Surface::Skin : Surface::Horn;
        case S::Orc: return id==100 ? Surface::Skin : id<=102 ? Surface::Horn : Surface::Leather;
        default: return Surface::Skin;
        }
    }
    if (id>=480&&id<=483) return ExposedSurface(species); // solid sword fists and the wrist-to-palm join
    switch(id){
    case 2: case 3: return Surface::Homespun;
    case 4: case 7: case 8: case 10: case 11: case 60: return ExposedSurface(species);
    case 5: return RetainsActorFur(species) ? Surface::Fur : species==EcsVoxelSpecies::FrostSpirit ? Surface::IceGlass : Surface::Hair;
    case 14: case 17: case 64: case 65: case 66: case 146: case 147: case 148: return Surface::Leather;
    case 1: case 6: case 9: case 12: case 13: case 15: case 16: case 61: case 62: case 63:
    case 68: case 360: case 361: case 362: case 363: return Surface::Wool;
    // The weapon art batches intentionally reuse semantic part IDs. Use the
    // authored finish only for these known compound parts, never to infer body material.
    case 18: return mesh==ModelPart::Cylinder&&authoredRoughness>.60f ? Surface::Leather : Surface::Steel;
    case 20: return authoredRoughness>.60f ? Surface::Wood : Surface::Steel;
    case 28: return mesh==ModelPart::Cylinder ? Surface::Leather : Surface::Steel;
    case 19: case 29: return Surface::Blade;
    case 30: case 34: case 35: case 36: case 67: case 140: case 141: case 142: case 143:
    case 144: case 145: return Surface::Steel;
    case 21: case 22: case 23:
        return (equipment&(4u|0x20u)) ? (id==23 ? Surface::Leather : Surface::Wood) : Surface::Flat;
    case 31: case 32: case 33: return Surface::Wood;
    case 149: return Surface::IceGlass;
    case 50: case 51: case 52:
        if (equipment&isekai::equipment::HideVest) return Surface::Leather;
        if (equipment&isekai::equipment::RoadVest) return Surface::Wool;
        return (equipment&0x200u) ? Surface::Apron : Surface::Flat;
    case 53: case 54:
        if (equipment&isekai::equipment::HideVest) return Surface::Leather;
        if (equipment&isekai::equipment::RoadVest) return Surface::Wool;
        return (id==53 && (equipment&0x200u)) ? Surface::Leather : Surface::Flat;
    default: return Surface::Flat;
    }
}

constexpr float SurfaceMetallic(Surface s) noexcept { return s==Surface::Steel||s==Surface::Blade ? .82f : 0.f; }
constexpr float SurfaceRoughness(Surface s) noexcept {
    switch(s){
    case Surface::Homespun: return .86f; case Surface::Wool: return .90f;
    case Surface::Leather: return .63f; case Surface::Steel: return .46f;
    case Surface::Wood: return .70f; case Surface::Skin: return .69f;
    case Surface::Hair: return .66f; case Surface::Fur: return .84f;
    case Surface::Scales: return .54f; case Surface::IceGlass: return .26f;
    case Surface::Gel: return .24f; case Surface::Horn: return .55f;
    case Surface::Apron: return .74f; case Surface::Brocade: return .77f;
    case Surface::Blade: return .32f; default: return .78f;
    }
}
}
