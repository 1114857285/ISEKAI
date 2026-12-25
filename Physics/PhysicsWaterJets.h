// AI_NAV_PHYSICS_WATER. Shared scalar laws for the local three-dimensional
// free-flight model. Distances, velocities, volume and time are in SI.
#ifdef __cplusplus
#pragma once
#include <algorithm>
#include <cmath>
namespace Phys::WaterJets {
using std::min;
using std::max;
using std::sqrt;
#define JET_INLINE inline
#else
#define JET_INLINE
#endif
JET_INLINE float Ramp01(float t){
    t=min(1.f,max(0.f,t));
    return t*t*(3.f-2.f*t);
}
// A pair uses the same contact factor and opposite relative velocities.
// The opposite mass divided by the common neighbourhood mass is applied
// by the caller. Separation and rigid translation exert no force.
JET_INLINE float ContactWeight(float r2,float dotRV,float relative2,float reach,float dt){
    float penetration=1.f-r2/max(.0001f,reach*reach);
    float closure=max(0.f,-dotRV);
    float normal2=closure*closure/max(.00001f,r2);
    float strength=Ramp01((normal2-.36f)/6.f)*Ramp01(penetration*1.72f);
    float rate=dt*(44.f+9.f*min(18.f,sqrt(relative2)))*strength;
    return rate/(1.f+rate);
}
// Signed velocity change prior to the common mass factor.
JET_INLINE float PairDelta(float relative,float transverse){
    return .48f*transverse-relative;
}
// A narrow isolated opening contracts laterally. Contiguous strips
// retain a common face width. A = Q / |v| in a velocity-normal section.
JET_INLINE float JetHalfWidth(float pitch,float area,float span){
    float radius=sqrt(max(.000001f,area)*.31830988618f);
    float core=min(.51f*pitch,1.09f*radius);
    return core+span*(.525f*pitch-core);
}
// The water section shrinks as Q/|v|. Its outside boundary spreads
// approximately with transverse RMS speed times time of flight. Model
// the two growing shear layers separately from the water they enclose.
// K_phi ~= 1.24 for a nappe. Tu and the support cap below are game-scale
// choices, not the laboratory calibration for a sharp-crested weir.
struct JetSkin { float spread,mixed; };
JET_INLINE float JetFluctuation(float speed,float agitation){
    return min(2.7f,max(0.f,speed)*(.054f+.081f*min(1.f,max(0.f,agitation))));
}
JET_INLINE JetSkin JetEnvelope(float pitch,float speed,float age,float radius,float agitation){
    JetSkin skin;
    float growth=1.24f*JetFluctuation(speed,agitation)*max(0.f,age);
    skin.spread=min(.61f*pitch,growth);
    // When the two mixing layers reach the centre there is no clear
    // core left. Keep a continuous transition near the lip and at pinch-off.
    skin.mixed=Ramp01(growth/(growth+max(.032f,radius)));
    return skin;
}
// Dry-side trace on an unsupported crest. Preserve u + 2c across
// the outgoing rarefaction. At the control section u = c unless the
// upstream characteristic already travels outwards (supercritical).
struct Lip {float h,v,q,force;};
JET_INLINE Lip Launch(float head,float normal,float gravitySI){
    float c=sqrt(max(0.f,gravitySI*head));
    Lip f;
    f.v=max(0.f,max(normal,(normal+2.f*c)*(1.f/3.f)));
    f.h=normal>=c?head:min(head,f.v*f.v/gravitySI);
    f.q=f.v*f.h;
    f.force=f.q*f.v+.5f*gravitySI*(f.h-head)*(f.h+head);
    return f;
}
// Meter one unsupported face. All q's are per metre of GRID face.
// The supply is the outgoing characteristic after the donor limit.
// Side contraction is zero inside a continuous sheet. Each free end
// costs up to 0.1 head of width, bounded for deep transient overflow.
struct Outlet {float q,normal,width;};
JET_INLINE Outlet FreeSection(Lip trace,float supply,float head,float inlet,float spacing,
                              float span,float gravitySI){
    Outlet e={0.f,0.f,0.f};
    if(trace.h<=0.f||head<=0.f||supply<=0.f||spacing<=0.f)return e;
    float ends=2.f*(1.f-min(1.f,max(0.f,span)));
    e.width=1.f-ends*min(.15f,.1f*head/spacing);
    float area=trace.h*e.width;
    // Acceleration at a narrowing needs specific energy. Preserve
    // the trace in an uncontracted reach and retain the excess upstream.
    float approach=max(0.f,inlet);
    float cap=sqrt(max(trace.v*trace.v,approach*approach+2.f*gravitySI*max(0.f,head-trace.h)));
    e.normal=min(cap,min(trace.q,supply)/max(1.e-12f,area));
    e.q=min(supply,area*e.normal);
    return e;
}
// Test an exposed break in grade, not the absolute slope of a plane.
// Compare the approaching bed tangent continued over one cell to the
// ballistic drop in that time. The remaining clearance opens the sheet
// gradually. The normal and vertical launch components share one speed.
JET_INLINE float TangentDrop(float previous,float brink,float spacing){
    return max(0.f,previous-brink)/max(.001f,spacing);
}
JET_INLINE float DetachedWidth(float stepDown,float receiver,float downhill,float normal,
                               float spacing,float gravitySI){
    float bend=stepDown-downhill*spacing;
    float exposed=bend-max(0.f,receiver);
    if(spacing<=0.f||normal<=0.f||bend<=1.5f*spacing||exposed<=0.f)return 0.f;
    float travel2=spacing*spacing*(1.f+downhill*downhill)/max(.0001f,normal*normal);
    float gap=exposed-.5f*gravitySI*travel2;
    return Ramp01((bend/spacing-1.5f)*1.5f)*Ramp01((gap/spacing-.06f)*1.6f);
}
// Impact spread over the wet, reachable part of a cardinal stencil.
// The mean direction is subtracted before applying the impulse. Hence
// the weighted radial impulse is zero even beside a wall. Its kinetic
// energy is bounded by .52² of the incoming normal kinetic energy.
JET_INLINE float ImpactWeight(float offset){
    return max(0.f,.143f+.256f*offset);
}
JET_INLINE float ImpactSpeed(float down){
    return .52f*min(30.f,max(0.f,down));
}
JET_INLINE float SpreadVelocity(float incoming,float dir,float mean,float down){
    return incoming+ImpactSpeed(down)*(dir-mean);
}
// Parametric distance to the next face of a cell-centred lattice.
// Infinite times never win an X/Z boundary comparison.
JET_INLINE float NextFace(float cell,float start,float step){
    if(step>0.f)return (cell+.5f-start)/step;
    if(step<0.f)return (cell-.5f-start)/step;
    return 1.e9f;
}
// Time of the descending intersection with a horizontal receiver.
// Use the conjugate for a fast downward shot near the surface.
JET_INLINE float ArrivalTime(float clearance,float vy,float g){
    if(clearance<=0.f)return 0.f;
    float s=sqrt(vy*vy+2.f*g*clearance);
    return vy>0.f?(s+vy)/g:2.f*clearance/max(1.e-8f,s-vy);
}
// A DDA entry through the side of a wet column can already be under
// its free surface. The collision point still lies on the trajectory.
JET_INLINE float ContactY(float y,float vy,float hitTime,float gravitySI,float stage){
    return min(stage,y+hitTime*(vy-.5f*gravitySI*hitTime));
}
// An upward bed step is a wall to any packet entering below the sill.
JET_INLINE bool HitsBank(float entryY,float bed){
    return entryY<bed;
}
// Normal incidence matters. A fast sheet travelling alongside a wall
// has no normal closing speed. Depth gates drizzle and the local
// Froude number distinguishes a steep impact from a slow compression.
JET_INLINE float Breaking(float closing,float depth,float gravitySI){
    float v=max(0.f,closing-1.4f);
    float fr2=v*v/max(.1f,gravitySI*depth);
    return Ramp01(v/6.f)*Ramp01((fr2-.11f)/1.12f)*Ramp01((depth-.025f)/.31f);
}
#undef JET_INLINE
#ifdef __cplusplus
}
#endif
