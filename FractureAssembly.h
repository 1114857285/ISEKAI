#pragma once
// AI_NAV_FRACTURE_ASSEMBLY: a cell records material, not a rigid body.
// The GPU labels fracture components. Only load-bearing groups enter the
// rigid body solver. Fine chips stay in the device's contact grid.
#include "FractureForesee.h"
#include "FractureDevice.h"
#include "FractureDynamics.h"
#include "FracturePhysics.h"
#include "Physics/PhysicsImpact.h"
#include "Physics/PhysicsWaterImpact.h"
#include "Physics/PhysicsLoadGraph.h"
#include <deque>
#include <unordered_map>
#include <bitset>
#include <cstdio>

namespace Fracture {
struct Assembly {
    using U=std::uint32_t;
    static constexpr U fragment=0x80000000u, firstRigid=65536u;
    using Transform=RigidTransform;
    struct Chip { Q q; V pos; U cell=0; V v; U tile=0; V spin; float still=0; };
    struct Component {
        std::vector<U> cells;
        Box bounds;
        V pivot;
        RigidPose pose,before;
        U structure=0, generation=0, depth=0;
        float quiet=0,volume=0,shock=0;
        float strain=0;         // AI_NAV_FRACTURE_REST: how far a crack has gone, 0 .. 1
        float still=0;          // AI_NAV_CROWN_SHADOW_R2: seconds asleep without moving
        V bakedAt{};Q bakedTurn{};  // the pose the sun cache holds while restBits has it
        bool departed=false,queued=false,hydraulic=false;
        U cut=0;                // AI_NAV_FRACTURE_SLICE: whose face it has
        Phys::Water::Strike::ContactGate waterContact{};
    };
    struct Selection {U cell, root;};
    // AI_NAV_FRACTURE_SLICE. The faces of the last cuts, for the picture and the
    // solver: which one runs through a tile, and what the GPU has not seen yet.
    static constexpr U mostCuts=63;
    std::vector<CutFace> cuts;
    std::vector<U> cutOf;                       // of a tile: up to four, k+1 in 7 bits each, the last one lowest
    const CutFace* BladeOf(U tile) const {      // the last plane among them
        for(U m=tile<cutOf.size()?cutOf[tile]:0u;m;m>>=7)if((m&127u)&&cuts[(m&127u)-1u].hole<=0)return &cuts[(m&127u)-1u];
        return nullptr;
    }
    U cutTurn=0,cutRevision=0;
    void Cut(const Impact& h);
    static_assert(sizeof(Transform)==32 && sizeof(Chip)==64);
    bool Init(const Topology&,const Skin&);
    bool Reset(bool newTrial=false);
    bool Terrain(const Heightfield&,U x0,U z0,U x1,U z1,const SoilState* soil=nullptr);
    bool Apply(std::vector<Selection>&,const Impact&,bool pressure=true);
    float Transmission(U id,float reach) const;
    bool Launch(U index,V foot,V impulse,float mass){
        if(index>=air.size()||!physics.Launch(index,foot,impulse,mass))return false;
        air.set(index);return true;
    }
    bool Flight(U index,V& foot,V& speed,bool& supported)const{
        return index<air.size()&&air.test(index)&&physics.Flight(index,foot,speed,supported);
    }
    void Land(U index){
        if(index>=air.size()||!air.test(index))return;
        physics.Erase(Dynamics::actorBase+index);air.reset(index);
    }
    // AI_NAV_CROWN_ELEMENTS: a block of something that is not of the city (ice).
    // Nothing here breaks it or remembers it; whoever adds it takes it away.
    bool AddPiece(U id,V half,const RigidPose& pose,float density,float friction){
        if(!physics.Add(id,{{half*-1.f,half}},{},pose,true,{density},0,friction))return false;
        ++guests;return true;
    }
    bool Piece(U id,RigidPose& pose)const{return physics.Read(id,pose);}
    // AI_NAV_FRACTURE_FOLLOW. What somebody knows of a spot of some material goes where the
    // material goes. The cell of a tile nearest to a point, as built; and a point and a
    // direction, as built, where they are now. 0: in their place, 1: on a loose body,
    // 2: nowhere (powder, or part of the ground).
    U CellAt(U tile,V p) const;
    U Follow(U cell,V& p,V& n) const;
    void PushPiece(U id,V force,V at,float seconds){physics.Load(id,force,at,seconds);}
    void Fields(const Phys::ForceField* f,U n){physics.Fields(f,n);}
    void Float(const Phys::Afloat* f,U n){physics.Float(f,n);}
    void DropPiece(U id){physics.Erase(id);guests-=guests?1u:0u;}
    U guests=0;
    Phys::FrameTime PlanFrame(float wall);
    bool Move(bool overlap=false);
    bool Moving() const {return tail.pending;}
    bool FinishMove(float& workerMs);
    unsigned ReservedTicks() const {return frameClock.due.Ticks();}
    const std::vector<Transform>& DisplayPose();
    // DisplayPose's blend between the last two steps (1: the last step).
    float DisplayBlend() const;
    // AI_NAV_FRACTURE_POSE_GATHER (P0-2c, GPU world only). Per palette slot,
    // where the GPU draw palette takes its pose: the body's slot in the GPU
    // world, the first step that includes it, local = the pivot-to-palette
    // offset in the body frame; until that step is resolved, `q`/`offset`
    // (the CPU palette entry) and `com`. flags: 1 moving, 2 active as added.
    struct PoseSource { U slot=0,id=0,serial=0,flags=0; float local[4]{},q[4]{},com[4]{},offset[4]{}; };
    static_assert(sizeof(PoseSource)==80);
    std::vector<PoseSource> sources;
    std::vector<U> sourceDirty;   // slots changed since the renderer took them
    bool sourcesReset=true;       // every slot changed
    bool RenderBodies(PhysicsWorld::RenderBodies& r) const { return physics.Render(r); }
    void DebugPose(U slot) const;   // DX12_FRACTURE_POSE_CHECK: one slot's CPU state
    PhysicsMode Mode() const { return physics.Mode(); }
    double GpuStepMs() const { return physics.LastGpuStepMs(); }
    U Bodies() const { return U(byId.size()); }
    template<class F> void VisitBodies(F visit) const {
        for(const auto& c:parts)if(c.generation)visit(c.generation,c.pose.com,c.volume);
    }
    struct Progress { U steps,active; double pending; };
    Progress ClockState() const {return {steps,lastActive,elapsed};}
    bool Cast(V from,V unit,V half,float& distance,V& normal,U& id,float minMass) const;
    // AI_NAV_PHYSICS_WATER: drag and buoyancy on every body the flood
    // reaches. sample(p, surface, flow) is false where it is dry.
    using FlowSampler=bool(*)(void* user,V p,float& surface,V& flow);
    // plane: the same with the slope of the surface; then the solver floats them itself.
    using PlaneSampler=bool(*)(void* user,V p,float& level,V& flow,V& slope);
    void Flow(FlowSampler sample,void* user,float seconds,WaterEntry entry,PlaneSampler plane=nullptr);
    // AI_NAV_WATER_BODY: the moving bodies in or just above the water that show
    // most from `eye`, as boxes. At most `limit`, the most visible first.
    struct Wader {V centre,half;Q turn;V velocity,spin;float weight;};
    void Wade(FlowSampler sample,void* user,V eye,size_t limit,std::vector<Wader>& out)const;
    void WaterLoads(const Phys::WaterLoad::Grid&,float seconds,FloodState&);
    // AI_NAV_PHYSICS_LOAD_GRAPH (P1-3). After damage, each touched structure's
    // tiles carry their weight down their remaining vertical bonds
    // (Physics/PhysicsLoadGraph.h). A tile whose weakest standing layer
    // cannot carry its load is queued here for crushing, worst first.
    struct Crushing { U tile; V centre,half; float ratio,load; };
    std::vector<Crushing> crushing;
    void EvaluateLoads(float seconds);
    // AI_NAV_CROWN_RUIN_WRITEBACK: settled rubble far from the eye leaves
    // the rigid world for the ground heightfield (rigid -> ground).
    void Bury(V eye,float seconds,std::vector<Burial>& out);
    // AI_NAV_FRACTURE_FORESEE: blocks in mid-air that nobody can see, straight to where they will lie.
    void Foresee(V eye,V look,float seconds,std::vector<Burial>& out);
    U buried=0;
    float buryWait=0;
    float loadStrength=0;   // kN/m^2, the calibrated masonry envelope
    std::vector<float> loadRatio;   // negative for unsupported or detached tiles
    U loadRevision=0;
    float loadPeak=0,loadMs=0;
    U weakened=0,unseated=0;
    void Push(V from,V unit,V half,float distance,float speed);
    U Slot(U id) const;
    const std::vector<U>& CellTiles() const {return tileOf;}
    U StructureOf(U cell) const {return tiles[tileOf[cell]].unused;}

    // The tail contains one dirty flag per tile. A pose slot can be recycled
    // only after all of its material has been transferred to child owners.
    std::vector<U> owners;
    // AI_NAV_FRACTURE_OWNER_PAGES. Which blocks of 1,024 owners the GPU has not
    // seen yet, one bit each. While a city breaks up something changes in every
    // step, and the whole table is over three megabytes.
    std::vector<std::uint64_t> stale;
    void Own(U i,U who){owners[i]=who;stale[i>>16]|=1ull<<((i>>10)&63u);}
    std::vector<Transform> palette;
    std::vector<Chip> birth;
    std::vector<Fines> fines;
    U drifted=0;
    double fineMass=0,fineEnergy=0;
    std::vector<FallEvent> inbox;
    std::vector<U> departures;
    U chipCount=0,dirty=0,largest=0,liveCells=0,material=0;
    U peakActive=0,landings=0,splits=0;
    bool changed=true;
    // AI_NAV_CROWN_SHADOW_R2. One bit per palette slot: a body asleep and
    // unmoved for restAfter seconds, which the cached mid/far sun shadow may
    // contain (CrownSun.inl). restEpoch changes whenever the set does. A body
    // leaves the set in the step it moves or is freed; bodies join in batches
    // at most once per restBatch seconds, so a settling pile does not throw
    // the cache away on every step.
    static constexpr float restAfter=1.5f,restBatch=1.f;
    std::vector<U> restBits;
    U restEpoch=1,restCount=0;
    // Frame-fenced GPU visibility, consumed synchronously by Apply only.
    const U* wave=nullptr;
    float waveReach=0;
private:
    struct KickSource {
        V point,normal,direction;
        float reach=0;
        bool direct=false,collision=false;
        float impulse=0;
        bool radial=false;
        const Impact::Stem* stem=nullptr;    // that broke, and falls on from where it leaned
        const CutFace* cut=nullptr;          // that parted it (AI_NAV_FRACTURE_SLICE)
    };
    struct Pulse {V force{},at{};float seconds=0,area=0,delay=0;};
    struct FieldSample { V positive{},negative{}; float last=0; U bodies=0; } sample;
    float Exposure(V offset) const;
    Pulse Spherical(const std::vector<U>&,V pivot,const RigidPose&,const KickSource&) const;
    Pulse Pressure(const std::vector<U>&,V pivot,const RigidPose&,const KickSource&) const;
    struct Crush { V point,normal; float radius,work,deltaV; };
    // A joint belongs to original material on both sides. Rebuilding a
    // collision shape cannot heal an opened joint or attach to a reused id.
    struct Tie {
        U id=0,a=0,b=0,bodyA=0,bodyB=0;
        V point,normal;
        float area=0,quality=1,damage=0;
        float shear=0,tension=0,press=0;
    };
    static constexpr U earth=0xffffffffu;
    std::vector<Tie> ties;
    U nextTie=1,failedTies=0,steps=0,lastReport=0,until=0;
    U tensionCracks=0,shearCracks=0,crushedJoints=0;
    bool Connect(const std::vector<Selection>&,const Impact&,const Component* parent);
    bool RepairBindings();
    bool ResolveJoints(float seconds);
    void Shock(const Impact&);
    V AtRestPoint(U cell,V p) const;
    U BodyOf(U i) const;
    PhysicsWorld physics;   // Jolt, or the GPU solver in the test build (FracturePhysics.h)
    std::bitset<Dynamics::actorLimit> air;
    Heightfield groundSurface;
    double elapsed=0; // display interpolation only
    Phys::FrameClock frameClock;
    struct Tail {
        U width=0;
        float seconds=0,cpuMs=0;
        bool pending=false,ok=false;
    } tail;
    bool MoveOne(U quanta,U following);
    bool MoveLast(U quanta,float seconds);
    U nextRate=1;
    U pulseTicks=0,lastActive=0,lastRate=0,relief=0;
    std::vector<Transform> displayed;
    bool pile=false;
    U nextId=firstRigid;
    std::vector<Tile> tiles;
    std::vector<Finish> finishes;
    std::unordered_map<U,float> canopyRadius; // keyed by bearing cell
    std::vector<U> tileOf,freeSlots;
    std::vector<std::vector<U>> adjacent;
    std::vector<Component> parts;
    std::unordered_map<U,U> byId;
    std::vector<U> bodyKeys,liveSlots;
    std::vector<RigidPose> snapshots;
    std::vector<TouchEvent> contacts;
    U waterTrack=0;
    FloodState::Break waterBreak{};
    std::vector<U> labels;
    std::vector<U> work,queue;
    std::vector<Box> boxes;
    std::vector<float> densities;
    U total=0;
    V Centre(U cell) const;
    V World(U cell,const Component&) const;
    bool Rebuild(U tile);
    bool Spawn(std::vector<U>& cells,const KickSource&,const Component* parent,const Crush* crush=nullptr);
    bool Crack(U slot,const TouchEvent&,bool bending=false,bool structural=false);
    bool Step(U quanta,U following);
    void Free(U slot);
    void UpdateTransform(U slot);
    void NoteSource(U slot);
    // AI_NAV_PHYSICS_LOAD_GRAPH. Topology and ordering survive damage.
    // A geometry edit only changes the areas of the surviving contacts.
    struct WetFace {
        V point{},outward{};
        float width=0,top=0;
    };
    struct WeakSection {
        U tile=0;
        V centre{},extent{};
        float width=0,thickness=0,loss=0,damage=0;
        bool normalZ=false;
        float carveY=0,slotHeight=0;
        int face=0; // sign of the intact exit skin of this cut
        U ray=~0u; // corresponding through-ray, when the backing is gone
    };
    struct Frame {
        std::vector<U> tiles;
        struct Link { U lower,upper,edge; };
        std::vector<Link> bonds;
        std::vector<Phys::LoadGraph::Node> nodes;
        std::vector<Phys::LoadGraph::Edge> edges;
        Phys::LoadGraph::Schedule schedule;
        std::vector<float> load;
        bool geometry=true,queued=false;
        Box reach{};
        std::vector<WetFace> hull;
        std::vector<WeakSection> cuts;
        struct Ray {U line;bool openBed;float free=1.f;};
        std::vector<Ray> perforations;
        V centre{};
        float damage=0,weight=0,base=0;
        bool rooted=false;
        bool rebuild=true;
    };
    struct Support {
        U local=0,initial=0,held=0,standing=0;
        float loose=0,section=0,weight=0,external=0,compression=0;
        float crushedAt=-1e9f;
        // AI_NAV_FRACTURE_REST: what lies on it, kN (slow, of this report, as the loads know it)
        // and its heaviest single contact.
        float rest=0,sum=0,known=0,worn=0,most=0,wide=0;
        V where{},way{};
        U who=0;              // the body of that contact
        bool pressed=false;
        bool tagged=false;
        // One state per bottom cell: 0 unsupported, 1 loose, 2 intact.
        std::vector<unsigned char> feet;
    };
    std::vector<Frame> frames;
    std::vector<Support> supports;
    std::vector<std::vector<U>> footBins;
    std::vector<U> loadDirty,footDirty,unload;
    float loadClock=0;
    bool experimental=false;
    void BuildLoads(const Topology&);
    void WaterProfile(Frame&);
    void WaterCuts(Frame&,U,const Phys::WaterLoad::Grid&,float,FloodState&);
    // What the water does to bodies, per lane (AI_NAV_PHYSICS_PARALLEL).
    struct Splash {V foot,velocity;float radius,speed;};
    struct FlowLane {std::vector<Shove> pushes;std::vector<Splash> splashes;std::vector<Phys::Afloat> rides;};
    std::vector<FlowLane> flowLanes;
    void Drift(const Component&,FlowSampler,void*,float seconds,std::vector<Shove>&,bool lifted)const;
    void ResetLoads();
    void DirtyLoad(U tile,bool geometry);
    void GroundLoads(const Heightfield&,const SoilState*);
    float StructureLoads(U structure,bool calibrate);
    // AI_NAV_PHYSICS_IMPULSE_BATCH. No cross-tile or cross-window sum.
    struct Strike {
        Phys::Impact::Window window;
        FallEvent peak{};
        U tile=0;
        float duration=0;
    };
    Phys::Impact::Clock impactClock;
    std::vector<Strike> strikes;
    std::vector<U> struck;
    std::deque<Strike> ready;
    U windows=0,impacts=0,peaks=0,compressed=0,filtered=0;
    void CloseWindow(U ticks);
    void RecordImpact(U tile,const TouchEvent&,const Component&,float applied,bool canBreak);
    void ConsumeImpacts();
    struct Force {U slot;V point,push;};
    std::vector<Force> forces;
    std::vector<U> pressed;
    float restAge=0;
    U bent=0,punched=0;
    bool Resting(float seconds);
    float Bending(const Component&,const Force*,size_t,float seconds,V& at,V& way)const;
    std::vector<U> restQueue;
    float restWait=0;
    void Unrest(U slot);
    // Every failing return in the physics step says why, once, in the log.
    static bool Fail(const char* why){std::printf("[Assembly] FAIL: %s\n",why);std::fflush(stdout);return false;}
    // Recoverable faults: one bad tie, body or count is dropped or realigned
    // and the world goes on (logged, the first 40 times). Only a failing
    // physics step or spawn still fails the step.
    U warnings=0;
    void Warn(const char* why){if(warnings++<40){std::printf("[Assembly] recovered: %s\n",why);std::fflush(stdout);}}
    void Return(const std::vector<U>& slots);
    Fracture::Foresee::State Falling(const Component&) const;
    void Teach(float seconds);
    struct Lesson {U slot,generation;double began;V from;Fracture::Foresee::State state;};
    std::vector<Lesson> lessons;
    struct Awaited {Burial heap;float left;};
    std::vector<Awaited> awaited;
    double lessonTime=0,lessonTold=0;
    float foreseeWait=0;
    U lessonDice=1,foreseen=0;
    U buriedCells=0;   // AI_NAV_CROWN_RUIN_WRITEBACK: cells returned to the ground
    // AI_NAV_FRACTURE_UNDERGROUND: cells Spawn left in the ground, and their mass (t).
    U undergroundCells=0;
    float spawnBuriedMass=0;
    U Accounted() const {return liveCells+chipCount+drifted+buriedCells;}
    void Realign(const char* where){
        if(material==Accounted())return;
        if(warnings++<40)std::printf("[Assembly] recovered: cell ledger after %s (material=%u accounted=%u), realigned\n",where,material,Accounted());
        material=Accounted();
    }
    void DropTie(size_t k,const char* why);
    bool Drifted(U slot) const;   // resting, and moved past what a mid/far shadow texel shows
    void Settle(float seconds);
};
} // namespace Fracture
