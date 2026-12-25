#pragma once

// Unrotated metre space of the owning volume (not necessarily world space).
// No dependency on fortress IDs, spell keys, physics backend, or rendering.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace Fracture {
struct V {
    float x=0,y=0,z=0;
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float k) const {return {x*k,y*k,z*k};}
};
inline bool Finite(V p) {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
inline V Min(V a,V b) {return {(std::min)(a.x,b.x),(std::min)(a.y,b.y),(std::min)(a.z,b.z)};}
inline V Max(V a,V b) {return {(std::max)(a.x,b.x),(std::max)(a.y,b.y),(std::max)(a.z,b.z)};}
struct Box {
    V lo,hi;
    V Center() const {return (lo+hi)*.5f;}
    V Span() const {return hi-lo;}
    bool Valid() const {
        return Finite(lo)&&Finite(hi)&&Finite(Span())&&lo.x<hi.x&&lo.y<hi.y&&lo.z<hi.z;
    }
    bool Intersects(const Box& b) const {
        return lo.x<b.hi.x&&lo.y<b.hi.y&&lo.z<b.hi.z&&hi.x>b.lo.x&&hi.y>b.lo.y&&hi.z>b.lo.z;
    }
    bool Contains(V p) const {
        return p.x>=lo.x&&p.y>=lo.y&&p.z>=lo.z&&p.x<hi.x&&p.y<hi.y&&p.z<hi.z;
    }
};
inline std::uint32_t Hash(std::uint32_t k) {
    k^=k>>16; k*=0x7feb352du; k^=k>>15; k*=0x846ca68bu; return k^(k>>16);
}
struct Carve {
    V center,radii;
    std::uint32_t seed{};
    float roughness=.09f;
    bool Valid() const {
        return Finite(center)&&Finite(radii)&&std::isfinite(roughness)&&roughness>=0.f&&roughness<=.25f&&
            radii.x>.001f&&radii.y>.001f&&radii.z>.001f;
    }
    Box Extent() const {const auto r=radii*(1.f+roughness);return {center-r,center+r};}
    // Keys are spatial. Replaying a spell cannot shave off another random layer.
    bool Intersects(Box b) const {
        const auto d=Max(b.lo,Min(b.hi,center))-center;
        const float x=d.x/radii.x,y=d.y/radii.y,z=d.z/radii.z;
        const auto key=[](float value) {return static_cast<std::uint32_t>(static_cast<int>(
            std::clamp(std::floor(value*8.f),-1.e8f,1.e8f)));};
        const auto k=Hash(key(b.lo.x)^Hash(key(b.lo.y))^Hash(key(b.lo.z)*101u)^seed);
        const float r=1.f+roughness*(float(k&65535u)/32767.5f-1.f);
        return x*x+y*y+z*z<r*r;
    }
};
struct Delta {
    std::uint32_t cut=0,detached=0;
    std::vector<Box> rubble;
    bool Changed() const {return cut!=0||detached!=0;}
};

// One byte per occupied lattice site in an edited brick. An intact brick stores
// no grid. A caller may tile very large solids and supply supported border sites.
class Brick {
    enum : std::uint8_t {Air=0, Solid=1, Connected=2, Fresh=3};
    struct I {int x,y,z;};
    Box bounds_{};
    I n_{};
    V pitch_{};
    std::vector<std::uint8_t> cells_;
    std::uint32_t revision_=0;
    int Index(int x,int y,int z) const {return x+n_.x*(z+n_.z*y);}
    int Count() const {return n_.x*n_.z*n_.y;}
    I Site(int i) const {return {i%n_.x,i/n_.x/n_.z,(i/n_.x)%n_.z};}
    I Locate(V v) const {
        const auto d=Max(bounds_.lo,Min(bounds_.hi,v))-bounds_.lo;
        return {std::clamp(int(d.x/pitch_.x),0,n_.x-1),
                std::clamp(int(d.y/pitch_.y),0,n_.y-1),
                std::clamp(int(d.z/pitch_.z),0,n_.z-1)};
    }
    V Corner(int x,int y,int z) const {
        return {x==n_.x?bounds_.hi.x:bounds_.lo.x+x*pitch_.x,
                y==n_.y?bounds_.hi.y:bounds_.lo.y+y*pitch_.y,
                z==n_.z?bounds_.hi.z:bounds_.lo.z+z*pitch_.z};
    }
    Box Cell(int x,int y,int z) const {return {Corner(x,y,z),Corner(x+1,y+1,z+1)};}
    void Merge(std::uint8_t material,std::vector<Box>& out) const {
        // The longest axis of the source is not necessarily the best merge
        // direction: run through the thin, largely uniform depth first.
        const bool alongZ=n_.z<=n_.x;
        const int uEnd=alongZ?n_.z:n_.x, vEnd=alongZ?n_.x:n_.z;
        const auto idx=[&](int u,int v,int y){return alongZ?Index(v,y,u):Index(u,y,v);};
        auto work=cells_;
        for(int y=0;y<n_.y;++y)for(int v=0;v<vEnd;++v)for(int u=0;u<uEnd;++u) {
            if(work[idx(u,v,y)]!=material)continue;
            int U=u+1,Vv=v+1,Y=y+1;
            while(U<uEnd&&work[idx(U,v,y)]==material)++U;
            const auto row=[&](int b,int h){
                for(int a=u;a<U;++a)if(work[idx(a,b,h)]!=material)return false;
                return true;
            };
            while(Vv<vEnd&&row(Vv,y))++Vv;
            for(;Y<n_.y;++Y) {
                int b=v;while(b<Vv&&row(b,Y))++b;
                if(b!=Vv)break;
            }
            for(int h=y;h<Y;++h)for(int b=v;b<Vv;++b)
                for(int a=u;a<U;++a)work[idx(a,b,h)]=255u;
            out.push_back(alongZ?Box{Corner(v,y,u),Corner(Vv,Y,U)}:Box{Corner(u,y,v),Corner(U,Y,Vv)});
        }
    }
public:
    bool Reset(Box b,float cellSize) {
        if(!b.Valid()||!std::isfinite(cellSize)||cellSize<.005f)return false;
        const auto s=b.Span();
        const auto count=[&](float d){return int((std::min)(16385.f,std::ceil(d/cellSize)));};
        const I n{count(s.x),count(s.y),count(s.z)};
        if(n.x>16384||n.y>16384||n.z>16384||std::uint64_t(n.x)*n.y*n.z>(1u<<22))return false;
        bounds_=b;n_=n;pitch_={s.x/n.x,s.y/n.y,s.z/n.z};
        cells_.clear();revision_=0;return true;
    }
    Box Bounds() const {return bounds_;}
    V Pitch() const {return pitch_;}
    struct Shape { std::uint32_t x,y,z; };
    Shape Dimensions() const {return {unsigned(n_.x),unsigned(n_.y),unsigned(n_.z)};}
    std::uint32_t Size() const {return unsigned(Count());}
    // One and the same merger for the standing wall and a detached compound.
    // The selection is per source tile, not a filled bounding box.
    static void Compound(Box b,Shape grid,const std::vector<std::uint32_t>& indices,std::vector<Box>& out) {
        if(indices.empty())return;
        if(indices.size()==std::size_t(grid.x)*grid.y*grid.z){out.push_back(b);return;}
        Brick piece;
        piece.bounds_=b;
        piece.n_={int(grid.x),int(grid.y),int(grid.z)};
        auto span=b.Span();
        piece.pitch_={span.x/grid.x,span.y/grid.y,span.z/grid.z};
        if(indices.size()==1){
            // Same cell corners as Merge, including the clamped high face.
            // Avoid materialising and scanning a full tile for one shard.
            if(indices.front()<piece.Size())out.push_back(piece.At(indices.front()));
            return;
        }
        piece.cells_.resize(piece.Count(),Air);
        for(auto i:indices)if(i<piece.Size())piece.cells_[i]=Solid;
        piece.Merge(Solid,out);
    }
    Box At(std::uint32_t i) const {
        if(i>=Size())return {};
        const auto p=Site(int(i));
        return Cell(p.x,p.y,p.z);
    }
    // Apply a completed device transaction to a *copy* of the host collision
    // mirror. There is no second cut or connectivity test on the CPU.
    bool Publish(const std::vector<std::uint32_t>& removed,std::vector<Box>& rubble) {
        if(removed.empty())return true;
        auto next=cells_;
        if(next.empty())next.assign(Count(),Solid);
        for(const auto i:removed) {
            if(i>=Size() || next[i]!=Solid)return false;
            next[i]=Fresh;
        }
        cells_=std::move(next);
        Merge(Fresh,rubble);
        for(const auto i:removed)cells_[i]=Air;
        ++revision_;
        return true;
    }
    std::uint32_t Revision() const {return revision_;}
    void Refill() { cells_.clear();revision_=0; }
    bool Occupied(V p) const {
        if(!Finite(p)||!bounds_.Contains(p))return false;
        if(!revision_)return true;
        const auto i=Locate(p);return cells_[Index(i.x,i.y,i.z)]==Solid;
    }
    void Boxes(bool material,std::vector<Box>& out) const {
        if(!revision_) {if(material&&bounds_.Valid())out.push_back(bounds_);return;}
        Merge(material?Solid:Air,out);
    }

    // An external support predicate describes bedrock, bonded faces or the
    // faces of an adjacent brick. Only face neighbours transfer support.
    template<class Anchored>
    Delta Apply(const Carve& op,Anchored anchored,bool checkSupport=false) {
        Delta delta;
        if(!op.Valid()||!bounds_.Valid())return delta;
        const auto extent=op.Extent();
        if(!checkSupport&&!extent.Intersects(bounds_))return delta;
        if(cells_.empty())cells_.assign(Count(),Solid);
        if(extent.Intersects(bounds_)) {
            const auto l=Locate(extent.lo),h=Locate(extent.hi);
            for(int y=l.y;y<=h.y;++y)for(int z=l.z;z<=h.z;++z)for(int x=l.x;x<=h.x;++x) {
                auto& cell=cells_[Index(x,y,z)];
                if(cell==Solid&&op.Intersects(Cell(x,y,z))) {cell=Fresh;++delta.cut;}
            }
        }
        if(!delta.cut&&!checkSupport)return delta;
        std::vector<int> queue;
        const auto connect=[&](int id) {
            auto& cell=cells_[id];
            if(cell==Solid) {cell=Connected;queue.push_back(id);}
        };
        for(int y=0;y<n_.y;++y)for(int z=0;z<n_.z;++z)for(int x=0;x<n_.x;++x) {
            if(x&&x+1<n_.x&&y&&y+1<n_.y&&z&&z+1<n_.z)continue;
            const auto id=Index(x,y,z);
            if(cells_[id]==Solid&&anchored(Cell(x,y,z)))connect(id);
        }
        for(size_t cur=0;cur<queue.size();++cur) {
            const int id=queue[cur];const auto p=Site(id);
            if(p.x)connect(id-1);
            if(p.x+1<n_.x)connect(id+1);
            if(p.z)connect(id-n_.x);
            if(p.z+1<n_.z)connect(id+n_.x);
            if(p.y)connect(id-n_.x*n_.z);
            if(p.y+1<n_.y)connect(id+n_.x*n_.z);
        }
        for(auto& cell:cells_) {
            if(cell==Solid) {cell=Fresh;++delta.detached;}
            else if(cell==Connected)cell=Solid;
        }
        if(delta.Changed()) {
            Merge(Fresh,delta.rubble);
            for(auto& cell:cells_)if(cell==Fresh)cell=Air;
            ++revision_;
        }
        return delta;
    }
};
}
