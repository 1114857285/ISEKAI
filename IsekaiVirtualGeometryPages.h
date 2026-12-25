#pragma once

#include "IsekaiVirtualGeometryResidentCut.h"
#include <bit>

namespace IsekaiVirtualGeometry {

// Private Isekai asset format. No UE page data and no change to the GLB.
// A page can be read with only the small archive directory. All offsets of
// vertex/index arrays inside it are DWORD-aligned for D3D12 raw-buffer reads.
using GeometryDigest = std::array<std::uint8_t,32>;
struct PageVertex {
    Position position;
    std::array<float,3> normal{};
    std::array<float,4> tangent{};
    std::array<float,4> uv{}; // same packed UV0.xy / UV1.zw as CgltfMeshData
};
inline constexpr unsigned GeometryVertexWords=14, GeometryPageBytes=65536;
// Optional resident-side table. A page cannot contain this many legal blocks.
inline constexpr unsigned GeometryPageBlockIndexStride=320;
struct PageNode {
    Bounds bounds;
    double sourceError{};
    std::uint32_t material{},firstChild{},childCount{},firstBlock{},blockCount{},firstPage{},pageCount{};
};
struct PageEntry {
    std::uint64_t offset{};
    std::uint32_t bytes{},checksum{},firstBlock{},blockCount{};
};
struct GeometryDirectory {
    GeometryDigest source;
    std::vector<PageNode> nodes;
    std::vector<PageEntry> pages;
    std::vector<std::uint32_t> roots, children, blockOwner;
    std::uint32_t pinnedPages{}, materialCount{};
};
struct GeometryArchive {
    std::vector<std::uint8_t> directory;
    std::vector<std::vector<std::uint8_t>> pages;
};
struct GeometryBlockView {
    Bounds bounds;
    std::span<const std::uint8_t> vertices, microIndices;
    std::uint32_t node{},material{},vertexCount{},triangleCount{};
};
enum class GeometryPageError { None, InvalidInput, Limit, Unsupported, BadDirectory, StaleSource, BadPage };

namespace PageDetail {
inline constexpr std::uint32_t Magic=0x31475649u,PageMagic=0x31505649u,Version=1;
inline constexpr unsigned HeaderBytes=64, NodeBytes=52, EntryBytes=24, PageHeaderBytes=16, BlockHeaderBytes=36;
inline constexpr std::uint32_t MaxNodes=1u<<20,MaxBlocks=1u<<22,MaxDirectoryBytes=1u<<27;
inline constexpr unsigned MinBlockBytes=BlockHeaderBytes+3*GeometryVertexWords*4+4;
inline constexpr Limits BlockLimits{};

inline void U32(std::vector<std::uint8_t>& a,std::uint32_t value) {
    for (unsigned n=0;n<32;n+=8) a.push_back(static_cast<std::uint8_t>(value>>n));
}
inline void U64(std::vector<std::uint8_t>& a,std::uint64_t value) {
    U32(a,static_cast<std::uint32_t>(value)); U32(a,static_cast<std::uint32_t>(value>>32));
}
inline void Set32(std::span<std::uint8_t> a,std::size_t at,std::uint32_t value) noexcept {
    for (unsigned i=0;i<4;++i) a[at+i]=static_cast<std::uint8_t>(value>>(i*8));
}
inline std::uint32_t Read32(std::span<const std::uint8_t> a,std::size_t at) noexcept {
    return std::uint32_t(a[at]) | (std::uint32_t(a[at+1])<<8) | (std::uint32_t(a[at+2])<<16) | (std::uint32_t(a[at+3])<<24);
}
inline std::uint64_t Read64(std::span<const std::uint8_t> a,std::size_t at) noexcept {
    return Read32(a,at)|(std::uint64_t(Read32(a,at+4))<<32);
}
inline constexpr auto CrcTable=[] {
    std::array<std::uint32_t,256> table{};
    for (std::uint32_t i=0;i<table.size();++i) {
        std::uint32_t x=i;
        for (unsigned bit=0;bit<8;++bit) x=(x>>1)^((x&1u)?0xedb88320u:0u);
        table[i]=x;
    }
    return table;
}();
inline std::uint32_t Crc(std::span<const std::uint8_t> a) noexcept {
    auto crc=Invalid;
    for (auto v:a) crc=(crc>>8)^CrcTable[(crc^v)&0xffu];
    return ~crc;
}
inline void WritePosition(std::vector<std::uint8_t>& out,Position p) {
    for (auto f:{p.x,p.y,p.z}) U32(out,std::bit_cast<std::uint32_t>(f));
}
inline float ReadF(std::span<const std::uint8_t> a,std::size_t i) noexcept {
    return std::bit_cast<float>(Read32(a,i));
}
inline Position ReadPosition(std::span<const std::uint8_t> a,std::size_t i) noexcept {
    return {ReadF(a,i),ReadF(a,i+4),ReadF(a,i+8)};
}
inline void WriteBounds(std::vector<std::uint8_t>& out,const Bounds& b) {
    WritePosition(out,b.low); WritePosition(out,b.high);
}
inline Bounds ReadBounds(std::span<const std::uint8_t> a,std::size_t i) noexcept {
    return {ReadPosition(a,i),ReadPosition(a,i+12)};
}
inline bool Finite(Position p) noexcept { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
inline bool Contains(const Bounds& b,Position p) noexcept {
    return Finite(p)&&b.low.x<=p.x&&p.x<=b.high.x&&b.low.y<=p.y&&p.y<=b.high.y&&b.low.z<=p.z&&p.z<=b.high.z;
}
inline bool Encloses(const Bounds& a,const Bounds& b) noexcept { return Contains(a,b.low)&&Contains(a,b.high); }
inline auto Words(const PageVertex& v) noexcept {
    return std::array<float,GeometryVertexWords>{v.position.x,v.position.y,v.position.z,v.normal[0],v.normal[1],v.normal[2],
        v.tangent[0],v.tangent[1],v.tangent[2],v.tangent[3],v.uv[0],v.uv[1],v.uv[2],v.uv[3]};
}
inline constexpr std::size_t Align4(std::size_t v) noexcept { return (v+3u)&~std::size_t(3u); }
inline bool ValidDigest(const GeometryDigest& a) noexcept {
    return std::any_of(a.begin(),a.end(),[](auto b){return b!=0;});
}

// Parent surfaces need their own bounded hardware blocks. Reuse the same
// partitioner with a compact local input, not the complete source per parent.
inline bool EncodeNode(const LodNode& node,std::uint32_t id,std::span<const PageVertex> vertices,
    auto&& writeBlock)
{
    std::vector<std::uint32_t> sourceIds;
    sourceIds.reserve(node.surface.size()*3);
    for (const auto& f:node.surface) {
        if (f.material!=node.material) return false;
        sourceIds.insert(sourceIds.end(),f.vertices.begin(),f.vertices.end());
    }
    std::sort(sourceIds.begin(),sourceIds.end());
    sourceIds.erase(std::unique(sourceIds.begin(),sourceIds.end()),sourceIds.end());
    std::vector<Position> positions;
    positions.reserve(sourceIds.size());
    for (auto sourceId:sourceIds) {
        if (sourceId>=vertices.size() || !Contains(node.bounds,vertices[sourceId].position)) return false;
        for (const auto v:Words(vertices[sourceId])) if (!std::isfinite(v)) return false;
        positions.push_back(vertices[sourceId].position);
    }
    std::vector<Triangle> t=node.surface;
    for (auto& f:t) for (auto& v:f.vertices)
        v=static_cast<std::uint32_t>(std::lower_bound(sourceIds.begin(),sourceIds.end(),v)-sourceIds.begin());
    const auto encodeBlock=[&](const Leaf& block) {
        const auto nv=static_cast<std::uint32_t>(block.vertices.size()),nt=static_cast<std::uint32_t>(block.triangles.size());
        const auto size=Align4(BlockHeaderBytes+nv*GeometryVertexWords*4+nt*3);
        std::vector<std::uint8_t> data;
        data.reserve(size);
        U32(data,id); U32(data,node.material); U32(data,nv|(nt<<16)); WriteBounds(data,block.bounds);
        for (auto v:block.vertices) for (auto word:Words(vertices[sourceIds[v]])) U32(data,std::bit_cast<std::uint32_t>(word));
        for (const auto& tri:block.triangles) data.insert(data.end(),tri.begin(),tri.end());
        data.resize(size,0);
        return writeBlock(data);
    };
    if (positions.size()<=BlockLimits.vertices && t.size()<=BlockLimits.triangles) {
        // A cluster that's already within both budgets must not be split
        // again just because leaf compaction joined nearby islands.
        Leaf block;
        block.vertices.resize(positions.size());
        std::iota(block.vertices.begin(),block.vertices.end(),0u);
        for (const auto& pos:positions) block.bounds.Add(pos);
        for (const auto& f:t) {
            const auto [a,b,c]=f.vertices;
            if (Detail::ZeroArea(positions[a],positions[b],positions[c])) return false;
            block.triangles.push_back({static_cast<std::uint8_t>(a),static_cast<std::uint8_t>(b),static_cast<std::uint8_t>(c)});
        }
        return encodeBlock(block);
    }
    BuildResult local;
    if (BuildLeaves(positions,t,local,BlockLimits)!=Error::None) return false;
    for (const auto& block:local.leaves) if (!encodeBlock(block)) return false;
    return true;
}

// Use the first drawable node reached on each root branch as the resident
// fallback. Branches without a simplified parent may pin leaf geometry.
template<class Lookup>
bool PinOrder(std::span<const std::uint32_t> roots,std::size_t nodeCount,Lookup&& lookup,
    std::vector<std::uint32_t>& pinned,std::vector<std::uint32_t>& rest)
{
    std::vector<bool> seen(nodeCount);
    auto visit=[&](auto&& self,std::uint32_t id,bool covered,unsigned depth)->bool {
        if (id>=nodeCount || depth>64 || seen[id]) return false;
        seen[id]=true;
        const auto [draw,children]=lookup(id);
        if (children.empty() && !draw) return false;
        if (draw) (covered?rest:pinned).push_back(id);
        for (const auto c:children)
            if (c>=id || !self(self,c,covered||draw,depth+1)) return false;
        return true;
    };
    for (const auto root:roots) if (!visit(visit,root,false,0)) return false;
    return !pinned.empty()&&std::all_of(seen.begin(),seen.end(),[](bool s){return s;});
}
}

inline GeometryPageError BuildGeometryArchive(const LodHierarchy& h,std::span<const PageVertex> v,
    const GeometryDigest& source,std::uint32_t materials,GeometryArchive& output)
{
    using namespace PageDetail;
    output={};
    if (v.empty()||h.nodes.empty()||h.roots.empty()||!materials||!ValidDigest(source)) return GeometryPageError::InvalidInput;
    if (h.nodes.size()>MaxNodes || h.roots.size()>h.nodes.size()) return GeometryPageError::Limit;
    std::vector<std::uint32_t> pin,rest;
    if (!PinOrder(h.roots,h.nodes.size(),[&](auto id){const auto& n=h.nodes[id];return std::pair{!n.surface.empty(),std::span(n.children)};},pin,rest))
        return GeometryPageError::InvalidInput;
    GeometryArchive a;
    std::vector<PageNode> nodes;
    nodes.reserve(h.nodes.size());
    std::uint32_t childBase=0;
    for (const auto& n:h.nodes) {
        if (n.material>=materials || n.children.size()>32 || !std::isfinite(n.sourceError) || n.sourceError<0 ||
            !Encloses(n.bounds,n.bounds) || n.surface.size()>=Invalid/3) return GeometryPageError::InvalidInput;
        for (const auto id:n.children) {
            const auto& child=h.nodes[id];
            if (child.material!=n.material || child.sourceError>n.sourceError || !Encloses(n.bounds,child.bounds))
                return GeometryPageError::InvalidInput;
        }
        const auto count=static_cast<std::uint32_t>(n.children.size());
        nodes.push_back({n.bounds,n.sourceError,n.material,childBase,count,0,0,0,0});
        childBase+=count;
    }
    std::vector<PageEntry> entries;
    std::vector<std::uint8_t> page;
    std::uint32_t totalBlocks=0, firstBlock=0;
    const auto closePage=[&] {
        if (page.empty()) return;
        Set32(page,12,totalBlocks-firstBlock);
        entries.push_back({0,static_cast<std::uint32_t>(page.size()),Crc(page),firstBlock,totalBlocks-firstBlock});
        a.pages.push_back(std::move(page));
        page={};
    };
    const auto encode=[&](const std::vector<std::uint32_t>& ids) {
        for (const auto id:ids) {
            auto& node=nodes[id];
            node.firstBlock=totalBlocks;
            if (!EncodeNode(h.nodes[id],id,v,[&](std::span<const std::uint8_t> block){
                if (totalBlocks==MaxBlocks) return false;
                if (page.size()+block.size()>GeometryPageBytes) closePage();
                if (page.empty()) {
                    firstBlock=totalBlocks;
                    U32(page,PageMagic); U32(page,static_cast<std::uint32_t>(entries.size())); U32(page,firstBlock); U32(page,0);
                }
                page.insert(page.end(),block.begin(),block.end());
                ++totalBlocks;
                return true;
            })) return false;
            node.blockCount=totalBlocks-node.firstBlock;
            if (!node.blockCount) return false;
        }
        closePage();
        return true;
    };
    if (!encode(pin)) return GeometryPageError::InvalidInput;
    const auto pinned=static_cast<std::uint32_t>(entries.size());
    if (!encode(rest)) return GeometryPageError::InvalidInput;
    const auto directoryBytes=HeaderBytes+h.nodes.size()*(NodeBytes+4)+entries.size()*EntryBytes;
    if (directoryBytes>MaxDirectoryBytes) return GeometryPageError::Limit;
    auto& d=a.directory;
    d.reserve(directoryBytes);
    U32(d,Magic); U32(d,Version); U32(d,static_cast<std::uint32_t>(directoryBytes)); U32(d,0);
    U32(d,static_cast<std::uint32_t>(nodes.size()));U32(d,static_cast<std::uint32_t>(h.roots.size()));
    U32(d,static_cast<std::uint32_t>(entries.size()));U32(d,pinned);
    d.insert(d.end(),source.begin(),source.end());
    for (const auto& n:nodes) {
        U32(d,n.material); U32(d,n.firstChild); U32(d,n.childCount); U32(d,n.firstBlock); U32(d,n.blockCount);
        WriteBounds(d,n.bounds); U64(d,std::bit_cast<std::uint64_t>(n.sourceError));
    }
    for (auto r:h.roots) U32(d,r);
    for (const auto& n:h.nodes) for (const auto c:n.children) U32(d,c);
    std::uint64_t offset=directoryBytes;
    for (const auto& e:entries) {
        U64(d,offset); U32(d,e.bytes); U32(d,e.checksum); U32(d,e.firstBlock); U32(d,e.blockCount);
        offset+=e.bytes;
    }
    Set32(d,12,Crc(std::span(d).subspan(16)));
    output=std::move(a);
    return GeometryPageError::None;
}

// Read only this fixed header first; use the validated result to range-read
// the directory. fileBytes is the actual backing file length, not header data.
inline GeometryPageError GeometryDirectorySize(std::span<const std::uint8_t> header,std::uint64_t fileBytes,
    std::uint32_t& bytes) noexcept
{
    using namespace PageDetail;
    bytes=0;
    if (header.size()<HeaderBytes || fileBytes<HeaderBytes || Read32(header,0)!=Magic) return GeometryPageError::BadDirectory;
    if (Read32(header,4)!=Version) return GeometryPageError::Unsupported;
    const auto nodes=Read32(header,16),roots=Read32(header,20),pages=Read32(header,24),pinned=Read32(header,28);
    if (!nodes||nodes>MaxNodes||!roots||roots>nodes||!pages||pages>MaxBlocks||!pinned||pinned>pages)
        return GeometryPageError::BadDirectory;
    const auto size=HeaderBytes+std::uint64_t(nodes)*(NodeBytes+4)+std::uint64_t(pages)*EntryBytes;
    if (size>MaxDirectoryBytes||size!=Read32(header,8)||size>fileBytes ||
        fileBytes-size<std::uint64_t(pages)*(PageHeaderBytes+MinBlockBytes) ||
        fileBytes-size>std::uint64_t(pages)*GeometryPageBytes) return GeometryPageError::BadDirectory;
    bytes=static_cast<std::uint32_t>(size);
    return GeometryPageError::None;
}

inline GeometryPageError ReadGeometryDirectory(std::span<const std::uint8_t> bytes,std::uint64_t fileBytes,
    const GeometryDigest& expected,std::uint32_t materials,GeometryDirectory& output)
{
    using namespace PageDetail;
    output={};
    std::uint32_t size=0;
    if (const auto e=GeometryDirectorySize(bytes,fileBytes,size);e!=GeometryPageError::None) return e;
    if (!materials||bytes.size()!=size||Read32(bytes,12)!=Crc(bytes.subspan(16))) return GeometryPageError::BadDirectory;
    if (!ValidDigest(expected)||!std::equal(expected.begin(),expected.end(),bytes.begin()+32)) return GeometryPageError::StaleSource;
    GeometryDirectory d{};
    d.source=expected; d.materialCount=materials; d.pinnedPages=Read32(bytes,28);
    const auto nn=Read32(bytes,16),nr=Read32(bytes,20),np=Read32(bytes,24);
    std::size_t p=HeaderBytes;
    std::uint32_t nextChild=0;
    for (std::uint32_t i=0;i<nn;++i,p+=NodeBytes) {
        PageNode n{ReadBounds(bytes,p+20),std::bit_cast<double>(Read64(bytes,p+44)),Read32(bytes,p),Read32(bytes,p+4),
            Read32(bytes,p+8),Read32(bytes,p+12),Read32(bytes,p+16),0,0};
        if (n.material>=materials||n.childCount>32||n.firstChild!=nextChild||n.childCount>nn-nr-nextChild||
            (n.blockCount==0&&n.firstBlock!=0)||n.firstBlock>MaxBlocks||n.blockCount>MaxBlocks-n.firstBlock||
            !std::isfinite(n.sourceError)||n.sourceError<0||!Encloses(n.bounds,n.bounds)) return GeometryPageError::BadDirectory;
        nextChild+=n.childCount;
        d.nodes.push_back(n);
    }
    if (nextChild!=nn-nr) return GeometryPageError::BadDirectory;
    for (std::uint32_t i=0;i<nr;++i,p+=4) d.roots.push_back(Read32(bytes,p));
    for (std::uint32_t i=0;i<nextChild;++i,p+=4) d.children.push_back(Read32(bytes,p));
    std::uint64_t offset=size;
    std::uint32_t blockCount=0;
    for (std::uint32_t i=0;i<np;++i,p+=EntryBytes) {
        PageEntry e{Read64(bytes,p),Read32(bytes,p+8),Read32(bytes,p+12),Read32(bytes,p+16),Read32(bytes,p+20)};
        if (e.offset!=offset||e.bytes<PageHeaderBytes+MinBlockBytes||e.bytes>GeometryPageBytes||e.bytes%4||
            e.bytes>fileBytes-offset||e.firstBlock!=blockCount||!e.blockCount||e.blockCount>MaxBlocks-blockCount||
            e.blockCount>(e.bytes-PageHeaderBytes)/MinBlockBytes) return GeometryPageError::BadDirectory;
        blockCount+=e.blockCount;
        offset+=e.bytes;
        d.pages.push_back(e);
    }
    if (offset!=fileBytes||p!=bytes.size()) return GeometryPageError::BadDirectory;
    std::vector<std::uint32_t> pin,rest;
    const auto children=[&](const PageNode& n){return std::span(d.children).subspan(n.firstChild,n.childCount);};
    if (!PinOrder(d.roots,nn,[&](auto id){const auto& n=d.nodes[id];return std::pair{n.blockCount!=0,children(n)};},pin,rest))
        return GeometryPageError::BadDirectory;
    for (const auto& n:d.nodes) for (const auto c:children(n)) {
        const auto& child=d.nodes[c];
        if (child.material!=n.material||child.sourceError>n.sourceError||!Encloses(n.bounds,child.bounds))
            return GeometryPageError::BadDirectory;
    }
    // Verify exclusive ownership and derive page spans without touching any
    // payload. A node may need multiple pages before it can replace children.
    std::uint32_t nextBlock=0,page=0;
    d.blockOwner.reserve(blockCount);
    const auto assign=[&](const std::vector<std::uint32_t>& ids) {
        for (const auto id:ids) {
            auto& n=d.nodes[id];
            if (n.firstBlock!=nextBlock||n.blockCount>blockCount-nextBlock) return false;
            while (std::uint64_t(d.pages[page].firstBlock)+d.pages[page].blockCount<=nextBlock) ++page;
            n.firstPage=page;
            nextBlock+=n.blockCount;
            while (std::uint64_t(d.pages[page].firstBlock)+d.pages[page].blockCount<nextBlock) ++page;
            n.pageCount=page-n.firstPage+1;
            d.blockOwner.insert(d.blockOwner.end(),n.blockCount,id);
        }
        return true;
    };
    if (!assign(pin)||page+1!=d.pinnedPages || nextBlock!=d.pages[page].firstBlock+d.pages[page].blockCount ||
        !assign(rest)||nextBlock!=blockCount) return GeometryPageError::BadDirectory;
    output=std::move(d);
    return GeometryPageError::None;
}

inline PageVertex DecodePageVertex(std::span<const std::uint8_t,GeometryVertexWords*4> v) noexcept {
    using namespace PageDetail;
    return {ReadPosition(v,0),{ReadF(v,12),ReadF(v,16),ReadF(v,20)},
        {ReadF(v,24),ReadF(v,28),ReadF(v,32),ReadF(v,36)},{ReadF(v,40),ReadF(v,44),ReadF(v,48),ReadF(v,52)}};
}

inline GeometryPageError ReadGeometryPage(const GeometryDirectory& d,std::uint32_t page,
    std::span<const std::uint8_t> bytes,std::vector<GeometryBlockView>& output)
{
    using namespace PageDetail;
    output.clear();
    if (page>=d.pages.size()) return GeometryPageError::BadPage;
    const auto& e=d.pages[page];
    if (bytes.size()!=e.bytes||bytes.size()<PageHeaderBytes||e.firstBlock>d.blockOwner.size()||
        e.blockCount>d.blockOwner.size()-e.firstBlock||!e.blockCount||Crc(bytes)!=e.checksum||
        Read32(bytes,0)!=PageMagic||Read32(bytes,4)!=page||Read32(bytes,8)!=e.firstBlock||Read32(bytes,12)!=e.blockCount)
        return GeometryPageError::BadPage;
    std::vector<GeometryBlockView> blocks;
    blocks.reserve(e.blockCount);
    std::size_t offset=PageHeaderBytes;
    for (std::uint32_t i=0;i<e.blockCount;++i) {
        if (bytes.size()-offset<BlockHeaderBytes) return GeometryPageError::BadPage;
        const auto b=bytes.subspan(offset);
        const auto node=Read32(b,0),material=Read32(b,4),packed=Read32(b,8),nv=packed&0xffffu,nt=packed>>16;
        if (node>=d.nodes.size()||node!=d.blockOwner[e.firstBlock+i]||material!=d.nodes[node].material||
            nv<3||nv>BlockLimits.vertices||!nt||nt>BlockLimits.triangles) return GeometryPageError::BadPage;
        const auto bounds=ReadBounds(b,12);
        const auto indexOffset=BlockHeaderBytes+nv*GeometryVertexWords*4;
        const std::size_t len=indexOffset+nt*3u,end=Align4(len);
        if (b.size()<end||!Encloses(d.nodes[node].bounds,bounds)||
            std::any_of(b.begin()+len,b.begin()+end,[](auto v){return v!=0;})) return GeometryPageError::BadPage;
        const GeometryBlockView view{bounds,b.subspan(BlockHeaderBytes,nv*GeometryVertexWords*4),b.subspan(indexOffset,nt*3),node,material,nv,nt};
        Bounds realBounds;
        std::array<Position,BlockLimits.vertices> positions{};
        for (std::uint32_t v=0;v<nv;++v) {
            const auto source=view.vertices.subspan(v*GeometryVertexWords*4,GeometryVertexWords*4);
            const auto vertex=DecodePageVertex(std::span<const std::uint8_t,GeometryVertexWords*4>(source));
            for (auto f:Words(vertex)) if (!std::isfinite(f)) return GeometryPageError::BadPage;
            positions[v]=vertex.position;
            realBounds.Add(vertex.position);
        }
        if (!Encloses(bounds,realBounds)||!Encloses(realBounds,bounds)) return GeometryPageError::BadPage;
        std::uint64_t used=0;
        for (std::uint32_t t=0;t<nt;++t) {
            const auto a=view.microIndices[t*3],b0=view.microIndices[t*3+1],c=view.microIndices[t*3+2];
            if (a>=nv||b0>=nv||c>=nv||Detail::ZeroArea(positions[a],positions[b0],positions[c])) return GeometryPageError::BadPage;
            used|=(std::uint64_t(1)<<a)|(std::uint64_t(1)<<b0)|(std::uint64_t(1)<<c);
        }
        if (std::popcount(used)!=static_cast<int>(nv)) return GeometryPageError::BadPage;
        blocks.push_back(view);
        offset+=end;
    }
    if (offset!=bytes.size()) return GeometryPageError::BadPage;
    output=std::move(blocks);
    return GeometryPageError::None;
}

struct GeometryPageCut {
    std::vector<std::uint32_t> drawNodes, requestPages;
    std::uint32_t coarseFallbacks{};
    bool complete{};
};

template<class WantsDetail,class PageResident>
GeometryPageCut SelectGeometryPageCut(const GeometryDirectory& d,WantsDetail&& detail,PageResident&& resident)
{
    auto cut=ResidentDetail::Select(std::span(d.nodes),d.roots,detail,[&](auto id) {
        const auto& n=d.nodes[id];
        for (std::uint32_t i=0;i<n.pageCount;++i) if (!resident(n.firstPage+i)) return false;
        return n.pageCount!=0;
    },[](const PageNode& n){return n.blockCount!=0;},[&](const PageNode& n){return std::span(d.children).subspan(n.firstChild,n.childCount);});
    GeometryPageCut result;
    result.drawNodes=std::move(cut.draw);
    result.coarseFallbacks=cut.coarseFallbacks;
    result.complete=cut.complete;
    for (const auto id:cut.request) {
        const auto& n=d.nodes[id];
        for (std::uint32_t i=0;i<n.pageCount;++i) if (!resident(n.firstPage+i)) result.requestPages.push_back(n.firstPage+i);
    }
    auto& out=result.requestPages;
    std::sort(out.begin(),out.end());
    out.erase(std::unique(out.begin(),out.end()),out.end());
    return result;
}
}
