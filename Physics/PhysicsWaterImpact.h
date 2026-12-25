// AI_NAV_PHYSICS_WATER. Signed inward speeds are positive. Units: m, s,
// tonnes and kN. The bed slope and the normal speed are local face data.
#ifndef ISEKAI_WATER_IMPACT_H
#define ISEKAI_WATER_IMPACT_H
#ifdef __cplusplus
#pragma once
#include <algorithm>
#include <cmath>
namespace Phys::Water::Strike {
using std::min;
using std::max;
using std::sqrt;
#define SURF_INLINE inline
#else
#define SURF_INLINE
#endif
SURF_INLINE float UnitRamp(float value){
    float t=max(0.f,min(1.f,value));
    return t*t*(3.f-2.f*t);
}
// Fraction of a section whose incoming horizontal motion is intercepted.
// sin^2(slope) times the exposed fraction of the front face. A deeply
// submerged ledge and a gentle beach both have a small effect.
SURF_INLINE float BankExposure(float rise,float h,float spacing){
    float z=max(0.f,rise);
    float sin2=z*z/max(1.e-8f,z*z+spacing*spacing);
    return sin2*min(1.f,z/max(.015f,h));
}
// Match the two bands of the finite-volume face. A sealed lower cell can
// still have a passable upper surface. In an open arch only the thickness
// between soffit and lip can redirect the free stream. All heights are
// world ordinates. A covered lower cell can never jump through its roof.
struct FrontFace { float exposure; bool upper,closed; };
SURF_INLINE FrontFace Facing(float base,float depth,float ground,float soffit,float lip,float spacing,
                            bool roof,bool covered,bool deck,bool sealed){
    FrontFace f;
    const float level=base+depth;
    const bool sharedTop=deck&&(roof||!covered);
    f.upper=sharedTop&&level>lip;
    f.closed=sealed&&!f.upper;
    f.exposure=BankExposure(ground-base,depth,spacing);
    if(sharedTop){
        float start=(sealed||roof)?base:max(base,soffit);
        float band=max(0.f,min(level,lip)-start);
        float blocked=min(1.f,band/max(.015f,depth));
        // A lower river below a viaduct may climb the bed. An elevated
        // stream above a continuous deck cannot hit the buried terrain.
        f.exposure=(roof||sealed)?blocked:max(f.exposure,blocked);
        if(roof&&!f.upper)f.closed=true;
    }else if(sealed)f.exposure=1.f;
    return f;
}
// Redirect only the incoming, energetic component. No activation on a
// stationary lake, ordinary gravity-driven drawdown, or along-shore flow.
SURF_INLINE float CrestResponse(float exposure,float into,float h,float gravitySI){
    float head=into*into/max(.1f,gravitySI*h);
    return exposure*UnitRamp((h-.055f)*3.f)*UnitRamp((into-2.4f)*.16f)*UnitRamp((head-.055f)*1.32f);
}
// A finite outgoing sheet. Stripping a surface layer is bounded both
// by the incident discharge and by the donor depth at the current step.
SURF_INLINE float CrestLayer(float response,float h,float into,float spacing,float seconds){
    float swept=min(h,1.8f*spacing)*max(0.f,into)*seconds/spacing;
    return min(.18f*h,.41f*response*swept);
}
// Two incoming, oppositely directed mass fluxes per unit bed area.
// In the centre-of-mass frame the available energy (times 2/rho) is
// the reduced mass times the squared relative speed. A weak opposing
// trickle cannot turn the entire stronger stream into an upward jet.
struct Meeting {float depth,energy;};
SURF_INLINE Meeting Collision(float a,float b,float va,float vb){
    float reduced=max(0.f,a)*max(0.f,b)/max(1.e-12f,a+b);
    float relative=max(0.f,va)+max(0.f,vb);
    Meeting c={4.f*reduced,reduced*relative*relative};
    return c;
}
// Pressure head and incoming normal kinetic energy set the vertical
// scale. The mass share for each emission is limited separately.
SURF_INLINE float TurnSpeed(float into,float h,float gravitySI){
    float u=max(0.f,into),u2=u*u;
    return u*sqrt(1.26f*u2/max(.001f,u2+.38f*gravitySI*max(0.f,h)));
}
// The surface at a blocked face rises as the incident flux piles up.
// Split the same vertical energy into a thinner, faster escaping sheet.
// vy'² = vy² + w² and m' vy'² = m vy². Use a twofold speed limit
// for a bank. At a stagnation line the relative speed can be small
// while both feeds lift the surface quickly. Bound the extra ballistic
// height by one local depth there. No vertical work on a receding stage.
struct SheetSplit { float up,share; };
SURF_INLINE SheetSplit RisingSheet(float up,float stageSpeed,float units,float meetingHeadSq){
    float w=max(0.f,stageSpeed);
    float vy=max(0.f,up);
    float e=vy*vy;
    // Sub-quantum splashes cannot accelerate less than one full unit.
    float extra=meetingHeadSq>0.f?min(meetingHeadSq,w*w):w*w;
    float limit=meetingHeadSq>0.f?units:min(4.f,units);
    float gain=min(max(1.f,limit),1.f+extra/max(1.e-12f,e));
    SheetSplit s={vy*sqrt(gain),1.f/gain};
    return s;
}
// Resolved normal kinetic energy per unit mass versus the energy to
// raise a parcel through a turbulent mixing layer. Efficiency is a game
// closure, not a universal atomisation coefficient.
SURF_INLINE float AirFraction(float normal,float gSI){
    float u=max(0.f,normal);
    float u2=max(0.f,u*u-2.f*gSI*.085f);
    return u2/(u2+max(.001f,2.f*gSI*2.4f));
}
SURF_INLINE float SprayDemand(float volume,float normal,float drop,float gSI,float fraction){
    return max(0.f,volume)*AirFraction(normal,gSI)*fraction/max(1.e-9f,drop);
}
// Wall strike in free flight. The pair (away,up) is a dissipative turn
// in the vertical incidence plane. The old vertical component can keep
// a plunging sheet moving down even when its horizontal jet is reflected.
struct JetTurn {float away,up;};
SURF_INLINE JetTurn DeflectJet(float into,float vertical,float spread,float gSI){
    float u=max(0.f,into)*AirFraction(into,gSI);
    float ray=min(1.f,max(0.f,spread));
    JetTurn t={u*(.32f-.17f*ray),.72f*vertical+u*(.06f+.57f*ray*ray)};
    return t;
}
// A free jet hitting a bank samples a range of outgoing angles within
// one discharge interval. For uniform r in DeflectJet, E[r]=1/2,
// E[r^2]=1/3, E[r^4]=1/5. The sum of the two component variances is
// (.17^2/12 + .57^2*4/45)*u^2. Resolve it only above the mixing scale.
struct JetFan { JetTurn centre; float speed,share; };
SURF_INLINE JetFan ImpactFan(float into,float vertical,float spread,float gSI){
    float u=max(0.f,into)*AirFraction(into,gSI);
    float variance=(.17f*.17f/12.f+.57f*.57f*(4.f/45.f))*u*u;
    float f=UnitRamp(variance/max(.001f,2.f*gSI*.085f));
    JetTurn t=DeflectJet(into,vertical,spread,gSI);
    t.away+=f*(.235f*u-t.away);
    t.up+=f*(.72f*vertical+.25f*u-t.up);
    // Two opposite pairs have zero net impulse. Each of the four rays
    // carries at most 19%. Their combined 4*.19*.20^2 < .03129 leaves
    // room for dissipation and rounding, even at full separation.
    JetFan fan={t,.20f*u,.19f*f};
    return fan;
}
// Apply the same speed bound before and after contact impulses. Multiple
// fragments in one cell can otherwise exceed the step's wave-speed budget.
SURF_INLINE float CurrentLimit(float h,float spacing,float dt,float gravitySI){
    return min(85.f,max(0.f,.45f*spacing/dt-sqrt(gravitySI*max(0.f,h))));
}
// Each column owns one ejected layer per substep. Combine available
// kinetic energy before limiting the debit. Do not amplify launch speed
// just because more than one rigid body intersects the same cell.
SURF_INLINE float LayerSpeed(float amount,float energy){
    return amount>0.f?sqrt(max(0.f,energy)/max(1.e-12f,amount)):0.f;
}

// Low azimuthal modes shared by neighbouring pieces of an impact rim.
// x,y are the unit radial direction in the contact frame. The gradient
// gathers neighbouring trajectories into sheets, without giving the
// whole rim a preferred horizontal momentum. No per-lane trigonometry.
// Components are relative to the advecting water in units of lift speed.
struct RimMotion { float radial,tangent,rise; };
SURF_INLINE RimMotion ImpactRim(float x,float y,float jitter,float timeFraction){
    float c2=x*x-y*y,s2=2.f*x*y;
    float c3=c2*x-s2*y,s3=c2*y+s2*x;
    float c5=c3*c2-s3*s2,s5=c3*s2+s3*c2;
    float wave=.62f*c3+.38f*s5;
    float slope=1.90f*c5-1.86f*s3;
    float speed=min(1.f,.832f+.14f*wave+.028f*jitter);
    RimMotion m;
    m.radial=.36f+.055f*wave+.022f*jitter+.036f*timeFraction;
    m.tangent=.046f*slope;
    m.rise=sqrt(max(0.f,speed*speed-m.radial*m.radial-m.tangent*m.tangent));
    return m;
}

// A sub-grid jet is fed only by horizontal flux that actually refills
// a collapsing cavity. Gravity head and approach speeds bound the energy
// carried off by the accelerated fraction. Speeds and heads are in SI.
struct ClosureJet { float layer,speed; };
SURF_INLINE ClosureJet Refocus(float netRise,float incoming,float opposed,float deficit,
                              float contactSpeed,float weight,float depth,float dt,float gravitySI){
    ClosureJet j;
    j.layer=0;j.speed=0;
    float source=min(netRise,incoming);
    if(source<=.7f||opposed<=.18f||depth<=.13f||weight<=0.f||contactSpeed<=4.f)return j;
    float power=UnitRamp((source-.7f)/3.9f)*UnitRamp((opposed-.18f)/1.14f);
    float potential=2.f*gravitySI*max(0.f,deficit)+.64f*source*source+opposed*opposed;
    float bound=contactSpeed*contactSpeed;
    potential=min(potential,bound);
    j.speed=min(1.36f*contactSpeed,1.33f*sqrt(potential));
    // Even the fastest streamlet has <= 1.12 times the nominal speed.
    float cost=1.26f*j.speed*j.speed;
    float fraction=min(.43f,.78f*potential/max(.001f,cost));
    j.layer=power*min(.16f*depth,fraction*source*dt*min(1.f,weight));
    return j;
}
// The short-wave signal is a disturbance, not another mass source.
// Units: m/s. A parcel couples to a surface layer about half a sample deep.
SURF_INLINE float ReturnSpeed(float cubicMetres,float down,float dx){
    float water=.5f*dx*dx*dx;
    return min(5.8f,max(0.f,down)*cubicMetres/max(1.e-9f,water+cubicMetres));
}
SURF_INLINE float RingFlux(float distance,float radius,float width,float dx){
    float u=(distance-radius)/width;
    float e=max(0.f,1.f-u*u);
    return .53f*(width/dx)*(e*e)/max(.5f*dx,distance);
}
SURF_INLINE float RadialFalloff(float r2){
    float w=max(0.f,1.f-r2);
    return w*w;
}
#ifdef __cplusplus
// The body initially entrains a fraction of the displaced water. A
// short downward impulse cannot reverse it or transfer more kinetic
// energy than is available. Mass in tonnes, volume in cubic metres.
// A depression passing the bottom of a descending object is not a
// second entry. Require real upward clearance or a distinct lower reach.
struct ContactGate {
    bool armed=false,immersed=false;
    float last=0.f;
    bool Cross(bool wet,float y,float surface,float down,float halfHeight){
        const float clearance=max(.08f,.05f*halfHeight);
        if(!wet||y>surface+clearance){
            if(!immersed||y>last+clearance||down<-.4f||
               (y<last-2.f*halfHeight&&(!wet||surface<y-halfHeight))){
                armed=true;
                immersed=false;
            }
        }else if(y<=surface){
            const bool hit=armed&&down>1.35f;
            armed=false;
            if(!immersed)last=surface;
            immersed=true;
            return hit;
        }
        return false;
    }
};
struct Entry { float impulse=0.f, speed=0.f, radius=0.f; };
inline Entry Slam(float area,float volume,float mass,float down){
    if(area<=0.f||volume<=0.f||mass<=0.f||down<=1.35f)return {};
    const float radius=sqrt(area*.31830988618f);
    const float swept=min(volume,area*radius);
    const float added=.62f*swept;
    const float effective=added*mass/(mass+added);
    return {effective*down,sqrt(effective/swept)*down,radius};
}
} // namespace Phys::Water::Strike
#endif
#undef SURF_INLINE
#endif
