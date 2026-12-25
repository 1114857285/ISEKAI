// Directional casters in the live fracture stream. The two light axes are
// columns of the same DirectX row-vector matrix used by the shadow VS.
cbuffer ShadowView : register(b0) {
    float4 axisX,axisY;
    uint4 first,capacity;
    uint flags,cascade,mesh,drawCount; // bit 0 ortho, bits 1..2: 0 all / 1 fixed / 2 moving, bits 8..31 size cutoff
#if defined(FRACTURE_SHADOW_REST)   // set by the current FractureShadows.inl; an older executable compiles the original layout
    uint restWords;                    // AI_NAV_CROWN_SHADOW_R2: words in `resting` (0: none)
#endif
};
ByteAddressBuffer source : register(t0);       // 208 bytes per instance
ByteAddressBuffer sourceDraws : register(t1);  // D3D12_DRAW_INDEXED_ARGUMENTS
#if defined(FRACTURE_SHADOW_REST)
ByteAddressBuffer resting : register(t2);      // one bit per palette slot (Assembly::restBits)
#endif
RWByteAddressBuffer draws : register(u0);
RWByteAddressBuffer outputData : register(u1); // dispatch commands, then four-row IA buffer

// Four bins: blocks/trim, spall, wedge and slate. The tail of the draw
// buffer records (submitted, rejected) by cascade and mesh for GPU captures.
uint statsOffset(uint bin) { return 80u+8u*(4u*cascade+bin); }
[numthreads(4,1,1)]
void Prepare(uint bin:SV_GroupIndex) {
    if (!capacity[bin]) {
        draws.Store2(statsOffset(bin),uint2(0,0));
        return;
    }
    uint at=20u*bin;
    uint count=min(sourceDraws.Load(at+4),capacity[bin]);
    draws.Store4(at,uint4(sourceDraws.Load(at),0,0,0));
    draws.Store(at+16,0);
    draws.Store2(statsOffset(bin),uint2(count,0));
    // Each indirect command supplies two root constants, then Dispatch.
    uint groups=(count+127u)/128u;
    outputData.Store2(at,uint2(bin,count));
    outputData.Store3(at+8,uint3(min(groups,65535u),(groups+65534u)/65535u,1));
}

float2 projectXY(float3 v) {
    return float2(dot(axisX.xyz,v),dot(axisY.xyz,v));
}
bool overlaps(float4 a,float4 b,float4 c,float4 p) {
    // Include the deformed corners, not just the nominal box. Match the
    // two encodings in shadow_depth_instanced_vs. Every stone hull vertex
    // in fracture_stone.hlsli also lies inside the ordinary unit box.
    float3 halfSize=.5f;
    if (p.w==2.f) {
        halfSize.x+=.25f*(abs(a.w)+abs(b.w));
        halfSize.z+=.5f*abs(c.w);
    } else if (p.w<0.f) {
        halfSize=p.w<-2.e7f?1.25f:.5f+8.f/24.f;
    }
    float2 center=projectXY(p.xyz)+float2(axisX.w,axisY.w);
    float2 radius=halfSize.x*abs(projectXY(a.xyz))+
                  halfSize.y*abs(projectXY(b.xyz))+
                  halfSize.z*abs(projectXY(c.xyz));
    // Match KeepLight in isekai_static_world_batch_cs. Never test camera
    // depth or light Z. Borderline and non-finite candidates stay in.
    float2 guard=(abs(center)+radius+1)*.000008f;
    // AI_NAV_PHYSICS_RENDER_SHADOW_SIZE. Too small to matter in this
    // cascade: the half extent is below the cutoff packed in flags 8..31.
    float tiny=float(flags>>8u)*(1.f/1048576.f);
    bool ortho=(flags&1u)!=0u;
    bool small=ortho&&max(radius.x,radius.y)<tiny;
    return !small && (!ortho || !any(abs(center)>1.08f+radius+guard));
}

groupshared uint accepted;
groupshared uint start;
[numthreads(128,1,1)]
void Cull(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    uint begin=128u*(group.x+65535u*group.y);
    if (begin>=drawCount) return; // uniform, including a partial dispatch row
    if (!lane) accepted=0;
    uint index=begin+lane;
    float4 a=0,b=0,c=0,p=0;
    bool keep=false;
    if (index<drawCount) {
        uint address=(first[mesh]+index)*208u;
        // Check the cache partition before fetching four rows. A restored
        // cascade normally needs only a small moving subset of the city.
        keep=true;
        uint selection=(flags>>1u)&3u;
        [branch] if(selection!=0u){
            uint owner=source.Load(address+176u);
            bool moving=owner!=0u;
            // AI_NAV_CROWN_SHADOW_R2: a body long at rest is baked with the
            // city. The tag is the palette slot over 65535 (65535: untracked).
#if defined(FRACTURE_SHADOW_REST)
            [branch] if(moving&&restWords!=0u){
                uint tag=(uint)round(asfloat(owner)*65535.f);
                if(tag<65535u&&(tag>>5u)<restWords)
                    moving=((resting.Load((tag>>5u)*4u)>>(tag&31u))&1u)==0u;
            }
#endif
            keep=moving==(selection==2u);
        }
        [branch] if(keep){
            a=asfloat(source.Load4(address));
            b=asfloat(source.Load4(address+16));
            c=asfloat(source.Load4(address+32));
            p=asfloat(source.Load4(address+48));
            keep=overlaps(a,b,c,p);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint local=0;
    if (keep) InterlockedAdd(accepted,1u,local);
    GroupMemoryBarrierWithGroupSync();
    // Reserve once per populated group. No bin may consume space from a
    // neighbouring mesh, even when the entire input is visible.
    if (!lane) {
        uint rejected=min(128u,drawCount-begin)-accepted;
        if (rejected) draws.InterlockedAdd(statsOffset(mesh)+4,rejected);
        if (accepted) draws.InterlockedAdd(20u*mesh+4,accepted,start);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!keep) return;
    uint target=(first[mesh]+start+local)*64u;
    outputData.Store4(target,asuint(a));
    outputData.Store4(target+16,asuint(b));
    outputData.Store4(target+32,asuint(c));
    outputData.Store4(target+48,asuint(p));
}
