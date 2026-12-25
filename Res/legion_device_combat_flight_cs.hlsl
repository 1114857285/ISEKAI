#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_trace.hlsli"

[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint slot=tid.x;
    if (slot>=shotCapacity) return;
    if (shots[slot].alive!=1u) return;
    LegionShot p=shots[slot];
    p.remaining-=dt;
    if (p.remaining<=0.f) { shots[slot].alive=0u; return; }
    p.previous=p.position;
    p.velocity.y-=max(0.f,p.gravity)*dt;
    p.position+=p.velocity*dt;
    shots[slot]=p;
    uint row=ImpactRow(slot);
    float remaining=asfloat(work[row+6u])-dt;
    if (remaining<=0.f) {
        // Only the pulse enters the existing presentation queue. No projectile
        // transform is read back between pulses or fed back into simulation.
        CombatEvent(12u,p.source,NoUnit,p.serial,p.position,p.damage,p.velocity,
            p.action,p.sourceLife,0u,p.kind,slot);
        remaining=asfloat(work[row+5u]);
    }
    work[row+6u]=asuint(remaining);
    InterlockedAdd(counters[ShotCount],1u);
    ShotContact contact=TraceFlight(p);
    if (contact.t>1.f) return;
    work[row]=asuint(contact.t); work[row+1u]=contact.target; work[row+2u]=contact.plate;
    uint index;
    InterlockedAdd(counters[ImpactCount],1u,index);
    work[ImpactList(index)]=slot;
}
