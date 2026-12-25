#ifndef ISEKAI_LEGION_DEVICE_COMBAT_DAMAGE
#define ISEKAI_LEGION_DEVICE_COMBAT_DAMAGE
#include "legion_resident_projectile_launch_math.hlsli"
#include "legion_device_combat_guard.hlsli"

// Match the source-facing quadrants used by CharacterImpactPresentation.h.
// The corpse and its recovery retain this side even if the formation turns.
uint SourceSide(float2 front,float2 incoming) {
    if (dot(incoming,incoming)<=1.e-6f || dot(front,front)<=1.e-6f) return 0u;
    float f=-dot(front,incoming);
    float r=front.x*incoming.y-front.y*incoming.x;
    return abs(f)>=abs(r)?(f>=0.f?1u:3u):(r>0.f?2u:4u);
}

// All callers own an ordered commit. Never consume a plate, grant launch,
// or publish death from a read-only candidate lane.
void LaunchBySpell(inout LegionUnit b, LegionShot p, float3 center, float damage) {
    if (p.kind!=4u && p.kind!=5u) return;
    LegionProjectileLaunchEvent e=(LegionProjectileLaunchEvent)0;
    e.impactCenter=center; e.projectileKind=p.kind; e.projectileVelocity=p.velocity;
    e.actionSerial=p.serial; e.postDamageTargetRoot=b.root; e.damageGateValue=damage;
    e.entity=b.id; e.generation=b.generation;
    LegionProjectileLaunchActor actor=(LegionProjectileLaunchActor)0;
    actor.launchVelocity=b.airVelocity; actor.launchGroundY=b.groundY; actor.launchAirTime=b.airTime;
    actor.launchTimeRemaining=b.airRemaining; actor.hitStunRemaining=b.stun;
    actor.entity=b.id; actor.generation=b.generation; actor.tacticRole=b.role;
    actor.actorFlags=LegionLaunchTactic|LegionLaunchTacticEnabled|LegionLaunchTransform|LegionLaunchStats|LegionLaunchAction;
    LegionProjectileLaunchDecision decision=LegionApplyProjectileLaunch(e,actor);
    if (decision.status!=LegionLaunchApplied) return;
    b.airVelocity=actor.launchVelocity; b.groundY=actor.launchGroundY; b.airTime=actor.launchAirTime;
    b.airRemaining=actor.launchTimeRemaining; b.stun=actor.hitStunRemaining;
    b.landingTime=0.f; b.reactionTime=0.f; b.mobilityTime=0.f;
}
void LaunchByMelee(inout LegionUnit b, LegionShot p, float2 away) {
    uint hash=b.id*1664525u+p.serial*1013904223u;
    float v=float((hash>>8u)&255u)/255.f;
    float side=(float((hash>>16u)&255u)/255.f-.5f)*.72f;
    float resistance=b.role>=EliteSword?.58f:1.f;
    float2 direction=SafeDir(away+float2(-away.y,away.x)*side,away);
    float horizontal=(p.action==Slam?7.2f+v*2.4f:p.action==Whirl?12.8f+v*3.6f:10.5f+v*3.8f)*resistance;
    float vertical=(p.action==Slam?12.4f+v*3.f:p.action==Whirl?5.8f+v*1.8f:8.2f+v*2.4f)*resistance;
    if (b.airRemaining<=0.f) { b.groundY=b.root.y; b.airTime=0.f; }
    b.airVelocity=XYZ(direction)*horizontal+float3(0,max(b.airVelocity.y,vertical),0);
    b.airRemaining=max(b.airRemaining,min(2.20f,2.f*vertical/18.f+.38f));
    b.landingTime=0.f; b.reactionTime=0.f; b.mobilityTime=0.f;
    b.stun=max(b.stun,b.airRemaining+.22f);
}

// A hit consumes one native guard/body transaction. The root is the death
// event position (the corpse is not translated up to the impact sparkle).
bool CommitImpact(uint j, LegionShot p, float3 center, bool plate, bool splash, uint slot) {
    LegionUnit b=units[j];
    if (b.hp<=0.f || b.invulnerable>0.f || b.side==p.side) return false;
    if (plate && !ReadyGuard(b)) return false;
    bool melee=slot==NoUnit;
    if (melee && !plate && p.action==20u) {
        // The caller certified a legal grounded step. Publish it together
        // with damage, even when this is the target's terminal contact.
        b.root=p.position;
        b.groundY=p.position.y;
        b.grounded=1.f;
    }
    float3 incoming=splash?b.root-center:melee?b.root-p.origin:p.velocity;
    float3 dir=LegionWorldNormalizeOr(incoming,float3(0,0,1));
    float2 away=SafeDir(dir.xz,float2(0,1));
    uint flags=melee?0u:(256u|p.kind|(splash?512u:0u));
    // Low 11 bits remain shot type, delivery, area, break. Only the native
    // player's event needs feedback metadata: 3 bits side, 9 bits authored
    // stop in 0.25 ms, 9 bits protection in ms. No extra events or readback.
    if (p.source==unitCount || j==unitCount)
        flags|=uint(round(clamp(p.hitStop,0.f,.125f)*4000.f))<<14u;
    LegionProjectileVitals v=(LegionProjectileVitals)0;
    v.combatAlive=1u; v.health=b.hp; v.hitStunRemaining=b.stun; v.hitFlashRemaining=b.hitFlash;
    v.invulnerableRemaining=b.invulnerable; v.shieldMaximum=b.shieldMax;
    v.shieldRemaining=b.shieldHp; v.shieldContactPulse=b.shieldPulse;
    float damage=splash?p.damage*p.splashScale:p.damage;
    LegionProjectileVitalDecision result=LegionApplyProjectileActorVitals(v,plate?ProjectileContactGuard:ProjectileContactBody,
        damage,b.armor,p.stun*(splash?.72f:1.f),splash?.08f:p.protection);
    if (plate) {
        if (result.plate.absorbed<=0.f) return false;
        units[j].shieldHp=v.shieldRemaining; units[j].shieldPulse=v.shieldContactPulse;
        if (result.plate.broke) { units[j].guard=0.f; flags|=1024u; }
        float3 contact=melee?PlateAnchor(b):center;
        CombatEvent(2u,p.source,j,p.serial,contact,result.plate.absorbed,dir,p.action,p.sourceLife,b.life,flags,slot);
        InterlockedAdd(counters[BlockCount],1u);
        return true;
    }
    if (result.status!=LegionProjectileVitalBody) return false;
    float delta=b.hp-v.health;
    bool dead=LegionFinishProjectileDirectDeath(v);
    if (delta>0.f) {
        float amount=(dead?.76f:delta>=30.f?.46f:.26f)*min(1.45f,sqrt(clamp(delta/32.f,.72f,2.35f)));
        b.blood=saturate(b.blood+amount*(1.f-b.blood*.45f));
        // Only the ordered melee owner may mark a source; area hits never do.
        if (melee && p.source<unitCount) {
            uint state=units[p.source].combatFlags;
            float old=float(state>>25u)/127.f;
            float stain=saturate(old+(dead?.58f:delta>=30.f?.34f:.18f)*(1.f-old*.35f));
            units[p.source].combatFlags=(state&0x01ffffffu)|(uint(round(stain*127.f))<<25u);
        }
    }
    bool armor=b.role==EliteSword && b.mobilityTime>0.f;
    b.hp=v.health; b.stun=armor?0.f:v.hitStunRemaining;
    b.invulnerable=v.invulnerableRemaining; b.hitFlash=v.hitFlashRemaining;
    b.lastAttacker=p.source; b.lastSerial=p.serial;
    b.guard=0.f; b.action=dead?Death:armor?0u:React; b.actionTime=0.f;
    b.actionDuration=dead?9999.f:b.stun; b.hitStop=armor?0.f:min(.125f,p.hitStop);
    b.combo=0u; b.comboRemaining=0.f; b.fired=0u; b.actionTarget=NoUnit; b.actionLife=0u;
    b.reaction=away;
    uint side=SourceSide(b.facing,dir.xz);
    b.combatFlags=(b.combatFlags&~(7u<<16u))|(side<<16u);
    b.reactionTime=(dead||armor)?0.f:min(.12f,b.actionDuration);
    float push=melee?min(.55f,p.knockback*.055f):splash?min(.45f,p.knockback*.62f*.05f):min(.42f,p.knockback*.045f);
    b.reactionSpeed=b.reactionTime>.0001f?push/b.reactionTime:0.f;
    if (dead) {
        b.deadTime=0.f; b.velocity=0.f; b.desiredSpeed=0.f; b.mobilityTime=0.f; b.hitStop=0.f;
        b.target=NoUnit; b.targetLife=0u;
        // Do not clear an interrupted medical channel until the support pass
        // gives its squad the cancellation cooldown.
        InterlockedAdd(counters[DeathCount],1u);
    }
    if (j<unitCount) {
        if (!melee) LaunchBySpell(b,p,center,result.appliedDamage);
        else if (p.flags&1u) {
            LaunchByMelee(b,p,away);
            float2 heading=SafeDir(b.airVelocity.xz,away);
            float3 launchDir=normalize(float3(heading.x,.62f,heading.y));
            CombatEvent(15u,p.source,j,p.serial,center,result.appliedDamage+p.knockback*2.f,
                launchDir,p.action,p.sourceLife,b.life,3u,0u);
        }
    }
    units[j]=b;
    InterlockedAdd(counters[DamageCount],1u);
    float3 position=dead?b.root:splash?HurtCenter(b):center;
    uint aux=slot;
    if (j==unitCount) {
        flags|=(side<<11u)|(uint(round(clamp(b.invulnerable,0.f,.511f)*1000.f))<<23u);
        // The impact event still has the flight slot. Only the player body
        // receipt carries authoritative stun and motor displacement instead.
        aux=(uint(round(clamp(b.stun,0.f,15.999f)*4096.f))<<16u)|uint(round(saturate(push)*65535.f));
    }
    CombatEvent(dead?3u:1u,p.source,j,p.serial,position,delta,dir,p.action,p.sourceLife,b.life,flags,aux);
    return true;
}
#endif
