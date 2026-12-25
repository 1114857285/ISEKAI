#pragma once
#include "CrownHit.h"
#include "FractureDevice.h"
#include "Physics/PhysicsSeepage.h"
#include "Physics/PhysicsMudflow.h"
#include <atomic>
#include <unordered_map>

namespace CrownCity {
class Elements;
struct Matter;
// AI_NAV_CROWN_SOIL: conservation in bulk m³ on one triangle height field.
// Bedrock is a lower interface, not a second impassable collision plane.
struct Soil:Fracture::Heightfield {
    using U=std::uint32_t;
    using V=Fracture::V;
    struct Rect {
        U x0=~0u,z0=~0u,x1=0,z1=0;
        bool Empty() const {return x1<=x0||z1<=z0;}
        void Touch(U x,U z){
            x0=std::min(x0,x);x1=std::max(x1,x+1);
            z0=std::min(z0,z);z1=std::max(z1,z+1);
        }
    };
    struct Parcel {
        V p,v,rotation;
        double height;
        float age,diameter;
        U seed;
        U hops=0; // dissipative contacts left for a detached bank clod
    };
    Rect dirty,unsupported;
    std::vector<float> original,contact,bedrock,delta,paving;
    // Zero means natural ground. Authored exposed banks store SoilKind + 1.
    // The high bit marks a bank that may be breached.
    std::vector<std::uint8_t> strata;
    std::vector<unsigned char> marks,support;
    // AI_NAV_PHYSICS_EROSION: 1 while a column of intact ground is failing.
    std::vector<unsigned char> failing;
    Fracture::SoilState soilState;
    unsigned failingCount=0;
    std::vector<U> active,queued;
    std::vector<Parcel> suspended,resting;
    double perched=0,landed=0,launched=0;
    U bearingRevision=0;
    void CheckResting(const Matter&);
    std::vector<Fracture::Grain> drawing;
    std::vector<Fracture::Fines> fines;
    double removed=0,deposited=0,inAir=0,net=0,flow=0;
    double drifted=0;
    double lowerVolume=0,raisedVolume=0,roundedNet=0,peakError=0;
    float clock=0;
    bool report=false;

    bool Load(const Fracture::Heightfield& height,const std::vector<Phys::Erosion::Layer>& layers);
    Phys::Erosion::SoilKind MaterialAt(U i) const {
        return !strata.empty()&&strata[i]?Phys::Erosion::SoilKind((strata[i]&0x7fu)-1):background;
    }
    void Restart();
    void Foundation(Fracture::Box b,bool masonry);
    void Disturb(const Fracture::Impact&,Fracture::PressureField);
    void Advance(float dt,const Matter&,const Phys::WaterLoad::Grid&);
    double scoured=0; // actual bed volume transferred downstream by the flood
    double slipped[Phys::Erosion::kSoilKinds]{}; // total intact bank volume released per authored material
    U samplePeriod=0;
    double Excavate(Fracture::Box cut,V spoilOffset);
    // Hands fill a hole towards the ground `was`, by up to `metres` a column. True: it is level.
    bool Refill(const std::vector<float>& was,V at,float reach,float metres);
    void Scour(std::vector<Phys::WaterLoad::Sweep>&,const Phys::WaterLoad::Grid&,float dt);
    bool Publish(Fracture::Device&);
    bool HasMotion() const {return !waves.empty()||!active.empty()||!suspended.empty()||!blocks.empty()||!lumps.empty()||!surge.parcels.empty();}
    double slid[Phys::Erosion::kSoilKinds]{}; // of those, by material
    double breached=0; // volume of the bank blocks that water has undercut
    V SurfaceNormal(float x,float z) const;
    // AI_NAV_CROWN_RUIN_WRITEBACK: a buried rubble body's bulk volume over its footprint.
    void Bury(const Fracture::Burial& b);
    double buried=0;
    // AI_NAV_CROWN_SEEPAGE (CrownSeep.inl): water soaks into the banks that
    // may be breached, weakens them, and breaks them to pieces. Off by default.
    void Seepage(bool on);
    // For the flood and the ground shader since the last call, and the
    // corner of the window whose columns can show it.
    std::vector<Phys::Seepage::Trade> trades;
    U soakX=0,soakZ=0;
    void Traded(){trades.clear();tradeAt.clear();}
    // Two by two columns each, x | z << 16: ground in cracks (Horizon::Draw).
    std::vector<U> cracked;
    // What BankVS reads: a header, the ground without the running soil, the
    // layer that runs over it, and `cracked` (crown_soak.hlsli, surgeHead).
    std::vector<U> skin;
private:
    friend class Elements;             // strews soil (AI_NAV_CROWN_ELEMENTS)
    struct Lump {
        V p,v,turn;
        float size,first,age,still; // edge of the cube of its volume, now and as last counted
        U seed;
        bool tough,asleep,buried; // buried: still inside the soil, where it was
    };
    Phys::Seepage::Field seep;
    std::vector<Lump> lumps;
    std::vector<U> looks,view,starts,order;
    // Per column of the soak window: how churned its surface is, how fast it
    // moves, m^3 of clods that are due. Per column of the map: SoilKind+1
    // of the mud that lies on it.
    std::vector<float> churn,due;
    // How wet, soft and cracked each column looks. It follows the soil with a
    // delay: no column changes its colour from one frame to the next.
    std::vector<V> tone;
    std::vector<V> slip,shove; // m/s, smoothed; metres in this step
    std::vector<std::uint8_t> mire;
    std::unordered_map<U,U> tradeAt;
    float tumbleMs=0;
    Phys::Seepage::Trade& Give(U cell,bool second=false);
    void Smear(U cell,float x,float z,float stir);
    void Mud(U cell,double volume,bool wide=false);
    // Is there wet soil in this column or within two of it?
    bool Soaked(U cell) const {
        if(seep.cells.empty())return false;
        for(int b=-2;b<=2;++b)for(int a=-2;a<=2;++a){
            const U j=U(int(cell)+a+b*int(nx));
            const int n=seep.Find(j);
            if((n>=0&&seep.cells[size_t(n)].soft>.25f)||(j<mire.size()&&mire[j]))return true;
        }
        return false;
    }
    // AI_NAV_CROWN_MUDFLOW. Soil that has let go for good slides away as
    // parcels. The height field holds their volume all the way, `load` metres
    // of it in each column, so the flood and the bodies meet a bank that moves.
    // `shown` is the part of `load` that the fine mesh draws in its own shape.
    Phys::Mudflow::Field surge;
    std::vector<float> load,shown,fresh;
    std::vector<std::uint8_t> borne;
    std::vector<U> laden;
    float surgeMs=0;
    float Load(U i) const {return load.empty()?0.f:load[i];}
    void Launch(U cell,double floor,V way,float wait,float head);
    void Surge(float step,const Phys::WaterLoad::Grid&);
    void Skin();
    void Soak(float step,const Phys::WaterLoad::Grid&);
    void Show(float step);
    struct Block;
    void Sink(Block&,double metres);
    void Tumble(float step,const Matter&,const Phys::WaterLoad::Grid&);
    void DrawLumps();
    Phys::Erosion::SoilKind background=Phys::Erosion::SoilKind::Loam;
    // Same 4x4 layout as the sparse SWE readback. One bit per erodible sample.
    std::vector<std::uint16_t> exposed;
    void Expose(U x,U z){
        exposed[x/4+(z/4)*((nx+3)/4)]|=std::uint16_t(1u<<((x&3)+4*(z&3)));
    }
    // AI_NAV_PHYSICS_BREACH. Banks that may be breached, how far each sample
    // is undercut (1: the block above has lost its footing), falling blocks.
    struct Block {
        U cell;double floor;float speed;V way;
        float pull=.6f,wait=0,lumps=.3f; // share of gravity, s until it goes, share that stays in lumps
        float most=99.f;U foot=~0u;      // fastest, m/s; the column its crumbs run down to, or a fan
        double layer=0,sunk=0,want=0,store=0,rest=0; // the layer that breaks up now, m; m^3
        
    };
    std::vector<U> banks;
    std::vector<float> undercut;
    std::vector<Block> blocks;
    void Breach(const Phys::WaterLoad::Grid&,float dt);
    void Topple(float step);
    // Highest material still bonded to the original soil at each sample.
    std::vector<float> intact;
    struct Column {
        U id=0,lane=0;
        float r=0,blend=0,start=0,depth=0,room=0,pulse=0,stone=0;
        double taken=0,moving=0,request=0;
    };
    struct Wave {
        V origin{};
        float reach=0,span=0,width=0;
        U sequence=0,age=0,steps=0,lanes=0;
        std::vector<Column> cells;
        double excavated=0,relayed=0,dust=0,free=0;
        U packets=0,rock=0,powder=0;
        float depth=0,largest=0;
    };
    struct Flux { U cell; double received=0,sent=0; };
    struct Slope { // what one donor would let go, and where to
        double excess[8],sum,largest,amount,y,mobile; // excess becomes the share of each neighbour
        int last;Phys::Erosion::SoilKind kind;
        bool still,mud,fill,natural;
    };
    std::vector<Slope> slopes;
    struct Flight {V old;Hit hit;bool inside;}; // of a parcel in the air, one step
    std::vector<Flight> flights;
    Flux& Transfer(U i){
        if(!(marks[i]&2u)){
            marks[i]|=2u;
            queued[i]=U(pending.size());
            pending.push_back({i});
        }
        return pending[queued[i]];
    }
    std::vector<Wave> waves;
    std::vector<Flux> pending;
    Rect affected;
    U ticks=0;
    double priorFlow=0,priorRemoved=0;
    double Level(U id) const {return double(heights[id])+delta[id];}
    void Push(Wave&);
    void Eject(Wave&,Column&);
    void Report();
    void Wake(U id);
    // Changes to many cells at once, each cell in one lane only. What Change
    // does to the whole goes into a tally per block of cells; blocks have a
    // fixed size, so the sums are the same whatever the number of lanes.
    static constexpr size_t kBlock=2048;
    struct Tally {
        double net=0,lower=0,raised=0,rounded=0,flow=0,removed=0,deposited=0,relayed=0,excavated=0;
        double slipped[Phys::Erosion::kSoilKinds]{};
        float depth=0;U revised=0;
        Rect dirty,affected,unsupported,woken;
        std::vector<U> support,special;
    };
    std::vector<Tally> tallies;
    Rect wide;                         // what the last Blocks touched
    std::vector<U> woken,cells,specials;
    std::vector<unsigned char> touched; // cells to visit next, set from any lane
    std::vector<std::vector<U>> found;
    void Alter(U id,double value,Tally&);
    void Touch(U id,Tally& t){
        reinterpret_cast<std::atomic<unsigned char>&>(touched[id]).store(1,std::memory_order_relaxed);
        t.woken.Touch(id%nx,id/nx);
    }
    template<class F>void Blocks(size_t n,F&& each);
    void Join(Tally&);
    void Gather(Rect,std::vector<U>& out);
    void Change(U id,double value);
    void Relax(const Phys::WaterLoad::Grid&);
    void Deposit(V p,double height);
    bool Standing(U i) const {return !strata.empty()&&(strata[i]&0x80u);}
};
} // namespace CrownCity
