#pragma once

#include "IsekaiVirtualGeometryPages.h"
#include "IsekaiVirtualGeometryVisibilityTypes.h"

namespace IsekaiVirtualGeometry {

// DWORD layout consumed by isekai_virtual_geometry_visibility_cs.hlsl.
// Packed once from the validated IVG directory; no geometry payload reads.
namespace VisibilityLayout {
inline constexpr std::uint32_t HeaderWords=8,NodeWords=12;
inline constexpr std::uint32_t Self=1,Split=2,Ready=4,PreferSplit=8,Emit=16,Admitted=32,Interest=64;
inline constexpr std::uint32_t MaxLevels=65;
}

inline bool PackVisibilityGeometry(const GeometryDirectory& d,std::vector<std::uint32_t>& words,bool indexedWork=false) {
    using namespace VisibilityLayout;
    words.clear();
    if (d.nodes.empty()||d.roots.empty()||d.roots.size()>d.nodes.size()||d.nodes.size()>PageDetail::MaxNodes||d.pages.empty()||
        d.pages.size()>PageDetail::MaxBlocks||d.children.size()!=d.nodes.size()-d.roots.size()) return false;
    const auto count=static_cast<std::uint32_t>(d.nodes.size());
    std::vector<std::uint32_t> parent(count,Invalid),height(count);
    std::array<std::vector<std::uint32_t>,MaxLevels> levels;
    std::uint32_t maxHeight=0;
    for (std::uint32_t i=0;i<count;++i) {
        const auto& n=d.nodes[i];
        if (n.firstChild>d.children.size()||n.childCount>d.children.size()-n.firstChild||
            n.firstPage>d.pages.size()||n.pageCount>d.pages.size()-n.firstPage||
            (n.blockCount==0)!=(n.pageCount==0)||!std::isfinite(n.sourceError)||n.sourceError<0||
            !PageDetail::Encloses(n.bounds,n.bounds)) return false;
        for (std::uint32_t k=0;k<n.childCount;++k) {
            const auto c=d.children[n.firstChild+k];
            if (c>=i||parent[c]!=Invalid||!PageDetail::Encloses(n.bounds,d.nodes[c].bounds)) return false;
            parent[c]=i;
            height[i]=std::max(height[i],height[c]+1);
        }
        if (height[i]>=MaxLevels) return false;
        maxHeight=std::max(maxHeight,height[i]);
        levels[height[i]].push_back(i);
    }
    std::vector<bool> roots(count);
    for (auto id:d.roots) {
        if (id>=count||parent[id]!=Invalid||roots[id]) return false;
        roots[id]=true;
    }
    for (std::uint32_t i=0;i<count;++i) if ((parent[i]==Invalid)!=roots[i]) return false;
    const auto childBase=HeaderWords+count*NodeWords;
    const auto rootBase=childBase+static_cast<std::uint32_t>(d.children.size());
    const auto levelBase=rootBase+static_cast<std::uint32_t>(d.roots.size());
    const auto orderBase=levelBase+maxHeight+2; // last endpoint inclusive
    words.reserve(orderBase+count);
    words={count,static_cast<std::uint32_t>(d.pages.size()),static_cast<std::uint32_t>(d.roots.size()),
        maxHeight+1,childBase,rootBase,levelBase,orderBase};
    const auto f=[](float x){return std::bit_cast<std::uint32_t>(x);};
    for (std::uint32_t i=0;i<count;++i) {
        const auto& n=d.nodes[i];
        const auto lo=n.bounds.low,hi=n.bounds.high;
        auto err=n.sourceError>std::numeric_limits<float>::max()?INFINITY:static_cast<float>(n.sourceError);
        if (double(err)<n.sourceError) err=std::nextafter(err,INFINITY);
        const std::uint32_t r[]{f(lo.x),f(lo.y),f(lo.z),f(err),f(hi.x),f(hi.y),f(hi.z),
            parent[i],n.firstChild,n.childCount,n.firstPage,n.pageCount};
        words.insert(words.end(),std::begin(r),std::end(r));
    }
    words.insert(words.end(),d.children.begin(),d.children.end());
    words.insert(words.end(),d.roots.begin(),d.roots.end());
    std::uint32_t offset=0;
    for (std::uint32_t i=0;i<=maxHeight;++i) {words.push_back(offset);offset+=static_cast<std::uint32_t>(levels[i].size());}
    words.push_back(offset);
    for (std::uint32_t i=0;i<=maxHeight;++i) words.insert(words.end(),levels[i].begin(),levels[i].end());
    if (indexedWork) {
        // The command shader indexes only a selected node's block range.
        // The directory gives ordinal, while the verified resident page gives its byte offset.
        for (const auto& n:d.nodes) { words.push_back(n.firstBlock);words.push_back(n.blockCount); }
        std::uint32_t block=0;
        for (std::uint32_t page=0;page<d.pages.size();++page) {
            const auto& row=d.pages[page];
            if (row.firstBlock!=block||row.blockCount>=GeometryPageBlockIndexStride||
                row.blockCount>d.blockOwner.size()-block||page>=(1u<<22)) return false;
            for (std::uint32_t ordinal=0;ordinal<row.blockCount;++ordinal)
                words.push_back((page<<9)|ordinal);
            block+=row.blockCount;
        }
        if (block!=d.blockOwner.size()) return false;
    }
    return true;
}

// Independently test the quotient bound used by the shader. For any p in the
// node AABB and displacement d with |d| <= error, use |Delta clipAxis| <=
// error*|axis.xyz|. Bound both the projected numerator and closest W.
inline double ProjectedVisibilityError(const VisibilityView& v,const Bounds& b,double sourceError) noexcept {
    using Vec=std::array<double,3>;
    const Vec lo{b.low.x,b.low.y,b.low.z},hi{b.high.x,b.high.y,b.high.z};
    const auto support=[&](const auto& plane,bool maximum) {
        double out=plane[3];
        for (unsigned i=0;i<3;++i) out+=double(plane[i])*(((plane[i]>=0)==maximum)?hi[i]:lo[i]);
        return out;
    };
    const auto length=[](const auto& a){return std::hypot(double(a[0]),double(a[1]),double(a[2]));};
    if (sourceError==0) return 0.;
    const auto w=support(v.clipW,false),deltaW=sourceError*length(v.clipW);
    if (!(w-deltaW>v.viewport[3])) return INFINITY;
    const auto pixels=[&](const auto& a,double halfExtent) {
        const auto axisAbs=std::max(std::abs(support(a,false)),std::abs(support(a,true)));
        return halfExtent*(sourceError*length(a)+axisAbs/w*deltaW)/(w-deltaW);
    };
    return pixels(v.clipX,v.viewport[0])+pixels(v.clipY,v.viewport[1]); // conservative for Euclidean pixel error
}
}
