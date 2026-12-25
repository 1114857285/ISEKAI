#pragma once

#include "EcsWorld.h"
#include "PrimitiveMeshFactory.h"

// The underwear/base model is species-owned, not profession-owned. Wearable
// equipment uses the separate equipped-item render path. No props live here.
namespace isekai::character {
using ModelPart = PrimitiveMeshKind;

// Face IDs are independent of armor's old trim range (54–59). These markings
// carry no depth, collision or gameplay state; the physical muzzle is anatomy.
enum class FaceGraphic : uint32_t { LeftEye=370, RightEye, LeftBrow, RightBrow, NoseShadow, Mouth };
inline constexpr float kFaceGraphicOffsetMeters=.0008f;
inline constexpr float kFaceGraphicPitch=1.57079632679f; // Plane +Y -> Head +Z

inline constexpr ModelPart kBaseTunicMesh = ModelPart::CharacterTunic;
inline constexpr float kProxyTorsoY=1.18f;
inline constexpr float kProxyTorsoHeight=.90f;
constexpr float ProxyHeadY(float headHeight) noexcept { return kProxyTorsoY+.5f*kProxyTorsoHeight+.5f*headHeight-.035f; }
constexpr float ProxyArmX(float bodyWidth) noexcept { return bodyWidth*.5f+.067f; }
constexpr DirectX::XMFLOAT3 BaseChestDimensions(EcsVoxelSpecies species) noexcept {
    switch (species) {
    case EcsVoxelSpecies::Halfling: return {.522f,.628f,.350f};
    case EcsVoxelSpecies::Beastfolk: return {.554f,.642f,.350f};
    case EcsVoxelSpecies::Foxfolk: return {.500f,.642f,.314f};
    case EcsVoxelSpecies::Lizardfolk: return {.503f,.650f,.320f};
    case EcsVoxelSpecies::FrostSpirit: return {.472f,.650f,.309f};
    case EcsVoxelSpecies::Demon: return {.550f,.650f,.340f};
    case EcsVoxelSpecies::Goblin: return {.552f,.587f,.351f};
    case EcsVoxelSpecies::Orc: return {.625f,.664f,.375f};
    default: return {.515f,.642f,.330f};
    }
}

constexpr DirectX::XMFLOAT3 SkullDimensions(EcsVoxelSpecies species) noexcept {
    switch(species) {
    case EcsVoxelSpecies::Halfling: return {.42f,.41f,.40f};
    case EcsVoxelSpecies::Beastfolk: return {.39f,.36f,.37f};
    case EcsVoxelSpecies::Foxfolk: return {.35f,.37f,.35f};
    case EcsVoxelSpecies::Lizardfolk: return {.37f,.38f,.42f};
    case EcsVoxelSpecies::FrostSpirit: return {.35f,.39f,.35f};
    case EcsVoxelSpecies::Demon: return {.37f,.38f,.37f};
    case EcsVoxelSpecies::Goblin: return {.46f,.38f,.40f};
    case EcsVoxelSpecies::Orc: return {.43f,.40f,.41f};
    default: return {.36f,.36f,.36f};
    }
}

constexpr DirectX::XMFLOAT3 HairDimensions(const DirectX::XMFLOAT3& skull, uint32_t seed) noexcept {
    const float height[] = {.092f,.140f,.108f,.120f};
    return {skull.x+.014f,height[(seed>>5)&3u],skull.z+.016f};
}

// Legacy ambient jobs contain implicit carry poses, but no actual equipment
// object. With nothing in the hand, use the ordinary movement pose. A real
// restraint is a gameplay state, not cosmetic occupation baggage.
constexpr EcsAmbientNpcLocomotionStyle BaseLocomotionStyle(EcsAmbientNpcLocomotionStyle style, bool restrained) noexcept {
    if (!restrained && (style==EcsAmbientNpcLocomotionStyle::CarryCase||style==EcsAmbientNpcLocomotionStyle::Holding))
        return EcsAmbientNpcLocomotionStyle::Standard;
    return style;
}

constexpr bool RetainsActorFur(EcsVoxelSpecies species) noexcept {
    return species==EcsVoxelSpecies::Beastfolk||species==EcsVoxelSpecies::Foxfolk;
}
}
