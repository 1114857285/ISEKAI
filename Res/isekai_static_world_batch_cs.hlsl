// Isekai immutable primitive compaction. One output slot per source item in
// each bin; one D3D12_DRAW_INDEXED_ARGUMENTS per mesh/texture compatible bin.
// DrawIndexed reads the real GPU-written InstanceCount, not a CPU estimate.
ByteAddressBuffer Source : register(t0);
struct MeshBin {
    uint4 draw;
    float3 localCenter; uint hasLocalBounds;
    float3 localExtent; uint reserved;
};
StructuredBuffer<MeshBin> Bins : register(t1);
RWByteAddressBuffer InstanceStream : register(u0);
RWByteAddressBuffer DrawArguments : register(u1);
cbuffer Work : register(b0) {
    row_major float4x4 WorldToClip;
    float3 ActiveMin; uint HasBounds;
    float3 ActiveMax; uint HasFrustum;
    float ProjectionScale, GuardBand;
    uint ItemCount, BinCount, Phase;
    uint LightClip; uint2 Padding;
    row_major float4x4 WorldToLight;
};

static const uint SourceBytes=240, PackedBytes=208, ArgsBytes=20;

bool Keep(float3 lo,float3 hi) {
    if (HasBounds && (any(hi<ActiveMin)||any(lo>ActiveMax))) return false;
    if (HasFrustum != 1) return true;
    const float4 clip=mul(float4((lo+hi)*0.5,1),WorldToClip);
    if (!all(isfinite(clip))) return true;
    const float padding=length((hi-lo)*0.5)*ProjectionScale+max(0,clip.w)*GuardBand;
    // Keep numerical border cases. The legacy CPU sphere test has the same
    // guard band and the actual draw is still clipped by fixed function DX12.
    const float guard=(dot(abs(clip),float4(1,1,1,1))+padding+1)*0.000002;
    const float w=clip.w+padding+guard;
    return w>=0 && all(abs(clip.xy)<=w) && clip.z>=-padding-guard && clip.z<=w;
}

bool KeepMain(uint primitive, MeshBin bin) {
    if (HasFrustum != 2 || !bin.hasLocalBounds) return true;
    const float4x4 world = float4x4(asfloat(Source.Load4(primitive)),
        asfloat(Source.Load4(primitive+16)),asfloat(Source.Load4(primitive+32)),asfloat(Source.Load4(primitive+48)));
    if (any(float4(world[0].w,world[1].w,world[2].w,world[3].w)!=float4(0,0,0,1))) return true;
    const float3 c=mul(float4(bin.localCenter,1),world).xyz;
    const float3 r=bin.localExtent;
    const float3 e=r.x*abs(world[0].xyz)+r.y*abs(world[1].xyz)+r.z*abs(world[2].xyz);
    if (!all(isfinite(c)) || !all(isfinite(e))) return true;
    // Same four plane tests and world AABB as MainViewVisibility. Preserve
    // the guard band; a tiny extra rounding allowance covers GPU FMA order.
    const float4x4 planes=transpose(WorldToClip);
    const float4 w=1.02*planes[3];
    [unroll] for (uint i=0;i<4;++i) {
        const float4 p=w+((i&1u)?-1.0:1.0)*planes[i>>1u];
        const float3 ap=abs(p.xyz);
        const float support=dot(c,p.xyz)+p.w+dot(e,ap);
        const float scale=dot(abs(c)+e,ap)+abs(p.w);
        if (support<-(0.0001+0.000011*scale)) return false;
    }
    return true;
}

bool KeepLight(uint primitive, MeshBin bin) {
    if (!LightClip || !bin.hasLocalBounds) return true;
    const float4x4 localToWorld = float4x4(asfloat(Source.Load4(primitive)),
        asfloat(Source.Load4(primitive+16)),asfloat(Source.Load4(primitive+32)),asfloat(Source.Load4(primitive+48)));
    const float4x4 localToLight = mul(localToWorld,WorldToLight);
    if (any(float4(localToLight[0].w,localToLight[1].w,localToLight[2].w,localToLight[3].w)!=float4(0,0,0,1))) return true;
    const float2 center=mul(float4(bin.localCenter,1),localToLight).xy;
    const float3 ex=bin.localExtent;
    const float2 extent=ex.x*abs(localToLight[0].xy)+ex.y*abs(localToLight[1].xy)+ex.z*abs(localToLight[2].xy);
    if (!all(isfinite(center)) || !all(isfinite(extent))) return true;
    // Match RenderShadowCasterClip: only lateral orthographic footprint
    // matters. Do not clip on the light's depth axis or use eye-space Z.
    const float2 guard=(abs(center)+extent+1)*0.000008;
    return all(abs(center)<=1.08+extent+guard);
}

[numthreads(64,1,1)]
void main(uint3 thread : SV_DispatchThreadID) {
    const uint i=thread.x;
    if (Phase==0) {
        if (i<BinCount) {
            DrawArguments.Store4(i*ArgsBytes,uint4(Bins[i].draw.z,0,0,0));
            DrawArguments.Store(i*ArgsBytes+16,0);
        }
        return;
    }
    if (i>=ItemCount) return;
    const uint start=i*SourceBytes;
    const uint4 low=Source.Load4(start);
    const float3 hi=asfloat(Source.Load3(start+16));
    if (low.w>=BinCount || !Keep(asfloat(low.xyz),hi)) return;
    const MeshBin bin=Bins[low.w];
    // The CPU layout validates contiguous bins before upload. Keep the
    // shader's ownership check ahead of the atomic and stream writes.
    if (i<bin.draw.x || i-bin.draw.x>=bin.draw.y || !KeepMain(start+32,bin) || !KeepLight(start+32,bin)) return;
    uint slot;
    DrawArguments.InterlockedAdd(low.w*ArgsBytes+4,1,slot);
    if (slot>=bin.draw.y) return;
    const uint destination=(bin.draw.x+slot)*PackedBytes;
    [unroll] for (uint offset=0;offset<PackedBytes;offset+=16)
        InstanceStream.Store4(destination+offset,Source.Load4(start+32+offset));
}
