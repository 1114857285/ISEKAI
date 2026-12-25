#pragma once

#include "IsekaiVirtualGeometryClusterBuilder.h"
#include <utility>

namespace IsekaiVirtualGeometry {

// A node's replacement is atomic: select its entire surface or all of its children.
// An internal node with no replacement still groups bounds; it must be traversed.
struct LodNode {
    std::uint32_t material{};
    Bounds bounds;
    double sourceError{};
    std::vector<std::uint32_t> children;
    std::vector<Triangle> surface;
};
struct LodHierarchy {
    std::vector<LodNode> nodes;
    std::vector<std::uint32_t> roots;
    std::uint32_t leafCount{}, simplifiedNodes{};
};
struct HierarchyLimits {
    std::uint32_t groupSize=8;
    std::uint32_t collapseRounds=14;
    double sharpEdgeCosine=0.7071067811865476;
};
enum class HierarchyError { None, InvalidInput, InvalidLimits, SeamMismatch };

namespace LodDetail {
struct Vec { double x,y,z; };
inline Vec Delta(Position a,Position b) noexcept { return {double(a.x)-b.x,double(a.y)-b.y,double(a.z)-b.z}; }
inline Vec Cross(Vec a,Vec b) noexcept { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline double Dot(Vec a,Vec b) noexcept { return a.x*b.x+a.y*b.y+a.z*b.z; }

// A symmetric outer product of a unit plane in homogeneous coordinates.
struct Quadric {
    std::array<double,10> v{};
    void AddPlane(Vec n,double d) noexcept {
        const double p[4]{n.x,n.y,n.z,d};
        std::size_t k=0;
        for (std::size_t i=0;i<4;++i) for (std::size_t j=i;j<4;++j) v[k++]+=p[i]*p[j];
    }
    void Add(const Quadric& other) noexcept {
        for (std::size_t i=0;i<v.size();++i) v[i]+=other.v[i];
    }
    double Evaluate(Position a) const noexcept {
        const double p[4]{a.x,a.y,a.z,1.};
        double cost=0;
        std::size_t k=0;
        for (std::size_t i=0;i<4;++i) for (std::size_t j=i;j<4;++j)
            cost+=v[k++]*p[i]*p[j]*(i==j?1.:2.);
        return std::max(cost,0.);
    }
};

struct OrientedEdge {
    std::uint32_t lo,hi,face;
    bool forward;
};
using Seam = std::tuple<std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t>;

inline std::vector<OrientedEdge> Edges(std::span<const Triangle> surface) {
    std::vector<OrientedEdge> edges;
    edges.reserve(surface.size()*3);
    for (std::uint32_t i=0;i<surface.size();++i) {
        const auto& t=surface[i].vertices;
        for (std::size_t j=0;j<3;++j) {
            const auto a=t[j],b=t[(j+1)%3];
            edges.push_back({std::min(a,b),std::max(a,b),i,a<b});
        }
    }
    std::sort(edges.begin(),edges.end(),[](const auto& a,const auto& b){
        return std::tie(a.lo,a.hi,a.face)<std::tie(b.lo,b.hi,b.face);
    });
    return edges;
}

template<class Function>
void ForEachEdge(std::span<const OrientedEdge> edges,Function&& f) {
    for (std::size_t i=0;i<edges.size();) {
        std::size_t last=i+1;
        std::uint32_t forward=edges[i].forward?1u:0u;
        while (last<edges.size() && edges[last].lo==edges[i].lo && edges[last].hi==edges[i].hi)
            forward+=edges[last++].forward?1u:0u;
        f(edges.subspan(i,last-i),forward);
        i=last;
    }
}

// Count both edge directions. Boundary, UV/normal splits, duplicate orientation,
// and non-manifold edges are constraints rather than permission to weld a seam.
inline std::vector<Seam> Seams(std::span<const Triangle> surface) {
    const auto edges=Edges(surface);
    std::vector<Seam> result;
    ForEachEdge(edges,[&](auto ring,std::uint32_t forward){
        if (ring.size()!=2 || forward!=1)
            result.emplace_back(ring[0].lo,ring[0].hi,forward,static_cast<std::uint32_t>(ring.size())-forward);
    });
    return result;
}
inline bool Has(const Triangle& t,std::uint32_t a) noexcept {
    return t.vertices[0]==a || t.vertices[1]==a || t.vertices[2]==a;
}
inline Vec Normal(const Triangle& t,std::span<const Position> v) noexcept {
    return Cross(Delta(v[t.vertices[1]],v[t.vertices[0]]),Delta(v[t.vertices[2]],v[t.vertices[0]]));
}
inline std::array<std::uint32_t,3> SortedCorners(Triangle t) noexcept {
    std::sort(t.vertices.begin(),t.vertices.end());
    return t.vertices;
}

struct LocalVertex {
    std::vector<std::uint32_t> neighbours, faces;
    Quadric quadric;
    double radius{};
    bool pinned{};
};
struct Choice { double cost,distance;std::uint32_t from,into; };

inline bool ValidCollapse(const Choice& pair,std::span<const LocalVertex> state,
    std::span<const Triangle> faces,std::span<const Position> positions)
{
    const auto from=pair.from,into=pair.into;
    const auto& a=state[from];
    const auto& b=state[into];
    // Link condition for replacing an internal manifold edge.
    auto i=a.neighbours.begin(),j=b.neighbours.begin();
    std::uint32_t common=0;
    while (i!=a.neighbours.end() && j!=b.neighbours.end()) {
        if (*i<*j) ++i;
        else if (*j<*i) ++j;
        else { ++common;++i;++j; }
    }
    if (common!=2) return false;
    for (const auto id:a.faces) {
        const auto& old=faces[id];
        if (Has(old,into)) continue;
        auto next=old;
        for (auto& v:next.vertices) if (v==from) v=into;
        const auto before=Normal(old,positions), after=Normal(next,positions);
        if (Dot(before,after)<=0. || Dot(after,after)<Dot(before,before)*1e-8) return false;
        const auto sorted=SortedCorners(next);
        for (const auto existing:b.faces) {
            if (!Has(faces[existing],from) && SortedCorners(faces[existing])==sorted)
                return false; // e.g. collapsing an edge on a tetrahedron.
        }
    }
    return true;
}

// A large tangential displacement on a flat wall is not a large surface error.
// Certify a simple projected disk with the same two-dimensional boundary before
// replacing the generic endpoint-distance bound by the thickness of that disk.
inline double LocalSurfaceBound(const Choice& choice,std::span<const LocalVertex> state,
    std::span<const Triangle> faces,std::span<const Position> positions)
{
    const auto fan=std::span<const std::uint32_t>(state[choice.from].faces);
    if (fan.size()<3 || fan.size()>24) return choice.distance;
    auto normal=Normal(faces[fan.front()],positions);
    const double inv=1./std::sqrt(Dot(normal,normal));
    normal={normal.x*inv,normal.y*inv,normal.z*inv};
    const auto anchor=positions[choice.from];
    const auto orient=[&](std::uint32_t a,std::uint32_t b,std::uint32_t c){
        return Dot(normal,Cross(Delta(positions[b],positions[a]),Delta(positions[c],positions[a])));
    };
    // The margin is relative to this patch, not a level/asset-specific tolerance.
    double scale2=0.;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> ring;
    for (auto f:fan) {
        const auto& tri=faces[f].vertices;
        const auto k=static_cast<std::size_t>(std::find(tri.begin(),tri.end(),choice.from)-tri.begin());
        ring.emplace_back(tri[(k+1)%3],tri[(k+2)%3]);
        for (auto v:tri) {
            const auto d=Delta(positions[v],anchor);
            scale2=std::max(scale2,Dot(d,d));
        }
    }
    const double epsilon=scale2*1e-12;
    std::sort(ring.begin(),ring.end());
    if (std::adjacent_find(ring.begin(),ring.end(),[](auto a,auto b){return a.first==b.first;})!=ring.end())
        return choice.distance;
    std::vector<std::uint32_t> path;
    path.reserve(ring.size());
    auto current=ring.front().first;
    while (path.size()<ring.size()) {
        if (std::find(path.begin(),path.end(),current)!=path.end()) return choice.distance;
        path.push_back(current);
        const auto edge=std::lower_bound(ring.begin(),ring.end(),std::pair{current,0u});
        if (edge==ring.end() || edge->first!=current) return choice.distance;
        current=edge->second;
    }
    if (current!=path.front()) return choice.distance;
    const auto positive=[&](double a,double b){return a>epsilon && b>epsilon;};
    const auto negative=[&](double a,double b){return a< -epsilon && b< -epsilon;};
    const auto sameSide=[&](double a,double b){return positive(a,b)||negative(a,b);};
    // Near-touch and collinear pairs that cannot be separated are uncertified.
    for (std::size_t i=0;i<path.size();++i)
        for (std::size_t j=i+2;j<path.size();++j) {
            if (i==0 && j+1==path.size()) continue;
            const auto a=path[i], b=path[(i+1)%path.size()], c=path[j], d=path[(j+1)%path.size()];
            if (!sameSide(orient(a,b,c),orient(a,b,d)) && !sameSide(orient(c,d,a),orient(c,d,b))) {
                // Collinear but disjoint subdivisions of the same wall border are fine.
                const auto ab=Delta(positions[b],positions[a]);
                const auto ac=Delta(positions[c],positions[a]);
                const auto ad=Delta(positions[d],positions[a]);
                const auto projected=[&](Vec v){return Dot(v,ab)-Dot(v,normal)*Dot(ab,normal);};
                const auto width=projected(ab), x=projected(ac), y=projected(ad);
                if (width<=epsilon || !(std::max(x,y)< -epsilon || std::min(x,y)>width+epsilon))
                    return choice.distance;
            }
        }
    double low=0., high=0.;
    for (const auto v:path) {
        const auto h=Dot(normal,Delta(positions[v],anchor));
        low=std::min(low,h);high=std::max(high,h);
    }
    for (const auto f:fan) {
        const auto& before=faces[f].vertices;
        if (orient(before[0],before[1],before[2])<=epsilon) return choice.distance;
        if (Has(faces[f],choice.into)) continue;
        auto after=before;
        for (auto& v:after) if (v==choice.from) v=choice.into;
        if (orient(after[0],after[1],after[2])<=epsilon) return choice.distance;
    }
    // Each surviving triangulation covers the same simple polygon (oriented
    // disk with positive face areas); matching its projected points stays in
    // this slab. The small outward margin accounts for floating arithmetic.
    return std::min(choice.distance,high-low+std::sqrt(scale2)*1e-10);
}

// Uses only local endpoint contraction; source attribute indices remain valid.
// The widest endpoint path bounds all points mapped by the piecewise-linear
// contractions; QEM itself is used for ordering, not as a screen-error estimate.
inline bool Simplify(std::span<const Position> inputs,std::vector<Triangle>& faces,
    const HierarchyLimits& limits,double& error)
{
    error=0.;
    const auto originalSeams=Seams(faces);
    std::vector<std::uint32_t> global;
    global.reserve(faces.size()*3);
    for (const auto& t:faces) for (auto v:t.vertices) global.push_back(v);
    std::sort(global.begin(),global.end());
    global.erase(std::unique(global.begin(),global.end()),global.end());
    std::vector<Position> positions;
    positions.reserve(global.size());
    for (auto id:global) positions.push_back(inputs[id]);
    for (auto& t:faces) for (auto& v:t.vertices)
        v=static_cast<std::uint32_t>(std::lower_bound(global.begin(),global.end(),v)-global.begin());
    std::vector<LocalVertex> state(global.size());
    for (const auto& t:faces) {
        auto n=Normal(t,positions);
        const double scale=1./std::sqrt(Dot(n,n));
        n={n.x*scale,n.y*scale,n.z*scale};
        const auto point=positions[t.vertices[0]];
        const double d=-Dot(n,{point.x,point.y,point.z});
        for (auto v:t.vertices) state[v].quadric.AddPlane(n,d);
    }
    // A pinned input boundary stays pinned throughout the group simplification,
    // including on every subsequent round when the neighbouring group is absent.
    for (const auto& seam:originalSeams) {
        const auto [a,b,left,right]=seam;
        (void)left;(void)right;
        state[static_cast<std::size_t>(std::lower_bound(global.begin(),global.end(),a)-global.begin())].pinned=true;
        state[static_cast<std::size_t>(std::lower_bound(global.begin(),global.end(),b)-global.begin())].pinned=true;
    }
    const auto target=std::max<std::size_t>(1,faces.size()/2);
    std::vector<Choice> candidates;
    std::vector<std::uint32_t> remap(state.size(),Invalid);
    std::vector<bool> used(state.size());
    double accumulatedSurfaceError=0.;
    for (std::uint32_t round=0;round<limits.collapseRounds && faces.size()>target;++round) {
        candidates.clear();
        for (auto& v:state) {
            v.neighbours.clear();
            v.faces.clear();
        }
        for (std::uint32_t fi=0;fi<faces.size();++fi)
            for (auto v:faces[fi].vertices) state[v].faces.push_back(fi);
        const auto edges=Edges(faces);
        // Establish all edge constraints before ranking any pairs.
        ForEachEdge(edges,[&](auto ring,std::uint32_t forward){
            const auto a=ring[0].lo,b=ring[0].hi;
            state[a].neighbours.push_back(b);
            state[b].neighbours.push_back(a);
            if (ring.size()!=2 || forward!=1) {
                state[a].pinned=state[b].pinned=true;
                return;
            }
            const auto n=Normal(faces[ring[0].face],positions),m=Normal(faces[ring[1].face],positions);
            if (Dot(n,m)<limits.sharpEdgeCosine*std::sqrt(Dot(n,n)*Dot(m,m)))
                state[a].pinned=state[b].pinned=true;
        });
        for (auto& v:state) std::sort(v.neighbours.begin(),v.neighbours.end());
        ForEachEdge(edges,[&](auto ring,std::uint32_t forward){
            if (ring.size()!=2 || forward!=1) return;
            const auto a=ring[0].lo,b=ring[0].hi;
            if (state[a].pinned && state[b].pinned) return;
            auto q=state[a].quadric;
            q.Add(state[b].quadric);
            const auto d=Delta(positions[a],positions[b]);
            const double dist=std::sqrt(Dot(d,d));
            if (!state[a].pinned) candidates.push_back({q.Evaluate(positions[b]),dist,a,b});
            if (!state[b].pinned) candidates.push_back({q.Evaluate(positions[a]),dist,b,a});
        });
        std::sort(candidates.begin(),candidates.end(),[&](const auto& a,const auto& b){
            // Cost first; among equal planar costs prefer smaller propagated error.
            return std::tuple{a.cost,state[a.from].radius+a.distance,a.from,a.into}
                 < std::tuple{b.cost,state[b.from].radius+b.distance,b.from,b.into};
        });
        std::fill(remap.begin(),remap.end(),Invalid);
        std::fill(used.begin(),used.end(),false);
        std::size_t accepted=0;
        double roundSurfaceError=0.;
        for (const auto& choice:candidates) {
            if (faces.size()-accepted*2<=target || faces.size()-accepted*2<=2) break;
            if (used[choice.from] || used[choice.into] || !ValidCollapse(choice,state,faces,positions)) continue;
            roundSurfaceError=std::max(roundSurfaceError,LocalSurfaceBound(choice,state,faces,positions));
            remap[choice.from]=choice.into;
            // No two selected collapses touch a common face or directly modify
            // a neighbour used in the other's topology tests.
            for (auto v:{choice.from,choice.into}) {
                used[v]=true;
                for (const auto n:state[v].neighbours) used[n]=true;
            }
            ++accepted;
        }
        if (accepted==0) break;
        // Independent patches run in a single round; only the max of their
        // errors contributes here. Compose rounds by the triangle inequality.
        accumulatedSurfaceError+=roundSurfaceError;
        for (std::uint32_t i=0;i<state.size();++i) if (remap[i]!=Invalid) {
            auto& into=state[remap[i]];
            into.quadric.Add(state[i].quadric);
            const auto d=Delta(positions[i],positions[remap[i]]);
            into.radius=std::max(into.radius,state[i].radius+std::sqrt(Dot(d,d)));
            error=std::max(error,into.radius);
        }
        for (auto& t:faces) for (auto& v:t.vertices) if (remap[v]!=Invalid) v=remap[v];
        const auto oldCount=faces.size();
        std::erase_if(faces,[](const Triangle& t){
            const auto& v=t.vertices;
            return v[0]==v[1] || v[0]==v[2] || v[1]==v[2];
        });
        if (oldCount-faces.size()!=accepted*2) return false;
    }
    for (auto& t:faces) for (auto& v:t.vertices) v=global[v];
    error=std::min(error,accumulatedSurfaceError);
    return Seams(faces)==originalSeams;
}

inline void AppendRepresentation(const LodHierarchy& h,std::uint32_t id,std::vector<Triangle>& out) {
    const auto& node=h.nodes[id];
    if (!node.surface.empty()) {
        out.insert(out.end(),node.surface.begin(),node.surface.end());
    } else for (const auto c:node.children) AppendRepresentation(h,c,out);
}
}

inline HierarchyError BuildHierarchy(std::span<const Position> positions,std::span<const Triangle> source,
    const BuildResult& leafBuild,LodHierarchy& output,HierarchyLimits limits={})
{
    output={};
    if (limits.groupSize<2 || limits.groupSize>32 || limits.collapseRounds==0 || limits.collapseRounds>64
        || !std::isfinite(limits.sharpEdgeCosine) || limits.sharpEdgeCosine<0 || limits.sharpEdgeCosine>1)
        return HierarchyError::InvalidLimits;
    if (positions.empty() || source.empty() || source.size()>=Invalid/2 ||
        leafBuild.leaves.empty() || leafBuild.sourceToLeaf.size()!=source.size())
        return HierarchyError::InvalidInput;
    LodHierarchy result;
    result.leafCount=static_cast<std::uint32_t>(leafBuild.leaves.size());
    if (result.leafCount>source.size()) return HierarchyError::InvalidInput;
    result.nodes.reserve(std::size_t(result.leafCount)*2);
    std::vector<std::uint32_t> level;
    std::vector<bool> seen(source.size());
    std::size_t count=0;
    Bounds global;
    for (std::uint32_t id=0;id<result.leafCount;++id) {
        const auto& leaf=leafBuild.leaves[id];
        if (leaf.sourceTriangles.empty()) return HierarchyError::InvalidInput;
        LodNode node;
        node.material=leaf.material;
        for (const auto t:leaf.sourceTriangles) {
            if (t>=source.size() || seen[t] || leafBuild.sourceToLeaf[t]!=id || source[t].material!=leaf.material)
                return HierarchyError::InvalidInput;
            for (const auto v:source[t].vertices) {
                if (v>=positions.size()) return HierarchyError::InvalidInput;
                const auto p=positions[v];
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return HierarchyError::InvalidInput;
                node.bounds.Add(p);
            }
            const auto n=LodDetail::Normal(source[t],positions);
            if (!(LodDetail::Dot(n,n)>0.)) return HierarchyError::InvalidInput;
            node.surface.push_back(source[t]);
            seen[t]=true;
            ++count;
        }
        global.Add(node.bounds.low);
        global.Add(node.bounds.high);
        result.nodes.push_back(std::move(node));
        level.push_back(id);
    }
    if (count!=source.size()) return HierarchyError::InvalidInput;
    while (!level.empty()) {
        using Key = std::tuple<std::uint32_t,std::uint32_t,std::uint32_t>;
        std::vector<Key> keys;
        keys.reserve(level.size());
        for (const auto id:level) {
            const auto& node=result.nodes[id];
            const auto a=node.bounds.low,b=node.bounds.high;
            const Position center{float((double(a.x)+b.x)*.5),float((double(a.y)+b.y)*.5),float((double(a.z)+b.z)*.5)};
            keys.emplace_back(node.material,Detail::Morton(center,global),id);
        }
        std::sort(keys.begin(),keys.end());
        std::vector<std::uint32_t> next;
        for (std::size_t start=0;start<keys.size();) {
            auto end=start+1;
            const auto material=std::get<0>(keys[start]);
            while (end<keys.size() && std::get<0>(keys[end])==material) ++end;
            if (end-start==1) result.roots.push_back(std::get<2>(keys[start]));
            else for (auto i=start;i<end;) {
                const auto stop=std::min(end,i+limits.groupSize);
                if (stop-i==1) { next.push_back(std::get<2>(keys[i++]));continue; }
                LodNode parent;
                parent.material=material;
                for (;i<stop;++i) {
                    const auto id=std::get<2>(keys[i]);
                    const auto& child=result.nodes[id];
                    parent.children.push_back(id);
                    parent.bounds.Add(child.bounds.low);
                    parent.bounds.Add(child.bounds.high);
                    parent.sourceError=std::max(parent.sourceError,child.sourceError);
                    LodDetail::AppendRepresentation(result,id,parent.surface);
                }
                const auto inputCount=parent.surface.size();
                double localError=0.;
                if (!LodDetail::Simplify(positions,parent.surface,limits,localError)) return HierarchyError::SeamMismatch;
                parent.sourceError+=localError;
                if (parent.surface.size()==inputCount) parent.surface={};
                else ++result.simplifiedNodes;
                next.push_back(static_cast<std::uint32_t>(result.nodes.size()));
                result.nodes.push_back(std::move(parent));
            }
            start=end;
        }
        level=std::move(next);
    }
    output=std::move(result);
    return HierarchyError::None;
}
}
