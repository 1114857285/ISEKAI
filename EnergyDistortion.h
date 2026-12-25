#pragma once
#include "FractureVolume.h"

// World-space extent of an energy field. Same units as a gameplay hit.
// Cross section perpendicular to axis is round. Stretch along the axis
// for a spheroid, or sweep it between two points for a beam / moving bolt.
namespace Energy {
using V=Fracture::V;
struct Volume {
    V centre{},axis{0,1,0};
    float radius=0,axialRadius=0,halfLength=0;
    static Volume Sphere(V p,float r){return {p,{0,1,0},r,r,0};}
    static Volume Spheroid(V p,V axis,float r,float depth){return {p,axis,r,depth,0};}
    static Volume Capsule(V from,V to,float r){
        const V d=to-from;
        const float span=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
        if(span<.001f)return Sphere(to,r);
        return {(from+to)*.5f,d*(1.f/span),r,r,.5f*span};
    }
    Volume Expanded(float k) const {return {centre,axis,radius*k,axialRadius*k,halfLength*k};}
};
struct Distortion {
    Volume field;
    float strength; // displacement as a fraction of the projected radius
    float width;    // fractional width of the compression and release bands
};
} // namespace Energy
