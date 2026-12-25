#pragma once
// AI_NAV_FRACTURE_FORESEE (architecture spec 2026-12-19, 1.3 and P2). Where a
// falling block will come to rest, without solving how. For what nobody can
// see: far away and well outside of the picture. A small network, taught with
// the solver's own collapses (Assembly::Teach, Tools/PhysicsAI/foresee.py),
// corrects the ballistic answer: how much further it slides or how much
// sooner it is stopped, how far such blocks scatter, and when it is over.
// It answers with a distribution and the caller draws from it, so a thousand
// blocks make a heap and not a point.
#include "FractureForeseeWeights.h"
#include "FractureTopology.h"
#include <algorithm>
#include <cmath>
namespace Fracture::Foresee {
// std::hypot guards against overflow, at ten times the price.
inline float Planar(float x,float z){return std::sqrt(x*x+z*z);}
struct State {
    V velocity{};       // m/s
    float size=1;       // m, side of a cube of its volume
    float drop=0;       // m, from its lowest point to the ground below
    float rise=0;       // m, ground at the ballistic landing over the ground below it now
};
struct Rest {float along,spreadAlong,spreadSide,seconds;};   // m along the way it goes, standard deviations, s
inline float Flight(const State& s){
    constexpr float g=9.80665f;
    return (s.velocity.y+std::sqrt(s.velocity.y*s.velocity.y+2*g*std::max(0.f,s.drop)))/g;
}
inline float Reach(const State& s){return Planar(s.velocity.x,s.velocity.z)*Flight(s);}
// The scale of what is left to say.
inline float Scale(const State& s){return s.size+.3f*std::max(0.f,s.drop)+.5f*Reach(s);}
inline void Features(const State& s,float (&f)[inputs]){
    const float reach=Reach(s),drop=std::max(0.f,s.drop),size=std::max(.05f,s.size);
    f[0]=std::log1p(drop/size);
    f[1]=std::log1p(drop);
    f[2]=Planar(s.velocity.x,s.velocity.z)*.1f;
    f[3]=s.velocity.y*.1f;
    f[4]=std::log(size);
    f[5]=std::clamp(s.rise/(reach+size),-2.f,2.f);
    f[6]=std::log1p(reach/size);
}
// Two hidden layers of tanh.
inline void Run(const float (&f)[inputs],float (&y)[outputs]){
    float a[hidden],b[hidden];
    for(int j=0;j<hidden;++j){float v=biasA[j];for(int i=0;i<inputs;++i)v+=(f[i]-middle[i])*rcpWidth[i]*weightA[i][j];a[j]=std::tanh(v);}
    for(int j=0;j<hidden;++j){float v=biasB[j];for(int i=0;i<hidden;++i)v+=a[i]*weightB[i][j];b[j]=std::tanh(v);}
    for(int j=0;j<outputs;++j){float v=biasC[j];for(int i=0;i<hidden;++i)v+=b[i]*weightC[i][j];y[j]=v;}
}
inline Rest Predict(const State& s){
    float f[inputs],y[outputs];
    Features(s,f);Run(f,y);
    const float scale=Scale(s);
    return {Reach(s)+scale*std::clamp(y[0],-3.f,6.f),scale*std::exp(std::clamp(y[1],-4.f,1.5f)),
            scale*std::exp(std::clamp(y[2],-4.f,1.5f)),std::clamp((Flight(s)+.1f)*std::exp(std::clamp(y[3],-1.f,3.f)),.2f,20.f)};
}
} // namespace Fracture::Foresee
