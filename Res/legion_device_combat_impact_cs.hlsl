#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_trace.hlsli"
#include "legion_device_combat_damage.hlsli"

// Single workgroup. The compact queue is processed in release order. Geometry
// is re-queried if an earlier hit invalidated a candidate, but not for misses.
groupshared uint splashSlots[4097];
groupshared uint winners[36];
groupshared uint affected;
groupshared uint currentSlot;
groupshared uint excluded;
groupshared float3 epicenter;
groupshared uint maxHits;
groupshared uint queueCount;

uint Earliest(uint ordinal, uint count) {
    uint bestIndex=ordinal;
    uint2 best=uint2(NoUnit,NoUnit);
    [loop] for (uint n=ordinal; n<count; ++n) {
        uint slot=work[ImpactList(n)];
        uint2 stamp=uint2(shots[slot].created,shots[slot].source);
        if (stamp.x<best.x || (stamp.x==best.x && stamp.y<best.y)) { best=stamp; bestIndex=n; }
    }
    uint selected=work[ImpactList(bestIndex)];
    work[ImpactList(bestIndex)]=work[ImpactList(ordinal)];
    return selected;
}

void ResolveDirect(uint slot) {
    currentSlot=slot;
    affected=0u; maxHits=0u; excluded=NoUnit; epicenter=0.f;
    LegionShot shot=shots[slot];
    uint row=ImpactRow(slot);
    ShotContact hit;
    hit.t=asfloat(work[row]); hit.target=work[row+1u]; hit.plate=work[row+2u];
    if (hit.target!=NoUnit) {
        LegionUnit b=units[hit.target];
        if (b.hp<=0.f || (hit.plate!=0u && (b.invulnerable>0.f || !ReadyGuard(b)))) hit=TraceFlight(shot);
    }
    if (hit.t>1.f) return;
    float3 center=lerp(shot.previous,shot.position,hit.t);
    shots[slot].position=center;
    uint life=0u;
    if (hit.target!=NoUnit) {
        life=units[hit.target].life;
        // Like the CPU: an iframe ignores a body at the reached position.
        // It neither consumes the projectile nor grants an area hit.
        if (units[hit.target].invulnerable>0.f) return;
        if (!CommitImpact(hit.target,shot,center,hit.plate!=0u,false,slot)) return;
        if (!hit.plate) excluded=hit.target;
    }
    shots[slot].alive=0u;
    // Flight counted this slot before the ordered contact pass. Only a
    // committed impact consumes it; ignored/invalidated contacts keep flying.
    InterlockedAdd(counters[ShotCount],0xffffffffu);
    epicenter=center; maxHits=min(36u,shot.splashLimit);
    CombatEvent(10u,shot.source,hit.target,shot.serial,center,shot.splashRadius,shot.velocity,
        shot.action,shot.sourceLife,life,shot.kind,slot);
}

[numthreads(64,1,1)]
void main(uint lane : SV_GroupIndex) {
    if (lane==0u) queueCount=counters[ImpactCount];
    GroupMemoryBarrierWithGroupSync();
    uint count=queueCount;
    [loop] for (uint n=0u; n<count; ++n) {
        if (lane==0u) ResolveDirect(Earliest(n,count));
        AllMemoryBarrierWithGroupSync();
        LegionShot p=shots[currentSlot];
        if (maxHits>0u) {
            float radius2=p.splashRadius*p.splashRadius;
            [loop] for (uint i=lane; i<actorCount; i+=64u) {
                if (i==excluded || i==p.source || units[i].side==p.side ||
                    units[i].hp<=0.f || units[i].invulnerable>0.f) continue;
                float3 offset=units[i].root-epicenter;
                if (dot(offset,offset)>radius2) continue;
                if (!HasSight(epicenter,HurtCenter(units[i]),units[p.source].id,units[i].id)) continue;
                uint index;
                InterlockedAdd(affected,1u,index);
                splashSlots[index]=i;
            }
        }
        GroupMemoryBarrierWithGroupSync();
        // Sort by count of closer candidates; this works on the actual local
        // set, does not truncate before occlusion, and breaks equal distances
        // with the stable roster row, not the order of InterlockedAdd.
        [loop] for (uint k=lane; k<affected; k+=64u) {
            uint j=splashSlots[k];
            uint rank=0u;
            float3 offset=units[j].root-epicenter;
            float d=dot(offset,offset);
            [loop] for (uint q=0u; q<affected && rank<maxHits; ++q) {
                uint other=splashSlots[q];
                float3 separation=units[other].root-epicenter;
                float d2=dot(separation,separation);
                if (d2<d || (d2==d && other<j)) ++rank;
            }
            if (rank<maxHits) winners[rank]=j;
        }
        GroupMemoryBarrierWithGroupSync();
        if (lane<min(maxHits,affected)) CommitImpact(winners[lane],p,epicenter,false,true,currentSlot);
        // Before consuming the next shot every lane must see invalidations,
        // damage, interrupted actions and shield changes from this one.
        AllMemoryBarrierWithGroupSync();
    }
}
