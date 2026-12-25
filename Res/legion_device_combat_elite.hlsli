#ifndef ISEKAI_LEGION_DEVICE_ELITE
#define ISEKAI_LEGION_DEVICE_ELITE
#include "legion_device_combat_formation.hlsli"
float SafeStoppingDistance(LegionUnit a,float reach) {
    float stop=reach>0.f?max(.25f,reach-max(.22f,reach*.08f+.02f)):min(.75f,max(.25f,a.attackRange));
    return max(.25f,min(a.preferredDistance,stop));
}
void ConsiderSkill(uint action, bool eligible, float utility, inout float best, inout uint pick) {
    if (eligible && utility>best) { pick=action; best=utility; }
}
uint EliteSkill(uint i, LegionUnit a, float d, float reach, bool rangedTarget) {
    if (a.cooldown>.2f || d>14.f) return 0u;
    uint r=Row(i), pick=0u;
    uint state=team[a.unitFlags>>8u].state;
    float health=saturate(a.hp/max(.001f,a.maxHp)), n=d<=6.5f?float(max(1u,a.nearby)):0.f;
    float best=.58f;
    ConsiderSkill(Slam,asfloat(work[r+2u])<=0.f && d<=5.8f && n>=4.f,
        .54f+n*.095f+(state==UnderPressure?.18f:0.f),best,pick);
    ConsiderSkill(Retreat,asfloat(work[r+4u])<=0.f && d<=2.35f && (n>=2.f || health<=.48f),
        .48f+(1.f-health)*.48f+(1.f-saturate(d/2.35f))*.30f,best,pick);
    ConsiderSkill(Whirl,asfloat(work[r+3u])<=0.f && d<=4.8f && n>=2.f,
        .50f+n*.085f+(state==Pressing?.1f:0.f),best,pick);
    ConsiderSkill(Dash,asfloat(work[r+1u])<=0.f && d>reach*1.18f,
        .52f+saturate((d-reach)/10.f)*.28f+(rangedTarget?.24f:0.f),best,pick);
    return pick;
}
// Do not consume immunity or skill cooldown if Begin rejected an obstructed cast.
void AcceptEliteSkill(uint i, inout LegionUnit a, uint pick) {
    float cd=pick==Dash?3.60f+.10f*float((a.id+a.slot)%4u):
        pick==Slam?7.20f+.16f*float((a.id+a.squad)%5u):
        pick==Whirl?5.20f+.14f*float((a.id+a.slot)%5u):
        4.f+.12f*float((a.id+a.squad)%4u);
    work[Row(i)+1u+pick-Dash]=asuint(cd);
    a.invulnerable=max(a.invulnerable,pick==Dash?.1f:pick==Slam?.18f:pick==Whirl?.12f:.26f);
}
bool EliteApproach(uint i, inout LegionUnit a, float d, float reach, float2 dir, bool rangedTarget) {
    uint r=Row(i);
    if (a.mobilityTime<=0.f) {
        bool charge=a.mobilityCooldown<=0.f && a.cooldown<=.55f &&
            d>=max(7.5f,reach*2.1f) && d<=(rangedTarget?72.f:32.f);
        bool lunge=asfloat(work[r+5u])<=0.f && a.cooldown<=.16f && d>reach*1.08f && d<=9.25f;
        if (!charge && !lunge) return false;
        a.mobilityTime=charge?1.10f:.32f;
        work[r+8u]=charge?1u:2u;
        // r+14 is the elite mobility presentation timer (healers use it
        // for squad cooldown instead; roles are immutable within a roster).
        work[r+14u]=0u;
        work[r+6u]=asuint(dir.x); work[r+7u]=asuint(dir.y);
        if (charge) a.mobilityCooldown=4.2f+.12f*float((a.id+a.slot)%5u);
        else work[r+5u]=asuint(1.85f+.08f*float((a.id+a.squad)%4u));
        a.invulnerable=max(a.invulnerable,charge?.10f:.14f);
    }
    bool charge=work[r+8u]==1u;
    float2 prior=asfloat(uint2(work[r+6u],work[r+7u]));
    float2 heading=SafeDir(lerp(dir,prior,charge?.78f:.38f),dir);
    work[r+6u]=asuint(heading.x); work[r+7u]=asuint(heading.y);
    float preferred=SafeStoppingDistance(a,reach);
    float stop=charge?max(preferred,reach*.82f):preferred*.9f;
    if (d<=stop+.05f || (reach>0.f && d<=reach && a.cooldown<=0.f)) { a.mobilityTime=0.f; return false; }
    a.mobilityTime=max(0.f,a.mobilityTime-dt);
    a.direction=heading; a.desiredSpeed=22.f; a.travelLimit=max(0.f,d-stop);
    a.combatFlags|=(charge?ChargeTravel:LungeTravel);
    return true;
}
bool EliteBackline(uint i,inout LegionUnit a,float d,float2 dir) {
    if (a.role!=EliteMage && a.role!=EliteArcher) return false;
    bool retreat=a.intent.x<0.f;
    if (!retreat && a.intent.y==0.f) return false;
    float preferred=SafeStoppingDistance(a,a.attackRange);
    // Retreat carries the most recent orbit side; the native default is +1.
    if (!retreat) work[Row(i)+14u]=asuint(a.intent.y);
    float side=asfloat(work[Row(i)+14u]);
    float2 tangent=float2(-dir.y,dir.x)*(side>=0.f?1.f:-1.f);
    float weight=clamp((d-preferred)*2.2f/max(1.f,preferred),-.82f,.52f);
    a.direction=retreat?SafeDir(-dir*.92f+tangent*.38f,-dir):SafeDir(tangent*.78f+dir*weight,tangent);
    a.desiredSpeed=retreat?max(a.backoff,a.moveSpeed*1.65f):max(a.strafeSpeed,a.moveSpeed*1.12f);
    a.travelLimit=-1.f;
    return true;
}
#endif
