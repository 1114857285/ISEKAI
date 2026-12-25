#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_formation.hlsli"

// Only permanent area casters use this pass. Their private row of the
// per-action melee history has no melee serials, and is cleared on life
// changes. Use it for the ordered nearest min(actorCount-1,64) candidates,
// rather than a dynamically indexed 1 KiB register array for *every* lane.
// Equal distances retain dense roster order, independent of grid insertion.
float3 ClusterAim(float3 seed, float radius, uint side, uint source) {
    float radiusSearch=max(14.f,radius*4.5f);
    uint row=source*actorCount;
    uint count=0u;
    float farthest=radiusSearch*radiusSearch;
    [loop] for (uint i=0u; i<actorCount; ++i) {
        if (units[i].hp<=0.f || units[i].side==side) continue;
        float3 root=units[i].root;
        float2 offset=root.xz-seed.xz;
        float dist=dot(offset,offset);
        if (dist>radiusSearch*radiusSearch) continue;
        if (count==64u && dist>=farthest) continue;
        uint k=min(count,63u);
        while (k>0u) {
            uint prev=struck[row+k-1u];
            float2 oldOffset=units[prev].root.xz-seed.xz;
            if (dot(oldOffset,oldOffset)<=dist) break;
            struck[row+k]=prev;
            --k;
        }
        struck[row+k]=i;
        count=min(count+1u,64u);
        if (count==64u) {
            float2 last=units[struck[row+63u]].root.xz-seed.xz;
            farthest=dot(last,last);
        }
    }
    float scoreBest=-1.e30f;
    float2 focus=seed.xz;
    float density=max(3.f,1.05f*radius);
    float limit=density*density;
    [loop] for (uint c=0u; c<count; ++c) {
        float score=0.f;
        float2 candidate=units[struck[row+c]].root.xz;
        [loop] for (uint n=0u; n<count; ++n) {
            float2 delta=units[struck[row+n]].root.xz-candidate;
            float d=dot(delta,delta);
            if (d<=limit) score+=.35f+.65f*(1.f-saturate(d/limit));
        }
        score-=.08f*length(candidate-seed.xz);
        if (score>scoreBest) { scoreBest=score; focus=candidate; }
    }
    float4 sum=0.f;
    [loop] for (uint j=0u; j<count; ++j) {
        float3 position=units[struck[row+j]].root;
        float2 delta=position.xz-focus;
        float d=dot(delta,delta);
        if (d<=limit) sum+=float4(position,1.f)*(.15f+.85f*(1.f-saturate(d/limit)));
    }
    float3 aim=sum.w>1.e-4f?sum.xyz/sum.w:seed;
    float3 origin=aim+float3(0,18,0);
    [branch] if (SiegeWorld(worldCount)) {
        float y,ny;
        if (SiegeFloor(origin,48.f,0u,0u,y,ny)) aim.y=y+.08f;
        return aim;
    }
    float nearestGround=48.f;
    [loop] for (uint b=0u; b<worldCount; ++b) {
        MotionBody body=motionBodies[b];
        float t;
        if (body.role==0u) {
            t=origin.y-body.center.y-body.half.y;
            if (all(abs(origin.xz-body.center.xz)<=body.half.xz) && t>=0.f) nearestGround=min(nearestGround,t);
        } else if (body.role==2u) {
            if (MotionFlatTerrainRay(body,origin,nearestGround,t)) nearestGround=min(nearestGround,t);
        }
    }
    if (nearestGround<48.f) aim.y=origin.y-nearestGround+.08f;
    return aim;
}

float3 ShotVelocity(float3 delta, float3 fallback, uint kind, float speed, float gravity) {
    float dist=length(delta.xz);
    if (kind==4u || kind==5u) {
        float time=kind==4u?1.16f:clamp(dist/max(18.f,.64f*speed),1.45f,3.2f);
        return delta/time+float3(0,.5f*gravity*time,0);
    }
    if (kind!=0u || dist<=1.e-4f) return LegionWorldNormalizeOr(delta,fallback)*speed;
    float sq=speed*speed;
    float discriminant=sq*sq-gravity*(gravity*dist*dist+2.f*delta.y*sq);
    if (discriminant<0.f) return LegionWorldNormalizeOr(delta,fallback)*speed;
    float tanAngle=(sq-sqrt(discriminant))/(gravity*dist);
    return float3(delta.x/dist,tanAngle,delta.z/dist)*(speed*rsqrt(1.f+tanAngle*tanAngle));
}

// Claim once at the real release. A slot is never stolen from a live shot;
// an exhausted pool is surfaced to the host as a failed admission.
uint ReserveShot(uint i, uint serial) {
    uint start=(i+serial*actorCount)%shotCapacity;
    [loop] for (uint offset=0u; offset<shotCapacity; ++offset) {
        uint slot=(start+offset)%shotCapacity;
        uint old;
        InterlockedCompareExchange(shots[slot].alive,0u,1u,old);
        if (!old) return slot;
    }
    InterlockedAdd(counters[ShotOverflow],1u);
    InterlockedAdd(counters[1],1u);
    return NoUnit;
}

[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i=tid.x;
    if (i>=actorCount) return;
    // Publish the motor result, not the previous root. Use the actual heading
    // rather than facing so a curved charge leaves its cue behind the fighter.
    if (i<unitCount && (units[i].combatFlags&(ChargeTravel|LungeTravel))) {
        uint timer=Row(i)+14u;
        if (asfloat(work[timer])<=0.f) {
            LegionUnit mobile=units[i];
            bool charging=(mobile.combatFlags&ChargeTravel)!=0u;
            CombatEvent(15u,i,mobile.target,mobile.serial,mobile.root+float3(0,.82f,0),
                charging?18.f:26.f,-XYZ(mobile.direction),mobile.action,mobile.life,
                mobile.targetLife,charging?1u:2u,0u);
            work[timer]=asuint(charging?.075f:.055f);
        }
    }
    uint recipients=work[Beneficiaries(i)];
    uint pulse=work[Row(i)+17u];
    if (pulse!=0u) {
        uint timer=work[Row(i)+1u];
        bool resurrection=pulse==2u;
        float cd=recipients>0u?asfloat(work[Row(i)+2u]):(resurrection?.75f:.65f);
        work[timer+(resurrection?1u:0u)]=asuint(clockSeconds+cd);
        if (resurrection && recipients>0u)
            work[timer]=asuint(max(asfloat(work[timer]),clockSeconds+1.60f));
    }
    if(recipients>0u) {
        // All recipients already resolved. Emit a single field event per
        // successful cast, separately from each individual health receipt.
        uint r=Row(i);
        bool revive=work[r+17u]==2u;
        LegionUnit caster=units[i];
        float3 center=LoadVector(r+10u)+float3(0,revive?.28f:.45f,0);
        float range=revive?10.5f:caster.role==EliteMedic?18.f:14.f;
        CombatEvent(13u,i,caster.medicalTarget,caster.serial,center,range,
            float3(0,1,0),0u,caster.life,caster.medicalLife,revive?2u:1u,
            revive?asuint(float(recipients)):asuint(100.f*asfloat(work[r+13u])));
    }
    if (work[Row(i)+9u]!=2u) return;
    LegionUnit a=units[i];
    bool player=i==unitCount;
    if (a.hp<=0.f) return;
    if (player) {
        if (!(a.combatFlags & (1u<<24u))) return;
        LegionShot input=(LegionShot)0;
        input.alive=1u; input.created=step; input.action=a.action; input.serial=a.serial;
        input.position=a.slotPosition; input.origin=a.slotPosition; input.previous=a.slotPosition;
        input.velocity=a.airVelocity; input.kind=uint(a.launchForward);
        input.flags=asuint(a.projectileSpeed); // signed player visual scale, not physics
        input.source=i; input.sourceLife=a.life; input.side=a.side;
        input.damage=a.projectileDamage; input.radius=a.projectileRadius; input.remaining=a.projectileLifetime;
        input.gravity=a.launchHeight; input.knockback=a.attackCooldown; input.stun=a.cooldown;
        input.protection=a.attackRange; input.hitStop=a.attackScale;
        uint reserved=ReserveShot(i,a.serial);
        if (reserved==NoUnit) return;
        shots[reserved]=input;
        InterlockedAdd(counters[ReleaseCount],1u);
        work[ImpactRow(reserved)+5u]=asuint(max(.010f,a.trailInterval));
        work[ImpactRow(reserved)+6u]=0;
        CombatEvent(4u,i,NoUnit,a.serial,input.position,input.damage,input.velocity,input.action,a.life,0u,input.kind,reserved);
        return;
    }
    if (!IsShooter(a.action)) return;
    uint target=a.actionTarget;
    if (!player && !ValidEnemy(target,a.actionLife,a.side)) return;
    float3 forward=XYZ(a.facing);
    float3 seed=a.root+forward*40.f;
    uint dest=NoUnit;
    if (target<actorCount) {
        seed=units[target].root; dest=units[target].id;
        if (units[target].hp<=0.f || units[target].life!=a.actionLife || units[target].side==a.side) return;
    }
    if (!HasSight(a.root+float3(0,1,0),seed+float3(0,1,0),a.id,dest)) return;
    bool eliteMage=a.role==EliteMage, eliteBow=a.role==EliteArcher, elite=eliteMage||eliteBow;
    bool meteor=eliteMage && a.combo>=3u && a.meteorCooldown<=0.f;
    bool mage=eliteMage || a.role==Mage || (a.combatFlags&Magic)!=0u || a.action==23u || a.action==41u;
    bool area=a.role==Mage && ((a.slot+a.squad)&1u)==0u;
    float stage=float(max(a.combo,1u)-1u);
    float boost=elite?1.f+.12f*stage:1.f;
    LegionCombatDef d=actions[a.action];
    LegionShot p=(LegionShot)0;
    p.alive=1u; p.created=step; p.action=a.action; p.serial=a.serial;
    p.source=i; p.sourceLife=a.life; p.side=a.side;
    p.kind=meteor?4u:eliteMage?3u:eliteBow?5u:area?2u:mage?1u:0u;
    if (p.kind==0u && !player && !a.arrows) return;
    p.splashRadius=(meteor?9.20f:eliteMage?6.8f:eliteBow?4.6f:area?4.8f:a.role==Mage?3.6f:0.f)*
        (elite?1.f+.08f*stage:1.f);
    p.splashScale=(meteor?.92f:eliteMage?.86f:eliteBow?.78f:area?.72f:a.role==Mage?.64f:0.f)*boost;
    p.splashLimit=meteor?36u:eliteMage?24u:eliteBow?12u:area?16u:a.role==Mage?10u:0u;
    p.damage=(a.projectileDamage>0.f?a.projectileDamage:d.damage)*
        (meteor?1.85f:elite?boost:area?.78f:mage?1.08f:1.f);
    p.knockback=d.knockback*(meteor?2.45f:elite?1.65f:mage?1.22f:1.f);
    p.stun=d.stun*(meteor?1.7f:elite?1.45f:mage?1.18f:1.f);
    p.protection=d.protection; p.hitStop=d.hitStop;
    p.radius=max(a.projectileRadius,meteor?.82f:eliteMage?.52f:eliteBow?.18f:area?.34f:mage?.22f:.03f);
    p.gravity=meteor?12.f:mage?0.f:eliteBow?14.5f:9.81f;
    p.remaining=max(meteor?2.4f:.1f,a.projectileLifetime);
    p.position=a.root+forward*max(0.f,a.launchForward)+float3(0,max(.05f,a.launchHeight),0);
    if (!player) {
        LegionBladeSample launch=poses[a.bladeSet+17u*EnemyShot];
        if (launch.count>0u) p.position=a.root+Basis(a.facing,launch.base0);
    }
    float3 aim=seed+float3(0,1.05f,0);
    if (p.splashLimit!=0u) {
        aim=ClusterAim(seed,p.splashRadius,a.side,i);
        if (!HasSight(a.root+float3(0,1,0),aim,a.id,dest)) return;
    }
    if (meteor) p.position=aim+float3(((a.id+a.slot)&1u?1.f:-1.f)*(2.8f+.35f*(a.slot%3u)),
        28.f+1.2f*(a.slot%4u),(((a.id>>1u)+a.squad)&1u?1.f:-1.f)*(2.2f+.30f*(a.squad%3u)));
    p.origin=p.position; p.previous=p.position;
    p.velocity=ShotVelocity(aim-p.position,forward,p.kind,max(1.f,a.projectileSpeed),p.gravity);
    uint slot=ReserveShot(i,a.serial);
    if (slot==NoUnit) return;
    shots[slot]=p;
    if (p.kind==0u && !player && a.arrows!=NoUnit) units[i].arrows=a.arrows-1u;
    if (meteor) {
        // AdvanceEnemyAction offsets the next cycle by the cast stagger minus its windup.
        float nextCyclePhaseJitter=MeteorDelay(a,a.serial+101u)-1.f;
        units[i].meteorCooldown=6.80f+nextCyclePhaseJitter;
    }
    InterlockedAdd(counters[ReleaseCount],1u);
    // Match the native projectile timers. ImpactRow persists across flight
    // steps and belongs to the newly reserved slot (not to the shooter).
    work[ImpactRow(slot)+5u]=asuint(meteor?.080f:max(mage && !elite?.055f:.045f,a.trailInterval));
    work[ImpactRow(slot)+6u]=0;
    CombatEvent(4u,i,target,a.serial,p.position,p.damage,p.velocity,a.action,a.life,a.actionLife,p.kind,slot);
}
