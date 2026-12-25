#pragma once
// AI_NAV_PHYSICS_WATER. CPU reference for the DX12 finite-volume update.
// The same scalar face solver is also used on elevated surfaces and at
// their connections to open channels in Res/physics_water_layers.hlsli.
#include "PhysicsWaterFlux.h"
#include "PhysicsWaterBed.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Phys::Water {

struct Settings {
    float gravity = 9.81f;
    float manning = 0.03f;     // s m^-1/3; urban flood plain (Chow 1959: 0.02-0.05)
    float dryDepth = 1e-5f;    // regularise velocity only below this depth
    float courant = 0.45f;     // dt <= courant l / (|u| + sqrt(g h))
    float drain = 0.f;         // m/s lost to soakage and drains
    bool edgeSink = false;     // the outermost ring of cells absorbs what reaches it
};

struct Grid {
    unsigned nx = 0, nz = 0;
    float pitch = 1.f;
    std::vector<float> bed, depth;
    std::vector<float> u, w;      // cell velocities in +X and +Z (m/s)
    std::vector<Flux::Discharge> xFace,zFace;
    std::vector<float> nextH,u2,w2,k;
    void Resize(unsigned x, unsigned z, float l) {
        nx = x; nz = z; pitch = l;
        const size_t n = size_t(x) * z;
        for (auto* v : {&bed, &depth, &u, &w, &nextH, &u2, &w2, &k}) v->assign(n, 0.f);
        xFace.resize(n); zFace.resize(n);
    }
    size_t At(unsigned x, unsigned z) const { return x + size_t(nx) * z; }
    double Volume() const {
        double v = 0;
        for (float h : depth) v += h;
        return v * double(pitch) * pitch;
    }
};

inline float StableStep(const Grid& g, const Settings& s) {
    float speed = 0;
    for (size_t i = 0; i < g.depth.size(); ++i)
        speed = std::max(speed, std::sqrt(s.gravity * g.depth[i]) + std::max(std::abs(g.u[i]), std::abs(g.w[i])));
    return s.courant * g.pitch / std::max(speed, 1e-3f);
}

inline void Step(Grid& g,float dt,const Settings& s){
    if(!(dt>0)||!g.nx||!g.nz)return;
    const float c=dt/g.pitch;
    const unsigned nx=g.nx,nz=g.nz;
    auto edge=[&](size_t i,size_t step,const std::vector<float>& v,bool first,bool last){
        auto at=[&](size_t j){return Flux::StateAt(g.bed[j],g.depth[j],v[j]);};
        const auto l=at(i),r=at(i+step);
        if(std::max(l.bed+l.h,r.bed+r.h)<=std::max(l.bed,r.bed))
            return Flux::Discharge{0.f,Flux::Wall(l.h,l.v,s.gravity),Flux::Wall(r.h,-r.v,s.gravity)};
        const auto f=Flux::ReconstructFace(at(first?i:i-step),l,r,at(last?i+step:i+2*step),.5f*c,s.gravity);
        return Flux::TerrainFlux(f,l,r,g.pitch,s.gravity);
    };
    for(unsigned z=0;z<nz;++z)for(unsigned x=0;x<nx;++x){
        const size_t i=g.At(x,z);
        g.xFace[i]=x+1<nx?edge(i,1,g.u,x==0,x+2==nx):Flux::Discharge{};
        g.zFace[i]=z+1<nz?edge(i,nx,g.w,z==0,z+2==nz):Flux::Discharge{};
        float out=std::max(0.f,g.xFace[i].q)+std::max(0.f,g.zFace[i].q);
        if(x)out+=std::max(0.f,-g.xFace[i-1].q);
        if(z)out+=std::max(0.f,-g.zFace[i-nx].q);
        g.k[i]=c*out>g.depth[i]?g.depth[i]/(c*out):1.f;
    }
    for(unsigned z=0;z<nz;++z)for(unsigned x=0;x<nx;++x){
        const size_t i=g.At(x,z);
        const float old=g.depth[i];
        float h=old,px=old*g.u[i],pz=old*g.w[i];
        auto apply=[&](const Flux::Discharge& f,size_t j,bool plus,bool alongX){
            const float dir=plus?1.f:-1.f;
            const float q=dir*f.q;
            const size_t donor=q>=0?i:j;
            const float scale=c*g.k[donor];
            const float normal=(plus?f.left:f.right)*dir;
            h-=q*scale;
            px-=(alongX?normal:q*g.u[donor])*scale;
            pz-=(alongX?q*g.w[donor]:normal)*scale;
        };
        if(x+1<nx)apply(g.xFace[i],i+1,true,true);
        else px-=c*Flux::Wall(old,g.u[i],s.gravity);
        if(x)apply(g.xFace[i-1],i-1,false,true);
        else px+=c*Flux::Wall(old,-g.u[i],s.gravity);
        if(z+1<nz)apply(g.zFace[i],i+nx,true,false);
        else pz-=c*Flux::Wall(old,g.w[i],s.gravity);
        if(z)apply(g.zFace[i-nx],i-nx,false,false);
        else pz+=c*Flux::Wall(old,-g.w[i],s.gravity);
        g.nextH[i]=s.edgeSink&&(!x||!z||x+1==nx||z+1==nz)?0.f:std::max(0.f,h-Bed::WaterDrainage(old,s.drain,dt));
        float inv=g.nextH[i]>s.dryDepth?1.f/h:0.f;
        if(inv>0&&s.manning>0)
            inv*=Flux::Drag(h,std::sqrt(px*px+pz*pz)*inv,dt*s.gravity*s.manning*s.manning);
        g.u2[i]=px*inv;g.w2[i]=pz*inv;
    }
    g.depth.swap(g.nextH);g.u.swap(g.u2);g.w.swap(g.w2);
}

inline void Velocity(const Grid& g,unsigned x,unsigned z,float& u,float& w){
    const size_t i=g.At(x,z);u=g.u[i];w=g.w[i];
}
} // namespace Phys::Water
