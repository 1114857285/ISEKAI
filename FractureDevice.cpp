#include "FractureDevice.h"
#include "CrownShader.h"
#include "Physics/PhysicsGpuWater.h"
#include "Physics/PhysicsParallel.h"
#include "Camera.h"
#include "FractureAssembly.h"
#include "RuntimeEnvironment.h"
#include "UploadManager.h"
#include "Direct3D12.h"
#include "D3D12ComputeBufferUtils.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "PrimitiveRenderer.h"
#include "RenderScene.h"
#include "StaticWorldGpuBatch.h"
#include "LegionDeviceShaders.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <array>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;
namespace Fracture {
namespace {
using Microsoft::WRL::ComPtr;
using U=std::uint32_t;
using U64=std::uint64_t;
constexpr auto owned=GpuResourceOwnerKind::FeatureOwned;
constexpr auto rw=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr U maxBodies=768,maxParts=27u*maxBodies,header=8u,fastCells=16384u;

template<typename T> void Retire(ComPtr<T>& item) {
    if (item) {
        auto* p=item.Detach();
        UnregisterGpuResource(p);
        ReleaseD3D12ObjectAfterGpuIdle(p,"FractureDevice");
    }
}
struct Buffer {
    ComPtr<ID3D12Resource> gpu;
    D3D12_RESOURCE_STATES state{};
    void* mapped=nullptr;
    ~Buffer() {
        if (mapped) gpu->Unmap(0,nullptr);
        Retire(gpu);
    }
    bool Allocate(size_t bytes,D3D12_RESOURCE_STATES first,const char* name,bool writable=true) {
        state=first;
        gpu.Attach(D3D12CreateDefaultBuffer(bytes,writable?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE,
            first,owned,name,L"Fracture.Device"));
        return gpu!=nullptr;
    }
    bool Upload(const void* data,size_t bytes,const char* name) {
        state=D3D12_RESOURCE_STATE_GENERIC_READ;
        gpu.Attach(D3D12CreateUploadBufferFromData(data,bytes,owned,name,L"Fracture.Input"));
        return gpu!=nullptr;
    }
    bool Map(bool readable=false) {
        D3D12_RANGE noRead{0,0};
        return gpu && SUCCEEDED(gpu->Map(0,readable?nullptr:&noRead,&mapped)) && mapped;
    }
    void Change(ID3D12GraphicsCommandList* cmd,D3D12_RESOURCE_STATES next) {
        if (next==state) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={gpu.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,state,next};
        cmd->ResourceBarrier(1,&b); state=next;
    }
    D3D12_GPU_VIRTUAL_ADDRESS Address() const { return gpu->GetGPUVirtualAddress(); }
};
struct Command {
    V brush; float roughness;
    V radii; U seed;
    V contact; U revision;
    V hitNormal; U retirePanel;
    U total,tileCount,bondCount,blockCount;
    V land; float landPitch;
    U nx,nz,clusterCount,capacity;
    V origin; float dt;
    U stage,firstEdit,indexCount,blockMaterial;
};
static_assert(sizeof(Command)==144 && sizeof(PrimitiveInstanceData)==208);
enum Pass {PReset,PCarve,PColumns,PGravity,PYieldSpan,PLink,PStitch,PRoot,PPropagate,PRemove,PBirth,PSimulate,PClearDraw,PEmit,PassCount};
constexpr const wchar_t* names[]={L"fracture_Reset.cso",L"fracture_Carve.cso",L"fracture_Columns.cso",L"fracture_Gravity.cso",L"fracture_YieldSpan.cso",L"fracture_Link.cso",L"fracture_Stitch.cso",L"fracture_Root.cso",L"fracture_Propagate.cso",L"fracture_Remove.cso",L"fracture_Birth.cso",L"fracture_Simulate.cso",L"fracture_ClearDraw.cso",L"fracture_Emit.cso"};
constexpr U pressurePlane=64*64,pressureVolume=64*pressurePlane;
static_assert(std::size(names)==PassCount);
struct Pipeline {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso[PassCount];
    ComPtr<ID3D12CommandSignature> draw;
    ~Pipeline(){Retire(draw);for(auto& x:pso)Retire(x);Retire(root);}
    bool Create(ID3D12Device* d,bool surface) {
        if(!d)return false;
        D3D12_INDIRECT_ARGUMENT_DESC arg{};
        arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        D3D12_COMMAND_SIGNATURE_DESC sig{};
        sig.ByteStride=sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
        sig.NumArgumentDescs=1;sig.pArgumentDescs=&arg;
        if(FAILED(d->CreateCommandSignature(&sig,nullptr,IID_PPV_ARGS(&draw))))return false;
        RegisterGpuResource(draw.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.Indirect",L"Volume");
        if(surface)return true;
        D3D12_ROOT_PARAMETER params[15]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,sizeof(Command)/4};
        static_assert(sizeof(Command)/4+14*2<=64);
        for(U i=1;i<15;++i) {
            params[i].ParameterType=i<7?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            params[i].Descriptor.ShaderRegister=i-(i<7?1:7);
        }
        D3D12_ROOT_SIGNATURE_DESC rs{};
        rs.NumParameters=15;rs.pParameters=params;
        ComPtr<ID3DBlob> data;
        if(FAILED(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&data,nullptr)) ||
            FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.Root",L"Volume");
        for(U i=0;i<PassCount;++i) {
            ComPtr<ID3DBlob> code;
            if(!LegionDevice::LoadShader(names[i],code)) {
                std::printf("[FractureGPU] missing=%ls\n",names[i]);return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();
            ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
            if(FAILED(d->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso[i])))) {
                std::printf("[FractureGPU] psoFailed=%ls\n",names[i]);return false;
            }
            RegisterGpuResource(pso[i].Get(),GpuResourceCategory::PipelineState,owned,0,"Fracture.PSO",names[i]);
        }
        return true;
    }
};

constexpr U ceilDiv(U n,U s=128u){return (n+s-1)/s;}
struct Receipt {
    Buffer inbox;
    U64 serial=0;
    int slot=-1;
    U capacity=0, revision=0;
    bool completed=false;
    bool Allocate(U count) {
        if(count<=capacity)return true;
        if(inbox.mapped)inbox.gpu->Unmap(0,nullptr);
        inbox.mapped=nullptr;
        Retire(inbox.gpu);capacity=0;
        inbox.gpu.Attach(D3D12CreateReadbackBuffer(sizeof(U)*count,owned,"Fracture.Retired",L"Volume edits"));
        if(!inbox.Map(true))return false;
        capacity=count;return true;
    }
    void Copy(ID3D12GraphicsCommandList* cmd,Buffer& src,U start,U count,U rev) {
        completed=false;revision=rev;slot=GetD3D12RecordingCommandSlot();serial=GetD3D12CommandRecordingSerial();
        src.Change(cmd,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyBufferRegion(inbox.gpu.Get(),0,src.gpu.Get(),sizeof(U)*start,sizeof(U)*count);
        src.Change(cmd,rw);
    }
    const U* Completed() {
        if(!serial)return nullptr;
        if(!completed)completed=GetD3D12CompletedMainSubmissionFenceForSlot(slot,serial)!=0;
        return completed?static_cast<const U*>(inbox.mapped):nullptr;
    }
};
} // namespace

#include "FractureShadows.inl"
#include "FractureVisibility.inl"
#include "FractureSkin.inl"

struct Device::State {
    PhaseTrace* trace=nullptr;
    struct {
        U base=0,reserved=0;
        float input=0,hostMs=0;
        bool active=false;
    } advance;
    std::unique_ptr<SkinRuntime> skin;
    Pipeline pipe;
    Command c{};
    Buffer tables[5],upload[5],parent,supported,masks,events,moving[2],args,instances,meter;
    Receipt changes,extra,stats;
    std::vector<Tile> tiles;
    std::vector<StaticWorldGpuBatch::Bin> bins;
    std::vector<PrimitiveMeshKind> kinds{PrimitiveMeshKind::Cube};
    U active=0,view=0,frames=0,draws=0,shadows=0;
    U64 recording=0,prepared=0,uploadSerial=0;
    int uploadSlot=-1;
    float age=-1,nextSample=0;
    ID3D12GraphicsCommandList* cmd=nullptr;
    bool Borrowed() const {
        return cmd && recording && GetD3D12CommandRecordingSerial()==recording &&
            IsD3D12ActiveMainRecordingList(cmd) && GetD3D12RecordingCommandSlot()>=0;
    }
    template<class T>
    bool Stage(U i,const std::vector<T>& data,const char* label) {
        T zero{};
        const size_t bytes=std::max(size_t(1),data.size())*sizeof(T);
        return upload[i].Upload(data.empty()?&zero:data.data(),bytes,label)&&
            tables[i].Allocate(bytes,D3D12_RESOURCE_STATE_COPY_DEST,label,false);
    }
    bool Create(const Topology& t,const Heightfield& h,V origin,const Skin* surface) {
        if(!t.total||t.tiles.empty()||t.work.empty()||t.bonds.size()>65535u*128u||
            !t.clusters||!h.Valid()||!Finite(origin)||!pipe.Create(GetDirect3DDevice(),surface!=nullptr))return false;
        CrownShader::Boot(" volume");
        tiles=t.tiles;
        c.tileCount=U(tiles.size());c.total=t.total;c.clusterCount=t.clusters;
        c.bondCount=U(t.bonds.size());c.blockCount=U(t.work.size());
        c.firstEdit=1;c.land=h.lower;c.landPitch=h.pitch;c.nx=h.nx;c.nz=h.nz;
        c.origin=origin;c.capacity=maxBodies;c.blockMaterial=PrimitiveMaterialFlag_BlockSurface;
        const U words=surface?2u:1u;
        if(!Stage(0,tiles,"Fracture.Tiles")||
            !Stage(2,t.bonds,"Fracture.Bonds")||!Stage(3,t.anchors,"Fracture.Anchors")||
            !Stage(4,h.heights,"Fracture.Ground")||
            !events.Allocate(4ull*(header+words*c.total),rw,"Fracture.Edits")||
            !changes.Allocate(header+words*std::min(c.total,fastCells)))return false;
        if(surface) {
            skin=std::make_unique<SkinRuntime>();
            return skin->Init(t,h,*surface)&&Stage(1,skin->assembly.CellTiles(),"Fracture.CellTiles");
        }
        return Stage(1,t.work,"Fracture.Work")&&
            parent.Allocate(4ull*c.total,rw,"Fracture.Volume")&&supported.Allocate(4ull*(c.total+pressureVolume),rw,"Fracture.Support")&&
            masks.Allocate(8ull*(c.clusterCount+pressurePlane),rw,"Fracture.Shapes")&&
            moving[0].Allocate(112ull*maxBodies,rw,"Fracture.Bodies0")&&moving[1].Allocate(112ull*maxBodies,rw,"Fracture.Bodies1")&&
            args.Allocate(20,rw,"Fracture.Args")&&instances.Allocate(maxParts*sizeof(PrimitiveInstanceData),rw,"Fracture.Instances")&&
            meter.Allocate(64,rw,"Fracture.Counters")&&
            stats.Allocate(16);
    }

    void Begin(ID3D12GraphicsCommandList* list) {
        cmd=list;recording=GetD3D12CommandRecordingSerial();
        if(!Borrowed())return;
        if(!uploadSerial) {
            for(U i=0;i<5;++i) {
                cmd->CopyBufferRegion(tables[i].gpu.Get(),0,upload[i].gpu.Get(),0,tables[i].gpu->GetDesc().Width);
                tables[i].Change(cmd,read);
            }
            uploadSerial=recording;uploadSlot=GetD3D12RecordingCommandSlot();
        } else if(uploadSlot>=0&&GetD3D12CompletedMainSubmissionFenceForSlot(uploadSlot,uploadSerial)) {
            for(auto& item:upload)Retire(item.gpu);
            uploadSlot=-1;
        }
        // A render frame may have zero simulation ticks (pause or high Hz).
        // Latch completion before this slot can receive a newer submission.
        if(skin){
            skin->Begin(*this);
            skin->pressure.Completed();
        }
        changes.Completed();extra.Completed();
        if(auto* x=stats.Completed()) {
            std::printf("[FractureGPU] sample=%u voxels=%u ground=%u wall=%u pair=%u invalid=%u moving=%u yielded=%u drawFrames=%u main=%u shadows=%u\n",
                stats.revision,x[0],x[1],x[2],x[3],x[4],x[5],x[6],frames,draws,shadows);
            stats.serial=0;
        }
    }
    void Barrier() {
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd->ResourceBarrier(1,&b);
    }

    void Bind(U dst) {
        moving[1-dst].Change(cmd,read);
        moving[dst].Change(cmd,rw);
        cmd->SetComputeRootSignature(pipe.root.Get());
        for(U i=0;i<5;++i)cmd->SetComputeRootShaderResourceView(1+i,tables[i].Address());
        cmd->SetComputeRootShaderResourceView(6,moving[1-dst].Address());
        Buffer* writes[]={&parent,&supported,&masks,&events,&moving[dst],&args,&instances,&meter};
        for(U i=0;i<8;++i)cmd->SetComputeRootUnorderedAccessView(7+i,writes[i]->Address());
    }
    void Run(Pass pass,U x,U y=1) {
        if(!x)return;
        cmd->SetComputeRoot32BitConstants(0,sizeof(Command)/4,&c,0);
        cmd->SetPipelineState(pipe.pso[pass].Get());
        cmd->Dispatch(x,y,1);Barrier();
    }
    void Lattice(Pass pass) {Run(pass,std::min(4096u,c.blockCount),ceilDiv(c.blockCount,4096));}
    void Edit(const Impact& h,bool retire) {
        c.revision=h.sequence;c.retirePanel=U(retire);
        if(skin) {
            if(!skin->Edit(*this,h)){skin->failed=true;return;}
            if(trace)trace->Pass("SelectionReadback");
            changes.Copy(cmd,events,0,header+2u*std::min(c.total,fastCells),c.revision);
            return;
        }
        c.seed=h.carve.seed;c.roughness=h.carve.roughness;c.radii=h.carve.radii;
        c.brush=h.carve.center;c.contact=h.contact;c.hitNormal=h.normal;
        Bind(active);
        Run(PReset,ceilDiv(std::max(c.clusterCount,pressureVolume)));
        Lattice(PCarve);
        Run(PColumns,8,8);
        Run(PGravity,8,8);
        Lattice(PYieldSpan);
        Lattice(PLink);
        Run(PStitch,ceilDiv(c.bondCount));
        Lattice(PRoot);
        for(c.stage=1;c.stage<=3;++c.stage)Run(PPropagate,ceilDiv(c.bondCount));
        Lattice(PRemove);
        Lattice(PBirth);
        changes.Copy(cmd,events,0,header+std::min(c.total,fastCells),c.revision);
        age=0;nextSample=.16f;c.firstEdit=0;
        frames=draws=shadows=0;
    }
    Poll Collect(Publication& out) {
        if(!changes.serial)return Poll::None;
        auto* x=changes.Completed();
        if(!x)return Poll::Waiting;
        if(x[3]||x[5]!=c.revision||x[0]>c.total||x[1]>x[0]||x[2]!=x[0]-x[1]) {
            std::printf("[FractureGPU] reject=%u count=%u cut=%u detached=%u errors=%u expected=%u\n",
                x[5],x[0],x[1],x[2],x[3],c.revision);
            return Poll::Error;
        }
        const U words=skin?2u:1u;
        const U* more=nullptr;
        if(x[0]>fastCells) {
            if(!extra.serial) {
                if(!Borrowed())return Poll::Waiting;
                if(!extra.Allocate(words*(x[0]-fastCells)))return Poll::Error;
                extra.Copy(cmd,events,header+words*fastCells,words*(x[0]-fastCells),c.revision);
                return Poll::Waiting;
            }
            more=extra.Completed();
            if(!more)return Poll::Waiting;
        }
        std::vector<Assembly::Selection> selected,standing;
        if(skin)standing.reserve(x[0]);
        Publication pub;
        pub.removed.resize(tiles.size());
        U loose=0;
        for(U i=0;i<x[0];++i) {
            const U* row=i<fastCells?x+header+i*words:more+(i-fastCells)*words;
            U value=row[0],id=value&0x7fffffffu;
            if(id>=c.total)return Poll::Error;
            loose+=value>>31;
            if(skin){
                if(skin->assembly.owners[id]){
                    selected.push_back({value,row[1]});continue;
                }
                standing.push_back({value,row[1]});
            }
            if(value>>31)++pub.detached;else ++pub.cut;
            const auto& t=*(std::upper_bound(tiles.begin(),tiles.end(),id,
                [](U id,const Tile& v){return id<v.base;})-1);
            pub.removed[t.source].push_back(id-t.base);
        }
        if(loose!=x[2])return Poll::Error;
        if(skin&&!skin->Apply(selected,standing))return Poll::Error;
        out=std::move(pub);
        if(skin)std::printf("[FractureGPU] commit=%u body=%u affected=%u cut=%u detached=%u components=%u lostBearing=%u submitted=%llu now=%llu\n",
            x[5],skin->last.body,x[0],x[1],x[2],x[4],x[6],changes.serial,recording);
        else std::printf("[FractureGPU] commit=%u removed=%u cut=%u detached=%u chips=%u falling=%u overBudget=%u bytes=%u submitted=%llu now=%llu\n",
            x[5],x[0],x[1],x[2],x[4],x[6],x[7],4*(header+std::max(std::min(c.total,fastCells),x[0])),changes.serial,recording);
        extra.serial=changes.serial=0;
        return Poll::Ready;
    }

    void Advance(float dt) {
        if(!Borrowed()||!std::isfinite(dt)||dt<=0)return;
        if(skin){skin->PlanFrame(dt);skin->Advance(changes.serial!=0);return;}
        if(age<0||age>13.1f)return;
        const U n=U(std::clamp(std::ceil(dt*120.f),1.f,16.f));
        c.dt=dt/n;
        for(U i=0;i<n;++i) {
            active=1-active;
            Bind(active);
            Run(PSimulate,ceilDiv(maxBodies,64));
        }
        age+=dt;
    }
    bool Prepare(ID3D12GraphicsCommandList* list,PrimitiveRenderer& renderer,const RenderFrameContext* camera) {
        if(!Borrowed()||cmd!=list||(!skin&&(age<0||age>13.1f)))return false;
        if(prepared==recording)return true;
        c.indexCount=renderer.PrimitiveIndexCount(kinds.front());
        if(!c.indexCount)return false;
        if(skin) {
            if(!skin->Redecorate(cmd)){skin->failed=true;return false;}
            if(!skin->Draw(*this,renderer,camera)){skin->failed=true;return false;}
            prepared=recording;++frames;
            return true;
        }
        bins.assign(1,StaticWorldGpuBatch::Bin{0,maxParts,c.indexCount});
        args.Change(cmd,rw);instances.Change(cmd,rw);
        Bind(1-active);
        Run(PClearDraw,1);
        if(age>=0&&age<=13.1f)Run(PEmit,maxBodies);
        args.Change(cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        instances.Change(cmd,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        prepared=recording;++frames;
        if(!stats.serial&&age>=0&&age>=nextSample) {
            stats.Copy(cmd,meter,0,16,c.revision);
            nextSample=nextSample<1.f?1.15f:nextSample<3.f?3.5f:nextSample<10.f?12.98f:60.f;
        }
        return true;
    }
    StaticWorldGpuBatch::Frame Batch(U which) {
        view=which;
        return {instances.gpu.Get(),args.gpu.Get(),recording,view,&view};
    }
};

Device::Device()=default;
Device::~Device()=default;
bool Device::Init(const Topology& topo,const Heightfield& land,V origin,const Skin* surface) {
    Reset();
    const auto start=std::chrono::steady_clock::now();
    auto s=std::make_unique<State>();
    const bool ok=s->Create(topo,land,origin,surface);
    std::printf("[FractureGPU] init=%d tiles=%zu cells=%u groups=%u bonds=%zu terrain=%ux%u ms=%.2f\n",
        int(ok),topo.tiles.size(),topo.total,topo.clusters,topo.bonds.size(),land.nx,land.nz,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    if(ok)state_=std::move(s);
    return ok;
}
void Device::Reset(){state_.reset();}
void Device::Trace(PhaseTrace* trace){if(state_)state_->trace=trace;}
bool Device::Available() const {return state_&&(!state_->skin||!state_->skin->failed);}
bool Device::CastDebris(V from,V unit,V half,float& distance,V& normal,U& id,float minMass) const {
    return Available()&&state_->skin&&state_->skin->assembly.Cast(from,unit,half,distance,normal,id,minMass);
}
void Device::PushDebris(V from,V unit,V half,float distance,float speed){
    if(Available()&&state_->skin)state_->skin->assembly.Push(from,unit,half,distance,speed);
}
void Device::TakeFalls(std::vector<FallEvent>& out) {
    if(!state_||!state_->skin)return;
    auto& pending=state_->skin->assembly.inbox;
    out.insert(out.end(),pending.begin(),pending.end());pending.clear();
}
bool Device::LaunchActor(U row,V foot,V impulse,float tonnes){
    return Available()&&state_->skin&&state_->skin->assembly.Launch(row,foot,impulse,tonnes);
}
bool Device::ActorFlight(U row,V& foot,V& velocity,bool& supported)const{
    return Available()&&state_->skin&&state_->skin->assembly.Flight(row,foot,velocity,supported);
}
void Device::LandActor(U row){
    if(Available()&&state_->skin)state_->skin->assembly.Land(row);
}
bool Device::AddPiece(U id,V half,const RigidPose& pose,float density,float friction){
    return Available()&&state_->skin&&state_->skin->assembly.AddPiece(id,half,pose,density,friction);
}
bool Device::PiecePose(U id,RigidPose& pose)const{
    return Available()&&state_->skin&&state_->skin->assembly.Piece(id,pose);
}
std::uint32_t Device::CellAt(U tile,V p)const{
    return Available()&&state_->skin?state_->skin->assembly.CellAt(tile,p):~0u;
}
std::uint32_t Device::Follow(U cell,V& p,V& n)const{
    return Available()&&state_->skin?state_->skin->assembly.Follow(cell,p,n):0u;
}
void Device::PushPiece(U id,V force,V at,float seconds){
    if(Available()&&state_->skin)state_->skin->assembly.PushPiece(id,force,at,seconds);
}
void Device::Fields(const Phys::ForceField* list,unsigned count){
    if(Available()&&state_->skin)state_->skin->assembly.Fields(list,count);
}
void Device::Float(const Phys::Afloat* list,unsigned count){
    if(Available()&&state_->skin&&count)state_->skin->assembly.Float(list,count);
}
void Device::DropPiece(U id){
    if(Available()&&state_->skin)state_->skin->assembly.DropPiece(id);
}
void Device::TakeCrushing(std::vector<Crush>& out) {
    out.clear();
    if(!state_||!state_->skin)return;
    auto& list=state_->skin->assembly.crushing;
    for(const auto& c:list)out.push_back({c.centre,c.half,c.ratio,c.load,c.tile});
    list.clear();
}
void Device::Bury(V eye,float seconds,std::vector<Burial>& out){
    out.clear();
    if(state_&&state_->skin){
        state_->skin->assembly.Bury(eye,seconds,out);
        state_->skin->assembly.Foresee(eye,state_->skin->gaze,seconds,out);
    }
}
void Device::TakeDepartures(std::vector<U>& tileIds) {
    tileIds.clear();
    if(state_&&state_->skin)tileIds.swap(state_->skin->assembly.departures);
}
void Device::TakeFines(std::vector<Fines>& out) {
    if(!state_||!state_->skin)return;
    auto& cloud=state_->skin->assembly.fines;
    if(out.empty())out.swap(cloud);
    else {out.insert(out.end(),cloud.begin(),cloud.end());cloud.clear();}
}
void Device::Restart(const Heightfield* initial) {
    if(!state_||!state_->skin)return;
    auto& s=*state_;
    s.skin->Reset(initial);s.c.firstEdit=1;s.c.retirePanel=2;s.c.revision=0;
    s.active=0;s.age=-1.f;s.nextSample=0.f;s.prepared=0;
    s.changes.serial=s.extra.serial=s.stats.serial=0;
    s.draws=s.shadows=s.frames=0;
}
void Device::Sight(V camera,V forward,float cone,bool allCasters) {
    if(!state_||!state_->skin)return;
    auto& d=state_->skin->data;
    state_->skin->gaze=forward;
    d.eye=camera;d.look=forward;d.cone=allCasters?-1.f:cone;
}
void Device::BeginFrame(ID3D12GraphicsCommandList* cmd){if(state_)state_->Begin(cmd);}
std::uint64_t Device::GroundAddress() const {
    return Available()&&state_->Borrowed()?state_->tables[4].Address():0;
}
void Device::Decorate(const std::vector<std::pair<U,Facing>>& of){
    if(!state_||!state_->skin)return;
    auto& to=state_->skin->redecorated;
    const auto known=[most=state_->skin->data.faceCount](const auto& a){return a.first<most;};
    if(std::all_of(of.begin(),of.end(),known))to.insert(to.end(),of.begin(),of.end());
    else std::copy_if(of.begin(),of.end(),std::back_inserter(to),known);
}
void Device::Lean(U tile,const Finish& built,const float* d){
    if(!state_||!state_->skin||tile>=state_->skin->data.tileCount)return;
    Finish f=built;
    if(d){
        const auto pack=[](float a,float b){
            const auto q=[](float v){return std::floor((std::clamp(v,-7.9f,7.9f)+8.f)*(4095.f/16.f)+.5f);};
            return q(a)+4096.f*q(b);
        };
        f.metal=pack(d[0],d[1]);f.polish=pack(d[2],d[3]);
    }
    state_->skin->leaning.emplace_back(tile,f);
}
ID3D12Resource* Device::GroundBuffer() const {
    return Available()&&state_->Borrowed()?state_->tables[4].gpu.Get():nullptr;
}
void Device::Sediment(const std::vector<Grain>& grains) {
    if(!Available()||!state_->skin)return;
    if(grains.size()>maxGrains){state_->skin->failed=true;return;}
    state_->skin->sediment=grains;
}
PressureField Device::PublishedPressure() const {
    if(!Available()||!state_->skin)return {};
    auto& skin=*state_->skin;
    if(!skin.last.radial||skin.pressure.revision!=skin.last.sequence)return {};
    return {skin.pressure.Completed(),skin.last.carve.radii.x};
}
bool Device::Terrain(const Heightfield& h,U x0,U z0,U x1,U z1,const SoilState* soil) {
    if(!Available()||!state_->Borrowed()||!state_->skin)return false;
    auto& s=*state_;
    if(s.c.nx!=h.nx||s.c.nz!=h.nz||x1>h.nx||z1>h.nz||x0>=x1||z0>=z1||
       h.heights.size()!=size_t(h.nx)*h.nz)return false;
    auto& dst=s.tables[4];
    if(s.trace)s.trace->Pass("GroundCopy");
    const size_t rowBytes=sizeof(float)*(x1-x0);
    auto slice=UploadManager::AllocateTransient(rowBytes*(z1-z0),256);
    if(!slice||!s.skin->assembly.Terrain(h,x0,z0,x1,z1,soil))return false;
    dst.Change(s.cmd,D3D12_RESOURCE_STATE_COPY_DEST);
    if(x1-x0==h.nx){
        const size_t off=h.nx*z0,bytes=rowBytes*(z1-z0);
        std::memcpy(slice.cpuAddress,h.heights.data()+off,bytes);
        s.cmd->CopyBufferRegion(dst.gpu.Get(),off*sizeof(float),slice.resource,slice.offset,bytes);
    }else for(U z=z0;z<z1;++z){
        const size_t off=z*h.nx+x0,a=(z-z0)*rowBytes;
        std::memcpy(static_cast<char*>(static_cast<void*>(slice.cpuAddress))+a,h.heights.data()+off,rowBytes);
        s.cmd->CopyBufferRegion(dst.gpu.Get(),off*sizeof(float),slice.resource,slice.offset+a,rowBytes);
    }
    dst.Change(s.cmd,read);
    ++groundRevision_;
    return true;
}
Start Device::Submit(const Impact& h,bool retire) {
    if(!Available()||!h.carve.Valid()||!Finite(h.contact)||!Finite(h.normal)||!Finite(h.travel))return Start::Unavailable;
    if(state_->changes.serial||!state_->Borrowed())return Start::Retry;
    state_->Edit(h,retire);
    return Available()?Start::Submitted:Start::Unavailable;
}
bool Device::CanPublishAfterDraw() const {
    if(!Available()||!state_->skin)return false;
    const auto& s=*state_;
    const auto& skin=*s.skin;
    // Only overlap a large stationary selection with a lightly loaded
    // solver. A targeted generation must be resolved before movement.
    if(skin.last.body||!skin.last.radial||skin.assembly.ClockState().active>480u||
       !s.changes.serial||!s.changes.completed||!skin.pressure.completed||
       !skin.pressure.serial||skin.pressure.revision!=skin.last.sequence)return false;
    const auto* entry=static_cast<const U*>(s.changes.inbox.mapped);
    return entry&&entry[0]>=1024u&&(entry[0]<=fastCells||(s.extra.serial&&s.extra.completed));
}
Poll Device::Read(Publication& p){return state_?state_->Collect(p):Poll::None;}
void Device::Tick(float dt){if(state_)state_->Advance(dt);}
Phys::FrameTime Device::PlanFrame(float wall){
    if(!Available()||!state_->skin)return {};
    return state_->skin->PlanFrame(wall);
}
void Device::AdvanceSubmitted(float dt){
    if(!Available()||!state_->skin||!state_->skin->planned)return;
    auto& s=*state_;
    auto& skin=*s.skin;
    const auto began=std::chrono::steady_clock::now();
    s.advance={skin.assembly.ClockState().steps,skin.assembly.ReservedTicks(),dt,0,true};
    skin.Advance(s.changes.serial!=0,true);
    s.advance.hostMs=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-began).count();
}
void Device::FinishSubmitted(){
    if(!state_||!state_->advance.active)return;
    auto& s=*state_;
    auto& skin=*s.skin;
    auto& a=s.advance;
    a.active=false;
    float worker=0,join=0;
    if(skin.assembly.Moving()){
        const auto began=std::chrono::steady_clock::now();
        skin.MoveResult(skin.assembly.FinishMove(worker));
        join=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-began).count();
    }
    // The worker and the residual join may overlap. Report host blocking
    // separately from work performed under the graphics frame.
    physicsMs_+=(a.hostMs+join-physicsMs_)*.08f;
    gpuStepMs_+=(float(skin.assembly.GpuStepMs())-gpuStepMs_)*.08f;
    static const bool profile=GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING",false);
    if(profile){
        const auto next=skin.assembly.ClockState();
        const U held=skin.assembly.ReservedTicks();
        std::printf("[SolverFrame] serial=%llu updates=%u tick=%u active=%u debt=%.3f input=%.3f retired=%u held=%u host=%.4f worker=%.4f join=%.4f\n",
                    s.recording,next.steps-a.base,next.steps,next.active,1000.*(next.pending+held*Dynamics::tick),
                    1000.*a.input,a.reserved-held,held,a.hostMs,worker,join);
    }
}
void Device::LoadView(bool visible){
    if(state_&&state_->skin)state_->skin->loadView=visible&&!state_->skin->assembly.loadRatio.empty();
}
PhysicsReport Device::Physics() const{
    PhysicsReport r;
    r.switchable=PhysicsWorld::Switchable();
    if(!state_||!state_->skin)return r;
    const auto& a=state_->skin->assembly;
    const auto clock=a.ClockState();
    r.mode=unsigned(a.Mode());
    r.frameMs=physicsMs_;r.gpuStepMs=r.mode?gpuStepMs_:0.f;
    r.behindMs=float(1000.*clock.pending);
    r.active=clock.active;r.bodies=a.Bodies();
    r.loadPeak=a.loadPeak;r.loadMs=a.loadMs;r.weakened=a.weakened;r.unseated=a.unseated;
    return r;
}
bool Device::PrepareDraw(ID3D12GraphicsCommandList* cmd,PrimitiveRenderer& renderer,const RenderFrameContext* camera){
    return state_&&state_->Prepare(cmd,renderer,camera);
}
unsigned Device::ReleasedCells() const {
    return state_&&state_->skin?state_->skin->assembly.material:0;
}
unsigned Device::RestEpoch() const {
    return state_&&state_->skin?state_->skin->assembly.restEpoch:0;
}
unsigned Device::RestingBodies() const {
    return state_&&state_->skin?state_->skin->assembly.restCount:0;
}
bool Device::WaterFootprint(Phys::GpuWater& water){
    if(!Available()||!state_->Borrowed()||!state_->skin)return false;
    auto& s=*state_;
    auto& owners=s.skin->owners;
    // The water raster can precede Draw/Bind on a release frame. A stale
    // owner table would leave the previous dam in place until the next hit.
    const auto& a=s.skin->assembly;
    if(a.changed&&!s.skin->UploadOwners(s.cmd))return false;
    const auto old=owners.state;
    owners.Change(s.cmd,read);
    const bool ok=water.Footprint(s.cmd,s.tables[4].Address(),s.tables[0].Address(),s.tables[1].Address(),owners.Address(),s.c.total);
    owners.Change(s.cmd,old);
    return ok;
}
void Device::WaterLoads(const Phys::WaterLoad::Grid& flow,float seconds,FloodState& state){
    if(state_&&state_->skin)state_->skin->assembly.WaterLoads(flow,seconds,state);
}
void Device::WaterFlow(bool(*sample)(void*,V,float&,V&),void* user,float seconds,WaterEntry entry,bool(*plane)(void*,V,float&,V&,V&)){
    if(state_&&state_->skin)state_->skin->assembly.Flow(sample,user,seconds,entry,plane);
}
void Device::Waders(bool(*sample)(void*,V,float&,V&),void* user,V eye,size_t limit,std::vector<Wader>& out)const{
    out.clear();
    if(!state_||!state_->skin)return;
    static thread_local std::vector<Assembly::Wader> found;
    state_->skin->assembly.Wade(sample,user,eye,limit,found);
    for(const auto& f:found)out.push_back({f.centre,f.half,{f.turn.x,f.turn.y,f.turn.z,f.turn.w},f.velocity,f.spin,f.weight});
}
void Device::VisitBodies(void(*visit)(void*,unsigned,V,float),void* user) const {
    if(visit&&state_&&state_->skin)
        state_->skin->assembly.VisitBodies([&](unsigned id,V p,float v){visit(user,id,p,v);});
}
bool Device::Shadow(const ShadowRenderContext& ctx,PrimitiveRenderer& renderer,Casters casters,bool resting) {
    if(!state_||ctx.cmd!=state_->cmd||state_->prepared!=state_->recording||!state_->Borrowed())return false;
    auto& s=*state_;
    if(!s.skin&&casters!=Casters::All)return false;
    if(casters==Casters::Moving&&!s.skin->assembly.material&&s.skin->sediment.empty())return true;
    s.view=ctx.cascadeIndex+1;
    std::uint64_t restAddress=0;
    U restWords=0;
    if(s.skin&&resting&&casters!=Casters::All){
        // Saving: bake the bodies at rest now. Every frame after: leave out
        // only bodies both baked and still at rest, so one that joined since
        // the save or woke up casts live until the next refresh.
        const auto& bits=s.skin->assembly.restBits;
        if(casters==Casters::Fixed)bakedRest_=bits;
        const size_t words=std::min(bits.size(),bakedRest_.size());
        if(words){
            auto slice=UploadManager::AllocateTransient(words*sizeof(U),256);
            if(!slice)return false;
            auto* out=static_cast<U*>(static_cast<void*>(slice.cpuAddress));
            for(size_t w=0;w<words;++w)out[w]=bits[w]&bakedRest_[w];
            restAddress=slice.gpuAddress;restWords=U(words);
        }
    }
    if(s.skin&&!s.skin->shadow.Cull(ctx,s.skin->geometry,s.skin->arguments,s.skin->bins,U(casters),restAddress,restWords))return false;
    if(s.trace)s.trace->Pass(s.view==1?"ShadowNear":s.view==2?"ShadowMid":"ShadowFar");
    bool ok=renderer.DrawStaticGpuShadows(ctx,s.skin?s.skin->shadow.View(s.recording,s.view):s.Batch(s.view),
        s.pipe.draw.Get(),s.skin?s.skin->bins:s.bins,s.kinds);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    s.shadows+=U(ok);
    return ok;
}
bool Device::Occluders(const RenderFrameContext& ctx,PrimitiveRenderer& renderer,ID3D12PipelineState* depth){
    if(!state_||!state_->skin||!depth||ctx.cmd!=state_->cmd||
       state_->prepared!=state_->recording||!state_->Borrowed())return false;
    auto& s=*state_;
    auto& skin=*s.skin;
    s.view=0;
    const StaticWorldGpuBatch::Frame prefix{skin.geometry.gpu.Get(),skin.occluders.gpu.Get(),s.recording,0,&s.view};
    return renderer.DrawStaticGpuBatches(ctx,prefix,s.pipe.draw.Get(),skin.depthBins,skin.depthKinds,nullptr,depth,true,{},nullptr,0,frontFaces_);
}
bool Device::CullCamera(const RenderFrameContext& ctx,ID3D12DescriptorHeap* depthSrv){
    if(!state_||!state_->skin||ctx.cmd!=state_->cmd||state_->prepared!=state_->recording||!state_->Borrowed())return false;
    auto& skin=*state_->skin;
    if(!skin.screen.Run(ctx,depthSrv,skin.geometry,skin.arguments,skin.shadow,
                        skin.table[1],skin.pendingFacades,state_->trace))return false;
    skin.pendingFacades=false;
    return true;
}
unsigned Device::KeptInstances() const {
    return state_&&state_->skin?state_->skin->screen.kept:~0u;
}
bool Device::Prepass(const RenderFrameContext& ctx,PrimitiveRenderer& renderer,ID3D12PipelineState* depth){
    if(!state_||!state_->skin||!depth||ctx.cmd!=state_->cmd||state_->prepared!=state_->recording||
       !state_->Borrowed()||state_->skin->pendingFacades)return false;
    auto& s=*state_;
    s.view=0;
    const bool ok=renderer.DrawStaticGpuBatches(ctx,s.skin->View(s.recording,s.view),s.pipe.draw.Get(),
        s.skin->bins,s.kinds,nullptr,depth,true,{},nullptr,0,frontFaces_);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return ok;
}
bool Device::MainTargets(const RenderFrameContext& ctx,PrimitiveRenderer& renderer,ID3D12PipelineState* pso,
                         const D3D12_CPU_DESCRIPTOR_HANDLE* targets,unsigned count){
    if(!state_||!pso||!targets||!count||ctx.cmd!=state_->cmd||state_->prepared!=state_->recording||!state_->Borrowed())return false;
    auto& s=*state_;
    if(s.skin&&s.skin->pendingFacades)return false;
    s.view=0;
    const bool ok=renderer.DrawStaticGpuBatches(ctx,s.skin?s.skin->View(s.recording,s.view):s.Batch(0),
        s.pipe.draw.Get(),s.skin?s.skin->bins:s.bins,s.kinds,nullptr,pso,false,{},targets,count,frontFaces_);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    s.draws+=U(ok);
    return ok;
}
void Device::KeepCpuPoses(bool on){
    if(state_&&state_->skin)state_->skin->cpuPoses=on;
}
const std::vector<RigidTransform>& Device::DrawingTransforms() const {
    static const std::vector<RigidTransform> empty;
    return state_&&state_->skin&&state_->skin->shown?*state_->skin->shown:empty;
}
bool Device::Main(const RenderFrameContext& ctx,PrimitiveRenderer& renderer,ID3D12PipelineState* opaque,
                  std::size_t ownerRtv) {
    if(!state_||ctx.cmd!=state_->cmd||state_->prepared!=state_->recording||!state_->Borrowed())return false;
    auto& s=*state_;
    if(s.skin&&s.skin->pendingFacades)return false;
    s.view=0;
    bool ok=renderer.DrawStaticGpuBatches(ctx,s.skin?s.skin->View(s.recording,s.view):s.Batch(0),
        s.pipe.draw.Get(),s.skin?s.skin->bins:s.bins,s.kinds,nullptr,opaque,false,{ownerRtv},nullptr,0,frontFaces_);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    s.draws+=U(ok);
    return ok;
}
} // namespace Fracture
