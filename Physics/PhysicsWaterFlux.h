// AI_NAV_PHYSICS_WATER. Shared finite-volume face in SI units.
#include "../Physics/PhysicsWaterImpact.h"
// One solve per face. The opposite cell reuses its signed discharge,
// normal momentum flux, and the hydrostatic correction for its own bed.
#ifdef __cplusplus
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
namespace Phys::Water::Flux {
#define SW_INLINE inline
using std::max;
using std::min;
using std::sqrt;
#else
#define SW_INLINE
#endif
struct Discharge {
    float q,left,right;
};
// Homogeneous HLL flux with hydrostatic reconstruction at the highest
// traversable bottom. Use the dry-side characteristic of the rarefaction.
// left/right are F(hu) minus each column's own still-water pressure.
// The omitted local hydrostatic terms cancel on opposing faces.
SW_INLINE Discharge Resolve(float h0,float h1,float v0,float v1,float gravitySI){
    Discharge f;
    f.q=f.left=f.right=0.f;
    if(max(h0,h1)>0.f){
        float c0=sqrt(gravitySI*h0),c1=sqrt(gravitySI*h1);
        float a=min(v0-c0,v1-c1),b=max(v0+c0,v1+c1);
        if(h1<=0.f){a=v0-c0;b=v0+2.f*c0;}
        if(h0<=0.f){a=v1-2.f*c1;b=v1+c1;}
        a=min(a,0.f);b=max(b,0.f);
        float inv=1.f/max(1.e-8f,b-a);
        float fl=h0*v0,fr=h1*v1;
        float pl=(.5f*gravitySI*h0)*h0,pr=(.5f*gravitySI*h1)*h1;
        float va=b*inv,vb=-a*inv,viscosity=a*va;
        f.q=va*fl+vb*fr+viscosity*(h1-h0);
        // Factor out the hydrostatic differences. Exactly zero when
        // velocities vanish and both sides have the same stage.
        float moving=va*(fl*v0)+vb*(fr*v1)+viscosity*(fr-fl);
        f.left=moving+vb*(pr-pl);
        f.right=moving+va*(pl-pr);
    }
    return f;
}
SW_INLINE Discharge Interface(float b0,float h0,float v0,float b1,float h1,float v1,float crest,float gravitySI){
    float l=max(0.f,h0-(crest-b0));
    float r=max(0.f,h1-(crest-b1));
    return Resolve(l,r,v0,v1,gravitySI);
}
// TVD limited slopes in free-surface height and normal velocity. The
// half-time prediction reduces the grid-dependent lag of a wetting front.
SW_INLINE float Limited(float l,float r){
    float c=.5f*(l+r);
    return max(0.f,min(c,1.5f*min(l,r)))+min(0.f,max(c,1.5f*max(l,r)));
}
struct TraceState {float bed,h,v;};
SW_INLINE TraceState StateAt(float bedY,float h,float velocity){
    TraceState p;
    p.bed=bedY;p.h=h;p.v=velocity;return p;
}
SW_INLINE TraceState Predict(TraceState a,TraceState b,TraceState c,float halfC,float signDir,float gravitySI){
    float dz=Limited(b.bed-a.bed+(b.h-a.h),c.bed-b.bed+(c.h-b.h));
    float dv=Limited(b.v-a.v,c.v-b.v);
    float dh=Limited(b.h-a.h,c.h-b.h);
    float shift=.5f*signDir*dz-halfC*(b.v*dh+b.h*dv);
    TraceState r;
    r.bed=b.bed;
    r.h=max(0.f,b.h+max(-.8f*b.h,min(.8f*b.h,shift)));
    r.v=b.v+(.5f*signDir-halfC*b.v)*dv-halfC*gravitySI*dz;
    return r;
}
SW_INLINE Discharge ReconstructFace(TraceState a,TraceState b,TraceState c,TraceState d,float halfC,float gravitySI){
    float crest=max(b.bed,c.bed);
    if((c.v<b.v&&min(b.h,c.h)>.3f*max(b.h,c.h))||max(b.v*b.v,c.v*c.v)<.04f*gravitySI*max(b.h,c.h))
        return Interface(b.bed,b.h,b.v,c.bed,c.h,c.v,crest,gravitySI);
    TraceState l=Predict(a,b,c,halfC,1.f,gravitySI);
    TraceState r=Predict(b,c,d,halfC,-1.f,gravitySI);
    float hl=max(0.f,l.h-(crest-l.bed)),hr=max(0.f,r.h-(crest-r.bed));
    Discharge f=Resolve(hl,hr,l.v,r.v,gravitySI);
    float ul=max(0.f,b.h-(crest-b.bed)),ur=max(0.f,c.h-(crest-c.bed));
    f.left+=.5f*gravitySI*(hl-ul)*(hl+ul);
    f.right+=.5f*gravitySI*(hr-ur)*(hr+ur);
    return f;
}
// Pressure rise over the static force at a wall, in the outward frame.
SW_INLINE float Wall(float h,float u,float gravitySI){
    return h*u*(sqrt(gravitySI*h)+max(0.f,u));
}
// A wet, overtopped rise intercepts only the incident part of the flow.
// Both cells use the same signed volume and a local wall reaction. Do not
// throttle the outgoing (receding) wave, a flat lake or a gravity drain.
SW_INLINE Discharge Deflect(Discharge f,TraceState l,TraceState r,float spacing,float gravitySI){
    float dz=r.bed-l.bed;
    bool uphill=dz>0.f;
    if(dz*f.q<=0.f||(uphill?l.v:-r.v)<=0.f)return f;
#ifdef __cplusplus
    using Strike::BankExposure;
#endif
    float weight=BankExposure(uphill?dz:-dz,uphill?l.h:r.h,spacing);
    f.q*=1.f-weight;
    f.left+=weight*(Wall(l.h,l.v,gravitySI)-f.left);
    f.right+=weight*(Wall(r.h,-r.v,gravitySI)-f.right);
    return f;
}
// Hydrostatic reconstruction truncates all kinetic head below the other
// bed. A thin exposed film then drains as sqrt(g*h) on a vertical wall.
// For a step above the receiver use the tangential projection of gravity,
// a limited one-cell descent and the actual amount in the donor. This
// is still a single shared discharge. No cross-bed correction in a lake.
SW_INLINE Discharge Runoff(Discharge f,TraceState l,TraceState r,float spacing,float gravitySI){
    bool rev=r.bed>l.bed;
    float h=rev?r.h:l.h,other=rev?l.h:r.h;
    float dz=rev?r.bed-l.bed:l.bed-r.bed;
    float head=dz-other;
    if(h<=0.f||head<.35f*spacing||dz<=spacing||h>.55f*dz)return f;
    float along=rev?-r.v:l.v;
    if(along<0.f)return f;
    float w=min(1.f,(head/spacing-.35f)*1.2f)*min(1.f,dz/spacing-1.f);
    float u=sqrt(2.f*gravitySI*min(spacing,head));
    float q=w*max(0.f,h*u-(rev?-f.q:f.q));
    f.q+=rev?-q:q;
    f.left+=q*(rev?min(u,along+.35f*u):along);
    f.right+=q*(rev?along:min(u,along+.35f*u));
    return f;
}
// The directional throat carries a measured fraction of the open-face
// flux. The remainder reflects momentum without adding any water.
SW_INLINE Discharge NarrowFace(Discharge f, TraceState l,TraceState r,float open,float gravitySI){
    f.q*=open;
    f.left=open*f.left+(1.f-open)*Wall(l.h,l.v,gravitySI);
    f.right=open*f.right+(1.f-open)*Wall(r.h,-r.v,gravitySI);
    return f;
}
SW_INLINE Discharge TerrainFlux(Discharge f,TraceState a,TraceState b,float pitchSI,float gravitySI){
    return Runoff(Deflect(f,a,b,pitchSI,gravitySI),a,b,pitchSI,gravitySI);
}
// This coefficient is applied to both axes. Exponent reduction gives
// an inexpensive inverse cube-root seed, then two Newton steps. Positive
// normal inputs only (the caller bounds the hydraulic depth).
SW_INLINE float InvCbrt(float h){
#ifdef __cplusplus
    std::uint32_t bits;
    std::memcpy(&bits,&h,sizeof(bits));
    bits=0x54a2fa8bu-bits/3u;
    float v;
    std::memcpy(&v,&bits,sizeof(bits));
#else
    float v=asfloat(0x54a2fa8bu-asuint(h)/3u);
#endif
    v*=1.333333333333f-(h*.333333333333f)*(v*v*v);
    return v*(1.333333333333f-(h*.333333333333f)*(v*v*v));
}
SW_INLINE float Drag(float h,float speed,float coeff){
    return h/(h+coeff*speed*InvCbrt(h));
}
#undef SW_INLINE
#ifdef __cplusplus
} // namespace Phys::Water::Flux
#endif
