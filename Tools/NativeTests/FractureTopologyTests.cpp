#include "../../FractureTopology.h"
#include <cstdio>
#include <cstdlib>
#include <tuple>

namespace {
using namespace Fracture;
using U=std::uint32_t;
using Boxes=std::vector<Box>;
using Link=std::tuple<U,U,U>;

void Check(bool ok,const char* why) {
    if(!ok) { std::fprintf(stderr,"FractureTopology FAIL: %s\n",why); std::exit(1); }
}
bool Near(float a,float b) { return std::fabs(a-b)<.00001f; }
bool Same(V a,V b) { return Near(a.x,b.x)&&Near(a.y,b.y)&&Near(a.z,b.z); }
bool Same(Box a,Box b) { return Same(a.lo,b.lo)&&Same(a.hi,b.hi); }
Brick Make(Box bounds,float cell=1.f) {
    Brick brick;
    Check(brick.Reset(bounds,cell),"fixture reset");
    return brick;
}
float Slope(const Tile& tile,float x,float z) {
    Check(tile.level==0,"anchored an elevated tile");
    return .125f*x-.25f*z+.5f;
}

void Coordinates() {
    // Independent dimensions: ceil((3.125,2.25,1.75) / .5) = (7,5,4).
    const Brick rock=Make({{-3.25f,-1,4.5f},{-.125f,1.25f,6.25f}},.5f);
    const Brick cap=Make({{3,4,5},{4,5,6}});
    Topology t;
    Check(t.Build({{rock,0},{cap,3},{cap,0}},Slope),"layout");
    Check(t.tiles.size()==3 && t.total==142 && t.clusters==14,"cell/cluster totals");
    const auto& a=t.tiles[0];
    Check(a.count==140 && a.n.x==7 && a.n.y==5 && a.n.z==4 &&
          Same(a.pitch,{3.125f/7,.45f,.4375f}),"anisotropic pitch");
    Check(t.tiles[1].base==140 && t.tiles[1].cluster==12 && t.tiles[2].base==141 &&
          Topology::Index(t.tiles[2],0,0,0)==141 && t.tiles[2].foot==28 &&
          t.anchors.size()==29,"base, group and anchor prefixes");
    Check(t.work.size()==4 && t.work[0].tile==0 && t.work[0].begin==0 &&
          t.work[1].tile==0 && t.work[1].begin==128 && t.work[2].tile==1 &&
          t.work[2].begin==0 && t.work[3].tile==2 && t.work[3].begin==0,"partial dispatch block");
    for(U i=0;i<140;++i) {
        const U x=i%7,z=(i/7)%4,y=i/28;
        Check(Topology::Index(a,x,y,z)==i,"X-Z-Y packing");
        const Box cell=rock.At(i);
        const V center{-3.25f+(x+.5f)*3.125f/7,-1.f+(y+.5f)*.45f,4.5f+(z+.5f)*.4375f};
        Check(Same(center,cell.Center()) && cell.Contains(center),"recover cell centre");
        Check(Near(t.anchors[x+7*z],.125f*center.x-.25f*center.z+.5015f),"column anchor");
    }
    Check(Same(rock.At(139).hi,rock.Bounds().hi) && !rock.At(140).Valid(),"last corner and past-end");
    Check(Near(t.anchors[28],.125f*3.5f-.25f*5.5f+.5015f),"second base anchor");
}

// Exhaustively enumerate physical cells. Deliberately do not use Touch,
// Topology::Index, Bonded or the packed tile extents for this oracle.
bool Contact(Box a,Box b) {
    unsigned broad=0;
    const auto axis=[&](float l,float r,float u,float v) {
        const double depth=double((std::min)(r,v))-(std::max)(l,u);
        if(depth>.0015) ++broad;
        return depth>=-.0015;
    };
    return axis(a.lo.x,a.hi.x,b.lo.x,b.hi.x) && axis(a.lo.y,a.hi.y,b.lo.y,b.hi.y) &&
           axis(a.lo.z,a.hi.z,b.lo.z,b.hi.z) && broad>=2;
}

void Pair(const Brick& a,const Brick& b,U la,U lb,bool inactive=false) {
    Topology t;
    Check(t.Build({{a,la},{b,lb,inactive}},Slope),"pair build");
    Check(t.tiles[1].mask==U(inactive),"retired mask");
    std::vector<Link> actual,expected;
    for(auto k:t.bonds) actual.emplace_back(k.a,k.b,k.levels);
    if(!inactive)for(U i=0;i<a.Size();++i)for(U j=0;j<b.Size();++j) {
        if(!Contact(a.At(i),b.At(j)))continue;
        const U other=a.Size()+j;
        if(la<=lb) expected.emplace_back(i,other,la+4*lb);
        else expected.emplace_back(other,i,lb+4*la);
    }
    std::sort(actual.begin(),actual.end());
    std::sort(expected.begin(),expected.end());
    if(actual!=expected) {
        std::fprintf(stderr,"pair x=[%.9g,%.9g] x=[%.9g,%.9g] levels=%u,%u actual=%zu expected=%zu\n",
            a.Bounds().lo.x,a.Bounds().hi.x,b.Bounds().lo.x,b.Bounds().hi.x,
            la,lb,actual.size(),expected.size());
        Check(false,"directed cross-tile links differ from exhaustive cell pairs");
    }
}
void Interfaces() {
    const Brick a=Make({{0,0,0},{2,2,2}});
    for(const V offset:std::array<V,7>{{{2,0,0},{0,2,0},{0,0,2},{2,2,0},
                                       {2,2,2},{2.0014f,0,0},{2.0016f,0,0}}}) {
        const Brick b=Make({offset,offset+V{2,2,2}});
        Pair(a,b,0,3);
        Pair(b,a,3,0);
    }
    const Brick overlap=Make({{.25f,.25f,.25f},{1.75f,1.75f,1.75f}},.5f);
    Pair(a,overlap,2,2);
    Pair(overlap,a,1,0);
    Pair(overlap,a,2,1,true);
    // The exact outer boundary is -2.5499999523f. Reconstructing it by
    // adding the pitch twice moves it just beyond the 1.5 mm weld tolerance.
    const Brick thin=Make({{-3.25f,0,0},{-2.55f,1,1}},.5f);
    const Brick near=Make({{-2.5485f,0,0},{-2.f,1,1}});
    Pair(thin,near,0,1);
    Pair(near,thin,1,0);
    // The middle tile touches both neighbors. A retired bridge must
    // disappear from both directions without renumbering the remaining cells.
    const Brick first=Make({{-1,0,0},{0,1,1}});
    const Brick next=Make({{0,0,0},{1,1,1}});
    const Brick last=Make({{1,0,0},{2,1,1}});
    Topology t;
    Check(t.Build({{last,3},{next,2},{first,0}},Slope) && t.bonds.size()==2,
          "reverse-ordered two-stage bridge");
    Check(t.Build({{last,3},{next,2,true},{first,0}},Slope) && t.bonds.empty() &&
          t.total==3 && t.tiles[2].base==2,"retired middle tile or stale bonds");
    Check(!t.Build({},Slope) && !t.Build({{first,4}},Slope) && !t.Build({{Brick{},0}},Slope),
          "invalid layout");
    const auto cleared=[&] {
        return t.tiles.empty() && t.anchors.empty() && t.bonds.empty() && t.work.empty() &&
               t.total==0 && t.clusters==0;
    };
    const auto inf=std::numeric_limits<float>::infinity();
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    for(V pitch:std::array<V,4>{{{0,1,1},{1,-1,1},{1,1,inf},{nan,1,1}}}) {
        Layout bad(next,1);
        bad.pitch=pitch;
        Check(!t.Build({{first,0},bad},Slope) && cleared(),"bad pitch left a usable prefix");
    }
    Check(!t.Build({{first,0},{a,0}},[&](const Tile& tile,float x,float z) {
        return tile.source==1 && z>1.f ? inf : Slope(tile,x,z);
    }) && cleared(),"late non-finite anchor leaked partial work or columns");
    Check(t.Build({{first,0}},Slope) && t.total==1 && t.work.size()==1 && t.anchors.size()==1,
          "rebuild after error");
    Heightfield field{{-2.f,3.f,4.f},.25f,2,3,{1,0,-1,.5f,2,1}};
    Check(field.Valid(),"rectangular heightfield");
    field.heights.back()=nan;
    Check(!field.Valid(),"invalid terrain sample");
    field.heights.pop_back();
    Check(!field.Valid(),"truncated terrain");
}

unsigned Covers(const Boxes& boxes,V center) {
    return unsigned(std::count_if(boxes.begin(),boxes.end(),[&](Box b){return b.Contains(center);}));
}
void Verify(const Brick& b,const std::vector<U>& removed,const Boxes& rubble,U revision) {
    Check(b.Revision()==revision,"revision advanced incorrectly");
    Boxes solid,empty;
    b.Boxes(true,solid);
    b.Boxes(false,empty);
    double volume=0;
    for(const auto box:rubble) {
        Check(box.Valid(),"invalid rubble");
        const auto s=box.Span();
        volume+=double(s.x)*s.y*s.z;
    }
    Check(std::abs(volume-removed.size()*.125)<.00001,"rubble volume");
    for(U i=0;i<b.Size();++i) {
        const bool gone=std::find(removed.begin(),removed.end(),i)!=removed.end();
        const V center{-1.f+.5f*(i%4)+.25f,-1.f+.5f*(i/16)+.25f,-1.f+.5f*((i/4)%4)+.25f};
        Check(b.Occupied(center)==!gone && Covers(solid,center)==unsigned(!gone) &&
              Covers(empty,center)==unsigned(gone) && Covers(rubble,center)==unsigned(gone),
              "occupancy, collision and rubble disagree");
    }
}
void Publish() {
    const Brick plain=Make({{-1,-1,-1},{1,1,1}},.5f);
    Brick b=plain, other=plain;
    std::vector<U> ids{37,21,16,20,5,1,17,0,4};
    Boxes rubble,permuted;
    Check(!b.Publish({1,1},rubble) && !b.Publish({1,64},rubble),"invalid first transaction accepted");
    Verify(b,{},rubble,0);
    Check(b.Publish(ids,rubble),"unordered removal");
    Verify(b,ids,rubble,1);
    std::reverse(ids.begin(),ids.end());
    Check(other.Publish(ids,permuted) && permuted.size()==rubble.size(),"order-dependent fragmentation");
    for(std::size_t i=0;i<rubble.size();++i)
        Check(Same(rubble[i],permuted[i]),"order-dependent merged extents");
    Verify(other,ids,permuted,1);
    Check(b.Publish({},rubble),"empty transaction must succeed");
    Check(!b.Publish(ids,rubble),"consumed IDs must reject replay without changing state");
    Check(!b.Publish({2,2},rubble) && !b.Publish({2,17},rubble) &&
          !b.Publish({2,std::numeric_limits<U>::max()},rubble),"partially invalid transaction accepted");
    Check(rubble.size()==permuted.size(),"failed publication changed output size");
    for(std::size_t i=0;i<rubble.size();++i)
        Check(Same(rubble[i],permuted[i]),"failed publication changed earlier output");
    Verify(b,ids,rubble,1);
    Check(b.Publish({63,2},rubble),"unconsumed IDs lost after failure");
    ids.insert(ids.end(),{2,63});
    Verify(b,ids,rubble,2);
    Verify(plain,{},Boxes{},0);
    std::vector<U> rest;
    for(U i=0;i<64;++i)if(std::find(ids.begin(),ids.end(),i)==ids.end())rest.push_back(i);
    Check(b.Publish(rest,rubble),"complete removal");
    ids.insert(ids.end(),rest.begin(),rest.end());
    Verify(b,ids,rubble,3);
}
} // namespace

int main() {
    Coordinates();
    Interfaces();
    Publish();
    std::puts("FractureTopology: 3D coordinates, stage bonds, anchors, retired tiles and atomic publication passed");
}
