#include "legion_device_combat_common.hlsli"

// Freeze the target and support inputs before parallel action selection.
// Last-life attacks must not suppress the next occupant's first serial.
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i = tid.x;
    if (i >= actorCount) return;
    LegionUnit a = units[i];
    uint r = Row(i);
    work[24u * actorCount + 2u*i] = NoUnit;
    work[24u * actorCount + 2u*i+1u] = NoUnit;
    // Links are not built until the grid dispatch; borrow these two words
    // for the old orientation, avoiding any race with the target turning.
    work[26u*actorCount + i] = asuint(a.facing.x);
    work[ContactHead(i)] = asuint(a.facing.y);
    if (i < (actorCount + 31u) / 32u) work[ActiveMask(i)] = 0u;
    StoreVector(r+18u, a.root);
    work[r+21u] = asuint(a.hp);
    work[r+22u] = (a.medicalDuration > 0.f ? 1u : 0u) | (a.combatFlags & Retired);
    work[r+23u] = asuint(max(0.f, a.actionTime - dt));
    work[r+9u] = 0u;
    work[r+17u] = 0u;
    work[Beneficiaries(i)] = 0u;
    if (step == 1u || work[r] != a.life) {
        if (step != 1u) {
            [loop] for (uint j=0u; j<actorCount; ++j) struck[i*actorCount + j] = 0u;
        }
        work[r] = a.life;
        uint seed = a.slot + 5u*a.squad + 3u*a.id;
        work[r+1u] = asuint(.20f + .08f * float(seed%5u));
        work[r+2u] = asuint(1.1f + .16f * float(seed%7u));
        work[r+3u] = asuint(.65f + .12f * float(seed%6u));
        work[r+4u] = asuint(.35f + .10f * float(seed%4u));
        work[r+5u] = 0u; work[r+8u] = 0u;
        work[r+16u] = 0u;
        if (a.role>=EliteSword && a.role<=EliteArcher) work[r+14u]=0u;
        if (a.role == EliteSword) units[i].mobilityCooldown = .18f + .09f*((a.slot+3u*a.squad)%7u);
        if (a.role == EliteMage) units[i].meteorCooldown = MeteorDelay(a,0u);
    }
    if (step == 1u && (a.role == Healer || a.role == EliteMedic)) {
        uint seed = (a.army+1u)*131u+(a.squad+1u)*977u;
        work[r+14u] = asuint(clockSeconds + 1.2f + Hash01(seed,0x4d454449u)*2.6f);
        work[r+15u] = asuint(clockSeconds + 7.5f + Hash01(seed,0x52455649u)*5.5f);
    }
    if (a.role == EliteSword) {
        work[r+14u]=asuint(max(0.f,asfloat(work[r+14u])-dt));
        [unroll] for (uint n=1u; n<=5u; ++n)
            work[r+n] = asuint(max(0.f,asfloat(work[r+n])-dt));
    }
}
