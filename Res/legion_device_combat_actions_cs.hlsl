#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_support.hlsli"
#include "legion_device_combat_elite.hlsli"

void Hold(inout LegionUnit a) { a.desiredSpeed=0.f; a.direction=0.f; a.travelLimit=-1.f; }
float Cooldown(LegionUnit a) {
    return a.attackCooldown*((a.combatFlags & Skilled)?1.f-.28f*saturate(a.skill):1.f);
}
uint BasicAction(LegionUnit a, float d, uint stage) {
    if (a.role==EliteSword) return clamp(stage,1u,4u);
    if (a.combatFlags & Ranged) return EnemyShot;
    if ((a.combatFlags & Skilled) && (a.combatFlags & Punch) && d<a.preferredDistance*1.08f &&
        (((a.id*1103515245u)^uint(d*17.f)) & 1u)==0u) return 9u;
    return (a.combatFlags & Sweep)?8u:7u;
}
bool Begin(uint i, inout LegionUnit a, uint action, uint stage, uint target) {
    if (target>=actorCount || actions[action].duration<=0.f) return false;
    if (action==EnemyShot && !a.arrows && !(a.combatFlags & Magic) && a.role!=Mage && a.role!=EliteMage)
        return false;
    float3 aim=FrozenRoot(target);
    if (!HasSight(a.root+float3(0,1,0),aim+float3(0,1,0),a.id,units[target].id)) return false;
    float2 dir=SafeDir(aim.xz-a.root.xz,a.facing);
    uint r=Row(i);
    a.action=action; a.actionTime=0.f; a.actionDuration=actions[action].duration;
    a.serial=max(1u,a.serial+1u); a.fired=0u; a.actionTarget=target; a.actionLife=units[target].life;
    a.combo=stage; a.comboRemaining=0.f; a.mobilityTime=0.f;
    a.facing=dir;
    work[r+6u]=asuint(dir.x); work[r+7u]=asuint(dir.y);
    float committed=actions[action].committedDistance;
    if (action==Dash) {
        float preferred=SafeStoppingDistance(a,AttackReach(a,1u,target,dir));
        committed=clamp(length(aim.xz-a.root.xz)-preferred*.55f,3.2f,10.5f);
    }
    if (action==Retreat) committed=max(3.2f,committed);
    work[r+8u]=asuint(committed);
    Hold(a);
    CombatEvent(action==EnemyShot?8u:9u,i,target,a.serial,a.root,a.actionDuration,
        XYZ(dir),a.action,a.life,a.actionLife,stage,0u);
    return true;
}
void Advance(uint i, inout LegionUnit a, float delta) {
    Hold(a);
    uint r=Row(i);
    float previous=a.actionTime;
    work[r+23u]=asuint(previous);
    a.actionTime+=delta;
    LegionCombatDef def=actions[a.action];
    if (!ValidEnemy(a.actionTarget,a.actionLife,a.side)) {
        // CombatActionLifecycle::ResolveEnemyActionContinuation: cancel a
        // lost windup, but never destroy the already released projectile.
        if (!(a.fired&1u)) {
            a.cooldown=max(a.cooldown,def.recovery);
            a.action=0u; a.actionTime=0.f; a.actionDuration=0.f;
            a.combo=0u; a.fired=0u; a.actionTarget=NoUnit; a.actionLife=0u;
            return;
        }
        a.fired|=2u;
    }
    bool bound=(a.fired&2u)==0u;
    float end=def.committedEnd>0.f?def.committedEnd:min(a.actionDuration,.18f);
    float committed=asfloat(work[r+8u]);
    if (bound && committed>0.f && previous<end && delta>0.f) {
        float t0=saturate(previous/end), t1=saturate(a.actionTime/end);
        float peak=committed*3.14159265f/(2.f*max(.001f,end));
        a.desiredSpeed=peak*sin(.5f*(t0+t1)*3.14159265f)*min(delta,end-previous)/max(dt,.0001f);
        a.direction=asfloat(uint2(work[r+6u],work[r+7u]))*(a.action==Retreat?-1.f:1.f);
        a.combatFlags|=AuthoredTravel;
        a.travelLimit=committed*.5f*(1.f+cos(t0*3.14159265f));
    }
    bool active=bound && delta>0.f && a.actionTime>=def.startup && previous<def.startup+def.active;
    if (active) {
        if(a.role==EliteSword && a.action>=Dash && a.action<=Retreat && !(a.fired&4u)) {
            a.fired|=4u;
            bool slam=a.action==Slam,whirl=a.action==Whirl;
            float reach=max(def.extent.x,def.extent.z);
            reach=max(reach,slam?5.80f:whirl?5.20f:a.action==Dash?3.40f:3.f);
            float3 dir=XYZ(a.facing);
            float3 center=a.root+dir*(slam?.20f:whirl?.10f:def.center.z)+float3(0,slam?.08f:.32f,0);
            float damage=def.damage*(slam?1.45f:whirl?1.28f:a.action==Dash?1.55f:1.22f);
            CombatEvent(14u,i,a.actionTarget,a.serial,center,reach,dir,a.action,a.life,a.actionLife,0u,asuint(damage));
        }
        if (!IsShooter(a.action)) { work[r+9u]=1u; a.fired|=1u; }
        else if ((a.fired&1u)==0u) { work[r+9u]=2u; a.fired|=1u; }
    }
    if (a.actionTime<a.actionDuration || active) return;
    uint stage=a.combo+1u, target=a.actionTarget;
    uint limit=a.role==EliteSword?4u:((a.role==EliteMage || a.role==EliteArcher)?3u:0u);
    a.action=0u; a.actionTime=0.f; a.actionDuration=0.f; a.fired=0u;
    if (bound && stage>1u && stage<=limit) {
        float d=length(FrozenRoot(target).xz-a.root.xz);
        bool ranged=(a.combatFlags & Ranged)!=0u;
        float reach=ranged?a.attackRange*1.08f:AttackReach(a,BasicAction(a,d,stage),target,
            SafeDir(FrozenRoot(target).xz-a.root.xz,a.facing));
        if (d<=reach && (!ranged || d>=max(5.f,a.preferredDistance*.22f))) {
            if (a.role==EliteMage && stage==3u && a.meteorCooldown<=0.f) {
                a.combo=stage; a.comboRemaining=MeteorDelay(a,a.serial+1u);
                return;
            }
            if (Begin(i,a,BasicAction(a,d,stage),stage,target)) return;
        }
    }
    a.combo=0u; a.actionTarget=NoUnit; a.cooldown=max(a.cooldown,Cooldown(a));
}
void Decide(uint i, inout LegionUnit a) {
    uint r=Row(i);
    a.combatFlags &= ~(AuthoredTravel|ChargeTravel|LungeTravel);
    float delta=max(0.f,dt-a.hitStop);
    a.hitStop=max(0.f,a.hitStop-dt);
    a.shieldPulse=max(0.f,a.shieldPulse-dt);
    a.mobilityCooldown=max(0.f,a.mobilityCooldown-dt);
    a.meteorCooldown=max(0.f,a.meteorCooldown-dt);
    if (MedicalAction(i,a,delta)) { Hold(a); return; }
    if (a.hp<=0.f || a.airRemaining>0.f || a.reviveTime>0.f || a.landingTime>0.f) return;
    if (a.action==React) {
        a.actionTime+=delta;
        if (a.stun>0.f || a.actionTime<a.actionDuration) { Hold(a); return; }
        a.action=0u; a.actionTime=0.f; a.actionDuration=0.f;
    }
    if (a.stun>0.f || delta<=0.f) { Hold(a); return; }
    if (IsAttack(a.action)) { Advance(i,a,delta); return; }
    if (a.comboRemaining>0.f) {
        a.comboRemaining=max(0.f,a.comboRemaining-delta);
        if (ValidEnemy(a.actionTarget,a.actionLife,a.side)) {
            Hold(a);
            if (a.comboRemaining>0.f) return;
            if (Begin(i,a,EnemyShot,a.combo,a.actionTarget)) return;
        }
        a.combo=0u; a.actionTarget=NoUnit; a.comboRemaining=0.f;
    }
    if (!ValidEnemy(a.target,a.targetLife,a.side) || a.disengage>0.f) { a.mobilityTime=0.f; return; }
    if((fieldFlags&2u)!=0u && ((siegeOrders[i].flags&6u)!=0u ||
       (((a.combatFlags&Ranged)==0u) && abs(FrozenRoot(a.target).y-a.root.y)>.95f)))return;
    float2 offset=FrozenRoot(a.target).xz-a.root.xz;
    float d=length(offset);
    if (a.role==EliteSword) {
        uint role=units[a.target].role;
        bool rangedTarget=role==3u || role==Mage || role==EliteMage || role==EliteArcher;
        float2 dir=SafeDir(offset,a.facing);
        float ordinaryReach=AttackReach(a,1u,a.target,dir);
        uint pick=EliteSkill(i,a,d,ordinaryReach,rangedTarget);
        if (pick!=0u) {
            if (Begin(i,a,pick,0u,a.target)) {
                AcceptEliteSkill(i,a,pick);
                return;
            }
        }
        if (EliteApproach(i,a,d,ordinaryReach,dir,rangedTarget)) return;
    }
    if (EliteBackline(i,a,d,SafeDir(offset,a.facing))) return;
    if (a.cooldown>0.f || a.attackRange<=0.f || d>a.attackRange) return;
    if ((a.combatFlags&Ranged) && a.intent.x<0.f) return;
    uint stage=(a.role>=EliteSword && a.role<=EliteArcher)?1u:0u;
    uint action=BasicAction(a,d,stage);
    float reach=AttackReach(a,action,a.target,SafeDir(offset,a.facing));
    if (reach<=0.f || d>reach) {
        // The AI's preferred distance may be outside the actual sampled edge.
        a.direction=SafeDir(offset,a.facing); a.desiredSpeed=a.moveSpeed;
        a.travelLimit=max(0.f,d-SafeStoppingDistance(a,reach));
        return;
    }
    Begin(i,a,action,stage,a.target);
}

[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i=tid.x;
    if (i>=actorCount) return;
    LegionUnit a=units[i];
    if (i==unitCount) {
        units[i].shieldPulse=max(0.f,a.shieldPulse-dt);
        units[i].hitStop=max(0.f,a.hitStop-dt);
        if (a.hp>0.f && a.stun<=0.f && (a.combatFlags & (1u<<24u))) {
            work[Row(i)+9u]=2u;
            return;
        }
        // The native controller has already intersected its real action
        // clock (including hit stop) with the author-approved window. Never
        // invent a second active window from delta or reuse a stale weapon.
        if (a.hp>0.f && a.stun<=0.f && IsAttack(a.action) && a.serial!=0u &&
            playerPose[0].serial==a.serial && playerPose[0].attack==a.action && !IsShooter(a.action))
            work[Row(i)+9u]=1u;
        return;
    }
    Decide(i,a);
    a.guard=ReadyGuard(a)?1.f:0.f;
    // Only self-owned fields are written. Identity, membership, maxHp, life
    // and deadTime are read by squad and action peers in this dispatch.
    units[i].action=a.action; units[i].actionTime=a.actionTime; units[i].actionDuration=a.actionDuration;
    units[i].actionTarget=a.actionTarget; units[i].actionLife=a.actionLife;
    units[i].serial=a.serial; units[i].fired=a.fired; units[i].combo=a.combo;
    units[i].comboRemaining=a.comboRemaining; units[i].cooldown=a.cooldown;
    units[i].mobilityTime=a.mobilityTime; units[i].mobilityCooldown=a.mobilityCooldown;
    units[i].meteorCooldown=a.meteorCooldown; units[i].invulnerable=a.invulnerable;
    units[i].medicalTarget=a.medicalTarget; units[i].medicalLife=a.medicalLife;
    units[i].medicalTime=a.medicalTime; units[i].medicalDuration=a.medicalDuration;
    units[i].facing=a.facing; units[i].direction=a.direction; units[i].desiredSpeed=a.desiredSpeed;
    units[i].travelLimit=a.travelLimit; units[i].combatFlags=a.combatFlags;
    units[i].shieldPulse=a.shieldPulse; units[i].guard=a.guard; units[i].hitStop=a.hitStop;
}
