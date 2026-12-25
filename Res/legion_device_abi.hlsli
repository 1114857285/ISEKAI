// Shared, scalar-packed D3D12 StructuredBuffer ABI. Root constants are 16 DWORDs.
// The soldier array never changes order during a visit. The final row is player input.
#ifndef ISEKAI_LEGION_DEVICE_ABI
#define ISEKAI_LEGION_DEVICE_ABI
#ifdef __cplusplus
#include <cstdint>
#include <DirectXMath.h>
namespace LegionDevice {
using uint = std::uint32_t;
using float2 = DirectX::XMFLOAT2;
using float3 = DirectX::XMFLOAT3;
#endif

struct LegionUnit {
    float3 root; uint id;
    uint generation, life, role, side;
    float2 facing, velocity;
    float hp, maxHp, phase, deadTime;
    uint action; float actionTime, actionDuration, stun;
    float hitFlash, guard, reviveTime, blood;
    float2 direction; float desiredSpeed, travelLimit;
    float acceleration, braking, probeInterval, probeTimer;
    float3 halfExtent; float centerOffset;
    float radius, height, offsetY, minNormalY;
    float probeUp, probeDown, snapUp, snapDown;
    float3 airVelocity; float airTime;
    float airRemaining, groundY, landingTime, grounded;
    float3 startRoot; uint stateFlags;
    float2 reaction; float reactionTime, reactionSpeed;
    uint target, targetLife, squad, targetSquad;
    float attackRange, preferredDistance, attackCooldown, cooldown;
    float shieldHp, shieldMax, invulnerable, armor;
    float damageScale, moveSpeed, repositionChance, skill;
    uint actionTarget, actionLife, serial, fired;
    uint slot, combo, arrows, combatFlags;
    float meteorCooldown, medicalCooldown, comboRemaining, hitStop;
    float projectileDamage, projectileSpeed, projectileRadius, projectileLifetime;
    float launchHeight, launchForward, shieldPulse, attackScale;
    uint lastAttacker, lastSerial, medicalTarget, medicalLife;
    float medicalTime, medicalDuration, mobilityTime, mobilityCooldown;
    float3 slotPosition; float slotRadius;
    float2 front; float depth, hold;
    float refreshInterval, refresh, turnSpeed, backoff;
    float strafeSpeed, morale, resolve, disengage;
    uint army, unitFlags, nearby, contacts;
    float2 push; float contactScale, advance;
    float2 intent; float intentHold, maxStamina;
    float stamina, staminaRegen, staminaDelay, scale;
    float3 hurtOffset; uint bladeSet;
    float3 hurtHalf; float trailInterval;
};

// Siege directors supply appointments and the occasional traversal lease,
// never an integrated ordinary soldier position. 48 bytes per castle actor.
struct SiegeOrder {
    float3 destination; uint flags;
    float3 motorRoot; float healthCeiling;
    float2 motorFront; uint enemyRow; uint availableArrows;
};
#ifdef __cplusplus
static_assert(sizeof(SiegeOrder)==48);
#elif !defined(LEGION_DEVICE_STRUCTS_ONLY)
StructuredBuffer<SiegeOrder> siegeOrders : register(t6);
#endif

struct LegionEvent {
    uint kind, source, target, serial;
    float3 position; float amount;
    float3 direction; uint action;
    uint sourceLife, targetLife, flags, aux;
};

#ifdef __cplusplus
static_assert(sizeof(LegionUnit)==36*16 && sizeof(LegionEvent)==64);
struct Constants {
#elif !defined(LEGION_DEVICE_STRUCTS_ONLY)
cbuffer LegionStep : register(b0) {
#endif
#if defined(__cplusplus) || !defined(LEGION_DEVICE_STRUCTS_ONLY)
    uint unitCount, actorCount, worldCount, hardCount;
    uint step, visit, shotCapacity, eventCapacity;
    float dt, clockSeconds; uint fieldFlags, allyCount;
    uint squadCount, passId, batchBase, batchSize;
};
#endif
#ifdef __cplusplus
static_assert(sizeof(Constants)==64);
}
#elif defined(LEGION_DEVICE_EVENTS)
RWStructuredBuffer<LegionEvent> events : register(u2);
RWStructuredBuffer<uint> counters : register(u3);
void EmitLegionEvent(LegionEvent e) {
    uint dst;
    InterlockedAdd(counters[0], 1u, dst);
    if (dst < eventCapacity) events[dst] = e;
    else InterlockedAdd(counters[1], 1u);
}
#endif
#endif
