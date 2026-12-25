#pragma once
// AI_NAV_PHYSICS_MIX. The local box of architecture spec 2026-12-19 (P2): sand,
// soil, snow and water as material points in one solver, 24 x 12 x 24 m, on the
// GPU (Res/physics_mix.hlsl). A material is one row of numbers. What has come
// to rest on the ground goes back to where the rest of the world keeps it: soil
// to the ground's own heights, water to the flood (Settled).
#include "PhysicsForceField.h"
#include <cstdint>
#include <d3d12.h>
#include <vector>
#include <wrl/client.h>

struct D3D12PhaseTrace;

namespace Phys {
class GpuMix {
public:
    enum Kind : std::uint32_t { Water, Sand, Soil, Snow, Kinds };
    static constexpr unsigned kX=96,kY=48,kZ=96,kPoints=262144,kPointBytes=112,kColumns=16;
    static constexpr float kCell=.25f,kEach=kCell*kCell*kCell/8;    // m; m^3 of a point
    struct Row {float density,mu,cohesion,viscosity,tensile,packed,pores,settles;};   // t/m^3, -, kPa, kPa s, kPa, share, share, s
    static const Row rows[Kinds];
    struct Land {std::uint64_t heights;float lowerX,lowerZ,pitch,groundY;unsigned nx,nz;
                 std::uint64_t flood=0;unsigned depth=0,u=0,w=0;
                 bool raised=false;};      // the floor of a bridge or a roof: nothing there takes the soil in      // the state of the flood, readable, and its fields; 0: none
    ~GpuMix(){Release();}
    bool Init();
    void Release();
    void Clear();
    bool Ready() const {return root_!=nullptr;}
    bool Live() const {return used_!=0;}
    // The middle of the box, and the ground there.
    void Centre(float x,float floor,float z);
    bool Holds(float x,float z,float margin) const;
    // `cubic` metres of a kind in a ball, thrown at `velocity`; how much of it fitted.
    void Ball(Kind kind,float x,float y,float z,float radius,float cubic,const float velocity[3]);
    // A block that stands on y: half widths and height.
    void Block(Kind kind,float x,float y,float z,float half,float height);
    void Fields(const ForceField* list,unsigned count);
    // Rain that comes down within a radius, m/s of water: the grains on top get wet.
    void Rain(float x,float z,float radius,float pace){rain_[0]=x;rain_[1]=z;rain_[2]=radius;rain_[3]=pace;}
    void Step(ID3D12GraphicsCommandList*,float dt,const Land&,D3D12PhaseTrace* =nullptr);
    struct Rest {float x,z,soil,water;};                    // m^3 that came to rest around a column of the ground
    std::vector<Rest> settled;                              // some frames old; the caller takes them
    D3D12_GPU_VIRTUAL_ADDRESS Points() const {return points_?points_->GetGPUVirtualAddress():0;}
    ID3D12Resource* PointBuffer() const {return points_.Get();}
    unsigned Count() const {return used_;}
    const float* Corner() const {return origin_;}
private:
    using Resource=Microsoft::WRL::ComPtr<ID3D12Resource>;
    struct Order {float x,y,z,radius,vx,vy,vz;std::uint32_t kind;float half,height,spare;std::uint32_t upTo;};
    static_assert(sizeof(Order)==48);
    struct Constants {
        float origin[3],dx,dt,gravity;unsigned most,flags;
        float landLower[2],landPitch,groundY;unsigned landSize[2],fields,serial;
        unsigned first,count;int tally[2];
        unsigned flood[4];float rain[4];
    };
    static_assert(sizeof(Constants)==112);
    enum Kernel {Emit,ClearGrid,Carry,Nodes,Kernels};
    void Collect();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[Kernels];
    Resource points_,grid_[2],settled_,rows_;
    struct Back {Resource buffer;const unsigned* mapped=nullptr;std::uint64_t serial=0;unsigned slot=0;int tally[2]{};float lower[2]{},pitch=3;} back_[4];
    std::vector<Order> orders_;
    std::vector<ForceField> fields_;
    float rain_[4]{};
    float origin_[3]{};
    unsigned used_=0,next_=0,serial_=0,write_=0;
    float idle_=0;
    bool stale_=true;
};
} // namespace Phys
