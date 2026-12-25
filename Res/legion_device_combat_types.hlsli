#ifndef ISEKAI_LEGION_DEVICE_COMBAT_TYPES
#define ISEKAI_LEGION_DEVICE_COMBAT_TYPES
#include "legion_device_abi.hlsli"
#ifdef __cplusplus
#include <cstddef>
#include <vector>
class EcsWorld;
struct EcsEntity;
struct EcsHitboxComponent;
struct EcsCombatWeaponPose;
namespace LegionDevice {
#endif

// Immutable action data. Built once from the same loaded definitions as ECS.
struct LegionCombatDef {
    float duration, startup, active, recovery;
    float damage, knockback, stun, protection;
    float3 center; float hitStop;
    float3 extent; float committedDistance;
    float committedEnd, iframeStart, iframeEnd, stamina;
};

// The simulation and the draw pass use the same row. Only alive == 1 is drawable.
// sourceLife and serial belong to the release, not the owner's current life.
struct LegionShot {
    float3 position; uint alive;
    float3 velocity; uint kind;
    float3 previous; float radius;
    uint source, sourceLife, serial, side;
    float damage, knockback, stun, protection;
    float remaining, gravity, splashRadius, splashScale;
    uint splashLimit, action, created, flags;
    float3 origin; float hitStop;
};

// 17 samples per action. Action 0 is the 9 raised guard poses, with
// base0/tip0/base1/tip1 = origin/right/up/forward in actor space.
struct LegionBladeSample {
    float3 base0; float radius0;
    float3 tip0; float reach;
    float3 base1; float radius1;
    float3 tip1; uint count;
};

// One controller only. Do not cache the player's equipment in the soldier
// pose atlas: inventory can change while a field battle stays resident.
// Samples are the same world-space, ordered 120 Hz edges used by ECS.
struct LegionHeroPose {
    LegionCombatDef strike;
    LegionBladeSample guard;
    float3 direction; float worldStop;
    uint serial, sampleCount, flags; float reach;
    float3 visibleGuard; uint attack;
    LegionBladeSample edge[14];
};

#ifdef __cplusplus
static_assert(sizeof(LegionShot) == 128 && sizeof(LegionCombatDef) == 80);
static_assert(sizeof(LegionBladeSample) == 64);
static_assert(sizeof(LegionHeroPose) == 1088 && offsetof(LegionHeroPose,edge) == 192);
void CaptureHeroStrike(EcsWorld& w, const EcsHitboxComponent& source,
    const EcsCombatWeaponPose* samples, std::size_t count, float stop);
void BuildLegionHeroGuard(EcsWorld& world, EcsEntity hero, LegionUnit& input, LegionHeroPose& pose);
std::vector<LegionCombatDef> BuildLegionDeviceCombatDefinitions();
std::vector<LegionBladeSample> BuildLegionDeviceBlades(EcsWorld& world,
    const std::vector<EcsEntity>& roster, std::vector<LegionUnit>& seeds);
}
#endif
#endif
