#pragma once
// AI_NAV_CROWN_BATTLE. One set of real archers, one deity and one player.
// The immutable survey is reused on restart. Slots retain their identity
// through the archer's animation, launch, Jolt flight and landing.
#include "CrownLegionView.h"
#include "CrownVolleyView.h"
#include "CrownPerches.h"
#include "CrownAvatar.h"
#include "CrownMatter.h"
#include <array>

namespace CrownCity {
class Play;
class Battle {
public:
    static constexpr U Troops=companyCount*companySize, Lord=Troops, Deity=Troops+1, Count=Troops+2, None=~0u;
    bool active=false;
    std::array<SoldierView,Troops> view{};
    std::vector<ArrowView> arrows;
    AvatarPose deity{};
    bool Survey(const Matter&,const Plan&);
    void Arrange(const Matter&,V origin,float& yaw,float& pitch);
    void Reset(Play&);
    bool Finished()const{return outcome!=0;} U Outcome()const{return outcome;} U Living()const{return living;}
    void Guide(Play&,float dt,bool seek);
    void Advance(Play&,float dt);
    void Draw(Play&, RenderScene&)const;
    void Aim(Hit&,V from,V unit,float expand,bool divine)const;
    void Impact(Play&,const Fracture::Impact&,U type,bool divine,U direct,Fracture::PressureField);
    void Charge(Play&,V from,V to,bool divine,bool start);
    bool DivineCharge()const{return active&&deity.charge>0&&!deity.release&&Alive(Deity);}
    float DivinePower()const{return power;}
private:
    struct Actor {
        V p{},f{},v{};
        float hp=0,maximum=0,mass=0;
        float draw=0,flash=0,flight=0,rest=0,death=0,landing=0,apex=0,origin=0;
        U tile=None,rush=0;
        bool airborne=false,fired=false,physical=false;
    };
    struct Company {
        V centre{},axis{},aim{},lateral{};
        float delay=0,travel=0,lift=0,drawAt=0,firstShot=0,lastShot=0,pitch=0;
        U members=companySize,order=0,row=0,round=0,ready=0,released=0;
        V Target(U k)const{return aim+lateral*((float(k)-.5f*(companySize-1))*pitch);}
    };
    std::array<Company,companyCount> companies{};
    struct Arrow {
        V from,delta,head;
        float age,duration,lift,glow;
        bool opening;
    };
    struct Metrics {
        U shots=0,stopped=0,hits=0,air=0,launched=0,dropped=0,landed=0,formations=companyCount;
        U peak=0,peakAir=0,deadAir=0,casts=0,divineHits=0,playerHits=0,plunges=0;
        U openingHits=0,raised=0,masked=0;
        float arrowDamage=0,restored=0,rise=0,vertical=0;
    } data;
    std::vector<Perch> survey;
    std::array<Actor,Count> actors{};
    std::vector<Arrow> shots;
    V start{},throne{};
    U outcome=0,round=0,strategy=0,volleyId=0,rushId=0,tracked=None,living=Troops;
    float elapsed=0,delay=0,power=0,since=0,nextLog=0,nextVolley=0,ending=0;
    float divineWave=0,divineRam=0,divineRelease=0,warning=0;
    V divineAim{},divineDir{};
    bool Alive(U i)const{return i<Count&&actors[i].hp>0;}
    V Centre(U i)const;
    void God(Play&,float);
    void Archers(Play&,float);
    void Order();
    bool Sight(const Matter&,U);
    void Shoot(U);
    void Rain(Play&,float);
    void Harm(Play&,U to,float amount);
    void Toss(Play&,U,V impulse,bool loss=false);
    void Sync(Play&,U,float);
    void Status(Play&);
    void Log(const Play&)const;
};
} // namespace CrownCity
