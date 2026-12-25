#include "legion_device_combat_common.hlsli"
#include "legion_device_combat_guard.hlsli"

bool OverlapXZ(float3 delta, float2 f, float3 halfA, float2 g, float3 halfB) {
    if (abs(delta.y)>halfA.y+halfB.y) return false;
    float c=abs(dot(f,g)), s=abs(f.x*g.y-f.y*g.x);
    float2 la=abs(LocalDelta(f,delta).xz), lb=abs(LocalDelta(g,delta).xz);
    return all(la<=halfA.xz+halfB.xz*c+halfB.zx*s) && all(lb<=halfB.xz+halfA.xz*c+halfA.zx*s);
}

struct Segment { float3 a,b; float radius; };

// Native CombatSweepMath::FirstSweptBladeContact clips the two triangles of
// a swept edge and keeps the earliest time on the clipped polygon. Here the
// same triangles are parameterized by (time, distance along edge). Eliminate
// distance by intersecting each lower linear bound with every upper bound.
// This avoids large per-lane temporary clipping polygons on the GPU.
void RestrictTime(float4 origin, float4 slope, inout float lo, inout float hi) {
    // Four inequalities origin + slope*t <= 0.
    bool4 parallel=abs(slope)<1.e-7f;
    float4 at=-origin/(parallel?1.f:slope);
    float4 lower=(!parallel && slope<0.f)?at:0.f;
    float4 upper=(!parallel && slope>0.f)?at:1.f;
    lo=max(lo,max(max(lower.x,lower.y),max(lower.z,lower.w)));
    hi=min(hi,min(min(upper.x,upper.y),min(upper.z,upper.w)));
    if (any(parallel && origin>0.f)) hi=-1.f;
}
float4 HeroTriangle(float3 a,float3 v,float3 w,bool growing,float3 bounds,float3 entry) {
    // X(t,u)=a+v*t+w*u, 0<=u<=growing?t:1-t. A stationary axis
    // constrains t directly. The optional near-side plane for point-only
    // attacks is not expanded by blade radius (same as the native seventh plane).
    float lo=0.f, hi=1.f;
    bool3 parallel=abs(w)<1.e-7f;
    float gate=dot(w,entry), base=dot(a,entry), speed=dot(v,entry);
    bool parallelEntry=abs(gate)<1.e-7f;
    RestrictTime(float4(parallel?a-bounds:0.f,parallelEntry?base:0.f),float4(parallel?v:0.f,parallelEntry?speed:0.f),lo,hi);
    RestrictTime(float4(parallel?-a-bounds:0.f,0),float4(parallel?-v:0.f,0),lo,hi);
    if (lo>hi) return float4(0,0,0,2);
    float3 inv=1.f/(parallel?1.f:w);
    float4 low=float4(parallel?0.f:-a*inv-bounds*abs(inv),0);
    float4 high=float4(parallel?1.f:-a*inv+bounds*abs(inv),growing?0.f:1.f);
    float4 lowRate=float4(parallel?0.f:-v*inv,0);
    float4 highRate=float4(lowRate.xyz,growing?1.f:-1.f);
    [unroll] for (uint k=0u;k<4u;++k)
        RestrictTime(low[k]-high,lowRate[k]-highRate,lo,hi);
    if (gate>1.e-7f) RestrictTime(base+gate*low,speed+gate*lowRate,lo,hi);
    if (gate< -1.e-7f) RestrictTime(base+gate*high,speed+gate*highRate,lo,hi);
    if (lo>hi) return float4(0,0,0,2);
    float4 minEdge=low+lo*lowRate;
    float u=max(max(minEdge.x,minEdge.y),max(minEdge.z,minEdge.w));
    if (gate< -1.e-7f) u=max(u,(-base-speed*lo)/gate);
    return float4(a+v*lo+w*u,lo);
}
float4 HeroQuad(float3 a,float3 b,float3 c,float3 d,float3 bounds,float3 entry) {
    if (any(min(min(a,b),min(c,d))>bounds) || any(max(max(a,b),max(c,d))< -bounds))
        return float4(0,0,0,2);
    float4 t0=HeroTriangle(a,d-a,b-a,false,bounds,entry);
    float4 t1=HeroTriangle(a,d-a,c-d,true,bounds,entry);
    return t0.w<=t1.w?t0:t1;
}
float HeroSweep(LegionUnit a,LegionUnit b,bool front,out bool plate) {
    plate=false;
    float3 center=HurtCenter(b);
    float2 facing=SafeDir(playerPose[0].direction.xz,a.facing);
    float3 entry=(playerPose[0].flags&1u)?LocalDelta(b.facing,XYZ(facing)):0.f;
    bool shield=front && ReadyGuard(b) && a.action!=Slam && a.action!=Whirl;
    LegionBladeSample frame=GuardFrame(b);
    float3 bounds=(b.combatFlags&Timber)?float3(.45f,.51f,.29f):float3(.54f,.59f,.32f);
    float3 offset=(b.combatFlags&Timber)?float3(0,.05f,.02f):float3(0,.03f,.02f);
    uint count=playerPose[0].sampleCount;
    [loop] for (uint k=1u;k<count;++k) {
        LegionBladeSample p=playerPose[0].edge[k-1u], q=playerPose[0].edge[k];
        float body=2.f, guard=2.f;
        [loop] for (uint j=0u;j<p.count;++j) {
            float3 x0=j?p.base1:p.base0, x1=j?p.tip1:p.tip0;
            float3 y0=j?q.base1:q.base0, y1=j?q.tip1:q.tip0;
            float radius=j?max(p.radius1,q.radius1):max(p.radius0,q.radius0);
            float4 hit=HeroQuad(LocalDelta(b.facing,x0-center),LocalDelta(b.facing,x1-center),
                LocalDelta(b.facing,y0-center),LocalDelta(b.facing,y1-center),b.hurtHalf+radius,entry);
            body=min(body,hit.w);
            if (shield && frame.count>0u) {
                float localRadius=radius/max(.001f,frame.radius0);
                float4 contact=HeroQuad(PlateLocal(b,frame,x0)-offset,PlateLocal(b,frame,x1)-offset,
                    PlateLocal(b,frame,y0)-offset,PlateLocal(b,frame,y1)-offset,bounds+localRadius,0.f);
                guard=min(guard,contact.w);
                if (hit.w<=1.f && guard>hit.w) {
                    // Match the body witness height. Starting behind the plate
                    // cannot bypass a frontal defense, but exposed feet can.
                    float3 witness=center+Basis(b.facing,hit.xyz);
                    float3 start=PlateLocal(b,frame,float3(a.root.x,witness.y,a.root.z));
                    float3 finish=PlateLocal(b,frame,witness);
                    float t;
                    if (finish.z<start.z-1.e-6f && start.z>=offset.z-bounds.z-localRadius &&
                        LegionProjectileBodySample(start,finish,offset,bounds,localRadius,t)) guard=hit.w;
                }
            }
        }
        if (body<=1.f || guard<=1.f) {
            plate=guard<=body+1.e-5f;
            float ordinal=float(k-1u)+(plate?guard:body);
            if (ordinal>=playerPose[0].worldStop) return 2.f;
            return ordinal/float(count-1u);
        }
    }
    return 2.f;
}

Segment BladeAt(LegionUnit source, uint b, float t, float3 origin) {
    uint s=source.bladeSet+17u*source.action;
    float f=saturate(t)*16.f;
    uint k=min(15u,uint(f));
    LegionBladeSample a=poses[s+k], z=poses[s+k+1u];
    Segment edge;
    edge.a=origin+Basis(source.facing,lerp(b==0u?a.base0:a.base1,b==0u?z.base0:z.base1,f-float(k)));
    edge.b=origin+Basis(source.facing,lerp(b==0u?a.tip0:a.tip1,b==0u?z.tip0:z.tip1,f-float(k)));
    edge.radius=b==0u?max(a.radius0,z.radius0):max(a.radius1,z.radius1);
    return edge;
}

// Sweep both moving endpoints and the entire segment. Subdivide on relative
// displacement as well as clip time, so a long dash cannot tunnel between keys.
float SweepEdge(LegionUnit a, LegionUnit b, LegionCombatDef def, uint i, uint blades, bool front, out bool plate) {
    plate=false;
    float previous=asfloat(work[Row(i)+23u]);
    float begin=saturate((previous-def.startup)/max(.00001f,def.active));
    float end=saturate((a.actionTime-def.startup)/max(.00001f,def.active));
    float3 from=previous<def.startup?a.root:a.startRoot;
    float3 center=HurtCenter(b);
    bool shield=front && ReadyGuard(b);
    LegionBladeSample frame=GuardFrame(b);
    float3 halfShield=(b.combatFlags&Timber)?float3(.45f,.51f,.29f):float3(.54f,.59f,.32f);
    float3 offset=(b.combatFlags&Timber)?float3(0,.05f,.02f):float3(0,.03f,.02f);
    uint slices=clamp(uint(ceil((end-begin)*16.f+length(a.root-from)*8.f)),1u,32u);
    [loop] for (uint n=0u; n<slices; ++n) {
        float t0=float(n)/float(slices), t1=float(n+1u)/float(slices);
        [loop] for (uint blade=0u; blade<blades; ++blade) {
            Segment first=BladeAt(a,blade,lerp(begin,end,t0),lerp(from,a.root,t0));
            Segment last=BladeAt(a,blade,lerp(begin,end,t1),lerp(from,a.root,t1));
            float radius=max(first.radius,last.radius);
            float span=max(length(last.a-first.a),length(last.b-first.b));
            uint steps=clamp(uint(ceil(span/max(.035f,radius))),1u,24u);
            [loop] for (uint s=0u; s<=steps; ++s) {
                float t=float(s)/float(steps);
                float3 p=lerp(first.a,last.a,t), q=lerp(first.b,last.b,t);
                float lambda;
                if (shield && frame.count>0u) {
                    if (LegionProjectileBodySample(PlateLocal(b,frame,p),PlateLocal(b,frame,q),
                        offset,halfShield,radius/max(frame.radius0,.001f),lambda)) {
                        plate=true;
                        return lerp(t0,t1,t);
                    }
                }
                if (LegionProjectileBodySample(LocalDelta(b.facing,p-center),LocalDelta(b.facing,q-center),
                    0.f,b.hurtHalf,radius,lambda)) {
                    // Frontal witness: a swing whose first sample already starts
                    // behind a raised plate is still caught at the torso.
                    plate=shield;
                    return lerp(t0,t1,t);
                }
            }
        }
    }
    return 2.f;
}

void AppendContact(uint source, uint target, float when, bool guard) {
    uint index;
    InterlockedAdd(counters[ContactCount],1u,index);
    if (index>=actorCount*9u) {
        InterlockedAdd(counters[ContactOverflow],1u);
        InterlockedAdd(counters[1],1u);
        return;
    }
    // One writer per list, with stable hit-time / body-first / row order.
    uint key=(uint(round(saturate(when)*65535.f))<<16u)|(guard?32768u:0u)|target;
    uint previous=ContactHead(source), link=work[previous];
    [loop] for (uint n=0u; n<actorCount && link!=NoUnit; ++n) {
        if (work[ContactNode(link)]>=key) break;
        previous=ContactNode(link)+1u;
        link=work[previous];
    }
    work[ContactNode(index)]=key;
    work[ContactNode(index)+1u]=link;
    work[previous]=index;
}
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint i=tid.x;
    if (i>=actorCount) return;
    if (work[Row(i)+9u]!=1u) return;
    LegionUnit a=units[i];
    if (a.hp<=0.f || !IsAttack(a.action) || a.serial==0u || struck[i*actorCount+i]==a.serial) return;
    bool player=i==unitCount;
    LegionCombatDef def=actions[a.action];
    if (player) def=playerPose[0].strike;
    if (a.role==EliteSword) {
        if (a.action==Dash) def.extent.xz=max(def.extent.xz,float2(2.2f,3.4f));
        if (a.action==Retreat) def.extent.xz=max(def.extent.xz,float2(3.f,2.8f));
        if (a.action==Slam) { def.center.z=.2f; def.extent=max(def.extent,float3(5.8f,2.1f,5.8f)); }
        if (a.action==Whirl) { def.center.z=.1f; def.extent=max(def.extent,float3(5.2f,1.95f,5.2f)); }
    }
    uint blades=0u;
    if (player) blades=playerPose[0].sampleCount>1u?playerPose[0].edge[0].count:0u;
    else if (a.action<=20u) blades=poses[a.bladeSet+17u*a.action].count;
    if (a.action==20u && a.shieldHp<=0.f) return;
    float3 center=a.root+Basis(a.facing,def.center);
    float width=blades>0u?4.5f+length(a.startRoot-a.root):length(def.extent.xz)+length(def.center.xz);
    if (player && blades!=0u) width=playerPose[0].reach;
    float broad=width+1.8f;
    int2 low=Cell(a.root.xz-broad), high=Cell(a.root.xz+broad);
    [loop] for (int z=low.y; z<=high.y; ++z) {
        [loop] for (int x=low.x; x<=high.x; ++x) {
            int2 cell=int2(x,z);
            uint j=work[Head(cell)];
            [loop] for (uint n=0u; j!=NoUnit && n<actorCount; ++n) {
                uint target=j; j=NextUnit(j);
                if (units[target].side==a.side || any(Cell(units[target].root.xz)!=cell)) continue;
                if (struck[i*actorCount+target]==a.serial || units[target].invulnerable>0.f) continue;
                LegionUnit b=units[target];
                if (length(b.root.xz-a.root.xz)>broad) continue;
                bool plate=false;
                float time=0.f;
                float3 hurt=HurtCenter(b);
                if (player && a.action==19u) {
                    float2 dir=SafeDir(playerPose[0].direction.xz,a.facing);
                    float2 side=float2(dir.y,-dir.x);
                    float2 halfXZ=abs(b.facing.y)*b.hurtHalf.xz+abs(b.facing.x)*b.hurtHalf.zx;
                    float2 diff=hurt.xz-a.root.xz;
                    if (dot(diff,dir)<=0.f || abs(dot(side,diff))>.17f+dot(abs(side),halfXZ)) continue;
                }
                if (blades!=0u) {
                    bool front=Front(b,a.root.xz-hurt.xz);
                    if (player) time=HeroSweep(a,b,front,plate);
                    else time=SweepEdge(a,b,def,i,blades,front,plate);
                    if (time>1.f) continue;
                } else {
                    if (!OverlapXZ(center-hurt,a.facing,def.extent,b.facing,b.hurtHalf)) continue;
                    plate=a.action!=Slam && a.action!=Whirl && ReadyGuard(b) && Front(b,a.root.xz-hurt.xz);
                }
                if (!HasSight(HurtCenter(a),hurt,a.id,b.id)) continue;
                AppendContact(i,target,time,plate);
            }
        }
    }
    if (work[ContactHead(i)]!=NoUnit) InterlockedOr(work[ActiveMask(i>>5u)],1u<<(i&31u));
}
