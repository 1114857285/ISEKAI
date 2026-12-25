#pragma once

#include "IsekaiVirtualGeometryFile.h"
#include "IsekaiVirtualGeometryOpaqueWallTypes.h"

#include <map>

namespace IsekaiVirtualGeometry {
namespace OpaqueWallDetail {

// Discovery runs once on the existing archive I/O worker. These are bounds
// on optional proof work, not restrictions on the normal IVG path.
inline constexpr std::uint32_t MaxPages=128,MaxBlocks=16384,MaxTriangles=262144,MaxKeys=32768,MaxWalls=2048;
inline constexpr double MinWallArea=20.0;
using Corner=std::array<float,3>;
using WallKey=std::tuple<std::uint32_t,unsigned,bool,float,float,float,float,float>;

struct Halves {
    // Indexed by the one missing rectangle corner. A valid shared diagonal
    // iff the two missing corners are opposite (lower-left to upper-right,
    // or lower-right to upper-left). First exact witness is deterministic.
    std::array<std::uint32_t,4> blocks{Invalid,Invalid,Invalid,Invalid};
};

inline bool ConsiderTriangle(const std::array<Corner,3>& points,std::uint32_t material,
    std::uint32_t block,std::map<WallKey,Halves>& proofs) {
    const auto same=[&](unsigned axis){return points[0][axis]==points[1][axis]&&points[0][axis]==points[2][axis];};
    // Only vertical walls. Constant X/Z proves the three vertices share
    // the original wall plane exactly; no normal or position tolerance.
    const unsigned axis=same(0)?0u:same(2)?2u:3u;
    if (axis==3u) return true;
    const unsigned uAxis=2u-axis;
    const float u0=std::min({points[0][uAxis],points[1][uAxis],points[2][uAxis]});
    const float u1=std::max({points[0][uAxis],points[1][uAxis],points[2][uAxis]});
    const float v0=std::min({points[0][1],points[1][1],points[2][1]});
    const float v1=std::max({points[0][1],points[1][1],points[2][1]});
    const double area=(double(u1)-u0)*(double(v1)-v0);
    if (!(area>=MinWallArea)) return true;

    unsigned mask=0;
    std::array<int,3> u{},v{};
    for (unsigned i=0;i<3;++i) {
        const float a=points[i][uAxis],b=points[i][1];
        if ((a!=u0&&a!=u1)||(b!=v0&&b!=v1)) return true;
        u[i]=a==u1?1:0;v[i]=b==v1?1:0;
        mask|=1u<<unsigned(u[i]+2*v[i]);
    }
    if (std::popcount(mask)!=3) return true;
    const int winding=(u[1]-u[0])*(v[2]-v[0])-(v[1]-v[0])*(u[2]-u[0]);
    if (!winding) return true;
    const auto missing=static_cast<unsigned>(std::countr_zero(15u^mask));
    const WallKey key{material,axis,winding>0,points[0][axis],u0,u1,v0,v1};
    const auto [entry,added]=proofs.try_emplace(key);
    if (added&&proofs.size()>MaxKeys) return false;
    auto& owner=entry->second.blocks[missing];
    if (owner==Invalid) owner=block;
    return true;
}
} // namespace OpaqueWallDetail

// The caller already authenticated the archive against the original source
// and still must bind the exact opaque depth-writing draw path. This proves
// geometry, not material opacity, camera visibility, or runtime coverage.
inline bool BuildOpaqueWalls(GeometryArchiveFile& file,std::vector<OpaqueWall>& output) {
    using namespace OpaqueWallDetail;
    output.clear();
    const auto& directory=file.Directory();
    if (directory.pages.empty()||directory.pages.size()>MaxPages||
        directory.pinnedPages!=directory.pages.size()||directory.blockOwner.empty()||
        directory.blockOwner.size()>MaxBlocks||std::any_of(directory.nodes.begin(),directory.nodes.end(),
            [](const auto& n){return n.childCount&&n.blockCount;})) return false;

    std::map<WallKey,Halves> proofs;
    std::vector<std::uint8_t> validated;
    std::vector<GeometryBlockView> blocks;
    std::uint32_t triangles=0;
    for (std::uint32_t p=0;p<directory.pages.size();++p) {
        if (file.ReadPage(p,validated)!=GeometryPageError::None||
            ReadGeometryPage(directory,p,validated,blocks)!=GeometryPageError::None) return false;
        const auto firstBlock=directory.pages[p].firstBlock;
        for (std::uint32_t ordinal=0;ordinal<blocks.size();++ordinal) {
            const auto& block=blocks[ordinal];
            if (block.triangleCount>MaxTriangles-triangles) return false;
            triangles+=block.triangleCount;
            std::array<Corner,PageDetail::BlockLimits.vertices> positions{};
            for (std::uint32_t i=0;i<block.vertexCount;++i) {
                const auto p0=PageDetail::ReadPosition(block.vertices,i*GeometryVertexWords*4);
                positions[i]={p0.x,p0.y,p0.z};
            }
            for (std::uint32_t i=0;i<block.triangleCount;++i) {
                const std::array<Corner,3> verts{positions[block.microIndices[3*i]],positions[block.microIndices[3*i+1]],
                    positions[block.microIndices[3*i+2]]};
                if (!ConsiderTriangle(verts,block.material,firstBlock+ordinal,proofs)) return false;
            }
        }
    }

    struct Candidate { OpaqueWall wall;double area; };
    std::vector<Candidate> proven;
    for (const auto& [key,pair]:proofs) {
        // Opposite omitted corners means two distinct triangles covering the
        // rectangle, not coplanar triangles on the same side of its diagonal.
        const auto& owners=pair.blocks;
        const unsigned a=owners[0]!=Invalid&&owners[3]!=Invalid?0u:1u;
        const auto b=a^3u;
        if (owners[a]==Invalid||owners[b]==Invalid) continue;
        const auto [material,axis,positive,plane,u0,u1,v0,v1]=key;
        (void)material;
        const unsigned uAxis=2u-axis;
        const auto corner=[&](float u,float v) {
            Corner c{};c[axis]=plane;c[uAxis]=u;c[1]=v;return c;
        };
        const auto ll=corner(u0,v0),lr=corner(u1,v0),ur=corner(u1,v1),ul=corner(u0,v1);
        OpaqueWall wall;
        wall.corners=positive?std::array{ll,lr,ur,ul}:std::array{ll,ul,ur,lr};
        wall.ownerBlocks={owners[a],owners[b]};
        proven.push_back({wall,(double(u1)-u0)*(double(v1)-v0)});
    }
    if (proven.empty()) return false;
    if (proven.size()>MaxWalls) {
        // Bounded result even on unusually dense assets; drop only optional
        // witnesses, never command geometry. Stable tie order is reproducible.
        std::stable_sort(proven.begin(),proven.end(),[](const auto& a,const auto& b){return a.area>b.area;});
        proven.resize(MaxWalls);
    }
    output.reserve(proven.size());
    for (const auto& candidate:proven) output.push_back(candidate.wall);
    return true;
}

} // namespace IsekaiVirtualGeometry
