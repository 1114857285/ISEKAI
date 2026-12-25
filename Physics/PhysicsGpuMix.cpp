// AI_NAV_PHYSICS_MIX. See PhysicsGpuMix.h and Res/physics_mix.hlsl.
#include "PhysicsGpuMix.h"
#include "../CrownWaterPrograms.h"
#include "../Direct3D12.h"
#include "../D3D12ComputeBufferUtils.h"
#include "../D3D12PhaseTrace.h"
#include "../UploadManager.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Phys {
// Friction and bond as found on site: moist sandy soil of 30 degrees and 4 kPa,
// clean sand of 34 degrees, settled snow of a quarter of the weight of water.
//                         density  mu  cohesion viscosity tensile packed pores settles
const GpuMix::Row GpuMix::rows[Kinds]={
    /* water */            {1.00f, 0.f,   0.f,  .0004f,   .02f,  1.f,  0.f,  .45f},
    /* sand */             {1.60f, .67f,  0.f,  .0010f,   0.f,   1.f,  .85f, 2.5f},
    /* soil */             {1.70f, .55f,  4.f,  .0020f,   1.6f,  1.f,  .85f, 2.5f},
    /* snow */             {.25f,  .60f, 1.8f,  .0010f,   .7f,   .45f, 0.f,  0.f},
};
namespace {
constexpr unsigned kNodes=GpuMix::kX*GpuMix::kY*GpuMix::kZ,kGridBytes=24*kNodes,kSettled=8*GpuMix::kColumns*GpuMix::kColumns;
void Wait(ID3D12GraphicsCommandList* cmd,ID3D12Resource* r=nullptr){
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=r;
    cmd->ResourceBarrier(1,&b);
}
} // namespace

bool GpuMix::Init(){
    Release();
    auto* device=GetDirect3DDevice();
    if(!device)return false;
    D3D12_ROOT_PARAMETER p[9]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,sizeof(Constants)/4};
    for(unsigned k=0;k<3;++k){p[1+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[1+k].Descriptor={k,0};}
    for(unsigned k=0;k<4;++k){p[4+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[4+k].Descriptor={k,0};}
    p[8].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[8].Descriptor={3,0};
    const D3D12_ROOT_SIGNATURE_DESC desc{9,p,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Microsoft::WRL::ComPtr<ID3DBlob> bytes,errors;
    if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))||
       FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root_))))return false;
    static constexpr const char* names[]={"Emit","ClearGrid","Carry","Nodes"};
    static constexpr D3D_SHADER_MACRO none[]={{nullptr,nullptr}};
    for(unsigned k=0;k<Kernels;++k){
        Microsoft::WRL::ComPtr<ID3DBlob> code,messages;
        const CrownWaterPrograms::Program program{L"Res/physics_mix.hlsl",none,names[k],"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature=root_.Get();
        if(SUCCEEDED(program.Load(code,messages)))d.CS={code->GetBufferPointer(),code->GetBufferSize()};
        if(!d.CS.pShaderBytecode||FAILED(device->CreateComputePipelineState(&d,IID_PPV_ARGS(&pso_[k])))){
            std::printf("[Mix] %s: %s\n",names[k],messages?static_cast<const char*>(messages->GetBufferPointer()):"failed");
            Release();return false;
        }
    }
    const auto make=[&](std::uint64_t size,const char* tag,const wchar_t* name){
        return D3D12CreateDefaultBuffer(size,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,GpuResourceOwnerKind::FeatureOwned,tag,name);
    };
    points_.Attach(make(std::uint64_t(kPointBytes)*kPoints,"Mix.Points",L"Mix.Points"));
    for(auto& g:grid_)g.Attach(make(kGridBytes,"Mix.Grid",L"Mix.Grid"));
    settled_.Attach(make(kSettled,"Mix.Settled",L"Mix.Settled"));
    rows_.Attach(D3D12CreateUploadBufferFromData(rows,sizeof(rows),GpuResourceOwnerKind::FeatureOwned,"Mix.Rows",L"Mix.Rows"));
    if(!points_||!grid_[0]||!grid_[1]||!settled_||!rows_){Release();return false;}
    const auto toCpu=InitD3D12HeapProperties(D3D12_HEAP_TYPE_READBACK);
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=kSettled;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for(auto& b:back_){
        void* mapped=nullptr;
        if(FAILED(device->CreateCommittedResource(&toCpu,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&b.buffer)))||
           FAILED(b.buffer->Map(0,nullptr,&mapped))){Release();return false;}
        b.mapped=static_cast<const unsigned*>(mapped);
    }
    Clear();
    std::printf("[Mix] %u x %u x %u cells of %.2f m, %u points, %.0f MB\n",kX,kY,kZ,kCell,kPoints,(2.*kGridBytes+double(kPointBytes)*kPoints)/1048576.);
    return true;
}
void GpuMix::Release(){
    const auto retire=[](Resource& r){if(r){UnregisterGpuResource(r.Get());ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),"Mix");}};
    retire(points_);retire(grid_[0]);retire(grid_[1]);retire(settled_);retire(rows_);
    for(auto& b:back_){if(b.buffer)ReleaseD3D12ObjectAfterGpuIdle(b.buffer.Detach(),"Mix");b={};}
    for(auto& p:pso_)p.Reset();
    root_.Reset();used_=0;
}
void GpuMix::Clear(){
    used_=next_=0;stale_=true;idle_=0;
    orders_.clear();fields_.clear();settled.clear();
    for(auto& b:back_)b.serial=0;
}
void GpuMix::Centre(float x,float floor,float z){
    const float to[3]={x-.5f*kX*kCell,floor-4*kCell,z-.5f*kZ*kCell};
    if(used_&&std::fabs(to[0]-origin_[0])<.22f*kX*kCell&&std::fabs(to[2]-origin_[2])<.22f*kZ*kCell&&std::fabs(to[1]-origin_[1])<.25f*kY*kCell)return;
    // The points keep what they know of the grid, so it may stand anywhere.
    for(int k=0;k<3;++k)origin_[k]=kCell*std::floor(to[k]/kCell);
    stale_=true;
}
bool GpuMix::Holds(float x,float z,float margin) const {
    return x>origin_[0]+margin&&z>origin_[2]+margin&&x<origin_[0]+kX*kCell-margin&&z<origin_[2]+kZ*kCell-margin;
}
void GpuMix::Ball(Kind kind,float x,float y,float z,float radius,float cubic,const float v[3]){
    const unsigned n=unsigned(std::min(cubic/kEach,16384.f));
    if(!n)return;
    const unsigned before=orders_.empty()?0:orders_.back().upTo;
    orders_.push_back({x,y,z,std::max(.1f,radius),v[0],v[1],v[2],unsigned(kind),0,0,0,before+n});
}
void GpuMix::Block(Kind kind,float x,float y,float z,float half,float height){
    // The same counts as in Emit.
    const unsigned across=std::max(1u,unsigned(std::lround(half*2/kCell*2))),up=std::max(1u,unsigned(std::lround(height*2/kCell*2))/2);
    const unsigned before=orders_.empty()?0:orders_.back().upTo;
    orders_.push_back({x,y,z,0,0,0,0,unsigned(kind),half,.5f*height,0,before+across*across*up});
}
void GpuMix::Fields(const ForceField* list,unsigned count){fields_.assign(list,list+std::min(count,8u));}
void GpuMix::Collect(){
    for(auto& b:back_){
        if(!b.serial||!GetD3D12CompletedMainSubmissionFenceForSlot(b.slot,b.serial))continue;
        b.serial=0;
        for(unsigned k=0;k<kColumns*kColumns;++k){
            const unsigned soil=b.mapped[2*k],water=b.mapped[2*k+1];
            if(soil|water)settled.push_back({b.lower[0]+b.pitch*(b.tally[0]+int(k%kColumns)),b.lower[1]+b.pitch*(b.tally[1]+int(k/kColumns)),.001f*soil,.001f*water});
        }
    }
}
void GpuMix::Step(ID3D12GraphicsCommandList* cmd,float dt,const Land& land,D3D12PhaseTrace* timing){
    if(!root_||!(dt>0))return;
    Collect();
    if(!used_&&orders_.empty())return;
    idle_=orders_.empty()?idle_+dt:0;
    if(idle_>60){Clear();return;}
    if(timing)timing->Pass("Mix");
    Constants c{};
    std::copy_n(origin_,3,c.origin);c.dx=kCell;c.gravity=9.80665f;c.most=kPoints;
    c.landLower[0]=land.lowerX;c.landLower[1]=land.lowerZ;c.landPitch=land.pitch;c.groundY=land.groundY;c.landSize[0]=land.nx;c.landSize[1]=land.nz;
    c.tally[0]=int(std::floor((origin_[0]-land.lowerX)/land.pitch))-3;c.tally[1]=int(std::floor((origin_[2]-land.lowerZ)/land.pitch))-3;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRootShaderResourceView(1,rows_->GetGPUVirtualAddress());
    cmd->SetComputeRootShaderResourceView(2,land.heights);
    cmd->SetComputeRootShaderResourceView(8,land.flood?land.flood:land.heights);
    c.flood[0]=land.depth;c.flood[1]=land.u;c.flood[2]=land.w;c.flood[3]=land.flood?1u:0u;
    std::copy_n(rain_,4,c.rain);
    cmd->SetComputeRootUnorderedAccessView(4,points_->GetGPUVirtualAddress());
    cmd->SetComputeRootUnorderedAccessView(6,settled_->GetGPUVirtualAddress());
    const unsigned steps=std::clamp(unsigned(std::ceil(dt*89.f)),1u,2u);
    c.dt=std::min(dt,1.f/45.f)/steps;
    const auto send=[&](const void* data,std::size_t size,unsigned slot){
        auto u=UploadManager::AllocateTransient(std::max<std::size_t>(size,16),256);
        if(!u)return false;
        std::memcpy(u.cpuAddress,data,size);
        cmd->SetComputeRootShaderResourceView(slot,u.gpuAddress);
        return true;
    };
    const auto bind=[&](unsigned write){
        cmd->SetComputeRootUnorderedAccessView(5,grid_[write]->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(7,grid_[write^1]->GetGPUVirtualAddress());
    };
    bind(write_);
    if(!orders_.empty()&&send(orders_.data(),orders_.size()*sizeof(Order),3)){
        const unsigned all=std::min(orders_.back().upTo,kPoints);
        c.first=next_;c.count=all;c.fields=unsigned(orders_.size());c.serial=++serial_;
        cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
        cmd->SetPipelineState(pso_[Emit].Get());
        cmd->Dispatch((all+63)/64,1,1);
        Wait(cmd,points_.Get());
        next_=(next_+all)%kPoints;
        used_=std::min(kPoints,std::max(used_,used_+all));
        orders_.clear();
    }
    std::vector<float> raw(16*std::max<std::size_t>(1,fields_.size()));
    for(std::size_t k=0;k<fields_.size();++k){
        const auto& f=fields_[k];
        const float v[12]={f.center[0],f.center[1],f.center[2],f.radius,f.direction[0],f.direction[1],f.direction[2],f.strength,f.normal[0],f.normal[1],f.normal[2],f.thickness};
        const unsigned kind[4]={unsigned(f.type),0,0,0};
        std::memcpy(&raw[16*k],v,48);std::memcpy(&raw[16*k+12],kind,16);
    }
    if(!send(raw.data(),raw.size()*4,3))return;
    c.fields=unsigned(fields_.size());c.first=0;c.count=used_;
    constexpr unsigned passes=6;
    for(unsigned s=0;s<steps;++s)for(unsigned k=0;k<passes;++k){
        c.flags=(k?0u:1u)|(stale_?2u:0u)|(land.raised?4u:0u);c.serial=++serial_;
        stale_=false;
        cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
        bind(write_);
        cmd->SetPipelineState(pso_[ClearGrid].Get());
        cmd->Dispatch((kNodes*3/2+63)/64,1,1);
        Wait(cmd);
        cmd->SetPipelineState(pso_[Carry].Get());
        cmd->Dispatch((used_+63)/64,1,1);
        Wait(cmd);
        cmd->SetPipelineState(pso_[Nodes].Get());
        cmd->Dispatch(kX/4,kY/4,kZ/4);
        Wait(cmd);
        write_^=1;
    }
    // What came to rest, for the ground and the flood.
    Back* b=nullptr;
    for(auto& r:back_)if(!r.serial)b=&r;
    if(b){
        auto turn=[&](D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){const auto x=InitResourceBarrier(settled_.Get(),from,to);cmd->ResourceBarrier(1,&x);};
        turn(D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyBufferRegion(b->buffer.Get(),0,settled_.Get(),0,kSettled);
        turn(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        auto zero=UploadManager::AllocateTransient(kSettled,256);
        if(zero){std::memset(zero.cpuAddress,0,kSettled);cmd->CopyBufferRegion(settled_.Get(),0,zero.resource,zero.offset,kSettled);}
        turn(D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        b->slot=GetD3D12RecordingCommandSlot();b->serial=GetD3D12CommandRecordingSerial();
        std::copy_n(c.tally,2,b->tally);b->lower[0]=land.lowerX;b->lower[1]=land.lowerZ;b->pitch=land.pitch;
    }
}
} // namespace Phys
