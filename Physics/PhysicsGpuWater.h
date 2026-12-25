#pragma once
// AI_NAV_PHYSICS_WATER (GPU). The shallow-water solver of PhysicsWater.h on
// the GPU (Res/physics_water.hlsl), on the terrain lattice: the ground
// heights are read straight from the renderer's live height buffer, and the
// standing structures of the fracture world are rastered into the bed
// (Footprint). Only the active rectangle around the water is stepped. A
// 4x4-block summary comes back to the CPU a few frames late for drag,
// flood loads, the HUD and the active rectangle itself.
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "PhysicsWaterLoad.h"
#include "PhysicsSeepage.h"
#include "PhysicsGpuFlip.h"
#include "PhysicsGpuSwell.h"
#include "PhysicsGpuNappe.h"

struct D3D12PhaseTrace;
namespace Phys {

class GpuWater {
public:
    struct Window { unsigned x=0,z=0,w=0,h=0; };
    struct Block {
        float depth, u, w, maxDepth;   // mean total depth, mean wet velocity, max visible depth
        float wet, upper, sediment, surface; // wet area, upper volume, fines and lower free surface
        float peakDepth, peakU, peakW;
        union {float fading;float peakY;}; // fading in summaries, velocity Z in section records
        unsigned wetMask, packedPeak; // wet bits per layer, 4-bit index + signed 14-bit upper velocity pair
        unsigned PeakCell() const {return packedPeak&15u;}
        float UpperU() const {return (int((packedPeak>>4)&16383u)-8192)*(1.f/64);}
        float UpperW() const {return (int(packedPeak>>18)-8192)*(1.f/64);}
        float upperY, upperDepth;
    };
    // Test-build passive dye. An off session owns no readback work.
    struct Trace {
        double injected=0,drained=0,released=0,returned=0,low=0,high=0,air=0,spray=0;
        float age=0;
        unsigned steps=0;
        double Residual() const {return injected-drained-low-high-air-spray;}
    };
    struct Observed {unsigned id,kind;float x,y,z,volume;};
    void Observe(const Observed& node){observations_.push_back(node);}
    bool WantsNodes()const{return record_&&layout_.station&&labTick_!=frame_&&labTick_%3==1;}
    void Watch(float x,float z);
    struct TraceLayout {
        unsigned version=0,station=0,startTick=0,tagStep=0;
        float centreX=0,centreZ=0,points[12]{};
    };
    struct Gauge {
        float ground,stage,h,u,w,upper,topH,topU,topW,tag,topTag,silt,topSilt,impact,topImpact,reserve;
    };
    const Gauge& GaugeAt(unsigned k)const{return gauges_[k];}
    double Sediment()const{return sediment_;}
    bool Label(float x,float z,float radius,bool record,const TraceLayout* layout=nullptr);
    // With a volume the depth is a level above datum, and only what lies below
    // it is filled (test build shaders). The caller has measured the volume.
    bool Reservoir(float x,float z,unsigned columns,unsigned rows,float depth,double volume=0);
    void StopTrace();
    bool NearestWet(float& x,float& z,float& y,float& vx,float& vz,float radius) const;
    const Trace& Dye() const {return trace_;}
    bool Tracing() const {return tracing_;}
    D3D12_GPU_VIRTUAL_ADDRESS LabAddress() const;
    struct Settings {
        float gravity = 9.81f;
        float manning = 0.025f;   // paved city streets (Chow 1959)
        float dryDepth = 1e-5f;
        float drain = 0.004f;     // m/s: gutters, cellars and soakage
        float maxStep = 1.f / 90.f;
    };
    ~GpuWater();
    bool Init(unsigned nx, unsigned nz, float pitch, float originX, float originZ, const Settings& s = {});
    void Release();
    // Summon `volume` m^3 over `seconds` as a smooth mound of `radius` at (x, z).
    void Pour(float x, float z, float radius, float volume, float seconds);
    // A short momentum pulse on existing water. Entry has an area-derived
    // radius, an orb has a pressure radius. Neither adds water.
    void Strike(float x,float y,float z,float radius,float speed,float vx,float vz,bool orb,bool upper);
    void Fields(const ForceField* list,unsigned count){flip_.Fields(list,count);}
    // AI_NAV_WATER_BLOB: water that begins in the air (GpuFlip::Pour), and what
    // is taken out of it again. Wake: water will come down around there.
    bool Airborne() const {return Ready()&&flip_.Live();}
    float Blob(const float at[3],float radius,float inner,float cubic,const float velocity[3],float inward);   // m^3 that it took
    bool Take(const float at[3],float radius,float cubic);
    void Wake(float x,float z,float radius);
    void SetOpenings(const std::vector<WaterLoad::Aperture>& openings,
                     const std::vector<WaterLoad::Screen>& screens);
    void Clear();   // the next Step empties the grid
    // Record this frame's steps on the main DIRECT list. `ground`: the live
    // terrain heights (float per lattice point, world Y), readable.
    bool Step(ID3D12GraphicsCommandList* cmd, D3D12_GPU_VIRTUAL_ADDRESS ground,
              D3D12_GPU_VIRTUAL_ADDRESS reference, float dt, D3D12PhaseTrace* timing=nullptr);
    // Raster the standing fracture cells into the bed. The caller makes the
    // three buffers readable (non-pixel shader resource).
    bool Footprint(ID3D12GraphicsCommandList* cmd, D3D12_GPU_VIRTUAL_ADDRESS ground, D3D12_GPU_VIRTUAL_ADDRESS tiles,
                   D3D12_GPU_VIRTUAL_ADDRESS cellTiles, D3D12_GPU_VIRTUAL_ADDRESS owners, unsigned cells);
    bool Active() const { return active_; }
    bool HasSurfaceTrace() const { return active_||surfaceSeconds_<traceUntil_; }
    float SurfaceSeconds() const { return float(surfaceSeconds_); }
    bool Ready() const { return state_ != nullptr; }
    // For the surface pass: the state buffer (fields of nx*nz floats) and
    // the fields that hold the current depth and face velocities.
    D3D12_GPU_VIRTUAL_ADDRESS State() const;
    ID3D12Resource* DrawBuffer() const {return state_.Get();}
    UINT64 DropletArguments() const;
    UINT64 FallArguments() const;
    Window DrawWindow() const {return drawn_;}
    // AI_NAV_WATER_NEAR_WAVES: the 5 cm ripple grid follows this point.
    void SetNearField(bool on,float x,float z){nearOn_=on&&!swell_.Ready();nearX_=x;nearZ_=z;}
    // AI_NAV_WATER_DRIP: one parcel landing on the near grid in the next Step.
    void SetSalt(bool sea){swell_.SetSalt(sea);}
    bool Lathers() const {return swell_.Live();}   // lumps of froth to draw
    ID3D12Resource* SwellPicture() const {return swell_.Picture();}
    void Drip(float x,float z,float cubicMetres,float down){drip_[0]=x;drip_[1]=z;drip_[2]=cubicMetres;drip_[3]=down;swell_.Drip(x,z,cubicMetres,down);}
    // AI_NAV_WATER_SOAK: what the banks take from the flood and give to it, in
    // the next Step. (x, z): first column of the window that shows them.
    void Exchange(const std::vector<Seepage::Trade>& trades,unsigned x,unsigned z);
    // AI_NAV_WATER_FLIP: the particle window finds its own place in view.
    template<class H,class L> void SetParticles(bool on,const GpuFlip::Camera& eye,H height,L level){
        flip_.Place(on,eye,pitch_,originX_,originZ_,height,level);
        swell_.Place(eye,height,level);
        nappe_.Place(eye,pitch_,originX_,originZ_);
    }
    // AI_NAV_WATER_BODY: the solids that move in the water, once per frame.
    void SetBodies(const GpuFlip::Body* first,unsigned count){flip_.SetBodies(first,count);}
    // AI_NAV_CROWN_ELEMENTS: no particles where it freezes (Freezing(x, z, reach)).
    template<class E> void Refrain(const E& cold){flip_.Refrain(flip_.Placed()&&cold.Freezing(flip_.MiddleX(pitch_,originX_),flip_.MiddleZ(pitch_,originZ_),.75f*pitch_*float(flip_.Side())));}
    float OriginX() const {return originX_;}
    float OriginZ() const {return originZ_;}
    const GpuFlip& Particles() const {return flip_;}
    UINT64 ParticleArguments() const {return flipBase_+GpuFlip::kDraw;}
    // AI_NAV_WATER_BRINK: streams over an edge near the view, as parcels.
    bool BrinkMoved() const {return nappe_.Moved();}   // Footprint has to look at the stones again
    bool Brinks() const {return nappe_.Live();}
    UINT64 BrinkArguments() const {return nappeBase_+GpuNappe::kDraw;}
    UINT64 DrapeArguments() const {return nappeBase_+GpuNappe::kBytes+16;} // AI_NAV_WATER_DRAPE
    UINT64 FootArguments() const {return nappeBase_+GpuNappe::kBytes+48;} // AI_NAV_WATER_FOOT
    UINT64 CrestArguments() const {return nappeBase_+GpuNappe::kBytes+GpuNappe::kDrapeBytes+12ull*nx_*nz_;} // AI_NAV_WATER_CREST
    UINT64 LoftArguments() const {return CrestArguments()+GpuNappe::kCrestBytes;} // AI_NAV_WATER_DROPS: of the solver, then of the puffs
    UINT64 FlyArguments() const {return LoftArguments()+GpuNappe::kLoftBytes;} // AI_NAV_WATER_FLYING: drops of the puffs, then mist of the crests
    UINT64 DrapeMeshArguments() const {return FlyArguments()+48;} // AI_NAV_WATER_DRAPE_MESH
    UINT64 GrainArguments() const {return nappeBase_+GpuNappe::kBytes+32;} // AI_NAV_WATER_GRAIN
    Window BlockWindow() const {return blocksRead_;}
    // What was traded (Exchange) before the flood's turn N shows in BedFlow once
    // Looked() has gone past it: it is some frames behind.
    unsigned Turn() const {return turn_;}
    unsigned Looked() const {return looked_;}
    WaterLoad::Grid BedFlow() const {
        return {bedFlow_.empty()?nullptr:bedFlow_.data(),blocksRead_.x,blocksRead_.z,blocksRead_.w,blocksRead_.h};
    }
    void FixedSampling(bool on){fixedSampling_=on;}
    void LabTick(unsigned tick){labTick_=tick;}
    // An enclosed tank has neither a perimeter sink nor city drainage.
    void SetBasin(bool closed,unsigned samplePeriod=0){
        closedBasin_=closed;
        samplePeriod_=samplePeriod<=nx_?samplePeriod:0;
    }
    // Around the surface pass: the state is a shader resource in between.
    void BeginRead(ID3D12GraphicsCommandList*);
    void EndRead(ID3D12GraphicsCommandList*);
    unsigned DepthField() const { return h_; }
    unsigned UField() const { return u_; }
    unsigned WField() const { return w_; }
    static constexpr unsigned BlockLo = 9, Sills = 10;
    // The latest completed summary (empty before the first one).
    const std::vector<Block>& Summary() const { return summary_; }
    unsigned Columns() const { return nx_; }
    unsigned SummaryNx() const { return (nx_ + 3) / 4; }
    unsigned SummaryNz() const { return (nz_ + 3) / 4; }
    bool Sample(float x, float y, float z, Block& out, bool* upper = nullptr) const;   // wet layer under a world point
    double Volume() const { return volume_+(flip_.Live()?flip_.Latest().air:0.f); } // m^3 in the latest summary
    double Poured() const { return poured_; }
    float WetArea() const { return wetArea_; }          // m^2 in the latest summary
    unsigned Steps() const { return steps_; }

private:
    struct Constants {
        unsigned nx, nz, x0, z0, wx, wz, flags, pours;
        float pitch, dt, gravity, manning2, dry, drain, originX, originZ;
        unsigned hIn, hOut, uIn, uOut, wIn, wOut, summaryStride, cells;
        float tracer[4],region[4],gauges[12];
        unsigned openingCount,openingMask;
    };
    struct PourGpu { float x, z, radius, rate; };
    struct PourCpu { float x, z, radius, rate; double seconds; };
    struct Readback {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        void* mapped = nullptr;
        unsigned long long serial = 0;
        int slot = -1;
        unsigned turn = 0;
        unsigned steps = 0, sample = 0; // solver substeps and capture clock respectively
        Window area{};
        Microsoft::WRL::ComPtr<ID3D12Resource> probes;
        void* samples=nullptr;
        std::vector<Observed> nodes;
        unsigned epoch=0;
        float age=0;
    };
    bool Pipelines(ID3D12Device*);
    void SortStrikes(std::vector<PourGpu>& list,const Constants& c,unsigned first);
    std::vector<unsigned> strikeTiles_,strikeOrder_;
    void Dispatch(ID3D12GraphicsCommandList*, unsigned pso, Constants&, unsigned gx, unsigned gy);
    void Barrier(ID3D12GraphicsCommandList*);
    void Collect();
    void CaptureDye(ID3D12GraphicsCommandList*,Readback&);
    void ReadDye(const Readback&);
    bool OpenRecord();
    Microsoft::WRL::ComPtr<ID3D12Resource> lab_;
    Trace trace_{};
    TraceLayout layout_{};
    std::vector<Observed> observations_;
    Gauge gauges_[6]{};
    Window reservoir_{};
    float fillDepth_=0;
    bool fillLevel_=false;
    double sediment_=0;
    unsigned epoch_=0, lastHit_=0,recordCount_=0;
    bool tracing_=false,pulse_=false;
    float tracer_[4]{};
    std::FILE* record_=nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
public:
    static constexpr unsigned kKernels = 21;
private:
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[kKernels];
    Microsoft::WRL::ComPtr<ID3D12Resource> state_, blocks_;
    GpuFlip flip_;
    GpuSwell swell_;
    GpuNappe nappe_;
    UINT64 nappeBase_=0;                      // byte offset of its region
    UINT64 flipBase_=0;
    Readback readback_[3];
    unsigned next_ = 0;
    Window drawn_{},blocksRead_{};
    Settings settings_{};
    unsigned nx_ = 0, nz_ = 0;
    bool nearOn_=false,nearLive_=false;
    float nearX_=0,nearZ_=0;
    int nearOx_=0,nearOz_=0;
    float drip_[4]{};
    std::vector<Seepage::Trade> trades_;
    unsigned soakX_=0,soakZ_=0;
    float pitch_ = 1, originX_ = 0, originZ_ = 0;
    unsigned h_ = 0, u_ = 2, w_ = 4;
    bool active_ = false, clear_ = true, footprint_ = false;
    int rx0_ = 0, rz0_ = 0, rx1_ = 0, rz1_ = 0;   // active rectangle, cells, inclusive-exclusive
    std::vector<PourCpu> pours_;
    struct Pulse { PourGpu footprint, motion; float age, duration, observeUntil; };
    std::vector<Pulse> pulses_;
    std::vector<PourGpu> openings_,screens_,pairedScreens_;
    unsigned openingMask_=0;
    std::vector<Block> summary_;
    std::vector<std::uint32_t> bedFlow_;
    bool fixedSampling_=false,closedBasin_=false;
    unsigned samplePeriod_=0;
    double volume_ = 0, poured_ = 0;
    float wetArea_ = 0;
    unsigned steps_ = 0, frame_ = 0, lastPourStep_ = 0;
    unsigned turn_ = 0, looked_ = 0;
    unsigned labTick_=0;
    double surfaceSeconds_=0.,traceUntil_=0.;
    bool tagPending_=false;
    std::uint64_t launched_=0,landed_=0;
    unsigned prevLaunched_=0,prevLanded_=0;
    // High-water marks of completed summaries, reset with the world.
    unsigned sampledFalls_=0,sampledDrops_=0;
    unsigned rejectedAmbient_=0,rejectedContact_=0;
    float carry_ = 0;
};

} // namespace Phys
