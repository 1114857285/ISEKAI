#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <span>
#include <tuple>
#include <vector>

// Owned by Isekai. Leaf clustering has no dependency on UE or a third-party partitioner.
namespace IsekaiVirtualGeometry {

struct Position { float x{}, y{}, z{}; };
struct Triangle { std::array<std::uint32_t, 3> vertices{}; std::uint32_t material{}; };
struct Bounds {
    Position low{INFINITY,INFINITY,INFINITY}, high{-INFINITY,-INFINITY,-INFINITY};
    void Add(Position p) noexcept {
        low = {std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
        high = {std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
    }
    double AreaMetric() const noexcept {
        const double a=double(high.x)-low.x,b=double(high.y)-low.y,c=double(high.z)-low.z;
        return a*b+b*c+c*a;
    }
};
struct Leaf {
    std::uint32_t material{};
    Bounds bounds;
    std::vector<std::uint32_t> vertices; // original vertex IDs, preserving UV and normal seams
    std::vector<std::array<std::uint8_t,3>> triangles;
    std::vector<std::uint32_t> sourceTriangles;
};
struct BuildResult {
    std::vector<Leaf> leaves;
    std::vector<std::uint32_t> sourceToLeaf;
    std::uint64_t manifoldLinks{}, nonManifoldEdges{};
};
struct Limits { std::uint32_t vertices=64, triangles=124; };
enum class Error { None, BadLimits, BadInput, BadPosition, IndexOutOfRange, Degenerate };
inline constexpr std::uint32_t Invalid = std::numeric_limits<std::uint32_t>::max();

namespace Detail {
struct Edge { std::uint32_t a,b,triangle; std::uint8_t side; };

inline std::uint32_t Morton(Position v, const Bounds& b) noexcept {
    auto quantize=[](float v,float lo,float hi) {
        if (lo==hi) return 0u;
        return static_cast<std::uint32_t>(std::clamp((double(v)-lo)/(double(hi)-lo),0.,1.)*1023.);
    };
    const std::array xyz{quantize(v.x,b.low.x,b.high.x),quantize(v.y,b.low.y,b.high.y),quantize(v.z,b.low.z,b.high.z)};
    std::uint32_t out=0;
    for (std::uint32_t bit=0;bit<10;++bit)
        for (std::uint32_t axis=0;axis<3;++axis)
            out |= ((xyz[axis]>>bit)&1u) << (bit*3+axis);
    return out;
}
inline Position Center(const Triangle& t, std::span<const Position> p) noexcept {
    const auto a=p[t.vertices[0]],b=p[t.vertices[1]],c=p[t.vertices[2]];
    return {float((double(a.x)+b.x+c.x)/3.),float((double(a.y)+b.y+c.y)/3.),float((double(a.z)+b.z+c.z)/3.)};
}
inline bool ZeroArea(Position a,Position b,Position c) noexcept {
    const double x=double(b.x)-a.x,y=double(b.y)-a.y,z=double(b.z)-a.z;
    const double u=double(c.x)-a.x,v=double(c.y)-a.y,w=double(c.z)-a.z;
    return y*w-z*v==0. && z*u-x*w==0. && x*v-y*u==0.;
}
}

inline Error BuildLeaves(std::span<const Position> positions, std::span<const Triangle> triangles,
    BuildResult& output, Limits limits={})
{
    output={};
    if (limits.vertices<3 || limits.vertices>256 || !limits.triangles || limits.triangles>256) return Error::BadLimits;
    if (positions.empty() || triangles.empty() || positions.size()>=Invalid || triangles.size()>=Invalid)
        return Error::BadInput;
    Bounds global;
    for (auto p:positions) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return Error::BadPosition;
        global.Add(p);
    }

    // Geometric adjacency is weld-free: exact coincident coordinates can connect leaf growth,
    // but their independent attribute vertices are never welded or reindexed as one vertex.
    auto key=[&](std::uint32_t i) { auto p=positions[i]; return std::tuple{p.x,p.y,p.z}; };
    std::vector<std::uint32_t> indices(positions.size()), corners(positions.size());
    std::iota(indices.begin(),indices.end(),0u);
    std::sort(indices.begin(),indices.end(),[&](auto a,auto b) { return std::pair{key(a),a}<std::pair{key(b),b}; });
    std::uint32_t rep=indices.front();
    for (auto i:indices) { if (key(i)!=key(rep)) rep=i; corners[i]=rep; }

    std::vector<Detail::Edge> edges;
    edges.reserve(triangles.size()*3);
    std::vector<std::uint32_t> morton(triangles.size()), seeds(triangles.size());
    for (std::uint32_t i=0;i<triangles.size();++i) {
        const auto& t=triangles[i];
        for (auto v:t.vertices) if (v>=positions.size()) return Error::IndexOutOfRange;
        if (Detail::ZeroArea(positions[t.vertices[0]],positions[t.vertices[1]],positions[t.vertices[2]]))
            return Error::Degenerate;
        morton[i]=Detail::Morton(Detail::Center(t,positions),global);
        for (std::uint8_t e=0;e<3;++e) {
            const auto a=corners[t.vertices[e]], b=corners[t.vertices[(e+1)%3]];
            edges.push_back({std::min(a,b),std::max(a,b),i,e});
        }
    }
    std::sort(edges.begin(),edges.end(),[](const auto& a,const auto& b) {
        return std::tie(a.a,a.b,a.triangle,a.side)<std::tie(b.a,b.b,b.triangle,b.side);
    });
    BuildResult result;
    std::vector<std::array<std::uint32_t,3>> adjacent(triangles.size(),{Invalid,Invalid,Invalid});
    for (std::size_t begin=0;begin<edges.size();) {
        auto end=begin+1;
        while (end<edges.size() && edges[end].a==edges[begin].a && edges[end].b==edges[begin].b) ++end;
        if (end-begin==2) {
            const auto& a=edges[begin];const auto& b=edges[begin+1];
            if (triangles[a.triangle].material==triangles[b.triangle].material) {
                adjacent[a.triangle][a.side]=b.triangle;
                adjacent[b.triangle][b.side]=a.triangle;
                ++result.manifoldLinks;
            }
        } else if (end-begin>2) ++result.nonManifoldEdges;
        begin=end;
    }
    std::iota(seeds.begin(),seeds.end(),0u);
    std::sort(seeds.begin(),seeds.end(),[&](auto a,auto b) {
        return std::tie(triangles[a].material,morton[a],a)<std::tie(triangles[b].material,morton[b],b);
    });
    result.sourceToLeaf.assign(triangles.size(),Invalid);
    std::vector<std::uint32_t> queued(triangles.size(),Invalid), owner(positions.size(),Invalid);
    std::vector<std::uint8_t> localSlot(positions.size());
    std::vector<std::uint32_t> fringe;
    fringe.reserve(std::size_t(limits.triangles)*3);
    for (auto seed:seeds) {
        if (result.sourceToLeaf[seed]!=Invalid) continue;
        const auto id=static_cast<std::uint32_t>(result.leaves.size());
        Leaf leaf;
        leaf.material=triangles[seed].material;
        fringe.clear();
        const auto append=[&](std::uint32_t t) {
            const auto& triangle=triangles[t];
            result.sourceToLeaf[t]=id;
            leaf.sourceTriangles.push_back(t);
            std::array<std::uint8_t,3> local{};
            for (std::uint32_t i=0;i<3;++i) {
                const auto vertex=triangle.vertices[i];
                if (owner[vertex]!=id) {
                    owner[vertex]=id;
                    localSlot[vertex]=static_cast<std::uint8_t>(leaf.vertices.size());
                    leaf.vertices.push_back(vertex);
                    leaf.bounds.Add(positions[vertex]);
                }
                local[i]=localSlot[vertex];
            }
            leaf.triangles.push_back(local);
            for (auto n:adjacent[t]) {
                if (n!=Invalid && queued[n]!=id && result.sourceToLeaf[n]==Invalid) {
                    queued[n]=id;
                    fringe.push_back(n);
                }
            }
        };
        append(seed);
        while (leaf.triangles.size()<limits.triangles) {
            std::size_t pick=fringe.size();
            std::tuple<std::uint32_t,double,std::uint32_t,std::uint32_t> best{
                Invalid,std::numeric_limits<double>::infinity(),Invalid,Invalid};
            for (std::size_t i=0;i<fringe.size();++i) {
                const auto triangle=fringe[i];
                Bounds bounds=leaf.bounds;
                std::uint32_t added=0;
                for (const auto v:triangles[triangle].vertices) {
                    if (owner[v]!=id) { ++added; bounds.Add(positions[v]); }
                }
                if (leaf.vertices.size()+added>limits.vertices) continue;
                const auto score=std::tuple{added,bounds.AreaMetric(),morton[triangle],triangle};
                if (score<best) { pick=i; best=score; }
            }
            if (pick==fringe.size()) break;
            const auto next=fringe[pick];
            fringe[pick]=fringe.back();
            fringe.pop_back();
            append(next);
        }
        result.leaves.push_back(std::move(leaf));
    }
    output=std::move(result);
    return Error::None;
}

// Geometry with hard material borders or many disconnected parts can strand tiny leaves.
// Compact only spatial neighbours of the same material, without welding or changing any
// triangles. Bound the search and allowed increase in surface area to preserve cullability.
inline void CompactNearbyLeaves(BuildResult& r, Limits limits={})
{
    std::vector<Leaf> output;
    output.reserve(r.leaves.size());
    std::vector<bool> consumed(r.leaves.size());
    for (std::size_t i=0;i<r.leaves.size();++i) {
        if (consumed[i]) continue;
        Leaf base=std::move(r.leaves[i]);
        const auto searchEnd=std::min(r.leaves.size(),i+9);
        const double initialArea=base.bounds.AreaMetric();
        for (std::size_t n=i+1;n<searchEnd;++n) {
            if (consumed[n]) continue;
            const auto& other=r.leaves[n];
            if (other.material!=base.material) break;
            if (other.triangles.size()+base.triangles.size()>limits.triangles) continue;
            Bounds united=base.bounds;
            united.Add(other.bounds.low);
            united.Add(other.bounds.high);
            if (united.AreaMetric()>1.30*std::max(initialArea,other.bounds.AreaMetric())) continue;

            std::array<std::uint8_t,256> remap{};
            const auto previous=base.vertices.size();
            bool fits=true;
            for (std::size_t j=0;j<other.vertices.size();++j) {
                const auto vertex=other.vertices[j];
                const auto found=std::find(base.vertices.begin(),base.vertices.end(),vertex);
                if (found!=base.vertices.end()) {
                    remap[j]=static_cast<std::uint8_t>(found-base.vertices.begin());
                } else {
                    if (base.vertices.size()==limits.vertices) { fits=false; break; }
                    remap[j]=static_cast<std::uint8_t>(base.vertices.size());
                    base.vertices.push_back(vertex);
                }
            }
            if (!fits) { base.vertices.resize(previous); continue; }
            for (auto tri:other.triangles)
                base.triangles.push_back({remap[tri[0]],remap[tri[1]],remap[tri[2]]});
            base.sourceTriangles.insert(base.sourceTriangles.end(),other.sourceTriangles.begin(),other.sourceTriangles.end());
            base.bounds=united;
            consumed[n]=true;
        }
        const auto id=static_cast<std::uint32_t>(output.size());
        for (auto t:base.sourceTriangles) r.sourceToLeaf[t]=id;
        output.push_back(std::move(base));
    }
    r.leaves=std::move(output);
}
}
