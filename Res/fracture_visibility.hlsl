// AI_NAV_FRACTURE_VISIBILITY. After all shadow views and the structural
// depth prefix. Cover the actual D24 pixels of this frame. No history, no
// assumption that a wall that blocked sight last frame still exists.
#include "fracture_material.hlsli"
cbuffer Camera : register(b0) {
    float4 axisX,axisY,axisZ,projection;
    uint2 pixels;
    uint tilePitch,flagsOffset;
    float2 pixelShift;
#if defined(FRACTURE_FACADE_ATLAS)
    uint stoneFlag;
#endif
}
Texture2D<float> surface : register(t0);
#if defined(FRACTURE_FACADE_ATLAS)
StructuredBuffer<Facing> decor : register(t1);
#endif
RWByteAddressBuffer geometry : register(u0); // main opaque instances, 208 bytes
RWByteAddressBuffer draws : register(u1);    // edit just the first draw
RWByteAddressBuffer scratch : register(u2);  // the retired 64-byte shadow stream
RWByteAddressBuffer jobs : register(u3);

groupshared float grid[64];
[numthreads(8,8,1)]
void Depth(uint3 group:SV_GroupID,uint3 thread:SV_GroupThreadID,uint lane:SV_GroupIndex) {
    if(group.x==0&&group.y==0&&lane==0){
        uint count=draws.Load(4);
        scratch.Store4(0,uint4(count,0,0,0));
        draws.Store(4,0);
        uint groups=(count+127u)/128u;
        jobs.Store3(0,uint3(min(groups,65535u),(groups+65534u)/65535u,1));
    }
    uint2 base=group.xy*32+thread.xy*4;
    float farZ=0;
    [unroll] for(uint j=0;j<4;++j)
    [unroll] for(uint i=0;i<4;++i)
        farZ=max(farZ,surface.Load(int3(min(base+uint2(i,j),pixels-1),0)));
    grid[lane]=farZ;
    GroupMemoryBarrierWithGroupSync();
    // One record per 32x32 tile. Four by four child records at 8x8.
    uint at=16u+68u*(group.x+tilePitch*group.y);
    float child=0;
    if(lane<16){
        uint k=2*(lane&3u)+16*(lane>>2);
        child=max(max(grid[k],grid[k+1]),max(grid[k+8],grid[k+9]));
        scratch.Store(at+4u*lane,asuint(child));
    }
    GroupMemoryBarrierWithGroupSync();
    if(lane<16)grid[lane]=child;
    GroupMemoryBarrierWithGroupSync();
    if(lane==0){
        float peak=0;
        [unroll] for(uint t=0;t<16;++t)peak=max(peak,grid[t]);
        scratch.Store(at+64,asuint(peak));
    }
}

float3 toView(float3 v) {
    return float3(dot(axisX.xyz,v),dot(axisY.xyz,v),dot(axisZ.xyz,v));
}
float deepest(uint2 p,bool coarse){
    uint2 tile=coarse?p:(p>>2);
    uint offset=coarse?16:((p.x&3u)+4*(p.y&3u));
    return asfloat(scratch.Load(16u+68u*(tile.x+tilePitch*tile.y)+4u*offset));
}
bool visible(uint index) {
    uint start=index*208u;
    float4 a=asfloat(geometry.Load4(start)),b=asfloat(geometry.Load4(start+16));
    float4 c=asfloat(geometry.Load4(start+32)),p=asfloat(geometry.Load4(start+48));
    // Same tapered charts and displaced corner bounds as the shadow stream.
    float3 halfSize=.5;
    if(p.w==2){
        halfSize.x+=.25*(abs(a.w)+abs(b.w));
        halfSize.z+=.5*abs(c.w);
    }else if(p.w<0)halfSize=p.w<-2.e7f?1.25f:.5+8.f/24.f;
    float3 centre=toView(p.xyz)+float3(axisX.w,axisY.w,axisZ.w);
    float3 extent=abs(toView(a.xyz))*halfSize.x+abs(toView(b.xyz))*halfSize.y+
                  abs(toView(c.xyz))*halfSize.z+.012;
    float nearZ=centre.z-extent.z,farZ=centre.z+extent.z;
    bool keep=farZ>0;
    [branch] if(nearZ>=.36){
        float2 corner=centre.xy*float2(1,-1);
        float2 a0=projection.xy*(corner-extent.xy),a1=projection.xy*(corner+extent.xy);
        float2 lo=(.5+.5*min(a0/nearZ,a0/farZ))*pixels+pixelShift-1.5;
        float2 hi=(.5+.5*max(a1/nearZ,a1/farZ))*pixels+pixelShift+1.5;
        keep=all(hi>=0)&&all(lo<float2(pixels));
        [branch] if(keep){
            // Never sample just the corners of a rectangle that spans other tiles.
            uint2 l=(uint2)max(lo,0.f),h=(uint2)min(hi,float2(pixels-1));
            bool coarse=any((h>>3)>(l>>3)+1);
            uint2 s=l>>(coarse?5:3),e=h>>(coarse?5:3);
            [branch] if(all(e<=s+1)){
                float depth=max(max(deepest(s,coarse),deepest(e,coarse)),
                                max(deepest(uint2(s.x,e.y),coarse),deepest(uint2(e.x,s.y),coarse)));
                // Allow for depth quantisation and separate VS/CS transform rounding.
                keep=projection.z+projection.w/nearZ<=depth+.00000048;
            }
        }
    }
    return keep;
}

groupshared uint kept;
[numthreads(128,1,1)]
void Classify(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint i=128u*(group.x+65535u*group.y)+lane;
    if(!lane)kept=0;
    GroupMemoryBarrierWithGroupSync();
    if(i<scratch.Load(0)){
        uint keep=visible(i)?1u:0u;
        scratch.Store(flagsOffset+4*i,keep);
        if(keep)InterlockedAdd(kept,1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if(!lane&&kept)draws.InterlockedAdd(4,kept);
}

// Exactly K records survive. Every hole in [0,K) has one matching live
// record in [K,N). Relocate only those records, with disjoint reads/writes.
// The other mesh bins stay at their existing indirect offsets.
groupshared uint holes,tail,startHole,startTail;
[numthreads(128,1,1)]
void Pair(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint i=128u*(group.x+65535u*group.y)+lane;
    uint n=scratch.Load(0),k=draws.Load(4);
    if(!i)scratch.Store(12,k);
    if(!lane){holes=0;tail=0;}
    bool low=i<k,move=false;
    if(i<n)move=low!=(scratch.Load(flagsOffset+4*i)!=0);
    GroupMemoryBarrierWithGroupSync();
    uint rank=0;
    if(move){
        if(low)InterlockedAdd(holes,1,rank);
        else InterlockedAdd(tail,1,rank);
    }
    GroupMemoryBarrierWithGroupSync();
    if(!lane){
        if(holes)scratch.InterlockedAdd(4,holes,startHole);
        if(tail)scratch.InterlockedAdd(8,tail,startTail);
    }
    GroupMemoryBarrierWithGroupSync();
    // Reuse the dead flag in a hole for its partner rank. A survivor
    // already in the prefix keeps flag 1. The two lists are disjoint.
    if(move){
        if(low)scratch.Store(flagsOffset+4*i,2u+startHole+rank);
        else scratch.Store(flagsOffset+4*(n+startTail+rank),i);
    }
}
[numthreads(128,1,1)]
void Move(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint i=128u*(group.x+65535u*group.y)+lane;
    uint4 spans=scratch.Load4(0);
    if(i>=spans.w)return;
    uint flag=scratch.Load(flagsOffset+4*i);
    uint dst=208u*i,src=dst;
    [branch] if(flag>1u)src=208u*scratch.Load(flagsOffset+4*(spans.x+flag-2u));
#if defined(FRACTURE_FACADE_ATLAS)
    uint key=(uint)asfloat(geometry.Load(src+180));
    [branch] if(!key)
#endif
    {
        if(src==dst)return;
        [unroll]for(uint j=0;j<208u;j+=16u)
            geometry.Store4(dst+j,geometry.Load4(src+j));
        return;
    }
#if defined(FRACTURE_FACADE_ATLAS)
    // Only the geometry and owner/key pair exist for a standing facade.
    // Materialise the surface at its final address, including unmoved ones.
    Instance o=(Instance)0;
    o.x=asfloat(geometry.Load4(src));
    o.y=asfloat(geometry.Load4(src+16));
    o.z=asfloat(geometry.Load4(src+32));
    if(src!=dst){
        geometry.Store4(dst,asuint(o.x));
        geometry.Store4(dst+16,asuint(o.y));
        geometry.Store4(dst+32,asuint(o.z));
        geometry.Store4(dst+48,geometry.Load4(src+48));
    }
    finishCube(o,decor[key-1u].surface,stoneFlag,0,false,0,float4(0,0,0,1));
    geometry.Store4(dst+64,asuint(o.normalX));
    geometry.Store4(dst+80,asuint(o.normalY));
    geometry.Store4(dst+96,asuint(o.normalZ));
    geometry.Store4(dst+112,asuint(o.normalW));
    geometry.Store4(dst+128,asuint(o.color));
    geometry.Store4(dst+144,asuint(o.material));
    geometry.Store4(dst+160,asuint(o.uv));
    geometry.Store4(dst+176,asuint(o.uvClamp));
    geometry.Store4(dst+192,asuint(o.stain));
#endif
}
