#pragma once
// AI_NAV_CROWN_PLAY: standalone arena rules. Frame renderer, controls and
// visual tests use the same player path; no game save or scripted outcomes.
#include "CrownMatter.h"
#include "CrownAvatar.h"
#include "CrownHud.h"
#include "CrownBattle.h"
#include "CrownElements.h"
#include "CrownDays.h"
#include "FractureDevice.h"
#include "EnergyDistortion.h"
#include "PrimitiveRenderer.h"
#include <deque>
class RenderScene;
namespace CrownCity {
struct Input {
    float lookX=0,lookY=0,travel=0,strafe=0,rise=0;
    bool primary=false,secondary=false,rush=false,reset=false,escape=false,confirm=false,focus=false;
    bool inspect=false,hideHud=false,fast=false,fine=false,cycleResolution=false,frameGeneration=false,battle=false,seek=false,transform=false;
    bool physicsMode=false;   // F9, test build: the next solver, and a restart (AI_NAV_FRACTURE_PHYSICS_SWITCH)
    bool loadView=false;      // F4: actual footing state and load / capacity
    bool inspectFlow=false,pulseDye=false,changeView=false,showDye=false,stopFlow=false,holdFlow=false,nextStep=false;
    bool ruin=false;          // K, giant, test build: a quarter of the city at once, then water (AI_NAV_CROWN_RUIN)
    bool flood=false;         // Q, giant: summon a flood at the reticle (AI_NAV_PHYSICS_WATER)
    bool elements=false;      // X, test build: take the elements in hand (AI_NAV_CROWN_ELEMENTS)
    U element=0;              // 1..7 while they are
    bool slash=false;         // 9 while they are: one cut (AI_NAV_CROWN_SLASH)
    bool vanish=false,beam=false; // 0 and -: a ball that is gone, a bore (AI_NAV_CROWN_HOLE)
    bool night=false;         // N held, test build: time runs (AI_NAV_CROWN_DAYS)
    bool journal=false;       // J: what the will of the world has in mind
    bool talk=false;          // E beside somebody of the town (AI_NAV_CROWN_CHAT)
    std::string typed;        // then: what the keyboard wrote, UTF-8, with \b \r and Esc
    std::string composing;    // and what an input method has not settled yet
    bool plan=false;          // P: parchment and ink (AI_NAV_CROWN_SHEET)
    bool pen=false,rub=false; // the left button on it, and a click of the right one
    float penX=-1,penY=-1;    // where, 0..1 from its upper left corner
    bool shadowCache=false;   // F11, test build: the R2 sun shadow cache (AI_NAV_CROWN_SHADOW_R2)
    U station=0;
    bool pilot=false,switchControl=false;
};
struct Traveller {
    float heading=0,phase=0,moving=0,running=0,fall=0;
    float movingTime=0,sprintTime=0;
};
// Used for the held sphere, HUD, launched bolt and the impact itself.
float BlastRadius(float power);
struct Flash {
    V point,normal;
    float size;
    enum class Type { Orb, Wave, Charge, Collapse } type;
    Energy::Volume field{};
    bool divine=false;
    bool burnt=false;      // wood that has burned came apart there: it is heard, and throws up no lime
};
struct Bolt {V p,dir;float speed,charge,distance,radius,travelled=0;bool divine=false;};
struct Report {
    V foot,eye,look,target;
    U sequence,generation,casts,contacts,impacts,cascades;
    bool paused,failed,charging,busy;
    Loss lost;
};
class Play {
public:
    Fracture::Device device;
    std::vector<Flash> feedback;
    std::vector<Fracture::Fines> fines;
    Hud hud;
    Battle battle;
    const std::vector<Bolt>& Bolts() const {return bolts;}
    // AI_NAV_PHYSICS_WATER. Floods summoned this frame; Stage pours them
    // into the GPU water and empties the list.
    struct Flood { V point; float radius, volume, seconds; };
    std::vector<Flood> floods;
    void FloodLoad(const Phys::WaterLoad::Grid&,float seconds);
    Phys::GpuWater* waterCollision=nullptr;
    // AI_NAV_CROWN_ELEMENTS. What the laws work on, and the air they share with
    // the renderer (Stage owns it; none in the release).
    Elements elements;
    Phys::GpuAir* air=nullptr;
    Phys::GpuMix* mix=nullptr;
    bool WaterAt(V p,float& surface,V& flow,bool* onDeck=nullptr)const;
    // The same as a plane that leans with the water, out of the four columns around p.
    bool WaterPlane(V p,float& level,V& flow,V& slope)const;
    bool Solid(V p) const {return matter.Obstructed(p);}
    // Where a plumb line of `down` metres meets stone; without: far below.
    float Plumb(V from,float down) const {const Hit h=matter.Trace(from,{0,-1,0},down,{},false,false);return h.Found()?h.point.y:-1.e6f;}
    const Fracture::FloodState& WaterStress() const {return hydraulic;}
    const AvatarPose& Pose() const {return pose;}
    const Soil& Ground() const {return matter.land;}
    Soil& Land() {return matter.land;}
    float SimulationSeconds() const {return frameDt;}
    const Traveller& Walker() const {return walker;}
    bool PeakView(V& eye,V& unit) const;     // of the mountain that a bench breaks (AI_NAV_CROWN_MOUNTAIN)
    bool TravellerVisible() const {return hud.mortal&&(!hud.transforming||pose.awakening<.35f);}
    bool ShowBody() const {return !photo&&!hud.flow.view&&(!hud.lab.station||hud.lab.free||hud.lab.reel==21)&&(!hud.mortal||zoom>.94f);} // 21: a film of a man who walks
    V eye{},look{};
    bool quit=false,hide=false;
    // AI_NAV_CROWN_DAYS (CrownDays.inl)
    Days days;
    std::vector<PrimitiveDirectInstanceDesc> greens;     // what grows in the fields (CrownLife.inl)
    mutable std::vector<PrimitiveDirectInstanceDesc> heaps[3];     // wares that lie farther off: cubes, balls, rolls
    float greenTick=0;
    U tongue=0;                              // 0 Chinese, 1 English, 2 Japanese
    bool NextDay();
    void Keep();                           // the holding, when the game is closed (CrownAway.inl)
    Days::Heaven Heaven() const;             // where the sun is
    bool DaysView(V& eye,V& unit) const;
    bool Begin();
    void End();
    void Frame(ID3D12GraphicsCommandList*,Input,float dt,RenderScene&);
    void Submitted();
    void FinishSubmitted();
    Report Stats() const;
private:
    friend class Battle;
    struct Shot { Fracture::Impact hit; Flash::Type type; bool divine=false; U direct=Battle::None; };
    Matter matter;
    U suspendedSite=0; // Optional, unforced release in the drop test.
    bool intactWall=false,twinShot=false,cutBanks=false,slowDike=false;
    Fracture::FloodState hydraulic{};
    Traveller walker;
    struct Ascension {
        float yaw0=0,yaw1=0,pitch0=0,pitch1=0,heading=0,boom=0;
        bool finalContact=false;
    } ascension;
    struct ChaseCamera {
        float impactUntil=0,manualUntil=0,nextProbe=0;
        V offset{},goal{};
    } chase;
    AvatarPose pose{};
    std::vector<Bolt> bolts;
    std::vector<U> departures;
    std::deque<Shot> shots;
    // AI_NAV_CROWN_STRIKES. Walls that rubble hits and supports under more than
    // they bear, one for each tile, until they go into an edit together.
    struct Strike { Fracture::Impact hit; U tile=0; float since=0; };
    std::vector<Strike> strikes;
    std::vector<U> strikeOf;                          // by tile: place in the list + 1
    U strikeTurn=0,strikesSpent=0;
    void Struck(Fracture::Impact,U tile);
    bool TakeStrikes(Fracture::Impact& batch);
    std::vector<Elements::Felled> windfall;           // trees that broke since the last edit
    std::vector<U> parting;                           // those of the edit that is under way
    std::deque<Fracture::Device::Crush> crushQueue;   // AI_NAV_PHYSICS_LOAD_GRAPH
    std::vector<Fracture::Device::Crush> crushTaken;
    std::vector<Fracture::Burial> burials;
    void Crushes();
    void Ruin();
    std::vector<Plan::Peak> peaks;
    void Assault(float before,float t,V way,bool bore);     // on the first of them (AI_NAV_CROWN_MOUNTAIN)
    float peakTime=0;
    Flood drown{};            // the water that follows a Ruin, and how long until it comes
    float drownIn=0;
    float frostIn=0,thawIn=0;     // s: then the weather over the same ground is that of deep space, and later of an oven (DX12_CROWN_BENCH_FROST, _THAW)
    Fracture::Impact applying{};
    Flash::Type applyingType{};
    bool applyingDivine=false;
    U applyingDirect=Battle::None;
    float lastCheck=0.f;
    Hit focus;
    Input last;
    V foot{},speed{};
    float yaw=0,pitch=0,clock=0,arm=0,rush=0,pulse=0,loading=0,recoil=0,
        zoom=0,rushNext=0,after=0,showcase=0,chainLife=0,frameDt=0;
    bool pending=false,afterDraw=false,charging=false,ready=false,latched=false,photo=false;
    U sequence=0,generation=0,casts=0,contacts=0,impacts=0,cascades=0,frame=0;
    void Reset(bool fresh=false);
    void Reckon();
    // CrownTalk.inl: what somebody has in mind, and what is made of it.
    const char* Unfounded(const std::string& say,const std::string& known) const;
    std::string Mind(const Days::Person&) const;
    void Voice(const Days::Person&,const std::string& to,const std::string& purpose);
    void Question();
    void Answered(const LocalMind::Reply*);
    void Hush();
    void Converse(Input&,float dt);          // AI_NAV_CROWN_CHAT, AI_NAV_CROWN_NOTICE
    // CrownTownsfolk.inl: where they walk, and what they run from.
    bool Floor(float x,float z,float& y) const;
    std::vector<std::uint16_t> Steps(V goal,U until=~0u) const;
    void Survey(V at,float reach=0);
    bool Reachable(V p,float within,V& at) const;
    void Scare(Days::Person&,V from);
    void Startle(const Fracture::Impact&,Flash::Type,Fracture::PressureField);
    void Tiles();
    void Stroll(float dt,float hours);
    void Muster(float dt);
    // CrownWorld.inl: whatever happens is told to the world, which answers with people.
    void Did(U kind,V at,float reach);
    std::string Clock() const;
    void Witness(U kind,std::string what,V at,float weight,float reach,bool player,float sight);
    void Learn(Days::Person&,std::string line);
    void Post(std::string text);
    void Heed(Days::Person&,U notice,U from);
    void Owe(Days::Person&,U notice);
    void Settle(Days::Person&,U notice);
    void Arrive(Days::Person&);
    U Goal(V at);
    void Inhabit();
    void Measure();
    float Laid(U site) const;
    bool Boards(U site) const;
    float Labour(U site,U state,float m3);
    std::vector<std::pair<std::string,V>> Places() const;
    bool Plot(V want,U block,V& at,U& goal);
    void Lay();
    bool Raise(Days::Person&,float hours);
    void Adopt();
    World::Scene Stage();
    void Consider();
    void Plainly();
    void Dispatch();
    void Attend(float dt);
    void Tidings(bool over);
    void Journal(std::vector<std::string>&) const;
    void Finish(Days::Sent&,std::string what,float weight);
    void Errand(Days::Sent&,Days::Person&,float dt,float hours);
    void Habit(Days::Person&);
    void Drift(Days::Person&);
    // CrownLife.inl: needs, hours, work and wares; and who takes new work.
    void Settle();
    void Furrows(Days::Post&,V at,float x,int rows,float apart,float first,float age);
    bool Foothold(V at,V side,float lo,float hi,V& stand) const;
    float Supply(U ware) const;
    void Audit();
    void Drop(Days::Person&);
    void SetOut(Days::Person&);
    bool Route(Days::Person&,V to);
    U PartOf(const Days::Person&) const;
    void Leisure(Days::Person&);
    void Watch(Days::Person&);
    void Claim(Days::Person&,U ware,U from,U to,float many);
    U Source(U ware,V near_,float least) const;
    U Wanted(U ware,const Days::Person&) const;
    bool Haul(Days::Person&,U only,U ware);
    bool TakeUp(Days::Person&,U work);
    size_t Allowed(const Days::Post&) const;
    bool Build(Days::Post&,float hours);
    bool Conclude(Days::Person&,const Days::Step&);
    void Live(Days::Person&,float hours);
    void Days_(float hours);
    void First(U ware,V at);
    void Topple(V at,V from);
    void Chip(V at,float radius);
    void Ravage(V at,float radius);
    void Site(U job);
    void Close(World::Design&);
    bool Extend(U block,std::string line);
    // AI_NAV_CROWN_SHEET (CrownSheet.inl)
    void Fathom();
    bool Pierce(const std::vector<char>& reached,bool outer,int face);
    void Gauge();
    Box OnGround(float x0,float z0,float x1,float z1,float lo,float hi) const;
    bool Settle_();
    std::vector<char> Towers() const;
    void Framework();
    void Cover();
    void Fit(const World::Furnishing&);
    void Muster_();
    void Dismiss();
    void Tell(std::string line,float left=0);
    bool Raise_Frame();
    void Hand_Over();
    bool Parchment(Input&,float dt);
    void Upstairs();
    void Panes(Days::Lamp&);
    void Completed(U post);
    void Open(U post);
    void Welcome(const Days::Job&);
    void Busy(Days::Person&,float dt,float legs);
    void Kindle(float dt);
    void ShowWares(RenderScene&) const;
    void Grow();
    void Regard();
    std::string Doing(const Days::Person&) const;
    // CrownAway.inl: the holding as numbers, and the time that nobody saw.
    void Turn(Days::Person&);
    void Plant(const Days::Job&);
    std::string Pack();
    bool Unpack(const std::string&,double hours);
    void Blank(U home);
    void Regrow();
    void Thrive();
    void Elapse(double hours);
    void Depart(double days);
    void Meanwhile();
    void Causes(World::Scene&);
    std::string Nature(const Days::Person&) const;
    void Befall(const std::vector<World::Happening>&);
    void Resume();
    World::Scene Vacancy(const Days::Opening&);
    void Hire(World::Roster,const Days::Opening&);
    std::string Self(const Days::Person&) const;
    void ShowWorks(RenderScene&) const;
    // CrownDays.inl: time, and the city that hands have mended.
    void Rewind();
    void Rouse(float dt);
    bool Dumb() const;
    std::shared_ptr<Plan> City();
    U Scaffold(Plan&,const Days::Harm&);
    void RehearseLand(Input&,float dt,float trial);
    // A place for the lens from which most of `see` is in view: about `aim`, on the side `from`.
    bool Vantage(V aim,V from,float nearest,float farthest,float up,const std::vector<V>& see,V& eye,V& unit) const;
    void Pass(Input&,float dt);
    void Rehearse(Input&,float dt);          // DX12_CROWN_BENCH_DAYS
    Hit Trace(V from,V unit,float distance,V half={},float minMass=0,bool surface=true) const;
    void Step(Input,float);
    void LabStep();
    bool Point(float reach,V& at) const;    // CrownSpells.inl
    void Tear(float dt);
    void Pry(const Hit& at,float size,V way,bool gently=false);
    float Lump(U tile) const;
    float cracking=0;
    void Crack(float dt);
    float tearing=0;U tears=1;bool fielded=false;
    U adrift=0;                            // moved by something else than the legs: 1 slides, 2 a current or a storm
    float stagger=0;                        // s for which the feet find no hold: a blast, a hailstone
    void Elemental(Input&,float dt);
    void Slam(const Elements::Slam&);
    // AI_NAV_CROWN_SLASH. One cut through the building that a line meets, in the
    // plane of that line and `edge` (the way the blade moves).
    bool Slash(V from,V way,V edge,float reach);
    // AI_NAV_CROWN_HOLE. A ball of space that is gone (axis 0), or a bore `length`
    // m long from `at`: in every building that it meets. The ground stays as it is.
    U Hole(V at,V axis,float radius,float length);
    void Beam(V from,V way,float radius,float length);   // the bore, with its light
    U casting=0;                                 // of elements.casts: what the player gathers
    void Nature(float dt);
    void Footing(V& wanted,float dt);
    void Demo(U tick);
public:
    bool CutBanks() const {return cutBanks;}
    void CutBanks(bool on){cutBanks=on;}
private:
    U heldElement=1;
    void Walk(Input,float);
    void Transform();
    void Ascend(float dt);
    void Crush(V step,float fraction,bool growing);
    void Move(V delta,bool charge);
    void Camera(float dt);
    void TrackImpact(V root,V ideal,float scale,float dt);
    void Cast();
    void Burst(Hit,float,Flash::Type,bool divine=false,unsigned struck=0,U tile=~0u);
    void Magic(float dt);
    bool WaterHit(const Bolt&,float distance,Hit&);
    void Receive();
    void AcceptEdit();
    void Publish();
    void Render(RenderScene&);
};
}
