#pragma once
// Local metres. D3D-independent packing shared by terrain, masonry and
// destructible props. Coordinates use the exact nonuniform brick pitch.
#include "FractureVolume.h"
#include <array>
#include <numeric>
#include <utility>

namespace Fracture {
struct Layout {
    Box b;
    V pitch;
    Brick::Shape n;
    std::uint32_t level;
    bool retired; // originally empty geometry never carries load
    std::uint32_t structure=0; // 0: continuous masonry, otherwise independent load frame
    Layout(const Brick& v,unsigned l,bool gone=false)
        : b(v.Bounds()),pitch(v.Pitch()),n(v.Dimensions()),level(l),retired(gone) {}
};
struct Tile {
    V lo; std::uint32_t base;
    V pitch; std::uint32_t cluster;
    V hi; std::uint32_t level;
    Brick::Shape n; std::uint32_t count;
    std::uint32_t foot,mask,source,unused;
};
struct Bond { std::uint32_t a,b,levels,pad; };
struct Block { std::uint32_t tile,begin; };
struct Heightfield {
    V lower{};
    float pitch=1.f;
    unsigned nx=0,nz=0;
    std::vector<float> heights;
    // AI_NAV_CROWN_ELEMENTS. What lies on the ground, by the same samples; all
    // empty until there is any. cover: how much higher everything stands on it
    // (ice and what is strewn over it). raise: how much higher the bed of the
    // water is. grip: 0 the ground itself, 1 ice, 2 and 3 ice under soil.
    std::vector<float> cover,raise;
    std::vector<std::uint8_t> grip;
    bool Valid() const {
        return Finite(lower) && std::isfinite(pitch)&&pitch>0.f&&nx>1&&nz>1&&
            heights.size()==std::size_t(nx)*nz&&std::all_of(heights.begin(),heights.end(),[](float f){return std::isfinite(f);});
    }
    // Same diagonal as Jolt's HeightFieldShape and the device surface.
    // Coordinates are clamped only for interpolation at the outer seam.
    float Sample(float x,float z) const {
        const float fx=std::clamp((x-lower.x)/pitch,0.f,float(nx-1));
        const float fz=std::clamp((z-lower.z)/pitch,0.f,float(nz-1));
        const unsigned u=std::min(unsigned(fx),nx-2),v=std::min(unsigned(fz),nz-2);
        const float a=fx-u,b=fz-v;
        const auto index=u+v*nx;
        const auto between=[&](const std::vector<float>& of){
            const auto* p=of.data()+index;
            const float value=b>=a?(p[nx+1]-p[nx])*a+(p[nx]-p[0])*b:
                (p[1]-p[0])*a+(p[nx+1]-p[1])*b;
            return p[0]+value;
        };
        const float ground=lower.y+between(heights);
        return cover.empty()?ground:ground+between(cover);
    }
};
static_assert(sizeof(Tile)==80 && sizeof(Bond)==16 && sizeof(Block)==8);
struct Topology {
    using U=std::uint32_t;
    std::vector<Tile> tiles;
    std::vector<Bond> bonds;
    std::vector<Block> work;
    std::vector<float> anchors;
    U total=0,clusters=0;
    static constexpr U BlockSize=128,Group=3;
    static constexpr float epsilon=.0015f;
    static U Index(const Tile& t,U x,U y,U z) {
        return t.base+x+t.n.x*(z+t.n.z*y);
    }
    // Visit only contact slabs. Intersecting boxes overlap several cells;
    // matching the closest centre alone would miss a diagonal load path.
    template<class Func>
    static void Touch(const Tile& t,Box b,Func f) {
        constexpr float pad=epsilon*1.05f;
        const auto from=[&](float d,float p,U n) {return U(std::clamp(int(std::floor((d-pad)/p)),0,int(n-1)));};
        const auto to=[&](float d,float p,U n) {return U(std::clamp(int(std::floor((d+pad)/p)),0,int(n-1)));};
        V a=b.lo-t.lo,q=b.hi-t.lo;
        const auto l=t.lo,s=t.pitch;
        U x1=to(q.x,s.x,t.n.x),y1=to(q.y,s.y,t.n.y),z1=to(q.z,s.z,t.n.z);
        for(U y=from(a.y,s.y,t.n.y);y<=y1;++y)
        for(U z=from(a.z,s.z,t.n.z);z<=z1;++z)
        for(U x=from(a.x,s.x,t.n.x);x<=x1;++x) {
            const V start{l.x+x*s.x,l.y+y*s.y,l.z+z*s.z};
            const Box cell{start,{x+1==t.n.x?t.hi.x:l.x+(x+1)*s.x,
                y+1==t.n.y?t.hi.y:l.y+(y+1)*s.y,z+1==t.n.z?t.hi.z:l.z+(z+1)*s.z}};
            if(Bonded(cell,b))f(Index(t,x,y,z),cell);
        }
    }
    static bool Bonded(Box a,Box b) {
        const auto d=Min(a.hi,b.hi)-Max(a.lo,b.lo);
        return d.x>=-epsilon && d.y>=-epsilon && d.z>=-epsilon &&
            unsigned(d.x>epsilon)+unsigned(d.y>epsilon)+unsigned(d.z>epsilon)>=2u;
    }

    template<class Floor>
    bool Build(const std::vector<Layout>& src,Floor floor) {
        *this=Topology();
        if(src.empty()||src.size()>65535u)return false;
        for(const auto& v:src) {
            const std::uint64_t count=static_cast<std::uint64_t>(v.n.x)*v.n.y*v.n.z;
            if(!v.b.Valid()||v.level>3||count==0||count>(1u<<22)||total+count>(1u<<26)||
               !Finite(v.pitch)||v.pitch.x<=0||v.pitch.y<=0||v.pitch.z<=0) {
                *this=Topology();
                return false;
            }
            Tile t{v.b.lo,total,v.pitch,clusters,v.b.hi,v.level,v.n,U(count),
                U(anchors.size()),v.retired?1u:0u,U(tiles.size()),v.structure};
            for(U i=0;i<t.count;i+=BlockSize)work.push_back({t.source,i});
            total+=t.count;
            clusters+=((v.n.x+2)/3)*((v.n.y+2)/3)*((v.n.z+2)/3);
            if(t.level==0) {
                // One anchor height per column rather than one bit per voxel.
                for(U z=0;z<v.n.z;++z)for(U x=0;x<v.n.x;++x) {
                    float level=floor(t,t.lo.x+(x+.5f)*t.pitch.x,t.lo.z+(z+.5f)*t.pitch.z);
                    if(!std::isfinite(level)) {*this=Topology();return false;}
                    anchors.push_back(level+epsilon);
                }
            }
            tiles.push_back(t);
        }
        // Partition first, so a new neighbourhood doesn't add a quadratic
        // contact search to every previous courtyard. Preserve source ids.
        std::vector<U> sorted(tiles.size());
        std::iota(sorted.begin(),sorted.end(),0u);
        std::stable_sort(sorted.begin(),sorted.end(),[&](U a,U b){return tiles[a].unused<tiles[b].unused;});
        for(size_t m=0;m<sorted.size();++m) for(size_t j=m+1;j<sorted.size();++j) {
            const auto& a=tiles[sorted[m]];
            const auto& b=tiles[sorted[j]];
            if(a.unused!=b.unused)break;
            if(a.source>=b.source || a.mask || b.mask || !Bonded({a.lo,a.hi},{b.lo,b.hi}))continue;
            const bool swap=a.level>b.level;
            const auto stages=swap ? b.level+4u*a.level : a.level+4u*b.level;
            Touch(a,{b.lo,b.hi},[&](U i,Box cell) {
                Touch(b,cell,[&](U j,Box) {
                    bonds.push_back({swap?j:i,swap?i:j,stages,0u});
                });
            });
        }
        return true;
    }
};
struct Publication {
    std::vector<std::vector<std::uint32_t>> removed;
    std::uint32_t cut=0,detached=0;
    bool Valid() const {return !removed.empty();}
};
} // namespace Fracture
