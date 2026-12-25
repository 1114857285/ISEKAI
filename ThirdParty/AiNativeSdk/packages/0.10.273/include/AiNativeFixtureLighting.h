#pragma once
#include <DirectXMath.h>
#include <array>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

#define AI_NATIVE_FIXTURE_RECEIVER_REGIONS_VERSION 1
#define AI_NATIVE_FIXTURE_EXACT_BOX_BVH_VERSION 1

// Portable renderer binding data. No GPU ownership, scene access or caller
// world-coordinate authoring. Compile from current native room/fixture bounds.
namespace AiNativeFixtureLighting {
inline constexpr unsigned MaxBlockers = 24;
// The new profile is bounded by the existing whole-world entity capacity,
// not a larger per-light array in the old shader/constant-buffer contract.
inline constexpr unsigned MaxExactBlockers = 255;
inline constexpr unsigned MaxBvhNodes = MaxExactBlockers * 2 - 1;
inline constexpr unsigned LeafBit = 0x10000u, LightMask = 0xffffu;
inline constexpr unsigned MaxReceiverBoxes = 16;
struct Box { DirectX::XMFLOAT3 minimum = {}, maximum = {}; };
struct MaskedBox { Box bounds; unsigned mask = 0; };
struct BvhNode {
    DirectX::XMFLOAT3 minimum = {}; std::uint32_t escape = 0;
    DirectX::XMFLOAT3 maximum = {}; std::uint32_t maskAndLeaf = 0;
};
static_assert(sizeof(BvhNode)==32,"CPU/HLSL BVH node layout must agree");
struct Volume {
    bool enabled = false;
    Box room;
    // Exact disjoint native floor/ceiling intersections. room is their broad
    // phase union bounds, never permission to illuminate a concavity or hole.
    // Zero preserves the legacy one-box contract.
    unsigned receiverCount = 0;
    std::array<Box, MaxReceiverBoxes> receivers = {};
    unsigned blockerCount = 0;
    std::array<Box, MaxBlockers> blockers = {};
    // Zero means the unchanged legacy contract. These CPU-only source-bound
    // fields are reconstructed by the native compiler/snapshot parser.
    unsigned occlusionProfile = 0;
    std::vector<Box> exactBlockers;
    std::vector<std::string> blockerPartIds;
    std::vector<std::string> receiverFloorPartIds, receiverCeilingPartIds;
    std::vector<BvhNode> blockerBvh;
    // Derived CPU cache, never accepted as caller-authored irradiance. Eight
    // probes, six axis irradiances each; w=valid. Recomputed on snapshot load.
    std::array<DirectX::XMFLOAT4, 48> diffuseBounce = {};
    std::uint64_t diffuseBounceInputFingerprint = 0;
    unsigned diffuseBounceSamples = 0;
};
inline bool Contains(const Box& b, const DirectX::XMFLOAT3& p, float margin=0) {
    return p.x>=b.minimum.x+margin && p.x<=b.maximum.x-margin &&
        p.y>=b.minimum.y+margin && p.y<=b.maximum.y-margin &&
        p.z>=b.minimum.z+margin && p.z<=b.maximum.z-margin;
}
inline bool IsFiniteReceiverBox(const Box& b) {
    return std::isfinite(b.minimum.x) && std::isfinite(b.minimum.y) && std::isfinite(b.minimum.z) &&
        std::isfinite(b.maximum.x) && std::isfinite(b.maximum.y) && std::isfinite(b.maximum.z) &&
        b.maximum.x>b.minimum.x && b.maximum.y>b.minimum.y && b.maximum.z>b.minimum.z;
}
inline bool ValidateReceiverRegion(const Volume& v) {
    if(!IsFiniteReceiverBox(v.room) || v.receiverCount>MaxReceiverBoxes)return false;
    if(!v.receiverCount)return true;
    Box bounds=v.receivers[0];
    constexpr float epsilon=.00001f;
    for(unsigned i=0;i<v.receiverCount;++i) {
        const auto& b=v.receivers[i];
        if(!IsFiniteReceiverBox(b) || std::fabs(b.minimum.y-v.room.minimum.y)>epsilon ||
            std::fabs(b.maximum.y-v.room.maximum.y)>epsilon)return false;
        for(unsigned j=0;j<i;++j) {
            const auto& a=v.receivers[j];
            if(a.minimum.x==b.minimum.x && a.minimum.z==b.minimum.z &&
                a.maximum.x==b.maximum.x && a.maximum.z==b.maximum.z)return false;
            if((std::min)(a.maximum.x,b.maximum.x)-(std::max)(a.minimum.x,b.minimum.x)>epsilon &&
                (std::min)(a.maximum.z,b.maximum.z)-(std::max)(a.minimum.z,b.minimum.z)>epsilon)return false;
        }
        bounds.minimum.x=(std::min)(bounds.minimum.x,b.minimum.x);bounds.minimum.z=(std::min)(bounds.minimum.z,b.minimum.z);
        bounds.maximum.x=(std::max)(bounds.maximum.x,b.maximum.x);bounds.maximum.z=(std::max)(bounds.maximum.z,b.maximum.z);
    }
    return std::fabs(bounds.minimum.x-v.room.minimum.x)<=epsilon && std::fabs(bounds.minimum.z-v.room.minimum.z)<=epsilon &&
        std::fabs(bounds.maximum.x-v.room.maximum.x)<=epsilon && std::fabs(bounds.maximum.z-v.room.maximum.z)<=epsilon;
}
inline bool ContainsReceiver(const Volume& v,const DirectX::XMFLOAT3& p,float margin=0) {
    if(v.receiverCount>MaxReceiverBoxes)return false;
    if(!v.receiverCount)return Contains(v.room,p,margin);
    for(unsigned i=0;i<v.receiverCount;++i)if(Contains(v.receivers[i],p,margin))return true;
    return false;
}
// Same finite segment/slab semantics as the renderer binding. CPU checks are
// mathematical diagnostics, not evidence that a GPU pixel was shadowed.
inline bool Blocks(const Box& b, DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to) {
    const float a[]={from.x,from.y,from.z},d[]={to.x-from.x,to.y-from.y,to.z-from.z};
    const float lo[]={b.minimum.x,b.minimum.y,b.minimum.z},hi[]={b.maximum.x,b.maximum.y,b.maximum.z};
    float enter=0.001f,leave=0.999f;
    for(int i=0;i<3;++i) {
        if(std::fabs(d[i])<1e-6f) {if(a[i]<lo[i]||a[i]>hi[i])return false;}
        else {float t0=(lo[i]-a[i])/d[i],t1=(hi[i]-a[i])/d[i];
            enter=(std::max)(enter,(std::min)(t0,t1));leave=(std::min)(leave,(std::max)(t0,t1));if(enter>leave)return false;}
    }
    return enter<=leave;
}
inline const Box& GetBlocker(const Volume& v,unsigned i) {
    return v.occlusionProfile==1?v.exactBlockers[i]:v.blockers[i];
}
inline unsigned SafeBlockerCount(const Volume& v) {
    return (std::min)(v.blockerCount, v.occlusionProfile==1?
        static_cast<unsigned>((std::min)(v.exactBlockers.size(),static_cast<std::size_t>(MaxExactBlockers))):MaxBlockers);
}
inline bool ValidateBlockers(const Volume& v) {
    if(v.occlusionProfile>1)return false;
    if(!v.occlusionProfile) {
        if(v.blockerCount>MaxBlockers || !v.exactBlockers.empty() || !v.blockerPartIds.empty() || !v.blockerBvh.empty())return false;
    } else {
        if(v.blockerCount>MaxExactBlockers || v.exactBlockers.size()!=v.blockerCount || v.blockerPartIds.size()!=v.blockerCount)return false;
        if(v.receiverFloorPartIds.size()!=v.receiverCount || v.receiverCeilingPartIds.size()!=v.receiverCount)return false;
        for(unsigned i=0;i<v.blockerCount;++i) {
            if(v.blockerPartIds[i].empty())return false;
            for(unsigned j=0;j<i;++j)if(v.blockerPartIds[i]==v.blockerPartIds[j])return false;
        }
    }
    for(unsigned i=0;i<v.blockerCount;++i)if(!IsFiniteReceiverBox(GetBlocker(v,i)))return false;
    return true;
}
// Balanced, deterministic, pointerless BVH. Interior bounds only reject whole
// subtrees: only an exact original leaf can report a blocked segment.
inline bool BuildMaskedBvh(const std::vector<MaskedBox>& input,std::vector<BvhNode>& output) {
    output.clear();
    if(input.size()>MaxExactBlockers)return false;
    for(const auto& b:input)if(!IsFiniteReceiverBox(b.bounds) || !(b.mask&LightMask) || (b.mask&~LightMask))return false;
    if(input.empty())return true;
    std::vector<unsigned> order(input.size());std::iota(order.begin(),order.end(),0u);
    output.reserve(input.size()*2-1);
    const auto component=[](const DirectX::XMFLOAT3& p,unsigned a){return a==0?p.x:a==1?p.y:p.z;};
    const auto build=[&](auto&& self,unsigned begin,unsigned end)->void {
        Box bounds=input[order[begin]].bounds;unsigned mask=0;
        for(unsigned i=begin;i<end;++i) {
            const auto& b=input[order[i]];mask|=b.mask;
            bounds.minimum.x=(std::min)(bounds.minimum.x,b.bounds.minimum.x);bounds.maximum.x=(std::max)(bounds.maximum.x,b.bounds.maximum.x);
            bounds.minimum.y=(std::min)(bounds.minimum.y,b.bounds.minimum.y);bounds.maximum.y=(std::max)(bounds.maximum.y,b.bounds.maximum.y);
            bounds.minimum.z=(std::min)(bounds.minimum.z,b.bounds.minimum.z);bounds.maximum.z=(std::max)(bounds.maximum.z,b.bounds.maximum.z);
        }
        const auto index=static_cast<unsigned>(output.size());output.push_back({bounds.minimum,0,bounds.maximum,mask});
        if(end-begin==1)output[index].maskAndLeaf|=LeafBit;
        else {
            unsigned axis=0;double spread=-1;
            for(unsigned a=0;a<3;++a) {
                double lo=1e300,hi=-1e300;
                for(unsigned i=begin;i<end;++i){const auto& b=input[order[i]].bounds;
                    const double c=(static_cast<double>(component(b.minimum,a))+component(b.maximum,a))*.5;
                    lo=(std::min)(lo,c);hi=(std::max)(hi,c);}
                if(hi-lo>spread){spread=hi-lo;axis=a;}
            }
            std::stable_sort(order.begin()+begin,order.begin()+end,[&](unsigned a,unsigned b){
                const auto& x=input[a].bounds;const auto& y=input[b].bounds;
                const double cx=static_cast<double>(component(x.minimum,axis))+component(x.maximum,axis);
                const double cy=static_cast<double>(component(y.minimum,axis))+component(y.maximum,axis);
                return cx<cy || (cx==cy&&a<b);
            });
            const unsigned middle=begin+(end-begin)/2;self(self,begin,middle);self(self,middle,end);
        }
        output[index].escape=static_cast<unsigned>(output.size());
    };
    build(build,0,static_cast<unsigned>(order.size()));return output.size()<=MaxBvhNodes;
}
inline bool BuildVolumeBvh(Volume& v) {
    v.blockerBvh.clear();if(!ValidateBlockers(v))return false;
    if(!v.occlusionProfile)return true;
    std::vector<MaskedBox> input;input.reserve(v.blockerCount);
    for(unsigned i=0;i<v.blockerCount;++i)input.push_back({v.exactBlockers[i],1});
    return BuildMaskedBvh(input,v.blockerBvh);
}
inline bool BvhBlocked(const std::vector<BvhNode>& nodes,DirectX::XMFLOAT3 from,DirectX::XMFLOAT3 to,unsigned mask=1,unsigned* visited=nullptr) {
    if(nodes.size()>MaxBvhNodes)return true;
    unsigned index=0,steps=0;
    while(index<nodes.size() && steps++<MaxBvhNodes) {
        if(visited)++*visited;
        const auto& n=nodes[index];
        if(n.escape<=index || n.escape>nodes.size() || (n.maskAndLeaf&~(LeafBit|LightMask)))return true;
        if(!(n.maskAndLeaf&mask) || !Blocks({n.minimum,n.maximum},from,to)){index=n.escape;continue;}
        if(n.maskAndLeaf&LeafBit)return true;
        ++index;
    }
    return index<nodes.size();
}
inline bool VolumeBlocks(const Volume& v,DirectX::XMFLOAT3 from,DirectX::XMFLOAT3 to) {
    if(v.occlusionProfile==1) {
        if(v.blockerCount && v.blockerBvh.size()!=v.blockerCount*2-1)return true;
        return BvhBlocked(v.blockerBvh,from,to);
    }
    if(v.occlusionProfile || v.blockerCount>MaxBlockers)return true;
    for(unsigned i=0;i<v.blockerCount;++i)if(Blocks(v.blockers[i],from,to))return true;
    return false;
}
}
