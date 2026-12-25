#include "isekai_virtual_geometry_page.hlsli"
#include "isekai_virtual_geometry_view_cull.hlsli"

#if IVG_COLOR_OCCLUDERS && (!IVG_NODE_QUEUE || !IVG_PER_VIEW_COMMANDS)
#error IVG_COLOR_OCCLUDERS requires indexed per-view commands
#endif
#if IVG_RECEIVER_FOOTPRINT && (!IVG_NODE_QUEUE || !IVG_PER_VIEW_COMMANDS)
#error IVG_RECEIVER_FOOTPRINT requires indexed per-view commands
#endif

ByteAddressBuffer PageMemory : register(t0);
ByteAddressBuffer PageTable : register(t1);
ByteAddressBuffer Visibility : register(t2);
ByteAddressBuffer Buckets : register(t3); // uint2 {argument byte start, max indirect commands}
#if IVG_NODE_QUEUE
ByteAddressBuffer Hierarchy : register(t4);
ByteAddressBuffer ResidentBlockOffsets : register(t5);
#endif
RWByteAddressBuffer Indirect : register(u0);
// { error, nonempty mesh dispatches, legacy predicate low/high, totalCount, triangles, materialCount[materials] }
RWByteAddressBuffer Counts : register(u1);
cbuffer Work : register(b0) {
    uint PageCount,NodeCount,VisibilityStride,MaterialCount;
    uint InstanceCount,Phase,MeshDispatchBase,AmplifyMesh;
    uint SelectedPageOffset,ScannedPageCounter;
#if IVG_PER_VIEW_COMMANDS
    uint ShadowStart,ShadowStride,ShadowCapacity;
#endif
#if IVG_NODE_QUEUE
    uint NodeQueueOffset,ArchiveBlockCount;
#endif
};

static const uint ItemBytes=24;
static const uint SelectedNode=16;

void Reject() { uint ignored;Counts.InterlockedOr(0,1u,ignored); }

#if IVG_PER_VIEW_COMMANDS
// Same camera and cascade side planes as the selector and final rasterizer.
struct CullView { float4 sides[4]; float4 roundoffX,roundoffY; };
cbuffer CullUnion : register(b1) { uint4 CullHeader; CullView CullViews[5]; };
#if IVG_COLOR_OCCLUDERS
struct OpaqueWallProjection { float4 planes[6]; uint4 owners; };
cbuffer OpaqueWallInput : register(b2) { uint4 WallsHeader; OpaqueWallProjection Walls[8]; };

bool IvgBoxStrictlyInside(float4 plane,float3 lo,float3 hi,float4 extent) {
    const float3 minimumCorner=lerp(hi,lo,step(0,plane.xyz));
    const float support=dot(plane.xyz,minimumCorner)+plane.w;
    const float guard=(dot(abs(plane),extent)+1.0)*IvgCommandCullSlack;
    return isfinite(support)&&isfinite(guard)&&support>guard;
}

bool IvgHiddenByWall(uint archiveBlock,float3 lo,float3 hi,float4 extent) {
    const uint count=WallsHeader.x;
    if (!count||count>8u||archiveBlock>=ArchiveBlockCount||
        !all(isfinite(lo))||!all(isfinite(hi))||any(lo>hi)) return false;

    // Owner blocks stay drawable even if they'd be hidden by another wall.
    // Invalid ownership disables wall occlusion instead of culling anything.
    [loop] for(uint wall=0;wall<count;++wall) {
        const uint2 owners=Walls[wall].owners.xy;
        if (any(owners>=ArchiveBlockCount)||any(owners==archiveBlock)) return false;
    }
    [loop] for(uint w=0;w<count;++w) {
        // Reject the cheap separating halfspace and W guard before silhouette work.
        if (!IvgBoxStrictlyInside(Walls[w].planes[4],lo,hi,extent)||
            !IvgBoxStrictlyInside(Walls[w].planes[5],lo,hi,extent)) continue;
        bool inside=true;
        [unroll] for(uint edge=0;edge<4u;++edge)
            inside=inside&&IvgBoxStrictlyInside(Walls[w].planes[edge],lo,hi,extent);
        if (inside) return true;
    }
    return false;
}
#endif
#if IVG_RECEIVER_FOOTPRINT
// Positive-side asset-local planes bound possible shadow receiver taps, not
// camera visibility of the caster. Each view has a fixed eight-plane slot.
cbuffer ReceiverFootprintInput : register(b3) {
    uint4 ReceiverPlaneCounts;
    float4 ReceiverPlanes[32];
};

bool IvgOutsideReceiverFootprint(uint cascade,float3 lo,float3 hi,float4 extent) {
    const uint count=ReceiverPlaneCounts[cascade];
    if (!count||count>8u) return false;
    bool outside=false;
    [loop] for(uint i=0;i<count;++i) {
        const float4 plane=ReceiverPlanes[8u*cascade+i];
        const float3 maximumCorner=lerp(lo,hi,step(0,plane.xyz));
        const float support=dot(plane.xyz,maximumCorner)+plane.w;
        const float guard=(dot(abs(plane),extent)+1.0)*IvgCommandCullSlack;
        // A malformed footprint must not suppress even an otherwise valid
        // rejection. Fall back to the original bit for this cascade.
        if (!all(isfinite(plane))||!any(abs(plane.xyz)>0.0)||!isfinite(support)||!isfinite(guard)) return false;
        outside=outside||support < -guard;
    }
    return outside;
}
#endif

static const uint ShadowDispatchOffset=16,ShadowHeaderBytes=32;
uint ShadowBase(uint v) { return ShadowStart+(v-1)*ShadowStride; }
bool RetainBlock(uint v,float3 lo,float3 hi,float4 extent) {
    [unroll] for(uint p=0;p<4;++p) {
        // CPU-composed matrices and shader products may differ at an edge.
        // Keep an extra margin here; the original AS remains the final check.
        if (IvgOutsideSide(CullViews[v].sides[p],p<2u?CullViews[v].roundoffX:CullViews[v].roundoffY,lo,hi,extent,IvgCommandCullSlack)) return false;
    }
    return true;
}

uint BlockViews(uint block,uint flags,uint archiveBlock) {
#if IVG_INHERIT_VIEW_MASKS
    const uint possible=IvgPossibleViews(flags),inside=IvgInsideViews(flags);
#else
    const uint possible=(1u<<CullHeader.x)-1u,inside=0u;
#endif
    uint result=inside;
    uint uncertain=possible&~inside;
    [branch] if (uncertain!=0) {
        const float3 lo=asfloat(PageMemory.Load3(block+12)),hi=asfloat(PageMemory.Load3(block+24));
        const float4 extent=float4(max(abs(lo),abs(hi)),1);
        [loop] while(uncertain) {
            const uint v=firstbitlow(uncertain),bit=1u<<v;
            if (RetainBlock(v,lo,hi,extent)) result|=bit;
            uncertain&=~bit;
        }
#if IVG_COLOR_OCCLUDERS
        // Phase 3 provides the real archive ID. The other paths pass IvgInvalid.
        // Wall visibility is a color-only proof, never a shadow proof.
        [branch] if ((result&1u)!=0&&archiveBlock!=IvgInvalid&&IvgHiddenByWall(archiveBlock,lo,hi,extent)) result&=~1u;
#endif
#if IVG_RECEIVER_FOOTPRINT
        // Keep main color (bit 0) and the near cascade (bit 1) untouched. A
        // local plane's Z coefficient is not a caster-depth clip: it comes
        // from projecting an XY-only light-space half-plane into asset space.
        const uint receiverBits=result&0x1cu;
        [branch] if (receiverBits!=0&&archiveBlock!=IvgInvalid&&
            all(isfinite(lo))&&all(isfinite(hi))&&all(lo<=hi)) {
            uint shadowBits=receiverBits;
            [loop] while(shadowBits!=0) {
                const uint v=firstbitlow(shadowBits),bit=1u<<v;
                if (IvgOutsideReceiverFootprint(v-1u,lo,hi,extent)) result&=~bit;
                shadowBits&=~bit;
            }
        }
#endif
    }
    return result;
}
#endif

#if IVG_PER_VIEW_COMMANDS
bool EmitBlock(uint block,uint instance,uint3 info,uint flags,uint nt,uint archiveBlock,inout uint shadowTriangles[4]) {
    const uint keep=BlockViews(block,flags,archiveBlock);
    // Depth-only draws use one bucket per cascade, not one per color material.
    for(uint v=1;v<CullHeader.x;++v) if ((keep&(1u<<v))!=0) {
        const uint base=ShadowBase(v);
        uint index;
        Counts.InterlockedAdd(base,1,index);
        if (index>=ShadowCapacity) {Reject();continue;}
        Counts.Store2(base+ShadowHeaderBytes+ItemBytes*index,uint2(block,0));
        shadowTriangles[v-1]+=nt;
    }
    if ((keep&1u)==0) return false;
    const uint2 bucket=Buckets.Load2(info.y*8);
    uint index=0;
    Counts.InterlockedAdd(24+info.y*4,1,index);
    if (index>=bucket.y) {Reject();return false;}
    const uint at=bucket.x+ItemBytes*index;
    Indirect.Store2(at,uint2(block,instance));
    Indirect.Store4(at+8,uint4(nt*3,1,0,0));
    return true;
}
#endif

void PublishCounts(uint colorCount,uint colorTriangles,uint shadowTriangles[4]) {
#if IVG_PER_VIEW_COMMANDS
    for(uint v=1;v<CullHeader.x;++v) if (shadowTriangles[v-1]) {
        uint unused;
        Counts.InterlockedAdd(ShadowBase(v)+4,shadowTriangles[v-1],unused);
    }
#endif
    if (colorCount!=0) {
        uint ignored;
        Counts.InterlockedAdd(16,colorCount,ignored);
        Counts.InterlockedAdd(20,colorTriangles,ignored);
    }
}

#if IVG_NODE_QUEUE
// The immutable archive block keys address the same validated resident offsets
// in either command path. Never construct an indirect address from a bad key.
bool LoadIndexedBlock(uint key,out uint block,out uint3 info,out uint nt) {
    block=0;info=0;nt=0;
    const uint page=key>>9,ordinal=key&511u;
    if (page>=PageCount||ordinal>=320u) return false;
    const uint2 resident=PageTable.Load2(8*page);
    if (resident.x==IvgInvalid||resident.y<IvgPageHeader||resident.y>65536u||(resident.x&65535u)!=0) return false;
    if (PageMemory.Load(resident.x)!=IvgPageMagic||PageMemory.Load(resident.x+4)!=page||
        ordinal>=PageMemory.Load(resident.x+12)) return false;
    const uint relative=ResidentBlockOffsets.Load(((resident.x>>16)*320u+ordinal)*4);
    if (relative<IvgPageHeader||relative>resident.y||resident.y-relative<IvgBlockHeader) return false;
    block=resident.x+relative;
    info=PageMemory.Load3(block);
    const uint nv=info.z&65535u;
    nt=info.z>>16;
    return info.y<MaterialCount&&nv>=3&&nv<=64&&nt!=0&&nt<=124&&IvgBlockBytes(nv,nt)<=resident.y-relative;
}

void EmitSelectedNode(uint candidate) {
    const uint count=Visibility.Load(NodeQueueOffset);
    if (Visibility.Load(0)!=1||count>NodeCount) { if(candidate==0) Reject();return; }
    if (candidate==0&&ScannedPageCounter) Counts.Store(ScannedPageCounter,count);
    if (candidate>=count) return;
    const uint node=Visibility.Load(NodeQueueOffset+16+4*candidate);
    if (node>=NodeCount) { Reject();return; }
    const uint flags=Visibility.Load(4+node*4);
    if ((flags&SelectedNode)==0) { Reject();return; }
    // order[] ends just before the transient node spans and archive block locations.
    const uint spanBase=(Hierarchy.Load(28)+NodeCount)*4;
    const uint2 range=Hierarchy.Load2(spanBase+8*node);
    if (!range.y||range.x>=ArchiveBlockCount||range.y>ArchiveBlockCount-range.x) { Reject();return; }
    const uint blockBase=spanBase+8*NodeCount;
    uint color=0,triangles=0,shadowTriangles[4]={0,0,0,0};
    for(uint b=0;b<range.y;++b) {
        uint block,nt;
        uint3 info;
        if (!LoadIndexedBlock(Hierarchy.Load(blockBase+4*(range.x+b)),block,info,nt)||info.x!=node) { Reject();return; }
        if (EmitBlock(block,0,info,flags,nt,IvgInvalid,shadowTriangles)) { ++color;triangles+=nt; }
    }
    PublishCounts(color,triangles,shadowTriangles);
}

void EmitResidentBlock(uint candidate) {
    if (candidate==0&&ScannedPageCounter) Counts.Store(ScannedPageCounter,ArchiveBlockCount);
    if (candidate>=ArchiveBlockCount) return;
    const uint spanBase=(Hierarchy.Load(28)+NodeCount)*4;
    const uint blockBase=spanBase+8*NodeCount;
    uint block,nt;
    uint3 info;
    if (!LoadIndexedBlock(Hierarchy.Load(blockBase+4*candidate),block,info,nt)||info.x>=NodeCount) { Reject();return; }
    const uint2 owner=Hierarchy.Load2(spanBase+8*info.x);
    if (candidate<owner.x||candidate-owner.x>=owner.y) { Reject();return; }
    // CPU admission establishes that these are all leaf blocks. Start from
    // unknown in every current view: do not infer shadow invisibility from color.
    const uint flags=((1u<<CullHeader.x)-1u)<<IvgPossibleShift;
    uint shadowTriangles[4]={0,0,0,0};
    const bool color=EmitBlock(block,0,info,flags,nt,candidate,shadowTriangles);
    PublishCounts(color?1u:0u,color?nt:0u,shadowTriangles);
}
#endif

[numthreads(32,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    const uint x=tid.x;
    if (Phase==0) {
        if (x<6+MaterialCount) Counts.Store(x*4,0);
        if (x==0&&ScannedPageCounter) Counts.Store(ScannedPageCounter,0);
#if IVG_PER_VIEW_COMMANDS
        if (x==0) for(uint v=1;v<CullHeader.x;++v) Counts.Store2(ShadowBase(v),uint2(0,0));
#endif
        return;
    }
    if (Phase==2) {
        bool empty=Counts.Load(16)==0;
#if IVG_PER_VIEW_COMMANDS
        for(uint v=1;v<CullHeader.x;++v) empty=empty&&(Counts.Load(ShadowBase(v))==0);
#endif
        const bool legacy=Counts.Load(0)!=0||empty;
        if (x==0) Counts.Store(8,legacy?1u:0u); // aligned 64-bit predicate; high DWORD was zeroed
#if IVG_PER_VIEW_COMMANDS
        if (x==0) for(uint finalizeView=1;finalizeView<CullHeader.x;++finalizeView) {
            const uint base=ShadowBase(finalizeView),blocks=legacy?0:Counts.Load(base);
            if (blocks) Counts.Store(base+ShadowHeaderBytes+4,blocks);
            const uint groups=(blocks+IvgAmplificationWidth-1)/IvgAmplificationWidth;
            Counts.Store4(base+ShadowDispatchOffset,uint4(groups,1,1,groups!=0?1:0));
        }
#endif
        if (x<MaterialCount) {
            if (legacy) Counts.Store(24+x*4,0);
            if (MeshDispatchBase) {
                const uint blocks=legacy?0:Counts.Load(24+x*4);
                uint groups=blocks;
                if (AmplifyMesh&&blocks) {
                    // Mesh-only and already restricted to one instance.
                    // Replace the first record's unused instance DWORD
                    // with the exact length, without growing the bucket.
                    Indirect.Store(Buckets.Load(x*8)+4,blocks);
                    groups=(blocks+IvgAmplificationWidth-1)/IvgAmplificationWidth;
                }
                Counts.Store4(MeshDispatchBase+x*16,uint4(groups,1,1,groups!=0?1:0));
                if (groups) {uint old;Counts.InterlockedAdd(4,1,old);}
            }
        }
        return;
    }

#if IVG_NODE_QUEUE
    [branch] if (Phase==3) EmitResidentBlock(x);
    else EmitSelectedNode(x);
#else
    if (x>=PageCount||tid.y>=InstanceCount) return;
    const uint groupVisibility=tid.y*VisibilityStride;
    if (Visibility.Load(groupVisibility)!=1) {
        if (x==0) Reject(); // any incomplete instance rejects the batch
        return;
    }
    [branch] if (SelectedPageOffset!=0) {
        if ((Visibility.Load(groupVisibility+SelectedPageOffset+(x/32)*4)&(1u<<(x&31u)))==0) return;
    }
    const uint2 view=PageTable.Load2(x*8);
    if (view.x==IvgInvalid) {
        if (SelectedPageOffset) Reject(); // an emitted node must be fully resident
        return;
    }
    if (view.y<IvgPageHeader||view.y>65536||PageMemory.Load(view.x)!=IvgPageMagic||PageMemory.Load(view.x+4)!=x) {
        Reject();
        return;
    }
    const uint count=PageMemory.Load(view.x+12);
    // Bound the loop before walking variable-length blocks (208 is the
    // smallest legal IVG1 three-vertex block rounded to a DWORD).
    if (!count||count>(view.y-IvgPageHeader)/208) {Reject();return;}
    if (ScannedPageCounter) {uint unused;Counts.InterlockedAdd(ScannedPageCounter,1,unused);}
    uint relative=IvgPageHeader;
    uint pageCommands=0,pageTriangles=0;
    uint shadowTriangles[4]={0,0,0,0};
    for (uint i=0;i<count;++i) {
        if (relative>view.y||view.y-relative<IvgBlockHeader) {Reject();return;}
        const uint block=view.x+relative;
        const uint3 info=PageMemory.Load3(block);
        const uint nv=info.z&65535u,nt=info.z>>16;
        if (info.x>=NodeCount||info.y>=MaterialCount||nv<3||nv>64||nt==0||nt>124) {Reject();return;}
        relative+=IvgBlockBytes(nv,nt);
        if (relative>view.y) {Reject();return;}
        const uint nodeFlags=Visibility.Load(groupVisibility+4+info.x*4);
        if ((nodeFlags&SelectedNode)==0) continue;
#if IVG_PER_VIEW_COMMANDS
        if (!EmitBlock(block,tid.y,info,nodeFlags,nt,IvgInvalid,shadowTriangles)) continue;
#else
        const uint2 bucket=Buckets.Load2(info.y*8);
        uint index;
        Counts.InterlockedAdd(24+info.y*4,1,index);
        if (index>=bucket.y) {Reject();continue;}
        const uint at=bucket.x+ItemBytes*index;
        Indirect.Store2(at,uint2(block,tid.y));
        Indirect.Store4(at+8,uint4(nt*3,1,0,0));
#endif
        ++pageCommands;
        pageTriangles+=nt;
    }
    if (relative!=view.y) {Reject();return;}
    PublishCounts(pageCommands,pageTriangles,shadowTriangles);
#endif
}
