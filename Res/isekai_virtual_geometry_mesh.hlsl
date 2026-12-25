#include "isekai_virtual_geometry_page.hlsli"
#include "isekai_virtual_geometry_view_cull.hlsli"

// A group consumes one existing compacted block, not one draw command. A
// material dispatch binds its list at t19. The list is in the existing
// 24-byte command layout; the block address is the first DWORD of each row.
// No extra full-resolution index/vertex buffer or CPU geometry copy is needed.
ByteAddressBuffer PageMemory : register(t18);
ByteAddressBuffer MaterialCut : register(t19);
static const uint CommandStride=24, MaxVertices=64, MaxTriangles=124, GroupSize=64;

// Bit 0 selects shadow, bit 1 clips inside MS, bit 2 clips before MS in AS,
// bit 3 pairs adjacent surviving blocks without changing the culling bounds.
#ifndef IVG_MESH_VARIANT
#define IVG_MESH_VARIANT IVG_MESH_SHADOW
#endif

#if (IVG_MESH_VARIANT & 1)
cbuffer ShadowFrameConstants : register(b0) {
    row_major float4x4 LightViewProjection;
    float4 LightDirection;
    float4 ShadowParams;
};
cbuffer GltfShadowObjectConstants : register(b1) { row_major float4x4 ModelMatrix; };
struct VertexOutput { float4 position : SV_POSITION; };
VertexOutput LoadVertex(uint address) {
    const float4 local=float4(asfloat(PageMemory.Load3(address)),1);
    VertexOutput result;
    result.position=mul(mul(local,ModelMatrix),LightViewProjection);
    return result;
}
#else
#include "gltf_surface_vertex.hlsli"
cbuffer Object : register(b0) {
    row_major float4x4 ProjectionMatrix;
    row_major float4x4 ViewMatrix;
    row_major float4x4 ModelMatrix;
    row_major float4x4 ITModelMatrix;
    float4 InstanceTintLinear;
};
VertexOutput LoadVertex(uint address) {
    const IvgPulledVertex v=IvgReadVertex(PageMemory,address);
    return MakeGltfSurfaceVertex(v.position,v.normal,v.tangent.xyz,v.tangent.w,v.uv,ModelMatrix,ITModelMatrix,
        ViewMatrix,ProjectionMatrix,InstanceTintLinear.rgb);
}
#endif

#if (IVG_MESH_VARIANT & 2)
groupshared uint cornerMasks[8];

uint OutsideSides(float4 local) {
    float4 clip=mul(local,ModelMatrix);
    float4 magnitude=mul(abs(local),abs(ModelMatrix));
#if (IVG_MESH_VARIANT & 1)
    clip=mul(clip,LightViewProjection);
    magnitude=mul(magnitude,abs(LightViewProjection));
#else
    clip=mul(mul(clip,ViewMatrix),ProjectionMatrix);
    magnitude=mul(mul(magnitude,abs(ViewMatrix)),abs(ProjectionMatrix));
#endif
    // Bound error against the magnitudes of the products before cancellation.
    // Don't use near/far tests: shadow raster depth bias must stay authoritative.
    const float2 guard=(magnitude.xy+magnitude.w+1.0)*0.00002;
    if (!all(isfinite(clip))||!all(isfinite(guard))) return 0;
    return (clip.x+clip.w < -guard.x ? 1u : 0u) |
        (clip.w-clip.x < -guard.x ? 2u : 0u) |
        (clip.y+clip.w < -guard.y ? 4u : 0u) |
        (clip.w-clip.y < -guard.y ? 8u : 0u);
}

bool OutsidePass(uint block,uint lane) {
    // The unchanged IVG1 page validator verifies these are the exact bounds
    // of every stored vertex before it makes the block GPU-resident.
    if (lane<8u) {
        const float3 lo=asfloat(PageMemory.Load3(block+12)),hi=asfloat(PageMemory.Load3(block+24));
        const float3 corner=float3(lane&1u ? hi.x : lo.x,lane&2u ? hi.y : lo.y,lane&4u ? hi.z : lo.z);
        cornerMasks[lane]=OutsideSides(float4(corner,1));
    }
    GroupMemoryBarrierWithGroupSync();
    uint outside=15u;
    [unroll] for (uint corner=0;corner<8u;++corner) outside &= cornerMasks[corner];
    // A convex box is outside only if all eight corners fail the same plane.
    return outside!=0;
}
#endif

#if (IVG_MESH_VARIANT & 4)
struct IvgAmplificationPayload {
    uint blocks[IvgAmplificationWidth];
#if (IVG_MESH_VARIANT & 8)
    uint partners[IvgAmplificationWidth]; // zero is not a valid page block address
#endif
};
groupshared IvgAmplificationPayload meshPayload;
groupshared uint surviveMask;
#if (IVG_MESH_VARIANT & 8)
groupshared uint joinedOddLanes;
groupshared uint liveBlocks[IvgAmplificationWidth],liveCounts[IvgAmplificationWidth];
#endif
groupshared float4 sidePlanes[4];
groupshared float4 roundoffX,roundoffY;

float4 ClipColumn(float4x4 m,uint col) {
    return float4(m[0][col],m[1][col],m[2][col],m[3][col]);
}

bool BeforeMeshOutside(float3 lo,float3 hi) {
    const float4 extent=float4(max(abs(lo),abs(hi)),1);
    [unroll] for (uint i=0;i<4u;++i) {
        if (IvgOutsideSide(sidePlanes[i],i<2u?roundoffX:roundoffY,lo,hi,extent,0.00002)) return true;
    }
    return false;
}

[numthreads(IvgAmplificationWidth,1,1)]
void amplify(uint3 threadId : SV_DispatchThreadID,uint lane : SV_GroupIndex) {
    if (lane==0) {
#if (IVG_MESH_VARIANT & 1)
        const float4x4 m=mul(ModelMatrix,LightViewProjection);
        const float4x4 absM=mul(abs(ModelMatrix),abs(LightViewProjection));
#else
        const float4x4 m=mul(mul(ModelMatrix,ViewMatrix),ProjectionMatrix);
        const float4x4 absM=mul(mul(abs(ModelMatrix),abs(ViewMatrix)),abs(ProjectionMatrix));
#endif
        const float4 w=ClipColumn(m,3),x=ClipColumn(m,0),y=ClipColumn(m,1);
        sidePlanes[0]=w+x;sidePlanes[1]=w-x;
        sidePlanes[2]=w+y;sidePlanes[3]=w-y;
        // Bound the error of the composed plane and staged vertex products
        // before cancellation, keeping the same margin near clip edges.
        const float4 absW=ClipColumn(absM,3);
        roundoffX=absW+ClipColumn(absM,0);
        roundoffY=absW+ClipColumn(absM,1);
        surviveMask=0;
#if (IVG_MESH_VARIANT & 8)
        joinedOddLanes=0;
#endif
    }
    GroupMemoryBarrierWithGroupSync();
    uint block=0;
    bool emitted=false;
    if (threadId.x<MaterialCut.Load(4)) {
        block=MaterialCut.Load(threadId.x*CommandStride);
        emitted=!BeforeMeshOutside(asfloat(PageMemory.Load3(block+12)),asfloat(PageMemory.Load3(block+24)));
        if (emitted) InterlockedOr(surviveMask,1u<<lane);
    }
#if (IVG_MESH_VARIANT & 8)
    liveBlocks[lane]=emitted?block:0;
    liveCounts[lane]=emitted?PageMemory.Load(block+8):0;
#endif
    GroupMemoryBarrierWithGroupSync();
#if (IVG_MESH_VARIANT & 8)
    // Pair only immediately adjacent surviving lanes. Every pair already
    // shares one material bucket (or one depth-only view), instance and PSO.
    // Never grow a culling box or touch geometry in an absent block.
    if ((lane&1u)!=0&&emitted&&liveBlocks[lane-1]!=0) {
        const uint a=liveCounts[lane-1],b=liveCounts[lane];
        if ((a&65535u)+(b&65535u)<=MaxVertices&&(a>>16)+(b>>16)<=MaxTriangles)
            InterlockedOr(joinedOddLanes,1u<<lane);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint independent=surviveMask&~joinedOddLanes;
    if (independent&(1u<<lane)) {
        const uint offset=countbits(independent&((1u<<lane)-1u));
        meshPayload.blocks[offset]=block;
        // IvgAmplificationWidth is even; lane|1 never leaves the group.
        const uint mate=lane|1u;
        meshPayload.partners[offset]=(lane!=mate&&(joinedOddLanes&(1u<<mate)))?liveBlocks[mate]:0;
    }
    DispatchMesh(countbits(independent),1,1,meshPayload);
#else
    if (emitted) meshPayload.blocks[countbits(surviveMask&((1u<<lane)-1u))]=block;
    // Full-group compaction stays correct on any vendor wave width.
    // DispatchMesh itself synchronizes payload writes with its children.
    DispatchMesh(countbits(surviveMask),1,1,meshPayload);
#endif
}
#endif

[numthreads(GroupSize,1,1)]
[outputtopology("triangle")]
void main(uint3 group : SV_GroupID,uint lane : SV_GroupIndex,
#if (IVG_MESH_VARIANT & 4)
    in payload IvgAmplificationPayload payload,
#endif
    out vertices VertexOutput verticesOut[MaxVertices],out indices uint3 indicesOut[MaxTriangles]) {
#if (IVG_MESH_VARIANT & 4)
    const uint block=payload.blocks[group.x];
#else
    const uint block=MaterialCut.Load(group.x*CommandStride);
#endif
    const uint counts=PageMemory.Load(block+8);
    const uint nv=counts&65535u,nt=counts>>16;
    // Uniform guards are intentionally fail-closed. Production admission
    // must validate all commands before suppressing an ordinary mesh.
    bool eligible=nv>=3&&nv<=MaxVertices&&nt>0&&nt<=MaxTriangles;
#if (IVG_MESH_VARIANT & 8)
    const uint second=payload.partners[group.x];
    const uint secondCounts=second?PageMemory.Load(second+8):0;
    const uint nv2=secondCounts&65535u,nt2=secondCounts>>16;
    eligible=eligible&&nv+nv2<=MaxVertices&&nt+nt2<=MaxTriangles&&(!second||(nv2>=3&&nt2>0));
#endif
#if (IVG_MESH_VARIANT & 2)
    const bool clipped=OutsidePass(block,lane); // group synchronization is unconditional
    eligible=eligible&&!clipped;
#endif
#if (IVG_MESH_VARIANT & 8)
    SetMeshOutputCounts(eligible?nv+nv2:0,eligible?nt+nt2:0);
    if (!eligible) return;
    if (lane<nv+nv2) {
        const bool joined=lane>=nv;
        const uint start=joined?second:block;
        const uint local=joined?lane-nv:lane;
        verticesOut[lane]=LoadVertex(start+IvgBlockHeader+local*IvgVertexStride);
    }
    for (uint t=lane;t<nt+nt2;t+=GroupSize) {
        const bool joined=t>=nt;
        const uint start=joined?second:block,size=joined?nv2:nv,base=joined?nv:0;
        const uint first=(joined?t-nt:t)*3;
        indicesOut[t]=base+uint3(IvgLocalIndex(PageMemory,start,size,first),
            IvgLocalIndex(PageMemory,start,size,first+1),IvgLocalIndex(PageMemory,start,size,first+2));
    }
#else
    SetMeshOutputCounts(eligible?nv:0,eligible?nt:0);
    if (!eligible) return;
    if (lane<nv) verticesOut[lane]=LoadVertex(block+IvgBlockHeader+lane*IvgVertexStride);
    for (uint t=lane;t<nt;t+=GroupSize) {
        const uint first=t*3;
        indicesOut[t]=uint3(IvgLocalIndex(PageMemory,block,nv,first),
            IvgLocalIndex(PageMemory,block,nv,first+1),IvgLocalIndex(PageMemory,block,nv,first+2));
    }
#endif
}
