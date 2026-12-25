#pragma once
#include "CompanyFormat.h"

namespace isekai::dawn {
// Camera coordinates in metres relative to the actual Warfront centre.
// Absolute take time is independent from the light/cloth clock.
struct Lens {
    V3 eye,center;
    float fov, bank;
};
inline Lens interpolate(Lens a,Lens b,float amount) {
    return {a.eye+(b.eye-a.eye)*amount,a.center+(b.center-a.center)*amount,
        a.fov+amount*(b.fov-a.fov),a.bank+amount*(b.bank-a.bank)};
}
struct Camera {
    Lens lens;
    int shot;
    float elapsed;
    bool city;
    float theatre=-1;
};
inline Lens dolly(Lens a,Lens b,Lens c,float t) {
    return interpolate(interpolate(a,b,t),interpolate(b,c,t),t);
}
struct Move { float duration, first, last; Lens a,b,c; bool city=false, followRunner=false; };
inline constexpr float runFirst=49.43f,runLast=50.64f;
// Cut on the approach, not the flare. The lower camera stays on this side of
// the axis until the casualties are seen, then the west flank reveals scale.
inline constexpr float entrance=6.5f, showcase=8.75f;
inline constexpr float footPlant=3.83f, sendOff=footPlant+1.02f, catchLight=5.68f;
// The wall clock and the source-cue clock are distinct. Restore the
// stride/release cadence, linger only at the two contacts.
inline constexpr V2 marks[]={
    {0.00f,0.00f},
    {0.31f,0.56f},
    {0.57f,1.09f},
    {0.73f,1.36f},
    {1.01f,1.77f},
    {1.22f,2.00f},
    {1.30f,2.09f},
    {1.68f,2.68f},
    {2.23f,3.52f},
    {2.91f,4.45f},
    {3.21f,4.82f},
    {3.62f,5.33f},
    {footPlant,5.62f},
    {4.13f,6.20f},
    {4.50f,7.31f},
    {4.69f,7.65f},
    {sendOff,7.90f},
    {4.93f,8.05f},
    {catchLight,8.55f},
    {6.10f,9.18f},
    {7.38f,10.34f},
    {showcase,12.50f},
};
constexpr bool orderedCues(){
    for(size_t i=1;i<std::size(marks);++i)
        if(marks[i].x<=marks[i-1].x||marks[i].y<=marks[i-1].y)return false;
    return marks[std::size(marks)-1].x==showcase;
}
static_assert(orderedCues());
inline float screenTime(float t){
    for(size_t i=1;i<std::size(marks);++i){
        V2 a=marks[i-1],b=marks[i];
        if(t<=b.y)return a.x+(b.x-a.x)*sat((t-a.y)/(b.y-a.y));
    }
    return showcase;
}
inline float cueTime(float seconds){
    for(size_t i=1;i<std::size(marks);++i){
        V2 a=marks[i-1],b=marks[i];
        if(seconds<=b.x)return a.y+(b.y-a.y)*sat((seconds-a.x)/(b.x-a.x));
    }
    return marks[std::size(marks)-1].y;
}
inline Camera directCompany(float t,int hold);
inline constexpr Move edit[]={
    // Crest of the column. Rise over the first flash, then descend on the
    // opposite side of the smoke. The duellists emerge from the right flank.
    {3.50f,30.f,32.86f,
        {{-32,2.15f,-37},{-21,1.82f,-25},40,-2.4f},
        {{-23,4.85f,-44},{-21,2.12f,-25},42,0},
        {{-10,8.5f,-44},{-16,2.5f,-22},43,1.2f}},
    {3.00f,32.86f,35.34f,
        {{-24,2.5f,10},{-14,1.9f,21},42,1.3f},
        {{-20,2.08f,9.25f},{-15,1.8f,22},44,0},
        {{-13,3.74f,9},{-12,1.95f,24},43,-1.6f}},
    {2.80f,35.34f,37.78f,
        {{-41,14,-28},{-18,1,3},44,-1},
        {{-38,10,0},{-17,2,3},41,0},
        {{-30,5.4f,11},{-17,2,1},39,2}},
    {3.15f,37.78f,40.54f,
        {{14,3.95f,-15},{23,1.82f,-2},38,1.6f},
        {{27,2.47f,-13},{25,1.48f,0},40,-1},
        {{32,2.74f,-6},{25,1.74f,2},42,-2.6f}},
    {2.85f,40.54f,41.94f,
        {{29.52f,1.33f,-.13f},{25.19f,1.65f,2.11f},43,-3.3f},
        {{29.66f,1.46f,1.26f},{25.12f,1.61f,2.32f},45,-1.0f},
        {{30.36f,1.86f,.8f},{25.43f,1.68f,2.75f},44,1.2f}},
    {3.10f,41.94f,43.92f,
        {{33,2.67f,.53f},{24,1.08f,3.28f},44,1.4f},
        {{48,8.2f,-17},{22,2.72f,2.5f},42,0},
        {{51,12.4f,-42},{8,2.9f,3},41,-1}},
    {4.20f,43.92f,45.32f,
        {{-9.7f,2.58f,-30.05f},{-16.2f,1.6f,-19.4f},39,2.5f},
        {{-12.4f,1.56f,-30.7f},{-16.75f,2.31f,-19.6f},46,-2.2f},
        {{-18.9f,1.97f,-32.3f},{-17.23f,1.94f,-19.41f},43,-1.2f}},
    {4.20f,45.32f,runFirst,
        {{17.6f,2.02f,7.77f},{22.67f,1.45f,15.9f},37,1},
        {{8.7f,4.72f,4.35f},{23,1.8f,17},40,-1.1f},
        {{-2,11,-3},{28,3.67f,16},45,-2}},
    // Blue 4275: use his uninterrupted run after the spell, not the knockback.
    // This dolly is local to his pelvis, then opens up to show the encounter.
    {3.25f,runFirst,runLast,
        {{5.35f,.24f,1.42f},{-.28f,.36f,.61f},40,-2.2f},
        {{8.25f,.47f,-.87f},{-.32f,1.81f,1.24f},57,2.5f},
        {{7.05f,1.48f,-3.12f},{.85f,.21f,1.44f},40,-.6f},false,true},
    {6.20f,runLast,51.91f,
        {{-34,3.2f,-21},{-17,1.85f,-10},40,-2},
        {{-74,14,-47},{-2,3,-7},38,0},
        {{-134,49,-91},{-6,1,5},40,1}},
    // The second act begins with the intact curtain wall. Follow the assault
    // on the ground, cut to the defenders, then reveal the changing entrances.
    {5.f,20.4f,24.98f,
        {{39,12,-55},{5,7,-8},38,1.1f},
        {{21,19,-56},{1,7,-6},42,0},
        {{7,16,-52},{-5,6,-9},44,-1.3f},true},
    {4.4f,24.98f,29.1f,
        {{-6.5f,4.2f,-30},{1.6f,4.1f,-22.5f},39,-2},
        {{-5.8f,4.8f,-24},{1.65f,4.35f,-19},42,-.4f},
        {{-6,6.03f,-16.4f},{1.6f,4.23f,-16.8f},43,1.5f},true},
    {4.6f,29.1f,33.4f,
        {{22,11.7f,1.7f},{15,7,-11},45,1},
        {{17,13.8f,.7f},{12,5.3f,-16.8f},42,.5f},
        {{11,16.4f,-3.7f},{5,4.6f,-20},40,-1.4f},true},
    {3.65f,33.4f,36.93f,
        {{-33,5.4f,-22},{-19,4.1f,-11},41,-1.6f},
        {{-27.7f,6.2f,-19},{-19,5.7f,-8.3f},42,.35f},
        {{-24,8.3f,-17},{-19,6,-5.5f},44,1.8f},true},
    // Match the direction of the stone across the cuts. Never cut on the
    // break: the intact curtain and the first debris share the same view.
    {1.47f,36.93f,37.85f,
        {{.03f,3.39f,-28.13f},{4.27f,3.56f,-25.24f},43,-1.5f},
        {{-.73f,3.59f,-27.62f},{4.48f,3.48f,-25.42f},45,-2.3f},
        {{-2.31f,3.75f,-26.14f},{3.3f,4.67f,-23.65f},50,.4f},true},
    {1.16f,37.85f,38.58f,
        {{-5.56f,5.4f,-25.42f},{1.4f,7.29f,-20},43,-2},
        {{-8.4f,11.42f,-21.6f},{-1.21f,10.99f,-14.53f},43,.3f},
        {{-13.9f,13.5f,-17.28f},{-5.64f,8.82f,-7.52f},46,2.6f},true},
    {3.1f,38.58f,41.62f,
        {{-17.5f,8.86f,-14.5f},{-8.6f,6.47f,-3.51f},39,1.2f},
        {{-14.1f,6.6f,-14.65f},{-9.3f,5.29f,-3.17f},42,-.5f},
        {{-10.8f,4.96f,-12.87f},{-9.27f,4.58f,-2.66f},43,-1.3f},true},
    {3.02f,41.62f,44.6f,
        {{-2,4.25f,-11},{-9.7f,3.85f,-7.3f},41,-1.7f},
        {{-2.8f,5.f,-12.8f},{-9.3f,3.7f,-6.2f},42,-.5f},
        {{-5.8f,6.4f,-13},{-9.5f,4.5f,-3.5f},44,.7f},true},
    {3.6f,44.6f,47.08f,
        {{-8.6f,6.7f,-11},{-.6f,5,-1},39,.9f},
        {{-6.6f,6.5f,-9},{-.5f,4.85f,-1},41,-.4f},
        {{-4.5f,6.2f,-7},{-.3f,4.67f,-1},44,-1.4f},true},
    {4.2f,47.08f,51.12f,
        {{-70,29,-67},{5,8,8},40,-2},
        {{-44,18,-48},{3,6,3},41,-1},
        {{-24,12,-35},{3,7,1},43,1},true},
    {3.6f,51.12f,53.72f,
        {{-23,7.66f,-8.3f},{-19.2f,8.1f,-2.8f},43,-2},
        {{-22,10.5f,-7},{-18.8f,9.25f,-2.8f},42,1},
        {{-20.6f,11.21f,-6.35f},{-18.5f,9.5f,-1.04f},41,2},true},
    {3.8f,53.72f,57.52f,
        {{15.5f,4.82f,-13.4f},{1.2f,4.7f,-7.3f},37,1},
        {{11.4f,6.5f,-18.3f},{1.f,5.47f,-6.2f},37,-2},
        {{-.9f,9.25f,-21.8f},{-.5f,6.53f,-3.6f},38,-2.2f},true},
    {3.4f,57.52f,60.92f,
        {{20.7f,13.5f,5},{17,8.75f,-3.9f},41,1.4f},
        {{17.8f,18,16},{9,5,-11},44,.4f},
        {{6,26,36},{-1,5,-12},41,0},true}
};
// Retiming may linger on an impact but never accelerate the fight. When
// shortening a shot, trim source frames instead of compressing the performance.
constexpr bool validTiming(){
    float duration=0;
    bool crossed=false;
    for(size_t i=0;i<std::size(edit);++i){
        auto m=edit[i];
        if(m.duration<=0||m.last<=m.first||m.last-m.first>m.duration+.00001f)return false;
        if(i&&m.city==edit[i-1].city&&m.first!=edit[i-1].last)return false;
        if(i&&m.city!=edit[i-1].city) {
            if(crossed||!m.city||duration+showcase<44.999f||duration+showcase>45.001f)return false;
            crossed=true;
        }
        duration+=m.duration;
    }
    return crossed&&edit[0].duration+edit[1].duration==entrance&&
        duration+showcase>=Loop-.0001f&&duration+showcase<=Loop+.0001f;
}
static_assert(validTiming(),"Discontinuous, accelerated, or incomplete title take");
inline Camera frameAt(float t,int hold=-1) {
    if(t>=entrance&&t<entrance+showcase)return directCompany(cueTime(t-entrance),hold);
    float cursor=t>=entrance+showcase?t-showcase:t;
    int cut=0;
    while(cut+1<int(std::size(edit))&&cursor>=edit[cut].duration)
        cursor-=edit[cut++].duration;
    auto& move=edit[cut];
    float p=sat(cursor/move.duration);
    auto l=dolly(move.a,move.b,move.c,p);
    float timing=move.first+(move.last-move.first)*p;
    if(hold>=0){
        // The director controls framing only. All cameras see the same instant.
        float a=t*(XM_2PI/Loop),s=sinf(a),c=cosf(a);
        if(move.city){
            switch(hold){
            case 0:l={{-42+19*s,19+12*c,-45},{-2,6,1},38,0};break;
            case 1:l={{-23+4*s,10+2*c,-9},{-18.3f,8.5f,-3},43,0};break;
            case 2:l={{16+4*s,5.8f+2*c,-17},{1,5,-6},39,0};break;
            case 3:l={{41*s,34+11*c,-40},{0,7,5},49,0};break;
            }
        } else switch(hold){
        case 0:l={{-194+24*s,32+19*c,-46+23*c},{-35,4,-3},36,-1.3f*s};break;
        case 1:l={{-27+6*s,2.7f+1.6f*c,-35},{-17,1.52f,-23},37,1.1f*c};break;
        case 2:l={{8+6*s,1.6f+.86f*c,-31},{18,1.19f,-19},34,1.4f*s};break;
        case 3:l={{70*s,70+15*c,-97},{-12,1,5},45,0};break;
        }
    }
    return {l,cut,timing,move.city};
}

struct alignas(16) Frame {
    Matrix view, shadow;
    V4 eyeTime,right,up,forward,sun,viewport,focus,controls,counts;
    std::array<V4,8> fires;
    std::array<Matrix,MaxFixtures> fixtures;
    std::array<Matrix,CostumeJoints> bones;
    V4 theatre{},steel{},nock{},strike{},palm{};
    V4 edge{},vector{},drift{},flare{};
    std::array<V4,7> sweep{};
    std::array<V4,9> dash{};
    std::array<V4,25> blade{},hilt{};
    V4 stone{},contact{};
    std::array<V4,10> wake{};
};
static_assert(sizeof(Frame)<=65536);
inline V4 vec(V3 p,float w){return {p.x,p.y,p.z,w};}
inline void compose(Frame& f,Camera c,float t,float width,float height) {
    const Lens l=c.lens;
    V3 d=unit(l.center-l.eye),r=unit(cross({0,1,0},d)),u=cross(d,r);
    float a=XMConvertToRadians(l.bank);
    V3 top=u*cosf(a)+r*sinf(a);
    float aspect=width/height;
    float vfov=2*atanf(tanf(XMConvertToRadians(l.fov*.5f))*std::max(1.f,1.65f/aspect));
    XMStoreFloat4x4(&f.view, XMMatrixLookAtLH(point(l.eye), point(l.center), point(top)) *
        XMMatrixPerspectiveFovLH(vfov,aspect,.075f,1700.f));
    V3 light=c.city?unit({-.56f,.42f,-.74f}):unit({.91f,.265f,.52f});
    float reach=std::clamp(35.f+l.eye.y*5.6f,41.f,465.f);
    V3 center=l.eye+d*(reach*.46f);center.y=0;
    XMStoreFloat4x4(&f.shadow,XMMatrixLookAtLH(point(center+light*540),point(center),point({0,1,0}))*
        XMMatrixOrthographicLH(reach*1.45f,reach*.61f,5,1080));
    f.eyeTime=vec(l.eye,t);
    f.up=vec(top,tanf(vfov*.5f));
    f.right=vec(cross(top,d),aspect);
    f.forward=vec(d,float(c.shot));
    f.sun=vec(light,0);
    f.controls.y=c.city?1.f:0.f;
    f.theatre={c.theatre,0,0,0};
    if(c.theatre>=0){
        f.sun=vec(unit({.4f,.56f,.62f}),0);
        XMStoreFloat4x4(&f.shadow,XMMatrixLookAtLH(point(V3{-1,0,0}+unit({.4f,.56f,.62f})*32),
            point({-1,0,0}),point({0,1,0}))*XMMatrixOrthographicLH(23,17,.1f,72));
    }
    f.viewport={width,height,1/width,1/height};
    f.focus=vec(center,reach);
}
inline V3 xyz(V4 v){return {v.x,v.y,v.z};}
inline V3 eye(const Frame& f){return xyz(f.eyeTime);}
inline bool inView(const Frame& f,V3 p,float r) {
    V3 d=p-eye(f);
    float z=dot(d,xyz(f.forward));
    float h=z*f.up.w;
    return z>=-r&&fabsf(dot(d,xyz(f.right)))<h*f.right.w+2*r&&fabsf(dot(d,xyz(f.up)))<h+2*r;
}
inline bool castsShadow(const Frame& f,V3 p){
    V3 d=p-xyz(f.focus);
    float r=f.focus.w+12;
    return dot(d,d)<r*r;
}
} // namespace isekai::dawn
