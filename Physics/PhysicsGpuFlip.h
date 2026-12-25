#pragma once
// AI_NAV_WATER_FLIP. The 3-D particle water near the camera, coupled to
// the shallow-water grid of GpuWater. See Res/physics_flip.hlsl for the
// method and the ledger. On in every test build (DX12_CROWN_FLIP=0 turns it off).
#include "PhysicsForceField.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

struct D3D12PhaseTrace;
namespace Phys {

class GpuFlip {
public:
    // Kept in step with physics_water_fields.hlsli.
    static constexpr unsigned kCapacity=1179648,kHeader=256,kRecord=144,kColumns=12,kSlots=kColumns*kColumns,kRecords=kSlots*kRecord,kParcelBytes=32;
    static constexpr std::uint64_t kBytes=kHeader+kRecords+2ull*kCapacity*kParcelBytes+64*64*(8+32);
    static constexpr unsigned kDraw=60;            // indirect draw arguments in the header
    static constexpr unsigned kCells=96;           // side of the 3-D grid: 8 columns of 25 cm cells or 12 of 37.5 cm
    struct View {
        ID3D12Resource* state=nullptr;             // GpuWater's buffer, unordered access
        std::uint64_t base=0;                      // byte offset of the particle region
        D3D12_GPU_VIRTUAL_ADDRESS ground=0,reference=0; // now, and as built with its paving
        unsigned nx=0,nz=0;
        float pitch=1,originX=0,originZ=0,gravity=9.81f,dt=0;
        unsigned h=0,u=0,w=0,x0=0,z0=0,wx=0,wz=0;  // current fields, active rectangle
    };
    struct Stats {
        unsigned particles=0,exits=0,killed=0,born=0,full=0,wetCells=0,columns=0;
        float lost=0,volume=0,air=0;
        unsigned causes[4]={};                     // wall, rise, jump, fall: columns in range
        float levelKink=0,speedKink=0;             // step across the rim, m and m/s
        float rimDepth=0;
    unsigned aloft=0,landed=0;                 // parcels in flight outside, and come down
    unsigned linger=0,fading=0;                // columns kept past their splash, and on the way back
    float press=0;                             // rim pressure / hydrostatic
    };
    static bool Requested();
    ~GpuFlip(){Release();}
    bool Init();
    void Release();
    bool Ready() const {return grid_!=nullptr;}
    bool Live() const {return Ready()&&on_;}
    struct Camera {
        float x=0,y=0,z=0,lookX=0,lookZ=1;
        float focal=1000;                          // pixels per radian
        float lookY=0;
    };
    // AI_NAV_WATER_BODY. A solid that moves in the water, for this frame. The
    // solver gives the water its speed; the body gets nothing back yet.
    struct Body {
        float x=0,y=0,z=0;unsigned kind=0;         // 0 ellipsoid, 1 round box, 2 hull (deck at `edge` above the centre)
        float halfX=1,halfY=1,halfZ=1,edge=0;
        float turn[4]={0,0,0,1};                   // quaternion
        float vx=0,vy=0,vz=0,grip=1;               // how well water wets it
        float spin[3]={},swell=0;                  // and the speed at which it grows
    };
    static constexpr unsigned kBodies=8;           // blasts included; kind 3 is on its way and touches nothing
    // An explosion under water: gas that grows to `radius` within `seconds`,
    // fast at first, and leaves a cavity that the water fills again.
    // AI_NAV_CROWN_FIELDS. On every parcel, until the next call.
    static constexpr unsigned kFields=4;
    void Fields(const ForceField* list,unsigned count){
        fieldCount_=0;
        for(unsigned k=0;k<count&&fieldCount_<kFields;++k)fields_[fieldCount_++]=list[k];
    }
    // AI_NAV_WATER_BLOB. Water that begins in the air: `cubic` metres of it
    // between `inner` and `radius` around a point, all with one velocity and
    // `inward` m/s towards the middle. It flies by itself from there on (Move).
    // Take removes what flies within a radius; the caller has its litres then.
    static constexpr unsigned kBlobs=4;
    struct Blob {float x=0,y=0,z=0,radius=1;float vx=0,vy=0,vz=0;unsigned count=0;float inner=0,inward=0;unsigned salt=0,spare=0;};
    float Parcel() const {const float dx=3.f/float(perColumn_);return dx*dx*dx/8;}
    float Pour(float x,float y,float z,float radius,float inner,float cubic,float vx,float vy,float vz,float inward){
        const unsigned n=unsigned(cubic/Parcel()+.5f);
        if(blobCount_==kBlobs||!n||n>kCapacity/3)return 0;
        blobs_[blobCount_++]={x,y,z,radius,vx,vy,vz,n,inner,inward,++salt_,0};
        return float(n)*Parcel();
    }
    bool Take(float x,float y,float z,float radius){
        if(takeCount_==kBlobs)return false;
        const float t[4]={x,y,z,radius};
        std::copy_n(t,4,takes_[takeCount_++]);
        return true;
    }
    void Blast(float x,float y,float z,float radius,float seconds){
        if(blastCount_==kBlasts){std::move(blasts_+1,blasts_+kBlasts,blasts_);--blastCount_;}
        blasts_[blastCount_++]={x,y,z,radius,std::max(.02f,seconds),0};
    }
    // AI_NAV_WATER_JET. What fell in left a cavity, and where its walls meet the
    // water shoots up. They meet in a point, which cells of a quarter to half a
    // metre blur, so the solver alone sent up a thread. What it lacks is given as
    // a push on the parcels that are there; no water is added.
    //   when   2.8 sqrt(R/g) after the entry: 2.2 for a cavity to close, and
    //          what the walls take to fill it (seen in the particles);
    //   speed  that of a rise to .6 of the height it fell from, U^2/2g (Li & Li
    //          2024: rho/(rho+.5) of it, for a body about as heavy as water);
    //   water  .45 of what it displaced, through .95 of its radius, ever slower.
    // In shallow water there is no such cavity: Move takes less by the depth.
    void Cavity(float x,float y,float z,float radius,float speed,float gravity){
        const float rise=.775f*speed,wait=2.8f*std::sqrt(radius/std::max(.1f,gravity));
        const Hollow add{x,y,z,radius,rise,-wait,std::clamp(4.f*radius/std::max(1.f,rise),.3f,2.f)};
        Hollow* to=nullptr;
        for(unsigned k=0;k<hollowCount_;++k){
            Hollow& h=hollows_[k];
            const float dx=h.x-x,dz=h.z-z,near2=(h.radius+radius)*(h.radius+radius);
            if(dx*dx+dz*dz<near2){if(h.radius*h.rise>radius*rise)return;to=&h;break;}
        }
        if(!to){
            if(hollowCount_==kHollows){std::move(hollows_+1,hollows_+kHollows,hollows_);--hollowCount_;}
            to=&hollows_[hollowCount_++];
        }
        *to=add;
    }
    // The same list for the waves around them, as of the last Begin.
    D3D12_GPU_VIRTUAL_ADDRESS Solids() const {return solids_->GetGPUVirtualAddress()+solidSlice_*kSolidBytes;}
    bool Moving() const {
        if(blastCount_)return true;
        for(unsigned k=0;k<bodyCount_;++k){const Body& b=bodies_[k];if(b.kind!=3&&b.vx*b.vx+b.vy*b.vy+b.vz*b.vz>.01f)return true;}
        return false;
    }
    void SetBodies(const Body* first,unsigned count){
        bodyCount_=std::min(count,kBodies);
        std::copy_n(first,bodyCount_,bodies_);
        bodyAge_=0;
    }
    // AI_NAV_WATER_BORDER. The window goes where the shallow water is wrong,
    // as last reported by Scout and Spread, not where the camera points.
    // `height(x,z)` samples the terrain on the CPU, `level(x,z)` the water
    // over it (below the terrain where it is dry).
    template<class H,class L> void Place(bool on,const Camera& eye,float pitch,float originX,float originZ,H height,L level){
        on_=on&&Ready();
        if(!on_)return;
        eye_=eye;
        const float run=std::max(.001f,std::hypot(eye.lookX,eye.lookZ)),ahead=48/run;
        scoutX_=int(std::floor((eye.x+eye.lookX*ahead-originX)/pitch+.5f))-32;
        scoutZ_=int(std::floor((eye.z+eye.lookZ*ahead-originZ)/pitch+.5f))-32;
        // What flies needs the lists of a window, wherever that is.
        if(!placed_&&!refrain_&&blobCount_){
            ox_=int(std::floor((blobs_[0].x-originX)/pitch+.5f))-int(Side())/2;
            oz_=int(std::floor((blobs_[0].z-originZ)/pitch+.5f))-int(Side())/2;
            placed_=moved_=true;restart_=true;floored_=yield_=hurry_=false;quiet_=0;
        }
        const bool open=Aim();
        if(!open)return;
        const int side=int(Side());
        if(bodyCount_&&!yield_){
            // Keep the first body that moves in the middle: one column at a
            // time, so that the water behind it goes back in small pieces.
            for(unsigned k=0;k<bodyCount_;++k){
                const Body& b=bodies_[k];
                if(b.kind==3)continue;
                const float slack=side<=4?.75f:1.f;
                // Ahead of it only what it needs: its own length, half a second
                // and one column. The rest of the window lies behind, where
                // the water is still moving and lives until it is calm.
                const float speed=std::hypot(b.vx,b.vz),front=std::max(b.halfX,b.halfZ)+.5f*speed+pitch,
                            back=(front-.5f*pitch*float(side))*std::clamp(speed-.5f,0.f,1.f)/std::max(.1f,speed);
                const auto off=[&](float x,float v,float origin,int at){
                    return (x+back*v-origin)/pitch-.5f*float(side-1)-float(at);};
                const float cx=off(b.x,b.vx,originX,ox_),cz=off(b.z,b.vz,originZ,oz_);
                if(std::abs(cx)>float(side)||std::abs(cz)>float(side))continue;
                if(std::abs(cx)>slack){ox_+=cx>0?1:-1;moved_=true;}
                if(std::abs(cz)>slack){oz_+=cz>0?1:-1;moved_=true;}
                break;
            }
        }
        float low=1.e9f;
        for(int j=0;j<side;++j)for(int i=0;i<side;++i)
            low=std::min(low,height(originX+pitch*float(ox_+i),originZ+pitch*float(oz_+j)));
        if(!floored_){
            // AI_NAV_WATER_DEEP. How deep the particles go, once per window: 3.2 m,
            // less for a small body. A dam or a bank needs its whole depth.
            floored_=true;floorY_=-1.e6f;
            float down=perColumn_<fine_?0.f:3.2f,asked=0;
            for(unsigned k=0;k<bodyCount_;++k){
                const Body& b=bodies_[k];
                bool here=false;
                for(int t=0;t<6&&!here;++t){
                    const float cx=(b.x+.1f*t*b.vx-originX)/pitch-float(ox_),cz=(b.z+.1f*t*b.vz-originZ)/pitch-float(oz_);
                    here=cx>=0&&cz>=0&&cx<=float(side)&&cz<=float(side);
                }
                if(!here)continue;
                const float tall=std::max(b.halfX,std::max(b.halfY,b.halfZ));
                asked=std::max(asked,std::clamp(2.8f*tall,1.6f,perColumn_<fine_?4.8f:3.2f));
            }
            if(asked>0)down=asked;
            double sum=0;unsigned n=0;
            for(int j=0;j<side;++j)for(int i=0;i<side;++i){
                const float x=originX+pitch*float(ox_+i),z=originZ+pitch*float(oz_+j),y=level(x,z);
                if(y>height(x,z)+.05f){sum+=y;++n;}
            }
            if(down>0&&n)floorY_=float(sum/n)-down;
        }
        low=std::max(low,floorY_);
        const float dx=pitch/float(perColumn_),base=std::floor(low/dx-1.5f)*dx;
        if(base!=baseY_){baseY_=base;moved_=true;}
    }
    // Water that is about to freeze, or lies under ice, is the shallow sheet's:
    // the window gives its columns back and none opens (AI_NAV_CROWN_ELEMENTS).
    void Refrain(bool on){refrain_=on;}
    bool Placed() const {return placed_;}
    float MiddleX(float pitch,float origin) const {return origin+pitch*(float(ox_)+.5f*float(Side()));}
    float MiddleZ(float pitch,float origin) const {return origin+pitch*(float(oz_)+.5f*float(Side()));}
    void Restart(){restart_=true;placed_=yield_=hurry_=false;best_=0;carry_=0;}
    // Around one shallow-water substep. Each call leaves its own root
    // signature on the list.
    void Begin(ID3D12GraphicsCommandList*,const View&);  // before Faces
    void Seal(ID3D12GraphicsCommandList*,const View&);   // after Faces
    void Run(ID3D12GraphicsCommandList*,const View&,D3D12PhaseTrace*); // after Depth
    void Capture(ID3D12GraphicsCommandList*,const View&);  // once per frame
    const Stats& Latest() const {return stats_;}
    // Mean velocity of the lowest third of a column's parcels and of the rest,
    // from the last report. False outside the window. Needs DX12_CROWN_WATER_LINE.
    bool Layers(int x,int z,unsigned nx,float low[2],float high[2]) const;
private:
    enum Kernel:unsigned {KSelect,KSeal,KExchange,KClear,KMove,KSpawn,KTypes,KFaces,KRelax,KProject,KBlend,KPool,KCommit,KScout,KSpread,KPour,KernelCount};
    void Bind(ID3D12GraphicsCommandList*,const View&);
    void Fetch(ID3D12GraphicsCommandList*,const View&);
    void Wait(ID3D12GraphicsCommandList*,ID3D12Resource*,ID3D12Resource* second=nullptr);
    void Collect();
    bool Aim();
public:
    unsigned Side() const {return std::min(kColumns,kCells/perColumn_);}
private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> dispatch_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[KernelCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> grid_,args_,solids_;
    static constexpr unsigned kSolidRing=256,kSolidBytes=1280; // one slice per substep
    unsigned char* solidBytes_=nullptr;
    unsigned solidSlice_=0;
    ForceField fields_[kFields]{};
    unsigned fieldCount_=0;
    Blob blobs_[kBlobs]{};
    float takes_[kBlobs][4]{};
    unsigned blobCount_=0,takeCount_=0,salt_=0,pouring_=0;   // pouring_: parcels of this substep
    Body bodies_[kBodies]{};
    unsigned bodyCount_=0;
    float bodyAge_=0;                              // seconds since SetBodies
    static constexpr unsigned kHollows=2;
    struct Hollow {float x=0,y=0,z=0,radius=0,rise=0,age=0,lasts=0;} hollows_[kHollows];
    unsigned hollowCount_=0;
    struct Gas {float x,y,z,radius,seconds,age;};
    static constexpr unsigned kBlasts=4;
    Gas blasts_[kBlasts]{};
    unsigned blastCount_=0;
    struct Readback {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        void* mapped=nullptr;
        unsigned long long serial=0;
        int slot=-1;
    } readback_[3];
    Stats stats_{};
    unsigned next_=0,ping_=0,serial_=0,perColumn_=12,fine_=12,wide_=8,close_=24,reports_=0;
    int ox_=0,oz_=0,scoutX_=0,scoutZ_=0;
    bool refrain_=false;
    // From the last readback: best window and score, score of the current one.
    int bestX_=0,bestZ_=0,seenX_=0,seenZ_=0;
    bool bestWide_=false,bestClose_=false;         // that window is for a bank, or for a small solid
    unsigned records_[kRecords/4]={};
    unsigned best_=0,held_=0,quiet_=0,settled_=0,urgent_=0,age_=0,flying_=0;
    float peak_=0;                                 // what the window has shown lately
    bool fresh_=false;
    Camera eye_{};
    float baseY_=0,parcel_=0,floorY_=-1.e6f;
    bool floored_=false;
    bool on_=false,placed_=false,moved_=true,restart_=true;
    bool yield_=false;                             // give the columns back, then move
    bool hurry_=false;                             // and quickly: something far bigger waits
    float carry_=0;                                // cells of another size: new parcels for one old one in the air
};

} // namespace Phys
