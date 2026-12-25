// AI_NAV_PHYSICS_WATER. Metres, seconds. An opening is oriented from
// inlet to outlet. Re-evaluate both levels on every solver substep.
#ifndef ISEKAI_WATER_OPENING
#define ISEKAI_WATER_OPENING
#ifdef __cplusplus
#pragma once
#include <algorithm>
#include <cmath>
namespace Phys::WaterLoad {
using std::min;
using std::max;
using std::sqrt;
#define OPENING_FN inline
#else
#define OPENING_FN
#endif
// A resolved lintelled lane is already width-limited by NarrowFace.
// For an open channel retain any unoccupied width alongside the debris.
OPENING_FN float Unobstructed(float sampled,float occupied,float whole,bool narrow){
    float area=narrow?sampled:max(sampled,whole);
    // Zero area also occurs on completely dry faces.
    return 1.f-min(max(0.f,occupied),max(0.f,area))/max(1.e-8f,area);
}
// An internal face is a transport across the same breach, never an
// external outlet, even if the head (and hence the flux) reverses.
OPENING_FN bool BreachOutlet(bool internalFace,float side,float discharge){
    return !internalFace&&side*discharge>0.f;
}
OPENING_FN float SharedClearance(float wetA,float blockedA,float wetB,float blockedB,
                                float whole,bool narrow){
    return min(Unobstructed(wetA,blockedA,whole,narrow),Unobstructed(wetB,blockedB,whole,narrow));
}
OPENING_FN float DrivingHead(float upstream,float downstream,float sill){
    return max(0.f,upstream-max(sill,downstream));
}
OPENING_FN float JetExit(float head,float gravitySI){
    return sqrt(2.f*gravitySI*max(0.f,head));
}
// The area already includes contraction and entrance losses. Avoid
// reversing the gradient on a single step, even in a drained cell.
OPENING_FN float ThroughVolume(float head,float speed,float effectiveArea,float donorDepth,
                               float cellArea,float dt){
    float supply=cellArea*min(.25f*max(0.f,donorDepth),.45f*max(0.f,head));
    return min(supply,max(0.f,effectiveArea*speed*dt));
}
// A fixed hydraulic head limits the velocity. With less water available
// enforce Q = Av at the effective (already contracted) opening.
OPENING_FN float OpeningSpeed(float volume,float dt,float area,float headSpeed){
    if(area<=0.f||dt<=0.f)return 0.f;
    return min(max(0.f,headSpeed),max(0.f,volume)/(area*dt));
}
#ifdef __cplusplus
OPENING_FN unsigned OpeningBit(unsigned i){
#else
OPENING_FN uint OpeningBit(uint i){
#endif
    return 1u<<(((i*2654435761u)>>27u)&31u);
}
#ifdef __cplusplus
}
#endif
#undef OPENING_FN
#endif
