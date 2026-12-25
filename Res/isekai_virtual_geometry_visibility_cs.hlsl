// Isekai-owned IVG selection. Readiness first, then a non-overlapping cut.
// The camera picks detail but does not remove off-camera shadow casters.
#include "isekai_virtual_geometry_view_cull.hlsli"
ByteAddressBuffer Geometry : register(t0);
ByteAddressBuffer Pages : register(t1); // uint2 { pool offset, valid bytes }
ByteAddressBuffer Views : register(t2); // VisibilityView per instance
RWByteAddressBuffer Result : register(u0); // per instance: status, node flags, page request bits
cbuffer ParallelWork : register(b0) { uint Phase,BeginIndex,EndIndex; };

static const uint Missing=0xffffffff;
static const uint Self=1,Split=2,Ready=4,PreferSplit=8,Emit=16,Admitted=32,Interest=64;
static const uint GroupSize=64;
groupshared uint Covered;
#ifndef IVG_STABLE_PAGE_DEMAND
#define IVG_STABLE_PAGE_DEMAND 0
#endif
#ifndef IVG_EARLY_VIEW_CULL
#define IVG_EARLY_VIEW_CULL 0
#endif
#ifndef IVG_SELECTED_PAGE_WORK
#define IVG_SELECTED_PAGE_WORK 0
#endif
#ifndef IVG_INHERIT_VIEW_MASKS
#define IVG_INHERIT_VIEW_MASKS 0
#endif
#ifndef IVG_NODE_QUEUE
#define IVG_NODE_QUEUE 0
#endif
#ifndef IVG_ROOT_TRAVERSAL
#define IVG_ROOT_TRAVERSAL 0
#endif

uint ResultStride(uint nodes,uint requestWords) {
    return (1+nodes+requestWords*(1+IVG_SELECTED_PAGE_WORK)+IVG_NODE_QUEUE*(nodes+4))*4;
}
#if IVG_NODE_QUEUE
void FinalizeNodeQueue(uint base,uint capacity) {
    const uint count=Result.Load(base);
    // One group even for zero nodes so the consumer can reject an incomplete cut.
    Result.Store3(base+4,uint3(max(1u,(min(count,capacity)+31)/32),1,1));
}
#endif

#if IVG_EARLY_VIEW_CULL
struct CullView { float4 sides[4]; float4 roundoffX,roundoffY; };
cbuffer CullUnion : register(b1) { uint4 CullHeader; CullView CullViews[5]; };
static const uint ViewCulled=128u,InsideView=256u;

uint ClassifyView(uint view,float3 lo,float3 hi,float4 extent) {
    const float2 guard=(float2(dot(CullViews[view].roundoffX,extent),
        dot(CullViews[view].roundoffY,extent))+1.0)*(IVG_INHERIT_VIEW_MASKS?IvgCommandCullSlack:0.00002);
    bool inside=true;
    [unroll] for(uint i=0;i<4u;++i) {
        const float4 p=CullViews[view].sides[i];
        const float3 signMask=step(0,p.xyz);
        const float sup=dot(p.xyz,lerp(lo,hi,signMask))+p.w;
        const float inf=dot(p.xyz,lerp(hi,lo,signMask))+p.w;
        const float margin=i<2u?guard.x:guard.y;
        if (isfinite(sup)&&isfinite(margin)&&sup < -margin) return ViewCulled;
        inside=inside&&isfinite(inf)&&isfinite(margin)&&inf > margin;
    }
    return inside?InsideView:0u;
}

#if IVG_INHERIT_VIEW_MASKS
uint RefineViewMasks(uint pos,uint possible,uint inside) {
    uint uncertain=possible&~inside;
    if (uncertain!=0) {
        const float3 lo=asfloat(Geometry.Load3(pos)),hi=asfloat(Geometry.Load3(pos+16));
        const float4 extent=float4(max(abs(lo),abs(hi)),1.0);
        [loop] while(uncertain) {
            const uint v=firstbitlow(uncertain),bit=1u<<v;
            const uint hit=ClassifyView(v,lo,hi,extent);
            if (hit==ViewCulled) possible&=~bit;
            else if (hit==InsideView) inside|=bit;
            uncertain&=~bit;
        }
    }
    return possible?(possible<<IvgPossibleShift)|(inside<<IvgInsideShift):ViewCulled;
}
#endif

uint ClassifyUnion(uint pos) {
    const float3 lo=asfloat(Geometry.Load3(pos)),hi=asfloat(Geometry.Load3(pos+16));
    const float4 extent=float4(max(abs(lo),abs(hi)),1.0);
    bool outsideAll=true;
    [loop] for(uint i=0;i<CullHeader.x;++i) {
        const uint hit=ClassifyView(i,lo,hi,extent);
        if (hit==InsideView) return InsideView;
        outsideAll=outsideAll&&(hit==ViewCulled);
    }
    return outsideAll?ViewCulled:0u;
}
#endif

uint MetaWord(uint n) { return Geometry.Load(n*4); }
float Support(float4 plane,float3 p) { return dot(plane.xyz,p)+plane.w; }
float Roundoff(float4 plane,float3 extent) { return (dot(abs(plane.xyz),extent)+abs(plane.w))*0.000002; }
float AxisMax(float4 plane,float3 lo,float3 hi,float3 extent) {
    float a=Support(plane,lerp(hi,lo,step(0,plane.xyz)));
    float b=Support(plane,lerp(lo,hi,step(0,plane.xyz)));
    return max(abs(a),abs(b))+Roundoff(plane,extent);
}

bool NeedsChildren(float4 x,float4 y,float4 w,float4 viewport,float3 lo,float3 hi,float error) {
    if (error==0) return false;
    const float3 ext=max(abs(lo),abs(hi));
    const float wMin=Support(w,lerp(hi,lo,step(0,w.xyz)))-Roundoff(w,ext);
    const float dw=length(w.xyz)*error*1.000002;
    // Including NaN/overflow, or the near-eye region: choose detail.
    if (!(wMin-dw>viewport.w) || !isfinite(wMin)) return true;
    const float2 n=float2(AxisMax(x,lo,hi,ext),AxisMax(y,lo,hi,ext));
    const float2 dn=float2(length(x.xyz),length(y.xyz))*error*1.000002;
    const float2 pix=(dn+n/wMin*dw)/(wMin-dw)*viewport.xy;
    const float bound=(pix.x+pix.y)*1.000002;
    return !isfinite(bound) || bound>viewport.z;
}

#if IVG_ROOT_TRAVERSAL
groupshared uint WalkEnd,WalkInvalid;

// With every page resident, validated leaves always have a surface, so any
// split has complete replacement coverage without a bottom-up readiness pass.
// Reuse the normal cut and request ABI; this append-only scratch holds at
// most one entry per node because the directory describes a strict forest.
void WalkResidentRoots(uint4 counts,uint4 offsets,uint lane,uint resultBase,
    uint requestBase,uint selectedBase,uint viewOffset) {
    const uint scratch=selectedBase+16+counts.x*4;
    const uint rootMask=((1u<<CullHeader.x)-1u)<<IvgPossibleShift;
    if (lane==0) { WalkEnd=counts.z;WalkInvalid=0; }
    for (uint i=lane;i<counts.z;i+=GroupSize)
        Result.Store2(scratch+i*8,uint2(MetaWord(offsets.y+i),rootMask));
    const float4 x=asfloat(Views.Load4(viewOffset)),y=asfloat(Views.Load4(viewOffset+16));
    const float4 w=asfloat(Views.Load4(viewOffset+32)),viewport=asfloat(Views.Load4(viewOffset+48));
    DeviceMemoryBarrierWithGroupSync();

    uint begin=0,end=counts.z;
    // FXC requires uniform barriers: the validated depth is shared, and an
    // empty frontier stops doing work even though it still takes the barrier.
    [loop] for (uint depth=0;depth<counts.w;++depth) {
        for (uint i=begin+lane;i<end;i+=GroupSize) {
            const uint2 work=Result.Load2(scratch+i*8);
            const uint node=work.x;
            const uint pos=32+node*48;
            const uint mask=RefineViewMasks(pos,IvgPossibleViews(work.y),IvgInsideViews(work.y));
            if (mask==ViewCulled) continue;

            const uint4 links=Geometry.Load4(pos+32);
            bool split=false;
            if (links.y!=0) {
                const float4 lo=asfloat(Geometry.Load4(pos));
                split=links.w==0||NeedsChildren(x,y,w,viewport,lo.xyz,asfloat(Geometry.Load3(pos+16)),lo.w);
            }
            if (split) {
                uint first;
                InterlockedAdd(WalkEnd,links.y,first);
                if (first>counts.x||links.y>counts.x-first) { InterlockedOr(WalkInvalid,1); continue; }
                for (uint j=0;j<links.y;++j)
                    Result.Store2(scratch+(first+j)*8,uint2(MetaWord(offsets.x+links.x+j),mask));
            } else {
                if (!links.w) { InterlockedOr(WalkInvalid,1); continue; }
                Result.Store(resultBase+4+node*4,mask|Emit);
                uint index;
                Result.InterlockedAdd(selectedBase,1,index);
                if (index<counts.x) Result.Store(selectedBase+16+index*4,node);
                else InterlockedOr(WalkInvalid,1);
#if IVG_STABLE_PAGE_DEMAND
                for (uint j=0;j<links.w;++j) {
                    const uint page=links.z+j;
                    uint ignored;
                    Result.InterlockedOr(requestBase+(page/32)*4,1u<<(page%32),ignored);
                }
#endif
            }
        }
        AllMemoryBarrierWithGroupSync();
        begin=end;
        end=min(WalkEnd,counts.x);
    }
    if (lane==0) {
        Result.Store(resultBase,WalkInvalid==0&&begin==end?1u:0u);
        FinalizeNodeQueue(selectedBase,counts.x);
    }
}

[numthreads(64,1,1)]
void ResidentMain(uint lane : SV_GroupIndex) {
    const uint4 counts=Geometry.Load4(0),offsets=Geometry.Load4(16);
    const uint requestBase=4+counts.x*4;
    const uint requestWords=(counts.y+31)/32;
    const uint selectedBase=requestBase+requestWords*4;
    for (uint j=lane;j<requestWords;j+=GroupSize) Result.Store(requestBase+j*4,0);
    if (lane==0) Result.Store(selectedBase,0);
    WalkResidentRoots(counts,offsets,lane,0,requestBase,selectedBase,0);
}
#endif

void Assess(uint node,uint childOffset,uint nodeResult,uint viewOffset) {
    const uint pos=32+node*48;
    const uint4 links=Geometry.Load4(pos+32);
    bool ready=links.w!=0;
    for (uint p=0;ready&&p<links.w;++p) ready=Pages.Load((links.z+p)*8)!=Missing;
    bool covered=links.y!=0;
    for (uint k=0;covered&&k<links.y;++k)
        covered=(Result.Load(nodeResult+MetaWord(childOffset+links.x+k)*4)&(Self|Split))!=0;
    bool detail=false;
    if (links.y!=0) {
        detail=links.w==0;
        if (!detail) {
            const float4 lo=asfloat(Geometry.Load4(pos));
            detail=NeedsChildren(asfloat(Views.Load4(viewOffset)),asfloat(Views.Load4(viewOffset+16)),
                asfloat(Views.Load4(viewOffset+32)),asfloat(Views.Load4(viewOffset+48)),lo.xyz,
                asfloat(Geometry.Load3(pos+16)),lo.w);
        }
    }
    const uint choice=ready&&(!detail||!covered)?Self:covered?Split:0;
    Result.Store(nodeResult+node*4,choice|(ready?Ready:0)|(detail?PreferSplit:0));
}

void Propagate(uint node,uint nodeResult,uint requestBase,uint selectedBase,bool rootCovered) {
    const uint pos=32+node*48;
    const uint parent=Geometry.Load(pos+28);
    const uint4 links=Geometry.Load4(pos+32);
    const uint f=Result.Load(nodeResult+node*4);
    uint p=0;
    if (parent!=Missing) p=Result.Load(nodeResult+parent*4);
    const bool admitted=parent==Missing?rootCovered:(p&(Admitted|Split))==(Admitted|Split);
    const bool interest=parent==Missing || ((p&Interest)!=0 && ((p&PreferSplit)!=0 || (p&Ready)==0));
    uint viewState=0;
#if IVG_EARLY_VIEW_CULL
    // Directory bounds enclose replacements and complete descendant bounds.
    // Propagation already orders parents before children; no second walk.
    if ((p&ViewCulled)!=0) { Result.Store(nodeResult+node*4,f|ViewCulled); return; }
    if (admitted||interest) {
#if IVG_INHERIT_VIEW_MASKS
        const uint possible=parent==Missing?(1u<<CullHeader.x)-1u:IvgPossibleViews(p);
        viewState=RefineViewMasks(pos,possible,IvgInsideViews(p));
#else
        viewState=(p&InsideView)!=0?InsideView:ClassifyUnion(pos);
#endif
        if (viewState==ViewCulled) { Result.Store(nodeResult+node*4,f|ViewCulled); return; }
    }
#endif
    const bool emit=admitted&&(f&Self)!=0;
    Result.Store(nodeResult+node*4,f|viewState|(admitted?Admitted:0)|(interest?Interest:0)|(emit?Emit:0));
#if IVG_SELECTED_PAGE_WORK
    // Directory ranges are derived from verified block ownership. Mark each
    // touched word once, even for a selected node spanning multiple pages.
    if (emit) {
        const uint end=links.z+links.w;
        for (uint page=links.z;page<end;) {
            const uint bits=min(32u-(page&31u),end-page);
            const uint mask=(0xffffffffu>>(32-bits))<<(page&31u);
            uint ignored;
            Result.InterlockedOr(selectedBase+(page/32)*4,mask,ignored);
            page+=bits;
        }
    }
#elif IVG_NODE_QUEUE
    if (emit) {
        uint index;
        Result.InterlockedAdd(selectedBase,1,index);
        if (index<MetaWord(0)) Result.Store(selectedBase+16+index*4,node);
    }
#endif
    const bool wanted=interest && ((f&PreferSplit)==0 || (f&(Self|Split))==0);
#if IVG_STABLE_PAGE_DEMAND
    // Protect the actual cut and resident pages of the still-desired nodes.
    // The queue admits new pages only into unused or no-longer-wanted slots.
    if (wanted || emit) {
#else
    if (wanted && (f&Ready)==0) {
#endif
        for (uint k=0;k<links.w;++k) {
            const uint page=links.z+k;
#if !IVG_STABLE_PAGE_DEMAND
            if (Pages.Load(page*8)==Missing) {
#endif
                uint old;
                Result.InterlockedOr(requestBase+(page/32)*4,1u<<(page%32),old);
#if !IVG_STABLE_PAGE_DEMAND
            }
#endif
        }
    }
}

uint RootCovered(uint roots,uint rootOffset,uint nodeResult) {
    for (uint i=0;i<roots;++i)
        if ((Result.Load(nodeResult+MetaWord(rootOffset+i)*4)&(Self|Split))==0) return 0;
    return 1;
}

[numthreads(64,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint4 counts=Geometry.Load4(0); // nodes, pages, roots, levels
    const uint4 offsets=Geometry.Load4(16); // child, root, level, order (DWORD)
    const uint requestWords=(counts.y+31)/32;
    const uint resultBase=group.x*ResultStride(counts.x,requestWords);
    const uint nodeResult=resultBase+4;
    const uint requestBase=nodeResult+counts.x*4;
    const uint selectedBase=requestBase+requestWords*4;
    const uint viewOffset=group.x*64;
    for (uint j=lane;j<requestWords*(1+IVG_SELECTED_PAGE_WORK);j+=GroupSize) Result.Store(requestBase+j*4,0);
#if IVG_NODE_QUEUE
    if (lane==0) Result.Store(selectedBase,0);
#endif
    // Each thread group owns one private result segment. Children live in
    // earlier levels; the UAV barrier is only between waves of that group.
    for (uint level=0;level<counts.w;++level) {
        const uint begin=MetaWord(offsets.z+level),end=MetaWord(offsets.z+level+1);
        for (uint i=begin+lane;i<end;i+=GroupSize) Assess(MetaWord(offsets.w+i),offsets.x,nodeResult,viewOffset);
        DeviceMemoryBarrierWithGroupSync();
    }

    if (lane==0) {
        const uint ok=RootCovered(counts.z,offsets.y,nodeResult);
        Covered=ok;
        Result.Store(resultBase,ok);
    }
    GroupMemoryBarrierWithGroupSync();

    for (uint descend=counts.w;descend>0;--descend) {
        const uint begin=MetaWord(offsets.z+descend-1),end=MetaWord(offsets.z+descend);
        for (uint i=begin+lane;i<end;i+=GroupSize) Propagate(MetaWord(offsets.w+i),nodeResult,requestBase,selectedBase,Covered!=0);
        DeviceMemoryBarrierWithGroupSync();
    }
#if IVG_NODE_QUEUE
    if (lane==0) FinalizeNodeQueue(selectedBase,counts.x);
#endif
}

// A large hierarchy can use many workgroups on each level. The caller
// orders dependent dispatches with UAV barriers; same-level nodes are disjoint
// except for the commutative atomic ORs into the missing-page bitset.
[numthreads(64,1,1)]
void ParallelMain(uint3 tid : SV_DispatchThreadID) {
    const uint4 counts=Geometry.Load4(0),offsets=Geometry.Load4(16);
    const uint requestWords=(counts.y+31)/32;
    const uint resultBase=tid.y*ResultStride(counts.x,requestWords);
    const uint nodeResult=resultBase+4,requestBase=nodeResult+counts.x*4;
    if (Phase==0) {
        if (tid.x<requestWords) {
            Result.Store(requestBase+tid.x*4,0);
#if IVG_SELECTED_PAGE_WORK
            Result.Store(requestBase+(requestWords+tid.x)*4,0);
#elif IVG_NODE_QUEUE
            if (tid.x==0) Result.Store(requestBase+requestWords*4,0);
#endif
        }
    } else if (Phase==2) {
        if (tid.x==0) Result.Store(resultBase,RootCovered(counts.z,offsets.y,nodeResult));
#if IVG_NODE_QUEUE
    } else if (Phase==4) {
        if (tid.x==0) FinalizeNodeQueue(requestBase+requestWords*4,counts.x);
#endif
    } else if (tid.x<EndIndex-BeginIndex) {
        const uint node=MetaWord(offsets.w+BeginIndex+tid.x);
        if (Phase==1) Assess(node,offsets.x,nodeResult,tid.y*64);
        else Propagate(node,nodeResult,requestBase,requestBase+requestWords*4,Result.Load(resultBase)!=0);
    }
}
