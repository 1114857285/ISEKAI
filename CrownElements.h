#pragma once
// AI_NAV_CROWN_ELEMENTS. Water, cold, fire, lightning, wind, earth and rain as
// the player has them: a spell is a row of physical amounts (Field), never a
// recipe. The laws are in Physics/PhysicsElements.h and Res/physics_air.hlsl.
// See Docs/IsekaiSandbox/CrownCity/ELEMENTS_CN.md.
//
// Only what is hot, cold, frozen or carries a current is looked at: columns of
// ground live in tiles of 16 x 16, a tile is made when something reaches it and
// sleeps once nothing in it changes. Nothing walks over the whole map.
#include "CrownMatter.h"
#include "FractureDynamics.h"
#include "Physics/PhysicsBend.h"
#include "Physics/PhysicsElements.h"
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Phys { class GpuAir; class GpuWater; class GpuMix; }
namespace CrownCity {

struct Field {
    float radius=4;        // m, of the disc on the ground or of the stream
    float length=0;        // m that a stream reaches; 0: a column over the target
    float heat=0;          // MW/m^2 into what it touches; negative takes it out
    float air=0;           // K over the weather that it brings the air to (0: as it is)
    float push=0;          // m/s of wind along the way
    float lift=0;          // m/s upwards
    float water=0;         // m^3/s at the target
    float rain=0;          // m^3/s, falls from 38 m
    float soil=0;          // m^3/s
    float vapour=0;        // m^3/s that burns
    float charge=0;        // C in each stroke
    float every=0;         // s between strokes
    float pull=0;          // m/s^2 towards a point that the hand holds in the air
};
struct Active : Field {
    V at{},way{},from{};   // target, direction, hand
    float left=0,age=0,next=0,due=0;
    U kind=0;
    bool hand=false;       // its strokes come out of the hand and not from the sky
    V goal{},drift{};float reach=0;bool wall=false;   // of a pull: where the hand wants it, how it moves, how far off it is held
};
// Gas and heat that the ground, and what stands on it, give to the air in one step.
struct Puff { V p; float gas=0,vapour=0,steam=0,soot=0,heat=0,spread=1; };   // m^3 each; MJ; m
struct Spark { V a,b; float width,age,life; bool beam=false; };
// Light of a stroke or a bang, for the time that it lasts.
// What was heard since the last step: 0 a stroke, 1 ice that breaks, 2 a bang.
struct Noise { U kind; V p; float size; };
struct Glare { V p; float radius,power,age,life; float tint[3]; };

class Elements {
public:
    enum Kind : U { Water,Cold,Fire,Storm,Wind,Earth,Rain,Pull,Kinds };
    static constexpr U side=16,cells=side*side;
    using Column=Phys::Elements::Column;
    struct Tile {
        U x=0,z=0;                          // in tiles
        float calm=0;                       // s since anything changed
        bool awake=true,shown=false,fresh=true,sent=false,muddy=false;
        std::array<Column,cells> c{};
        std::array<float,cells> flux{};     // MJ/m^2 for the next step
        std::array<float,cells> owes{};     // m of water traded that the last look at the flood does not show yet
        struct Owed {U turn=0;bool on=false;std::array<float,cells> m{};};
        std::array<Owed,8> owed{};U last=0; // the same by turns of the flood (GpuWater::Turn)
        void Owe(U k,float metres,U turn,U looked);
        void Settle(U looked);
        std::array<float,cells> bubbles{},risen{};  // m^3 of gas deep in the water, and near its surface
    };
    // A metre and a half of the face of a wall that is, or was, hot
    // (AI_NAV_PHYSICS_FIRESETTING).
    struct Face { V p,n; Phys::Elements::Skin skin; float soot=0,rain=0; std::uint64_t key=0; bool gone=false;
                  // Of wood (AI_NAV_CROWN_ELEMENTS_IGNITION): m that are left to burn, its water,
                  // and at how many degrees this piece begins.
                  bool wood=false; float fuel=0,moist=0,begins=0; bool lit=false;
                  // AI_NAV_CROWN_ELEMENTS_CARRIED: the cell of the city that it is a part of, where
                  // it was built, and whether it has come loose since; p and n are where it is now.
                  U cell=~0u; V home{},homeward{}; bool loose=false; float spent=0; };
    // AI_NAV_CROWN_ELEMENTS_EMBERS. A glowing chip in the air or where it came down;
    // and the place that one has scorched. Most stay that; one that takes grows.
    struct Ember { V p,v,seen; float size=0,celsius=0,left=1; U seed=0; bool down=false; };
    struct Spot { V p,n; float r=0,glow=0; bool takes=false; };
    // A block of ice on its own.
    struct Piece {
        U id=0,seed=0;
        V half{},made{};                    // now, and as the solver has it
        Fracture::RigidPose pose{};
        float age=0,wet=0;
        float heavy=0;                      // t, as the solver has it
        float soak=0;                       // how far water has come into its pores
        float owes=0;                       // t of water still to come out of a plate (Part)
        bool gone=false;
        // AI_NAV_CROWN_ELEMENTS_FLOES: a plate out of a sheet, with its own outline
        // (corners over half, /2) and the place that it had there, so that the
        // picture on it goes on. The water that it is made of never left the flood.
        bool floe=false;
        U corners=0;
        float shape[8][2]{};
        float fromX=0,fromZ=0,turned=0,dirt=0;
        float runs=0,slants=0,pores=0,rot=0;         // of the ice that it was (Column)
        // AI_NAV_CROWN_ELEMENTS_CHUNKS: how much of its box a lump fills, and half of
        // what was its shortest side; `rot` of a lump is how round the thaw has made it.
        float fill=1,size=0;
        // AI_NAV_CROWN_ELEMENTS_UNEVEN. Where a lump gives way first: a groove about
        // its waist, `at` of its half length from the middle, that parts it in the
        // end; and its foot, that standing water and warm ground eat away below it.
        U waist=0,foot=8;                            // axes 0..2; foot + 4: at the far end
        float neck=0,at=0,taper=0,film=0,runs_=0;    // 0..1, ..., the water on it, m^3/s that run from it
        bool weak=false;
    };
    // A parcel of rain, or the hail that it became.
    struct Drop { V p,v; float cube,celsius,frozen,age; U seed; bool down=false; };
    struct Tree { U index=0; V p; float radius=1,left=1,celsius=15,lit=0,drawn=1,soak=0,moist=1; bool gone=false;
                  Phys::Bend bend; V way{}; float wind=0; bool sways=false,dressed=false; };

    static const char* Name(U kind);        // UTF-8, Chinese
    static const Field& Spell(U kind);
    void Reset(const Matter&,bool meadow,Fracture::Device* =nullptr);     // the device: to give burnt trees their leaves back
    bool Quiet() const {return active.empty()&&!(climate.radius>0)&&tosses.empty()&&tiles.empty()&&pieces.empty()&&drops.empty()&&embers.empty()&&arcs.empty()&&swaying.empty()&&gusts.empty()&&!hot;}
    // The wind behind a blast (MJ) that is not one of these spells: it reaches the trees in the next step.
    void Gust(V p,float energy){if(energy>0)gusts.push_back({p,energy});}
    // The player holds a spell on a target. Call it every frame while held.
    void Hold(U kind,V target,V from,V look,float scale=1.f,bool wall=false);   // wall: the target is part of a building
    struct Scene {
        Soil& land;const Matter& matter;Fracture::Device& device;
        Phys::GpuWater* water;Phys::GpuAir* air;
        bool(*level)(const void* user,V p,float& surface,V& flow);const void* user;
        Phys::GpuMix* mix=nullptr;
        bool(*plane)(const void* user,V p,float& level,V& flow,V& slope)=nullptr;
    };
    void Step(Scene&,float dt);
    // AI_NAV_CROWN_ELEMENTS_CLIMATE. The weather itself over a wide disc, as no
    // spell could make it: how warm, and how fast that goes into water and ice
    // (MW/(m^2 K); 0: only as fast as air does). Until the next call; radius 0 ends it.
    struct Climate {V at{};float radius=0,celsius=Phys::Elements::kAir,pace=0,age=0;} climate;
    void Season(V at,float radius,float celsius,float pace){climate={at,radius,celsius,pace,0};}
    // Degrees above the usual weather there.
    float Season(float x,float z) const {
        if(!(climate.radius>0)||climate.age<kNotice)return 0;
        const float r=std::sqrt((x-climate.at.x)*(x-climate.at.x)+(z-climate.at.z)*(z-climate.at.z));
        return (climate.celsius-Phys::Elements::kAir)*std::clamp((climate.radius-r)/12.f,0.f,1.f);
    }
    static constexpr float kNotice=.35f;          // s for the particles of water to hand theirs back
    // These are bodies now, and lean by themselves: drawn straight again.
    void Straighten(Fracture::Device&,const Matter&,const std::vector<U>& of);
    // A blow on ice: a hole, and the blocks that were in it. True: there was ice.
    bool Shatter(Soil& land,V p,float radius,V push);
    // The face that cracked most, if it no longer holds; and that what was
    // within `radius` of a point has come away.
    const Face* Spent() const;
    void Bare(V p,float radius);
    void Loosened(V p,float radius);              // what was cut out there keeps its heat, and holds nothing any more
    bool Charred(V p);                            // whether what breaks there has burned
    // A lump of clean ice, let go of at a point. Its water comes out of it as it melts.
    U Chunk(V at,V half,float yaw,V velocity={0,-1,0});      // its seed (Lump); 0: no room
    const Piece* Lump(U seed) const;              // until it is broken or gone; `id` is that of the solver
    // AI_NAV_CROWN_ELEMENTS_BALL. Water in a hand, for the player and for any
    // caster: particles of the flood itself (GpuFlip::Pour), never a picture of
    // a ball. It comes in from around as drops, hangs in the grip of a field,
    // and flies by its own weight once let go. Where it comes down it is flood.
    struct Ball {
        U id=0;
        V at{},v{};
        float full=1,radius=0;              // m, of the whole and as it is
        float made=0;                       // m^3 that are in it
        float held=0;                       // s until the hand opens by itself
        float age=0,chill=0;                // s; share of the heat that has to go before it is a lump
        float wear=0;                       // how far the air has torn it, 1: all of it
        bool loose=false,down=false;
        U ice=0;                            // the seed of the lump that it has become
    };
    // A body of water that has just met something: what it does to that is up to
    // the caller (Play::Nature). tonnes, m, m/s.
    struct Slam {V p,v;float tonnes=0,radius=0;};
    std::vector<Slam> slams;
    std::vector<Ball> balls;
    bool Handy() const {return flies_&&balls.size()<16&&std::count_if(balls.begin(),balls.end(),[](const Ball& b){return !b.loose;})<3;}
    U Gather(V at,float full);                    // 0: not now (Handy)
    bool Lift(U id,V at,V v,float share);         // in every step while it is held; `share` of its volume, 0..1
    void Throw(U id,V v);                         // {}: it is let go of and falls
    U Freeze(U id);                               // at once, as it flies: the seed of the lump, or 0
    const Ball* Orb(U id) const;
    // AI_NAV_CROWN_ELEMENTS_CAST. A spell out of a hand, the player's or any
    // other: it gathers there where all can see it, leaves, and acts where it
    // arrives. What gathers and flies is a little of the thing itself: burning
    // gas, cold air, charge, water. The amounts are those of `spells`.
    struct Cast {
        U id=0,kind=0;
        V at{},v{},look{0,0,1},target{};    // of what gathers and flies; where the hand points
        float scale=1,full=0,held=0,flown=0;    // `full`: how much of it there is, 0..1
        bool loose=false,gone=false;
        U ball=0;
    };
    std::vector<Cast> casts;
    U Begin(U kind,V hand,float scale=1);
    bool Aim(U id,V hand,V target,V look);  // in every step while it gathers
    void Loose(U id);                       // it leaves the hand
    void Fizzle(U id);                      // he was struck: it goes out
    static V Lob(V from,V to,float speed);  // the low way there under gravity; faster if it must be
    bool Hit(U body,V p,float radius,V push);     // the same for a block that lies about
    const Column* At(V p) const;
    float Grip(V p) const {const auto* c=At(p);return c?Phys::Elements::Grip(*c):1.f;}
    bool Freezing(float x,float z,float reach) const;     // or full of mud: not for particles of water
    V Air(V p,float& kelvin) const;               // wind and warmth of the spells at a point

    // For the caller, since the last Step.
    struct {float x=0,z=0,weight=0,wide=0;} cold;  // the ground, ice and water that are colder than the weather: middle, columns, spread (m)
    struct Pour {V p;float radius,volume,seconds;};
    std::vector<Pour> pours;
    struct Blast {V p;float energy;};             // MJ
    std::vector<Blast> blasts;
    struct Felled {V p,way;U tree=~0u;float lean=0,turns=0;};       // of Matter::trees; rad and rad/s towards `way`
    std::vector<Felled> felled;                   // trunks that burned through, or broke (and which way)
    std::vector<Puff> puffs;
    std::vector<Phys::ForceField> hands;          // of the balls: these take hold of water only
    std::vector<Phys::ForceField> fields;         // on loose bodies and on particle water, for this step
    // For the picture.
    std::vector<std::unique_ptr<Tile>> tiles;
    std::vector<Piece> pieces;
    std::vector<Face> faces;
    U hot=0;                                      // of the faces, how many are not at rest
    std::vector<Drop> drops;
    std::vector<Ember> embers;
    std::vector<Spot> spots;
    std::vector<Spark> arcs;
    std::vector<Glare> glares;
    std::vector<Noise> noises;
    U turn=0;                                     // steps so far
    float roar=0;V roarAt{};                      // MW of leaves and grass that burn, and where
    std::vector<Active> active;
    struct {double frozen=0,melted=0,boiled=0,gas=0,burnt=0,slid=0,laid=0;double sunk=0;U wakes=0,strokes=0,shattered=0,floes=0,afloat=0,aground=0,embers=0,landed=0,caught=0;} sum;
    // Loose ice in the solver. Ids of actors (Dynamics::actorBase) follow above it.
    static constexpr U pieceBase=0xfffd0000u,pieceLimit=1024;
private:
    Tile& Wake(int x,int z);
    Tile* Find(int x,int z) const {const auto a=at_.find(U(x)|U(z)<<16);return a==at_.end()?nullptr:tiles[a->second].get();}
    Column* Cell(const Soil&,float x,float z,bool make,Tile** tile=nullptr,U* index=nullptr);
    void Spells(Scene&,float dt);
    void Stroke(Scene&,Active&);
    void Columns(Scene&,float dt);
    void Falling(Scene&,float dt);
    void Walls(Scene&,float dt);
    Face* Warm(V p,V n,float energy,float wood=0);     // m of wood behind it; 0: stone
    void Timber(Scene&,Face&,float dt);
    void Attach(Scene&,Face&,U tile);
    void Carry(Scene&);
    void Shed(V p,float radius,float mj,float share);  // chips out of what burns
    void Embers(Scene&,float dt);
    void Blocks(Scene&,float dt);
    void Floes(Scene&,const Phys::WaterLoad::Grid&);
    void Part(Scene&,int a,int b,const Phys::WaterLoad::Grid&);
    void Trees(Scene&,float dt);
    // How a tree is to be drawn from now on: worked out for many at once, handed over one after another.
    struct Look {
        struct Stem {U tile;const Fracture::Finish* built;float off[4];bool upright;};
        std::vector<std::pair<U,Fracture::Facing>> facings;std::vector<Stem> stems;
        void Clear(){facings.clear();stems.clear();}
    };
    void Leaves(Look&,const Matter&,Tree&,float left) const;
    static void Show(Fracture::Device&,const Look&);
    void Sway(Scene&,float dt);
    void Cover(Soil&,Tile&);
    void Mud(Scene&,float dt);
    struct Slip {U tile,cell;};
    struct {float volume=0,x=0,z=0,off=0;} shower_;   // of the rain that landed in the last half second, m^3; its middle and spread
    std::vector<U> busy_;                         // tiles that are awake in this step
    std::vector<Slip> slips_;                     // columns whose loose soil is nearly full of water
    struct {float x0=0,z0=0,x1=0,z1=0,seen=0,next=0;bool on=false;} mud_;   // where mud is about, m; s since it was seen
    void Fork(V a,V b,float width,int depth,float life);
    void Balls(Scene&,float dt);
    void Casts(Scene&,float dt);
    void Arrive(Cast& c,V at,V way);
    Phys::GpuWater* water_=nullptr;
    bool flies_=false;
    void Break(V p,V half,V velocity,V centre,V push);
    void Weak(Piece&);
    float Split(U index);
    float Roll(){roll=roll*1664525u+1013904223u;return float(roll>>8)*(1.f/16777216.f);}
    float Swing(){return 2.f*Roll()-1.f;}
    std::unordered_map<U,U> at_;                  // tile x | z << 16
    struct Toss {Phys::ForceField f;float left;};
    std::vector<Toss> tosses;                     // what a hand that opens throws
    std::vector<Tree> trees;
    std::unordered_map<U,std::vector<U>> grove;   // by tile
    std::vector<U> swaying;                       // trees that are not at rest
    std::vector<Blast> gusts;
    std::vector<Look> looks_;                     // one for each lane; kept for their room
    std::unordered_map<std::uint64_t,U> faceAt_;
    std::unordered_set<std::uint64_t> char_;      // cells of 2.5 m with burnt wood in them, as of step
    U charAt_=~0u;
    U look_=0;
    struct Board {U tile;V lo,hi;};
    std::vector<Board> boards_;                   // what is made of wood and is not a tree
    std::vector<U> loose;                         // ids to take out of the solver
    U roll=1,serial=0,serial_=0;
    V lower{};float pitch=3;U nx=0,nz=0;
    float burnt=0,burntAge=0,burntSeen=0,burntPace=0,spare=0;
    V burntAt{};
    bool meadow_=false;
    std::vector<float> grass_;                    // by column of the map, as it was at first; empty: none
};
} // namespace CrownCity
