#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_damage.hlsli"
#include "legion_device_combat_shove.hlsli"

LegionShot Swing(LegionUnit a,uint i) {
    LegionCombatDef d=actions[a.action];
    if (i==unitCount) d=playerPose[0].strike;
    LegionShot p=(LegionShot)0;
    p.origin=a.root; p.source=i; p.sourceLife=a.life; p.side=a.side;
    p.serial=a.serial; p.action=a.action; p.protection=d.protection; p.hitStop=d.hitStop;
    // Player attackScale is scratch for the most recently released projectile.
    p.damage=i==unitCount?d.damage:a.attackScale>0.f?a.attackScale:d.damage;
    p.knockback=d.knockback; p.stun=d.stun;
    if (i==unitCount && (playerPose[0].flags&2u)) p.flags=1u;
    if (a.role==EliteSword) {
        if (a.action<=4u && a.combo>0u) {
            p.damage*=1.18f+.1f*float(a.combo); p.knockback*=1.15f+.12f*float(a.combo);
            p.stun*=1.12f; p.protection=min(p.protection,.055f);
        } else if (a.action==Dash) { p.damage*=1.55f; p.knockback*=1.4f; p.stun*=1.2f; }
        else if (a.action==Slam) { p.damage*=1.45f; p.knockback*=1.6f; p.stun*=1.3f; }
        else if (a.action==Whirl) { p.damage*=1.28f; p.knockback*=1.5f; }
        else if (a.action==Retreat) { p.damage*=1.22f; p.knockback*=1.18f; }
        if (a.action==Slam || a.action==Whirl || a.action==8u) p.flags=1u;
    }
    return p;
}

// Narrow serial tail only walks the compact set of actual contacts. This
// preserves interruption and shield consumption across simultaneous attacks;
// it never traverses every source/target pair or synchronizes with the CPU.
[numthreads(1,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if (tid.x || counters[ContactCount]==0u) return;
    [loop] for (uint word=0u; word<(actorCount+31u)/32u; ++word) {
        uint mask=work[ActiveMask(word)];
        [loop] while (mask) {
            uint i=word*32u+firstbitlow(mask);
            mask&=mask-1u;
            LegionUnit a=units[i];
            if (a.hp<=0.f || !IsAttack(a.action) || a.stun>0.f) continue;
            LegionShot p=Swing(a,i);
            uint link=work[ContactHead(i)];
            [loop] for (uint n=0u; link!=NoUnit && n<actorCount; ++n) {
                uint key=work[ContactNode(link)];
                link=work[ContactNode(link)+1u];
                uint j=key&32767u;
                bool plate=(key&32768u)!=0u;
                if (struck[i*actorCount+j]==a.serial) continue;
                float3 pointOfHit=HurtCenter(units[j]);
                float2 oldXZ=units[j].root.xz;
                bool push=a.action==20u && !plate;
                if (push) {
                    if (units[j].hp<=0.f || units[j].invulnerable>0.f) continue;
                    float3 away=XYZ(SafeDir(playerPose[0].direction.xz,a.facing));
                    if (!PlanShieldPush(i,j,away.xz,p.position)) {
                        struck[i*actorCount+i]=a.serial; units[i].hitStop=.035f;
                        CombatEvent(11u,i,j,a.serial,pointOfHit,0.f,away,a.action,a.life,units[j].life,0u,0u);
                        break;
                    }
                }
                if (!CommitImpact(j,p,pointOfHit,plate,false,NoUnit)) continue;
                if (push) RehomeAfterPush(j,oldXZ,p.position.xz);
                struck[i*actorCount+j]=a.serial;
                units[i].hitStop=max(units[i].hitStop,plate?min(.055f,p.hitStop):p.hitStop);
                if (plate || a.action>=19u) { struck[i*actorCount+i]=a.serial; break; }
            }
        }
    }
}
