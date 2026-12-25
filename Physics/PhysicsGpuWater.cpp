// AI_NAV_PHYSICS_WATER (GPU). See PhysicsGpuWater.h and Res/physics_water.hlsl.
#include "PhysicsGpuWater.h"
#include "PhysicsWaterPools.h"

#include "../Direct3D12.h"
#include "../D3D12ComputeBufferUtils.h"
#include "../UploadManager.h"
#include "../CrownWaterPrograms.h"
#include "../D3D12PhaseTrace.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "../RuntimeEnvironment.h"
#include "../CrownTestBuild.h"
#include <cwchar>

namespace Phys {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto owned = GpuResourceOwnerKind::FeatureOwned;
constexpr unsigned kFields=WaterPools::WATER_FIELDS;
constexpr unsigned kWavePages=WaterPools::wavePages,kWaveCells=64;
// Owners (two pings), four 64-sample layers, and one 16-byte link record
// per page (CROWN_WAVE_LINKS, AI_NAV_WATER_WAVE_LINKS).
// AI_NAV_WATER_NEAR_WAVES: then the 512虏 near ripple grid (header, two
// pings of packed height/velocity, one impulse word per cell).
constexpr unsigned kNearSide=512;
constexpr float kNearPitch=.05f;
// AI_NAV_WATER_SOAK: a header and two words per column of the soak window,
// behind the particles (soakBase in physics_water_fields.hlsli).
constexpr unsigned kSoakBytes=16+8*Seepage::kWindow*Seepage::kWindow;
constexpr unsigned kRainBytes=64*64*32; // flipRain in physics_water_fields.hlsli
constexpr unsigned kWaveBytes=16+kWavePages*(8+16*kWaveCells+16)+32+kNearSide*kNearSide*12;
struct ReadSection {
    float x=0,z=0;
    bool active=false;
    ReadSection(){
        if(GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)>0)
            active=std::swscanf(GetEnvironmentPath(L"DX12_CROWN_BENCH_SECTION").c_str(),L"%f,%f",&x,&z)==2;
    }
};
const ReadSection& Section(){static const ReadSection s;return s;}
// One 32-bit return count per layer. A concentrated landing must never
// carry litres across the deck just because the pool exceeds 64k.
constexpr unsigned kMaxPours=64,kDrops=WaterPools::dropsMax;
constexpr unsigned kFalls=WaterPools::fallsMax;
constexpr unsigned kBins=WaterPools::binCount,kCohorts=WaterPools::cohortCount;
static_assert(kCohorts<=kBins && !(kBins&(kBins-1)) && !(kCohorts&(kCohorts-1)));
constexpr unsigned kBinBytes=4*(kBins+kFalls+kCohorts+4); // heads, links, source indices and counters
struct FallHeader {
    D3D12_DRAW_ARGUMENTS args;
    unsigned flying,departed,arrived,deferred;
    unsigned xmin,zmin,xmax,zmax;
    unsigned emitted,landed,maxDropCm,maxAgeMs;
};
static_assert(sizeof(FallHeader)==64);
constexpr unsigned kFallBytes=sizeof(FallHeader)+kFalls*64;
struct DropHeader {
    // Summary only. The indirect draw header itself keeps both offsets zero.
    unsigned vertices,drawCount,rejectedAmbient,rejectedContact;
    unsigned airborne,foam,spawned,returned;
    unsigned xmin,zmin,xmax,zmax;
};
static_assert(sizeof(DropHeader)==48&&sizeof(GpuWater::Block)==64);
struct FlightStats {unsigned interactions,batches,bursts,shed;};
static_assert(sizeof(FlightStats)+sizeof(DropHeader)==sizeof(GpuWater::Block));
constexpr unsigned kPoolBytes=sizeof(DropHeader)+kDrops*32;
constexpr auto readState=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|
                         D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
enum Kernel : unsigned { KFaces,KLimit,KDepth,KSummary,KClearBlocks,KFootprint,KReset,KCloseSeams,KSource,
                         KReconstruct,KBeginDrops,KMoveDrops,KMoveFalls,KBinFalls,KClearDye,KReservoir,KSpread,KScreens,
                         KNearScroll,KNearWaves,KSoak,KernelCount };
static_assert(std::size(CrownWaterPrograms::kernels) == KSoak && KSoak + 1 == KernelCount && KernelCount == GpuWater::kKernels);
void Retire(ComPtr<ID3D12Resource>& r, const char* tag) {
    if (!r) return;
    UnregisterGpuResource(r.Get());
    ReleaseD3D12ObjectAfterGpuIdle(r.Detach(), tag);
}
D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{};
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    return x;
}
unsigned CeilDiv(unsigned a, unsigned b) { return (a + b - 1) / b; }
} // namespace

#include "PhysicsWaterLab.inl"

GpuWater::~GpuWater() { Release(); }

void GpuWater::Release() {
    StopTrace();
    Retire(lab_, "Water.Lab");
    for (auto& r : readback_) {
        if (r.mapped) r.buffer->Unmap(0, nullptr);
        r.mapped = nullptr;
        Retire(r.buffer, "Water.Readback");
        if(r.samples)r.probes->Unmap(0,nullptr);
        r.samples=nullptr;r.epoch=0;
        Retire(r.probes,"Water.Probes");
    }
    Retire(state_, "Water.State");
    Retire(blocks_, "Water.Summary");
    flip_.Release();
    swell_.Release();
    nappe_.Release();
    for (auto& p : pso_) p.Reset();
    root_.Reset();
    active_ = false;
}

#include "PhysicsGpuSwell.inl"
#include "PhysicsGpuNappe.inl"

bool GpuWater::Pipelines(ID3D12Device* device) {
    D3D12_ROOT_PARAMETER p[10]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    static_assert(sizeof(Constants)/4+2*9<=64,"water root signature budget");
    p[0].Constants = {0, 0, sizeof(Constants) / 4};
    const D3D12_ROOT_PARAMETER_TYPE types[] = {D3D12_ROOT_PARAMETER_TYPE_SRV, D3D12_ROOT_PARAMETER_TYPE_SRV,
                                               D3D12_ROOT_PARAMETER_TYPE_UAV, D3D12_ROOT_PARAMETER_TYPE_UAV,
                                               D3D12_ROOT_PARAMETER_TYPE_SRV, D3D12_ROOT_PARAMETER_TYPE_SRV,
                                               D3D12_ROOT_PARAMETER_TYPE_SRV, D3D12_ROOT_PARAMETER_TYPE_SRV};
    const unsigned registers[] = {0, 1, 0, 1, 2, 3, 4, 5};
    for (unsigned i = 0; i < 8; ++i) {
        p[i + 1].ParameterType = types[i];
        p[i + 1].Descriptor = {registers[i], 0};
    }
    p[9].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    p[9].Descriptor={2,0};
    D3D12_ROOT_SIGNATURE_DESC desc{10, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> bytes, errors;
    if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors)) ||
        FAILED(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root_))))
        return false;
    for (unsigned k = 0; k < KernelCount; ++k) {
        ComPtr<ID3DBlob> code, messages;
        static const bool lively=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_WAVE_LIVELY",true);
        static const bool pure=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_PURE_WATER",false);
        const bool spread=k==KSpread;
        if(k==KSoak&&!GpuFlip::Requested())continue; // test build only
        const auto program=k==KSoak?CrownWaterPrograms::SharedSolver(CrownWaterPrograms::soakKernel)
                          :(k==KBeginDrops||k==KBinFalls)&&GpuFlip::Requested()?CrownWaterPrograms::SharedSolver(CrownWaterPrograms::kernels[k])
                          :(k==KDepth||k==KMoveDrops||k==KMoveFalls)&&GpuFlip::Requested()?
                               (pure?CrownWaterPrograms::PureSolver(CrownWaterPrograms::kernels[k]):CrownWaterPrograms::SharedSolver(CrownWaterPrograms::kernels[k]))
                          :lively&&(spread||k==KFaces)?CrownWaterPrograms::LivelySolver(CrownWaterPrograms::kernels[k])
                                          :CrownWaterPrograms::Solver(CrownWaterPrograms::kernels[k]);
        if(lively&&spread)std::puts("[Water] lively ripples (test build)");
        if(pure&&k==KDepth)std::puts("[Water] pure: depth field and particles only (test build)");
        const HRESULT hr = program.Load(code,messages);
        if (FAILED(hr)) {
            std::printf("[Water] %s: %s\n", program.entry, messages ? static_cast<const char*>(messages->GetBufferPointer()) : "compile failed");
            return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature = root_.Get();
        ps.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        if (FAILED(device->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pso_[k])))) return false;
    }
    return true;
}

bool GpuWater::Init(unsigned nx, unsigned nz, float pitch, float originX, float originZ, const Settings& s) {
    Release();
    auto* device = GetDirect3DDevice();
    if (!device || nx < 8 || nz < 8 || nx > 4096 || nz > 4096 || !(pitch > 0) || !Pipelines(device)) return false;
    nx_ = nx; nz_ = nz; pitch_ = pitch; originX_ = originX; originZ_ = originZ; settings_ = s;
    flipBase_=(UINT64(kFields)*nx*nz+kMaxPours)*4+2*(kPoolBytes+kFallBytes)+kBinBytes+kWaveBytes;
    const bool particles=GpuFlip::Requested()&&flip_.Init();
    if(particles&&(!swell_.Init()||!nappe_.Init()))return false;
    nappeBase_=flipBase_+GpuFlip::kBytes+kSoakBytes+kRainBytes+GpuSwell::kBytes;
    const UINT64 bytes=particles?nappeBase_+GpuNappe::kBytes+GpuNappe::kDrapeBytes+12ull*nx_*nz_+GpuNappe::kCrestBytes+GpuNappe::kLoftBytes+GpuNappe::kFlyBytes:flipBase_;
    state_.Attach(D3D12CreateDefaultBuffer(bytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS, owned, "Water.State", L"Water.State"));
    const UINT64 summary=(2*UINT64(SummaryNx())*SummaryNz()+2+(Section().active?256:0))*sizeof(Block);
    blocks_.Attach(D3D12CreateDefaultBuffer(summary, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, owned, "Water.Summary", L"Water.Summary"));
    if (!state_ || !blocks_) return false;
    for (auto& r : readback_) {
        r.buffer.Attach(D3D12CreateReadbackBuffer(summary, owned, "Water.Readback", L"Water.Readback"));
        if (!r.buffer || FAILED(r.buffer->Map(0, nullptr, &r.mapped))) return false;
        r.serial = 0;
    }
    Clear();
    std::printf("[Water] grid=%ux%u pitch=%.1f state=%.1f MB\n", nx, nz, pitch, double(bytes) / 1048576.0);
    return true;
}

D3D12_GPU_VIRTUAL_ADDRESS GpuWater::State() const { return state_ ? state_->GetGPUVirtualAddress() : 0; }

UINT64 GpuWater::DropletArguments() const {
    return (UINT64(kFields)*nx_*nz_+kMaxPours)*4+h_*kPoolBytes;
}
UINT64 GpuWater::FallArguments() const {
    return (UINT64(kFields)*nx_*nz_+kMaxPours)*4+2*kPoolBytes+h_*kFallBytes;
}
void GpuWater::BeginRead(ID3D12GraphicsCommandList* cmd) {
    auto b=Transition(state_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,readState);
    if(swell_.Live()){
        b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
        cmd->ResourceBarrier(1,&b);
        swell_.Paint(cmd,state_.Get(),flipBase_+GpuFlip::kBytes+kSoakBytes+kRainBytes);
        b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;b.Transition.StateAfter=readState;
    }
    cmd->ResourceBarrier(1,&b);
    if(LabAddress()){
        const auto dye=Transition(lab_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,readState);
        cmd->ResourceBarrier(1,&dye);
    }
}
void GpuWater::EndRead(ID3D12GraphicsCommandList* cmd) {
    const auto b=Transition(state_.Get(),readState,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cmd->ResourceBarrier(1,&b);
    if(LabAddress()){
        const auto dye=Transition(lab_.Get(),readState,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->ResourceBarrier(1,&dye);
    }
}

void GpuWater::Pour(float x, float z, float radius, float volume, float seconds) {
    if (!state_ || !(radius > pitch_) || !(volume > 0) || !(seconds > 0) || pours_.size()>=kMaxPours) return;
    // The mound (1 - r^2) over the disc holds pi R^2 / 2 per metre of rate.
    const float rate = volume / (seconds * 1.5707963f * radius * radius);
    pours_.push_back({x, z, radius, rate, seconds});
    poured_ += volume;
    Wake(x, z, radius);
}
float GpuWater::Blob(const float at[3], float radius, float inner, float cubic, const float velocity[3], float inward) {
    if (!Airborne() || !(cubic > 0)) return 0;
    cubic = flip_.Pour(at[0], at[1], at[2], radius, inner, cubic, velocity[0], velocity[1], velocity[2], inward);
    if (!(cubic > 0)) return 0;
    poured_ += cubic;
    Wake(at[0], at[2], radius);
    return cubic;
}
bool GpuWater::Take(const float at[3], float radius, float cubic) {
    if (!Airborne() || !flip_.Take(at[0], at[1], at[2], radius)) return false;
    poured_ -= cubic;
    return true;
}
void GpuWater::Wake(float x, float z, float radius) {
    const int cx = int((x - originX_) / pitch_), cz = int((z - originZ_) / pitch_), r = int(radius / pitch_) + 2;
    if (!active_) { rx0_ = cx - r; rz0_ = cz - r; rx1_ = cx + r + 1; rz1_ = cz + r + 1; }
    else { rx0_ = std::min(rx0_, cx - r); rz0_ = std::min(rz0_, cz - r); rx1_ = std::max(rx1_, cx + r + 1); rz1_ = std::max(rz1_, cz + r + 1); }
    active_ = true;
}

void GpuWater::SetOpenings(const std::vector<WaterLoad::Aperture>& openings,
                           const std::vector<WaterLoad::Screen>& screens){
    openings_.clear();openingMask_=0;
    screens_.clear();pairedScreens_.clear();
    if(!active_)return;
    // Fully open faces only need to be measured in a recording.
    for(const auto& s:screens){
        if(s.face>=nx_*nz_||!s.side||s.side < -2||s.side>2||
           !(s.area.wet>0.f)||!std::isfinite(s.area.wet+s.area.blocked+s.adjacent.wet+s.adjacent.blocked))continue;
        const bool paired=s.adjacent.wet>0;
        const float occupied=std::max(s.area.blocked,s.adjacent.blocked);
        if(occupied<=1.e-5f&&(paired||!record_))continue;
        // Positive area denotes a boundary. A negative one-based index
        // addresses a pair appended after the sparse face descriptors.
        float section=s.area.wet;
        if(paired){
            pairedScreens_.push_back({s.area.wet,s.area.blocked,s.adjacent.wet,s.adjacent.blocked});
            section=-float(pairedScreens_.size());
        }
        screens_.push_back({float(s.face),float(s.side),section,occupied});
    }
    // One contiguous range per donor. Cell indices are exact in a float
    // over the supported (at most 4096 x 4096) grid. Keep the strongest
    // four outlets if several local defects share the very same column.
    if(openings.empty())return;
    auto rank=openings;
    std::sort(rank.begin(),rank.end(),[](const auto& a,const auto& b){
        if(a.donor!=b.donor)return a.donor<b.donor;
        if(a.area!=b.area)return a.area>b.area;
        if(a.receiver!=b.receiver)return a.receiver<b.receiver;
        if(a.sill!=b.sill)return a.sill<b.sill;
        return a.barrier<b.barrier;
    });
    unsigned donor=~0u,n=0;
    for(const auto& o:rank){
        if(o.donor>=nx_*nz_||o.receiver>=nx_*nz_||o.barrier>=nx_*nz_||
           o.donor==o.receiver||!std::isfinite(o.x+o.z+o.sill+o.area)||o.area<=0)continue;
        if(donor!=o.donor){donor=o.donor;n=0;}
        if(n>=4u)continue;
        openingMask_|=WaterLoad::OpeningBit(donor);
        openings_.push_back({float(o.donor),float(o.receiver),o.sill,o.area});
        openings_.push_back({o.x,o.z,float(o.barrier),float(n++)});
    }
}

void GpuWater::Strike(float x,float y,float z,float radius,float speed,float vx,float vz,bool orb,bool upper){
    if(!active_||!(radius>0)||!(speed>0)||!std::isfinite(x+y+z+speed+radius+vx+vz))return;
    // A finite swept contact. Split the impulse and volume over the
    // actual elapsed time, including a partial final CFL interval.
    const float span=std::clamp((orb?.55f:1.54f)*radius/speed,.036f,orb?.23f:.52f);
    // The swept impulse expires first. A large entry leaves a small,
    // passive footprint for its gravity-driven refill. No second impulse.
    const float watch=(radius>=.46f*pitch_&&speed>4.f)?
        std::min(6.f,2.95f*std::sqrt(radius/std::max(.1f,settings_.gravity))):0.f;
    pulses_.push_back({{x,z,radius,orb?-speed:speed},{vx,vz,y,float(upper)},0.f,span,span+watch});
    // The particle water gets the gas itself: about half the blast radius.
    if(orb&&!upper)flip_.Blast(x,y-.12f*radius,z,.5f*radius,span);
    if(!orb&&!upper&&watch>0)flip_.Cavity(x,y,z,radius,speed,settings_.gravity);
    if(orb||radius>=2.f)
        std::printf("[WaterHit] step=%u type=%s x=%.3f y=%.3f z=%.3f radius=%.3f speed=%.3f upper=%u\n",
                    steps_,orb?"orb":"entry",x,y,z,radius,speed,unsigned(upper));
}

// AI_NAV_WATER_STRIKE_TILES. Every wet cell used to ask every body that is
// striking the water, and every hole that is still closing, whether it is near.
// With a quarter of the city in the air those are thousands, and one substep
// took 7 ms (2026-12-23). Now each 8 x 8 group of cells has its own list of
// those that can reach it, in the same order, so the result is the same bit for
// bit. Behind the rest of the list: one record per group (first and number of
// strikes, first and number of holes), then the numbers, four to an entry.
void GpuWater::SortStrikes(std::vector<PourGpu>& list,const Constants& c,unsigned first){
    const unsigned gx=CeilDiv(c.wx,8),gz=CeilDiv(c.wz,8),groups=gx*gz;
    const unsigned strikes=unsigned(c.region[2]),holes=unsigned(c.region[3]);
    const auto each=[&](auto&& put){
        const auto cover=[&](const PourGpu& hit,float reach,unsigned row,unsigned k){
            const float x=(hit.x-originX_)/pitch_-float(c.x0),z=(hit.z-originZ_)/pitch_-float(c.z0),r=reach/pitch_+.01f;
            const int a=std::max(0,int(std::floor((x-r)/8))),b=std::min(int(gx)-1,int(std::floor((x+r)/8)));
            const int d=std::max(0,int(std::floor((z-r)/8))),e=std::min(int(gz)-1,int(std::floor((z+r)/8)));
            for(int j=d;j<=e;++j)for(int i=a;i<=b;++i)put(row+2u*(unsigned(i)+gx*unsigned(j)),k);
        };
        // The reaches of strikeWater and reboundAt (physics_water_strike.hlsli).
        for(unsigned k=0;k<strikes;++k){
            const auto& hit=list[first+3*k];
            cover(hit,std::max(1.65f*pitch_,hit.radius+1.25f*pitch_),0,k);
        }
        for(unsigned k=0;k<holes;++k){
            const auto& hit=list[first+3*strikes+2*k];
            cover(hit,std::max(1.39f*pitch_,std::min(.94f*hit.radius,std::sqrt(.79f*pitch_*hit.radius))),1,k);
        }
    };
    strikeTiles_.assign(2*groups+1,0);
    each([&](unsigned row,unsigned){++strikeTiles_[row+1];});
    for(unsigned k=0;k<2*groups;++k)strikeTiles_[k+1]+=strikeTiles_[k];
    strikeOrder_.assign((strikeTiles_[2*groups]+3)&~3u,0);
    std::vector<unsigned> next(strikeTiles_.begin(),strikeTiles_.end()-1);
    each([&](unsigned row,unsigned k){strikeOrder_[next[row]++]=k;});
    const unsigned numbers=4*unsigned(list.size()+groups);
    for(unsigned k=0;k<groups;++k)
        list.push_back({float(numbers+strikeTiles_[2*k]),float(strikeTiles_[2*k+1]-strikeTiles_[2*k]),
                        float(numbers+strikeTiles_[2*k+1]),float(strikeTiles_[2*k+2]-strikeTiles_[2*k+1])});
    for(size_t k=0;k<strikeOrder_.size();k+=4)
        list.push_back({float(strikeOrder_[k]),float(strikeOrder_[k+1]),float(strikeOrder_[k+2]),float(strikeOrder_[k+3])});
}

void GpuWater::Exchange(const std::vector<Seepage::Trade>& trades,unsigned x,unsigned z){
    if(!pso_[KSoak]||!active_||trades.empty())return;
    soakX_=x;soakZ_=z;
    trades_.insert(trades_.end(),trades.begin(),trades.end());
    // Every thread of the soak pass owns its column. With mud (look -3), or with
    // several lumps of ice that melt over one, there can be more than one entry
    // for it: they join.
    if(trades_.size()>1){
        const auto plain=[](const Seepage::Trade& t){return t.look<0&&t.cell>=0;};
        const auto rest=std::stable_partition(trades_.begin(),trades_.end(),plain);
        std::sort(trades_.begin(),rest,[](const auto& a,const auto& b){return a.cell<b.cell;});
        auto to=trades_.begin();
        for(auto at=trades_.begin();at!=rest;++at){
            if(to!=trades_.begin()&&(to-1)->cell==at->cell){
                auto& t=*(to-1);
                t.water+=at->water;
                // Crystals (look -4) carry two numbers in one; beside mud they are left out.
                const bool a=t.look<-3.5f,b=at->look<-3.5f;
                if(a&&b)t.silt=std::max(std::floor(t.silt),std::floor(at->silt))+(t.silt-std::floor(t.silt))*(at->silt-std::floor(at->silt));
                else if(a){if(at->look<-2){t.silt=at->silt;t.look=at->look;}}
                else if(b){if(t.look>=-2){t.silt=at->silt;t.look=at->look;}}
                else{t.silt+=at->silt;t.look=std::min(t.look,at->look);}
            }else *to++=*at;
        }
        trades_.erase(to,rest);
    }
    for(const auto& t:trades)if(t.water>0){
        // A dry face that starts to leak can lie outside the active cells.
        const int i=int(t.cell),cx=i%int(nx_),cz=i/int(nx_);
        rx0_=std::min(rx0_,cx-1);rz0_=std::min(rz0_,cz-1);
        rx1_=std::max(rx1_,cx+2);rz1_=std::max(rz1_,cz+2);
    }
}

bool GpuWater::Reservoir(float x,float z,unsigned columns,unsigned rows,float depth,double volume){
    if(active_||!state_||!columns||!rows||columns>=nx_||rows>=nz_||
        !std::isfinite(x)||!std::isfinite(z)||!std::isfinite(depth)||!(depth>0))return false;
    const float a=std::round((x-originX_)/pitch_)-int(columns/2);
    const float b=std::round((z-originZ_)/pitch_)-int(rows/2);
    if(a<1||b<1||a+columns>=nx_||b+rows>=nz_)return false;
    rx0_=int(a);rz0_=int(b);rx1_=rx0_+columns;rz1_=rz0_+rows;
    reservoir_={unsigned(rx0_),unsigned(rz0_),columns,rows};
    active_=true;fillDepth_=depth;poured_=volume>0?volume:double(depth)*pitch_*pitch_*columns*rows;
    fillLevel_=volume>0;
    return true;
}

void GpuWater::Clear() {
    StopTrace();
    reservoir_={};fillDepth_=0;sediment_=0;
    clear_ = true;
    flip_.Restart();
    swell_.Restart();
    nappe_.Restart();
    footprint_ = false;
    steps_=frame_=lastPourStep_=labTick_=0;
    surfaceSeconds_=traceUntil_=0.;
    launched_=landed_=prevLaunched_=prevLanded_=0;
    sampledFalls_=sampledDrops_=0;
    rejectedAmbient_=rejectedContact_=0;
    drawn_=blocksRead_={};
    h_=0;u_=2;w_=4;carry_=0;
    pours_.clear();pulses_.clear();trades_.clear();
    screens_.clear();pairedScreens_.clear();openings_.clear();openingMask_=0;
    summary_.clear();
    bedFlow_.clear();
    volume_ = poured_ = 0;
    wetArea_ = 0;
    active_ = false;
    for (auto& r : readback_) r.serial = 0;
}

void GpuWater::Barrier(ID3D12GraphicsCommandList* cmd) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = state_.Get();
    cmd->ResourceBarrier(1, &b);
    if(tracing_){
        b.UAV.pResource=lab_.Get();
        cmd->ResourceBarrier(1,&b);
    }
}

void GpuWater::Dispatch(ID3D12GraphicsCommandList* cmd, unsigned k, Constants& c, unsigned gx, unsigned gy) {
    cmd->SetPipelineState(pso_[k].Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Constants) / 4, &c, 0);
    cmd->Dispatch(gx, gy, 1);
}

void GpuWater::Collect() {
    // The newest completed summary wins; older ones are dropped.
    Readback* best = nullptr;
    for (auto& r : readback_)
        if (r.serial && GetD3D12CompletedMainSubmissionFenceForSlot(r.slot, r.serial) && (!best || r.serial > best->serial)) best = &r;
    if (!best) return;
    // The simulation needs only the latest summary. Replay needs every
    // completed sample in order, even if two fences completed together.
    if(tracing_){
        for(;;){
            Readback* first=nullptr;
            for(auto& r:readback_)if(r.serial&&r.serial<=best->serial&&r.epoch==epoch_
                &&(!first||r.serial<first->serial))first=&r;
            if(!first)break;
            ReadDye(*first);
            first->epoch=0;
        }
    }
    blocksRead_=best->area;looked_=best->turn;
    const unsigned sx=blocksRead_.w,sz=blocksRead_.h;
    summary_.resize(size_t(sx) * sz);
    std::memcpy(summary_.data(), best->mapped, summary_.size() * sizeof(Block));
    const size_t head=summary_.size()+(Section().active?258u:2u);
    bedFlow_.resize(16*summary_.size());
    std::memcpy(bedFlow_.data(),static_cast<const Block*>(best->mapped)+head,summary_.size()*sizeof(Block));
    DropHeader drops{};
    std::memcpy(&drops,static_cast<const Block*>(best->mapped)+summary_.size(),sizeof(drops));
    FlightStats stats{};
    std::memcpy(&stats,reinterpret_cast<const unsigned char*>(best->mapped)+summary_.size()*sizeof(Block)+sizeof(drops),sizeof(stats));
    FallHeader falls{};
    std::memcpy(&falls,static_cast<const Block*>(best->mapped)+summary_.size()+1,sizeof(falls));
    // Unsigned deltas extend the two GPU counters past their wrap point.
    launched_+=unsigned(falls.departed-prevLaunched_);landed_+=unsigned(falls.arrived-prevLanded_);
    prevLaunched_=falls.departed;prevLanded_=falls.arrived;
    sampledFalls_=std::max(sampledFalls_,falls.args.InstanceCount);
    sampledDrops_=std::max(sampledDrops_,drops.airborne+drops.foam);
    if(Section().active&&(best->steps%60u)<6u){
        const Block* p=static_cast<const Block*>(best->mapped)+summary_.size()+2;
        for(unsigned j=0;j<256;++j){
            const auto& b=p[j];
            std::printf("[Section] %u %.0f %.0f g%.2f cap%.2f deck%.2f h%.2f y%.2f d%.3f qx%.2f qz%.2f vx%.2f vz%.2f l%04x m%04x c%04x\n",best->steps,b.depth,b.u,b.w,b.maxDepth,b.wet,b.upper,b.sediment,b.surface,b.peakDepth,b.peakU,b.peakW,b.peakY,b.wetMask,b.packedPeak,unsigned(b.upperY));
        }
    }
    const unsigned since = steps_ - best->steps;
    const auto complete=best->serial;
    for (auto& r : readback_) if (r.serial <= complete) r.serial = 0;
    double v = 0, upper = 0, sediment = 0;
    unsigned wet = 0;
    int bx0=int(SummaryNx()),bz0=int(SummaryNz()),bx1=-1,bz1=-1;
    for (unsigned z = 0; z < sz; ++z)
        for (unsigned x = 0; x < sx; ++x) {
            const Block& b = summary_[x + size_t(sx) * z];
            v += b.depth;
            upper+=b.upper;sediment+=b.sediment;
            wet+=unsigned(b.wet);
            // An abrupt drain can empty the last physical block before
            // its visible edge has closed. Keep the block, never the mass.
            if (b.depth <= 0.f && b.fading==0.f) continue;
            const int bx=int(x+blocksRead_.x),bz=int(z+blocksRead_.z);
            bx0=std::min(bx0,bx);bz0=std::min(bz0,bz);
            bx1=std::max(bx1,bx);bz1=std::max(bz1,bz);
        }
    if(drops.airborne){
        bx0=std::min(bx0,int(drops.xmin/4));bz0=std::min(bz0,int(drops.zmin/4));
        bx1=std::max(bx1,int(drops.xmax/4));bz1=std::max(bz1,int(drops.zmax/4));
    }
    if(falls.flying){
        bx0=std::min(bx0,int(falls.xmin/4));bz0=std::min(bz0,int(falls.zmin/4));
        bx1=std::max(bx1,int(falls.xmax/4));bz1=std::max(bz1,int(falls.zmax/4));
    }
    volume_=v*16.0*pitch_*pitch_+.001*drops.airborne+double(falls.flying)/4096.;
    wetArea_ = float(wet) * pitch_ * pitch_;
    sediment_=sediment*pitch_*pitch_;
    float deepest = 0;
    for (const auto& b : summary_) deepest = std::max(deepest, b.maxDepth);
    static unsigned reports = 0;
    // A short burst of denials can occur between two periodic reports or
    // just before a reset. Log it with the summary that actually saw it.
    const bool rejected=rejectedAmbient_!=drops.rejectedAmbient||rejectedContact_!=drops.rejectedContact;
    rejectedAmbient_=drops.rejectedAmbient;rejectedContact_=drops.rejectedContact;
    if ((reports++ % 30) == 0||rejected){
        std::printf("[Water] steps=%u volume=%.0f poured=%.0f wet=%.0f m2 deepest=%.2f rect=%d,%d..%d,%d blocks=%d..%d,%d..%d deck=%.2f silt=%.3f spray=%u foam=%u emitted=%u returned=%u readback=%zu parcels=%u\n",
                    steps_, volume_, poured_, wetArea_, deepest, rx0_, rz0_, rx1_, rz1_, bx0, bx1, bz0, bz1,
                    upper*pitch_*pitch_,sediment*pitch_*pitch_,drops.airborne,drops.foam,drops.spawned,drops.returned,
                    (2*summary_.size()+(Section().active?258u:2u))*sizeof(Block),drops.drawCount);
        const auto residual=std::int64_t(launched_)-std::int64_t(landed_)-std::int64_t(falls.flying);
        std::printf("[Fall] step=%u count=%u launch=%.4f landed=%.4f air=%.4f residualUnits=%lld blocked=%u emits=%u impacts=%u drop=%.2f age=%.3f contacts=%u grouped=%u bursts=%u sprayLitres=%u peakFalls=%u peakDrops=%u rejectedAmbient=%u rejectedContact=%u\n",
            best->steps,falls.args.InstanceCount,launched_/4096.,landed_/4096.,falls.flying/4096.,
            static_cast<long long>(residual),falls.deferred,falls.emitted,falls.landed,falls.maxDropCm*.01,falls.maxAgeMs*.001,
            stats.interactions,stats.batches,stats.bursts,stats.shed,sampledFalls_,sampledDrops_,
            drops.rejectedAmbient,drops.rejectedContact);
    }
    const bool pouring = !pours_.empty() || best->steps <= lastPourStep_;
    if (bx1 < 0) {
        if(!pouring){
            if(tracing_&&layout_.station)Watch(layout_.centreX,layout_.centreZ);
            else active_=false;
        }
        return;
    }
    // A wet front can start a new column on every substep even if the
    // characteristic travels less than a full cell in that step.
    const int margin=int(since)+3;
    int x0 = bx0 * 4 - margin, z0 = bz0 * 4 - margin, x1 = bx1 * 4 + 4 + margin, z1 = bz1 * 4 + 4 + margin;
    if(pouring){
        // New sources can be outside the last completed readback.
        for(const auto& p:pours_){
            const int cx=int((p.x-originX_)/pitch_),cz=int((p.z-originZ_)/pitch_),r=int(p.radius/pitch_)+2;
            x0=std::min(x0,cx-r);z0=std::min(z0,cz-r);x1=std::max(x1,cx+r+1);z1=std::max(z1,cz+r+1);
        }
        if(best->steps<lastPourStep_&&pours_.empty()){
            x0=std::min(x0,rx0_);z0=std::min(z0,rz0_);x1=std::max(x1,rx1_);z1=std::max(z1,rz1_);
        }
    }
    rx0_ = x0; rz0_ = z0; rx1_ = x1; rz1_ = z1;
    active_ = true;
}

bool GpuWater::Step(ID3D12GraphicsCommandList* cmd, D3D12_GPU_VIRTUAL_ADDRESS ground,
                    D3D12_GPU_VIRTUAL_ADDRESS reference, float dt, D3D12PhaseTrace* timing) {
    if (!state_ || !cmd || !ground || !reference || !std::isfinite(dt) || dt < 0) return false;
    Collect();
    D3D12_GPU_VIRTUAL_ADDRESS list=ground;   // no pours: any valid address
    const auto bind=[&]{
        cmd->SetComputeRootSignature(root_.Get());
        cmd->SetComputeRootShaderResourceView(1, ground);
        cmd->SetComputeRootShaderResourceView(2, list);
        cmd->SetComputeRootUnorderedAccessView(3, state_->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(4, blocks_->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(9,tracing_?lab_->GetGPUVirtualAddress():State());
        for (unsigned i = 5; i < 8; ++i) cmd->SetComputeRootShaderResourceView(i, ground);
        cmd->SetComputeRootShaderResourceView(8,reference);
    };
    bind();
    Constants c{};
    c.nx = nx_; c.nz = nz_; c.pitch = pitch_; c.gravity = settings_.gravity;
    const unsigned boundary=(closedBasin_?0u:1u)|(samplePeriod_<<16u);
    c.manning2 = settings_.manning * settings_.manning; c.dry = settings_.dryDepth; c.drain = closedBasin_?0.f:settings_.drain;
    c.originX = originX_; c.originZ = originZ_; c.flags = boundary; c.summaryStride = SummaryNx(); c.cells = nx_ * nz_;
    const unsigned all = CeilDiv(nx_ * nz_, 64);
    surfaceSeconds_+=std::min(dt,4*settings_.maxStep);
    if(active_)traceUntil_=surfaceSeconds_+24.;
    if (clear_) {
        c.hIn = h_; c.uIn = u_; c.wIn = w_;
        Dispatch(cmd, KReset, c, std::min(all, 65535u), CeilDiv(all, 65535u));
        if (!footprint_) Dispatch(cmd, KClearBlocks, c, std::min(all, 65535u), CeilDiv(all, 65535u));
        Barrier(cmd);
        clear_ = false;
    }
    // The 90 Hz camera samples ticks 1,4,7,... . A tick can contain zero,
    // one or several water steps. Never advance the world to get a sample.
    const bool due=fixedSampling_?(labTick_!=frame_&&labTick_%3==1):(frame_&3u)==0;
    if (!active_ || (dt<=0&&!(fixedSampling_&&due))) return true;
    if(reservoir_.w){
        c.x0=reservoir_.x;c.z0=reservoir_.z;c.wx=reservoir_.w;c.wz=reservoir_.h;c.hIn=h_;
        c.tracer[0]=fillDepth_;c.tracer[1]=fillLevel_?1.f:0.f;
        Dispatch(cmd,KReservoir,c,CeilDiv(c.wx,8),CeilDiv(c.wz,8));Barrier(cmd);
        reservoir_={};
    }
    if(!trades_.empty()){
        const auto size=trades_.size()*sizeof(Seepage::Trade);
        auto slice=UploadManager::AllocateTransient(size,256);
        if(!slice.cpuAddress)return false;
        std::memcpy(slice.cpuAddress,trades_.data(),size);
        cmd->SetComputeRootShaderResourceView(2,slice.gpuAddress);
        Constants d=c;
        d.x0=soakX_;d.z0=soakZ_;d.hIn=h_;d.uIn=u_;d.wIn=w_;d.pours=unsigned(trades_.size());
        Dispatch(cmd,KSoak,d,CeilDiv(d.pours,64),1);Barrier(cmd);
        trades_.clear();
    }
    ++turn_;
    if(nearOn_||nearLive_){
        // Publish the window once per frame and clear the cells that scrolled in.
        Constants d=c;
        // The wave kernel works on 16-cell patches: keep the origin on them.
        const auto origin=[](float p){return int(std::floor(p/(16*kNearPitch)))*16-int(kNearSide/2);};
        const int ox=origin(nearX_),oz=origin(nearZ_);
        std::memcpy(&d.x0,&ox,4);std::memcpy(&d.z0,&oz,4);
        d.wx=nearOn_?1u:0u;
        d.tracer[0]=float(nearLive_?nearOx_:ox+int(4*kNearSide));d.tracer[1]=float(nearLive_?nearOz_:oz);d.tracer[2]=kNearPitch;
        std::memcpy(d.region,drip_,sizeof(drip_));std::memset(drip_,0,sizeof(drip_));
        Dispatch(cmd,KNearScroll,d,kNearSide/8,kNearSide/8);Barrier(cmd);
        nearLive_=nearOn_;nearOx_=ox;nearOz_=oz;
    }
    const float span = std::min(dt, 4 * settings_.maxStep);
    const unsigned n = dt>0?std::max(1u, unsigned(std::ceil(span / settings_.maxStep - 1e-4f))):0u;
    const float sub = n?span / float(n):0.f;
    const bool firstSample=pulse_;
    auto traceStep=[&](bool advance){
        if(!tracing_)return;
        const bool inject=advance&&tagPending_&&(layout_.station?
            labTick_>=layout_.startTick+layout_.tagStep:steps_>=layout_.tagStep);
        if(inject)tagPending_=false;
        c.flags=boundary|4u|(inject?8u:0u)|(record_?16u:0u)|(pulse_?32u:0u);
        c.region[0]=layout_.centreX;c.region[1]=layout_.centreZ;
        std::memcpy(c.gauges,layout_.points,sizeof(c.gauges));
        tracer_[3]+=sub;
        std::memcpy(c.tracer,tracer_,sizeof(tracer_));
        if(pulse_){
            Dispatch(cmd,KClearDye,c,std::min(all,65535u),CeilDiv(all,65535u));
            Barrier(cmd);pulse_=false;
        }
    };
    if(!n){
        c.x0=unsigned(std::max(0,rx0_));c.z0=unsigned(std::max(0,rz0_));
        const int x1=std::min(int(nx_),rx1_),z1=std::min(int(nz_),rz1_);
        if(x1<=int(c.x0)||z1<=int(c.z0))return true;
        c.wx=unsigned(x1)-c.x0;c.wz=unsigned(z1)-c.z0;
        c.hIn=h_;c.uIn=u_;c.wIn=w_;c.cells=steps_;
        traceStep(false);
    }
    for (unsigned s = 0; s < n; ++s) {
        // Grow by the farthest a face can carry water this step.
        rx0_ -= 1; rz0_ -= 1; rx1_ += 1; rz1_ += 1;
        const int x0 = std::max(0, rx0_), z0 = std::max(0, rz0_);
        const int x1 = std::min(int(nx_), rx1_), z1 = std::min(int(nz_), rz1_);
        if (x1 <= x0 || z1 <= z0) break;
        c.x0 = unsigned(x0); c.z0 = unsigned(z0); c.wx = unsigned(x1 - x0); c.wz = unsigned(z1 - z0);
        // Pours active during this substep.
        std::vector<PourGpu> live;
        for (auto& p : pours_) if (p.seconds > 0) {
            // A float countdown left a spurious partial pour after a long
            // sequence of equal substeps (measurable in a closed tank).
            const double spent=std::min(double(sub),p.seconds);
            live.push_back({p.x,p.z,p.radius,float(p.rate*spent/sub)});
            p.seconds-=spent;
        }
        pours_.erase(std::remove_if(pours_.begin(), pours_.end(), [](const PourCpu& p) { return p.seconds <= 0; }), pours_.end());
        const auto poured=unsigned(live.size());
        c.region[2]=c.region[3]=0;
        if(!pulses_.empty()){
            live.reserve(live.size()+3*pulses_.size());
            // Keep active pressure sweeps contiguous. Only refilling
            // columns read the smaller passive list beyond them.
            for(const auto& p:pulses_)if(p.age<p.duration){
                const float spent=std::min(sub,p.duration-p.age);
                live.push_back(p.footprint);live.push_back(p.motion);
                live.push_back({(p.age+.5f*spent)/p.duration,spent/p.duration,p.age,p.duration});
                ++c.region[2];
            }
            for(auto& p:pulses_){
                if(p.age>=p.duration){
                    live.push_back(p.footprint);live.push_back(p.motion);
                    ++c.region[3];
                }
                p.age+=sub;
            }
        }
        c.openingCount=unsigned(openings_.size()/2);
        c.openingMask=openingMask_;
        if(c.openingCount)live.insert(live.end(),openings_.begin(),openings_.end());
        const unsigned screenOffset=unsigned(live.size());
        if(!screens_.empty())live.insert(live.end(),screens_.begin(),screens_.end());
        if(!pairedScreens_.empty())live.insert(live.end(),pairedScreens_.begin(),pairedScreens_.end());
        const unsigned strikeTable=unsigned(live.size());
        if(!pulses_.empty())SortStrikes(live,c,poured);
        if(!live.empty()){
            const auto bytes=live.size()*sizeof(PourGpu);
            auto slice=UploadManager::AllocateTransient(bytes,256);
            if(!slice.cpuAddress)return false;
            std::memcpy(slice.cpuAddress,live.data(),bytes);
            list=slice.gpuAddress;
            cmd->SetComputeRootShaderResourceView(2,list);
            if(poured)lastPourStep_=steps_+1;
            pulses_.erase(std::remove_if(pulses_.begin(),pulses_.end(),
                [](const Pulse& p){return p.age>=p.observeUntil;}),pulses_.end());
        }
        c.dt = sub; c.pours = poured;
        c.hIn = h_; c.hOut = h_ ^ 1u; c.uIn = u_; c.uOut = u_ ^ 1u; c.wIn = w_; c.wOut = w_ ^ 1u;
        const unsigned gx = CeilDiv(c.wx, 8), gz = CeilDiv(c.wz, 8);
        c.cells=steps_;
        // AI_NAV_WATER_FLIP: which columns the particles own this substep.
        const auto flipView=[&]{
            GpuFlip::View v;
            v.state=state_.Get();v.base=flipBase_;v.ground=ground;v.reference=reference;v.nx=nx_;v.nz=nz_;
            v.pitch=pitch_;v.originX=originX_;v.originZ=originZ_;v.gravity=settings_.gravity;v.dt=sub;
            v.h=c.hIn;v.u=c.uIn;v.w=c.wIn;v.x0=c.x0;v.z0=c.z0;v.wx=c.wx;v.wz=c.wz;
            return v;
        };
        const bool particles=flip_.Live();
        if(particles){flip_.Begin(cmd,flipView());bind();}
        traceStep(true);
        if(timing)timing->Pass("Water/Bin");
        Dispatch(cmd,KBeginDrops,c,kBins/64,1);
        if(c.pours){Dispatch(cmd,KSource,c,c.pours,1);Barrier(cmd);}
        else Barrier(cmd);
        Dispatch(cmd,KBinFalls,c,CeilDiv(kFalls,64),1);
        if(timing)timing->Pass("Water/Flux");
        Dispatch(cmd, KFaces, c, gx, gz); Barrier(cmd);
        if(particles){flip_.Seal(cmd,flipView());bind();}
        auto screen=[&](bool meter){
            // Separate dispatch only on the affected faces. Reuse the
            // source range and the footprint count in this kernel alone.
            Constants d=c;
            d.pours=screenOffset;d.cells=unsigned(screens_.size());
            d.summaryStride=meter?1u:0u;
            const unsigned groups=CeilDiv(d.cells,64);
            Dispatch(cmd,KScreens,d,std::min(groups,65535u),CeilDiv(groups,65535u));
            Barrier(cmd);
        };
        if(!screens_.empty())screen(false);
        Dispatch(cmd, KLimit, c, gx, gz); Barrier(cmd);
        if(record_&&!screens_.empty())screen(true);
        if(timing)timing->Pass("Water/Drops");
        Dispatch(cmd,KMoveDrops,c,CeilDiv(kDrops,64),1);
        if(timing)timing->Pass("Water/Flight");
        Dispatch(cmd,KMoveFalls,c,CeilDiv(kFalls,64),1); Barrier(cmd);
        if(timing)timing->Pass("Water/Balance");
        // Depth has no summary output. Use its spare root word for the
        // wetting time, keeping all 46 constants in the same root layout.
        c.summaryStride=1u+unsigned(std::min(1048574.,4.*(surfaceSeconds_-(n-1-s)*sub)));
        Constants depth=c;
        depth.gauges[0]=float(strikeTable);   // the gauges belong to the summary pass
        Dispatch(cmd, KDepth, depth, gx, gz); Barrier(cmd);
        if(particles){
            auto v=flipView();
            v.h=c.hOut;v.u=c.uOut;v.w=c.wOut;
            flip_.Run(cmd,v,timing);
            if(s+1==n)flip_.Capture(cmd,v);
            bind();
        }
        if(timing)timing->Pass("Water/Waves");
        Dispatch(cmd,KSpread,c,std::min(kWavePages,2*c.wx*c.wz),1);Barrier(cmd);
        if(nearLive_){
            if(timing)timing->Pass("Water/Near");
            Dispatch(cmd,KNearWaves,c,kNearSide/16,kNearSide/16);Barrier(cmd);
        }
        h_ ^= 1u; u_ ^= 1u; w_ ^= 1u;
        ++steps_;
    }
    // AI_NAV_WATER_SWELL: once per frame, exact for any step.
    if(n&&flip_.Live()){
        GpuFlip::View v;
        v.state=state_.Get();v.ground=ground;v.nx=nx_;v.nz=nz_;v.pitch=pitch_;v.originX=originX_;v.originZ=originZ_;
        v.gravity=settings_.gravity;v.dt=span;v.h=h_;v.u=u_;v.w=w_;
        v.x0=c.x0;v.z0=c.z0;v.wx=c.wx;v.wz=c.wz;
        if(swell_.Step(cmd,v,flip_.Solids(),timing))bind();
        if(nappe_.Step(cmd,v,nappeBase_,timing))bind();
    }
    // Rebuild *visible* links once after all pressure substeps. An edge
    // carrying discharge can be a waterfall and have no surface link.
    if(c.wx&&c.wz&&(n||!drawn_.w)){
        drawn_={c.x0,c.z0,c.wx,c.wz};
        c.hIn=h_; c.uIn=u_; c.wIn=w_;
        if(timing)timing->Pass("Water/Mesh");
        Dispatch(cmd,KReconstruct,c,CeilDiv(c.wx,8),CeilDiv(c.wz,8));Barrier(cmd);
    }
    if(timing)timing->Pass("Water/Summary");
    // Only the active rectangle, aligned to complete 4x4 summaries. The
    // three readbacks retain their own offsets while the front moves.
    // Every third camera tick at 90 Hz in the standard laboratory.
    // Keep the active window and hydraulic load samples independent of
    // instrumentation. A new dye pulse still needs its first snapshot.
    frame_=fixedSampling_?labTick_:frame_+1;
    if(c.wx&&c.wz&&(due||firstSample)){
        auto& r=readback_[next_];
        if(!r.serial){
            const unsigned bx=c.x0/4,bz=c.z0/4;
            r.area={bx,bz,CeilDiv(c.x0+c.wx,4)-bx,CeilDiv(c.z0+c.wz,4)-bz};
            r.turn=turn_;
            c.summaryStride=r.area.w;
            if(Section().active){
                c.flags|=2u;
                c.uOut=unsigned(std::clamp(std::round((Section().x-originX_)/pitch_),0.f,float(nx_-8)));
                c.wOut=unsigned(std::clamp(std::round((Section().z-originZ_)/pitch_),0.f,float(nz_>32?nz_-32:0)));
            }
            const unsigned grid=record_?kProbeSide/8:1;
            Dispatch(cmd,KSummary,c,std::max(grid,CeilDiv(r.area.w,8)),
                     std::max({grid,Section().active?4u:1u,CeilDiv(r.area.h,8)}));
            if(tracing_)CaptureDye(cmd,r);
            else r.epoch=0;
            auto to = Transition(blocks_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->ResourceBarrier(1, &to);
            const auto bytes=2*UINT64(r.area.w)*r.area.h*sizeof(Block)+(Section().active?258u:2u)*sizeof(Block);
            cmd->CopyBufferRegion(r.buffer.Get(),0,blocks_.Get(),0,bytes);
            std::swap(to.Transition.StateBefore, to.Transition.StateAfter);
            cmd->ResourceBarrier(1, &to);
            r.serial = GetD3D12CommandRecordingSerial();
            r.slot = GetD3D12RecordingCommandSlot();
            r.steps = steps_;
            r.sample = layout_.station?labTick_-layout_.startTick+1:steps_;
            next_ = (next_ + 1) % 3;
        }
    }
    return true;
}

bool GpuWater::Footprint(ID3D12GraphicsCommandList* cmd, D3D12_GPU_VIRTUAL_ADDRESS ground, D3D12_GPU_VIRTUAL_ADDRESS tiles,
                         D3D12_GPU_VIRTUAL_ADDRESS cellTiles, D3D12_GPU_VIRTUAL_ADDRESS owners, unsigned cells) {
    if (!state_ || !cmd || !ground || !tiles || !cellTiles || !owners || !cells) return false;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRootShaderResourceView(1, ground);
    cmd->SetComputeRootShaderResourceView(2, tiles);
    cmd->SetComputeRootUnorderedAccessView(3, state_->GetGPUVirtualAddress());
    cmd->SetComputeRootUnorderedAccessView(4, blocks_->GetGPUVirtualAddress());
    cmd->SetComputeRootUnorderedAccessView(9,tracing_?lab_->GetGPUVirtualAddress():State());
    cmd->SetComputeRootShaderResourceView(5, tiles);
    cmd->SetComputeRootShaderResourceView(6, cellTiles);
    cmd->SetComputeRootShaderResourceView(7, owners);
    cmd->SetComputeRootShaderResourceView(8, ground);
    Constants c{};
    c.nx = nx_; c.nz = nz_; c.pitch = pitch_; c.originX = originX_; c.originZ = originZ_; c.cells = cells;
    const unsigned all = CeilDiv(nx_ * nz_, 64);
    Dispatch(cmd, KClearBlocks, c, std::min(all, 65535u), CeilDiv(all, 65535u));
    Barrier(cmd);
    const unsigned groups = CeilDiv(cells, 128);
    Dispatch(cmd, KFootprint, c, std::min(groups, 65535u), CeilDiv(groups, 65535u));
    Barrier(cmd);
    Dispatch(cmd, KCloseSeams, c, CeilDiv(nx_, 8), CeilDiv(nz_, 8));
    Barrier(cmd);
    if(nappe_.Ready()){
        GpuFlip::View v;
        v.state=state_.Get();v.ground=ground;v.nx=nx_;v.nz=nz_;v.pitch=pitch_;v.originX=originX_;v.originZ=originZ_;
        v.gravity=settings_.gravity;v.h=h_;
        nappe_.Look(cmd,v,tiles,cellTiles,owners,cells);
    }
    footprint_ = true;
    return true;
}

bool GpuWater::Sample(float x,float y,float z,Block& out,bool* upper) const {
    if(upper)*upper=false;
    if(summary_.empty())return false;
    const int ix=int(std::floor((x-originX_)/pitch_+.5f)),iz=int(std::floor((z-originZ_)/pitch_+.5f));
    if(ix<0||iz<0||ix>=int(nx_)||iz>=int(nz_))return false;
    const unsigned bx=unsigned(ix)/4-blocksRead_.x,bz=unsigned(iz)/4-blocksRead_.z;
    if(bx>=blocksRead_.w||bz>=blocksRead_.h)return false;
    out=summary_[bx+size_t(blocksRead_.w)*bz];
    const unsigned bit=1u<<((ix&3)+4*(iz&3));
    if((out.wetMask&(bit<<16))&&y>=out.upperY-out.upperDepth-.1f){
        if(upper)*upper=true;
        out.surface=out.upperY;out.maxDepth=out.upperDepth;
        out.u=out.UpperU();out.w=out.UpperW();
        return true;
    }
    return (out.wetMask&bit)!=0;
}

} // namespace Phys
