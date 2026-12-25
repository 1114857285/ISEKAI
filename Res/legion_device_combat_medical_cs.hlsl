#include "legion_device_combat_common.hlsli"

// Single writer per recipient. Pulses are replayed in caster order, not the
// nondeterministic order in which the issuing lanes reached the atomic.
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i=tid.x, count=counters[PulseCount];
    if (i>=unitCount || count==0u) return;
    LegionUnit a=units[i];
    if (a.combatFlags & Retired) return;
    uint next=0u;
    [loop] for (uint p=0u; p<count; ++p) {
        uint caster=NoUnit;
        [loop] for (uint q=0u; q<count; ++q) {
            uint index=work[PulseList(q)];
            if (index>=next) caster=min(caster,index);
        }
        if (caster==NoUnit) break;
        next=caster+1u;
        if (units[caster].army!=a.army || units[caster].side!=a.side) continue;
        uint r=Row(caster);
        bool revive=work[r+17u]==2u;
        bool elite=units[caster].role==EliteMedic;
        float radius=revive?10.5f:elite?18.f:14.f;
        if (length(a.root-LoadVector(r+10u))>radius) continue;
        float before=a.hp;
        if (revive) {
            if (a.hp>0.f || a.deadTime<.70f) continue;
            a.life=max(1u,a.life+1u); a.hp=max(1.f,a.maxHp*.42f); a.deadTime=0.f;
            a.root.y=max(a.root.y,a.slotPosition.y+.03f); a.facing=SafeDir(a.front,float2(0.f,1.f));
            a.stun=0.f; a.hitStop=0.f; a.hitFlash=0.f; a.invulnerable=.85f; a.reviveTime=1.10f;
            a.target=NoUnit; a.targetLife=0u; a.actionTarget=NoUnit; a.actionLife=0u;
            a.action=0u; a.actionTime=0.f; a.actionDuration=0.f; a.fired=0u; a.combo=0u; a.comboRemaining=0.f;
            a.cooldown=max(.55f,a.cooldown); a.mobilityTime=0.f; a.airVelocity=0.f;
            a.airTime=0.f; a.airRemaining=0.f; a.landingTime=0.f; a.reactionTime=0.f;
            a.velocity=0.f; a.desiredSpeed=0.f; a.direction=0.f; a.disengage=0.f;
            a.medicalDuration=0.f; a.medicalTime=0.f; a.medicalTarget=NoUnit;
            a.guard=0.f; a.morale=max(.72f,a.morale); a.blood=0.f;
            a.combatFlags&=0x01ffffffu;
        } else {
            if (a.hp<=0.f || a.maxHp<=.001f || a.hp>=a.maxHp-.01f) continue;
            a.hp=min(a.maxHp,a.hp+a.maxHp*asfloat(work[r+13u]));
            a.morale=saturate(a.morale+(elite?.12f:.07f));
        }
        InterlockedAdd(work[Beneficiaries(caster)],1u);
        CombatEvent(revive?6u:5u,caster,i,units[caster].serial,a.root+float3(0,.72f,0),
            revive?a.hp:a.hp-before,float3(0,1,0),0u,units[caster].life,a.life,0u,work[r+13u]);
    }
    // Only a dead non-caster can change life. Heal does not rewrite the fields
    // read by peer recipients of the same pulse.
    if (a.life!=units[i].life) units[i]=a;
    else { units[i].hp=a.hp; units[i].morale=a.morale; }
}
