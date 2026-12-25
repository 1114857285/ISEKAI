#pragma once
#include "FractureTopology.h"
#include <array>
#include <cstring>

// AI_NAV_FRACTURE_SKIN. Optional visual + large-island layer. Solid tiles
// are drawn directly from device ownership. Decorations carry one cell ID.
// No knowledge of map, avatar, spell, structure count or attack sequence.
namespace Fracture {
struct Finish {
    V color;
    float metal;
    // Procedural, untextured surfaces use world metres. Polish is an
    // optical class (0..3) only, shared by every fragment of a finish.
    float roughness,stone,polish,density;
    // Shared with fracture_skin.hlsl. -2 live crown, -1 trunk, 0 ordinary
    // finish, 1 masonry, 2 bedrock. Facings never add structural mass.
    // -3 sawn timber: a wall of wood, not a tree.
    bool Timber() const {return stone<-.5f;}
    bool Tree() const {return stone<-.5f&&stone>-2.5f;}
};
struct Facing {
    V x;
    std::uint32_t cell;
    V y;
    float pad0=0;
    V z;
    float pad1=0;
    V centre;
    float pad2=0;
    Finish surface;
};
// AI_NAV_CROWN_RUIN_WRITEBACK (P1-5): rubble returned to the ground. The
// bulk volume (voids included) is spread over the body's footprint.
struct Burial { V centre; float halfX, halfZ, volume; };
// Optional state published alongside a terrain rectangle. Indices are the
// same height samples used by collision, including the triangle diagonal.
struct SoilState {
    std::vector<unsigned char> disturbed;
    std::vector<std::uint32_t> changedSupport;
    std::uint32_t revision=0;
};
struct FallEvent {
    V point;
    float speed;
    V direction;
    float radius;
    std::uint32_t serial,structure,other,count;
    float impulse=0;
    std::uint32_t tile=~0u;      // that was struck, when one is
};
struct Skin {
    std::vector<Finish> solids;
    std::vector<Facing> facings;
    // The same compact XZ grid is used for mothership and chip queries.
    // Cells contain ids of the original tiles, not changing solidity.
    std::vector<std::uint32_t> grid;
    V lower{};
    float step=0.f;
    unsigned nx=0,nz=0;
    void Index(const Topology&,const Heightfield&);
};
static_assert(sizeof(Finish)==32&&sizeof(Facing)==96);
inline void Skin::Index(const Topology& src,const Heightfield& h) {
    grid.clear();
    if(!h.Valid())return;
    lower=h.lower;step=h.pitch;nx=h.nx;nz=h.nz;
    std::vector<std::vector<std::uint32_t>> cells(nx*nz);
    for(auto& t:src.tiles) {
        auto bin=[&](float v,float origin,std::uint32_t n){return std::uint32_t(std::clamp(int(std::floor((v-origin)/step)),0,int(n-1)));};
        for(std::uint32_t z=bin(t.lo.z,lower.z,nz);z<=bin(t.hi.z,lower.z,nz);++z)
        for(std::uint32_t x=bin(t.lo.x,lower.x,nx);x<=bin(t.hi.x,lower.x,nx);++x)
            cells[x+nx*z].push_back(t.source);
    }
    // Keep the whole original extent, including the foundation datum.
    // Clearing material can shrink a standing frame but cannot grow it.
    static_assert(sizeof(Box)==6*sizeof(std::uint32_t));
    const float f=std::numeric_limits<float>::max();
    std::vector<Box> bounds(src.tiles.size()+1,Box{{f,f,f},{-f,-f,-f}});
    for(const auto& t:src.tiles) {
        if(t.unused>=bounds.size())return;
        auto& b=bounds[t.unused];
        b.lo=Min(b.lo,t.lo);
        b.hi=Max(b.hi,t.hi);
    }
    grid.resize(cells.size()+1+6*bounds.size());
    std::memcpy(grid.data()+cells.size()+1,bounds.data(),bounds.size()*sizeof(Box));
    for(std::uint32_t i=0;i<cells.size();++i) {
        grid[i]=std::uint32_t(grid.size());
        grid.insert(grid.end(),cells[i].begin(),cells[i].end());
    }
    grid[cells.size()]=std::uint32_t(grid.size());
}
} // namespace Fracture
