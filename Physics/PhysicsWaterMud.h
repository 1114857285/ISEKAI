// AI_NAV_WATER_MUD. The shallow sheet is water as long as little soil is in it.
// With more it is mud, a flood that has a strength of its own: it runs down a
// steep slope, stops on a gentle one, and stands there as a lobe with a rim.
// One layer, one solver; only these numbers depend on the share of soil.
//
// Yield stress and viscosity of mixtures of soil and water grow exponentially
// with the share of soil by volume, about a thousandfold from .10 to .40
// (O'Brien and Julien 1988): exp(23 c). The factor in front is set for a flow of
// debris: 4 kPa at .60, .4 at .50, which lets a metre of it come to rest on 12
// and on 1.5 degrees. Units: metres, tonnes, seconds, kPa.
#ifdef __cplusplus
#pragma once
#include <algorithm>
#include <cmath>
namespace Phys::Water::Mud {
#define MUD_INLINE inline
using std::exp;
using std::max;
using std::min;
#else
#define MUD_INLINE
#endif
// Below this share it is dirty water and follows the old laws to the letter. A
// current takes up .35 at most, and thickens a little where its water seeps
// away: that must not make mud of it. Above the second the grains touch, and it
// is soil again.
#define MUD_FROM .42f
#define MUD_MOST .62f
MUD_INLINE float MudYield(float c){return 4.06e-6f*exp(23.f*c);}        // kPa
MUD_INLINE float MudViscosity(float c){return 1.e-7f*exp(23.f*c);}      // kPa s
MUD_INLINE float MudWeight(float c){return 1.f+1.65f*c;}                // t/m^3
// The steepest surface, metres per metre, on which a layer of `h` stands still.
MUD_INLINE float MudHold(float c,float h,float gravitySI){
    return MudYield(c)/(MudWeight(c)*gravitySI*max(h,.02f));
}
// What is left of the speed after `dt`: the strength takes the same from fast
// and slow, the viscosity its share (laminar flow on a plane, 3 mu u / h^2), and
// the stones that jostle in it that of Voellmy's flows, g v^2 / 300 h.
MUD_INLINE float MudSlow(float c,float h,float speed,float dt){
    float d=max(h,.02f),weight=MudWeight(c);
    float strength=MudYield(c)/(weight*d)*dt;
    float left=max(0.f,1.f-strength/max(speed,1.e-5f));
    return left/(1.f+(3.f*MudViscosity(c)/(weight*d*d)+9.81f*speed/(300.f*d))*dt);
}
#ifdef __cplusplus
#undef MUD_INLINE
} // namespace Phys::Water::Mud
#endif
