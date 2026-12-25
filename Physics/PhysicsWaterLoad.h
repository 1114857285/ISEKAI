#pragma once
// AI_NAV_PHYSICS_WATER_LOAD. Metres, seconds, metric tonnes, kN and kN m.
// Source and application notes: Docs/IsekaiSandbox/CrownCity/FLOW_LAB_CN.md.
#include "PhysicsMaterials.h"
#include "PhysicsErosion.h"
#include "PhysicsWaterOpening.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Phys::WaterLoad {
constexpr float g=9.81f, drag=.6f; // .5 rho Cd for fresh water, Cd=1.2
struct Load {
    float force=0, moment=0;
    Load& operator+=(Load b){force+=b.force;moment+=b.moment;return *this;}
};
// A rectangular vertical strip. The free surface may be above its top.
// Keep the static trapezoid and velocity term separate: their centroids differ.
// normalIn is positive only for approach to this face.
inline Load Face(float width,float floor,float top,float surface,float normalIn,float pivot){
    const float h=std::min(surface,top)-floor;
    if(h<=0||width<=0)return {};
    const float speed=std::max(0.f,normalIn);
    const float triangle=.5f*g*h*h*width;
    const float uniform=(g*std::max(0.f,surface-top)+drag*speed*speed)*h*width;
    const float f=triangle+uniform;
    return {f,f*(floor-pivot)+h*(triangle/3.f+uniform*.5f)};
}
// Differential pressure on one face still plugging a breach. Relative
// drag and buoyancy already act on the moving body. Add only the static
// head the centre sample cannot see, with zero work at free jet speed.
inline Load Plug(float width,float bottom,float top,float fore,float back,float normalSpeed){
    if(fore<=back||fore<=bottom)return {};
    auto hi=Face(width,bottom,top,fore,0,bottom);
    auto lo=Face(width,bottom,top,back,0,bottom);
    float force=hi.force-lo.force;
    if(force<=0)return {};
    const float arm=std::clamp((hi.moment-lo.moment)/force,0.f,top-bottom);
    const float v=JetExit(DrivingHead(fore,back,bottom+arm),g);
    if(v<=0||normalSpeed>=v)return {};
    const float q=1.f-std::max(normalSpeed,0.f)/v;
    return {force*q*q,force*q*q*arm};
}
struct Safety {
    float shear=0, tip=0;
    float Ratio() const {return std::max(shear,tip);}
};
// Resolve a resultant and its bending moment about the surviving toe,
// not the radius of the object or its original undamaged bounding box.
// Game values for foundation cohesion (kPa) and sliding friction.
inline Safety Check(float force,float moment,float weight,float buoyancy,
                    float area,float lever,float loose){
    if(!(weight>0.f&&area>0.f))return {};
    const float seated=std::max(0.f,weight-buoyancy);
    const float bond=area*(20.f-18.f*std::clamp(loose,0.f,1.f));
    const float resistance=.74f*seated+bond;
    const float restoring=(seated+bond*.5f)*std::max(.05f,lever);
    return {force/std::max(.01f,resistance),moment/std::max(.01f,restoring)};
}
// Small stems see a single water level. Their resistance is governed by
// anchorage, not the lever arm of a free-standing thin column. The game
// calibration is in kN m per tonne of trunk and scales with remaining roots.
inline Safety Rooted(float force,float moment,float weight,float held,float loose){
    const float rooted=std::clamp(held,0.f,1.f)*(1.f-.85f*std::clamp(loose,0.f,1.f));
    const float torque=100.f*(weight/g)*rooted;
    return {force/std::max(.01f,torque/1.3f),moment/std::max(.01f,torque)};
}
// Mean drag over dt for an isolated mass at constant stream velocity.
// dv/dt = -k |v| v. Large dt approaches the stream without overshoot.
inline float DragGain(float speed,float area,float mass,float dt){
    const float gain=drag*std::max(0.f,area)*std::max(0.f,speed);
    return mass>0&&dt>0?gain/(1.f+gain*dt/mass):0.f;
}
// Joint slip integrates excess demand in simulation time. Require sustained
// overload. Never charge an isolated readback or a paused frame as a failure.
inline float Advance(float damage,float ratio,float dt){
    if(!(dt>0.f)||!std::isfinite(ratio))return damage;
    const float excess=std::clamp(ratio-1.f,-.7f,2.f);
    return std::clamp(damage+excess*std::min(dt,.1f)/.32f,0.f,1.f);
}
// Accelerated local bed load. The driving stress is rho Cf |u|^2.
// A sound pavement blocks the exchange. Available soil and receiver room
// are enforced by the finite volume transfer in the terrain, separately.
// Critical boundary shear and entrainment speed are independent of the
// friction angle and the intact bank's cohesion. Accelerated game scale.
struct BedLaw {float criticalKPa,entrainment;};
inline constexpr BedLaw Law(Erosion::SoilKind material){
    using Kind=Erosion::SoilKind;
    return material==Kind::DrySand?BedLaw{.045f,.075f}:
           material==Kind::Clay?BedLaw{.30f,.022f}:
           material==Kind::Snow?BedLaw{.010f,.12f}:BedLaw{.12f,.055f};
}
inline float Scour(float speedSquared,float depth,float seal,float dt,
                   Erosion::SoilKind material=Erosion::SoilKind::Loam,bool levee=false){
    if(!(depth>0&&speedSquared>0&&dt>0))return 0;
    const float stress=.006f*speedSquared;
    // The sand of a dike that may breach is bare, loose and unarmoured: it
    // goes from about 1.2 m/s, and faster than clay (Zhu 2006, 1.3).
    const auto law=levee&&material==Erosion::SoilKind::DrySand?BedLaw{.008f,.11f}:Law(material);
    const float rate=law.entrainment*std::max(0.f,stress/law.criticalKPa-1.f);
    return std::min(.65f,rate)*std::clamp(depth*.8f,0.f,1.f)
        *(1.f-std::clamp(seal,0.f,1.f))*std::min(.1f,dt);
}
// AI_NAV_PHYSICS_BREACH. How fast flowing water undercuts a standing face
// (m/s of retreat, accelerated game scale). Two causes, after Zhu, "Breach
// growth in clay-dikes" (Delft 2006):
//   over the face:  C ((gamma q H)^1/3 - E), Temple & Moore 1997 (table 2.5),
//                   q unit discharge, H drop of the energy line;
//   along its toe:  M (tau / tau_c - 1), eq. 5.67, which widens the breach.
// Sand has no standing face. Its slopes follow Scour and the angle of repose.
struct BankLaw {float plunge,threshold,criticalKPa,shear;};
inline constexpr BankLaw Bank(Erosion::SoilKind material){
    using Kind=Erosion::SoilKind;
    return material==Kind::Clay?BankLaw{.35f,1.f,.10f,.15f}:
           material==Kind::Loam?BankLaw{.50f,.8f,.07f,.22f}:BankLaw{0,0,1,0};
}
inline float Undercut(const BankLaw& law,float discharge,float drop,float toeSpeedSquared){
    const float power=9.81f*std::max(0.f,discharge)*std::max(0.f,drop);
    const float over=law.plunge*std::max(0.f,std::cbrt(power)-law.threshold);
    const float along=law.shear*std::max(0.f,.006f*toeSpeedSquared/law.criticalKPa-1.f);
    return std::min(1.8f,over+along);
}
// The lower layer at the individual 3 m face, not the strongest cell or a
// mean velocity across a 12 m block. Same layout as Summary in the shader.
struct Sample {float depth,u,w;};
inline Sample Decode(std::uint32_t bits){
    if(!(bits&16383u))return {};
    return {float(bits&16383u)/64.f,(int((bits>>14)&511)-256)*.25f,
            (int(bits>>23)-256)*.25f};
}
// Only the active rectangle has storage. One block stores 4x4 cells.
struct Grid {
    const std::uint32_t* words=nullptr;
    unsigned x0=0,z0=0,cols=0,rows=0;
    Sample At(int x,int z) const {
        if(!words||x<0||z<0)return {};
        const unsigned bx=unsigned(x)/4-x0,bz=unsigned(z)/4-z0;
        if(bx>=cols||bz>=rows)return {};
        return Decode(words[(bx+bz*cols)*16+(x&3)+4*(z&3)]);
    }
};
// Wet cross-section of one genuinely perforated masonry ray, in m^2.
// Only the first fragment in depth can obstruct a ray or carry its load.
// Losing contact with the throat in any axis must restore full conveyance.
struct Cover {
    float wet=0,blocked=0;
    float Free()const{return wet>0?1.f-std::clamp(blocked/wet,0.f,1.f):1.f;}
};
inline Cover Obscured(float width,float bottom,float top,float surface,
                      float span,float low,float high,float engagement){
    if(!(width>0&&top>bottom&&surface>bottom))return {};
    top=std::min(surface,top);
    const float height=std::max(0.f,std::min(high,top)-std::max(bottom,low));
    return {width*(top-bottom),height*std::clamp(span,0.f,width)*std::clamp(engagement,0.f,1.f)};
}
struct Throat {
    unsigned column=0;
    bool alongZ=false;
    Cover area{};
};
// A record is owned by the lower-indexed cell of an oriented face,
// just like Faces/Limit/Depth. Both sides always see the same mass.
struct Screen {
    unsigned face=0;
    int side=0; // outward from throat, +/-1 x, +/-2 z
    Cover area{},adjacent{}; // adjacent wet > 0 identifies an interior face
};
inline void Screens(std::vector<Throat>& rays,unsigned nx,unsigned nz,std::vector<Screen>& out){
    out.clear();
    if(rays.empty()||!nx||!nz)return;
    std::sort(rays.begin(),rays.end(),[](const Throat& a,const Throat& b){
        return a.column!=b.column?a.column<b.column:a.alongZ<b.alongZ;
    });
    for(size_t i=0;i<rays.size();){
        auto r=rays[i++];
        while(i<rays.size()&&rays[i].column==r.column&&rays[i].alongZ==r.alongZ){
            r.area.wet+=rays[i].area.wet;
            r.area.blocked+=rays[i].area.blocked;
            ++i;
        }
        if(!(r.area.wet>0)||r.column/nx>=nz)continue;
        const unsigned coord=r.alongZ?r.column/nx:r.column%nx;
        const int axis=r.alongZ?2:1;
        if(coord>0)out.push_back({r.column-(r.alongZ?nx:1u),-axis,r.area});
        if(coord+1<(r.alongZ?nz:nx))out.push_back({r.column,axis,r.area});
    }
    // Combine samples across the span first, then pair consecutive columns.
    std::sort(out.begin(),out.end(),[](const Screen& a,const Screen& b){
        if(a.face!=b.face)return a.face<b.face;
        if(std::abs(a.side)!=std::abs(b.side))return std::abs(a.side)<std::abs(b.side);
        if(a.area.blocked!=b.area.blocked)return a.area.blocked>b.area.blocked;
        return a.side<b.side;
    });
    // Only two neighbouring columns of one axis can own this face.
    // Keep both wet sections. Comparing blocked m^2 alone loses a
    // fully blocked narrow side when the other bank has a larger area.
    size_t used=0;
    for(const auto& face:out){
        if(used&&out[used-1].face==face.face&&out[used-1].side==-face.side){
            out[used-1].adjacent=face.area;
        }else{
            out[used++]=face;
        }
    }
    out.resize(used);
}
// A finite-width defect, derived only from removed structural cells.
// Area is an equivalent hydraulic aperture, not a cut in the water grid.
struct Aperture {
    unsigned donor=0,receiver=0,barrier=0;
    float x=0,z=0,sill=0,area=0;
    // Residual face of the SAME opening. Zero on open edges and on
    // already recessed surfaces. These values do not scale the discharge.
    int faceX=0,faceZ=0;
    float width=0,height=0,damage=0;
};
// Joint bending resistance scales with the square of the remaining
// thickness. The residual backing at a perforation represents its jambs.
// This is an accelerated game law, not a masonry design calculation.
struct WebLoad {float demand=0,resistance=0,damage=0,area=0;};
inline WebLoad Joint(float lost,float width,float thickness,float head,float incoming,
                     float damage,float dt){
    WebLoad r;
    r.damage=damage;
    if(!(lost>0&&width>0&&thickness>0&&head>0&&dt>=0))return r;
    float web=std::clamp(1.f-lost,.27f,1.f);
    constexpr float mortar=float(Phys::Get(Phys::MaterialId::LimeMortar).tensileStrength*.001);
    r.resistance=mortar*web*web*std::clamp(thickness/(3*width),.65f,1.8f);
    r.demand=g*head+drag*std::pow(std::clamp(incoming,0.f,JetExit(head,g)),2.f);
    const float ratio=r.demand/r.resistance;
    // Crushed mortar does not heal when a wave withdraws. Damage can
    // grow only under sustained overload, never from an elapsed timer.
    r.damage=std::min(1.f,damage+std::min(dt,.1f)*std::clamp(ratio-1.f,0.f,2.f)/.86f);
    const float connected=lost>=.999f?1.f:std::clamp((lost-.40f)*4.f,0.f,1.f);
    const float gap=lost>=.999f?std::min(.44f*width,.46f):
        (.032f+.055f*std::min(1.f,ratio)+.168f*r.damage*r.damage);
    r.area=.57f*width*gap*connected;
    return r;
}
struct Sweep {
    unsigned source=0;
    float u=0,w=0,depth=0;
};
} // namespace Phys::WaterLoad
