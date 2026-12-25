#include "../../IsekaiVirtualGeometryClusterBuilder.h"
#include "../../IsekaiVirtualGeometryHierarchy.h"
#include "../../IsekaiVirtualGeometryResidentCut.h"
#include "../../IsekaiVirtualGeometryPages.h"
#include "../../IsekaiVirtualGeometryCook.h"
#include "../../IsekaiVirtualGeometryFile.h"
#include "../../IsekaiVirtualGeometryResidency.h"
#include "../../IsekaiVirtualGeometryVisibility.h"
#include "../../IsekaiVirtualGeometryIndirectLayout.h"
#include "../../IsekaiVirtualGeometryOpaqueWalls.h"
#include "../../IsekaiVirtualGeometryOpaqueWallProjection.h"
#include "../../IsekaiVirtualGeometryReceiverFootprint.h"
#include "../../StaticWorldGpuBatchLayout.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <DirectXMath.h>
#include <sstream>
#pragma comment(lib,"bcrypt.lib")

#include "../../Res/cgltf.h"

namespace V = IsekaiVirtualGeometry;
namespace {
void Require(bool test, const char* reason) { if (!test) throw std::runtime_error(reason); }

void StaticInstanceLayoutFixture() {
    using namespace StaticWorldGpuBatch;
    Item items[5]{};
    items[2].batch=items[3].batch=items[4].batch=1;
    Bin bins[2]{{0,2,36},{2,3,24}};
    Require(Validate(items,5,bins,2),"complete immutable instance bins rejected");
    bins[1].first=1;
    Require(!Validate(items,5,bins,2),"overlapping output ranges admitted");
    bins[1].first=2; bins[1].capacity=2;
    Require(!Validate(items,5,bins,2),"partial instance output capacity admitted");
    bins[1].capacity=3; items[3].batch=0;
    Require(!Validate(items,5,bins,2),"incorrect bin ownership admitted");
    items[3].batch=1; bins[0].indexCount=0;
    Require(!Validate(items,5,bins,2),"empty source indexed geometry admitted");
    std::puts("ISEKAI_STATIC_INSTANCE_LAYOUT valid=1 overlapRejected=1 underCapacityRejected=1 wrongBinRejected=1");
}

struct FileHandle {
    HANDLE handle;
    ~FileHandle(){ if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

std::filesystem::path TestOutputDirectory() {
    wchar_t module[32768]{};
    const auto chars=GetModuleFileNameW(nullptr,module,static_cast<DWORD>(std::size(module)));
    Require(chars>0 && chars<std::size(module),"test executable path unavailable");
    const auto dir=std::filesystem::path(module).parent_path();
    const auto test=dir.parent_path(),temp=test.parent_path(),work=temp.parent_path();
    Require(dir.is_absolute() && dir.root_name().native().size()==2 &&
        _wcsicmp(dir.root_name().c_str(),L"C:")!=0 && dir.filename().native().starts_with(L"geometry-clusters-") &&
        test.filename()==L"test" && temp.filename()==L"temp" && work.filename()==L".codex-work",
        "run the geometry checks from the project test wrapper outside C:");
    for (auto p=dir;;) {
        const auto attr=GetFileAttributesW(p.c_str());
        Require(attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT),
            "archive output directory contains a reparse point");
        const auto parent=p.parent_path();
        if (p==parent) break;
        p=parent;
    }
    return dir;
}

bool Contains(const V::Bounds& b,V::Position p)
{
    return p.x>=b.low.x && p.x<=b.high.x && p.y>=b.low.y && p.y<=b.high.y && p.z>=b.low.z && p.z<=b.high.z;
}
std::size_t CheckLeaves(std::span<const V::Position> pos,std::span<const V::Triangle> tris,
    const V::BuildResult& result,V::Limits limits)
{
    Require(result.sourceToLeaf.size()==tris.size(),"source-leaf reverse mapping length");
    std::vector<bool> seen(tris.size());
    std::size_t verts=0, count=0;
    for (std::size_t i=0;i<result.leaves.size();++i) {
        const auto& leaf=result.leaves[i];
        Require(!leaf.triangles.empty() && leaf.triangles.size()==leaf.sourceTriangles.size() &&
            leaf.triangles.size()<=limits.triangles && leaf.vertices.size()<=limits.vertices,"leaf size");
        for (auto v:leaf.vertices) Require(v<pos.size() && Contains(leaf.bounds,pos[v]),"vertex outside leaf");
        for (std::size_t k=0;k<leaf.triangles.size();++k) {
            const auto t=leaf.sourceTriangles[k];
            Require(t<tris.size() && !seen[t] && result.sourceToLeaf[t]==i && tris[t].material==leaf.material,"coverage or material");
            for (std::size_t j=0;j<3;++j) {
                const auto slot=leaf.triangles[k][j];
                Require(slot<leaf.vertices.size() && leaf.vertices[slot]==tris[t].vertices[j],"triangle orientation or vertex seam changed");
            }
            seen[t]=true;
            ++count;
        }
        verts+=leaf.vertices.size();
    }
    Require(count==tris.size() && std::all_of(seen.begin(),seen.end(),[](bool b){return b;}),"incomplete triangles");
    return verts;
}
void CheckDeterministic(const V::BuildResult& a, const V::BuildResult& b) {
    Require(a.sourceToLeaf==b.sourceToLeaf && a.leaves.size()==b.leaves.size(),"non-deterministic partition");
    for (std::size_t i=0;i<a.leaves.size();++i)
        Require(a.leaves[i].vertices==b.leaves[i].vertices && a.leaves[i].triangles==b.leaves[i].triangles,
            "non-deterministic leaf contents");
}
using EdgeUse=std::map<std::pair<std::uint32_t,std::uint32_t>,std::array<unsigned,2>>;
void AddToEdges(EdgeUse& set,const V::Triangle& t) {
    for (std::size_t i=0;i<3;++i) {
        const auto a=t.vertices[i], b=t.vertices[(i+1)%3];
        ++set[{std::min(a,b),std::max(a,b)}][a<b?0:1];
    }
}
void KeepBoundaries(EdgeUse& set) {
    std::erase_if(set,[](const auto& e){return e.second==std::array<unsigned,2>{1,1};});
}
void Cut(const V::LodHierarchy& h,std::uint32_t id,std::vector<V::Triangle>& surface,unsigned mode) {
    const auto& node=h.nodes.at(id);
    if (!node.surface.empty() && (node.children.empty() || mode==0 || (mode==1 && id%3==0))) {
        surface.insert(surface.end(),node.surface.begin(),node.surface.end());
        return;
    }
    Require(!node.children.empty(),"empty leaf in cut");
    for (const auto child:node.children) {
        Require(child<id,"hierarchy is not bottom-up");
        Cut(h,child,surface,mode);
    }
}
std::size_t CheckLod(std::span<const V::Position> pos,std::span<const V::Triangle> source,
    const V::LodHierarchy& h)
{
    Require(!h.roots.empty() && h.leafCount>0,"no LOD roots");
    for (std::uint32_t i=0;i<h.nodes.size();++i) {
        const auto& node=h.nodes[i];
        Require(std::isfinite(node.sourceError) && node.sourceError>=0.,"nonconservative error field");
        std::vector<V::Triangle> children;
        for (const auto child:node.children) {
            Require(child<i && h.nodes[child].sourceError<=node.sourceError,"child/error ordering");
            Require(h.nodes[child].material==node.material && Contains(node.bounds,h.nodes[child].bounds.high)
                && Contains(node.bounds,h.nodes[child].bounds.low),"parent bounds or material drift");
            if (!node.surface.empty()) Cut(h,child,children,0);
        }
        if (!children.empty()) {
            Require(node.surface.size()<children.size(),"parent did not simplify");
            EdgeUse before,after;
            for (const auto& t:children) AddToEdges(before,t);
            for (const auto& t:node.surface) AddToEdges(after,t);
            KeepBoundaries(before);
            KeepBoundaries(after);
            Require(before==after,"an atomic LOD replacement changed its oriented seam topology");
        }
        for (const auto& triangle:node.surface) {
            Require(triangle.material==node.material,"mixed material cluster group");
            for (const auto id:triangle.vertices)
                Require(id<pos.size() && Contains(node.bounds,pos[id]),"invalid simplified index or bound");
            Require(!V::Detail::ZeroArea(pos[triangle.vertices[0]],pos[triangle.vertices[1]],pos[triangle.vertices[2]]),
                "zero-area triangle generated");
        }
    }
    EdgeUse original;
    for (const auto& t:source) AddToEdges(original,t);
    KeepBoundaries(original);
    std::size_t coarse=0;
    for (const unsigned mode:{0u,1u,2u}) {
        std::vector<V::Triangle> triangles;
        for (const auto root:h.roots) Cut(h,root,triangles,mode);
        EdgeUse seams;
        for (const auto& t:triangles) AddToEdges(seams,t);
        KeepBoundaries(seams);
        Require(seams==original,"mixed/fine/coarse cut changed the original open boundary");
        if (mode==0) coarse=triangles.size();
        if (mode==2) Require(triangles.size()==source.size(),"full-detail cut lost faces");
    }
    return coarse;
}
void CompareLod(const V::LodHierarchy& a,const V::LodHierarchy& b) {
    Require(a.nodes.size()==b.nodes.size() && a.roots==b.roots,"non-deterministic hierarchy grouping");
    for (std::size_t i=0;i<a.nodes.size();++i) {
        const auto& p=a.nodes[i];
        const auto& q=b.nodes[i];
        Require(p.children==q.children && p.sourceError==q.sourceError && p.surface.size()==q.surface.size(),
            "non-deterministic hierarchy error or counts");
        for (std::size_t j=0;j<p.surface.size();++j)
            Require(p.surface[j].vertices==q.surface[j].vertices && p.surface[j].material==q.surface[j].material,
                "non-deterministic parent surface");
    }
}

using CornerBits=std::array<std::uint32_t,V::GeometryVertexWords>;
using FaceBits=std::array<CornerBits,3>;
CornerBits VertexBits(const V::PageVertex& v)
{
    const std::array fields{v.position.x,v.position.y,v.position.z,v.normal[0],v.normal[1],v.normal[2],
        v.tangent[0],v.tangent[1],v.tangent[2],v.tangent[3],v.uv[0],v.uv[1],v.uv[2],v.uv[3]};
    static_assert(fields.size()==V::GeometryVertexWords);
    return std::bit_cast<CornerBits>(fields);
}

void VerifyVisibility(const V::GeometryDirectory& d,std::span<const V::Bounds> blockBounds={}) {
    using namespace V::VisibilityLayout;
    std::vector<std::uint32_t> words,second;
    Require(V::PackVisibilityGeometry(d,words)&&V::PackVisibilityGeometry(d,second)&&words==second,"visibility schedule is not deterministic");
    const auto nn=words[0],np=words[1],nr=words[2],nl=words[3],children=words[4],roots=words[5],levels=words[6],order=words[7];
    const auto layout=V::MakeVisibilityResultLayout(nn,np,true),denseLayout=V::MakeVisibilityResultLayout(nn,np,false);
    Require(layout.requestOffset==4ull*(1+nn)&&layout.maskBytes==4ull*((np+31u)/32u)&&
        layout.selectedPageOffset==denseLayout.stride&&layout.stride==layout.selectedPageOffset+layout.maskBytes&&
        denseLayout.selectedPageOffset==0,"sparse page work aliases requests or bleeds into the next instance");
    Require(nn==d.nodes.size()&&np==d.pages.size()&&nr==d.roots.size()&&nl>0&&nl<=MaxLevels&&
        children==HeaderWords+nn*NodeWords&&words[levels+nl]==nn&&order+nn==words.size(),"visibility GPU header layout mismatch");
    std::vector<std::uint32_t> actualLevel(nn,V::Invalid);
    for (unsigned level=0;level<nl;++level) for (auto j=words[levels+level];j<words[levels+level+1];++j) {
        const auto i=words[order+j];
        Require(i<nn&&actualLevel[i]==V::Invalid,"node omitted or duplicated from level schedule");
        actualLevel[i]=level;
        const auto n=HeaderWords+i*NodeWords;
        const auto& ref=d.nodes[i];
        Require(words[n+8]==ref.firstChild&&words[n+9]==ref.childCount&&words[n+10]==ref.firstPage&&words[n+11]==ref.pageCount&&
            double(std::bit_cast<float>(words[n+3]))>=ref.sourceError,"lost GPU node inputs or rounded error down");
        for (std::uint32_t k=0;k<ref.childCount;++k) {
            const auto c=words[children+ref.firstChild+k];
            Require(c<nn&&actualLevel[c]<level&&words[HeaderWords+c*NodeWords+7]==i,"child must precede parent with reciprocal link");
        }
    }
    for (std::uint32_t i=0;i<nr;++i)
        Require(words[roots+i]==d.roots[i]&&words[HeaderWords+d.roots[i]*NodeWords+7]==V::Invalid,"unexpected GPU root");

    const auto queue=V::MakeVisibilityResultLayout(nn,np,true,true);
    Require(queue.nodeQueueOffset==denseLayout.stride&&queue.selectedPageOffset==0&&
        queue.stride==queue.nodeQueueOffset+16+4ull*nn,"node queue aliases the streaming feedback or dispatch arguments");
    Require(V::PackVisibilityGeometry(d,second,true)&&second.size()==words.size()+2ull*nn+d.blockOwner.size()&&
        std::equal(words.begin(),words.end(),second.begin()),"indexed node schedule changed the selector inputs");
    const std::size_t indexBase=words.size(),locations=indexBase+2ull*nn;
    std::vector<bool> indexed(d.blockOwner.size());
    for (std::uint32_t i=0;i<nn;++i) {
        const auto first=second[indexBase+2*i],count=second[indexBase+2*i+1];
        Require(first==d.nodes[i].firstBlock&&count==d.nodes[i].blockCount,"wrong block range for emitted node");
        for (std::uint32_t b=first;b<first+count;++b) {
            Require(b<indexed.size()&&!indexed[b]&&d.blockOwner[b]==i,"duplicated or foreign node block");
            const auto packed=second[locations+b],page=packed>>9,ordinal=packed&511u;
            Require(page<np&&ordinal<d.pages[page].blockCount&&d.pages[page].firstBlock+ordinal==b,
                "GPU block lookup reached another page or ordinal");
            indexed[b]=true;
        }
    }
    Require(std::all_of(indexed.begin(),indexed.end(),[](bool seen){return seen;}),"command index dropped a block");
    std::printf("ISEKAI_IVG_INDEXED_NODE_WORK nodes=%u pages=%u blocks=%zu\n",nn,np,indexed.size());

    // Even an all-resident snapshot must keep the selector if pages can be
    // evicted or a drawable parent can replace its descendants. An empty
    // archive may not enter the direct block lane.
    static_assert(V::CanUseFlatResidentLeaf(true,3,3,3));
    static_assert(!V::CanUseFlatResidentLeaf(true,2,3,3)&&!V::CanUseFlatResidentLeaf(true,3,2,3));
    static_assert(!V::CanUseFlatResidentLeaf(false,3,3,3)&&!V::CanUseFlatResidentLeaf(true,0,0,0));
    const auto drawableParents=std::count_if(d.nodes.begin(),d.nodes.end(),[](const auto& n){return n.childCount&&n.blockCount;});
    const bool leafOnly=drawableParents==0;
    if (!leafOnly) {
        Require(!V::CanUseFlatResidentLeaf(leafOnly,np,np,np),"flat lane admitted a real coarse cut when every page is pinned");
        std::printf("ISEKAI_IVG_FLAT_RESIDENT_LEAF_COARSE_REJECTED drawableParents=%zu\n",static_cast<std::size_t>(drawableParents));
    }
    const bool flatEligible=V::CanUseFlatResidentLeaf(leafOnly,np,d.pinnedPages,np);
    Require(blockBounds.empty()||blockBounds.size()==indexed.size(),"flat verification lacks verified block bounds");
    const bool testFlat=flatEligible&&!blockBounds.empty();

    for (std::uint32_t i=0;i<nn;++i) if (d.nodes[i].childCount) {
        // A stale directory claiming smaller parent bounds must not reach the
        // shader; an early parent reject would otherwise hide a live child.
        auto unsafe=d;
        unsafe.nodes[i].bounds={{-1.e9f,-1.e9f,-1.e9f},{-1.e9f,-1.e9f,-1.e9f}};
        std::vector<std::uint32_t> rejected;
        Require(!V::PackVisibilityGeometry(unsafe,rejected),"visibility accepted a parent outside its child bounds");
        break;
    }

    // Evaluate the packed level schedule independently of the existing
    // recursive directory oracle. Only the latter traverses the IVG tree.
    const V::VisibilityView centre{{1.4f,0,0,0},{0,1.7f,0,0},{0,0,0.01f,5.f},{1280,720,0.9f,0.0001f}};
    const auto laneTest=[&](const V::VisibilityView& view,const auto& resident) {
        const auto detail=[&](const auto& node) {
            auto e=node.sourceError>std::numeric_limits<float>::max()?INFINITY:static_cast<float>(node.sourceError);
            if (double(e)<node.sourceError) e=std::nextafter(e,INFINITY);
            return V::ProjectedVisibilityError(view,node.bounds,e)>view.viewport[2];
        };
        const auto oracle=V::SelectGeometryPageCut(d,[&](auto,const auto& n){return detail(n);},resident);
        std::vector<std::uint32_t> flags(nn);
        for (auto j=0u;j<nn;++j) {
            const auto i=words[order+j],at=HeaderWords+i*NodeWords;
            const auto first=words[at+8],nc=words[at+9],firstPage=words[at+10],pc=words[at+11];
            bool own=pc!=0,descendants=nc!=0;
            for (unsigned k=0;own&&k<pc;++k) own=resident(firstPage+k);
            for (unsigned k=0;descendants&&k<nc;++k) descendants=(flags[words[children+first+k]]&(Self|Split))!=0;
            flags[i]=own&&(!nc||!detail(d.nodes[i])||!descendants)?Self:descendants?Split:0;
        }
        bool complete=true;
        for (auto i=0u;i<nr;++i) complete&=(flags[words[roots+i]]&(Self|Split))!=0;
        std::vector<std::uint32_t> draw;
        for (auto j=nn;j-->0;) {
            const auto i=words[order+j],parent=words[HeaderWords+i*NodeWords+7];
            if (parent==V::Invalid?complete:(flags[parent]&(Admitted|Split))==(Admitted|Split)) {
                flags[i]|=Admitted;
                if (flags[i]&Self) draw.push_back(i);
            }
        }
        auto expected=oracle.drawNodes;
        std::sort(draw.begin(),draw.end());std::sort(expected.begin(),expected.end());
        Require(complete==oracle.complete&&draw==expected,"GPU scheduling model diverged from CPU complete cut");
        std::vector<std::uint32_t> pageMask(layout.maskBytes/4);
        const auto markPages=[&](std::uint32_t first,std::uint32_t count) {
            for (auto p=first;p<first+count;) {
                const auto span=std::min(32u-(p&31u),first+count-p);
                pageMask[p/32]|=(0xffffffffu>>(32u-span))<<(p&31u);
                p+=span;
            }
        };
        // Sparse order and overlapping node ranges must match the independent
        // physical block-owner oracle, including the missing-page ancestor cut.
        for (const auto i:draw) markPages(words[HeaderWords+i*NodeWords+10],words[HeaderWords+i*NodeWords+11]);
        for (std::uint32_t p=0;p<np;++p) {
            const auto selected=(pageMask[p/32]&(1u<<(p&31u)))!=0;
            const auto& page=d.pages[p];
            bool hasSelectedBlock=false;
            for (auto i=page.firstBlock;i<page.firstBlock+page.blockCount;++i)
                hasSelectedBlock|=std::binary_search(expected.begin(),expected.end(),d.blockOwner[i]);
            Require(selected==hasSelectedBlock&&(!selected||resident(p)),"selected-page bitmap differs from emitted block ownership");
        }
    };
    const auto all=[](auto){return true;};
    laneTest(centre,all);
    laneTest(centre,[&](auto p){return p<d.pinnedPages;});
    laneTest(centre,[](auto){return false;});
    laneTest(centre,[&](auto p){return p<d.pinnedPages || p%3!=0;});
    auto away=centre;away.clipW[3]=1500.f;
    laneTest(away,all);
    laneTest(away,[&](auto p){return p%2u!=0;});
    std::printf("ISEKAI_OWN_VISIBILITY_LAYOUT nodes=%u levels=%u metaBytes=%zu parityCuts=6\n",nn,nl,words.size()*4);

    // Compare the packed root frontier to a complete cut followed by culling.
    // Split the original asset's horizontal extent into camera and light
    // regions so the test exercises branches that contribute only to shadows.
    auto lo=d.nodes[d.roots[0]].bounds.low.x,hi=d.nodes[d.roots[0]].bounds.high.x;
    for (const auto root:d.roots) {
        lo=std::min(lo,d.nodes[root].bounds.low.x);
        hi=std::max(hi,d.nodes[root].bounds.high.x);
    }
    const float span=std::max(hi-lo,1.f);
    using Region=std::array<float,2>;
    using Entry=std::pair<std::uint32_t,std::uint32_t>;
    const std::array<Region,4> whole{{{lo,hi},{lo,hi},{lo,hi},{lo,hi}}};
    const std::array<Region,4> mixed{{{lo,lo+span*.25f},{lo+span*.22f,lo+span*.34f},
        {lo+span*.45f,lo+span*.58f},{lo+span*.72f,hi}}};
    const std::array<Region,4> absent{{{hi+span,hi+2.f*span},{hi+span,hi+2.f*span},
        {hi+span,hi+2.f*span},{hi+span,hi+2.f*span}}};
    std::uint64_t visits=0,shadowOnly=0,flatShadowOnly=0;
    for (const auto& view:{centre,away}) for (const auto* regions:{&whole,&mixed,&absent}) {
        const auto detail=[&](const auto& node) {
            auto error=node.sourceError>std::numeric_limits<float>::max()?INFINITY:static_cast<float>(node.sourceError);
            if (double(error)<node.sourceError) error=std::nextafter(error,INFINITY);
            return V::ProjectedVisibilityError(view,node.bounds,error)>view.viewport[2];
        };
        const auto maskForBounds=[&](const V::Bounds& b,std::uint32_t mask) {
            for (std::uint32_t v=0;v<4;++v)
                if (b.high.x<(*regions)[v][0]||b.low.x>(*regions)[v][1]) mask&=~(1u<<v);
            return mask;
        };
        const auto maskFor=[&](std::uint32_t node,std::uint32_t mask) {return maskForBounds(d.nodes[node].bounds,mask);};
        const auto complete=V::SelectGeometryPageCut(d,[&](auto,const auto& node){return detail(node);},all);
        Require(complete.complete,"validated resident forest has a hole");
        std::vector<Entry> expected,actual,frontier;
        for (const auto node:complete.drawNodes)
            if (const auto mask=maskFor(node,15u)) expected.emplace_back(node,mask);
        for (std::uint32_t i=0;i<nr;++i) frontier.emplace_back(words[roots+i],15u);
        std::vector<bool> seen(nn);
        for (std::size_t i=0;i<frontier.size();++i) {
            const auto [node,parentMask]=frontier[i];
            Require(node<nn&&!seen[node],"resident frontier queued a repeated or invalid node");
            seen[node]=true;
            const auto mask=maskFor(node,parentMask);
            if (!mask) continue;
            const auto at=HeaderWords+node*NodeWords;
            const auto first=words[at+8],nc=words[at+9],pages=words[at+11];
            if (nc&&(!pages||detail(d.nodes[node]))) {
                for (std::uint32_t k=0;k<nc;++k) frontier.emplace_back(words[children+first+k],mask);
            } else {
                Require(pages!=0,"resident frontier chose an empty replacement");
                actual.emplace_back(node,mask);
                if (!(mask&1u)) ++shadowOnly;
            }
        }
        std::sort(actual.begin(),actual.end());std::sort(expected.begin(),expected.end());
        Require(actual==expected&&frontier.size()<=nn,"resident frontier changed cut or any of four view masks");
        if (regions==&absent) Require(actual.empty()&&frontier.size()==nr,"an invisible root expanded descendants");
        if (testFlat) {
            // Independent paths: expand the selected node ranges with their
            // inherited masks, or dispatch the packed archive indices directly
            // and give each physical block all four candidate views.
            std::vector<std::uint32_t> fromFrontier(blockBounds.size()),fromFlat(blockBounds.size());
            for (const auto& [node,nodeMask]:actual) {
                const auto first=second[indexBase+node*2],count=second[indexBase+node*2+1];
                for (auto b=first;b<first+count;++b)
                    fromFrontier[b]=maskForBounds(blockBounds[b],nodeMask);
            }
            for (std::size_t i=0;i<blockBounds.size();++i) {
                const auto key=second[locations+i];
                const auto block=d.pages[key>>9].firstBlock+(key&511u);
                const auto mask=maskForBounds(blockBounds[block],15u);
                fromFlat[block]=mask;
                if (mask&&!(mask&1u)) ++flatShadowOnly;
            }
            Require(fromFlat==fromFrontier,"direct leaf block path changed a camera/cascade mask");
        }
        visits+=frontier.size();
    }
    std::printf("ISEKAI_IVG_RESIDENT_FRONTIER referenceCuts=6 visited=%llu fullScanNodes=%llu shadowOnlyOutputs=%llu\n",
        static_cast<unsigned long long>(visits),static_cast<unsigned long long>(nn)*6,
        static_cast<unsigned long long>(shadowOnly));
    if (testFlat) {
        Require(flatShadowOnly>0,"flat mask fixture did not preserve any shadow-only block");
        std::printf("ISEKAI_IVG_FLAT_RESIDENT_LEAF blocks=%zu parityCuts=6 shadowOnlyBlocks=%llu partialRejected=1 evictableRejected=1 trueLodRejected=1\n",
            blockBounds.size(),static_cast<unsigned long long>(flatShadowOnly));
    }
}

void EarlyUnionBoundsFixture() {
    // Independent corner test checks the object-space support formula used by
    // the shader, including a caster absent from the camera but within a cascade.
    V::VisibilityCullUnion set{};
    set.header[0]=4;
    for (unsigned i=0;i<4;++i) {
        const float x=float(i)*3.f;
        set.views[i].sides={{{1,0,0,1-x},{-1,0,0,1+x},{0,1,0,1},{0,-1,0,1}}};
        set.views[i].roundoffX={1,0,0,1+x};set.views[i].roundoffY={0,1,0,1};
    }
    const auto cull=[&](float lo,float hi,bool support) {
        for (unsigned i=0;i<set.header[0];++i) {
            bool outside=false;
            for (unsigned j=0;j<4;++j) {
                const auto& p=set.views[i].sides[j];
                const auto& r=j<2?set.views[i].roundoffX:set.views[i].roundoffY;
                const float guard=(r[0]*(std::max)(std::abs(lo),std::abs(hi))+r[1]*.5f+r[3]+1)*.00002f;
                const auto evaluate=[&](float x,float y){return p[0]*x+p[1]*y+p[3];};
                const float v=support?evaluate(p[0]<0?lo:hi,p[1]<0?-.5f:.5f):
                    (std::max)({evaluate(lo,-.5f),evaluate(lo,.5f),evaluate(hi,-.5f),evaluate(hi,.5f)});
                outside=outside||v < -guard;
            }
            if (!outside) return false;
        }
        return true;
    };
    Require(!cull(2.8f,3.1f,true),"caster retained by one split was pruned");
    Require(!cull(10.00001f,10.3f,true),"uncertain boundary was pruned");
    Require(cull(10.1f,10.5f,true),"same-side exclusion did not prune");
    for (unsigned i=0;i<1000;++i) {
        const float lo=float(i)*.018f-4.f,hi=lo+.1f+float(i%9)*.1f;
        Require(cull(lo,hi,true)==cull(lo,hi,false),"support test differs from corner oracle");
    }
    std::puts("ISEKAI_OWN_EARLY_VIEW_UNION bounds=1000 shadowOnly=kept edgeGuard=kept");

    // Independent corner oracle for the larger command guard and nested AABBs.
    const auto classify=[&](const V::VisibilitySidePlanes& view,double lo,double hi,double h) {
        bool inside=true;
        for (unsigned j=0;j<4;++j) {
            const auto& p=view.sides[j];const auto& r=j<2?view.roundoffX:view.roundoffY;
            const double guard=(r[0]*std::max(std::abs(lo),std::abs(hi))+r[1]*h+r[3]+1.)*.0000225;
            const auto eval=[&](double x,double y){return p[0]*x+p[1]*y+p[3];};
            const auto values={eval(lo,-h),eval(lo,h),eval(hi,-h),eval(hi,h)};
            const auto extremes=std::minmax_element(values.begin(),values.end());
            if (std::isfinite(guard)&&std::isfinite(*extremes.second)&&*extremes.second< -guard) return -1;
            inside=inside&&std::isfinite(guard)&&std::isfinite(*extremes.first)&&*extremes.first>guard;
        }
        return inside?1:0;
    };
    unsigned certain=0,uncertain=0;
    for (unsigned i=0;i<2048;++i) {
        const double lo=i*.0075-3.0,span=.09+(i%39)*.031;
        const double hi=lo+span,h=.1+(i%25)*.07;
        const double childLo=lo+span*(i%7)*.1,childHi=hi-span*(i%4)*.07,childH=h*.43;
        for (const auto& view:set.views) {
            const int parent=classify(view,lo,hi,h),child=classify(view,childLo,childHi,childH);
            if (parent!=0) { ++certain;Require(parent==child,"inherited view mask contradicted direct child corners"); }
            else ++uncertain;
        }
    }
    Require(certain&&uncertain&&classify(set.views[1],2.8,3.1,.5)==1&&
        classify(set.views[0],2.8,3.1,.5)==-1&&classify(set.views[3],10.00001,10.3,.5)==0,
        "caster-only or uncertain-boundary cases are missing");
    std::printf("ISEKAI_IVG_NESTED_VIEW_MASKS certain=%u uncertain=%u casterOnly=kept boundary=unknown\n",certain,uncertain);
}

void ProjectedErrorFixture() {
    using P=std::array<double,3>;
    const V::Bounds box{{-3,-2,-1},{5,2,2}};
    const V::VisibilityView view{{1.1f,0.2f,0.1f,2.f},{0.2f,1.5f,0.2f,-4.f},{0.3f,-0.2f,0.4f,6.f},{1250,770,1,0.01f}};
    const auto axis=[](const auto& a,const P& v){return a[0]*v[0]+a[1]*v[1]+a[2]*v[2]+a[3];};
    constexpr auto e=0.21;
    const auto bound=V::ProjectedVisibilityError(view,box,e);
    Require(std::isfinite(bound)&&bound>0,"perspective error is not a useful bound");
    for (unsigned i=0;i<=16;++i) for (unsigned j=0;j<16;++j) for (unsigned k=0;k<8;++k) {
        const P p{-3.+i*0.5,-2.+j*.25,-1.+k*.375};
        const P q{p[0]+e*std::cos(double(i))*std::cos(double(j)),p[1]+e*std::sin(double(i))*std::cos(double(j)),p[2]+e*std::sin(double(j))};
        const auto before=axis(view.clipW,p),after=axis(view.clipW,q);
        const auto dx=std::abs(axis(view.clipX,p)/before-axis(view.clipX,q)/after)*view.viewport[0];
        const auto dy=std::abs(axis(view.clipY,p)/before-axis(view.clipY,q)/after)*view.viewport[1];
        Require(std::hypot(dx,dy)<=bound,"screen error estimate below measured perturbation");
    }
    auto nearView=view;nearView.clipW[3]=0;
    Require(!std::isfinite(V::ProjectedVisibilityError(nearView,box,e))&&V::ProjectedVisibilityError(nearView,box,0)==0,
        "near-eye LOD must only admit zero-error replacements");
    auto ortho=view;ortho.clipW={0,0,0,1};
    Require(std::isfinite(V::ProjectedVisibilityError(ortho,box,e)),"orthographic LOD error bound");
    std::puts("ISEKAI_OWN_PROJECTED_ERROR perturbations=2176 perspective_near_guard=1 orthographic_bound=1");
}

void VerifyIndirect(const V::GeometryDirectory& d,const V::GeometryArchive& a) {
    std::vector<std::uint32_t> caps(d.materialCount),expected(d.materialCount),used(d.materialCount);
    const auto cut=V::SelectGeometryPageCut(d,[](auto,const auto&){return true;},[&](auto p){return p<d.pinnedPages;});
    Require(cut.complete&&!cut.drawNodes.empty(),"missing pinned-only cut for the indirect test");
    std::vector<bool> chosen(d.nodes.size());
    for (const auto id:cut.drawNodes) {
        chosen[id]=true;
        expected[d.nodes[id].material]+=d.nodes[id].blockCount;
    }
    caps=expected;
    V::IndirectLayout layout;
    Require(V::BuildIndirectLayout(caps.data(),d.materialCount,UINT64_MAX,layout)&&
        layout.argumentBase>=V::IndirectLayout::HeaderBytes+d.materialCount*4&&layout.argumentBase%16==0&&
        V::IndirectLayout::LegacyPredicate%8==0,"indirect fixed partitions are invalid");
    for (std::size_t m=1;m<layout.buckets.size();++m)
        Require(layout.buckets[m-1].byteOffset+layout.buckets[m-1].capacity*V::IndirectLayout::ArgumentBytes==
            layout.buckets[m].byteOffset,"indirect shader writes overlap material partitions");
    const auto next=layout;
    V::IndirectLayout mesh;
    Require(V::BuildIndirectLayout(caps.data(),d.materialCount,UINT64_MAX,mesh,true)&&
        mesh.meshDispatchBase==next.argumentBase&&mesh.argumentBase==mesh.meshDispatchBase+d.materialCount*16u,
        "mesh argument/count table must be separate and aligned before its raw SRV lists");
    std::uint32_t previousEnd=mesh.argumentBase;
    for (std::size_t m=0;m<mesh.buckets.size();++m) {
        const auto b=mesh.buckets[m];
        const auto start=mesh.argumentBase+b.byteOffset;
        Require(start%16==0&&start>=previousEnd&&b.capacity==caps[m],"overlapping or unaligned mesh material bucket");
        previousEnd=start+b.capacity*V::IndirectLayout::ArgumentBytes;
    }
    Require(previousEnd==mesh.bytes&&!V::BuildIndirectLayout(caps.data(),d.materialCount,mesh.bytes-1,layout,true),
        "mesh dispatch padding escaped budget");
    V::ShadowWorkLayout shadows;
    Require(V::BuildShadowWorkLayout(mesh,4,UINT64_MAX,shadows)&&shadows.start>=mesh.bytes&&
        shadows.start%16==0&&shadows.stride%16==0&&shadows.bytes==shadows.start+4*shadows.stride&&
        V::ShadowWorkLayout::DispatchOffset+V::IndirectLayout::MeshDispatchRecordBytes==V::ShadowWorkLayout::HeaderBytes&&
        shadows.capacity==std::accumulate(caps.begin(),caps.end(),0u)&&
        V::ShadowWorkLayout::HeaderBytes+shadows.capacity*V::IndirectLayout::ArgumentBytes<=shadows.stride,
        "per-cascade shadow storage overlaps color, count, or the next cascade");
    auto oversizedShadow=mesh;
    oversizedShadow.buckets[0].capacity=UINT32_MAX;
    V::ShadowWorkLayout rejected{};
    Require(!V::BuildShadowWorkLayout(mesh,4,shadows.bytes-1,rejected)&&!rejected.bytes&&
        !V::BuildShadowWorkLayout(oversizedShadow,4,UINT64_MAX,rejected)&&!rejected.bytes&&
        !V::BuildShadowWorkLayout(next,4,UINT64_MAX,rejected)&&!rejected.bytes,
        "per-cascade overflow, budget, or non-mesh path did not fail closed");
    const std::uint32_t oversize=V::IndirectLayout::MeshGroupLimit+1;
    Require(!V::BuildIndirectLayout(&oversize,1,UINT64_MAX,layout,true),"unsafe mesh dispatch dimension admitted");
    Require(!V::BuildIndirectLayout(caps.data(),d.materialCount,next.bytes-1,layout)&&layout.buckets.empty(),"out of budget accepted");
    caps[0]=UINT32_MAX;
    Require(!V::BuildIndirectLayout(caps.data(),d.materialCount,UINT64_MAX,layout),"32-bit argument address overflow accepted");
    caps=expected;
    // Independent GPU page record walk: pass-only CPU reference, not D3D execution.
    for (std::uint32_t i=0;i<d.pinnedPages;++i) {
        const auto& page=a.pages[i];
        const auto count=V::PageDetail::Read32(page,12);
        auto offset=V::PageDetail::PageHeaderBytes;
        for (std::uint32_t j=0;j<count;++j) {
            const auto node=V::PageDetail::Read32(page,offset),material=V::PageDetail::Read32(page,offset+4);
            const auto packed=V::PageDetail::Read32(page,offset+8);
            Require(material==d.nodes[node].material,"material range mismatch");
            if (chosen[node]) {
                const auto& b=next.buckets[material];
                const auto at=next.argumentBase+b.byteOffset+used[material]*V::IndirectLayout::ArgumentBytes;
                Require(used[material]<b.capacity&&at+V::IndirectLayout::ArgumentBytes<=next.bytes,"bucket bounds check");
                ++used[material];
            }
            offset=static_cast<unsigned>(V::PageDetail::Align4(offset+V::PageDetail::BlockHeaderBytes+
                (packed&0xffffu)*V::GeometryVertexWords*4+(packed>>16)*3));
        }
        Require(offset==page.size(),"indirect kernel would parse a different page span");
    }
    Require(used==expected,"duplicate or omitted selected material block");
    const auto blocks=std::accumulate(used.begin(),used.end(),0u);
    std::printf("ISEKAI_OWN_INDIRECT_LAYOUT materials=%u selectedBlocks=%u argumentBytes=%u budgetOverflowRejected=1\n",
        d.materialCount,blocks,next.bytes);
}

void VerifyPages(const V::LodHierarchy& h,std::span<const V::PageVertex> verts,const V::GeometryDigest& key,
    std::uint32_t materials,const std::filesystem::path& outputPath={})
{
    V::GeometryArchive a,b;
    Require(V::BuildGeometryArchive(h,verts,key,materials,a)==V::GeometryPageError::None,"own page build");
    Require(V::BuildGeometryArchive(h,verts,key,materials,b)==V::GeometryPageError::None &&
        a.directory==b.directory && a.pages==b.pages,"page build is not byte deterministic");
    b={};
    const auto fileBytes=std::accumulate(a.pages.begin(),a.pages.end(),std::uint64_t(a.directory.size()),
        [](auto sum,const auto& page){return sum+page.size();});
    V::GeometryDirectory d;
    Require(V::ReadGeometryDirectory(a.directory,fileBytes,key,materials,d)==V::GeometryPageError::None &&
        d.nodes.size()==h.nodes.size() && d.roots==h.roots && d.pages.size()==a.pages.size(),"directory readback");
    VerifyVisibility(d);
    VerifyIndirect(d,a);
    std::vector<std::vector<V::GeometryBlockView>> nodeBlocks(d.nodes.size());
    std::vector<V::GeometryBlockView> blocks;
    for (std::uint32_t i=0;i<d.pages.size();++i) {
        Require(V::ReadGeometryPage(d,i,a.pages[i],blocks)==V::GeometryPageError::None,"independent page readback");
        for (const auto& block:blocks) nodeBlocks[block.node].push_back(block);
    }
    std::size_t totalTriangles=0,multiPageNodes=0;
    for (std::size_t id=0;id<h.nodes.size();++id) {
        const auto& n=h.nodes[id];const auto& meta=d.nodes[id];
        const auto children=std::span(d.children).subspan(meta.firstChild,meta.childCount);
        Require(meta.material==n.material && meta.sourceError==n.sourceError &&
            V::PageDetail::Encloses(meta.bounds,n.bounds) && V::PageDetail::Encloses(n.bounds,meta.bounds) &&
            std::ranges::equal(children,n.children),"node hierarchy metadata changed");
        Require(nodeBlocks[id].size()==meta.blockCount && (meta.pageCount==0)==n.surface.empty(),"node page span changed");
        multiPageNodes+=meta.pageCount>1;
        std::vector<FaceBits> want,found;
        for (const auto& triangle:n.surface)
            want.push_back({VertexBits(verts[triangle.vertices[0]]),VertexBits(verts[triangle.vertices[1]]),VertexBits(verts[triangle.vertices[2]])});
        for (const auto& block:nodeBlocks[id]) {
            Require(block.material==n.material,"material changed in a block");
            for (std::size_t j=0;j<block.microIndices.size();j+=3) {
                FaceBits face{};
                for (std::size_t k=0;k<face.size();++k) {
                    constexpr auto stride=V::GeometryVertexWords*4;
                    const auto data=block.vertices.subspan(block.microIndices[j+k]*stride,stride);
                    face[k]=VertexBits(V::DecodePageVertex(std::span<const std::uint8_t,stride>(data)));
                }
                found.push_back(face);
            }
        }
        std::sort(want.begin(),want.end());std::sort(found.begin(),found.end());
        Require(found==want,"triangle winding, material or a vertex attribute changed in page roundtrip");
        totalTriangles+=found.size();
    }
    const auto detail=[](auto,const auto&){return true;};
    const auto pinOnly=[&](auto page){return page<d.pinnedPages;};
    const auto cold=V::SelectGeometryPageCut(d,detail,pinOnly);
    const auto full=V::SelectGeometryPageCut(d,detail,[](auto){return true;});
    const auto none=V::SelectGeometryPageCut(d,detail,[](auto){return false;});
    Require(cold.complete && full.complete && full.drawNodes.size()==h.leafCount && full.requestPages.empty() &&
        !none.complete && none.drawNodes.empty(),"cold/hot/empty page cut");
    const auto pinBytes=d.pages[d.pinnedPages-1].offset+d.pages[d.pinnedPages-1].bytes-a.directory.size();
    if (d.pinnedPages<d.pages.size()) {
        Require(!cold.requestPages.empty() && cold.requestPages.front()>=d.pinnedPages &&
            cold.drawNodes.size()<full.drawNodes.size(),"fine pages must be requested without dropping the cold cut");
        auto missing=d.pinnedPages;
        for (const auto& n:d.nodes) if (n.firstPage>=d.pinnedPages && n.pageCount>1) {missing=n.firstPage+1;break;}
        const auto hole=V::SelectGeometryPageCut(d,detail,[&](auto page){return page!=missing;});
        Require(hole.complete && std::ranges::find(hole.requestPages,missing)!=hole.requestPages.end(),"single-page hole lost drawable coverage");
        for (const auto id:hole.drawNodes) {
            const auto& n=d.nodes[id];
            Require(missing<n.firstPage || missing>=n.firstPage+n.pageCount,"partial multi-page node drawn");
        }
    }
    if (!outputPath.empty()) {
        {
            const FileHandle out{CreateFileW(outputPath.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
            Require(out.handle!=INVALID_HANDLE_VALUE,"refusing to overwrite an existing fixture archive");
            const auto append=[&](const auto& bytes){
                DWORD written=0;
                Require(WriteFile(out.handle,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr) && written==bytes.size(),"archive write");
            };
            append(a.directory); for (const auto& bytes:a.pages) append(bytes);
        }
        Require(std::filesystem::file_size(outputPath)==fileBytes,"archive disk byte count");
        V::GeometryArchiveFile file;
        Require(file.Open(outputPath,key,materials)==V::GeometryPageError::None,"disk directory range");
        std::vector<std::uint8_t> range;
        const auto last=static_cast<std::uint32_t>(file.Directory().pages.size()-1);
        Require(file.ReadPage(last,range)==V::GeometryPageError::None && range==a.pages[last],
            "last page must be readable from disk without earlier page payloads");
        Require(file.ReadPage(last+1,range)==V::GeometryPageError::BadPage && range.empty() &&
            file.ReadPage(0,range)==V::GeometryPageError::None && range==a.pages[0],"disk range rejection and recovery");
    }
    namespace PD=V::PageDetail;
    auto stale=key;stale[0]^=1u;
    V::GeometryDirectory rejected;
    Require(V::ReadGeometryDirectory(a.directory,fileBytes,stale,materials,rejected)==V::GeometryPageError::StaleSource &&
        rejected.pages.empty(),"stale source digest");
    auto dir=a.directory; dir.back()^=0x80u;
    Require(V::ReadGeometryDirectory(dir,fileBytes,key,materials,rejected)==V::GeometryPageError::BadDirectory,"directory corruption");
    dir=a.directory;PD::Set32(dir,4,99);
    Require(V::ReadGeometryDirectory(dir,fileBytes,key,materials,rejected)==V::GeometryPageError::Unsupported,"unsupported archive version");
    dir=a.directory;PD::Set32(dir,PD::HeaderBytes+4,1);PD::Set32(dir,12,PD::Crc(std::span(dir).subspan(16)));
    Require(V::ReadGeometryDirectory(dir,fileBytes,key,materials,rejected)==V::GeometryPageError::BadDirectory,"child table overlap with repaired CRC");
    Require(V::ReadGeometryDirectory(a.directory,fileBytes-1,key,materials,rejected)==V::GeometryPageError::BadDirectory,"truncated archive");
    auto data=a.pages.front();data.back()^=0x80u;
    Require(V::ReadGeometryPage(d,0,data,blocks)==V::GeometryPageError::BadPage && blocks.empty(),"bad page CRC must fail closed");
    data=a.pages.front();
    const auto count=PD::Read32(data,PD::PageHeaderBytes+8)&0xffffu;
    data[PD::PageHeaderBytes+PD::BlockHeaderBytes+count*V::GeometryVertexWords*4]=255;
    d.pages[0].checksum=PD::Crc(data);
    Require(V::ReadGeometryPage(d,0,data,blocks)==V::GeometryPageError::BadPage && blocks.empty(),"bad micro-index after CRC recompute");
    if (d.pages.size()>1) Require(V::ReadGeometryPage(d,0,a.pages[1],blocks)==V::GeometryPageError::BadPage,"wrong page ID");
    std::printf("ISEKAI_OWN_GEOMETRY_PAGES pages=%zu pinned=%u payloadBytes=%llu pinBytes=%llu directoryBytes=%zu blocks=%zu multiPageNodes=%zu allLodTriangles=%zu coldRequests=%zu\n",
        a.pages.size(),d.pinnedPages,static_cast<unsigned long long>(fileBytes-a.directory.size()),static_cast<unsigned long long>(pinBytes),
        a.directory.size(),d.blockOwner.size(),multiPageNodes,totalTriangles,cold.requestPages.size());
}
void LodFixture()
{
    // Two material regions share an actual indexed edge. Coarsening one side
    // while leaving the other side fine must preserve each original edge segment.
    constexpr unsigned stride=25;
    std::vector<V::Position> p;
    std::vector<V::Triangle> t;
    for (unsigned y=0;y<stride;++y) for (unsigned x=0;x<stride;++x)
        p.push_back({float(x),float(y),float(x==stride/2?0:0.06*std::sin(double(x))*std::sin(double(y)))});
    for (unsigned y=0;y+1<stride;++y) for (unsigned x=0;x+1<stride;++x) {
        const auto a=y*stride+x;
        const auto material=x<stride/2?0u:1u;
        t.push_back({{a,a+1,a+stride+1},material});
        t.push_back({{a,a+stride+1,a+stride},material});
    }
    V::BuildResult leaves;
    V::LodHierarchy a,b;
    Require(V::BuildLeaves(p,t,leaves,{24,32})==V::Error::None,"fixture leaf build");
    Require(V::BuildHierarchy(p,t,leaves,a,{4})==V::HierarchyError::None &&
        V::BuildHierarchy(p,t,leaves,b,{4})==V::HierarchyError::None,"fixture hierarchy build");
    CompareLod(a,b);
    const auto coarse=CheckLod(p,t,a);
    Require(a.roots.size()==2 && coarse<t.size()*.65,"fixture did not exercise parent simplification");
    std::vector<V::Triangle> mixed;
    Cut(a,a.roots[0],mixed,0); // deliberately force coarse left, fine right
    Cut(a,a.roots[1],mixed,2);
    EdgeUse e;
    for (const auto& triangle:mixed) AddToEdges(e,triangle);
    for (unsigned y=0;y+1<stride;++y) {
        const auto v=y*stride+stride/2;
        Require(e.at({v,v+stride})==std::array<unsigned,2>{1,1},"coarse/fine seam opened or developed a T-junction");
    }
    const auto fullDetail=[](auto,const auto&){return true;};
    const auto allPresent=[](auto){return true;};
    const auto full=V::SelectResidentCut(a,fullDetail,allPresent);
    Require(full.complete && full.draw.size()==leaves.leaves.size() && full.request.empty(),"full resident cut");
    const auto sparse=V::SelectResidentCut(a,fullDetail,[](auto id){return id!=0;});
    Require(sparse.complete && sparse.coarseFallbacks>0 && sparse.draw.size()<full.draw.size() &&
        std::find(sparse.request.begin(),sparse.request.end(),0u)!=sparse.request.end(),"partial detail draw wasn't replaced by coarse geometry");
    std::vector<bool> ownership(a.leafCount);
    EdgeUse residentSeams, sourceSeams;
    const auto mark=[&](auto&& self,auto id)->void {
        if (id<a.leafCount) {
            Require(!ownership[id],"draw cut contains overlapping branches");
            ownership[id]=true;
        } else for (auto child:a.nodes[id].children) self(self,child);
    };
    for (auto id:sparse.draw) {
        mark(mark,id);
        for (const auto& tri:a.nodes[id].surface) AddToEdges(residentSeams,tri);
    }
    Require(std::all_of(ownership.begin(),ownership.end(),[](bool v){return v;}),"fallback omitted a subtree");
    for (const auto& tri:t) AddToEdges(sourceSeams,tri);
    KeepBoundaries(residentSeams);
    KeepBoundaries(sourceSeams);
    Require(residentSeams==sourceSeams,"resident fallback opened a seam");
    const auto noPages=V::SelectResidentCut(a,fullDetail,[](auto){return false;});
    Require(!noPages.complete && noPages.draw.empty() && !noPages.request.empty(),"missing root must use whole-instance fallback");
    std::vector<V::PageVertex> pageVertices;
    for (std::size_t i=0;i<p.size();++i) {
        const auto& v=p[i];
        pageVertices.push_back({v,{0,0,1},{1,0,0,(i%2)?-1.f:1.f},{v.x/24.f,v.y/24.f,v.x-2.f,v.y+3.f}});
    }
    VerifyPages(a,pageVertices,{42},2);
    // A topology-only disconnected leaf or single triangle is not forced to
    // simplify. Build must never silently omit its draw.
    auto invalid=leaves;
    invalid.leaves.front().sourceTriangles.push_back(invalid.leaves.front().sourceTriangles.front());
    Require(V::BuildHierarchy(p,t,invalid,b)==V::HierarchyError::InvalidInput && b.nodes.empty(),
        "duplicate leaf ownership must fail closed");
    for (auto& vertex:p) vertex.z=0;
    V::BuildResult flatLeaves;
    Require(V::BuildLeaves(p,t,flatLeaves,{24,32})==V::Error::None &&
        V::BuildHierarchy(p,t,flatLeaves,b,{4})==V::HierarchyError::None,"flat fixture build");
    const auto flatCoarse=CheckLod(p,t,b);
    Require(flatCoarse<t.size()*.65,"flat fixture did not simplify");
    double flatBound=0.;
    for (auto root:b.roots) flatBound=std::max(flatBound,b.nodes[root].sourceError);
    Require(flatBound<1e-6,"tangential motion on a flat disk was misreported as surface error");
    std::printf("ISEKAI_OWN_LOD_FIXTURE fine=%zu coarse=%zu exactMixedBoundaryEdges=%u\n",t.size(),coarse,stride-1);
    std::printf("ISEKAI_OWN_LOD_FLAT fine=%zu coarse=%zu surfaceBound=%.9f\n",t.size(),flatCoarse,flatBound);
    std::printf("ISEKAI_OWN_RESIDENT_CUT fullNodes=%zu partialNodes=%zu coarseFallbacks=%u\n",
        full.draw.size(),sparse.draw.size(),sparse.coarseFallbacks);
}
void Fixture()
{
    std::vector<V::Position> p{{0,0,0},{1,0,0},{1,1,0},{0,0,0},{1,1,0},{0,1,0},{1,0,1}};
    std::vector<V::Triangle> t{{{0,1,2},0},{{3,4,5},0}};
    V::BuildResult r;
    Require(V::BuildLeaves(p,t,r)==V::Error::None && r.leaves.size()==1 && r.leaves[0].vertices.size()==6
        && r.manifoldLinks==1,"must join an exact edge without welding its UV/normal seam");
    Require(V::BuildLeaves(p,t,r,{3,1})==V::Error::None && r.leaves.size()==2,"must respect budgets");
    CheckLeaves(p,t,r,{3,1});
    t[1].material=1;
    Require(V::BuildLeaves(p,t,r)==V::Error::None && r.leaves.size()==2,"material boundary");
    t[1].material=0;
    t.push_back({{0,2,6},0});
    Require(V::BuildLeaves(p,t,r)==V::Error::None && r.nonManifoldEdges==1 && r.leaves.size()==3,"ambiguous edge");
    Require(V::BuildLeaves(p,t,r,{2,64})==V::Error::BadLimits && r.leaves.empty(),"invalid small limits");
    t[0].vertices[0]=777;
    Require(V::BuildLeaves(p,t,r)==V::Error::IndexOutOfRange && r.leaves.empty(),"invalid index");
    t[0].vertices[0]=2;
    Require(V::BuildLeaves(p,t,r)==V::Error::Degenerate && r.leaves.empty(),"degenerate triangle");
    p[0].x=INFINITY;
    Require(V::BuildLeaves(p,t,r)==V::Error::BadPosition && r.leaves.empty(),"invalid coordinate");
}

void ResidencyFixture() {
    V::GeometryResidency slots;
    constexpr std::uint32_t bytes=4096;
    constexpr std::uint64_t asset=71;
    Require(!slots.Initialize(2,3) && slots.Initialize(2,1) && slots.Begin(1,0,0,0),"residency budget");
    const auto root=slots.Reserve({asset,0},bytes,true);
    const auto fine=slots.Reserve({asset,1},bytes,false);
    Require(root && fine && root.slot!=fine.slot && !slots.Reserve({asset,2},bytes,true),"pin cap or duplicate slot");
    Require(!slots.RecordCopy(root,bytes-4) && slots.RecordCopy(root,bytes) && slots.RecordCopy(fine,bytes),"copy must match ticket");
    std::array<V::ResidentPageAddress,3> addresses;
    Require(slots.MakeSnapshot(asset,addresses) && addresses[0].offset==V::Invalid && addresses[1].offset==V::Invalid,
        "recorded copies visible before submission");
    Require(slots.Begin(2,1,6,4) && slots.MakeSnapshot(asset,addresses) && addresses[0].offset==V::Invalid,
        "submitted copy visible before exact fence");
    Require(slots.Begin(3,2,9,6) && slots.MakeSnapshot(asset,addresses) && addresses[0].offset==root.slot*V::GeometryPageBytes &&
        addresses[1].offset==fine.slot*V::GeometryPageBytes && addresses[1].bytes==bytes && !slots.Reserve({asset,2},bytes,false),
        "ready mapping or snapshot changed inside list");
    const auto priorFrame=addresses;
    Require(slots.Begin(4,3,15,9) && !slots.Reserve({asset,2},bytes,false),"draw fence not retired");
    Require(slots.Begin(5,4,16,15),"draw fence retired");
    const auto other=slots.Reserve({asset,2},bytes,false);
    Require(other && other.slot==fine.slot && other.generation!=fine.generation && !slots.RecordCopy(fine,bytes),
        "slot reuse replaced pin or admitted stale worker reply");
    Require(priorFrame[1].offset==fine.slot*V::GeometryPageBytes && slots.CancelRead(other) &&
        !slots.CancelRead(other),"immutable snapshot or duplicate cancellation");
    const auto stale=slots.Reserve({asset+1,0},bytes,false);
    Require(stale && slots.RecordCopy(stale,bytes),"temporary archive page not staged");
    slots.RetireAsset(asset+1);
    Require(slots.Begin(6,5,23,20) && !slots.Reserve({asset+2,0},bytes,false),"retired pending copy reused early");
    Require(slots.Begin(7,6,24,23) && slots.MakeSnapshot(asset+1,addresses) && addresses[0].offset==V::Invalid,
        "retired archive published after late completion");
    Require(slots.Begin(8,7,25,24),"open recording after retire");
    auto transfer=slots.Reserve({asset+2,0},bytes,false);
    Require(transfer && slots.RecordCopy(transfer,bytes),"retired completed slot not reusable");
    Require(!slots.Begin(9,7,25,25) && !slots.Healthy() && !slots.MakeSnapshot(asset,addresses) &&
        addresses[0].offset==V::Invalid && !slots.Reserve({asset,2},bytes,false),"missing submission receipt published or reused unsafe slot");
    slots.AbandonAllocation();
    Require(slots.Initialize(1,1)&&slots.Begin(1,0,0,0),"new resource admission after teardown");
    const auto newRoot=slots.Reserve(root.key,bytes,true);
    Require(newRoot && newRoot.generation!=root.generation && !slots.RecordCopy(root,bytes),"ABA across resource teardown");

    V::GeometryResidency saturated;
    Require(saturated.Initialize(2,1)&&saturated.Begin(10,0,0,0),"stable demand setup");
    const auto stableRoot=saturated.Reserve({asset,0},bytes,true),stableFine=saturated.Reserve({asset,1},bytes,false);
    Require(stableRoot&&stableFine&&saturated.RecordCopy(stableRoot,bytes)&&saturated.RecordCopy(stableFine,bytes),"stable demand upload");
    Require(saturated.Begin(11,10,30,30),"stable demand completed copies");
    const std::array both{1u,2u}; // a sufficient active detail page and an additional missing page
    saturated.ProtectDemand(asset,both);
    Require(saturated.Contains({asset,1})&&!saturated.Contains({asset,2})&&!saturated.CanAdmitUnprotectedPage()&&
        !saturated.Reserve({asset,2},bytes,false),"saturation evicted a currently wanted page");
    Require(saturated.MakeSnapshot(asset,addresses)&&addresses[1].offset!=V::Invalid,"active detail was lost under pressure");
    const std::array newView{2u};
    Require(saturated.Begin(12,11,31,30),"stable demand moves before completed draw");
    saturated.ProtectDemand(asset,newView);
    Require(!saturated.CanAdmitUnprotectedPage(),"old drawing slot became reusable before exact draw fence");
    Require(saturated.Begin(13,12,32,31),"stable demand moves after draw retires");
    saturated.ProtectDemand(asset,newView);
    const auto newlyAdmitted=saturated.Reserve({asset,2},bytes,false);
    Require(newlyAdmitted&&newlyAdmitted.slot==stableFine.slot&&saturated.Contains({asset,0})&&
        !saturated.Contains({asset,1}),"new view could not replace old fine detail without replacing roots");
    std::puts("ISEKAI_OWN_WORKING_SET keeps_wanted_when_full=1 updates_on_view_change=1 protects_exact_draw_fence=1");
    std::puts("ISEKAI_OWN_RESIDENCY exact_copy_fence=6 exact_draw_fence=15 stale_read_rejected=1 retire_late_safe=1 missing_submission_fail_closed=1");
}
struct ManagedDoc { cgltf_data* p{}; ~ManagedDoc(){ if(p) cgltf_free(p); } };

void TestGlb(const wchar_t* path,const std::filesystem::path& archivePath)
{
    const FileHandle lease{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
    Require(lease.handle!=INVALID_HANDLE_VALUE,"source open lease");
    std::ifstream file(std::filesystem::path(path),std::ios::ate|std::ios::binary);
    const std::streamoff size=file.tellg();
    Require(file && size>0 && size<128*1024*1024,"asset size invalid");
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    Require(bool(file.seekg(0).read(reinterpret_cast<char*>(bytes.data()),size)),"asset read failed");
    ManagedDoc doc;
    const cgltf_options options{};
    Require(cgltf_parse(&options,bytes.data(),bytes.size(),&doc.p)==cgltf_result_success,"asset parse failed");
    auto* d=doc.p;
    Require(d->file_type==cgltf_file_type_glb && d->buffers_count==1 && !d->buffers[0].uri &&
        cgltf_load_buffers(&options,d,nullptr)==cgltf_result_success && cgltf_validate(d)==cgltf_result_success,"GLB validation failed");
    Require(d->meshes_count==1 && d->nodes_count==1 && d->nodes[0].mesh==d->meshes &&
        !d->nodes[0].skin && !d->nodes[0].has_matrix && !d->nodes[0].has_translation &&
        !d->nodes[0].has_rotation && !d->nodes[0].has_scale,"expected rigid local GLB fixture");
    std::size_t primitivesWithTangents=0,primitivesWithUv1=0;
    for (std::size_t k=0;k<d->meshes[0].primitives_count;++k) {
        const auto& primitive=d->meshes[0].primitives[k];
        Require(!primitive.targets_count && !primitive.has_draco_mesh_compression,"ineligible fixture compression or morph");
        for (std::size_t ai=0;ai<primitive.attributes_count;++ai) {
            const auto& attr=primitive.attributes[ai];
            primitivesWithTangents+=attr.type==cgltf_attribute_type_tangent;
            primitivesWithUv1+=attr.type==cgltf_attribute_type_texcoord && attr.index==1;
        }
    }
    CgltfModelData model;
    if (!model.LoadGLB(path,false,true)) throw std::runtime_error("game GLB loader: "+model.error);
    V::StaticCookInput loaded;
    Require(V::ExtractStaticCgltf(model,loaded),"game loader cooked model rejected");
    std::size_t rawVertexCount=0,sourceTriangle=0;
    for (const auto& mesh:model.meshes) {
        rawVertexCount+=mesh.positions.size();
        for (std::size_t i=0;i<mesh.indices.size();i+=3,++sourceTriangle) {
            Require(sourceTriangle<loaded.triangles.size(),"canonical cook lost triangle");
            const auto& triangle=loaded.triangles[sourceTriangle];
            Require(triangle.material==static_cast<std::uint32_t>(mesh.materialIndex),"canonical cook changed material");
            for (unsigned c=0;c<3;++c) {
                const auto old=mesh.indices[i+c],current=triangle.vertices[c];
                const auto p=mesh.positions[old],n=mesh.normals[old],t=mesh.tangents[old],u=mesh.texcoords[old];
                const V::PageVertex source{{p.x,p.y,p.z},{n.x,n.y,n.z},{t.x,t.y,t.z,t.w},{u.x,u.y,u.z,u.w}};
                Require(current<loaded.vertices.size()&&V::ExactCookVertexKey(loaded.vertices[current])==V::ExactCookVertexKey(source),
                    "canonical cook changed a corner attribute or winding");
            }
        }
    }
    Require(sourceTriangle==loaded.triangles.size()&&loaded.vertices.size()<=rawVertexCount,"canonical cook source coverage");
    std::printf("ISEKAI_OWN_VERTEX_CANONICAL source=%zu unique=%zu exactCorners=%zu\n",rawVertexCount,loaded.vertices.size(),sourceTriangle*3);
    V::StaticCookInput rejected;
    const auto material=model.meshes[0].materialIndex;
    const auto alpha=model.materials[material].alphaMode;
    model.materials[material].alphaMode=CgltfAlphaMode::Blend;
    Require(!V::ExtractStaticCgltf(model,rejected) && rejected.vertices.empty(),"alpha blend must keep ordinary model");
    model.materials[material].alphaMode=alpha;
    model.meshInstances[0].skinIndex=0;
    Require(!V::ExtractStaticCgltf(model,rejected),"skinned instance must keep ordinary model");
    model.meshInstances[0].skinIndex=-1;
    {
        // Split the same original primitives into two identity nodes. The
        // partition must preserve every index and must not accept gaps,
        // repeated instances or real node transforms.
        auto partition=model.meshInstances;
        auto divided=model.meshInstances.front();
        if (divided.primitiveCount>1) {
            ++divided.firstPrimitiveIndex;
            --divided.primitiveCount;
            partition.front().primitiveCount=1;
            partition.push_back(divided);
            auto original=std::move(model.meshInstances);
            model.meshInstances=partition;
            V::StaticCookInput multi;
            Require(V::ExtractStaticCgltf(model,multi) && multi.triangles.size()==loaded.triangles.size() &&
                multi.vertices.size()==loaded.vertices.size(),"identity node partition lost original geometry");
            model.meshInstances.push_back(divided);
            Require(!V::ExtractStaticCgltf(model,rejected),"overlapping node ranges must not duplicate geometry");
            model.meshInstances=partition;
            model.meshInstances.back().worldMatrix._41=1.f;
            Require(!V::ExtractStaticCgltf(model,rejected),"transformed node cannot use model-local pages");
            model.meshInstances.pop_back();
            Require(!V::ExtractStaticCgltf(model,rejected),"unclaimed primitives would make a partial mesh");
            model.meshInstances=std::move(original);
        }
    }
    const auto& p=loaded.positions;
    const auto& triangles=loaded.triangles;
    V::BuildResult a,b;
    const auto started=std::chrono::steady_clock::now();
    const auto first=V::BuildLeaves(p,triangles,a);
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    if (first!=V::Error::None) std::fprintf(stderr,"build error: %d\n",static_cast<int>(first));
    Require(first==V::Error::None && V::BuildLeaves(p,triangles,b)==V::Error::None,"cluster build failed");
    CheckDeterministic(a,b);
    CheckLeaves(p,triangles,a,{});
    const auto initial=a.leaves.size();
    const auto compactStart=std::chrono::steady_clock::now();
    V::CompactNearbyLeaves(a);
    const double mergeMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-compactStart).count();
    V::CompactNearbyLeaves(b);
    CheckDeterministic(a,b);
    const auto leafVerts=CheckLeaves(p,triangles,a,{});
    std::printf("ISEKAI_OWN_CLUSTER_LEAVES triangles=%zu vertices=%zu initialLeaves=%zu leaves=%zu combinedLeafVertices=%zu manifoldLinks=%llu nonManifoldEdges=%llu buildMs=%.3f mergeMs=%.3f\n",
        triangles.size(),p.size(),initial,a.leaves.size(),leafVerts,
        static_cast<unsigned long long>(a.manifoldLinks),static_cast<unsigned long long>(a.nonManifoldEdges),ms,mergeMs);
    V::LodHierarchy h;
    const auto lodStart=std::chrono::steady_clock::now();
    const auto err=V::BuildHierarchy(p,triangles,a,h);
    if (err!=V::HierarchyError::None) std::fprintf(stderr,"hierarchy error: %d\n",static_cast<int>(err));
    Require(err==V::HierarchyError::None,"hierarchy build failed");
    const double lodMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-lodStart).count();
    const auto coarse=CheckLod(p,triangles,h);
    double error=0.;
    for (const auto root:h.roots) error=std::max(error,h.nodes[root].sourceError);
    std::printf("ISEKAI_OWN_LOD fine=%zu coarse=%zu nodes=%zu roots=%zu simplifiedNodes=%u maxSourceErrorBound=%.6f buildMs=%.3f\n",
        triangles.size(),coarse,h.nodes.size(),h.roots.size(),h.simplifiedNodes,error,lodMs);
    V::GeometryDigest key{};
    Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),
        key.data(),static_cast<ULONG>(key.size()))==0,"GLB SHA-256");
    VerifyPages(h,loaded.vertices,key,loaded.materials,archivePath);
    const auto tangentCount=std::accumulate(model.meshes.begin(),model.meshes.end(),std::size_t(0),
        [](auto sum,const auto& mesh){return sum+mesh.tangents.size();});
    std::printf("ISEKAI_OWN_PAGE_GAME_LOADER gltfPrimitives=%zu sourceTangentStreams=%zu sourceUv1Streams=%zu engineTangentVertices=%zu\n",
        model.meshes.size(),primitivesWithTangents,primitivesWithUv1,tangentCount);
}

// Analysis only: conservative light-XY projection of the camera volume.
// Never uses receiver depth as a caster rejection criterion. Late cascades can
// be sampled as fallbacks, so this keeps the whole camera depth for every view.
using AuditPlane=std::array<double,4>;
using AuditMatrix=DirectX::XMFLOAT4X4;
struct ReceiverAudit {
    AuditMatrix model{},view{},projection{};
    std::array<AuditMatrix,3> sun{};
    std::array<unsigned,3> blocks{},triangles{};
    unsigned colorBlocks{},colorTriangles{},width{},height{};
    double texel{},terrainOffset{};
    unsigned long long recording{};
};

ReceiverAudit ReadReceiverAudit(const wchar_t* path) {
    std::ifstream in{std::filesystem::path(path)};
    Require(bool(in),"receiver capture cannot be read");
    ReceiverAudit out{};
    unsigned seen=0,commandViews=0;
    std::string line;
    while (std::getline(in,line)) {
        unsigned long long recording=0;
        if (line.starts_with("[Window] mode=borderless-fullscreen client="))
            (void)std::sscanf(line.c_str(),"[Window] mode=borderless-fullscreen client=%ux%u",&out.width,&out.height);
        if (line.starts_with("[IVG] viewCommands ")) {
            unsigned long long fence=0;
            unsigned v=0,blocks=0,triangles=0;
            if (std::sscanf(line.c_str(),"[IVG] viewCommands recording=%llu fence=%llu view=%u blocks=%u triangles=%u",
                &recording,&fence,&v,&blocks,&triangles)==5&&recording==out.recording&&v<=out.sun.size()) {
                Require(fence!=0&&!(commandViews&(1u<<v)),"invalid same-recording view commands");
                commandViews|=1u<<v;
                if (v) {out.blocks[v-1]=blocks;out.triangles[v-1]=triangles;}
                else {out.colorBlocks=blocks;out.colorTriangles=triangles;}
            }
        }
        if (!line.starts_with("[IVGReceiver] ")) continue;
        unsigned cascades=0,index=0;
        double filter=0;
        if (std::sscanf(line.c_str(),"[IVGReceiver] recording=%llu cascades=%u texel=%lf filter=%lf terrainNormalOffset=%lf",
            &recording,&cascades,&out.texel,&filter,&out.terrainOffset)==5) {
            Require(out.recording==0&&recording!=0&&cascades==out.sun.size()&&out.texel>0&&out.texel<.01&&
                (filter==0||filter==2)&&out.terrainOffset>=0&&std::isfinite(out.terrainOffset),"unsupported receiver capture");
            out.recording=recording;
            continue;
        }
        char name[16]{};
        int start=0;
        Require(std::sscanf(line.c_str(),"[IVGReceiver] recording=%llu matrix=%15s index=%u values=%n",
            &recording,name,&index,&start)==3&&start>0&&recording==out.recording,"mismatched matrix recording");
        const std::string_view key(name);
        AuditMatrix* m=nullptr;
        unsigned bit=0;
        if (key=="model"&&index==0) {m=&out.model;bit=1;}
        else if (key=="view"&&index==0) {m=&out.view;bit=2;}
        else if (key=="projection"&&index==0) {m=&out.projection;bit=4;}
        else if (key=="sun"&&index<out.sun.size()) {m=&out.sun[index];bit=8u<<index;}
        Require(m&&!(seen&bit),"duplicate/unknown receiver matrix");
        seen|=bit;
        std::istringstream values(line.substr(static_cast<std::size_t>(start)));
        for (auto& row:m->m) for (auto& entry:row) Require(bool(values>>entry)&&std::isfinite(entry),"invalid receiver matrix value");
    }
    Require(out.recording&&seen==63&&commandViews==15,"incomplete receiver capture or same-recording commands");
    return out;
}

AuditPlane PullPlane(const AuditMatrix& map,const AuditPlane& plane) {
    AuditPlane pulled{};
    for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j) pulled[i]+=double(map.m[i][j])*plane[j];
    return pulled;
}

bool AuditOutside(const V::Bounds& b,const AuditPlane& q,double slack=1e-5) {
    return q[3]+q[0]*(q[0]>=0?b.high.x:b.low.x)+q[1]*(q[1]>=0?b.high.y:b.low.y)
        +q[2]*(q[2]>=0?b.high.z:b.low.z)<-slack;
}

AuditPlane AuditExtent(const V::Bounds& b) {
    return {std::max(std::abs(b.low.x),std::abs(b.high.x)),std::max(std::abs(b.low.y),std::abs(b.high.y)),
        std::max(std::abs(b.low.z),std::abs(b.high.z)),1.0};
}

// Independent corner oracle (the shader uses minimum support). A hit must
// agree for the whole bounds, including the roundoff and owner exclusions.
bool AuditHiddenByOpaqueWall(const V::OpaqueWallConstants& constants,const V::Bounds& bounds,std::uint32_t blockIndex) {
    const unsigned count=constants.header[0];
    if (!count||count>constants.walls.size()) return false;
    for (unsigned i=0;i<count;++i) {
        const auto& owners=constants.walls[i].owners;
        if (owners[0]==blockIndex||owners[1]==blockIndex) return false;
    }
    const auto extent=AuditExtent(bounds);
    for (unsigned i=0;i<count;++i) {
        bool entirelyInside=true;
        for (const auto& p:constants.walls[i].planes) {
            double guard=1.0;
            for (unsigned j=0;j<4;++j) guard+=std::abs(p[j])*extent[j];
            guard*=.0000225;
            for (float x:{bounds.low.x,bounds.high.x}) for (float y:{bounds.low.y,bounds.high.y})
                for (float z:{bounds.low.z,bounds.high.z})
                    entirelyInside&=double(p[0])*x+double(p[1])*y+double(p[2])*z+p[3]>guard;
            if (!entirelyInside) break;
        }
        if (entirelyInside) return true;
    }
    return false;
}

void OpaqueWallFixture() {
    using namespace DirectX;
    AuditMatrix clip{};
    XMStoreFloat4x4(&clip,XMMatrixPerspectiveFovLH(XM_PIDIV2,1.0f,.10f,100.0f));
    const XMFLOAT3 eye{0,0,0};
    V::OpaqueWall wall{{{{-3,-3,5},{-3,3,5},{3,3,5},{3,-3,5}}},{{10,20}}};
    V::OpaqueWallConstants occlusion{};
    Require(!V::BuildOpaqueWallConstants({},clip,eye,1000,1000,occlusion)&&!occlusion.header[0],"absent walls did not disable color culling");
    Require(V::BuildOpaqueWallConstants({&wall,1},clip,eye,1000,1000,occlusion)&&occlusion.header[0]==1,"clockwise opaque wall rejected");
    const V::Bounds hidden{{-.25f,-.25f,8},{.25f,.25f,9}};
    const V::Bounds nearEdge{{4.74f,-.1f,8},{4.79f,.1f,8.02f}};
    const V::Bounds nearWall{{-.25f,-.25f,5.039f},{.25f,.25f,6}};
    Require(AuditHiddenByOpaqueWall(occlusion,hidden,11),"wall failed to cover a fully hidden block");
    Require(!AuditHiddenByOpaqueWall(occlusion,nearEdge,11),"wall consumed the six-pixel edge margin");
    Require(!AuditHiddenByOpaqueWall(occlusion,nearWall,11),"wall consumed the depth margin");
    Require(!AuditHiddenByOpaqueWall(occlusion,hidden,10)&&!AuditHiddenByOpaqueWall(occlusion,hidden,20),"wall owner cleared from the draw");
    std::reverse(wall.corners.begin(),wall.corners.end());
    Require(!V::BuildOpaqueWallConstants({&wall,1},clip,eye,1000,1000,occlusion)&&!occlusion.header[0],"wrong wall winding admitted");
    std::reverse(wall.corners.begin(),wall.corners.end());
    for (auto& corner:wall.corners) corner[2]=.101f;
    Require(!V::BuildOpaqueWallConstants({&wall,1},clip,eye,1000,1000,occlusion)&&!occlusion.header[0],"near-plane wall admitted");
    std::puts("ISEKAI_IVG_OPAQUE_WALL_FIXTURE absent=keep edge=keep nearWall=keep nearClip=keep wrongWinding=keep owners=keep behind=reject");
}

struct OpaqueWallAudit {
    V::OpaqueWallConstants constants{};
    std::array<AuditPlane,4> color{},roundoff{};
    unsigned supportedWallHalves{};
    std::size_t sourceWalls{},baseBlocks{},baseTriangles{},hiddenBlocks{},hiddenTriangles{};
    void Count(const V::GeometryBlockView& block,std::uint32_t index) {
        const auto extent=AuditExtent(block.bounds);
        for (unsigned i=0;i<color.size();++i) {
            const double guard=std::inner_product(extent.begin(),extent.end(),roundoff[i].begin(),1.0)*.0000225;
            if (AuditOutside(block.bounds,color[i],guard)) return;
        }
        ++baseBlocks;baseTriangles+=block.triangleCount;
        const bool hidden=AuditHiddenByOpaqueWall(constants,block.bounds,index);
        for (unsigned i=0;i<constants.header[0];++i) for (unsigned half=0;half<2;++half) {
            if (constants.walls[i].owners[half]!=index) continue;
            Require(!hidden,"owner of a captured wall removed by a different wall");
            supportedWallHalves|=1u<<(i*2+half);
        }
        if (hidden) {++hiddenBlocks;hiddenTriangles+=block.triangleCount;}
    }
};

OpaqueWallAudit MakeOpaqueWallAudit(V::GeometryArchiveFile& source,const ReceiverAudit& audit) {
    using namespace DirectX;
    OpaqueWallAudit out;
    std::vector<V::OpaqueWall> walls;
    Require(V::BuildOpaqueWalls(source,walls)&&!walls.empty(),"source contained no proven opaque wall geometry");
    out.sourceWalls=walls.size();
    const auto model=XMLoadFloat4x4(&audit.model),view=XMLoadFloat4x4(&audit.view),projection=XMLoadFloat4x4(&audit.projection);
    AuditMatrix clip{},magnitude{};
    XMStoreFloat4x4(&clip,model*view*projection);
    const auto abs=[](XMMATRIX m) {for (auto& row:m.r) row=XMVectorAbs(row);return m;};
    XMStoreFloat4x4(&magnitude,abs(model)*abs(view)*abs(projection));
    XMFLOAT3 localEye{};
    XMStoreFloat3(&localEye,XMVector3TransformCoord(XMVectorZero(),XMMatrixInverse(nullptr,model*view)));
    Require(audit.width>0&&audit.height>0&&V::BuildOpaqueWallConstants({walls.data(),walls.size()},clip,localEye,
        static_cast<float>(audit.width),static_cast<float>(audit.height),out.constants),"recorded camera admitted no walls");
    Require(out.constants.header[0]==out.constants.walls.size(),"original captured camera did not fill the eight-wall budget");
    constexpr std::array<AuditPlane,4> clipPlanes{{{1,0,0,1},{-1,0,0,1},{0,1,0,1},{0,-1,0,1}}};
    for (unsigned i=0;i<clipPlanes.size();++i) {
        out.color[i]=PullPlane(clip,clipPlanes[i]);
        out.roundoff[i]=PullPlane(magnitude,clipPlanes[i<2?0:2]);
    }
    return out;
}

struct ReceiverSlice {
    std::array<AuditPlane,4> legacy{},roundoff{};
    std::vector<AuditPlane> footprint;
    std::size_t baseBlocks{},baseTriangles{},removedBlocks{},removedTriangles{},runtimeRemovedBlocks{},runtimeRemovedTriangles{};
    bool Outside(const V::Bounds& bounds,const std::vector<AuditPlane>& planes) const {
        return std::any_of(planes.begin(),planes.end(),[&](const auto& p){return AuditOutside(bounds,p);});
    }
    void Count(const V::GeometryBlockView& block,std::span<const std::array<float,4>> runtimePlanes) {
        const auto& b=block.bounds;
        const AuditPlane extent{std::max(std::abs(b.low.x),std::abs(b.high.x)),std::max(std::abs(b.low.y),std::abs(b.high.y)),
            std::max(std::abs(b.low.z),std::abs(b.high.z)),1.0};
        for (unsigned i=0;i<legacy.size();++i) {
            const double guard=(std::inner_product(extent.begin(),extent.end(),roundoff[i].begin(),1.0))*.0000225;
            if (AuditOutside(b,legacy[i],guard)) return;
        }
        ++baseBlocks;baseTriangles+=block.triangleCount;
        const bool rejectedByAudit=Outside(block.bounds,footprint);
        if (rejectedByAudit) {++removedBlocks;removedTriangles+=block.triangleCount;}
        // Independently enumerate each AABB corner instead of duplicating the
        // shader's selected support corner. Mirror its positive float guard.
        bool rejectedByRuntime=false;
        Require(runtimePlanes.size()<=V::ReceiverCullConstants::PlaneLimit,"runtime plane limit exceeded");
        for (const auto& plane:runtimePlanes) {
            double guard=1.0;
            for (unsigned i=0;i<4;++i) {
                Require(std::isfinite(plane[i]),"runtime emitted a non-finite receiver plane");
                guard+=std::abs(plane[i])*extent[i];
            }
            guard*=.0000225;
            double maxSupport=-std::numeric_limits<double>::infinity();
            for (unsigned corner=0;corner<8;++corner) {
                const double x=corner&1?b.high.x:b.low.x,y=corner&2?b.high.y:b.low.y,z=corner&4?b.high.z:b.low.z;
                maxSupport=std::max(maxSupport,plane[0]*x+plane[1]*y+plane[2]*z+plane[3]);
            }
            rejectedByRuntime|=maxSupport < -guard;
        }
        if (rejectedByRuntime) {
            Require(rejectedByAudit,"capped runtime rejected a block retained by the original receiver proof");
            ++runtimeRemovedBlocks;runtimeRemovedTriangles+=block.triangleCount;
        }
    }
};

ReceiverSlice MakeReceiverSlice(const ReceiverAudit& audit,const AuditMatrix& light,double normalOffset) {
    using namespace DirectX;
    Require(light._14==0&&light._24==0&&light._34==0&&light._44==1,"not an orthographic shadow transform");
    AuditMatrix worldClip{},localLight{},inverseLight{},lightMagnitude{};
    auto sun=XMLoadFloat4x4(&light),model=XMLoadFloat4x4(&audit.model);
    XMStoreFloat4x4(&worldClip,XMLoadFloat4x4(&audit.view)*XMLoadFloat4x4(&audit.projection));
    XMStoreFloat4x4(&localLight,model*sun);
    XMVECTOR det{};
    XMStoreFloat4x4(&inverseLight,XMMatrixInverse(&det,sun));
    Require(std::isfinite(XMVectorGetX(det))&&XMVectorGetX(det)!=0,"singular shadow transform");
    for (auto& row:model.r) row=XMVectorAbs(row);
    for (auto& row:sun.r) row=XMVectorAbs(row);
    XMStoreFloat4x4(&lightMagnitude,model*sun);
    constexpr std::array<AuditPlane,6> clipPlanes{{{1,0,0,1},{-1,0,0,1},{0,1,0,1},{0,-1,0,1},{0,0,1,0},{0,0,-1,1}}};
    ReceiverSlice out;
    std::vector<AuditPlane> constraints{{0,0,1,0},{0,0,-1,1}};
    for (unsigned i=0;i<clipPlanes.size();++i) {
        auto world=PullPlane(worldClip,clipPlanes[i]);
        const auto len=std::hypot(world[0],world[1],world[2]);
        if (len<1e-10) {Require(world[3]>=0,"degenerate camera plane");continue;}
        // Support of a ball around the unshifted receiver. Extra 2cm guards
        // matrix replay round-off at the existing large world origin.
        world[3]+=(normalOffset+.02)*len;
        constraints.push_back(PullPlane(inverseLight,world));
        if (i<4) {
            out.legacy[i]=PullPlane(localLight,clipPlanes[i]);
            const AuditPlane magnitude=i<2?clipPlanes[0]:clipPlanes[2];
            out.roundoff[i]=PullPlane(lightMagnitude,magnitude);
        }
    }
    const auto emit=[&](AuditPlane p){
        const auto len=std::hypot(p[0],p[1]);
        if (len<1e-10) return; // skip uncertain constant constraints conservatively
        for (auto& v:p) v/=len;
        p[2]=0;
        const double padding=audit.texel*12.0; // six texels in [-1,1] NDC
        p[3]+=padding*(std::abs(p[0])+std::abs(p[1]));
        out.footprint.push_back(PullPlane(localLight,p));
    };
    // Eliminate receiver Z from the convex frustum+light-depth constraints.
    for (const auto& positive:constraints) {
        if (std::abs(positive[2])<1e-10) {auto p=positive;p[3]+=std::abs(p[2]);emit(p);}
        else if (positive[2]>0) for (const auto& negative:constraints) if (negative[2]<-1e-10) {
            AuditPlane p{};
            for (unsigned j=0;j<4;++j) p[j]=positive[2]*negative[j]-negative[2]*positive[j];
            emit(p);
        }
    }
    return out;
}

V::ReceiverCullConstants CheckRuntimeReceiverInputs(const ReceiverAudit& audit) {
    const float normalOffset=static_cast<float>(std::max(.3375,1.35*audit.terrainOffset));
    const float texel=static_cast<float>(audit.texel);
    const auto build=[&](const AuditMatrix& model,const AuditMatrix* sun,unsigned count,float offset,float shadowTexel,
        V::ReceiverCullConstants& out){
        return V::BuildReceiverFootprint(model,audit.view,audit.projection,sun,count,offset,shadowTexel,out);
    };
    V::ReceiverCullConstants accepted{},rejected{};
    const std::array<std::uint32_t,4> bypass{};
    Require(build(audit.model,audit.sun.data(),3,normalOffset,texel,accepted)&&
        !accepted.counts[0]&&!accepted.counts[3]&&accepted.counts[1]&&accepted.counts[2]&&
        accepted.counts[1]<=V::ReceiverCullConstants::PlaneLimit&&accepted.counts[2]<=V::ReceiverCullConstants::PlaneLimit,
        "recorded camera did not yield bounded middle/far planes only");
    rejected=accepted;
    Require(!build(audit.model,nullptr,3,normalOffset,texel,rejected)&&rejected.counts==bypass,"missing light did not clear runtime footprint");
    rejected=accepted;
    Require(!build(audit.model,audit.sun.data(),2,normalOffset,texel,rejected)&&rejected.counts==bypass,"unsupported cascade count accepted");
    rejected=accepted;
    const float nan=std::numeric_limits<float>::quiet_NaN();
    Require(!build(audit.model,audit.sun.data(),3,nan,texel,rejected)&&rejected.counts==bypass,"non-finite receiver offset accepted");
    rejected=accepted;
    Require(!build(audit.model,audit.sun.data(),3,normalOffset,0,rejected)&&rejected.counts==bypass,"invalid shadow texel accepted");
    auto badSun=audit.sun;
    badSun[1]._34=1.f; // perspective light is not the current orthographic sun path
    Require(build(audit.model,badSun.data(),3,normalOffset,texel,rejected)&&rejected.counts[1]==0&&
        rejected.counts[2]==accepted.counts[2]&&rejected.planes[2]==accepted.planes[2],"non-orthographic light altered or disabled the valid cascade");
    badSun[2]._21=nan;
    Require(!build(audit.model,badSun.data(),3,normalOffset,texel,rejected)&&rejected.counts==bypass,"non-finite light survived fail-closed admission");
    return accepted;
}

void CheckIndexedArchive(const wchar_t* archive,const wchar_t* source,const wchar_t* receiverPath)
{
    std::ifstream glb(std::filesystem::path(source),std::ios::ate|std::ios::binary);
    const auto fileBytes=glb.tellg();
    Require(bool(glb)&&fileBytes>0&&fileBytes<=MAXDWORD,"source GLB length");
    std::vector<std::uint8_t> sourceBytes(static_cast<std::size_t>(fileBytes));
    Require(bool(glb.seekg(0).read(reinterpret_cast<char*>(sourceBytes.data()),fileBytes)),"source GLB read");
    V::GeometryDigest digest{};
    Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,sourceBytes.data(),static_cast<ULONG>(sourceBytes.size()),
        digest.data(),static_cast<ULONG>(digest.size()))==0,"archive source hash");
    V::GeometryArchiveFile file;
    Require(file.Open(archive,digest,UINT32_MAX)==V::GeometryPageError::None,"source-bound IVG archive rejected");
    const auto& directory=file.Directory();
    ReceiverAudit receiver{};
    OpaqueWallAudit walls{};
    std::array<ReceiverSlice,3> slices;
    V::ReceiverCullConstants runtimeReceiver{};
    if (receiverPath) {
        receiver=ReadReceiverAudit(receiverPath);
        Require(std::none_of(directory.nodes.begin(),directory.nodes.end(),[](const auto& n){return n.childCount&&n.blockCount;}),
            "receiver replay requires a fully expanded leaf-only cut");
        walls=MakeOpaqueWallAudit(file,receiver);
        runtimeReceiver=CheckRuntimeReceiverInputs(receiver);
        for (unsigned i=0;i<slices.size();++i)
            slices[i]=MakeReceiverSlice(receiver,receiver.sun[i],std::max(.3375,1.35*receiver.terrainOffset));
    }
    std::vector<V::Bounds> verifiedBounds;
    verifiedBounds.reserve(directory.blockOwner.size());
    std::size_t count=0;
    for (std::uint32_t page=0;page<directory.pages.size();++page) {
        std::vector<std::uint8_t> bytes;
        std::vector<V::GeometryBlockView> blocks;
        Require(file.ReadPage(page,bytes)==V::GeometryPageError::None&&
            V::ReadGeometryPage(directory,page,bytes,blocks)==V::GeometryPageError::None,"indexed page unreadable");
        std::size_t cursor=V::PageDetail::PageHeaderBytes;
        for (const auto& block:blocks) {
            Require(bytes.data()+cursor+V::PageDetail::BlockHeaderBytes==block.vertices.data(),"resident index offset diverged");
            const auto packed=V::PageDetail::Read32(bytes,cursor+8);
            cursor=V::PageDetail::Align4(cursor+V::PageDetail::BlockHeaderBytes+
                (packed&65535u)*V::GeometryVertexWords*4+(packed>>16)*3);
            verifiedBounds.push_back(block.bounds);
            if (receiverPath) walls.Count(block,static_cast<std::uint32_t>(count));
            ++count;
            if (receiverPath) for (unsigned i=0;i<slices.size();++i)
                slices[i].Count(block,{runtimeReceiver.planes[i].data(),runtimeReceiver.counts[i]});
        }
        Require(cursor==bytes.size(),"resident index ended before complete page");
    }
    VerifyVisibility(directory,verifiedBounds);
    std::printf("ISEKAI_IVG_INDEXED_ARCHIVE sourceBound=1 verifiedOffsets=%zu\n",count);
    if (receiverPath) for (unsigned i=0;i<slices.size();++i) {
        const auto& s=slices[i];
        Require(s.baseBlocks==receiver.blocks[i]&&s.baseTriangles==receiver.triangles[i],"offline legacy mask disagrees with native commands");
        std::printf("ISEKAI_IVG_RECEIVER_FOOTPRINT recording=%llu cascade=%u planes=%zu legacyBlocks=%zu legacyTriangles=%zu removedBlocks=%zu removedTriangles=%zu\n",
            receiver.recording,i+1,s.footprint.size(),s.baseBlocks,s.baseTriangles,s.removedBlocks,s.removedTriangles);
        Require(i==0?s.runtimeRemovedBlocks==0&&s.runtimeRemovedTriangles==0:
            s.runtimeRemovedBlocks>0&&s.runtimeRemovedTriangles>0&&s.runtimeRemovedTriangles<s.baseTriangles,
            "runtime receiver replay did not preserve near and reduce both later cascades");
        std::printf("ISEKAI_IVG_RECEIVER_RUNTIME_REPLAY recording=%llu cascade=%u planes=%u checkedBlocks=%zu removedBlocks=%zu removedTriangles=%zu remainingTriangles=%zu\n",
            receiver.recording,i+1,runtimeReceiver.counts[i],s.baseBlocks,s.runtimeRemovedBlocks,s.runtimeRemovedTriangles,s.baseTriangles-s.runtimeRemovedTriangles);
    }
    if (receiverPath) {
        Require(walls.baseBlocks==receiver.colorBlocks&&walls.baseTriangles==receiver.colorTriangles,
            "offline original camera cull disagrees with native commands");
        Require(walls.hiddenBlocks>0&&walls.hiddenTriangles>0&&walls.hiddenTriangles<walls.baseTriangles,
            "recorded camera did not prove a strict nontrivial color cut");
        const unsigned supportMask=(1u<<(2*walls.constants.header[0]))-1u;
        Require(walls.supportedWallHalves==supportMask,"captured view did not retain all active source wall halves");
        std::printf("ISEKAI_IVG_OPAQUE_WALL_AUDIT recording=%llu size=%ux%u sourceWalls=%zu activeWalls=%u pinnedWallHalves=%d legacyColorBlocks=%zu legacyColorTriangles=%zu hiddenColorBlocks=%zu hiddenColorTriangles=%zu keptColorBlocks=%zu keptColorTriangles=%zu\n",
            receiver.recording,receiver.width,receiver.height,walls.sourceWalls,walls.constants.header[0],std::popcount(walls.supportedWallHalves),walls.baseBlocks,walls.baseTriangles,
            walls.hiddenBlocks,walls.hiddenTriangles,walls.baseBlocks-walls.hiddenBlocks,walls.baseTriangles-walls.hiddenTriangles);
    }

    // Offline diagnostic only. Test whether the importer's primitive-local
    // vertex identity prevents true LODs. This deliberately never writes an
    // archive or changes the cooker's production seam policy.
    CgltfModelData model;
    V::StaticCookInput input;
    Require(model.LoadGLB(source,false,true)&&V::ExtractStaticCgltf(model,input),"cannot inspect original GLB topology");
    using MaterialCorner=std::pair<std::uint32_t,V::CookVertexKey>;
    std::map<MaterialCorner,std::uint32_t> exact;
    auto trial=input.triangles;
    bool alias=false;
    for (auto& face:trial) for (auto& index:face.vertices) {
        const auto [found,added]=exact.try_emplace({face.material,V::ExactCookVertexKey(input.vertices[index])},index);
        alias|=!added&&found->second!=index;
        index=found->second;
    }
    const auto originalEdges=V::LodDetail::Edges(input.triangles),trialEdges=V::LodDetail::Edges(trial);
    const auto smooth=[&](const auto& edges,const auto& faces){
        const auto eligible=[&](auto ring,std::uint32_t forward) {
            if (ring.size()!=2||forward!=1||faces[ring[0].face].material!=faces[ring[1].face].material) return false;
            const auto a=V::LodDetail::Normal(faces[ring[0].face],input.positions),b=V::LodDetail::Normal(faces[ring[1].face],input.positions);
            using V::LodDetail::Dot;
            return Dot(a,b)>=V::HierarchyLimits{}.sharpEdgeCosine*std::sqrt(Dot(a,a)*Dot(b,b));
        };
        std::vector<bool> pinned(input.positions.size());
        std::size_t links=0,unlocked=0;
        V::LodDetail::ForEachEdge(edges,[&](auto ring,std::uint32_t forward) {
            if (eligible(ring,forward)) ++links;
            else pinned[ring[0].lo]=pinned[ring[0].hi]=true;
        });
        V::LodDetail::ForEachEdge(edges,[&](auto ring,std::uint32_t forward) {
            if ((!pinned[ring[0].lo]||!pinned[ring[0].hi])&&eligible(ring,forward)) ++unlocked;
        });
        return std::pair{links,unlocked};
    };
    V::BuildResult leaves;
    V::LodHierarchy hierarchy;
    if (alias) {
        Require(V::BuildLeaves(input.positions,trial,leaves)==V::Error::None,"cannot compare identity-only topology");
        V::CompactNearbyLeaves(leaves);
        Require(V::BuildHierarchy(input.positions,trial,leaves,hierarchy)==V::HierarchyError::None,
            "trial topology breaks hierarchy boundary constraints");
    }
    const auto parents=std::count_if(directory.nodes.begin(),directory.nodes.end(),[](const auto& node){return node.childCount!=0;});
    const auto stored=std::count_if(directory.nodes.begin(),directory.nodes.end(),[](const auto& node){return node.childCount!=0&&node.blockCount!=0;});
    const auto [origLinks,origUnlocked]=smooth(originalEdges,input.triangles);
    const auto [trialLinks,trialUnlocked]=smooth(trialEdges,trial);
    std::printf("ISEKAI_IVG_TOPOLOGY_DIAGNOSTIC triangles=%zu storedParents=%zu drawableParents=%zu aliasTrial=%u smoothEdgesOrig=%zu smoothEdgesTrial=%zu unlockedEdgesOrig=%zu unlockedEdgesTrial=%zu trialDrawableParents=%u\n",
        input.triangles.size(),static_cast<std::size_t>(parents),static_cast<std::size_t>(stored),alias?1u:0u,
        origLinks,trialLinks,origUnlocked,trialUnlocked,hierarchy.simplifiedNodes);
}
}

int wmain(int argc,wchar_t** argv)
{
    try {
        StaticInstanceLayoutFixture();
        Fixture();
        EarlyUnionBoundsFixture();
        ProjectedErrorFixture();
        OpaqueWallFixture();
        ResidencyFixture();
        std::puts("ISEKAI_OWN_CLUSTER_FIXTURES passed");
        LodFixture();
        if ((argc==4||argc==5)&&std::wstring_view(argv[1])==L"--indexed-archive") CheckIndexedArchive(argv[2],argv[3],argc==5?argv[4]:nullptr);
        else if (argc>1) {
            const auto work=TestOutputDirectory();
            for (int i=1;i<argc;++i) TestGlb(argv[i],work/("fixture-"+std::to_string(i)+".ivg"));
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr,"Failed: %s\n",e.what());
        return 1;
    }
    return 0;
}
