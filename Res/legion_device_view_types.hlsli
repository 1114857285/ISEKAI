#ifndef ISEKAI_LEGION_DEVICE_VIEW
#define ISEKAI_LEGION_DEVICE_VIEW

// Shared scalar-packed StructuredBuffer layouts, never cbuffer structs.
// Slots 0..18 match EcsCombatActionId. Locomotion and reaction overlays
// follow; each entry points to a variable-length sequence of rigid poses.
#ifdef __cplusplus
#include <DirectXMath.h>
namespace LegionDeviceView {
using uint = uint32_t;
using float4 = DirectX::XMFLOAT4;
#endif
static const uint Walk = 19, Run = 20, Guard = 21, GuardWalk = 22, GuardRun = 23;
static const uint Recover = 24, Support = 25, Fall0 = 26, ReviveCast = 30;
static const uint ShieldContact = 31, Flight = 32, Landing = 33;
// Front reaction/revive keep the existing base slots 12 and 24. The other
// three are ordered Right, Back, Left, matching CharacterImpactPresentation.
static const uint HitRight = 34, RecoverRight = 37, DirectionalStride = 40, Stride = DirectionalStride;
static const uint PaletteSize = 14, ShotKinds = 6;
struct Outfit {
    uint id, generation, clips, brokenClips;
    float phaseOffset, scale, walkEnd, runStart;
    float fallDuration, reviveDuration; uint fallVariant, elite;
    float idleCycle, guardCycle; uint defeatBySide; float arrowScale;
};
struct Range { uint first, count; };
struct LocalPart {
    // Rows of the linear map followed by one translation component.
    float4 x, y, z;
    uint style;
};
struct Style {
    float4 color;
    float metallic, roughness, alpha, tiling;
    uint bin, tint, flags, atlasFlags;
    uint partId, weapon;
};
struct Packet {
    float4 right, up, forward;
    uint first, count, next; float t;
    uint second, secondNext; float u, mixWeight;
    float blood; uint stainSeed, appearance, boundsClass; // actor elite flag, or EcsProjectileKind for shots
};
#ifdef __cplusplus
static_assert(sizeof(Outfit) == 64 && sizeof(Range) == 8 && sizeof(LocalPart) == 52);
static_assert(sizeof(Style) == 56 && sizeof(Packet) == 96);
}
#endif
#endif
