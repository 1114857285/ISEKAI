// AI_NAV_LEGION_DEVICE. One native simulation tick = one ordered sequence on
// the DIRECT command list. Host input is a single hero row after admission.
#define LEGION_DEVICE_EVENTS
#include "legion_device_combat_types.hlsli"
StructuredBuffer<LegionUnit> controller : register(t0);
StructuredBuffer<LegionUnit> birth : register(t3);
RWStructuredBuffer<LegionUnit> units : register(u0);
RWStructuredBuffer<LegionShot> shots : register(u1);
RWStructuredBuffer<uint> lastContact : register(u4);
RWStructuredBuffer<uint> scratch : register(u5);
RWStructuredBuffer<uint> lifecycle : register(u7);

[numthreads(64,1,1)]
void Initialize(uint i:SV_DispatchThreadID) {
    // One-time empty journals; this is not a per-frame N² pass.
    for(uint k=i;k<actorCount*actorCount;k+=16384u) lastContact[k]=0;
    for(uint j=i;j<48u*actorCount+8u*shotCapacity;j+=16384u) scratch[j]=0;
    if(i<shotCapacity) shots[i]=(LegionShot)0;
    if(i<16) lifecycle[i]=0;
}

[numthreads(64,1,1)]
void ResetStep(uint i:SV_DispatchThreadID) {
    if(i<48) counters[i]=(i==7)?step:0;
    if(i>=actorCount)return;
    LegionUnit a=units[i];
    if ((fieldFlags&2u)!=0u) {
        SiegeOrder order=siegeOrders[i];
        // Siege has no regeneration or reinforcement. External station fire
        // can lower, never restore, a newer device health value.
        a.hp=min(a.hp,max(0.f,order.healthCeiling));
        if(i<unitCount) {
            a.stateFlags=(a.stateFlags&~0x10000u)|((order.flags&4u)?0x10000u:0u);
            if(order.flags&4u) {
                a.root=order.motorRoot; a.facing=order.motorFront;
                a.velocity=0.f; a.reactionTime=0.f;
            }
            if(order.flags&8u) a.combatFlags|=1u;
            else a.combatFlags&=~1u;
            if(a.arrows!=0xffffffffu) a.arrows+=order.availableArrows;
        }
    }
    a.startRoot=a.root;
    if(i==unitCount) {
        // The real controller supplies commands. Never overwrite a newer
        // device hit with health copied back to the UI two frames ago.
        LegionUnit input=controller[0];
        a.root=input.root; a.facing=input.facing; a.guard=input.guard;
        a.action=input.action; a.actionTime=input.actionTime;
        a.actionDuration=input.actionDuration;
        if (a.serial!=input.serial) { a.fired=0; a.serial=input.serial; }
        a.stamina=input.stamina; a.damageScale=input.damageScale; a.armor=input.armor;
        if(input.shieldMax>0 && a.shieldMax<=0) a.shieldHp=input.shieldHp;
        a.shieldMax=input.shieldMax; a.combatFlags=input.combatFlags;
        a.hurtOffset=input.hurtOffset; a.hurtHalf=input.hurtHalf;
        a.grounded=input.grounded;
        if(input.combatFlags&(1u<<24)) {
            a.slotPosition=input.slotPosition; a.airVelocity=input.airVelocity;
            a.projectileSpeed=input.projectileSpeed;
            a.trailInterval=input.trailInterval;
            a.projectileDamage=input.projectileDamage; a.projectileRadius=input.projectileRadius;
            a.projectileLifetime=input.projectileLifetime;
            a.launchHeight=input.launchHeight; a.launchForward=input.launchForward;
            a.attackCooldown=input.attackCooldown; a.cooldown=input.cooldown+dt;
            a.attackRange=input.attackRange; a.attackScale=input.attackScale;
        }
        if (a.action==6) a.invulnerable=max(a.invulnerable,input.invulnerable);
    }
    a.invulnerable=max(0.0,a.invulnerable-dt);
    a.reviveTime=max(0.0,a.reviveTime-dt);
    a.stun=max(0.0,a.stun-dt);
    a.hitFlash=max(0.0,a.hitFlash-dt);
    // As in the native selection loop, a committed attack or queued meteor
    // owns its target; do not spend the next acquisition timer while bound.
    if (a.actionTarget>=actorCount || (a.action==0u && a.comboRemaining<=0.f))
        a.refresh=max(0.0,a.refresh-dt);
    a.cooldown=max(0.0,a.cooldown-dt);
    if(a.hp<=0) a.deadTime+=dt;
    units[i]=a;
}

void Reinforce(uint side,uint begin,uint count) {
    if(count==0u)return;
    uint alive=0;
    [loop] for(uint j=0;j<count;++j) if(units[begin+j].hp>0) ++alive;
    if(alive>=count*9u/10u)return;
    uint cursor=lifecycle[side];
    uint remaining=clamp(count/80u,8u,24u);
    [loop] for(uint n=0;n<count && remaining>0;++n) {
        const uint i=begin+cursor;
        cursor=(cursor+1u)%count;
        if(units[i].hp>0) continue;
        LegionUnit a=birth[i];
        a.life=units[i].life+1u;
        a.serial=units[i].serial+1u;
        a.root=a.slotPosition; a.root.y+=0.03;
        a.startRoot=a.root; a.invulnerable=0.85;
        a.reviveTime=1.10; a.hp=a.maxHp; a.deadTime=0; a.velocity=0;
        units[i]=a;
        LegionEvent e=(LegionEvent)0;
        e.kind=6; e.source=i; e.target=i; e.targetLife=a.life; e.sourceLife=a.life;
        e.amount=a.hp; e.position=a.root; e.serial=a.serial;
        EmitLegionEvent(e);
        --remaining;
    }
    lifecycle[side]=cursor;
}

[numthreads(1,1,1)]
void Recycle() {
    float elapsed=asfloat(lifecycle[2])+dt;
    if(elapsed>=0.22) {
        elapsed=fmod(elapsed,0.22);
        Reinforce(0,0,allyCount);
        Reinforce(1,allyCount,unitCount-allyCount);
    }
    lifecycle[2]=asuint(elapsed);
}

[numthreads(64,1,1)]
void Publish(uint i:SV_DispatchThreadID) {
    if(i>=actorCount)return;
    LegionUnit a=units[i];
    if(!all(isfinite(a.root)) || !all(isfinite(a.velocity)) || !isfinite(a.hp) || !a.id || !a.life)
        InterlockedAdd(counters[6],1);
    if(i==unitCount) {
        counters[2]=asuint(a.hp); counters[3]=asuint(a.shieldHp);
    } else if(a.hp>0) {
        InterlockedAdd(counters[4+a.side],1);
        // The director needs changes of station, not skeletons or an ECS
        // mirror. Refresh quiet posts slowly; refresh moving soldiers at
        // most every other tick and always publish a stopped appointment.
        if((fieldFlags&2u)!=0u && (a.stateFlags&0x10000u)==0u &&
            (step==1u || ((step+i)&15u)==0u || (((step+i)&1u)==0u &&
             (any(a.velocity!=0.f)||any(a.root!=a.startRoot)||a.stun>0.f)))) {
            LegionEvent e=(LegionEvent)0;
            e.kind=16u; e.source=i; e.sourceLife=a.life; e.serial=step;
            e.position=a.root; e.amount=a.groundY;
            e.direction=float3(a.velocity,atan2(a.facing.x,a.facing.y));
            e.flags=a.grounded>0.f?1u:0u; e.aux=a.arrows;
            e.action=a.action; e.target=a.target;
            EmitLegionEvent(e);
        }
    }
}

// One reduction, not an ECS transform mirror. A player's lock needs the best
// score, the current target (including break grace), and its angular neighbours.
// The controller's unused formation lanes carry lock range, angular weight and
// the previously selected dense row. Keep all positions in the same retirement.
groupshared float3 focusKeys[128];
groupshared uint3 focusRows[128];
groupshared uint focusCounts[128];

[numthreads(128,1,1)]
void QueryFocus(uint lane:SV_GroupIndex) {
    LegionUnit hero=controller[0];
    if(hero.slotRadius<=0 || hero.hp<=0) return;
    const float radiusSq=hero.slotRadius*hero.slotRadius;
    const uint current=hero.target;
    const float tau=6.28318530718;
    const float yaw=atan2(hero.facing.x,hero.facing.y);
    float angle=0;
    bool locked=false;
    if (current>=allyCount && current<unitCount) {
        LegionUnit last=units[current];
        float2 xz=last.root.xz-hero.root.xz;
        angle=atan2(xz.x,xz.y);
        locked=last.hp>0 && dot(xz,xz)<=radiusSq;
    }
    float3 best=1.e30f;
    uint3 ids=0xffffffffu;
    uint matches=0;
    for(uint i=allyCount+lane;i<unitCount;i+=128) {
        LegionUnit a=units[i];
        float2 v=a.root.xz-hero.root.xz;
        float d=dot(v,v);
        if(a.hp<=0 || d>radiusSq) continue;
        ++matches;
        float bearing=atan2(v.x,v.y);
        float delta=abs(bearing-yaw);
        delta=min(delta,tau-delta);
        float turn=bearing-angle;
        float3 keys=float3(d+delta*delta*radiusSq*hero.hold,1.e30f,1.e30f);
        if(locked && i!=current) {
            keys.y=turn<0 || (turn==0 && i<current) ? -turn : tau-turn;
            keys.z=turn>0 || (turn==0 && i>current) ? turn : tau+turn;
        }
        ids=keys<best ? uint3(i,i,i) : ids;
        best=min(best,keys);
    }
    focusKeys[lane]=best;
    focusRows[lane]=ids;
    focusCounts[lane]=matches;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint k=64;k>0;k>>=1) {
        if(lane<k) {
            float3 rhs=focusKeys[lane+k];
            uint3 rows=focusRows[lane+k];
            ids=(rhs<best || (rhs==best && rows<ids)) ? rows : ids;
            best=min(best,rhs);
            focusKeys[lane]=best; focusRows[lane]=ids;
            focusCounts[lane]+=focusCounts[lane+k];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane==0) counters[18]=focusCounts[0];
    if(lane<4) {
        uint row=current;
        if(lane<3) row=focusRows[0][lane];
        if(row>=allyCount && row<unitCount) {
            LegionUnit a=units[row];
            if (a.hp>0) {
                uint start=20+6*lane;
                counters[start]=row+1; counters[start+1]=a.life;
                counters[start+2]=asuint(a.root.x); counters[start+3]=asuint(a.root.y);
                counters[start+4]=asuint(a.root.z); counters[start+5]=asuint(a.hp);
            }
        }
    }
}
