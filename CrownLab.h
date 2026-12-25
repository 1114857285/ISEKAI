#pragma once
// AI_NAV_CROWN_FLOW_LAB. All layout and scripted inputs live outside the
// simulation. Keep the station recipe version with every recording.
#include "CrownPlan.h"
#include "CrownTestBuild.h"
#include "RuntimeEnvironment.h"
#include <array>
namespace CrownCity::Lab {
inline constexpr U version=2, count=12, rate=90;
// V2 uses the actual dam face (5), isolates the pure flood (6), labels
// the entry pool (8) or selects the twin shot (9). V3 for 5 leaves the wall intact.
inline constexpr U Version(U id,bool pair=false){
    return id==5||id==6||id==8||(id==9&&pair)?version:1;
}
// The surf on the cliff is the only salt water; every lake and flood is fresh.
inline bool Salt(unsigned station){return station==7;}
inline constexpr bool HasControl(U id){return id==5||id==9||id==10||id==11;}
inline constexpr float step=1.f/rate;
inline constexpr float stationPitch=432.f;
// Identical flood courses, including the buried hard floor.
inline constexpr float lane=36.f,bankHalf=21.f,bankStart=-12.f,bankEnd=18.f;
// AI_NAV_PHYSICS_BREACH, station 11: two dikes 6 m high, both faces 1 : 2, a
// notch 8 % of the height deep and .9 of it wide in the crest, as in the
// IMPACT laboratory tests (Zhu 2006, 6.4). Recipe 1: the reservoir stays
// below the notch, water soaks through the dikes until they give way
// (AI_NAV_CROWN_SEEPAGE). Recipe 2: it runs over the notch and wears it down.
inline constexpr float dike=6.f,dikeNotch=.8f;
inline constexpr float DikePool(U recipe){return recipe==2?5.85f:5.f;}
// AI_NAV_CROWN_ELEMENTS, station 12: a pool, a wall to pour water over, a wood
// in a meadow and a house, with nothing going on (DX12_CROWN_ELEMENT_DEMO).
inline constexpr struct {float x,z;} elementPool{-42.f,-42.f},elementWall{-30.f,48.f},elementWood{66.f,-24.f},elementCabin{28.f,-24.f};
inline constexpr float elementDeep=3.f,elementGround=5.f;   // the reservoir wants its level above zero
// AI_NAV_CROWN_MOUNTAIN: station 12 with nothing but a mountain of blocks and a lake
// behind it (CrownMountain.inl). The shelf that both stand on, and the water on it.
inline constexpr float mountainShelf=27.f,mountainLake=44.f;
inline bool Mountain(){
    static const float show=GetEnvironmentFloat(L"DX12_CROWN_SHOW",0);
    static const bool on=Crown::TestBuild()&&(show==27.f||show==28.f);
    return on;
}
inline constexpr U firstCut=rate,secondCut=4*rate,fillDelay=7*rate;
struct Station {
    const char* name;
    float focusY,focusZ;
    float dyeX,dyeZ,dyeRadius;
    unsigned tagTick;
    std::array<V,6> probes;             // x,z local to the basin
    bool sealed=false;
    float repeatWidth=0; // translated channels share emission samples
};
inline constexpr Station stations[count]={
    {"bridge",17,-14, 0,-50,7.2f,295, {{{0,0,-69},{0,0,-48},{9,0,-36},{18,0,-36},{33,0,-24},{0,0,6}}}},
    {"flume",3,0, 0,-39,8,10, {{{0,0,-60},{0,0,-30},{0,0,0},{0,0,30},{0,0,60},{0,0,90}}}},
    {"valley",9,0, -33,-63,9,61, {{{-33,0,-63},{33,0,-63},{-15,0,-30},{15,0,-30},{0,0,3},{0,0,57}}}},
    {"street",8,-6, 0,-66,9,57, {{{0,0,-66},{0,0,-30},{-18,0,0},{18,0,0},{0,0,24},{0,0,57}}}},
    {"debris",4,0, 0,-60,22,250, {{{0,0,-24},{0,0,-6},{0,0,-3},{0,0,3},{0,0,9},{0,0,30}}}},
    {"combined",17,-4, 0,-51,9,208, {{{0,0,-78},{0,0,-48},{9,0,-36},{24,0,-36},{42,0,-15},{69,0,0}}}},
    {"headland",13,28, 0,0,22,1, {{{0,0,-30},{0,0,-6},{0,0,12},{0,0,24},{0,0,30},{0,0,36}}}},
    {"entry",16,0, 0,0,13,162, {{{0,0,0},{6,0,0},{12,0,0},{21,0,0},{33,0,0},{48,0,0}}}},
    {"orb",15,0, 0,0,16,90, {{{0,0,0},{6,0,0},{12,0,0},{21,0,0},{33,0,0},{48,0,0}}}},
    {"banks",12,0, 0,-66,55,128, {{{-lane,0,-30},{-lane,0,0},{-lane,0,30},{lane,0,-30},{lane,0,0},{lane,0,30}}},true,2*lane},
    {"levee",5,0, 0,-60,40,46, {{{-lane,0,-24},{-lane,0,0},{-lane,0,30},{lane,0,-24},{lane,0,0},{lane,0,30}}},true},
    {"elements",6,0, 0,0,16,9000, {{{-42,0,-42},{-30,0,-42},{-30,0,36},{-30,0,24},{0,0,0},{66,0,-24}}},true}
};
inline const Station& Recipe(U id){return stations[id-1];}
// AI_NAV_WATER_DRIP (test build, DX12_CROWN_DRIP=1, station 8): the pool
// stays still, nothing is dropped into it, and single one-litre parcels
// land in front of a close camera. This is the reference view for rings.
inline bool Drip(U id){
    static const bool on=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_DRIP",false);
    return on&&id==8;
}
// AI_NAV_WATER_BODY (test build, DX12_CROWN_DIP=1 or 2, station 8): a ball of
// 1.2 m that goes in and out of a still pool, or a boat of 6.4 m under way at
// 3.2 m/s: a draught of .65 m, a flat deck .5 m above the water. The reference views for water that is pushed, drawn along and
// carried up: does it follow the ball, and is there a wake?
inline U Dip(U id){
    static const U kind=Crown::TestBuild()?U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_DIP",0),0.f,3.f)):0u;
    return id==8?kind:0u;
}
inline bool Calm(U id){return Drip(id)||Dip(id);} // nothing else falls in
struct Probe {V p,v,half;float yaw=0,deck=0;}; // deck: above the centre, 0 for a ball
// Where it is `t` seconds after the start, over still water at height `top`.
inline Probe DipAt(U kind,V centre,float top,float t){
    Probe b;
    if(kind==1){
        constexpr float turn=6.2831853f/2.8f;
        const float u=std::max(0.f,t-1.f);
        b.half={.6f,.6f,.6f};
        b.p={centre.x,top+.55f+std::cos(turn*u),centre.z};
        b.v={0,-turn*std::sin(turn*u),0};
    }else{
        const float ramp=std::min(t,2.f),run=3.2f*(.25f*ramp*ramp+std::max(0.f,t-2.f));
        b.half={1.05f,.9f,3.2f};b.deck=.25f;
        b.p={centre.x-16.f+run,top+.25f,centre.z};
        b.v={3.2f*.5f*ramp,0,0};
        b.yaw=1.5707963f;
    }
    return b;
}
// DX12_CROWN_DIP=3: the boat, the ball and three stones in one pool, and rain
// (CrownGame): do waves of different origin run through each other?
inline constexpr U dippers=5;
inline U DipAll(U kind,V centre,float top,float t,Probe out[dippers]){
    if(kind<3){out[0]=DipAt(kind,centre,top,t);return 1;}
    out[0]=DipAt(2,centre,top,t);
    out[1]=DipAt(1,{centre.x+1.f,centre.y,centre.z+7.5f},top,t);
    constexpr struct {float x,z,r,start,every;} stones[]={{-3.5f,-6.5f,.42f,2.f,4.2f},{5.f,-5.f,.24f,3.4f,3.1f},{-6.5f,5.5f,.13f,1.2f,2.3f}};
    for(U k=0;k<3;++k){
        const auto& s=stones[k];
        auto& b=out[2+k];b={};
        b.half={s.r,s.r,s.r};
        // Dropped from 5 m; the water slows it to 2 m/s, then it lies there.
        const float u=t<s.start?-1.f:std::fmod(t-s.start,s.every),fall=std::sqrt(2*5.f/9.81f);
        float y=top+5.f+s.r,v=0;
        if(u>=0&&u<fall){y-=.5f*9.81f*u*u;v=-9.81f*u;}
        else if(u>=fall){
            const float w=u-fall,in=9.81f*fall-2.f,slow=std::exp(-w/.18f);
            y=top+s.r-2.f*w-.18f*in*(1-slow);v=-(2.f+in*slow);
            if(y<top-1.8f+s.r){y=top-1.8f+s.r;v=0;}
        }
        b.p={centre.x+s.x,y,centre.z+s.z};b.v={0,v,0};
    }
    return 5;
}
// Depth of the station 8 reservoir. DX12_CROWN_DRIP=2 makes it 2 m, shallow
// enough for the particle water (AI_NAV_WATER_FLIP).
inline float DripPool(){
    if(Dip(8))return 1.8f;
    static const float asked=GetEnvironmentFloat(L"DX12_CROWN_DRIP",0);
    return Drip(8)&&asked>1.5f?std::min(asked,12.f):12.f;
}
inline V Centre(U id){
    return {stationPitch*(float((id-1)%3)-1),0,stationPitch*(float((id-1)/3)-.5f)};
}
Plan Build(bool swapSoils=false);
}
