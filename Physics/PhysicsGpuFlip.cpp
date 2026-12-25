// AI_NAV_WATER_FLIP. See PhysicsGpuFlip.h and Res/physics_flip.hlsl.
#include "PhysicsGpuFlip.h"
#include "../Direct3D12.h"
#include "../D3D12ComputeBufferUtils.h"
#include "../CrownWaterPrograms.h"
#include "../D3D12PhaseTrace.h"
#include "../RuntimeEnvironment.h"
#include "../CrownTestBuild.h"
#include <cstdio>
#include <cstring>

namespace Phys {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto owned=GpuResourceOwnerKind::FeatureOwned;
constexpr unsigned kGridCells=98*50*98,kGridFields=18,kClearFields=7,kArgs=144;
constexpr unsigned kAiryCells=65536;   // AI_NAV_WATER_BULK, behind the grid
constexpr unsigned kMoveArgs=0,kSpawnArgs=24,kRelaxArgs=36;
constexpr unsigned kSweeps=24;
constexpr const char* names[]={"Select","Seal","Exchange","ClearGrid","Move","Spawn","Types","Faces","Relax",
                               "Project","Blend","Pool","Commit","Scout","Spread","Pour"};
struct Constants {
    unsigned nx,nz;int ox,oz;
    unsigned across,perColumn,ping,serial;
    float pitch,originX,originZ,baseY;
    float dx,dt,gravity,parcel;
    unsigned h,u,w,flags;
    unsigned rx,rz,rw,rh;
    unsigned colour;float deepest;int scoutX,scoutZ;
    float eye[3],focal;
    float facing[2];float stay,melt;
    float worth,fine,wide,wideDeep;
    float floorY,close;
    unsigned budget;
    float carry;
};
constexpr unsigned kColour=24;
static_assert(sizeof(Constants)==44*4);
void Retire(ComPtr<ID3D12Resource>& r,const char* tag){
    if(!r)return;
    UnregisterGpuResource(r.Get());
    ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),tag);
}
D3D12_RESOURCE_BARRIER Turn(ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
    D3D12_RESOURCE_BARRIER x{};
    x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};
    return x;
}
} // namespace

bool GpuFlip::Requested(){
    static const bool on=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_FLIP",true);
    return on;
}
void GpuFlip::Release(){
    for(auto& r:readback_){
        if(r.mapped)r.buffer->Unmap(0,nullptr);
        r.mapped=nullptr;r.serial=0;
        Retire(r.buffer,"Flip.Readback");
    }
    Retire(grid_,"Flip.Grid");
    Retire(args_,"Flip.Args");
    if(solidBytes_)solids_->Unmap(0,nullptr);
    solidBytes_=nullptr;bodyCount_=blastCount_=hollowCount_=blobCount_=takeCount_=0;
    Retire(solids_,"Flip.Solids");
    for(auto& p:pso_)p.Reset();
    root_.Reset();dispatch_.Reset();
    on_=placed_=false;moved_=restart_=true;
}
bool GpuFlip::Init(){
    Release();
    auto* device=GetDirect3DDevice();
    if(!device)return false;
    const float asked=GetEnvironmentFloat(L"DX12_CROWN_FLIP_CELLS",12);
    fine_=asked>=24?24u:asked>=16?16u:12u;         // 25, 19 or 12.5 cm on the 3 m grid
    // A bank with its pool needs three times the water: 37.5 (or 50) cm.
    wide_=GetEnvironmentFloat(L"DX12_CROWN_FLIP_WIDE",8)>=8?8u:6u;
    close_=std::max(24u,fine_);                    // 12.5 cm for a ball, a rock, somebody who wades
    perColumn_=fine_;
    D3D12_ROOT_PARAMETER p[6]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants={0,0,sizeof(Constants)/4};
    p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[1].Descriptor={0,0};
    p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[2].Descriptor={0,0};
    p[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[3].Descriptor={1,0};
    p[4].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[4].Descriptor={1,0};
    p[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[5].Descriptor={2,0};
    const D3D12_ROOT_SIGNATURE_DESC desc{6,p,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> bytes,errors;
    if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))||
       FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root_))))return false;
    D3D12_INDIRECT_ARGUMENT_DESC arg{};
    arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    const D3D12_COMMAND_SIGNATURE_DESC groups{sizeof(D3D12_DISPATCH_ARGUMENTS),1,&arg,0};
    if(FAILED(device->CreateCommandSignature(&groups,nullptr,IID_PPV_ARGS(&dispatch_))))return false;
    static_assert(std::size(names)==KernelCount);
    for(unsigned k=0;k<KernelCount;++k){
        ComPtr<ID3DBlob> code,messages;
        const auto program=CrownWaterPrograms::Particles(names[k]);
        if(FAILED(program.Load(code,messages))){
            std::printf("[Flip] %s: %s\n",names[k],messages?static_cast<const char*>(messages->GetBufferPointer()):"compile failed");
            return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature=root_.Get();
        ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
        if(FAILED(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso_[k]))))return false;
    }
    args_.Attach(D3D12CreateDefaultBuffer(256,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,
                                          owned,"Flip.Args",L"Flip.Args"));
    for(auto& r:readback_){
        r.buffer.Attach(D3D12CreateReadbackBuffer(kHeader+kRecords,owned,"Flip.Readback",L"Flip.Readback"));
        if(!r.buffer||FAILED(r.buffer->Map(0,nullptr,&r.mapped)))return false;
    }
    grid_.Attach(D3D12CreateDefaultBuffer(4ull*(kGridFields*kGridCells+kAiryCells),D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                          D3D12_RESOURCE_STATE_UNORDERED_ACCESS,owned,"Flip.Grid",L"Flip.Grid"));
    solids_.Attach(D3D12CreateUploadBufferFromData(std::vector<unsigned char>(kSolidRing*kSolidBytes).data(),kSolidRing*kSolidBytes,owned,"Flip.Solids",L"Flip.Solids"));
    static_assert(sizeof(Body)==80&&16+kBodies*sizeof(Body)<=kSolidBytes);
    if(!args_||!grid_||!solids_||FAILED(solids_->Map(0,nullptr,reinterpret_cast<void**>(&solidBytes_)))){Release();return false;}
    std::memset(solidBytes_,0,kSolidRing*kSolidBytes);
    std::printf("[Flip] window %u x %u columns, cell %.3f m, pool %u, grid %.0f MB\n",
                Side(),Side(),3.f/float(perColumn_),kCapacity,4.*kGridFields*kGridCells/1048576.);
    return true;
}
void GpuFlip::Wait(ID3D12GraphicsCommandList* cmd,ID3D12Resource* a,ID3D12Resource* b){
    D3D12_RESOURCE_BARRIER x[2]{};
    x[0].Type=x[1].Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
    x[0].UAV.pResource=a;x[1].UAV.pResource=b;
    cmd->ResourceBarrier(b?2:1,x);
}
void GpuFlip::Bind(ID3D12GraphicsCommandList* cmd,const View& v){
    static const unsigned show=unsigned(GetEnvironmentFloat(L"DX12_CROWN_FLIP_MAP",0)); // 1 the borders, 2 the base
    static const bool quiet=!GetEnvironmentFlag(L"DX12_CROWN_FLIP_PUSH",true);
    Constants c{};
    const float dx=v.pitch/float(perColumn_);
    parcel_=dx*dx*dx/8;
    c.nx=v.nx;c.nz=v.nz;c.ox=ox_;c.oz=oz_;
    c.across=Side();c.perColumn=perColumn_;c.ping=ping_;c.serial=serial_;
    c.pitch=v.pitch;c.originX=v.originX;c.originZ=v.originZ;c.baseY=baseY_;
    c.dx=dx;c.dt=v.dt;c.gravity=v.gravity;c.parcel=parcel_;
    c.h=v.h;c.u=v.u;c.w=v.w;c.flags=(moved_?0u:1u)|(restart_?2u:0u)|(show?4u:0u)|(show>1?128u:0u)|(quiet?8u:0u)|(yield_?16u:0u);c.carry=carry_;
    // AI_NAV_WATER_LINGER: a column stays while its motion reaches `worth`
    // pixels, or `stay` seconds when another window is wanted; then it takes
    // `melt` seconds to become part of the sheet again.
    static const float stay=std::max(.1f,GetEnvironmentFloat(L"DX12_CROWN_FLIP_STAY",2.f)),
                       melt=std::max(.05f,GetEnvironmentFloat(L"DX12_CROWN_FLIP_MELT",1.8f)),
                       worth=std::max(.1f,GetEnvironmentFloat(L"DX12_CROWN_FLIP_WORTH",4.f));
    c.stay=hurry_?.05f:stay;c.melt=hurry_?.4f:melt;c.worth=worth;
    static const bool layers=GetEnvironmentFloat(L"DX12_CROWN_WATER_LINE",1.e6f)<1.e5f;
    if(layers)c.flags|=32u;
    constexpr float deepFine=4,deepWide=6;
    c.fine=v.pitch/float(fine_);c.wide=v.pitch/float(wide_);c.wideDeep=deepWide;
    c.rx=v.x0;c.rz=v.z0;c.rw=v.wx;c.rh=v.wz;
    c.deepest=perColumn_<fine_?deepWide:deepFine;
    c.floorY=floorY_;
    // One window of the finest cells holds 12 x 12 x 1.8 m: a million parcels.
    c.close=v.pitch/float(close_);c.budget=perColumn_>=fine_?kCapacity:kCapacity/3;
    c.scoutX=scoutX_;c.scoutZ=scoutZ_;
    c.eye[0]=eye_.x;c.eye[1]=eye_.y;c.eye[2]=eye_.z;c.focal=eye_.focal;
    const float run=std::max(.001f,std::hypot(eye_.lookX,eye_.lookZ));
    c.facing[0]=eye_.lookX/run;c.facing[1]=eye_.lookZ/run;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
    cmd->SetComputeRootShaderResourceView(1,v.ground);
    cmd->SetComputeRootUnorderedAccessView(2,v.state->GetGPUVirtualAddress());
    cmd->SetComputeRootUnorderedAccessView(3,grid_->GetGPUVirtualAddress());
    cmd->SetComputeRootShaderResourceView(4,v.reference);
    cmd->SetComputeRootShaderResourceView(5,solids_->GetGPUVirtualAddress()+solidSlice_*kSolidBytes);
}
// The counters live in the state buffer; an indirect dispatch needs a copy.
void GpuFlip::Fetch(ID3D12GraphicsCommandList* cmd,const View& v){
    D3D12_RESOURCE_BARRIER b[]={
        Turn(v.state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE),
        Turn(args_.Get(),D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,D3D12_RESOURCE_STATE_COPY_DEST)};
    cmd->ResourceBarrier(2,b);
    cmd->CopyBufferRegion(args_.Get(),0,v.state,v.base,kArgs);
    for(auto& x:b)std::swap(x.Transition.StateBefore,x.Transition.StateAfter);
    cmd->ResourceBarrier(2,b);
}
// The camera sees one window of particles. It opens on the best place. When
// another is three times as good its water first goes back to the sheet;
// only an empty window moves or closes. One that is eight times better than
// anything seen here lately is a bigger wave on its way: go at once. So it
// does in the first half second for half as much again: of two dams that fail
// together the first to be reported need not be the one before the camera.
bool GpuFlip::Aim(){
    const bool report=fresh_;
    fresh_=false;
    if(!report)return placed_;
    const bool here=placed_&&seenX_==ox_&&seenZ_==oz_;
    if(refrain_){
        if(placed_&&here&&!stats_.columns&&!stats_.particles){placed_=yield_=hurry_=false;}
        else if(placed_)yield_=hurry_=true;
        settled_=urgent_=0;
        return placed_;
    }
    // Columns of one size cannot turn into the other: the change of cell waits
    // until all of them are given back. What still flies is carried over (Move).
    const unsigned cells=bestWide_?wide_:bestClose_?close_:fine_;
    const bool other=cells!=perColumn_,empty=!stats_.columns&&!stats_.particles;
    // Another size alone is no reason to go while there is something to see: a
    // block had just opened a cavity twelve metres wide when the window gave its
    // water back for larger cells, and the jet out of its middle never came.
    settled_=here&&best_>3*held_&&(other||bestX_!=ox_||bestZ_!=oz_)?settled_+1:0;
    // With a crown of drops overhead the size waits, three seconds at most
    // (360 steps): seven in ten of them were gone from one picture to the next, and the
    // others three times as heavy. Then most of them are down again.
    if(!other||stats_.aloft<=6000)flying_=0;
    else if(!flying_)flying_=std::max(1u,serial_);
    const bool calm=!flying_||serial_-flying_>360u||hurry_;
    if((settled_>12&&calm)||(other&&urgent_>4))yield_=true;
    if(other&&urgent_>4)hurry_=true;
    peak_=here?std::max(float(held_),.995f*peak_):0;
    age_=here?age_+1:0;
    urgent_=here&&float(best_)>(age_<48?1.5f:8.f)*std::max(peak_,8.f)&&(bestX_!=ox_||bestZ_!=oz_)?urgent_+1:0;
    if(best_&&(other?(!placed_&&empty)||(yield_&&here&&calm&&!stats_.columns):!placed_||urgent_>4||(yield_&&here&&!stats_.columns))){
        if(other){
            const float finer=float(cells)/float(perColumn_);
            carry_=placed_&&stats_.particles?finer*finer*finer:0;
            perColumn_=cells;restart_=true;
        }
        hurry_=false;
        urgent_=0;peak_=float(best_);
        moved_=true;placed_=true;yield_=false;settled_=0;
        ox_=bestX_;oz_=bestZ_;
        floored_=false;
    }
    quiet_=placed_&&!best_&&!held_&&!stats_.columns&&!stats_.particles&&seenX_==ox_&&seenZ_==oz_?quiet_+1:0;
    if(quiet_>30){placed_=yield_=false;quiet_=0;}
    return placed_;
}
void GpuFlip::Begin(ID3D12GraphicsCommandList* cmd,const View& v){
    // The bodies as they stand at the end of this substep.
    bodyAge_+=v.dt;
    solidSlice_=(solidSlice_+1)%kSolidRing;
    auto* slice=solidBytes_+solidSlice_*kSolidBytes;
    unsigned count=0;
    const auto put=[&](const Body& b){if(count<kBodies)std::memcpy(slice+16+count++*sizeof(Body),&b,sizeof(Body));};
    for(unsigned k=0;k<hollowCount_;){
        Hollow& h=hollows_[k];
        h.age+=v.dt;
        if(h.age>=h.lasts){std::move(hollows_+k+1,hollows_+hollowCount_,hollows_+k);--hollowCount_;continue;}
        if(h.age>=0){
            Body b;
            b.kind=4;b.grip=0;
            b.x=h.x;b.y=h.y;b.z=h.z;
            b.halfX=.95f*h.radius;b.halfY=h.radius;
            b.vy=h.rise*std::sqrt(1-h.age/h.lasts);
            put(b);
        }
        ++k;
    }
    for(unsigned k=0;k<blastCount_;){
        Gas& g=blasts_[k];
        g.age+=v.dt;
        if(g.age>=g.seconds){std::move(blasts_+k+1,blasts_+blastCount_,blasts_+k);--blastCount_;continue;}
        const float t=1-g.age/g.seconds;
        Body b;
        b.x=g.x;b.y=g.y;b.z=g.z;b.grip=0;
        b.halfX=b.halfY=b.halfZ=g.radius*(1-.8f*t*t);
        b.swell=1.6f*g.radius*t/g.seconds;
        put(b);++k;
    }
    for(unsigned k=0;k<bodyCount_;++k){
        Body b=bodies_[k];
        b.x+=b.vx*bodyAge_;b.y+=b.vy*bodyAge_;b.z+=b.vz*bodyAge_;
        put(b);
    }
    std::memcpy(slice,&count,4);
    static_assert(16+kBodies*sizeof(Body)<=704&&704+64*kFields<=kSolidBytes);
    std::memcpy(slice+4,&fieldCount_,4);
    for(unsigned k=0;k<fieldCount_;++k){
        auto& f=fields_[k];
        // Where a hand that moves has got to by now.
        if(f.type==ForceField::Gather)for(int a=0;a<3;++a)f.center[a]+=f.normal[a]*v.dt;
        const float raw[12]={f.center[0],f.center[1],f.center[2],f.radius,f.direction[0],f.direction[1],f.direction[2],f.strength,
                             f.normal[0],f.normal[1],f.normal[2],f.thickness};
        const unsigned kind[4]={unsigned(f.type),0,0,0};
        std::memcpy(slice+704+64*k,raw,48);std::memcpy(slice+704+64*k+48,kind,16);
    }
    // AI_NAV_WATER_BLOB: each is let go of in one substep, and only there is a list for it.
    static_assert(960+kBlobs*sizeof(Blob)+16*kBlobs<=kSolidBytes&&sizeof(Blob)==48);
    unsigned given[2]={};
    pouring_=0;
    if(placed_&&!restart_){
        given[0]=blobCount_;given[1]=takeCount_;
        for(unsigned k=0;k<blobCount_;++k)pouring_+=blobs_[k].count;
        std::memcpy(slice+960,blobs_,blobCount_*sizeof(Blob));
        std::memcpy(slice+960+kBlobs*sizeof(Blob),takes_,takeCount_*16);
        blobCount_=takeCount_=0;
    }
    std::memcpy(slice+8,given,8);
    if(!placed_&&!restart_)return;
    Bind(cmd,v);
    cmd->SetPipelineState(pso_[KSelect].Get());
    cmd->Dispatch(1,1,1);
    Wait(cmd,v.state);
    restart_=false;
}
void GpuFlip::Seal(ID3D12GraphicsCommandList* cmd,const View& v){
    if(!placed_)return;
    Bind(cmd,v);
    cmd->SetPipelineState(pso_[KSeal].Get());
    cmd->Dispatch(1,1,1);
    Wait(cmd,v.state);
}
void GpuFlip::Run(ID3D12GraphicsCommandList* cmd,const View& v,D3D12PhaseTrace* timing){
    auto pass=[&](const char* name){if(timing)timing->Pass(name);};
    auto run=[&](Kernel k,unsigned x,unsigned y,unsigned z){cmd->SetPipelineState(pso_[k].Get());cmd->Dispatch(x,y,z);};
    auto each=[&](Kernel k,unsigned at){
        cmd->SetPipelineState(pso_[k].Get());
        cmd->ExecuteIndirect(dispatch_.Get(),1,args_.Get(),at,nullptr,0);
    };
    constexpr unsigned gx=(98+7)/8,gy=(50+7)/8;
    auto scout=[&]{
        pass("Flip/Scout");
        run(KScout,8,8,1);Wait(cmd,v.state);
        run(KSpread,8,8,1);Wait(cmd,v.state);
        ++serial_;
    };
    Bind(cmd,v);
    if(!placed_){
        run(KExchange,1,1,1);Wait(cmd,v.state);
        scout();
        carry_=0;
        return;
    }
    pass("Flip/Move");
    run(KExchange,1,1,1);
    run(KClear,(kClearFields*kGridCells/4+255)/256,1,1);
    Wait(cmd,v.state,grid_.Get());
    Fetch(cmd,v);
    each(KMove,kMoveArgs+12*ping_);
    each(KSpawn,kSpawnArgs);
    if(pouring_)run(KPour,(pouring_+63)/64,1,1);
    Wait(cmd,v.state,grid_.Get());
    pass("Flip/Grid");
    run(KTypes,gx,gy,gx);Wait(cmd,grid_.Get());
    run(KFaces,gx,gy,gx);Wait(cmd,v.state,grid_.Get());
    pass("Flip/Solve");
    Fetch(cmd,v);
    cmd->SetPipelineState(pso_[KRelax].Get());
    for(unsigned k=0;k<2*kSweeps;++k){
        cmd->SetComputeRoot32BitConstant(0,k&1u,kColour);
        cmd->ExecuteIndirect(dispatch_.Get(),1,args_.Get(),kRelaxArgs+12*(k&1u),nullptr,0);
        Wait(cmd,grid_.Get());
    }
    run(KProject,gx,gy,gx);Wait(cmd,grid_.Get());
    pass("Flip/Blend");
    each(KBlend,kMoveArgs+12*(ping_^1u));
    run(KPool,kSlots,1,1);
    Wait(cmd,v.state);
    run(KCommit,1,1,1);
    Wait(cmd,v.state);
    scout();
    ping_^=1u;moved_=false;carry_=0;
}
void GpuFlip::Capture(ID3D12GraphicsCommandList* cmd,const View& v){
    Collect();
    auto& r=readback_[next_];
    if(r.serial)return;
    auto b=Turn(v.state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->ResourceBarrier(1,&b);
    cmd->CopyBufferRegion(r.buffer.Get(),0,v.state,v.base,kHeader+kRecords);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    cmd->ResourceBarrier(1,&b);
    r.serial=GetD3D12CommandRecordingSerial();
    r.slot=GetD3D12RecordingCommandSlot();
    next_=(next_+1)%3;
}
void GpuFlip::Collect(){
    Readback* best=nullptr;
    for(auto& r:readback_)
        if(r.serial&&GetD3D12CompletedMainSubmissionFenceForSlot(r.slot,r.serial)&&(!best||r.serial>best->serial))best=&r;
    if(!best)return;
    const auto* w=static_cast<const unsigned*>(best->mapped);
    auto real=[&](unsigned at){float f;std::memcpy(&f,w+at,4);return f;};
    stats_.particles=std::min(kCapacity,w[kDraw/4+1]);
    stats_.lost=real(24);stats_.air=real(36);
    stats_.exits=w[30];stats_.killed=w[31];stats_.born=w[32];stats_.full=w[33];stats_.wetCells=w[34];
    stats_.columns=0;
    double rest=0;
    unsigned count=0;
    for(unsigned s=0;s<kSlots;++s){
        const unsigned at=(kHeader+kRecord*s)/4;
        if(!w[at])continue;
        ++stats_.columns;count+=w[at+1];rest+=real(at+8);
    }
    stats_.volume=float(double(count)*parcel_);
    std::memcpy(stats_.causes,w+44,sizeof(stats_.causes));
    const float faces=std::max(1.f,float(w[51]));
    stats_.levelKink=w[48]*.001f/faces;stats_.speedKink=w[49]*.001f/faces;stats_.rimDepth=w[50]*.001f/faces;
    stats_.aloft=w[54];stats_.landed=w[55];stats_.linger=w[58];stats_.fading=w[59];stats_.press=real(56)/std::max(.001f,real(57));
    std::memcpy(records_,w+kHeader/4,sizeof(records_));
    best_=w[40]>>14;bestWide_=(w[40]&4096u)!=0;bestClose_=(w[40]&8192u)!=0;held_=w[41];
    bestX_=int(w[42])+int(w[40]&63u);bestZ_=int(w[43])+int((w[40]>>6)&63u);
    seenX_=int(w[25]);seenZ_=int(w[26]);fresh_=true;
    const auto done=best->serial;
    for(auto& r:readback_)if(r.serial&&r.serial<=done)r.serial=0;
    if(reports_++%60==0)
        std::printf("[Flip] step=%u cell=%.3f particles=%u counted=%u columns=%u volume=%.2f air=%.2f rest=%.4f lost=%.5f full=%u wetCells=%u window=%d,%d%s score=%u/%u wall=%u rise=%u jump=%u fall=%u rim=%.2fm %.2fm/s of %.2fm x%u press=%.2f aloft=%u landed=%u linger=%u fading=%u wanted=%u refused=%u missed=%u unexplained=%u\n",
            serial_,3.f/float(perColumn_),stats_.particles,count,stats_.columns,stats_.volume,stats_.air,rest,stats_.lost,
            stats_.full,stats_.wetCells,ox_,oz_,placed_?"":" closed",held_,best_,stats_.causes[0],stats_.causes[1],stats_.causes[2],stats_.causes[3],
            stats_.levelKink,stats_.speedKink,stats_.rimDepth,w[51],stats_.press,stats_.aloft,stats_.landed,stats_.linger,stats_.fading,w[60],w[61],w[62],w[63]);
}
bool GpuFlip::Layers(int x,int z,unsigned nx,float low[2],float high[2]) const{
    if(!Live()||x<0||z<0)return false;
    const unsigned* r=records_+(unsigned(x)%kColumns+kColumns*(unsigned(z)%kColumns))*(kRecord/4);
    if(r[0]!=unsigned(x)+nx*unsigned(z)+1u||!r[2])return false;
    const auto mean=[](int sum,unsigned n){return n?float(sum)/(1024.f*float(n)):0.f;};
    const unsigned n=r[28],rest=r[2]-std::min(r[2],n);
    low[0]=mean(int(r[29]),n);low[1]=mean(int(r[30]),n);
    high[0]=mean(int(r[9])-int(r[29]),rest);high[1]=mean(int(r[10])-int(r[30]),rest);
    return true;
}

} // namespace Phys
