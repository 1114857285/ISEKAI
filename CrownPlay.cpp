#include "CrownPlay.h"
#include "CrownShader.h"
#include "Physics/PhysicsGpuWater.h"
#include "Physics/PhysicsGpuAir.h"
#include "Physics/PhysicsGpuMix.h"
#include "RuntimeEnvironment.h"
#include "Direct3D12.h"
#include "RenderScene.h"
#include "CrownPerches.inl"
#include "Res/fracture_units.hlsli"
#include "FracturePhysics.h"
#include "CrownTestBuild.h"
#include "CrownLab.h"
#include "LocalMind.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace CrownCity {
namespace {
using DeliveryClock=std::chrono::steady_clock;
double DeliveryMs(DeliveryClock::time_point a,DeliveryClock::time_point b){
    return std::chrono::duration<double,std::milli>(b-a).count();
}
// Keep cycles in their native unit. Wall time alone cannot distinguish
// CPU work from the render thread being descheduled or blocked.
ULONG64 DeliveryCycles(){
    ULONG64 value=0;
    return QueryThreadCycleTime(GetCurrentThread(),&value)?value:0;
}
constexpr V Up{0,1,0};
constexpr V humanHalf{.30f,.89f,.30f};
// Physical clearance excludes the floating diadem and articulated hands.
constexpr float giantMid=8.2f*giantScale,giantWidth=3.15f*giantScale;
constexpr V giantHalf{giantWidth,giantMid,giantWidth};
constexpr V sweepHalf{giantWidth-.05f,giantMid-.18f,giantWidth-.05f};
constexpr float giantLow=3.5f*giantScale,giantHigh=13.1f*giantScale,giantRadius=3.5f*giantScale;
// Keep a human-sized street in view. The reticle, lock-on and opening
// sightline all use the same off-axis camera even during the final settle.
constexpr float giantPivot=9.4f*giantScale,giantFocus=28.75f;
constexpr float giantShoulder=19.6f,giantRetreat=65.f;
V From(DirectX::XMFLOAT3 p){return {p.x,p.y,p.z};}
float Dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
float Length(V a){return std::sqrt(Dot(a,a));}
V Unit(V a){return a*(1.f/std::max(Length(a),.00001f));}
float Decay(float a,float dt){return std::max(0.f,a-dt);}
float Blend(float dt,float rate){return 1.f-std::exp(-dt*rate);}
float Ramp(float a,float b,float x){
    const float u=std::clamp((x-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}
constexpr float duration=.625f;
constexpr float maxPower=4.f;
constexpr float viewRange=4240.f;
constexpr float giantHeight=18.04f*giantScale;
constexpr float rushSpeed=76.f*giantScale;
constexpr float rushRadius=11.8f*giantScale;
constexpr float waveRadius=1.8f*giantHeight;
const float flightFactor=std::sqrt(giantScale);
using Type=Flash::Type;
}

float BlastRadius(float power){
    // One body height at normal charge. Preserve precision on a tap and
    // keep the top end bounded in districts with many breakable buildings.
    const float p=std::clamp(power,0.f,maxPower);
    const float surge=std::max(0.f,p-1.f);
    return giantHeight*((1.f+2.f*std::min(1.f,p))/3.f+surge*(.48f+.09f*surge));
}

#include "CrownBattle.inl"

bool Play::Begin() {
    End();
    Fracture::Topology topo;
    Fracture::Skin skin;
    const float requested=Crown::TestBuild()?GetEnvironmentFloat(L"DX12_CROWN_LAB",0):0;
    hud.lab.station=requested>=1&&requested<=Lab::count?U(requested):0u;
    intactWall=hud.lab.station&&GetEnvironmentFlag(L"DX12_CROWN_LAB_INTACT",false);
    twinShot=hud.lab.station&&GetEnvironmentFlag(L"DX12_CROWN_LAB_TWIN",false);
    cutBanks=hud.lab.station&&GetEnvironmentFlag(L"DX12_CROWN_LAB_TOE_CUT",false);
    slowDike=hud.lab.station&&GetEnvironmentFlag(L"DX12_CROWN_LAB_SLOW_DIKE",false);
    const auto plan=hud.lab.station?Lab::Build(GetEnvironmentFlag(L"DX12_CROWN_LAB_SWAP_SOILS",false)):days.next?std::move(*days.next):MakePlan();
    peaks=plan.peaks;peakTime=0;
    suspendedSite=0;
    if(hud.lab.station)for(U i=0;i<plan.sites.size();++i)
        if(plan.sites[i].use==Use::Rock)
            suspendedSite=i+1;
    CrownShader::Boot(" plan");
    ready=matter.Build(plan,topo,skin);
    CrownShader::Boot(" matter");
    ready=ready&&device.Init(topo,matter.land,{},&skin);
    if(ready&&!hud.lab.station&&!OnFrontier()&&!battle.Survey(matter,plan))std::puts("[CrownBattle] no supported roster");
    // The city as it was planned stays, to know what is missing of it (AI_NAV_CROWN_DAYS).
    if(ready&&Crown::TestBuild()&&!hud.lab.station&&!days.next){
        days.first=std::make_shared<Plan>(plan);
        days.from.resize(plan.masses.size());std::iota(days.from.begin(),days.from.end(),0u);
        days.worn.clear();
        days.planned[0]=plan.sites.size();days.planned[1]=plan.masses.size();days.planned[2]=plan.detail.size();
        days.lord=OnFrontier();
        if(days.lord){days.folk=20;days.board={0,matter.land.Sample(0,frontierBoard),frontierBoard};}
    }
    days.next.reset();
    if(!generation)hud.war=GetEnvironmentFlag(L"DX12_CROWN_BATTLE",false);
    Reset(true);
    return ready;
}
void Play::End() {
    device.Reset();
    ready=false;
    matter={};
    feedback.clear();fines.clear();bolts.clear();shots.clear();windfall.clear();parting.clear();strikes.clear();strikeOf.clear();
}
void Play::Reset(bool fresh){
    if(!fresh){
        Rewind();
        matter.Restore();
        device.Restart(hud.lab.station?&matter.land:nullptr);
    }
    ++generation;
    hydraulic={};
    const U station=hud.lab.station;
    const bool war=hud.war&&!station;
    last={};hud={};pose={};speed={};focus={};applying={};lastCheck=-1;
    hud.lab.station=station;
    hud.war=war;walker={};ascension={};chase={};battle.active=false;
    feedback.clear();fines.clear();bolts.clear();shots.clear();windfall.clear();parting.clear();strikes.clear();strikeOf.clear();floods.clear();crushQueue.clear();
    pending=charging=latched=quit=hide=photo=false;
    drownIn=0;frostIn=thawIn=0;
    elements.Reset(matter,true,&device);
    if(air)air->Clear();
    casts=contacts=impacts=cascades=sequence=frame=0;
    clock=arm=rush=pulse=loading=recoil=zoom=rushNext=after=showcase=chainLife=frameDt=0;
    // Last span of the south bridge, or the royal avenue below the
    // original aerial duel. Both start on a walkable surface.
    foot=war?V{10.f,0,-375.f}:V{-4.f,26.f,-912.f};pitch=.095f;yaw=0.f;
    if(OnFrontier()&&!station){foot={3.f,0,-15.f};pitch=.02f;yaw=-.12f;}
    if(station){
        hud.lab.recipe=Lab::Version(station,twinShot);
        if(station==2&&GetEnvironmentFlag(L"DX12_CROWN_LAB_SHORE",false))hud.lab.recipe=2;
        if(station==5&&intactWall)hud.lab.recipe=3;
        if(station==10&&GetEnvironmentFlag(L"DX12_CROWN_LAB_SWAP_SOILS",false))hud.lab.recipe=2;
        if(station==10&&cutBanks)hud.lab.recipe+=2;
        if(station==11&&slowDike)hud.lab.recipe=2;
        matter.land.samplePeriod=U(std::lround(Lab::Recipe(station).repeatWidth/matter.land.pitch));
        // The only place that uses it so far (AI_NAV_CROWN_SEEPAGE).
        matter.land.Seepage(station==11&&!slowDike&&Crown::TestBuild());
        if(matter.land.samplePeriod)std::printf("[Lab] control samplePeriod=%u\n",matter.land.samplePeriod);
        foot=Lab::Centre(station)+V{-46,42,-95};
        yaw=.27f;pitch=-.41f;
        pose.scale=giantScale;hud.mortal=false;
        if(station==12){                       // on foot at the pool, the elements in hand
            foot=Lab::Centre(station)+V{Lab::elementPool.x+6,Lab::elementGround+1,Lab::elementPool.z-34};
            yaw=-.1f;pitch=-.06f;
            hud.mortal=true;hud.lab.free=GetEnvironmentFloat(L"DX12_CROWN_ELEMENT_HAND",0)>0||std::abs(GetEnvironmentFloat(L"DX12_CROWN_ELEMENT_DEMO",0)-18)<1.5f||GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)<=0;
            hud.element=hud.lab.free?heldElement:0u;pose.scale=travellerScale;
        }
        std::printf("[Lab] start schema=%u station=%u name=%s hz=%u run=%u\n",
                    hud.lab.recipe,station,Lab::Recipe(station).name,Lab::rate,generation);
    }
    if(ready){
        foot.y=std::max(foot.y,matter.land.Sample(foot.x,foot.z));
        foot.y=matter.ClearHeight(foot,humanHalf);
    }
    pose.foot={foot.x,foot.y,foot.z};
    pose.yaw=yaw;pose.pitch=pitch;
    hud.ready=ready&&device.Available();hud.failed=!hud.ready;
    if(ready){battle.Reset(*this);Camera(0);}
    std::printf("[Crown] restart=%u ready=%d materials=%.1f\n",generation,int(ready),matter.capacity);
}
Report Play::Stats() const {
    return {foot,eye,look,focus.point,sequence,generation,casts,contacts,impacts,cascades,
        hud.pause,hud.failed,charging,pending||!shots.empty()||!strikes.empty()||!bolts.empty(),matter.destroyed};
}

Hit Play::Trace(V from,V unit,float distance,V half,float minMass,bool surface) const {
    Hit h=matter.Trace(from,unit,distance,half,surface);
    h.travel=unit;
    if(device.CastDebris(from,unit,half,h.distance,h.normal,h.body,minMass)){
        h.tile=~U{};h.surface=false;h.point=from+unit*h.distance;
    }
    return h;
}
void Play::TrackImpact(V root,V ideal,float scale,float dt){
    // The camera is an observer outside the building. A wall is allowed
    // to hide the character. Only the physical breach reveals them again.
    const V f{std::sin(yaw),0,std::cos(yaw)},r{f.z,0,-f.x};
    const float span=Length(ideal-root);
    const float clearance=.15f+.55f*scale;
    const V lens{clearance,clearance,clearance};
    auto place=[&](V offset){
        V p=ideal+(r*offset.x+Up*offset.y+f*offset.z)*scale;
        p.y=std::max(p.y,matter.land.Sample(p.x,p.z)+clearance+.2f);
        return p;
    };
    auto blocked=[&](V p,V target,float leave){
        const V segment=target-p;
        const float distance=Length(segment)-leave;
        return distance>0&&matter.Trace(p,Unit(segment),distance,lens,false,false).Found();
    };
    const bool manual=charging||photo||clock<chase.manualUntil;
    if(clock>=chase.nextProbe){
        chase.nextProbe=clock+.085f;
        // Lead the contact by a fraction of a second. Ignore free debris,
        // so each falling brick cannot start another camera movement.
        const float drive=rush?rushSpeed:Dot(speed,f);
        bool closing=false;
        if(!manual&&!hud.transforming&&drive>8.f){
            auto h=matter.Trace(foot+Up*giantMid,f,std::min(64.f,drive*.42f),sweepHalf,false,false);
            closing=h.Found()&&!matter.contact[h.tile].bedrock;
        }
        const bool action=!manual&&(closing||clock<chase.impactUntil)&&std::abs(pitch)<.8f;
        // Leave the last few metres to the collision: when engulfed, look
        // at the facade and debris rather than chasing a visible head.
        const float leave=std::min(.53f*span,(action?23.f:14.f)*scale);
        const V preferred=action?V{21,12,5}:V{};
        V best=preferred;
        float cost=1.e9f;
        for(V local:{preferred,V{},V{0,22,2},V{18,31,4},V{-21,19,0},V{-38,28,5},V{0,50,10}}){
            const V p=place(local);
            if(matter.Obstructed(p))continue;
            const bool hidden=blocked(p,root,leave);
            float score=Length(local-preferred)+.32f*Length(local-chase.goal);
            if(hidden)score+=blocked(p,root+Up*(12.f*scale),leave)?92.f:37.f;
            if(blocked(eye,p,0.f))score+=25.f;
            if(score<cost){cost=score;best=local;}
            if(!hidden&&cost<10.f)break;
        }
        chase.goal=best;
    }
    if(manual&&clock<chase.impactUntil)chase.goal={};
    chase.offset=chase.offset+(chase.goal-chase.offset)*Blend(dt,manual?10.f:Length(chase.goal)>1.f?6.f:3.6f);
    const V desired=place(chase.offset);
    V p=eye;
    // Sweep the lens itself, never a boom from the player's chest. Slide
    // along the facade until a window opens or the wall actually falls.
    for(int i=0;i<3;++i){
        V step=desired-p;
        const float len=Length(step);
        if(len<.001f)break;
        const V dir=Unit(step);
        const auto hit=matter.Trace(p,dir,len,lens,false,false);
        if(!hit.Found()){p=desired;break;}
        p=p+dir*std::max(0.f,hit.distance-.05f);
        const V rest=desired-p;
        const V slide=rest-hit.normal*Dot(rest,hit.normal);
        const float along=Length(slide);
        if(along<.001f)break;
        const V tangent=Unit(slide);
        const auto edge=matter.Trace(p,tangent,along,lens,false,false);
        p=p+tangent*std::max(0.f,edge.distance-.05f);
        if(!edge.Found())break;
    }
    // A high-speed flight can leave the old lens stranded on the other
    // side of an entire block. Recover at a clear exterior position.
    if(Length(p-root)>span*1.8f||Length(p-root)<span*.46f||matter.Obstructed(p)){
        const V fallback=place(chase.goal);
        if(!matter.Obstructed(fallback))p=fallback;
    }
    p.y=std::max(p.y,matter.land.Sample(p.x,p.z)+clearance+.1f);
    eye=p;zoom=Length(eye-root);
    const V framed=ideal+look*(span+6.f*scale)-eye;
    if(Length(framed)>.1f&&Dot(Unit(framed),look)>.2f)look=Unit(framed);
}
void Play::Camera(float dt){
    V f{std::sin(yaw),0,std::cos(yaw)},r{f.z,0,-f.x};
    look=f*std::cos(pitch)+Up*std::sin(pitch);
    if(hud.mortal){
        const V neck=foot+Up*1.5f;
        V dest=neck+r*.56f+Up*.29f-look*3.95f;
        dest.y=std::max(dest.y,foot.y+.23f);
        const V arm=dest-neck;
        const V dir=Unit(arm);
        const auto hit=matter.Trace(neck,dir,Length(arm),{.16f,.16f,.16f},true,false);
        const float safe=std::max(.01f,hit.distance-.08f);
        zoom=dt<=0||safe<zoom?safe:zoom+(safe-zoom)*Blend(dt,12.f);
        eye=neck+dir*zoom;
        focus={};focus.point=eye+look*viewRange;
        return;
    }
    const V root=foot+Up*giantPivot;
    V pivot=foot+r*giantShoulder+Up*giantFocus;
    V dest=pivot-look*(giantRetreat+7.5f*pose.ram-2.2f*pose.charge);
    const float shake=hud.impact*hud.impact;
    dest=dest+Up*(shake*.42f*std::sin(clock*64))+r*(shake*.24f*std::cos(clock*78));
    dest.y=std::max(dest.y,matter.land.Sample(dest.x,dest.z)+1.2f);
    TrackImpact(root,dest,1.f,dt);
    focus=Trace(eye,look,viewRange);
    if(battle.active)battle.Aim(focus,eye,look,.15f,false);
    hud.targeting=focus.Found();
}
void Play::Crush(V step,float fraction,bool growing){
    // At most one unconfirmed contact. Re-query the actual surviving boxes
    // on publication rather than accumulating one blow per displayed frame.
    if(pending||(!shots.empty()&&(shots.front().hit.squeeze||shots.front().type!=Type::Collapse)))return;
    if(growing&&fraction>=.99999f)ascension.finalContact=false;
    const V dir=Unit(step);
    const V pad{std::abs(step.x),std::abs(step.y),std::abs(step.z)};
    const V middle=foot+Up*(giantMid*fraction)+step*.5f;
    const V half=giantHalf*fraction+pad*.5f-V{0,.16f,0};
    const float shoulder=4.9f*fraction;
    auto contact=matter.CrushContact(middle,half,shoulder);
    if(!contact.Found())return;
    if(!growing)chase.impactUntil=clock+.58f;

    // Only extend into the next course once solid material is touched.
    // The lower extent stays above the supporting deck even during growth.
    const float extra=growing?std::min(1.2f,(1.f-fraction)*giantWidth):0.f;
    // A shoulder touching a thin ledge still has to cover that precise
    // height. Do not move its lower edge up when widening the next cut.
    const V offset=contact.point-middle;
    const bool shoulderHit=std::abs(offset.x)>half.x||std::abs(offset.z)>half.z;
    const float rise=shoulderHit?0.f:extra*giantMid/giantWidth;
    const float bite=growing?0.f:std::min(4.f,1.f+.052f*Length(speed));
    const V lead{dir.x*.5f*bite,shoulderHit?0.f:.5f*bite*std::max(0.f,dir.y),dir.z*.5f*bite};
    const V centre=middle+Up*rise+lead;
    const V extent=half+V{extra+std::abs(lead.x),rise+std::abs(lead.y),extra+std::abs(lead.z)};
    Fracture::Impact edit{};
    edit.carve={centre,extent,0,0};
    edit.contact=contact.point;
    edit.collision=edit.squeeze=true;edit.expanding=growing;
    edit.overhang=shoulder;
    edit.travel=growing?Unit(contact.point-middle+Up*.25f):Unit(dir+Up*.14f);
    edit.normal=edit.travel*-1.f;
    edit.closing=growing?15.f+22.f*fraction:std::clamp(Length(speed),12.f,68.f);
    // Tonnes and metres per second. Only a fraction of the effective
    // mass couples through contact. The solver divides it over exposed faces.
    edit.impulse=2600.f*fraction*fraction*fraction*edit.closing;
    shots.push_front({edit,Type::Collapse});
    ++contacts;
}
void Play::Move(V delta,bool charge){
    const V up{0,giantMid,0},half=sweepHalf;
    const V lo{-1420,-200,-1420},hi{1420,1510,1420};
    const auto& land=matter.land;
    const bool follow=foot.y-land.Sample(foot.x,foot.z)<.12f&&delta.y<=.0001f;
    // Sweep the whole travelled segment, then project the rest along the facade.
    // Stop at intact matter even in a rush, until GPU publishes a real opening.
    for(int i=0;i<3;i++){
        V goal=Fracture::Min(hi,Fracture::Max(lo,foot+delta));
        float floor=land.Sample(goal.x,goal.z);
        if(follow){
            // At a bank the terrain drops away underneath the first deck.
            // Probe the next footprint before applying the downslope motion.
            // Use surviving solids so the same rule never spans a new gap.
            const V origin{goal.x,foot.y+.53f,goal.z};
            auto support=matter.Trace(origin,Up*-1.f,.99f,{half.x,0,half.z},false);
            if(support.Found())floor=std::max(floor,support.point.y);
            goal.y=std::max(floor,goal.y-std::min(3.f,Length(delta)*.66f));
        }
        else goal.y=std::max(floor,goal.y);
        V d=goal-foot;float length=Length(d);
        if(length<1.e-5f)break;
        d=d*(1.f/length);
        auto h=charge?Trace(foot+up,d,length,half,12.f,false):
            matter.Trace(foot+up,d,length,half,false,false);
        if(!charge){
            // The leading shoulder can cross a whole wall while an earlier
            // hit is in flight. Sweep it as well as the narrower torso.
            const float band=giantMid-.16f;
            const V shoulder=foot+up+Up*(.42f*band);
            const V wide{half.x+4.9f,.22f*band,half.z+4.9f};
            auto edge=matter.Trace(shoulder,d,h.distance,wide,false,false);
            if(edge.Found()&&std::abs(edge.normal.y)<.5f&&!matter.contact[edge.tile].bedrock)h=edge;
            const float reach=h.Found()?std::min(length,h.distance+.035f):length;
            // Landing on a roof must not punch out the floor below us.
            if(!h.Found()||h.normal.y<.5f)Crush(d*reach,1.f,false);
            device.PushDebris(foot+up,d,half,reach,Length(speed));
        }
        if(!h.Found()){foot=goal;break;}
        foot=foot+d*std::max(0.f,h.distance-.02f);
        if(charge){
            if(!latched){
                latched=true;
                chase.impactUntil=clock+.58f;
                h.point=h.point-V{h.normal.x*half.x,h.normal.y*half.y,h.normal.z*half.z};
                Burst(h,rushRadius,Type::Charge);
                ++contacts;
            }
            break;
        }
        // Keep momentum against a yielding wall until the GPU confirms
        // the breach. Rock and load-bearing floors still slide normally.
        if(h.tile<matter.contact.size()&&!matter.contact[h.tile].bedrock&&h.normal.y<.5f)break;
        delta=goal-foot;
        delta=delta-h.normal*Dot(delta,h.normal);
        speed=speed-h.normal*Dot(speed,h.normal);
    }
}

void Play::Cast(){
    ++casts;
    charging=false;
    const V hand=From(CastingPoint(pose));
    const V start=foot+Up*(9.f*pose.scale),lip=hand-start;
    // A real foreground wall may cover the reticle during a breach. A
    // projectile must still leave the hand forward and hit its first solid.
    const V sight=Unit(focus.point-hand);
    const V dir=Dot(sight,look)<.1f?look:sight;
    recoil=.48f;
    auto blocked=Trace(start,Unit(lip),Length(lip),{.24f,.24f,.24f});
    if(battle.active)battle.Aim(blocked,start,Unit(lip),.24f,false);
    if(blocked.Found()){
        Burst(blocked,BlastRadius(loading),Type::Orb);
        ++contacts;
        return;
    }
    bolts.push_back({hand,dir,426.f+112.f*loading,loading,viewRange,BlastRadius(loading)});
}
// AI_NAV_PHYSICS_LOAD_GRAPH: an overloaded support gives way under the
// weight above it: a downward blow on that tile, one per free edit slot.
static bool Together(){static const bool on=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_STRIKES",true);return on;}
void Play::Crushes(){
    device.TakeCrushing(crushTaken);
    if(Together()){
        U said=0;
        for(const auto& c:crushTaken)if(c.tile<matter.contact.size()){
            Fracture::Impact edit{};
            edit.carve={c.centre,c.half*.7f,0x9e37u^c.tile,.14f};
            edit.contact=c.centre+V{0,c.half.y,0};edit.normal=Up;edit.travel=Up*-1.f;
            edit.collision=true;edit.struck=matter.contact[c.tile].structure+1;
            edit.closing=4.f;edit.impulse=.5f*c.load/9.81f*4.f;
            Struck(std::move(edit),c.tile);
            ++cascades;
            if(++said<=3)std::printf("[LoadGraph] crush tile=%u at %.1f,%.1f,%.1f ratio=%.2f load=%.0f kN\n",c.tile,c.centre.x,c.centre.y,c.centre.z,c.ratio,c.load);
        }
        return;
    }
    for(const auto& c:crushTaken)crushQueue.push_back(c);
    while(crushQueue.size()>8)crushQueue.pop_front();
    if(pending||!shots.empty()||crushQueue.empty())return;
    std::sort(crushQueue.begin(),crushQueue.end(),[](const auto& a,const auto& b){return a.ratio>b.ratio;});
    const auto c=crushQueue.front();crushQueue.pop_front();
    Fracture::Impact edit{};
    edit.carve={c.centre,c.half*.7f,0x9e37u^c.tile,.14f};
    edit.contact=c.centre+V{0,c.half.y,0};edit.normal=Up;edit.travel=Up*-1.f;
    edit.collision=true;
    edit.closing=4.f;edit.impulse=.5f*c.load/9.81f*4.f;   // the load above, arriving at 4 m/s
    shots.push_back({edit,Type::Collapse});
    ++cascades;
    std::printf("[LoadGraph] crush tile=%u at %.1f,%.1f,%.1f ratio=%.2f load=%.0f kN\n",c.tile,c.centre.x,c.centre.y,c.centre.z,c.ratio,c.load);
}
// The same tile again before its turn: one wound, of the heavier blow.
void Play::Struck(Fracture::Impact edit,U tile){
    if(strikeOf.size()!=matter.contact.size()){strikeOf.assign(matter.contact.size(),0);strikes.clear();}
    if(U& at=strikeOf[tile]){
        auto& s=strikes[at-1];
        if(edit.impulse*edit.closing>s.hit.impulse*s.hit.closing)s.hit=std::move(edit);
    }else{
        strikes.push_back({std::move(edit),tile,clock});at=U(strikes.size());
    }
}
// The longest waiting first, one for each structure.
bool Play::TakeStrikes(Fracture::Impact& batch){
    constexpr size_t most=32;
    static std::vector<U> sites;
    sites.clear();
    size_t kept=0;
    U spent=0;
    float waited=0;
    for(size_t i=0;i<strikes.size();++i){
        auto& s=strikes[i];
        const auto& part=matter.contact[s.tile];
        strikeOf[s.tile]=0;
        if(part.solids.empty()){++spent;continue;}          // it went with something else meanwhile
        if(sites.size()<most&&std::find(sites.begin(),sites.end(),part.structure)==sites.end()){
            waited=std::max(waited,clock-s.since);
            if(sites.empty())batch=std::move(s.hit);else batch.rest.push_back(std::move(s.hit));
            sites.push_back(part.structure);
            continue;
        }
        if(kept!=i)strikes[kept]=std::move(s);
        ++kept;
        strikeOf[strikes[kept-1].tile]=U(kept);
    }
    strikes.resize(kept);
    strikesSpent+=spent;
    if(!sites.empty())std::printf("[Strikes] edit=%u walls=%zu waiting=%zu gone=%u longest=%.2f s\n",sequence+1,sites.size(),kept,spent,waited);
    return !sites.empty();
}
void Play::FloodLoad(const Phys::WaterLoad::Grid& grid,float seconds){
    device.WaterLoads(grid,seconds,hydraulic);
    matter.land.Scour(hydraulic.sweeps,grid,seconds);
    auto kind=[&](U site){
        return site&&site<=matter.structures.size()?matter.structures[site-1].use:Use::Rock;
    };
    auto building=[](Use k){
        return k==Use::House||k==Use::Hall||k==Use::Spire||k==Use::Bastion||k==Use::Crown;
    };
    for(const auto& load:hydraulic.readings){
        if(!building(kind(load.site)))continue;
        ++hydraulic.wet;
        if(!hydraulic.peak.site||load.Ratio()>hydraulic.peak.Ratio())hydraulic.peak=load;
    }
    if(hud.lab.station&&hydraulic.localSite){
        std::printf("[Breach] load t=%.3f site=%u head=%.3f kPa=%.3f damage=%.4f aperture=%.5f paths=%zu\n",
            clock,hydraulic.localSite,hydraulic.localHead,hydraulic.localLoad,
            hydraulic.localDamage,hydraulic.localArea,hydraulic.openings.size());
    }
    if(hydraulic.tear.breach&&!pending&&shots.empty()){
        const auto& hit=hydraulic.tear;
        shots.push_back({hit,Type::Collapse});
        std::printf("[Breach] release t=%.3f site=%u point=%.2f,%.2f,%.2f direction=%.1f,%.1f impulse=%.2f\n",
          clock,hit.struck,hit.contact.x,hit.contact.y,hit.contact.z,hit.travel.x,hit.travel.z,hit.impulse);
        return;
    }
    const auto& h=hydraulic.yield;
    // One release at a time. What rubble breaks meanwhile is no reason to wait:
    // in a falling city there is always some of that on its way.
    const bool ours=pending&&(!Together()||applying.flooded||applying.settlement||applying.breach);
    if(!h.flooded||ours||!shots.empty())return;
    shots.push_back({h,Type::Collapse});
    ++hydraulic.submitted;
    const auto& g=hydraulic.giving;
    const auto k=kind(g.site);
    if(building(k)){
        ++hydraulic.buildings;
        if(!hydraulic.motion.site)hydraulic.motion.site=g.site;
    }
    std::printf("[Hydraulic] yield t=%.3f site=%u kind=%u centre=%.2f,%.2f,%.2f direction=%.3f,%.3f forceKN=%.2f weightKN=%.2f shear=%.4f tip=%.4f scoured=%.4f\n",
        clock,g.site,unsigned(k),h.contact.x,h.contact.y,h.contact.z,h.travel.x,h.travel.z,
        g.force,g.weight,g.shear,g.tip,matter.land.scoured);
}

void Play::Burst(Hit h,float radius,Type type,bool divine,unsigned struck,U tile){
    if(!Fracture::Finite(h.point)||!(radius>0))return;
    const bool wave=type==Type::Wave;
    const float inset=wave?0.f:type==Type::Collapse?.12f:.32f;
    Fracture::Impact edit;
    edit.carve={h.point-h.normal*(inset*radius),{radius,radius*(wave?.63f:1.f),radius},0xc7721u,.115f};
    edit.normal=h.normal;edit.contact=h.point;
    edit.travel=h.travel;edit.body=h.body;edit.collision=type==Type::Collapse;
    edit.struck=struck;
    edit.radial=type==Type::Orb||type==Type::Wave;
    if(edit.radial){
        // Flight ends at first contact. The centre of the pressure wave
        // stays at the actual point of contact, including for ground hits.
        edit.carve.center=h.point;
        elements.Gust(h.point,Phys::Elements::kTnt*std::pow(radius/1.6f,3.f));     // and the trees around feel it
        edit.carve.radii={radius,radius,radius};
    }
    edit.impulse=h.impulse;edit.closing=h.closing;
    if(type==Type::Collapse&&struck&&tile<matter.contact.size()&&Together())Struck(std::move(edit),tile);
    else if(type==Type::Collapse)shots.push_back({edit,type});
    else {
        auto next=std::find_if(shots.begin(),shots.end(),[](const Shot& s){return s.type==Type::Collapse;});
        shots.insert(next,{edit,type,divine,h.combatant});
    }
}

// Use the same sheet and depth as the hydraulic loads. A projectile
// cannot make a hole in the river under an intact, flooded deck.
bool Play::WaterAt(V p,float& surface,V& flow,bool* onDeck)const{
    if(!waterCollision||!waterCollision->Active())return false;
    Phys::GpuWater::Block b{};
    bool upper=false;
    if(!waterCollision->Sample(p.x,p.y,p.z,b,&upper))return false;
    if(onDeck)*onDeck=upper;
    if(upper){
        if(b.upperDepth<.05f)return false;
        surface=b.upperY;flow={b.u,0,b.w};return true;
    }
    const auto& ground=Ground();
    const int x=int(std::floor((p.x-ground.lower.x)/ground.pitch+.5f));
    const int z=int(std::floor((p.z-ground.lower.z)/ground.pitch+.5f));
    const auto q=waterCollision->BedFlow().At(x,z);
    if(q.depth<.05f||x<0||z<0||x>=int(ground.nx)||z>=int(ground.nz))return false;
    surface=ground.lower.y+ground.heights[x+z*ground.nx]+q.depth;
    if(!ground.raise.empty())surface+=ground.raise[x+z*ground.nx];   // over or around ice
    flow={q.u,0,q.w};
    return true;
}

bool Play::WaterPlane(V p,float& level,V& flow,V& slope)const{
    bool upper=false;
    slope={};
    if(!WaterAt(p,level,flow,&upper))return false;
    if(upper)return true;
    const auto& ground=Ground();
    const float fx=(p.x-ground.lower.x)/ground.pitch,fz=(p.z-ground.lower.z)/ground.pitch;
    const int x0=int(std::floor(fx)),z0=int(std::floor(fz));
    if(x0<0||z0<0||x0+1>=int(ground.nx)||z0+1>=int(ground.nz))return true;
    const float u=fx-x0,w=fz-z0,here=level;
    float eta[4]{},share=0,sum=0;V run{};bool wet[4]{};
    for(int k=0;k<4;++k){
        const int x=x0+(k&1),z=z0+(k>>1);
        const auto q=waterCollision->BedFlow().At(x,z);
        if(q.depth<.05f)continue;
        const size_t i=size_t(x)+size_t(z)*ground.nx;
        // A column on the other side of a step or a wall is another water.
        const float e=ground.lower.y+ground.heights[i]+q.depth+(ground.raise.empty()?0.f:ground.raise[i]);
        if(std::abs(e-here)>1.2f)continue;
        const float a=(k&1?u:1-u)*(k>>1?w:1-w);
        wet[k]=true;eta[k]=e;share+=a;sum+=a*e;run=run+V{q.u,0,q.w}*a;
    }
    if(share<.05f)return true;
    level=sum/share;flow=run*(1/share);
    const auto lean=[&](int a,int b,int c,int d){                  // rise from a to b and from c to d
        const int n=int(wet[a]&&wet[b])+int(wet[c]&&wet[d]);
        return n?((wet[a]&&wet[b]?eta[b]-eta[a]:0.f)+(wet[c]&&wet[d]?eta[d]-eta[c]:0.f))/(n*ground.pitch):0.f;
    };
    slope={std::clamp(lean(0,1,2,3),-.4f,.4f),0,std::clamp(lean(0,2,1,3),-.4f,.4f)};
    return true;
}

bool Play::WaterHit(const Bolt& b,float distance,Hit& hit){
    if(!waterCollision||!waterCollision->Active()||distance<=0.f)return false;
    const float reach=hit.Found()?std::min(distance,hit.distance):distance;
    if(reach<=0.f)return false;
    const int n=std::max(1,int(std::ceil(reach/(.32f*Ground().pitch))));
    float surface=0;
    V flow{};
    bool upper=false;
    auto wet=[&](float s){
        const V p=b.p+b.dir*s;
        return WaterAt(p,surface,flow,&upper)&&p.y-.22f<=surface;
    };
    for(int k=0;k<=n;++k){
        float hi=k*(reach/n);
        if(!wet(hi))continue;
        float lo=std::max(0.f,hi-reach/n);
        for(int a=0;a<7&&hi>lo;++a){
            const float mid=.5f*(hi+lo);
            if(wet(mid))hi=mid;else lo=mid;
        }
        // A simultaneous solid hit still belongs to the physical collider.
        if((hit.Found()&&hi>=reach-.001f)||!wet(hi))return false;
        const V at=b.p+b.dir*hi;
        const float speed=20.f+std::min(2.f,b.charge)*10.f;
        waterCollision->Strike(at.x,surface,at.z,b.radius,speed,b.dir.x*speed*.31f,b.dir.z*speed*.31f,true,upper);
        hit={};hit.point=at;hit.normal=Up;hit.travel=b.dir;hit.distance=hi;hit.surface=true;
        hit.point.y=std::min(at.y,surface);
        return true;
    }
    return false;
}

void Play::Magic(float dt){
    for(size_t i=0;i<bolts.size();){
        auto& b=bolts[i];
        const float d=std::min(b.speed*dt,b.distance);
        Hit hit=Trace(b.p,b.dir,d,{.22f,.22f,.22f});
        if(battle.active)battle.Aim(hit,b.p,b.dir,.22f,b.divine);
        WaterHit(b,d,hit);
        if(hit.Found()){
            if(std::max(std::abs(hit.point.x),std::abs(hit.point.z))<1520.f){
                elements.Shatter(matter.land,hit.point,.8f*b.radius,b.dir*-4.f+Up*(5.f+.5f*b.radius));
                Burst(hit,b.radius,Type::Orb,b.divine);
                ++contacts;
            }
        }
        else {
            b.p=b.p+b.dir*d;b.distance-=d;b.travelled+=d;
            if(b.distance>0){++i;continue;}
        }
        bolts.erase(bolts.begin()+i);
    }
}
void Play::AcceptEdit(){
    const auto start=DeliveryClock::now();
    const auto cycles=Crown::TestBuild()?DeliveryCycles():0;
    Fracture::Publication delta;
    auto result=device.Read(delta);
    if(result==Fracture::Poll::Ready){
        const auto read=DeliveryClock::now();
        Loss loss{};
        if(!matter.Apply(delta,loss)){hud.failed=true;return;}
        const auto applied=DeliveryClock::now();
        if(applying.radial) matter.land.Disturb(applying,device.PublishedPressure());
        const auto soil=DeliveryClock::now();
        // Couple the launch to the same publication which actually removes
        // the footing. Deferred submissions and retries do not add impulses.
        if(battle.active&&!battle.Finished()&&!applying.settlement&&applyingType!=Type::Collapse)
            battle.Impact(*this,applying,U(applyingType),applyingDivine,applyingDirect,device.PublishedPressure());
        if(!battle.active&&!applying.settlement&&applyingType!=Type::Collapse)Startle(applying,applyingType,device.PublishedPressure());
        const auto hit=DeliveryClock::now();
        pending=false;
        if(!applying.stems.empty()){elements.Straighten(device,matter,parting);parting.clear();}
        if(loss.cells){
            ++impacts;
            // Count the published edit, never the requested impulse or the
            // ordinary shot which initially thinned the wall.
            if(applying.breach&&hud.lab.station==5)hud.lab.tornCells+=loss.cells;
            // The remaining face and outlet must be resampled on the new
            // topology. Existing airborne parcels finish their flight.
            if(!hydraulic.openings.empty()||!hydraulic.screens.empty()){
                hydraulic.openings.clear();hydraulic.screens.clear();
                if(waterCollision)waterCollision->SetOpenings(hydraulic.openings,hydraulic.screens);
            }
        }
        std::printf("[Crown] publish=%u cells=%u released=%.1f sites=%u crowns=%u total=%.3f\n",
            sequence,loss.cells,loss.volume,hud.fallen,hud.crowns,hud.percent);
        const auto done=DeliveryClock::now();
        if(DeliveryMs(start,done)>=1.){
            const auto endCycles=cycles?DeliveryCycles():0;
            std::printf("[CrownEdit] frame=%u edit=%u afterDraw=%u cells=%u total=%.3f read=%.3f apply=%.3f soil=%.3f battle=%.3f notify=%.3f cycles=%llu\n",
                frame,sequence,unsigned(afterDraw),loss.cells,DeliveryMs(start,done),DeliveryMs(start,read),
                DeliveryMs(read,applied),DeliveryMs(applied,soil),DeliveryMs(soil,hit),DeliveryMs(hit,done),
                endCycles>cycles?endCycles-cycles:0);
        }
    } else if(result==Fracture::Poll::Error)hud.failed=true;
}
void Play::Receive(){
    const auto start=DeliveryClock::now();
    device.TakeDepartures(departures);
    if(!departures.empty()){
        Loss movement;
        if(!matter.Resolve(departures,movement)){hud.failed=true;return;}
        hud.fallen=matter.destroyed.sites;
        hud.crowns=matter.destroyed.crowns;
        hud.percent=std::clamp(100.f*matter.destroyed.volume/matter.capacity,0.f,100.f);
        hud.chain+=movement.sites;
        if(movement.sites){
            chainLife=3.8f;
            std::printf("[Crown] moved sites=%u crowns=%u clock=%.2f\n",hud.fallen,hud.crowns,clock);
        }
    }
    const auto moved=DeliveryClock::now();
    afterDraw=pending&&device.CanPublishAfterDraw();
    const auto checked=DeliveryClock::now();
    if(pending&&!afterDraw)AcceptEdit();
    const auto accepted=DeliveryClock::now();
    std::vector<Fracture::FallEvent> events;
    device.TakeFalls(events);
    for(const auto& e:events){
        if(!Fracture::Finite(e.point)||!std::isfinite(e.speed)||e.count<3||e.speed<3.f)continue;
        const float scale=e.radius;
        const bool structural=e.other!=0;
        if(structural){
            Hit h;
            h.point=e.point;h.travel=Unit(e.direction);h.normal=h.travel*-1.f;h.impulse=e.impulse;h.closing=e.speed;
            Burst(h,scale,Type::Collapse,false,e.other,e.tile);
            ++cascades;
        }
        else if(scale>=1.45f){
            feedback.push_back({e.point,Up,std::min(scale,18.f),Type::Collapse});
            feedback.back().burnt=Crown::TestBuild()&&elements.Charred(e.point);
        }
    }
    const auto done=DeliveryClock::now();
    if(DeliveryMs(start,done)>=1.)
        std::printf("[CrownReceive] frame=%u edit=%u departures=%zu falls=%zu moved=%.3f check=%.3f accept=%.3f events=%.3f\n",
            frame,sequence,departures.size(),events.size(),DeliveryMs(start,moved),
            DeliveryMs(moved,checked),DeliveryMs(checked,accepted),DeliveryMs(accepted,done));
}
void Play::Publish(){
    if(pending||hud.failed)return;
    auto& dirt=matter.land;
    const auto r=dirt.unsupported;
    const bool inspect=!r.Empty()&&clock-lastCheck>.16f&&(shots.empty()||shots.front().type==Type::Collapse);
    if(inspect){dirt.unsupported={};lastCheck=clock;}
    Fracture::Impact check{};
    if(inspect&&matter.LostBearing(r,check.failedBearings)){
        check.settlement=true;
        check.contact=dirt.lower+V{.5f*(r.x1+r.x0)*dirt.pitch,0,.5f*(r.z1+r.z0)*dirt.pitch};
        const float half=.5f*std::max(r.x1-r.x0,r.z1-r.z0)*dirt.pitch+6.f;
        check.carve={check.contact,{half,half,half},0,0};
        check.normal=Up;
        shots.push_front({std::move(check),Type::Collapse});
    }
    // What the wind broke since the last edit parts in one, however many: a
    // storm must not stand in line before the walls that are about to give.
    if(!windfall.empty()){
        Fracture::Impact part{};
        part.settlement=true;part.normal=Up;
        part.failedBearings.resize(matter.structures.size()+1);
        for(const auto& f:windfall){
            const auto& c=matter.trees[f.tree];
            const U site=matter.contact[c.stem].structure+1;
            if(part.failedBearings[site])continue;
            const float any=2.4f*float(f.tree%256u);        // burned through, it may fall any way
            const V way=Length(f.way)>.5f?f.way:V{std::cos(any),0,std::sin(any)};
            part.failedBearings[site]=Fracture::Impact::parted|U(1000*std::clamp(f.p.y-c.foot.y,.05f,60.f));
            const V axis{way.z,0,-way.x};
            part.stems.push_back({site,f.p,axis*f.lean,axis*std::clamp(f.turns,.35f,3.f)});
            parting.push_back(f.tree);
            part.contact=f.p;
        }
        std::sort(part.stems.begin(),part.stems.end(),[](const auto& a,const auto& b){return a.structure<b.structure;});
        part.carve={part.contact,{1,1,1},0,0};
        std::printf("[Crown] %zu stems part in one edit, %zu others wait\n",part.stems.size(),shots.size());
        windfall.clear();
        shots.push_front({std::move(part),Type::Collapse});
    }
    // Blasts go first, but not alone: every fourth edit is for what they bring
    // down. With anything else that waits they take turns.
    if(!strikes.empty()&&(shots.empty()||++strikeTurn>(shots.front().type==Type::Collapse?1u:3u))){
        Fracture::Impact batch{};
        if(TakeStrikes(batch)){strikeTurn=0;shots.push_front({std::move(batch),Type::Collapse});}
    }
    if(shots.empty())return;
    auto& shot=shots.front();
    shot.hit.sequence=sequence+1;
    for(auto& i:shot.hit.rest)i.sequence=sequence+1;
    const auto result=device.Submit(shot.hit,false);
    if(result==Fracture::Start::Retry)return;
    if(result!=Fracture::Start::Submitted){hud.failed=true;return;}
    auto& h=shot.hit;
    ++sequence;pending=true;applying=h;
    if(h.breach){
        // Fragment motion, water and the new edge are the feedback.
        // Do not enqueue a second blast, free camera kick or terrain hit.
        applyingType=Type::Collapse;applyingDirect=Battle::None;applyingDivine=false;
        shots.pop_front();return;
    }
    if(h.settlement){shots.pop_front();return;}
    const float radius=h.carve.radii.x;
    Energy::Volume field;
    switch(shot.type){
    case Type::Orb: field=Energy::Volume::Sphere(h.contact,radius);break;
    case Type::Wave: field=Energy::Volume::Spheroid(h.contact,h.normal,radius,.31f*radius);break;
    case Type::Charge: field=Energy::Volume::Spheroid(h.contact,h.travel,.68f*radius,radius);break;
    case Type::Collapse: break; // Ordinary rubble carries no magical field.
    }
    const auto heard=feedback.size();
    feedback.push_back({h.contact,h.normal,radius,shot.type,field,shot.divine});
    for(const auto& i:h.rest)feedback.push_back({i.contact,i.normal,i.carve.radii.x,shot.type,field,shot.divine});
    if(Crown::TestBuild()&&shot.type==Type::Collapse)for(auto k=heard;k<feedback.size();++k)feedback[k].burnt=elements.Charred(feedback[k].point);
    applyingType=shot.type;applyingDivine=shot.divine;applyingDirect=shot.direct;
    float impact=h.squeeze?std::min(.40f,.05f+.006f*h.closing):
        std::min(1.f,h.carve.radii.x/(9.f+.084f*Length(h.contact-foot)));
    for(const auto& i:h.rest)impact=std::max(impact,std::min(1.f,i.carve.radii.x/(9.f+.084f*Length(i.contact-foot))));
    hud.impact=std::max(hud.impact,impact);
    std::printf("[Crown] edit=%u type=%u p=%.2f,%.2f,%.2f radius=%.2f backlog=%zu target=%u targetSite=%u\n",
        sequence,U(shot.type),h.contact.x,h.contact.y,h.contact.z,h.carve.radii.x,shots.size()-1+strikes.size(),h.body,h.struck);
    shots.pop_front();
}

void Play::Walk(Input input,float dt){
    // Use the production SwordShield travel cycle distances. Drive phase by
    // actual horizontal displacement, including sliding and blocked input.
    constexpr float stride=1.5733508f,sprint=2.7642174f;
    constexpr float walkSpeed=1.8f,jogSpeed=4.55f,fullStrideSpeed=8.2f,sprintSpeed=32.f;
    const V forward{std::sin(yaw),0,std::cos(yaw)},right{forward.z,0,-forward.x};
    const V wish=Unit(forward*input.travel+right*input.strafe);
    const bool moving=Dot(wish,wish)>.5f;
    const bool run=moving&&!input.fine&&(input.fast||input.rush);
    // Earn the faster gait by making progress, not by holding W against
    // a wall. Short taps and precision walking never enter the run cycle.
    const float along=Dot(wish,Unit(speed));
    if(!moving||input.fine||along<.35f)walker.movingTime=walker.sprintTime=0;
    if(!run)walker.sprintTime=0;
    const float jog=Ramp(.38f,1.45f,walker.movingTime);
    const float sprintStart=Ramp(0.f,.52f,walker.sprintTime);
    const float sprintTop=Ramp(.52f,1.85f,walker.sprintTime);
    const float pace=walkSpeed+(jogSpeed-walkSpeed)*std::max(jog,sprintStart)+(sprintSpeed-jogSpeed)*sprintTop;
    const float current=Length(speed);
    const float fastBrake=Ramp(fullStrideSpeed,sprintSpeed,current);
    const float rate=(!moving||input.fine||along<.35f)?21.f+26.f*fastBrake:
        current>pace?10.f+12.f*fastBrake:13.f;
    V wanted=speed+(wish*pace-speed)*Blend(dt,rate);
    Footing(wanted,dt);                        // ice, floods and storms have their say
    speed=wanted;
    const V before=foot;
    // Keep support and stair probes within 9 cm even on a fast frame.
    const int steps=std::max(1,int(std::ceil(dt*std::max(90.f,Length(speed)/.09f))));
    const float t=dt/steps;
    for(int k=0;k<steps;++k){
        V delta=speed*t;
        constexpr float step=.32f;
        const V radius{humanHalf.x,0,humanHalf.z};
        auto floorAt=[&](V p,float fall){
            auto support=matter.Trace(p+Up*(step+.01f),Up*-1.f,step+.02f+fall,radius,false,false);
            float ground=matter.land.Sample(p.x,p.z);
            return support.Found()?std::max(ground,support.point.y):ground;
        };
        for(int axis=0;axis<2&&Length(delta)>.00001f;++axis){
            const float d=Length(delta);
            const V dir=delta*(1.f/d);
            const auto wall=matter.Trace(foot+Up*1.07f,dir,d+.003f,{.30f,.74f,.30f},false,false);
            V next=foot+dir*(wall.Found()?std::max(0.f,wall.distance-.004f):d);
            next.x=std::clamp(next.x,-1420.f,1420.f);
            next.z=std::clamp(next.z,-1420.f,1420.f);
            const float floor=floorAt(next,.12f);
            if(floor>foot.y+std::max(.005f,d*1.22f)&&matter.land.Sample(next.x,next.z)>foot.y+d*1.22f)break;
            next.y=std::max(foot.y,floor);
            if(next.y>foot.y+step||matter.ClearHeight(next,humanHalf)>next.y)break;
            delta=foot+delta-next;delta.y=0;
            foot=next;
            if(!wall.Found())break;
            delta=delta-wall.normal*Dot(delta,wall.normal);
        }
        walker.fall+=Fracture::standardGravity*t;
        float ground=floorAt(foot,walker.fall*t+.1f);
        if(Crown::TestBuild()){                 // deep water carries a man at the chest
            float level=0;V flow{};
            if(WaterAt(foot+Up*.1f,level,flow))ground=std::max(ground,std::min(level-1.3f,foot.y+1.6f*t));
        }
        if(ground>=foot.y-walker.fall*t-(walker.fall<.6f?.09f:0.f)){
            foot.y=ground;walker.fall=0;
        }else foot.y-=walker.fall*t;
    }
    const V travel{foot.x-before.x,0,foot.z-before.z};
    const float dist=Length(travel),v=dt>0?dist/dt:0;
    if(dt>0&&moving&&!input.fine){
        if(Dot(travel,wish)<.20f*pace*dt){
            walker.movingTime=walker.sprintTime=0;
        }else if(walker.fall==0){
            walker.movingTime=std::min(1.45f,walker.movingTime+dt);
            if(run){
                walker.sprintTime=std::min(1.85f,walker.sprintTime+dt);
                // Releasing sprint resumes the same jog, even on a short tap.
                walker.movingTime=std::max(walker.movingTime,.38f+1.07f*std::min(1.f,walker.sprintTime/.52f));
            }
        }
    }
    // Who slides or is carried off faces where they want to go; the legs do
    // what they are told to, or step back before a current (test build).
    float legs=dist;
    if(adrift){
        const V ahead{std::sin(walker.heading),0,std::cos(walker.heading)};
        legs=moving?std::max(Dot(travel,wish),.45f*pace*dt):adrift==2?std::clamp(Dot(travel,ahead),-2.2f*dt,2.2f*dt):0.f;
    }
    if(adrift?moving:v>.035f){
        const V to=adrift?wish:travel;
        const float turn=std::remainder(std::atan2(to.x,to.z)-walker.heading,6.2831853f);
        walker.heading+=turn*Blend(dt,18.f);
    }
    const float step=adrift?(dt>0?std::abs(legs)/dt:0.f):v;
    walker.moving+=(std::clamp(step/1.42f,0.f,1.f)-walker.moving)*Blend(dt,18.f);
    walker.running+=(Ramp(walkSpeed,4.2f,step)-walker.running)*Blend(dt,16.f);
    // Beyond the old full stride, all extra speed goes into the run clip.
    // Actual distance drives both skin and shadow, including blocked steps.
    const float cycle=stride+(sprint-stride)*walker.running+.91f*Ramp(jogSpeed,fullStrideSpeed,step);
    walker.phase=std::fmod(walker.phase+legs/cycle+1.f,1.f);
    pose.foot={foot.x,foot.y,foot.z};pose.clock=clock;pose.yaw=walker.heading;
    hud.height=foot.y;hud.fast=run;
    Camera(dt);
}

void Play::Transform(){
    ascension={yaw,yaw,pitch,std::clamp(pitch,-.24f,.28f),walker.heading,zoom};
    if(hud.war)battle.Arrange(matter,foot,ascension.yaw1,ascension.pitch1);
    speed={};hud.transforming=true;hud.fast=false;photo=false;
    pose.awakening=0;
    ascension.finalContact=true;
    Ascend(0);
}

void Play::Ascend(float dt){
    // Wind up inside the human silhouette, grow past the surrounding
    // storeys, then let the camera catch up as the crown locks into place.
    const auto& a=ascension;
    const float t=pose.awakening=std::min(1.f,pose.awakening+dt/ascensionSeconds);
    const float lift=Ramp(.105f,.85f,t);
    const float growth=lift*(.34f+.66f*lift);
    const float settle=Ramp(.71f,1.f,t);
    const float turn=Ramp(.06f,.91f,t);
    const float arc=Ramp(0,.45f,t)*(1.f-Ramp(.48f,.98f,t));
    const float impact=Ramp(.76f,.81f,t)*(1.f-Ramp(.81f,.98f,t));
    const float facing=a.yaw0+(a.yaw1-a.yaw0)*turn;
    yaw=facing+.39f*arc;
    pitch=a.pitch0+(.195f-a.pitch0)*Ramp(0,.32f,t)+(a.pitch1-.195f)*Ramp(.51f,1.f,t);
    pose.scale=travellerScale+(giantScale-travellerScale)*growth;
    if(t>.125f&&ascension.finalContact)Crush({},pose.scale/giantScale,true);
    pose.foot={foot.x,foot.y,foot.z};pose.clock=clock;
    pose.yaw=facing+std::remainder(a.heading-a.yaw0,6.2831853f)*(1.f-Ramp(0,.36f,t));
    pose.pitch=pitch;
    walker.heading=pose.yaw;
    hud.height=foot.y;
    if(t>=1.f){
        hud.transforming=hud.mortal=false;
        battle.active=hud.war;
        if(battle.active)battle.Reset(*this);
        Camera(dt);
        std::printf("[Crown] transform=%u war=%u foot=%.2f,%.2f,%.2f\n",generation,U(hud.war),foot.x,foot.y,foot.z);
        return;
    }
    const V f{std::sin(yaw),0,std::cos(yaw)},r{f.z,0,-f.x};
    look=f*std::cos(pitch)+Up*std::sin(pitch);
    const V root=foot+Up*(1.50f+(giantPivot-1.50f)*growth);
    // Deliberately lag behind the growth. A proportional dolly would
    // keep the body the same size on screen for the whole transformation.
    const float retreat=3.95f+(giantRetreat-8.95f)*growth*(.81f+.19f*growth)+5.f*settle;
    const float shoulder=.56f+(giantShoulder-7.56f)*growth+7.f*settle;
    const float high=.29f+(giantFocus-giantPivot-1.79f)*growth+1.5f*settle-.55f*arc;
    V dest=root+r*shoulder+Up*(high-.33f*impact)-look*retreat;
    dest.y=std::max(dest.y,std::max(foot.y+.23f,matter.land.Sample(dest.x,dest.z)+.23f+.97f*growth));
    const V ray=dest-root;
    const V dir=Unit(ray);
    const float span=Length(ray);
    zoom=a.boom+(span-a.boom)*Ramp(0,.16f,t);
    TrackImpact(root,root+dir*zoom,pose.scale/giantScale,dt);
    focus={};focus.point=eye+look*viewRange;
}

// Each frame is one 1/90 s hydraulic step during a standard run. Use
// the ordinary source list, impact queue and breakable contact surfaces.
#include "CrownSpells.inl"
#include "CrownDays.inl"
void Play::LabStep(){
    const auto id=hud.lab.station;
    const auto tick=++hud.lab.tick;
    if(id==12||hud.lab.reel)Demo(tick);
    const V base=Lab::Centre(id);
    auto pour=[&](float x,float z,float radius,float volume,float time){
        const auto p=base+V{x,0,z};
        floods.push_back({p,radius,volume,time});
        std::printf("[Lab] source station=%u tick=%u x=%.1f z=%.1f r=%.1f m3=%.1f seconds=%.2f\n",id,tick,p.x,p.z,radius,volume,time);
    };

    switch(id){
    case 1:
        if(tick==1){
            pour(0,-85,26,31000,1.6f);
            for(float x:{-42.f,42.f})pour(x,-12,32,20500,.9f);
        }
        break;
    case 2:
        // A finite pulse on the ordinary flume paving. No intervention
        // during runout, infiltration or drying. Default is the dam break.
        if(hud.lab.recipe==2&&tick==1)pour(0,-39,6.f,21.f,.75f);
        break;
    case 3:
        if(tick==1)for(float x:{-36.f,36.f})pour(x,-72,18,8800,1.5f);
        break;
    case 4:
        if(tick==1)pour(0,-74,27,20300,1.7f);
        break;
    case 5:
        if(tick==1&&hud.lab.recipe!=3){
            // The sole shot is an ordinary pressure hit on the upstream
            // masonry, never a ground excavation or a scripted release.
            const Hit hit=Trace(base+V{0,2.62f,-19},V{0,0,1},32.f);
            if(hit.Found()&&!hit.surface&&!hit.body){
                constexpr float radius=3.85f;
                Burst(hit,radius,Type::Orb);
                ++contacts;++casts;
                std::printf("[Lab] strike station=%u tick=%u p=%.2f,%.2f,%.2f r=%.2f tile=%u\n",
                            id,tick,hit.point.x,hit.point.y,hit.point.z,radius,hit.tile);
            }else std::printf("[Lab] missed strike station=%u tick=%u\n",id,tick);
        }
        if(tick==181)pour(0,-73,30,21900,2.8f);
        break;
    case 6:
        if(tick==1&&hud.lab.reel!=15)pour(0,-105,95,600000,2.f);
        break;
    case 7:break; // rectangular release against a long, rising shore
    case 10:
        if(cutBanks&&(tick==Lab::firstCut||tick==Lab::secondCut)){
            const bool widen=tick==Lab::secondCut;
            const float half=widen?9.f:3.f,level=widen?-1.1f:1.01f;
            for(float x:{-Lab::lane,Lab::lane}){
                const V p=base+V{x,0,0};
                const Fracture::Box cut{p+V{-half,level,widen?-9.f:-6.f},p+V{half,20,-3}};
                const double moved=matter.land.Excavate(cut,{0,0,72});
                std::printf("[Lab] cut tick=%u x=%.1f floor=%.2f moved=%.5f\n",tick,x,level,moved);
            }
        }
        if(tick==1+(cutBanks?Lab::fillDelay:0))
            for(float x:{-Lab::lane,Lab::lane})pour(x,-69,18,13500,4.f);
        break;
    case 11:
        // The river goes on feeding the reservoir while the dike opens.
        if(tick==2)for(float x:{-Lab::lane,Lab::lane})pour(x,-120,15,1800,60.f);
        break;
    case 8:
        if(tick==108&&suspendedSite&&!Lab::Calm(id)){
            Fracture::Impact h{};
            h.ReleaseSupport(suspendedSite);
            h.contact=base+V{0,41,0};h.normal=Up;h.travel=Up*-1.f;
            h.carve={h.contact,{1,1,1},0,0};
            shots.push_back({h,Type::Collapse});
            std::printf("[Lab] control release site=%u tick=%u height=41\n",suspendedSite,tick);
        }
        break;
    case 9:
        if(tick==142){
            // A normal Cast trajectory. The live ray decides whether
            // water or masonry wins. Never inject water motion here.
            const bool twin=hud.lab.recipe==2;
            const float power=twin?.18f:.31f;
            for(int k=0;k<(twin?2:1);++k){
                const float side=twin?(k?1.f:-1.f):0.f;
                const V start=base+V{side*19,48,-68};
                const V dir=Unit(base+V{side*7.5f,12,0}-start);
                bolts.push_back({start,dir,426.f+112.f*power,power,viewRange,BlastRadius(power)});
                ++casts;
                std::printf("[Lab] control shot tick=%u radius=%.3f offset=%.1f\n",tick,BlastRadius(power),side*7.5f);
            }
        }
        break;
    }
}

// AI_NAV_CROWN_RUIN. The load test: blasts that cover a quarter of the
// buildings, those nearest the reticle, and 3 s later 8 m of water over
// the same ground. Ordinary shots and floods break one block at a time and
// never come near a limit. This finds which one is reached first.
void Play::Ruin(){
    struct Spot {float x=0,z=0,cells=0,away=0;};
    std::vector<Spot> spots(matter.structures.size()+1);
    for(const auto& c:matter.contact){
        if(!c.structure||c.structure>=spots.size()||c.bedrock)continue;
        auto& s=spots[c.structure];
        const V m=c.volume.Bounds().Center();
        s.x+=m.x;s.z+=m.z;++s.cells;
    }
    spots.erase(std::remove_if(spots.begin(),spots.end(),[](const Spot& s){return !s.cells;}),spots.end());
    if(spots.size()<8)return;
    const V f{std::sin(yaw),0,std::cos(yaw)};
    const V aim=focus.Found()?focus.point:foot+f*200.f;
    for(auto& s:spots){s.x/=s.cells;s.z/=s.cells;s.away=std::hypot(s.x-aim.x,s.z-aim.z);}
    const size_t all=spots.size(),quarter=all/size_t(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_BENCH_RUIN_SHARE",4),1.f,64.f));
    std::nth_element(spots.begin(),spots.begin()+quarter,spots.end(),[](const Spot& a,const Spot& b){return a.away<b.away;});
    const float reach=spots[quarter].away;
    // One charge cannot do it: the first rows shelter the rest, and only
    // seventy fall. Put one among each cluster of houses that no other
    // reaches, the largest cluster first. They go off outwards from the reticle.
    spots.resize(quarter+1);
    const float each=.3f*reach;
    std::vector<bool> reached(spots.size());
    std::vector<Spot> charges;
    while(charges.size()<64){
        float most=0;Spot best;
        for(const auto& at:spots){
            float cells=0;
            for(size_t k=0;k<spots.size();++k)
                if(!reached[k]&&std::hypot(spots[k].x-at.x,spots[k].z-at.z)<.45f*each)cells+=spots[k].cells;
            if(cells>most){most=cells;best=at;}
        }
        if(most<=0)break;
        for(size_t k=0;k<spots.size();++k)
            if(std::hypot(spots[k].x-best.x,spots[k].z-best.z)<.45f*each)reached[k]=true;
        charges.push_back(best);
    }
    std::sort(charges.begin(),charges.end(),[](const Spot& a,const Spot& b){return a.away<b.away;});
    for(const auto& c:charges){
        Hit h;
        h.point={c.x,matter.land.Sample(c.x,c.z)+.12f*each,c.z};h.normal=Up;h.travel=Up*-1.f;
        Burst(h,each,Type::Orb);
    }
    drown={{aim.x,0,aim.z},reach,8.f*3.1415927f*reach*reach,2.f};
    drownIn=GetEnvironmentFlag(L"DX12_CROWN_BENCH_DRY",false)?0.f:3.f;
    frostIn=GetEnvironmentFloat(L"DX12_CROWN_BENCH_FROST",0);
    thawIn=GetEnvironmentFloat(L"DX12_CROWN_BENCH_THAW",0);
    std::printf("[CrownRuin] t=%.2f buildings=%zu of %zu charges=%zu reach=%.0f at %.0f,%.0f water=%.0f m3\n",
        clock,quarter,all,charges.size(),reach,aim.x,aim.z,drown.volume);
}
void Play::Step(Input input,float dt){
    if(hud.lab.station&&dt>0)LabStep();
    // DX12_CROWN_BENCH_PEAK: that many seconds from the start, on the mountain by the city.
    static const float trial=Crown::TestBuild()?GetEnvironmentFloat(L"DX12_CROWN_BENCH_PEAK",0):0.f;
    if(trial>0&&dt>0&&!hud.lab.station&&!peaks.empty()){
        const Box& b=peaks[0].box;
        const V c=(b.lo+b.hi)*.5f,way=Unit(V{c.x,0,c.z});
        const float before=peakTime;
        peakTime+=dt;
        Assault(before-trial,peakTime-trial,way,true);
    }
    if(Crown::TestBuild()&&dt>0){Rehearse(input,dt);Pass(input,dt);}
    clock+=dt;
    hud.time=clock;
    hud.impact=Decay(hud.impact,dt*3.85f);
    chainLife=Decay(chainLife,dt);
    if(chainLife<=0)hud.chain=0;
    hud.rushCooldown=Decay(hud.rushCooldown,dt);
    hud.pulseCooldown=Decay(hud.pulseCooldown,dt);
    hud.floodCooldown=Decay(hud.floodCooldown,dt);
    recoil=Decay(recoil,dt);
    if(!recoil&&!charging)loading=0;

    if(hud.transforming){Ascend(dt);return;}
    Elemental(input,dt);
    yaw=std::remainder(yaw+input.lookX*.00225f,6.2831853f);
    pitch=std::clamp(pitch-input.lookY*.00225f,-1.425f,1.305f);
    if(hud.mortal){
        if(input.transform)Transform();
        else Walk(input,dt);
        return;
    }
    // A long collapse can occupy the single GPU edit slot through the
    // last growth frame. Recheck once it is free, even without movement.
    if(ascension.finalContact)Crush({},1.f,true);
    if(input.seek||input.primary||std::abs(input.lookX)+std::abs(input.lookY)>2.f)chase.manualUntil=clock+.32f;
    if(battle.active)battle.Guide(*this,dt,input.seek);
    V f{std::sin(yaw),0,std::cos(yaw)},r{f.z,0,-f.x};
    const bool canStart=!recoil&&!pulse&&!rush&&!charging;
    if(input.rush&&!last.rush&&!hud.rushCooldown&&canStart){
        rush=duration;hud.rushCooldown=2.15f;latched=false;speed={};++casts;
    }else if(input.secondary&&!last.secondary&&!hud.pulseCooldown&&canStart){
        pulse=.78f;hud.pulseCooldown=2.6f;++casts;
    }else if(input.primary&&!last.primary&&canStart)charging=true;
    // AI_NAV_PHYSICS_WATER: a 600,000 m^3 mound rises at the reticle over
    // two seconds and runs downhill through the streets as a dam break.
    if(input.flood&&!last.flood&&!hud.floodCooldown&&focus.Found()&&Crown::TestBuild()){
        floods.push_back({focus.point,95.f,6.e5f,2.f});
        Did(Days::Deed::Flood,focus.point,95.f);
        hud.floodCooldown=3.f;++casts;
        std::printf("[CrownWater] flood at %.1f,%.1f,%.1f\n",focus.point.x,focus.point.y,focus.point.z);
    }

    if(input.ruin&&!last.ruin&&drownIn<=0&&!hud.lab.station&&Crown::TestBuild())Ruin();
    if(drownIn>0&&(drownIn-=dt)<=0)floods.push_back(drown);
    if(frostIn>0&&(frostIn-=dt)<=0){elements.Season(drown.point,1.35f*drown.radius,-180.f,4.f);std::printf("[CrownRuin] t=%.2f frost\n",clock);}
    if(thawIn>0&&(thawIn-=dt)<=0){elements.Season(drown.point,1.35f*drown.radius,60.f,.9f);std::printf("[CrownRuin] t=%.2f thaw\n",clock);}

    pose.ram=std::min(1.f,std::min((duration-rush)*9.f,rush*4.3f));
    V drive=Unit(f*input.travel+r*input.strafe+Up*input.rise);
    float aboveGround=foot.y-matter.land.Sample(foot.x,foot.z);
    const float flight=48.f+42.f*Ramp(.35f*giantHeight,1.35f*giantHeight,aboveGround);
    const float cruise=input.fine?13.f:flightFactor*(input.fast?210.f:charging?27.f:flight);
    hud.fast=input.fast&&!input.fine;
    const float response=Length(speed)>cruise||Dot(drive,drive)<.5f?15.f:9.f;
    speed=speed+(drive*cruise-speed)*Blend(dt,response);
    if(rush){
        const V prior=foot;
        Move(f*(rushSpeed*std::min(dt,rush)),true);
        if(battle.active)battle.Charge(*this,prior,foot,false,rush==duration);
        rush=Decay(rush,dt);
    }else Move(speed*dt,false);
    if(pulse>.48f && pulse-dt<=.48f){
        V above=foot+(f*4.66f+Up*8.5f)*pose.scale;
        auto h=Trace(above,Up*-1.f,above.y+216.f);
        if(h.Found()){Burst(h,waveRadius,Type::Wave);++contacts;}
    }
    pulse=Decay(pulse,dt);
    if(charging&&input.primary)loading=std::min(maxPower,loading+dt*(loading<1.f?.98f:1.65f));

    pose.foot={foot.x,foot.y,foot.z};
    pose.forward=Dot(speed,f)/cruise;pose.lateral=Dot(speed,r)/cruise;
    pose.rise=speed.y/cruise;
    pose.clock=clock;pose.yaw=yaw;pose.pitch=pitch;pose.pulse=pulse/.78f;
    pose.charge=std::min(1.f,loading);pose.release=recoil/.48f;
    Camera(dt);
    if(charging&&!input.primary)Cast();
    hud.charge=charging?loading/maxPower:0.f;
    hud.radius=charging?BlastRadius(loading):0.f;hud.height=foot.y;
    Magic(dt);
}

void Play::Render(RenderScene& scene){
    if((!hud.mortal||(hud.transforming&&pose.awakening>.125f))&&ShowBody())DrawAvatar(scene,pose);
    if(battle.active)battle.Draw(*this,scene);
    if(Crown::TestBuild()&&!hud.lab.station)ShowWorks(scene);
}

void Play::Frame(ID3D12GraphicsCommandList* list,Input input,float dt,RenderScene& scene){
    afterDraw=false;
    frameDt=0;
    // Sample only real play intervals. A frame that resumes from the
    // pause menu must not charge paused time to newly released bodies.
    // The first displayed frame of a new round may upload the character
    // atlas. It must not silently consume a second of the player's opening.
    if(frame<=1||hud.pause||!last.focus||!std::isfinite(dt)||dt<0)dt=0;
    feedback.clear();fines.clear();
    // AI_NAV_FRACTURE_PHYSICS_SWITCH (P0-3): F9 in the test build moves on to
    // the next solver (Jolt, GPU 1/120 s, GPU one step per call) and restarts
    // the round on it, so both can be compared on the same scene.
    if(input.physicsMode&&input.focus&&Fracture::PhysicsWorld::Switchable()&&!hud.pause){
        using M=Fracture::PhysicsMode;
        const M now=Fracture::PhysicsWorld::Requested();
        Fracture::PhysicsWorld::Request(now==M::Jolt?M::Gpu:now==M::Gpu?M::Gpu60:M::Jolt);
        std::printf("[Crown] physics=%u restart\n",unsigned(Fracture::PhysicsWorld::Requested()));
        input.reset=true;last.reset=false;
    }
    if(hud.lab.station){
        input.battle=false;
        if(input.switchControl&&!input.station&&Lab::HasControl(hud.lab.station)&&input.focus&&!hud.pause){
            bool& alternative=hud.lab.station==5?intactWall:hud.lab.station==9?twinShot:hud.lab.station==11?slowDike:cutBanks;
            alternative=!alternative;
            input.reset=true;last.reset=false;
        }
        if(input.station&&input.station<=Lab::count&&input.focus&&!hud.pause){
            hud.lab.station=input.station;
            input.reset=true;last.reset=false;
        }
    }
    if(OnFrontier())input.battle=false;
    if((input.battle||(input.reset&&!last.reset))&&input.focus){
        if(input.battle){hud.war=!hud.war;days.keep=true;}     // the war is fought in the city as it is, and is remembered
        input.transform=false;
        if(hud.failed)Begin();
        else Reset();
        last=input;dt=0;
    }
    device.BeginFrame(list);
    if(input.loadView&&input.focus&&Crown::TestBuild()&&!hud.pause){
        hud.loadView=!hud.loadView;
        std::printf("[LoadGraph] display=%u\n",unsigned(hud.loadView));
    }
    device.LoadView(hud.loadView);
    if(!device.Available())hud.failed=true;
    if(input.escape&&!last.escape&&input.focus){
        if(hud.failed||hud.pause)quit=true;
        else hud.pause=true;
    }else if(hud.pause&&input.confirm&&!last.confirm&&input.focus)hud.pause=false;
    if(input.focus&&ready&&!hud.pause&&!hud.failed&&input.hideHud&&!last.hideHud)hide=!hide;
    if(!input.focus||hud.pause||hud.failed||(battle.active&&battle.Finished())){
        if(charging)loading=0;
        hud.charge=0;charging=false;
        if(!input.focus&&frame>2&&last.focus)hud.pause=true;
    }else if(ready&&!input.holdFlow){
        if(input.inspect&&!last.inspect)photo=!photo;
        using Timer=std::chrono::steady_clock;
        const auto start=Timer::now();
        Receive();
        const auto received=Timer::now();
        if(!hud.failed){
            // Keep mouse and camera response continuous between simulation
            // ticks. The ground, flood and contacts share one physical grant.
            const auto interval=device.PlanFrame(dt);
            Step(input,interval.motion);
            dt=interval.world;
            if(battle.active)battle.Advance(*this,dt);
            const auto moved=Timer::now();
            matter.land.Advance(dt,matter,waterCollision?waterCollision->BedFlow():Phys::WaterLoad::Grid{});
            Nature(dt);
            hud.moved=float(matter.land.removed);
            if(!matter.land.fines.empty())fines.swap(matter.land.fines);
            const auto groundFines=fines.size();
            device.TakeFines(fines);
            // Dust of what has burned is soot and ash: kind 3, wood, with the next bit set (crown_motes.hlsl).
            if(Crown::TestBuild())for(size_t k=groundFines;k<fines.size();++k){
                auto& f=fines[k];
                const bool wood=f.seed>>30==3u;
                if(!wood&&f.size>=0)continue;
                const bool burnt=elements.Charred(f.p);
                if(burnt)f.seed|=0xe0000000u;else if(wood)f.seed&=~0x20000000u;
            }
            if(Crown::TestBuild()&&fines.size()>=12){
                const auto cloud=[](auto first,auto last){return unsigned(std::count_if(first,last,[](const Fracture::Fines& f){return f.size<0;}));};
                const auto split=fines.begin()+groundFines;
                std::printf("[CrownDust] soil=%zu plumes=%u fracture=%zu plumes=%u\n",groundFines,cloud(fines.begin(),split),
                    fines.size()-groundFines,cloud(split,fines.end()));
            }
            // AI_NAV_CROWN_RUIN_WRITEBACK: settled rubble far away becomes ground.
            burials.clear();
            // Between edits, not only when none is waiting: a large collapse
            // queues them without a break, and it is the one that needs this.
            // A waiting edit names its body by generation and finds it gone.
            if(Crown::TestBuild()&&!pending)device.Bury(eye,dt,burials);
            for(const auto& b:burials)matter.land.Bury(b);
            if(!burials.empty())std::printf("[Ruin] buried=%zu bodies total %.0f m3 into the ground\n",burials.size(),matter.land.buried);
            if(!matter.land.Publish(device)){hud.failed=true;return;}
            const auto ground=Timer::now();
            Crushes();
            Publish();
            frameDt=dt;
            const auto queued=Timer::now();
            auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
            static const bool trace=GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING",false);
            if(trace||ms(start,queued)>12.||(frame%24==0&&ms(start,queued)>1.))
                std::printf("[CrownWork] frame=%u delivery=%.3f move=%.3f soil=%.3f publish=%.3f serial=%llu edits=%u hits=%u casts=%u\n",
                    unsigned(frame),ms(start,received),ms(received,moved),ms(moved,ground),
                    ms(ground,queued),GetD3D12CommandRecordingSerial(),sequence,contacts,casts);
        }
    }
    last=input;
    ++frame;
    if(ready)Render(scene);
}
void Play::Submitted(){
    // The visible frame owns copies of its pose, terrain and cell owner
    // arrays. Use the GPU execution interval to advance the next pose.
    // A targeted body stays pinned while its selection awaits readback.
    if(afterDraw){
        // The visible frame holds the previous, consistent wall and ground.
        // Publish the completed selection while the GPU draws that snapshot.
        // No new hit may be submitted between Receive and this point.
        const auto start=std::chrono::steady_clock::now();
        AcceptEdit();
        afterDraw=false;
        std::printf("[CrownDelivery] edit=%u afterDraw=%.3f pending=%u\n",sequence,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(),unsigned(pending));
    }
    if(!hud.failed)device.AdvanceSubmitted(frameDt);
    frameDt=0;
}
void Play::FinishSubmitted(){
    device.FinishSubmitted();
    hud.physics=device.Physics();
}
} // namespace CrownCity
