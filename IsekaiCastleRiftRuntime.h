#pragma once
#include "IsekaiCastleRiftWalls.h"
#include "IsekaiCastleRiftProbe.h"
#include "EcsWorld.h"

class RenderScene;
namespace IsekaiCastleRift {
struct Report {
    bool changed=false, failed=false, contact=false, passageChanged=false;
    unsigned revision=0, crossings=0;
};

// Lifetime = one mounted visit. Contacts are copied, never ECS pointers;
// geometry publication is deferred until the projectile walk is complete.
class Runtime {
public:
    Walls walls;
    Probe probe;
    bool Bind(EcsWorld&,IsekaiCastleBattle::BattlefieldVisit&,IsekaiCastleBreach::Panel&,EcsEntity hero,std::uint64_t visit);
    void Clear(EcsWorld&);
    bool Bound() const {return visit_!=0;}
    bool Aiming() const {return aiming_;}
    float Charge() const {return aiming_?charge_:0.f;}
    bool Focus() const {return aiming_||follow_>0.f;}
    unsigned Casts() const {return casts_;}
    DirectX::XMFLOAT2 Framing() const {return {.88f*frame_,1.12f*frame_};}
    bool Input(EcsWorld&,const PhysicsWorld&,bool allowed,bool held,DirectX::XMFLOAT3 eye,DirectX::XMFLOAT3 view);
    void Contact(const EcsProjectileComponent&,const PhysicsRaycastHit&);
    Report Update(EcsWorld&,const PhysicsWorld&,std::uint64_t step,float dt,bool gateOpen,bool bayOpen,void (*sync)());
    void Submit(RenderScene&) const;
    unsigned Revision() const {return revision_;}
    unsigned Crossings() const {return crossings_;}
private:
    struct Strike {
        Fracture::V pos,normal;
        std::uint64_t serial;
        bool accepted;
        float power;
    };
    struct Track {
        EcsEntity actor{};
        unsigned lane=0,phase=0;
        float previous=0;
    };
    std::vector<Track> tracks_;
    std::vector<Strike> strikes_;
    struct Rock {
        Fracture::V p,velocity,span,spin;
        float life,age,shade;
        unsigned bounces;
    };
    std::vector<Rock> debris_;
    IsekaiSiegeTestMaps::Map map_{};
    EcsEntity hero_{};
    std::uint64_t visit_=0;
    unsigned revision_=0,crossings_=0;
    float charge_=0,follow_=0,frame_=0;
    unsigned casts_=0,sequence_=0;
    bool pending_=false;
    bool aiming_=false,down_=false;
    void Scatter(const Change&,const Strike&);
    void TrackCrossings(const EcsWorld&,std::uint64_t step,bool gateOpen,bool bayOpen);
};
}
