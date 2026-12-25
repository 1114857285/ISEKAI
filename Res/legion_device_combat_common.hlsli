#ifndef ISEKAI_LEGION_DEVICE_COMBAT_COMMON
#define ISEKAI_LEGION_DEVICE_COMBAT_COMMON
#define LEGION_DEVICE_EVENTS
#include "legion_device_combat_types.hlsli"
#include "legion_resident_motion_math.hlsli"
#include "legion_resident_projectile_world_math.hlsli"
StructuredBuffer<LegionCombatDef> actions : register(t2);
StructuredBuffer<LegionBladeSample> poses : register(t3);
StructuredBuffer<LegionHeroPose> playerPose : register(t4);
RWStructuredBuffer<LegionUnit> units : register(u0);
RWStructuredBuffer<LegionShot> shots : register(u1);
RWStructuredBuffer<uint> struck : register(u4);
RWStructuredBuffer<uint> work : register(u5);

// 48*A + 8*S uints. Integer links never outlive their phase. u4 tracks last
// *action* per attacker/victim, not last attacker per victim (simultaneous hits).
static const uint NoUnit = 0xffffffffu;
static const uint Ranged = 1u, Punch = 2u, Sweep = 4u, Shield = 8u, Skilled = 16u,
    Retired = 32u, Magic = 64u, Timber = 128u, AuthoredTravel = 4096u;
static const uint EnemyShot = 11u, React = 12u, Death = 13u, PlayerShot = 14u;
static const uint Dash = 15u, Slam = 16u, Whirl = 17u, Retreat = 18u;
static const uint Healer = 4u, Mage = 6u, EliteSword = 7u, EliteMage = 8u, EliteArcher = 9u, EliteMedic = 10u;
static const uint PulseCount = 8u, ContactCount = 9u, ImpactCount = 10u,
    ShotOverflow = 11u, ContactOverflow = 12u, ShotCount = 13u, DamageCount = 14u,
    DeathCount = 15u, ReleaseCount = 16u, BlockCount = 17u;
uint Row(uint i) { return 24u * i; }
uint Head(int2 cell) {
    uint h = (asuint(cell.x) * 0x9e3779b9u) ^ (asuint(cell.y) * 0x85ebca6bu);
    return 24u * actorCount + ((h ^ (h >> 16u)) % (actorCount * 2u));
}
int2 Cell(float2 position) { return int2(floor(position * .25f)); }
uint NextUnit(uint i) { return work[26u * actorCount + i]; }
uint ContactHead(uint i) { return 27u * actorCount + i; }
uint PulseList(uint i) { return 28u * actorCount + i; }
uint ActiveMask(uint word) { return 29u * actorCount + word; }
uint ContactNode(uint slot) { return 30u * actorCount + 2u * slot; }
uint ImpactList(uint i) { return 48u * actorCount + i; }
uint ImpactRow(uint i) { return 48u * actorCount + shotCapacity + i * 7u; }
uint Beneficiaries(uint caster) { return 48u * actorCount + 8u * shotCapacity + caster; }
void StoreVector(uint p, float3 v) {
    work[p] = asuint(v.x); work[p+1u] = asuint(v.y); work[p+2u] = asuint(v.z);
}
float3 LoadVector(uint p) { return asfloat(uint3(work[p], work[p+1u], work[p+2u])); }
float3 FrozenRoot(uint i) { return LoadVector(Row(i) + 18u); }
float FrozenHp(uint i) { return asfloat(work[Row(i) + 21u]); }
float2 SafeDir(float2 v, float2 fallback) {
    float l = dot(v,v);
    return l > 1.e-6f ? v * rsqrt(l) : fallback;
}
float3 XYZ(float2 v) { return float3(v.x, 0.f, v.y); }
float3 Basis(float2 facing, float3 p) {
    return float3(facing.y * p.x + facing.x * p.z, p.y, facing.y * p.z - facing.x * p.x);
}
float3 LocalDelta(float2 facing, float3 v) { return Basis(float2(-facing.x, facing.y), v); }
float3 HurtCenter(LegionUnit u) { return u.root + Basis(u.facing, u.hurtOffset); }
float Hash01(uint v, uint salt) {
    uint x = v ^ (salt * 0x9E3779B9u);
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return float(x & 65535u) / 65535.f;
}
float MeteorDelay(LegionUnit a, uint serial) {
    return 1.f + Hash01(a.id ^ (a.slot * 0x85ebca6bu) ^ (a.squad * 0xc2b2ae35u), serial + 73u);
}
bool IsShooter(uint action) {
    return action == EnemyShot || action == PlayerShot || action == 23u || action == 40u || action == 41u;
}
bool IsAttack(uint action) {
    return action > 0u && action <= 41u && action != 6u && action != React && action != Death &&
        action != 24u && action != 39u;
}
bool ReadyGuard(LegionUnit a) {
    return a.hp > 0.f && (a.combatFlags & Shield) && a.shieldHp > 0.f && a.shieldMax > 0.f &&
        a.action == 0u && a.stun <= 0.f && a.airRemaining <= 0.f && a.reviveTime <= 0.f &&
        ((a.stateFlags & 1u) ? a.guard > 0.f && a.grounded > 0.f : !(a.combatFlags & Ranged));
}
bool ValidEnemy(uint index, uint life, uint side) {
    if (index >= actorCount) return false;
    return FrozenHp(index) > 0.f && units[index].side != side && units[index].life == life;
}
float AttackReach(LegionUnit a, uint action, uint target, float2 dir) {
    float authored=max(.25f,a.attackRange);
    if (action>20u || IsShooter(action)) return authored;
    LegionBladeSample sample0=poses[a.bladeSet+action*17u];
    if (!sample0.count) return authored;
    float2 facing=asfloat(uint2(work[26u*actorCount+target],work[ContactHead(target)]));
    float3 localDir=LocalDelta(facing,XYZ(dir));
    float support=dot(abs(localDir),units[target].hurtHalf)-dot(localDir,units[target].hurtOffset);
    return min(authored,max(0.f,sample0.reach+support-.08f));
}
bool HasSight(float3 a, float3 b, uint source, uint destination) {
    float3 v = b - a;
    float len = length(v);
    if (len <= .001f) return true;
    float3 d = v / len;
    [branch] if (SiegeWorld(worldCount))
        return SiegeWorldHit(a,b,d,len,source,destination)>=len-.001f;
    [loop] for (uint j = 0u; j < worldCount; ++j) {
        MotionBody wall = motionBodies[j];
        if (wall.role != 1u || (wall.ownerHi == 0u && (wall.ownerLo == source || wall.ownerLo == destination))) continue;
        float t; float3 n;
        if (LegionWorldRayBox(a, d, len, wall.center, wall.half, t, n) && t < len - .001f) return false;
    }
    return true;
}
void CombatEvent(uint kind, uint source, uint target, uint serial, float3 pos, float amount,
    float3 dir, uint action, uint sourceLife, uint targetLife, uint flags, uint aux) {
    LegionEvent e;
    e.kind = kind; e.source = source; e.target = target; e.serial = serial;
    e.position = pos; e.amount = amount; e.direction = dir; e.action = action;
    e.sourceLife = sourceLife; e.targetLife = targetLife; e.flags = flags; e.aux = aux;
    EmitLegionEvent(e);
}
#endif
