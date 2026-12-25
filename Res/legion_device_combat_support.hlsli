#ifndef ISEKAI_LEGION_DEVICE_SUPPORT
#define ISEKAI_LEGION_DEVICE_SUPPORT
// The first *slot* retains squad cooldowns even if that actor died. A channel
// already in progress stays with its original caster. A new election prefers
// the last live elite, otherwise the first live medic in dense order.
bool MedicalAction(uint i, inout LegionUnit a, float delta) {
    if (a.role != Healer && a.role != EliteMedic) return false;
    uint caster = NoUnit, activeCaster = NoUnit, supports = 0u, owner = NoUnit;
    [loop] for (uint k=0u; k<unitCount; ++k) {
        uint role = units[k].role;
        if ((role != Healer && role != EliteMedic) || units[k].squad != a.squad ||
            units[k].army != a.army || units[k].side != a.side) continue;
        owner = min(owner,k);
        if (work[Row(k)+22u]&1u) activeCaster=k;
        if (FrozenHp(k)<=0.f) continue;
        ++supports;
        if (role == EliteMedic || caster == NoUnit) caster = k;
    }
    if (activeCaster != NoUnit) caster = activeCaster;
    if (caster != i || owner == NoUnit) return false;
    uint r = Row(i), timer = Row(owner) + 14u;
    bool elite = a.role == EliteMedic;
    bool unable = a.hp<=0.f || a.stun>0.f || a.airRemaining>0.f || a.reviveTime>0.f ||
        a.action!=0u || a.disengage>0.f;
    uint key = (a.army+1u)*131u+(a.squad+1u)*977u;
    float healRange = elite ? 34.f : 28.f;
    if (a.medicalDuration>0.f) {
        bool revive = work[r+16u]==2u;
        float release = revive ? .82f : elite ? .62f : .5f;
        float3 center = LoadVector(r+10u);
        bool pre = a.medicalTime < release;
        uint anchor = a.medicalTarget;
        bool invalid = anchor>=unitCount || length(center-a.root) > healRange;
        if (anchor<unitCount) invalid = invalid || units[anchor].life!=a.medicalLife ||
            units[anchor].army!=a.army || units[anchor].side!=a.side ||
            ((FrozenHp(anchor)<=0.f)!=revive);
        if (unable || (pre && invalid)) {
            if (pre) work[timer + (revive?1u:0u)] = asuint(clockSeconds + (revive?1.25f:.65f));
            a.medicalDuration=0.f; a.medicalTime=0.f; a.medicalTarget=NoUnit;
            return false;
        }
        a.medicalTime = min(a.medicalDuration,a.medicalTime+delta);
        a.facing = SafeDir(center.xz - a.root.xz,a.facing);
        if (pre && a.medicalTime>=release) {
            uint index;
            InterlockedAdd(counters[PulseCount],1u,index);
            work[PulseList(index)] = i;
            work[r+17u] = revive ? 2u : 1u;
            float cd = revive ? 18.f + 6.f*Hash01(key,0x52455649u) :
                (elite?4.10f:5.20f)+1.5f*Hash01(key,0x4845414cu);
            // Use two otherwise idle elite-sword timer words on this medic.
            // The actual recipient count is known only after Medical runs.
            work[r+1u]=timer;
            work[r+2u]=asuint(cd);
        }
        if (a.medicalTime>=a.medicalDuration) {
            a.medicalDuration=0.f; a.medicalTime=0.f; a.medicalTarget=NoUnit;
        }
        return true;
    }
    if (unable || a.hitStop>0.f) return false;
    bool canRevive = elite && asfloat(work[timer+1u])<=clockSeconds;
    bool canHeal = asfloat(work[timer])<=clockSeconds;
    if (!canHeal && !canRevive) return false;
    float bestDead = -1.e20f, bestLive = -1.e20f;
    uint deadIndex = NoUnit, liveIndex = NoUnit;
    [loop] for (uint j=0u; j<unitCount; ++j) {
        if (units[j].army!=a.army || units[j].side!=a.side || (work[Row(j)+22u] & Retired)) continue;
        float hp = FrozenHp(j);
        float dist = length(FrozenRoot(j) - a.root);
        if (dist>healRange) continue;
        float rank = units[j].role>=EliteSword ? 18.f : 0.f;
        if (canRevive && hp<=0.f && units[j].deadTime>=.70f) {
            float score = rank + units[j].deadTime*.45f + (units[j].squad==a.squad?1.5f:0.f) - dist*.08f;
            if (score>bestDead) { bestDead=score; deadIndex=j; }
        } else if (canHeal && hp>0.f && hp<units[j].maxHp-.01f) {
            float score = rank + (1.f-saturate(hp/units[j].maxHp))*8.f - dist*.04f;
            if (score>bestLive) { bestLive=score; liveIndex=j; }
        }
    }
    if (canRevive && deadIndex==NoUnit) work[timer+1u]=asuint(clockSeconds+.75f);
    bool revive = deadIndex!=NoUnit;
    uint target = revive ? deadIndex : liveIndex;
    if (target==NoUnit) {
        if (canHeal) work[timer]=asuint(clockSeconds+.65f);
        return false;
    }
    a.medicalTarget=target; a.medicalLife=units[target].life; a.medicalTime=0.f;
    a.medicalDuration=revive?1.18f:elite?.96f:.78f;
    a.serial=max(1u,a.serial+1u);
    float3 center=FrozenRoot(target);
    a.facing=SafeDir(center.xz-a.root.xz,a.facing);
    StoreVector(r+10u,center);
    work[r+13u]=asuint(revive?.42f:elite?.16f:min(.12f,.075f+float(supports)*.012f));
    work[r+16u]=revive?2u:1u;
    CombatEvent(8u,i,target,a.serial,center,a.medicalDuration,XYZ(a.facing),0u,a.life,a.medicalLife,revive?2u:1u,0u);
    return true;
}
#endif
