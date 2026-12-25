// One current-step animation decision per occupied roster entry. The shadow
// and color views expand that same decision, never a previous CPU mirror.
#define LEGION_DEVICE_STRUCTS_ONLY
#include "legion_device_combat_types.hlsli"
#include "legion_device_view_types.hlsli"

struct MeshBin {
    uint first, capacity, indices, padding;
    float3 center; uint bounds;
    float3 extent; uint reserved;
};
struct Instance {
    float4 x,y,z,origin;
    float4 normalX,normalY,normalZ,normalW;
    float4 color,material,uv,uvClamp,stain;
};
StructuredBuffer<LegionUnit> Units : register(t0);
StructuredBuffer<LegionShot> Shots : register(t1);
StructuredBuffer<Outfit> Outfits : register(t2);
StructuredBuffer<float4> Tints : register(t3);
StructuredBuffer<Range> Clips : register(t4);
StructuredBuffer<Range> Frames : register(t5);
StructuredBuffer<LocalPart> Parts : register(t6);
StructuredBuffer<Style> Styles : register(t7);
StructuredBuffer<MeshBin> Bins : register(t8);
RWStructuredBuffer<Packet> Poses : register(u0);
RWStructuredBuffer<Instance> Instances : register(u1);
RWByteAddressBuffer Arguments : register(u2);
cbuffer ViewWork : register(b0) {
    float3 Camera; float Seconds;
    uint ActorCount, ShotCount, BinCount, MaterialFlags;
    uint AtlasReady, StainFlag, View, ClearArguments;
    float ProjectionScale, GuardBand; uint UseFrustum, MotionStride;
    row_major float4x4 WorldToClip;
    float3 Sight; float ClearTo;
};

void SampleClip(uint base, uint index, float progress, out uint first, out uint count, out uint next, out float t) {
    Range clip = Clips[base + index];
    float frame = saturate(progress) * (clip.count - 1u);
    uint k = min((uint)frame, clip.count - 1u);
    Range a = Frames[clip.first + k], b = Frames[clip.first + min(k + 1u, clip.count - 1u)];
    // A nocked arrow or disappearing equipment changes topology. Never
    // interpolate between two unrelated attachments at a visibility edge.
    first = a.first; count = a.count;
    next = b.count == count ? b.first : first;
    t = frac(frame);
}

// Same owner seed as SurfaceMarkSystem::FindOrAddEntityStain. A gait phase
// is not an identity: soldiers who march together still need separate marks.
uint StainSeed(uint entity) {
    uint value = entity ^ 0x9e3779b9u;
    value ^= value >> 16u; value *= 0x7feb352du;
    value ^= value >> 15u; value *= 0x846ca68bu;
    value ^= value >> 16u;
    return max(value,1u);
}

void ChooseActor(uint i, out Packet p) {
    p = (Packet)0;
    Outfit o = Outfits[i];
    if (o.id != Units[i].id || o.generation != Units[i].generation || (Units[i].combatFlags & 32u)) return;
    float3 root = Units[i].root;
    float2 facing = Units[i].facing;
    if (!all(isfinite(root)) || !all(isfinite(facing))) return;
    facing = dot(facing,facing) > 1.e-8f ? normalize(facing) : float2(0,1);
    p.right = float4(float3(facing.y,0,-facing.x) * o.scale,root.x);
    p.up = float4(0,o.scale,0,root.y);
    p.forward = float4(float3(facing.x,0,facing.y) * o.scale,root.z);
    p.boundsClass = o.elite;
    p.blood = saturate(Units[i].blood);
    p.stainSeed = StainSeed(o.id);
    bool dead = Units[i].hp <= 0.f;
    bool airborne = Units[i].airRemaining > 0.f;
    bool landing = Units[i].landingTime > 0.f;
    bool recovering = Units[i].reviveTime > 0.f;
    float d2 = dot(root-Camera,root-Camera);
    uint lod = o.elite || d2 <= 32.f*32.f ? 0u :
        d2 <= 72.f*72.f || dead || recovering || airborne || landing ? 1u : 2u;
    // Bit 0: atlas; 1..7: weapon transfer only on a confirmed melee hit;
    // 8..15: residual wetness after death. Never paint a weapon merely
    // because its wielder was hurt or a projectile hit somebody else.
    uint wet = uint(round(255.f*saturate(1.f-Units[i].deadTime*.055f)));
    p.appearance = (AtlasReady && d2 < 36.f*36.f ? 1u : 0u)
        | ((Units[i].combatFlags >> 25u) << 1u) | (wet << 8u);
    // Match the forward path's existing close-crowd coverage, but decide
    // the transition only once per friendly actor. Never clip a CSM caster.
    if (ClearTo>0.f && Units[i].side==0u) {
        float3 head=root+float3(0,clamp(Camera.y-root.y,.45f,1.69f),0)-Camera;
        float depth=dot(head,Sight);
        float side=length(head-depth*Sight);
        float occlusion=(1-smoothstep(.43f,.94f,side))*(1-smoothstep(ClearTo-.5f,ClearTo,depth));
        if (depth>-.40f) p.appearance|=uint(saturate(occlusion)*254.f)<<16u;
    }
    bool broken = Units[i].shieldMax > 0.f && Units[i].shieldHp <= 0.f;
    uint base = (broken ? o.brokenClips : o.clips) + lod * (MotionStride ? MotionStride : 31u);
    float gait = frac(Units[i].phase);
    float speed = length(Units[i].velocity);
    bool guard = !broken && Units[i].guard > .5f;
    uint action = Units[i].action;
    // Capture the bearing from the accepted contact. Do not reclassify
    // against a new facing after a medic turns a recovering soldier.
    uint bearing = (Units[i].combatFlags >> 16u) & 7u;
    if (bearing > 4u || MotionStride < DirectionalStride) bearing = 0;
    uint defeat = MotionStride >= DirectionalStride ?
        ((o.defeatBySide >> (2u*bearing)) & 3u) : o.fallVariant;
    uint primary = 0, secondary = 0;
    float time = 0, other = 0, mix = 0;
    if (airborne) {
        // AirRemaining includes a probe timeout. Derive normalized flight
        // from the velocity curve instead so contact never waits for it.
        float t = Units[i].airTime;
        float v0 = Units[i].airVelocity.y+18.f*t;
        float arc = saturate((9.f*t)/max(.001f,v0));
        primary = MotionStride > Flight ? Flight : 12u;
        time = primary == Flight ? arc : .15f+.6f*arc;
    } else if (dead) {
        primary = Fall0 + defeat;
        time = smoothstep(0.f,o.fallDuration,Units[i].deadTime);
    } else if (recovering) {
        primary = defeat && MotionStride >= DirectionalStride ? RecoverRight + defeat - 1u : Recover;
        time = 1.f - Units[i].reviveTime/o.reviveDuration;
    } else if (landing && MotionStride > Landing) {
        primary = Landing;
        time = 1.f - Units[i].landingTime/.55f;
    } else if (action == 12u || Units[i].stun > .001f) {
        primary = bearing >= 2u ? HitRight + bearing - 2u : 12u;
        time = action == 12u && Units[i].actionDuration > .001f ?
            Units[i].actionTime/Units[i].actionDuration : 1.f - saturate(Units[i].stun/.52f);
    } else if (Units[i].medicalDuration > .001f) {
        primary = Units[i].medicalDuration > 1.f ? ReviveCast : Support;
        time = Units[i].medicalTime / Units[i].medicalDuration;
    } else if (guard && Units[i].shieldPulse > 0.f && MotionStride > ShieldContact) {
        primary = ShieldContact;
        time = 1.f - Units[i].shieldPulse/.18f;
    } else if (action > 0 && action <= 18u && action != 13u) {
        primary = action;
        time = Units[i].actionTime / max(.001f,Units[i].actionDuration);
    } else {
        primary = guard ? Guard : 0;
        time = frac((Seconds + o.phaseOffset) / (guard ? o.guardCycle : o.idleCycle));
        if (speed > .06f && speed <= o.walkEnd) {
            secondary = guard ? GuardWalk : Walk;
            other = gait;
            mix = smoothstep(.06f,min(.55f,o.walkEnd),speed);
        } else if (speed > o.walkEnd) {
            primary = guard ? GuardWalk : Walk;
            secondary = guard ? GuardRun : Run;
            time = other = gait;
            mix = saturate((speed - o.walkEnd) / (o.runStart - o.walkEnd));
        }
    }
    if (mix >= .999f) { primary = secondary; time = other; mix = 0; }
    SampleClip(base,primary,time,p.first,p.count,p.next,p.t);
    if (mix > .001f) {
        uint count;
        SampleClip(base,secondary,other,p.second,count,p.secondNext,p.u);
        if (count == p.count) p.mixWeight = mix;
    }
}

void ChooseShot(uint j, out Packet p) {
    p = (Packet)0;
    if (Shots[j].alive != 1u || Shots[j].kind >= ShotKinds) return;
    float3 pos = Shots[j].position;
    float3 f = Shots[j].velocity;
    if (dot(f,f) < 1.e-8f) f = pos - Shots[j].previous;
    if (!all(isfinite(f)) || !all(isfinite(pos))) return;
    f = dot(f,f) > 1.e-8f ? normalize(f) : float3(0,0,1);
    float3 r = normalize(cross(abs(f.y)>.92f ? float3(1,0,0) : float3(0,1,0),f));
    p.right = float4(r,pos.x);
    p.up = float4(cross(f,r),pos.y);
    p.forward = float4(f,pos.z);
    p.boundsClass = Shots[j].kind;
    uint side = Shots[j].side == 1u ? 1u : 0u;
    uint index = Shots[j].kind + side * ShotKinds;
    // The second motion channel is unused on projectiles. Its interpolation
    // scalar holds the arrow's visual scale (the magic core is never scaled).
    p.u = 1.f;
    if (MotionStride >= DirectionalStride && (Shots[j].kind == 0u || Shots[j].kind == 5u)) {
        uint source = Shots[j].source;
        [branch] if (source < ActorCount) {
            p.u = Outfits[source].arrowScale;
        } else if (source == ActorCount && Shots[j].kind == 0u) {
            float visual = asfloat(Shots[j].flags);
            if (isfinite(visual) && abs(visual) > .001f) {
                if (visual < 0.f) index = 2u*ShotKinds+side;
                p.u = abs(visual);
            }
        }
    }
    Range frame = Frames[index];
    p.first = p.next = frame.first;
    p.count = frame.count;
}

[numthreads(64,1,1)]
void SelectPoses(uint3 id : SV_DispatchThreadID) {
    if (id.x >= ActorCount + ShotCount) return;
    Packet p;
    [branch] if (id.x < ActorCount) ChooseActor(id.x,p);
    else ChooseShot(id.x - ActorCount,p);
    Poses[id.x] = p;
}

bool Visible(Packet p, bool shot) {
    if (!p.count || (View && shot)) return false;
    if (!UseFrustum) return true;
    // Same coverage as BuildProjectileArrowInstanceSubmission and
    // BattlefieldSoldierIntersectsMainView, including the larger orbs.
    float radius = shot ? (p.boundsClass==4u ? 4.f : p.boundsClass==3u ? 2.f : 1.25f)
                        : (p.boundsClass ? 4.8f : 3.2f);
    float3 center = float3(p.right.w,p.up.w,p.forward.w);
    center.y += shot ? 0 : p.boundsClass ? 1.8f : 1.15f;
    float4 clip = mul(float4(center,1),WorldToClip);
    if (!all(isfinite(clip))) return true;
    if (View) {
        // Each orthographic CSM slice uses its own XY footprint. Geometry
        // outside the eye frustum can still cast into a visible receiver.
        float4x4 columns = transpose(WorldToClip);
        float2 extent = radius * float2(length(columns[0].xyz),length(columns[1].xyz));
        return all(abs(clip.xy) <= 1.0801f + extent);
    }
    float pad = radius*ProjectionScale + max(0.f,clip.w)*(shot ? .20f : GuardBand) + .0001f;
    float w = clip.w + pad;
    return w >= 0.f && all(abs(clip.xy)<=w) && clip.z>=-pad && clip.z<=w;
}

LocalPart Blend(LocalPart a, LocalPart b, float t) {
    if (a.style == b.style) {
        a.x = lerp(a.x,b.x,t);
        a.y = lerp(a.y,b.y,t);
        a.z = lerp(a.z,b.z,t);
    }
    return a;
}
float3 Rotate(Packet p, float3 v) {
    return p.right.xyz*v.x + p.up.xyz*v.y + p.forward.xyz*v.z;
}

[numthreads(32,1,1)]
void Expand(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint i = group.x;
    if (ClearArguments) {
        uint bin = i*32u + lane;
        if (bin < BinCount) {
            Arguments.Store4(bin*20u,uint4(Bins[bin].indices,0,0,0));
            Arguments.Store(bin*20u+16u,0);
        }
        return;
    }
    Packet p = Poses[i];
    bool shot = i >= ActorCount;
    if (!Visible(p,shot)) return;
    for (uint k = lane; k < p.count; k += 32u) {
        LocalPart part = Parts[p.first+k];
        Style s = Styles[part.style];
        if (View && s.alpha < .999f) continue;
        if (shot && s.partId>=1u && s.partId<=5u) {
            part.x *= p.u; part.y *= p.u; part.z *= p.u;
        }
        if (p.t > .0001f) part = Blend(part,Parts[p.next+k],p.t);
        [branch] if (p.mixWeight > .001f) {
            LocalPart second = Blend(Parts[p.second+k],Parts[p.secondNext+k],p.u);
            part = Blend(part,second,p.mixWeight);
        }
        float3 x = Rotate(p,part.x.xyz), y = Rotate(p,part.y.xyz), z = Rotate(p,part.z.xyz);
        float3 pos = Rotate(p,float3(part.x.w,part.y.w,part.z.w)) + float3(p.right.w,p.up.w,p.forward.w);
        uint index;
        Arguments.InterlockedAdd(s.bin * 20u + 4u,1u,index);
        // capacity = sum of each profile's maximum simultaneous count for
        // this mesh, across every frame/LOD and both shield states.
        uint dst = Bins[s.bin].first + index;
        Instances[dst].x = float4(x,0);
        Instances[dst].y = float4(y,0);
        Instances[dst].z = float4(z,0);
        Instances[dst].origin = float4(pos,1);
        if (View) continue;
        float3 nx = cross(y,z), ny = cross(z,x), nz = cross(x,y);
        float det = dot(x,nx);
        bool valid = isfinite(det) && abs(det)>1.e-8f;
        float invDet = valid ? rcp(det) : 0;
        Instances[dst].normalX = float4(valid ? nx*invDet : float3(1,0,0),0);
        Instances[dst].normalY = float4(valid ? ny*invDet : float3(0,1,0),0);
        Instances[dst].normalZ = float4(valid ? nz*invDet : float3(0,0,1),0);
        Instances[dst].normalW = float4(0,0,0,1);
        float4 color = s.color;
        if (!shot && s.tint < PaletteSize) color = Tints[i*PaletteSize+s.tint];
        uint flags = s.flags | (shot ? 0u : MaterialFlags) | ((p.appearance & 1u) ? s.atlasFlags : 0u);
        float4 stain = 0;
        float amount = s.weapon ? float((p.appearance >> 1u) & 127u) / 127.f : p.blood;
        if (amount > .001f) {
            flags |= StainFlag;
            uint key = p.stainSeed ^ (s.weapon ? 0x51ed270bu : 0u);
            float seed = float(key & 0x00ffffffu) / 16777216.f;
            stain = float4(amount,frac(seed + float(s.partId)*.17320508f),
                float((p.appearance >> 8u)&255u)/255.f,(float)s.weapon);
        }
        if (!shot && (p.appearance>>16u)!=0u) color.a=-2.f+float(p.appearance>>16u)/255.f;
        Instances[dst].color = color;
        Instances[dst].material = float4(s.metallic,s.roughness,s.alpha,(float)flags);
        Instances[dst].uv = float4(s.tiling,s.tiling,0,0);
        Instances[dst].uvClamp = float4(0,0,1,1);
        Instances[dst].stain = stain;
    }
}
