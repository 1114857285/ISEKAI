#pragma once

#include "IsekaiVirtualGeometryHierarchy.h"

namespace IsekaiVirtualGeometry {

// CPU reference for subsequent GPU traversal parity. Residency is a single
// immutable per-frame view. A drawable node is resident only when *all* its
// geometry blocks are resident. No per-node ancestor/descendant double draw.
struct ResidentCut {
    std::vector<std::uint32_t> draw, request;
    std::uint32_t coarseFallbacks{};
    bool complete{};
};

namespace ResidentDetail {
template<class Node,class WantsDetail,class AllPagesResident,class Drawable,class Children>
ResidentCut Select(std::span<const Node> nodes,std::span<const std::uint32_t> roots,WantsDetail&& wantsDetail,
    AllPagesResident&& allPagesResident,Drawable&& hasSurface,Children&& childrenOf)
{
    ResidentCut result;
    const auto walk=[&](auto&& self,std::uint32_t id,unsigned depth)->bool {
        if (id>=nodes.size() || depth>64) return false;
        const auto& node=nodes[id];
        const auto children=childrenOf(node);
        const bool drawable=hasSurface(node);
        const bool ready=drawable && allPagesResident(id);
        if (drawable && (children.empty() || !wantsDetail(id,node))) {
            if (ready) {
                result.draw.push_back(id);
                return true;
            }
            result.request.push_back(id);
        }
        const auto drawStart=result.draw.size();
        const auto fallbackStart=result.coarseFallbacks;
        if (!children.empty()) {
            bool completeChildren=true;
            for (auto child:children) {
                // Continue collecting requests for missing siblings, even
                // when the already evaluated portion is not yet drawable.
                if (child>=id || !self(self,child,depth+1)) completeChildren=false;
            }
            if (completeChildren) return true;
            result.draw.resize(drawStart);
            result.coarseFallbacks=fallbackStart;
        }
        if (ready) {
            result.draw.push_back(id);
            ++result.coarseFallbacks;
            return true;
        }
        if (drawable) result.request.push_back(id);
        return false;
    };
    result.complete=!roots.empty();
    for (auto root:roots)
        if (!walk(walk,root,0)) result.complete=false;
    // If even one root isn't representable, render the original mesh for this
    // instance; do not overlay a partial virtual cut on the ordinary mesh.
    if (!result.complete) {
        result.draw.clear();
        result.coarseFallbacks=0;
    }
    auto& request=result.request;
    std::sort(request.begin(),request.end());
    request.erase(std::unique(request.begin(),request.end()),request.end());
    return result;
}
}

template<class WantsDetail,class AllPagesResident>
ResidentCut SelectResidentCut(const LodHierarchy& hierarchy,WantsDetail&& wantsDetail,
    AllPagesResident&& allPagesResident)
{
    return ResidentDetail::Select(std::span(hierarchy.nodes),hierarchy.roots,wantsDetail,allPagesResident,
        [](const LodNode& n){return !n.surface.empty();},[](const LodNode& n){return std::span(n.children);});
}
}
