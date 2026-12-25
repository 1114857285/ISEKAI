#include "IsekaiCastleRiftRuntime.h"
#include "IsekaiCastleBattlefield.h"
#include "IsekaiCastleBreach.h"
#include "IsekaiSiegeTestMaps.h"
#include "RenderScene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace IsekaiCastleRift {
namespace {
using V=Fracture::V;
namespace Castle=IsekaiCastleMap;
constexpr float reach=126.f;
constexpr unsigned maxRocks=174;
V Pos(DirectX::XMFLOAT3 p) {return {p.x,p.y,p.z};}
V Local(DirectX::XMFLOAT3 p) {return Pos(p)-V{Castle::kWorldOriginX,0.f,Castle::kWorldOriginZ};}
V Unit(V d) {
    const float s=d.x*d.x+d.y*d.y+d.z*d.z;
    return s>.000001f?d*(1.f/std::sqrt(s)):V{};
}
bool Same(EcsEntity a,EcsEntity b) {return a.id==b.id && a.generation==b.generation;}
}

bool Runtime::Bind(EcsWorld& world,IsekaiCastleBattle::BattlefieldVisit& visit,
    IsekaiCastleBreach::Panel& bay,EcsEntity hero,std::uint64_t identity) {
    Clear(world);
    if(!identity || !world.IsAlive(hero) || !walls.Bind(world,visit,bay)) {
        std::printf("[CastleRift] bind_failed visit=%llu\n",static_cast<unsigned long long>(identity));
        return false;
    }
    map_=IsekaiSiegeTestMaps::Selected();
    visit_=identity;
    hero_=hero;
    const auto& bodies=visit.Actors().Actors();
    for(std::size_t i=0;i<IsekaiCastleBattle::kAttackerCount && i<bodies.size();++i) {
        const auto actor=bodies[i];
        if(world.IsAlive(actor) && !Same(actor,hero))tracks_.push_back({actor});
    }
    std::printf("[CastleRift] bound=%llu map=%u assault=%zu\n",
        static_cast<unsigned long long>(visit_),unsigned(map_),tracks_.size());
    return true;
}

void Runtime::Clear(EcsWorld& world) {
    if(Bound())std::printf("[CastleRift] clear=%llu revisions=%u crossings=%u remainingPieces=%zu\n",
        static_cast<unsigned long long>(visit_),revision_,crossings_,debris_.size());
    walls.Clear(world);
    probe.Reset();
    tracks_.clear(); strikes_.clear(); debris_.clear();
    hero_={}; visit_=0; revision_=crossings_=casts_=sequence_=0;
    charge_=follow_=frame_=0.f; aiming_=down_=pending_=false;
}

bool Runtime::Input(EcsWorld& world,const PhysicsWorld& physics,bool allowed,bool held,
    DirectX::XMFLOAT3 eye,DirectX::XMFLOAT3 view) {
    const bool press=held && !down_;
    down_=held;
    const auto* stats=world.GetCombatStats(hero_);
    const auto* tr=world.GetTransform(hero_);
    if(!Bound() || !allowed || !stats || !stats->alive || !tr ||
       !physics.IsQueryAvailable() || !Fracture::Finite(Pos(eye)) || !Fracture::Finite(Pos(view))) {
        aiming_=false;
        return false;
    }
    if(press) {aiming_=true;charge_=0.f;}
    if(!aiming_ || held)return false;
    aiming_=false;

    // Third-person camera supplies only a point of interest. The projectile
    // starts at the caster and the native solver owns its first solid.
    const auto axis=Unit(Pos(view));
    if(axis.x==0 && axis.y==0 && axis.z==0)return false;
    PhysicsRaycastRequest req{};
    req.origin=eye; req.direction={axis.x,axis.y,axis.z}; req.maxDistance=reach;
    req.filter.ignoreOwnerKey=hero_.id;
    req.filter.includeTriggers=false; req.filter.includeCharacters=false;
    const auto aim=physics.Raycast(req);
    const auto focus=aim.hit?Pos(aim.position):Pos(eye)+axis*reach;
    const auto origin=Pos(tr->position)+V{0.f,1.86f,0.f};
    const auto launch=Unit(focus-origin);
    if(launch.x*axis.x+launch.y*axis.y+launch.z*axis.z<=0.f)return false;
    EcsProjectileComponent spell{};
    spell.owner=hero_;
    spell.faction=stats->faction;
    spell.kind=EcsProjectileKind::EliteMeteor;
    spell.terrainBurst=true;
    spell.fracturePower=charge_;
    constexpr float speed=36.f;
    spell.velocity={launch.x*speed,launch.y*speed,launch.z*speed};
    spell.gravity=0.f; spell.radius=.16f; spell.remainingSeconds=reach/speed;
    spell.visualScale=1.f; spell.trailEmitInterval=.025f;
    spell.damage=30.f; spell.splashRadius=3.6f; spell.splashMaxTargets=8;
    EcsTransformComponent arrow{};
    arrow.position={origin.x,origin.y,origin.z};
    arrow.rotationEulerRadians.y=std::atan2(launch.x,launch.z);
    arrow.useRotationQuaternion=false;
    const auto orb=world.CreateEntity("Combat.Projectile.SiegeStarfall");
    world.AddTransform(orb,arrow);
    const auto serial=world.AddProjectile(orb,spell).creationSerial;
    follow_=2.4f; ++casts_;
    std::printf("[CastleRift] cast=%llu aim=%llu charge=%.3f local=(%.2f,%.2f,%.2f)\n",
        static_cast<unsigned long long>(serial),static_cast<unsigned long long>(aim.ownerKey),charge_,
        focus.x-Castle::kWorldOriginX,focus.y,focus.z-Castle::kWorldOriginZ);
    return true;
}

void Runtime::Contact(const EcsProjectileComponent& shot,const PhysicsRaycastHit& hit) {
    if(!Bound() || !hit.hit || !shot.creationSerial || !Same(hero_,shot.owner))return;
    if(shot.kind!=EcsProjectileKind::EliteMeteor &&
       !(shot.kind==EcsProjectileKind::MagicBolt && shot.combatAction==EcsCombatActionId::StaffBolt))return;
    const auto p=Local(hit.position);
    if(!Fracture::Finite(p))return;
    V normal=Unit(Pos(hit.normal));
    if(std::fabs(normal.x)+std::fabs(normal.y)+std::fabs(normal.z)<.01f)normal=Unit(Pos(shot.velocity))*(-1.f);
    if(!Fracture::Finite(normal))return;
    if(std::any_of(strikes_.begin(),strikes_.end(),[&](const Strike& s){return s.serial==shot.creationSerial;}))return;
    // Resolve ownership before any edits: subsequent contacts in the same
    // physics batch can still legitimately refer to the old shape id.
    strikes_.push_back({p,normal,shot.creationSerial,walls.Owns(hit.ownerKey),
        shot.terrainBurst?std::clamp(shot.fracturePower,0.f,1.f):.46f});
    std::printf("[CastleRift] solid=%llu id=%llu material=%s accepted=%u local=(%.2f,%.2f,%.2f) n=(%.2f,%.2f,%.2f)\n",
        static_cast<unsigned long long>(shot.creationSerial),static_cast<unsigned long long>(hit.ownerKey),
        hit.debugName?hit.debugName:"-",unsigned(strikes_.back().accepted),p.x,p.y,p.z,normal.x,normal.y,normal.z);
}

void Runtime::Scatter(const Change& delta,const Strike& hit) {
    if(delta.rubble.empty())return;
    // Sample the removed material by occupied volume, not by box count.
    // Long greedy slabs must not become single flying walls.
    std::vector<float> weight;
    float mass=0.f;
    for(auto& box:delta.rubble) {
        auto d=box.Span();
        mass+=d.x*d.y*d.z;
        weight.push_back(mass);
    }
    const unsigned count=static_cast<unsigned>(std::clamp(7.f+mass*1.85f,8.f,86.f));
    if(debris_.size()+count>maxRocks)
        debris_.erase(debris_.begin(),debris_.begin()+(debris_.size()+count-maxRocks));
    auto seed=static_cast<std::uint32_t>(hit.serial)^0xb72d2185u;
    const auto randf=[&](){seed=1664525u*seed+1013904223u;return float(seed>>8)*(1.f/16777216.f);};
    const auto jitter=[&](){return randf()*2.f-1.f;};
    for(unsigned i=0;i<count;++i) {
        const auto k=std::lower_bound(weight.begin(),weight.end(),mass*(float(i)+randf())/count)-weight.begin();
        const auto& box=delta.rubble[static_cast<std::size_t>(k)];
        V d=box.Span();
        V point=box.lo+V{d.x*randf(),d.y*randf(),d.z*randf()};
        const float size=(i%6==0?.40f:.095f)+randf()*.24f;
        const auto toward=point-hit.pos;
        const auto n=hit.normal;
        const float depth=-(toward.x*n.x+toward.y*n.y+toward.z*n.z);
        V shove=Unit(toward+n*depth+V{jitter(),randf(),jitter()})*(2.f+4.f*randf());
        shove=shove+n*((depth<1.8f?1.f:-1.f)*(2.5f+randf()*5.f));

        shove.y+=1.f+randf()*4.f;
        if(size>.4f)shove=shove*.68f;
        const V span={size*(1.f+.28f*jitter()),size*(.52f+.3f*randf()),size*(.68f+.3f*jitter())};
        debris_.push_back({point,shove,span,{jitter()*6.f,jitter()*8.f,jitter()*4.f},
            2.6f+randf()*1.7f,0.f,.58f+.5f*randf(),0u});
    }
}

Report Runtime::Update(EcsWorld& world,const PhysicsWorld& physics,std::uint64_t step,
    float dt,bool gateOpen,bool bayOpen,void (*sync)()) {
    Report report;
    if(!Bound())return report;
    follow_=(std::max)(0.f,follow_-dt);
    frame_=Focus()?(std::min)(1.f,frame_+dt*5.5f):(std::max)(0.f,frame_-dt*3.f);
    if(aiming_)charge_=(std::min)(1.f,charge_+dt/1.15f);
    auto& device=walls.Gpu();
    for(auto& r:debris_) {
        r.age+=dt;
        if(r.bounces>=2)continue;
        r.velocity.y-=17.f*dt;
        r.p=r.p+r.velocity*dt;
        const float floor=(map_==IsekaiSiegeTestMaps::Map::Original?Castle::SampleTerrainTriangle(r.p.x,r.p.z):
            IsekaiSiegeTestMaps::TriangleHeight(map_,r.p.x,r.p.z))+.5f*r.span.y;
        if(r.p.y<floor) {
            r.p.y=floor;
            if(r.velocity.y<0.f) {
                r.velocity={.53f*r.velocity.x,-.31f*r.velocity.y,.53f*r.velocity.z};
                ++r.bounces;
            }
        }
    }
    debris_.erase(std::remove_if(debris_.begin(),debris_.end(),[](const Rock& r){return r.age>=r.life;}),debris_.end());
    std::vector<Fracture::Box> dirty;
    // Retire edits in contact order. An in-flight read never blocks movement
    // or drawing; another cast may already be on its way to the same wall.
    while(!strikes_.empty()) {
        const auto hit=strikes_.front();
        if(!hit.accepted) {
            report.contact=true;strikes_.erase(strikes_.begin());continue;
        }
        const V n=hit.normal;
        const float strength=.39f+1.22f*hit.power;
        Fracture::Carve op{};
        op.center=hit.pos-n*(1.68f*std::sqrt(strength));
        op.radii=V{2.75f+std::fabs(n.x),2.8f+std::fabs(n.y),2.75f+std::fabs(n.z)}*strength;
        op.seed=0xd3149au;
        op.roughness=.092f;
        if(!pending_ && device.Available()) {
            const auto start=device.Submit({op,hit.pos,n,sequence_+1},!walls.BayLive());
            if(start==Fracture::Start::Retry)break;
            if(start==Fracture::Start::Submitted) {++sequence_;pending_=true;break;}
            device.Reset();
        }
        Change change;
        if(pending_) {
            Fracture::Publication record;
            const auto status=device.Read(record);
            if(status==Fracture::Poll::Waiting)break;
            pending_=false;
            if(status==Fracture::Poll::Ready)change=walls.Publish(world,record);
            if(status!=Fracture::Poll::Ready||change.failed) {
                std::printf("[CastleRift] gpuPublicationRejected=%u fallback=cpu\n",sequence_);
                device.Reset();
            }
        }
        if(!device.Available())change=walls.Apply(world,op);
        report.contact=true;
        strikes_.erase(strikes_.begin());
        if(change.failed)report.failed=true;
        if(!change.Changed())continue;
        ++revision_;
        report.changed=true;
        dirty.insert(dirty.end(),change.rubble.begin(),change.rubble.end());
        if(!device.Available())Scatter(change,hit);
        std::printf("[CastleRift] step=%llu edit=%u removed=%u detached=%u boxes=%zu bodies=%zu debris=%zu gpu=%d\n",
            static_cast<unsigned long long>(step),revision_,change.cut,change.detached,change.rubble.size(),
            walls.ExtraRoots().size(),debris_.size(),int(device.Available()));
    }
    device.Tick(dt);
    if(report.changed)sync();
    report.passageChanged=probe.Update(world,physics,map_,step,dirty,walls.BayEdited());
    if(report.contact || report.passageChanged) {
        const auto& stats=probe.Stats();
        std::printf("[CastleRift] step=%llu failed=%u lanes=%zu tested=%u pending=%u reason=%s owner=%llu gate=%u bay=%u\n",
            static_cast<unsigned long long>(step),unsigned(report.failed),probe.Passages().size(),stats.tested,stats.pending,
            stats.firstFailure?stats.firstFailure:"-",static_cast<unsigned long long>(stats.firstOwner),unsigned(gateOpen),unsigned(bayOpen));

        for(const auto& lane:probe.Passages()) {
            std::printf("[CastleRift] lane=%u width=%.2f out=(%.2f,%.2f,%.2f) in=(%.2f,%.2f,%.2f)\n",
                lane.id,lane.width,lane.outside.x,lane.outside.y,lane.outside.z,
                lane.inside.x,lane.inside.y,lane.inside.z);
        }
        std::fflush(stdout);
    }
    if(!probe.Passages().empty())TrackCrossings(world,step,gateOpen,bayOpen);
    report.revision=revision_;
    report.crossings=crossings_;
    return report;
}

// Observability only: no input to pathing. Require the same live body to
// traverse the mouth and the wall thickness without a teleport or a climb.
void Runtime::TrackCrossings(const EcsWorld& world,std::uint64_t step,bool gateOpen,bool bayOpen) {
    for(auto& t:tracks_) {
        if(t.phase==3 || !world.IsAlive(t.actor))continue;
        const auto* stats=world.GetCombatStats(t.actor);
        const auto* x=world.GetTransform(t.actor);
        if(!x || !stats || !stats->alive) {t.phase=0;continue;}
        auto p=Local(x->position);
        bool found=false;
        for(const auto& lane:probe.Passages()) {
            const auto a=lane.outside,b=lane.inside;
            const float dx=b.x-a.x,dz=b.z-a.z,len=std::sqrt(dx*dx+dz*dz);
            if(len<.1f)continue;
            const float along=((p.x-a.x)*dx+(p.z-a.z)*dz)/len;
            const float side=((p.x-a.x)*dz-(p.z-a.z)*dx)/len;
            if(std::fabs(side)>lane.width*.5f || along< -3.f || along>len+2.f ||
               std::fabs(p.y-(a.y+(b.y-a.y)*std::clamp(along/len,0.f,1.f)))>.9f)continue;
            found=true;
            if(t.lane!=lane.id || std::fabs(t.previous-along)>1.2f)t.phase=0;
            t.lane=lane.id;
            t.previous=along;
            if(along<=1.f)t.phase=1;
            if(t.phase==1 && along>=len*.5f)t.phase=2;
            if(t.phase==2 && along>=len-.55f) {
                ++crossings_;
                t.phase=3;
                if(crossings_<=6 || crossings_%10==0)
                    std::printf("[CastleRift] crossed=%u step=%llu actor=%u:%u lane=%u pos=(%.2f,%.2f,%.2f) gate=%u bay=%u\n",
                        crossings_,static_cast<unsigned long long>(step),t.actor.id,t.actor.generation,lane.id,
                        p.x,p.y,p.z,unsigned(gateOpen),unsigned(bayOpen));
            }
            break;
        }
        if(!found)t.phase=0;
    }
}

void Runtime::Submit(RenderScene& render) const {
    using namespace DirectX;
    for(const auto& r:debris_) {
        const V span=r.span*std::clamp((r.life-r.age)*2.8f,0.f,1.f);
        const float spin=r.bounces>=2?0.f:r.age;
        XMFLOAT4X4 m;
        XMStoreFloat4x4(&m,XMMatrixScaling(span.x,span.y,span.z)*
            XMMatrixRotationRollPitchYaw(spin*r.spin.x,r.spin.y*r.age/(1.f+.8f*r.age),spin*r.spin.z)*
            XMMatrixTranslation(r.p.x+Castle::kWorldOriginX,r.p.y,r.p.z+Castle::kWorldOriginZ));
        PrimitiveRenderDesc d{};
        d.kind=PrimitiveMeshKind::Cube;
        d.size={span.x,span.y,span.z};
        d.baseColor={.47f*r.shade,.40f*r.shade,.325f*r.shade,1.f};
        d.roughness=.9f;
        d.materialFlags|=PrimitiveMaterialFlag_BlockSurface;
        d.textureTiling=.7f;
        render.SubmitPrimitiveMesh(m,d,"Siege.Fracture.FallingStone",0);
    }
}
} // namespace IsekaiCastleRift
