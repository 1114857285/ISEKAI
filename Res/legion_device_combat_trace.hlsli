#ifndef ISEKAI_LEGION_DEVICE_TRACE
#define ISEKAI_LEGION_DEVICE_TRACE
#include "legion_device_combat_guard.hlsli"

struct ShotContact { float t; uint target, plate; };
ShotContact TraceFlight(LegionShot p) {
    ShotContact hit;
    hit.t=1.0001f; hit.target=NoUnit; hit.plate=0u;
    float3 travel=p.position-p.previous;
    float distance=length(travel);
    uint owner=units[p.source].id;
    if (distance>1.e-5f) {
        float3 dir=travel/distance;
        [branch] if (SiegeWorld(worldCount)) {
            float t=SiegeWorldHit(p.previous,p.position,dir,distance,owner,0u);
            if (t<=distance) hit.t=saturate(t/distance);
        } else [loop] for (uint k=0u; k<worldCount; ++k) {
            MotionBody body=motionBodies[k];
            if (body.ownerHi==0u && body.ownerLo==owner) continue;
            float meters; float3 normal;
            if (body.role==2u) {
                if (min(p.position.y,p.previous.y)>body.center.y+.002f) continue;
                float spacing=asfloat(body.pad0);
                if (!(spacing>0.f)) continue;
                float3 pos;
                uint samples=uint(round(2.f*max(body.half.x,body.half.z)/spacing))+1u;
                if (!LegionWorldRayZeroTerrain(p.previous-float3(0,body.center.y,0),dir,distance,
                    body.center.xz-body.half.xz,spacing,samples,meters,pos,normal)) continue;
                if (any(abs(pos.xz-body.center.xz)>body.half.xz)) continue;
            } else if (!LegionWorldRayBox(p.previous,dir,distance,body.center,body.half,meters,normal)) continue;
            hit.t=min(hit.t,saturate(meters/distance));
        }
    }
    bool physical=(p.kind==0u || p.kind==5u) && distance>1.e-5f && p.damage>0.f;
    float r=max(.01f,p.radius);
    float2 extent=(r+1.8f).xx;
    int2 low=Cell(min(p.previous.xz,p.position.xz)-extent);
    int2 high=Cell(max(p.previous.xz,p.position.xz)+extent);
    [loop] for (int z=low.y; z<=high.y; ++z) {
        [loop] for (int x=low.x; x<=high.x; ++x) {
            int2 cell=int2(x,z);
            uint cursor=work[Head(cell)];
            [loop] for (uint n=0u; cursor!=NoUnit && n<actorCount; ++n) {
                uint j=cursor; cursor=NextUnit(j);
                if (units[j].hp<=0.f || units[j].side==p.side || j==p.source || any(Cell(units[j].root.xz)!=cell)) continue;
                LegionUnit b=units[j];
                float3 hurt=HurtCenter(b);
                float t;
                bool body=LegionProjectileBodySample(p.previous,p.position,hurt,b.hurtHalf,r,t);
                body=body && (t<hit.t || (t==hit.t && hit.target!=NoUnit && j<hit.target));
                if (body) body=HasSight(p.previous,hurt,owner,b.id);
                if (physical && b.invulnerable<=0.f && ReadyGuard(b) && Front(b,-p.velocity.xz)) {
                    LegionBladeSample guard=GuardFrame(b);
                    float shieldT;
                    bool plate=LegionProjectileGuardSweepLocal(PlateLocal(b,guard,p.previous),PlateLocal(b,guard,p.position),
                        min(.025f,r)/max(.001f,guard.radius0),(b.combatFlags & Timber)?1u:0u,shieldT);
                    if (guard.count>0u && plate && LegionProjectileGuardFirst(shieldT,body?t:hit.t)) {
                        float3 probe=LegionProjectileGuardProbe(p.previous,p.position,distance,shieldT);
                        if (HasSight(p.previous,probe,owner,b.id)) {
                            hit.t=shieldT; hit.target=j; hit.plate=1u; continue;
                        }
                    }
                }
                if (body) { hit.t=t; hit.target=j; hit.plate=0u; }
            }
        }
    }
    return hit;
}
#endif
