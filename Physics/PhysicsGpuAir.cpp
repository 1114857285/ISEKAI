// AI_NAV_PHYSICS_AIR. See PhysicsGpuAir.h and Res/physics_air.hlsl.
#include "PhysicsGpuAir.h"
#include "../CrownWaterPrograms.h"
#include "../Direct3D12.h"
#include "../D3D12ComputeBufferUtils.h"
#include "../Camera.h"
#include "../D3D12PhaseTrace.h"
#include "../FrameBuffer.h"
#include "../RenderFrameContext.h"
#include "../UploadManager.h"
#include "PhysicsParallel.h"
#include <DirectXMath.h>
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace Phys {
namespace {
using namespace DirectX;
constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto writable=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr DXGI_FORMAT formats[]={
    DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R16G16B16A16_FLOAT,
    DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32_FLOAT,
    DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16_FLOAT,DXGI_FORMAT_R16_FLOAT,DXGI_FORMAT_R8G8B8A8_UNORM};
struct ViewConstants {
    XMFLOAT4X4 back;
    float eye[3],dx,origin[3],clock,n[3],grain,sun[3],exposure,screen[4],lens[2],zoom[2];
    float season[4],ground,lives,pad[2];
};
static_assert(sizeof(ViewConstants)==192);
constexpr D3D_SHADER_MACRO none[]={{nullptr,nullptr}};
CrownWaterPrograms::Program Program(const wchar_t* file,const char* name,const char* profile){
    return {file,none,name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
void Wait(ID3D12GraphicsCommandList* cmd,ID3D12Resource* r=nullptr){
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=r;
    cmd->ResourceBarrier(1,&b);
}
} // namespace

bool GpuAir::Init(){
    Release();
    auto* device=GetDirect3DDevice();
    if(!device)return false;
    // b0; t0..t5 one table each; t8, t9 buffers; u0..u2 one table each; u3 buffer.
    D3D12_ROOT_PARAMETER p[14]{};
    D3D12_DESCRIPTOR_RANGE range[9]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,sizeof(Constants)/4};
    for(unsigned k=0;k<9;++k){
        const bool write=k>=6;
        range[k]={write?D3D12_DESCRIPTOR_RANGE_TYPE_UAV:D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,write?k-6:k,0,0};
        p[1+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[1+k].DescriptorTable={1,&range[k]};
    }
    p[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[10].Descriptor={8,0};
    p[11].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[11].Descriptor={9,0};
    p[12].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[12].Descriptor={3,0};
    p[13].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[13].Descriptor={10,0};
    D3D12_STATIC_SAMPLER_DESC s[3]{};
    for(unsigned k=0;k<3;++k){
        s[k].Filter=k==2?D3D12_FILTER_MIN_MAG_MIP_POINT:D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s[k].AddressU=s[k].AddressV=s[k].AddressW=k==1?D3D12_TEXTURE_ADDRESS_MODE_WRAP:D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s[k].MaxLOD=D3D12_FLOAT32_MAX;s[k].MaxAnisotropy=1;s[k].ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        s[k].ShaderRegister=k;s[k].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    }
    const auto make=[&](const D3D12_ROOT_SIGNATURE_DESC& desc,Microsoft::WRL::ComPtr<ID3D12RootSignature>& to){
        Microsoft::WRL::ComPtr<ID3DBlob> bytes,errors;
        return SUCCEEDED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))&&
            SUCCEEDED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&to)));
    };
    if(!make({14,p,3,s,D3D12_ROOT_SIGNATURE_FLAG_NONE},root_))return false;
    static constexpr const char* names[]={"Open","Advect","Feed","Diverge","Relax","Project","Curl","Pool","Shade","Grain"};
    static_assert(std::size(names)==KernelCount);
    const auto fail=[&](const char* what,ID3DBlob* text){
        std::printf("[Air] %s: %s\n",what,text?static_cast<const char*>(text->GetBufferPointer()):"failed");
        Release();return false;
    };
    for(unsigned k=0;k<KernelCount;++k){
        Microsoft::WRL::ComPtr<ID3DBlob> code,messages;
        if(FAILED(Program(L"Res/physics_air.hlsl",names[k],"cs_5_1").Load(code,messages)))return fail(names[k],messages.Get());
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature=root_.Get();d.CS={code->GetBufferPointer(),code->GetBufferSize()};
        if(FAILED(device->CreateComputePipelineState(&d,IID_PPV_ARGS(&pso_[k]))))return fail(names[k],nullptr);
    }
    // The picture: 40 constants and eight textures.
    D3D12_DESCRIPTOR_RANGE all{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,8,0,0,0};
    D3D12_ROOT_PARAMETER q[2]{};
    q[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;q[0].Descriptor={0,0};
    q[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;q[1].DescriptorTable={1,&all};q[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    if(!make({2,q,3,s,D3D12_ROOT_SIGNATURE_FLAG_NONE},view_))return fail("view",nullptr);
    Microsoft::WRL::ComPtr<ID3DBlob> vs,ps[3],messages;
    constexpr auto file=L"Res/physics_air_view.hlsl";
    if(FAILED(Program(file,"ScreenVS","vs_5_1").Load(vs,messages)))return fail("ScreenVS",messages.Get());
    if(FAILED(Program(file,"MarchPS","ps_5_1").Load(ps[0],messages)))return fail("MarchPS",messages.Get());
    if(FAILED(Program(file,"LayPS","ps_5_1").Load(ps[1],messages)))return fail("LayPS",messages.Get());
    if(FAILED(Program(file,"HazePS","ps_5_1").Load(ps[2],messages)))return fail("HazePS",messages.Get());
    D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
    g.pRootSignature=view_.Get();
    g.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
    g.PS={ps[0]->GetBufferPointer(),ps[0]->GetBufferSize()};
    g.BlendState=InitDefaultBlendDesc();g.SampleMask=UINT_MAX;g.SampleDesc.Count=1;
    g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    g.NumRenderTargets=2;g.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;g.RTVFormats[1]=DXGI_FORMAT_R32_FLOAT;
    if(FAILED(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&march_))))return fail("march",nullptr);
    g.PS={ps[1]->GetBufferPointer(),ps[1]->GetBufferSize()};
    g.NumRenderTargets=1;g.RTVFormats[1]=DXGI_FORMAT_UNKNOWN;
    auto& blend=g.BlendState.RenderTarget[0];
    blend.BlendEnable=TRUE;blend.SrcBlend=D3D12_BLEND_ONE;blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
    blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
    if(FAILED(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&lay_))))return fail("lay",nullptr);
    g.PS={ps[2]->GetBufferPointer(),ps[2]->GetBufferSize()};
    blend.DestBlend=blend.SrcBlendAlpha=blend.DestBlendAlpha=D3D12_BLEND_ONE;blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&haze_))))return fail("haze",nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,kHeap,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    if(FAILED(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&heap_))))return fail("heap",nullptr);
    heap={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
    if(FAILED(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&rtv_))))return fail("targets",nullptr);
    step_=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto local=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    std::uint64_t bytes=0;
    for(unsigned k=0;k<TextureCount;++k){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        d.Width=kX;d.Height=kY;d.DepthOrArraySize=kZ;
        if(k==Shade){d.Width/=2;d.Height/=2;d.DepthOrArraySize/=2;}
        if(k==Most){d.Width/=kPool;d.Height/=kPool;d.DepthOrArraySize/=kPool;}
        if(k==Noise)d.Width=d.Height=d.DepthOrArraySize=64;
        d.MipLevels=1;d.Format=formats[k];d.SampleDesc.Count=1;
        d.Flags=k==Solid?D3D12_RESOURCE_FLAG_NONE:D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&d,readable,nullptr,IID_PPV_ARGS(&texture_[k]))))return fail("texture",nullptr);
        texture_[k]->SetName(L"Air");
        state_[k]=readable;
        bytes+=device->GetResourceAllocationInfo(0,1,&d).SizeInBytes;
        auto h=heap_->GetCPUDescriptorHandleForHeapStart();h.ptr+=size_t(2*k)*step_;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=d.Format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture3D.MipLevels=1;
        device->CreateShaderResourceView(texture_[k].Get(),&srv,h);
        if(k==Solid)continue;
        h.ptr+=step_;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format=d.Format;uav.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE3D;uav.Texture3D.WSize=d.DepthOrArraySize;
        device->CreateUnorderedAccessView(texture_[k].Get(),nullptr,&uav,h);
    }
    report_.Attach(D3D12CreateDefaultBuffer(kReport,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        GpuResourceOwnerKind::FeatureOwned,"Air.Report",L"Air.Report"));
    if(!report_)return fail("report",nullptr);
    const auto toCpu=InitD3D12HeapProperties(D3D12_HEAP_TYPE_READBACK);
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=kReport;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for(auto& b:back_){
        void* mapped=nullptr;
        if(FAILED(device->CreateCommittedResource(&toCpu,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&b.buffer)))||
           FAILED(b.buffer->Map(0,nullptr,&mapped)))return fail("readback",nullptr);
        b.mapped=static_cast<const unsigned*>(mapped);
    }
    stone_.assign(size_t(kX)*kY*kZ,0);cold_.assign(size_t(2)*kX*kZ,0);
    Clear();
    std::printf("[Air] %u x %u x %u cells, %.0f MB\n",kX,kY,kZ,bytes/1048576.);
    return true;
}
void GpuAir::Release(){
    const auto retire=[](Resource& r){if(r)ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),"Air");};
    for(auto& t:texture_)retire(t);
    for(auto& b:back_){retire(b.buffer);b={};}
    for(auto& h:half_)retire(h);
    retire(report_);
    if(heap_)ReleaseD3D12ObjectAfterGpuIdle(heap_.Detach(),"Air");
    if(rtv_)ReleaseD3D12ObjectAfterGpuIdle(rtv_.Detach(),"Air");
    for(auto& p:pso_)p.Reset();
    march_.Reset();lay_.Reset();root_.Reset();view_.Reset();
    halfW_=halfH_=0;grained_=false;live_=false;
}
void GpuAir::Clear(){
    live_=false;begin_=true;idle_=0;filled_=0;slice_=0;
    sources_.clear();streams_.clear();burnt_.clear();pool_.clear();
    for(auto& b:back_)b.serial=0;
}
void GpuAir::Centre(float x,float floor,float z,float cell){
    want_[0]=x;want_[1]=floor;want_[2]=z;asked_=cell;
}
void GpuAir::Turn(ID3D12GraphicsCommandList* cmd,unsigned t,D3D12_RESOURCE_STATES to){
    if(state_[t]==to)return;
    const auto b=InitResourceBarrier(texture_[t].Get(),state_[t],to);
    cmd->ResourceBarrier(1,&b);state_[t]=to;
}
void GpuAir::Table(ID3D12GraphicsCommandList* cmd,unsigned root,unsigned t,bool write){
    Turn(cmd,t,write?writable:readable);
    auto h=heap_->GetGPUDescriptorHandleForHeapStart();
    h.ptr+=size_t(2*t+(write?1:0))*step_;
    cmd->SetComputeRootDescriptorTable(root,h);
}
void GpuAir::FillWalls(ID3D12GraphicsCommandList* cmd){
    // All of it after the window has moved, then an eighth of it per step.
    constexpr unsigned slab=16;
    const unsigned first=filled_<kZ?0:slice_*slab,count=filled_<kZ?kZ:slab;
    if(walls_)Parallel(count,2,[&](std::size_t,std::size_t a,std::size_t b){
        for(std::size_t s=a;s<b;++s){
            const unsigned k=first+unsigned(s);
            std::uint8_t column[kY];
            for(unsigned i=0;i<kX;++i){
                std::fill_n(column,kY,std::uint8_t(0));
                walls_(origin_[0]+cell_*(i+.5f),origin_[2]+cell_*(k+.5f),origin_[1]+.5f*cell_,cell_,column);
                for(unsigned j=0;j<kY;++j)stone_[i+kX*(j+std::size_t(kY)*k)]=column[j];
                auto* below=&cold_[2*(i+std::size_t(kX)*k)];
                below[0]=chill_?std::min(0.f,chill_(origin_[0]+cell_*(i+.5f),origin_[2]+cell_*(k+.5f))):0.f;
                below[1]=float(std::find(column,column+kY,std::uint8_t(0))-column);
            }
        }
    });
    constexpr unsigned pitch=(kX+255u)&~255u;
    auto slice=UploadManager::AllocateTransient(std::size_t(pitch)*kY*count,512);
    if(!slice)return;
    for(unsigned k=0;k<count;++k)for(unsigned j=0;j<kY;++j)
        std::memcpy(reinterpret_cast<std::uint8_t*>(slice.cpuAddress)+std::size_t(pitch)*(j+std::size_t(kY)*k),stone_.data()+kX*(j+std::size_t(kY)*(first+k)),kX);
    Turn(cmd,Solid,D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{slice.resource,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},to{texture_[Solid].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    from.PlacedFootprint={slice.offset,{DXGI_FORMAT_R8_UNORM,kX,kY,count,pitch}};
    cmd->CopyTextureRegion(&to,0,0,first,&from,nullptr);
    if(filled_<kZ)filled_=kZ;else slice_=(slice_+1)%(kZ/slab);
}

void GpuAir::Collect(){
    Back* best=nullptr;
    for(;;){
        best=nullptr;
        // Every report is read, oldest first: each holds its own share of what burned.
        for(auto& b:back_)if(b.serial&&GetD3D12CompletedMainSubmissionFenceForSlot(b.slot,b.serial)&&(!best||b.serial<best->serial))best=&b;
        if(!best)return;
        const auto* w=best->mapped;
        const float mj=w[0]*.001f;
        if(mj>.01f){
            const auto at=[&](unsigned k){return best->origin[k]+best->cell*(16.f*float(w[1+k])/std::max(1.f,float(w[0]))+.5f);};
            burnt_.push_back({mj,at(0),at(1),at(2)});
        }
        pool_.assign(w+4,w+4+2*kCells);
        std::copy_n(best->origin,3,seen_);
        best->serial=0;
        unsigned any=0;
        for(unsigned k=0;k<kCells;++k){
            const unsigned v=pool_[2*k+1]>>16;
            any|=(v>>11)>1||(v&2047u)>68u||(v&2047u)<61u;
        }
        if(any)idle_=0;
    }
}
bool GpuAir::Burnt(Burn& out){
    if(burnt_.empty())return false;
    out=burnt_.back();burnt_.pop_back();
    return true;
}
float GpuAir::Kelvin(float x,float y,float z) const {
    if(!live_||pool_.empty())return 0;
    const float side=cell_*kPool;
    const int i=int(std::floor((x-seen_[0])/side)),j=int(std::floor((y-seen_[1])/side)),k=int(std::floor((z-seen_[2])/side));
    if(i<0||j<0||k<0||i>=int(kX/kPool)||j>=int(kY/kPool)||k>=int(kZ/kPool))return 0;
    return Warmth(unsigned(i),unsigned(j),unsigned(k));
}
void GpuAir::Wind(float x,float y,float z,float out[3]) const {
    out[0]=out[1]=out[2]=0;
    if(!live_||pool_.empty())return;
    const float side=cell_*kPool;
    const int i=int(std::floor((x-seen_[0])/side)),j=int(std::floor((y-seen_[1])/side)),k=int(std::floor((z-seen_[2])/side));
    if(i<0||j<0||k<0||i>=int(kX/kPool)||j>=int(kY/kPool)||k>=int(kZ/kPool))return;
    const unsigned* w=&pool_[2*(i+kX/kPool*(j+kY/kPool*k))];
    using PackedVector::XMConvertHalfToFloat;
    out[0]=XMConvertHalfToFloat(std::uint16_t(w[0]));out[1]=XMConvertHalfToFloat(std::uint16_t(w[0]>>16));out[2]=XMConvertHalfToFloat(std::uint16_t(w[1]));
}
unsigned GpuAir::Glow(float* out,unsigned most) const {
    if(!live_||pool_.empty())return 0;
    // By 4 x 3 x 4 regions of the window; the brightest first.
    constexpr unsigned gx=4,gy=3,gz=4;
    struct Spot {float w=0,x=0,y=0,z=0;} spots[gx*gy*gz];
    const float side=cell_*kPool;
    for(unsigned k=0;k<kZ/kPool;++k)for(unsigned j=0;j<kY/kPool;++j)for(unsigned i=0;i<kX/kPool;++i){
        const float t=Warmth(i,j,k);
        if(t<500)continue;
        const float w=std::pow((t+288.f)/1500.f,4.f);
        auto& s=spots[i*gx/(kX/kPool)+gx*(j*gy/(kY/kPool)+gy*(k*gz/(kZ/kPool)))];
        s.w+=w;s.x+=w*(i+.5f);s.y+=w*(j+.5f);s.z+=w*(k+.5f);
    }
    std::sort(std::begin(spots),std::end(spots),[](const Spot& a,const Spot& b){return a.w>b.w;});
    unsigned n=0;
    for(;n<most&&n<std::size(spots)&&spots[n].w>.05f;++n){
        const auto& s=spots[n];
        out[4*n]=seen_[0]+side*s.x/s.w;out[4*n+1]=seen_[1]+side*s.y/s.w;out[4*n+2]=seen_[2]+side*s.z/s.w;
        out[4*n+3]=s.w*side*side*side*.02f;
    }
    return n;
}

void GpuAir::Step(ID3D12GraphicsCommandList* cmd,float dt,const float sun[3],D3D12PhaseTrace* timing){
    if(!root_||!(dt>0))return;
    Collect();
    const bool asked=!sources_.empty()||!streams_.empty()||kept_;
    kept_=false;
    if(!live_&&!asked)return;
    idle_=asked?0:idle_+dt;
    if(idle_>2.5f){Clear();return;}
    const unsigned n[3]={kX,kY,kZ};
    shift_[0]=shift_[1]=shift_[2]=0;
    if(!live_){
        live_=true;begin_=true;cell_=asked_;
        const float side=cell_*kPool;
        for(unsigned k=0;k<3;++k)origin_[k]=side*std::floor((want_[k]-(k==1?2.4f:.5f*n[k]*cell_))/side);
        filled_=0;
    }else{
        // The window follows in steps of whole blocks once its middle is a
        // sixth of its width off.
        const int limit[3]={int(kX/6),int(kY/5),int(kZ/6)};
        for(unsigned k=0;k<3;++k){
            const float off=(want_[k]-(k==1?2.4f:.5f*n[k]*cell_)-origin_[k])/cell_;
            if(std::fabs(off)<=float(limit[k]))continue;
            int cells=int(off/kPool)*int(kPool);
            cells=std::clamp(cells,-int(n[k]),int(n[k]));
            shift_[k]=cells;origin_[k]+=cells*cell_;filled_=0;
        }
    }
    if(timing)timing->Pass("Air/Walls");
    FillWalls(cmd);
    dt=std::min(dt,1.f/30.f);
    clock_+=dt;
    // Sources that share a cell become one: no two threads write the same one.
    struct Packed {unsigned cell;float gas,vapour,steam,soot,heat;};
    std::unordered_map<unsigned,Packed> cells;
    for(const auto& s:sources_){
        const float r=std::max(.5f,s.spread/cell_);
        const float c[3]={(s.x-origin_[0])/cell_-.5f,(s.y-origin_[1])/cell_-.5f,(s.z-origin_[2])/cell_-.5f};
        const int reach=int(std::ceil(r));
        float all=0;
        for(int pass=0;pass<2;++pass)
        for(int k=-reach;k<=reach;++k)for(int j=-reach;j<=reach;++j)for(int i=-reach;i<=reach;++i){
            const int x=int(std::floor(c[0]+.5f))+i,y=int(std::floor(c[1]+.5f))+j,z=int(std::floor(c[2]+.5f))+k;
            if(x<0||y<0||z<0||x>=int(kX)||y>=int(kY)||z>=int(kZ))continue;
            const float d=std::hypot(x-c[0],y-c[1],z-c[2]),w=std::max(0.f,1-d/(r+.6f));
            if(w<=0||stone_[x+kX*(y+std::size_t(kY)*z)])continue;
            if(!pass){all+=w;continue;}
            const unsigned id=unsigned(x)|unsigned(y)<<10|unsigned(z)<<20;
            auto& to=cells.try_emplace(id,Packed{id,0,0,0,0,0}).first->second;
            const float f=w/all;
            to.gas+=f*s.gas;to.vapour+=f*s.vapour;to.steam+=f*s.steam;to.soot+=f*s.soot;to.heat+=f*s.heat;
        }
    }
    sources_.clear();
    auto list=UploadManager::AllocateTransient(std::max<std::size_t>(1,cells.size())*sizeof(Packed),256);
    auto winds=UploadManager::AllocateTransient(8*sizeof(Stream),256);
    auto below=UploadManager::AllocateTransient(cold_.size()*4,256);
    if(!list||!winds||!below)return;
    std::memcpy(below.cpuAddress,cold_.data(),cold_.size()*4);
    {auto* to=static_cast<Packed*>(static_cast<void*>(list.cpuAddress));for(const auto& [_,c]:cells)*to++=c;}
    std::memcpy(winds.cpuAddress,streams_.data(),streams_.size()*sizeof(Stream));

    Constants c{};
    std::copy_n(origin_,3,c.origin);c.dx=cell_;
    std::copy_n(shift_,3,c.shift);c.dt=dt;
    c.n[0]=kX;c.n[1]=kY;c.n[2]=kZ;c.sources=unsigned(cells.size());
    c.streams=unsigned(streams_.size());c.clock=clock_;c.flags=begin_?1u:0u;
    std::copy_n(sun,3,c.sun);
    ID3D12DescriptorHeap* heaps[]={heap_.Get()};
    cmd->SetDescriptorHeaps(1,heaps);
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
    cmd->SetComputeRootShaderResourceView(10,list.gpuAddress);
    cmd->SetComputeRootShaderResourceView(11,winds.gpuAddress);
    cmd->SetComputeRootShaderResourceView(13,below.gpuAddress);
    cmd->SetComputeRootUnorderedAccessView(12,report_->GetGPUVirtualAddress());
    const auto run=[&](Kernel k,unsigned x,unsigned y,unsigned z){cmd->SetPipelineState(pso_[k].Get());cmd->Dispatch(x,y,z);};
    constexpr unsigned gx=kX/8,gy=kY/8,gz=kZ/4;
    enum:unsigned{T0=1,U0=7};
    Grain(cmd);
    if(timing)timing->Pass("Air/Advect");
    // The speed ends where it began, in the first of its two; the mixture changes place.
    constexpr unsigned a=0,b=1;
    const unsigned from=air_,to=air_^1u;
    run(KOpen,1,1,1);Wait(cmd,report_.Get());
    Table(cmd,T0+3,Solid,false);
    Table(cmd,T0,Speed+a,false);Table(cmd,T0+1,Mix+from,false);Table(cmd,T0+2,Spin,false);
    Table(cmd,U0,Speed+b,true);Table(cmd,U0+1,Mix+to,true);Table(cmd,U0+2,Swell,true);
    run(KAdvect,gx,gy,gz);
    if(!cells.empty()){Wait(cmd);run(KFeed,(unsigned(cells.size())+63)/64,1,1);}
    if(timing)timing->Pass("Air/Pressure");
    Table(cmd,T0,Speed+b,false);Table(cmd,T0+5,Swell,false);Table(cmd,U0+2,Div,true);
    run(KDiverge,gx,gy,gz);
    Table(cmd,T0+5,Div,false);
    constexpr unsigned sweeps=26;
    for(unsigned s=0;s<sweeps;++s){
        if(s<2)cmd->SetComputeRoot32BitConstant(0,s,15);
        Table(cmd,T0+4,Press+press_,false);Table(cmd,U0+2,Press+(press_^1u),true);
        run(KRelax,gx,gy,gz);press_^=1u;
    }
    if(timing)timing->Pass("Air/Project");
    Table(cmd,T0+4,Press+press_,false);Table(cmd,U0,Speed+a,true);
    run(KProject,gx,gy,gz);
    Table(cmd,T0,Speed+a,false);Table(cmd,U0,Spin,true);
    run(KCurl,gx,gy,gz);
    air_=to;
    Table(cmd,T0,Speed,false);Table(cmd,T0+1,Mix+air_,false);
    if(timing)timing->Pass("Air/Report");
    Table(cmd,U0+2,Most,true);
    run(KPool,kX/16,(kY/4+3)/4,kZ/16);
    Table(cmd,U0+2,Shade,true);
    run(KShade,kX/8,kY/8,kZ/8);
    Turn(cmd,Most,readable);Turn(cmd,Shade,readable);Turn(cmd,Spin,readable);
    streams_.clear();
    begin_=false;++serial_;
    auto& r=back_[at_];
    if(!r.serial){
        D3D12_RESOURCE_BARRIER t=InitResourceBarrier(report_.Get(),writable,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1,&t);
        cmd->CopyBufferRegion(r.buffer.Get(),0,report_.Get(),0,kReport);
        std::swap(t.Transition.StateBefore,t.Transition.StateAfter);
        cmd->ResourceBarrier(1,&t);
        r.serial=GetD3D12CommandRecordingSerial();r.slot=GetD3D12RecordingCommandSlot();
        std::copy_n(origin_,3,r.origin);r.cell=cell_;
        at_=(at_+1)%kFrames;
    }
}

bool GpuAir::Targets(unsigned w,unsigned h){
    if(half_[0]&&w==halfW_&&h==halfH_)return true;
    auto* device=GetDirect3DDevice();
    for(auto& r:half_)if(r)ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),"Air.Half");
    const auto local=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    const auto step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for(unsigned k=0;k<2;++k){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;
        d.Format=k?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R16G16B16A16_FLOAT;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&d,readable,nullptr,IID_PPV_ARGS(&half_[k]))))return false;
        auto at=rtv_->GetCPUDescriptorHandleForHeapStart();at.ptr+=size_t(k)*step;
        device->CreateRenderTargetView(half_[k].Get(),nullptr,at);
    }
    halfW_=w;halfH_=h;
    return true;
}
// The noise that both pictures are drawn with, once. The root signature and the heap are set.
void GpuAir::Grain(ID3D12GraphicsCommandList* cmd){
    if(grained_)return;
    grained_=true;
    Table(cmd,7,Noise,true);
    cmd->SetPipelineState(pso_[KGrain].Get());cmd->Dispatch(16,16,16);
    Turn(cmd,Noise,readable);
}
bool GpuAir::Aim(const RenderFrameContext& ctx,ID3D12Resource* depth,unsigned width,unsigned height,const float sun[3],float clock,const Season& season){
    auto* cmd=ctx.cmd;
    auto* device=GetDirect3DDevice();
    const unsigned slot=GetD3D12RecordingCommandSlot()&3u,first=2*TextureCount+8*slot;
    const auto place=[&](unsigned k){auto h=heap_->GetCPUDescriptorHandleForHeapStart();h.ptr+=size_t(first+k)*step_;return h;};
    const auto volume=[&](unsigned k,unsigned t){
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=formats[t];srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture3D.MipLevels=1;
        device->CreateShaderResourceView(texture_[t].Get(),&srv,place(k));
    };
    volume(0,Speed);volume(1,Mix+air_);volume(2,Shade);volume(3,Most);volume(4,Noise);
    for(unsigned k=0;k<3;++k){
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=k==0?DXGI_FORMAT_R24_UNORM_X8_TYPELESS:k==1?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(k==0?depth:half_[k-1].Get(),&srv,place(5+k));
    }
    ViewConstants v{};
    XMMATRIX look=ctx.camera->mViewMatrix;
    look.r[3]=XMVectorSet(0,0,0,1);
    XMStoreFloat4x4(&v.back,XMMatrixInverse(nullptr,look**ctx.projection));
    XMFLOAT4X4 lens;XMStoreFloat4x4(&lens,*ctx.projection);
    v.eye[0]=ctx.cameraPosition.x;v.eye[1]=ctx.cameraPosition.y;v.eye[2]=ctx.cameraPosition.z;
    v.dx=cell_;std::copy_n(origin_,3,v.origin);v.clock=clock;
    v.n[0]=float(kX);v.n[1]=float(kY);v.n[2]=float(kZ);v.grain=1.f/(18.f*cell_);
    const float l=std::max(1.e-4f,std::sqrt(sun[0]*sun[0]+sun[1]*sun[1]+sun[2]*sun[2]));
    for(unsigned k=0;k<3;++k)v.sun[k]=sun[k]/l;
    v.exposure=1;
    v.screen[0]=float(width);v.screen[1]=float(height);v.screen[2]=1.f/width;v.screen[3]=1.f/height;
    v.lens[0]=lens._43;v.lens[1]=lens._33;v.zoom[0]=lens._11;v.zoom[1]=lens._22;
    v.season[0]=season.x;v.season[1]=season.z;v.season[2]=season.radius;v.season[3]=season.kelvin;v.ground=season.ground;
    v.lives=live_&&serial_?1.f:0.f;
    auto constants=UploadManager::AllocateTransient(256,256);
    if(!constants)return false;
    std::memcpy(constants.cpuAddress,&v,sizeof(v));
    ID3D12DescriptorHeap* heaps[]={heap_.Get()};
    cmd->SetDescriptorHeaps(1,heaps);
    cmd->SetGraphicsRootSignature(view_.Get());
    cmd->SetGraphicsRootConstantBufferView(0,constants.gpuAddress);
    auto table=heap_->GetGPUDescriptorHandleForHeapStart();table.ptr+=size_t(first)*step_;
    cmd->SetGraphicsRootDescriptorTable(1,table);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    return true;
}
bool GpuAir::Hazy(const Season& season) const {
    if(!haze_)return false;
    if(season.radius>0&&season.kelvin>15)return true;
    if(!live_||!serial_||pool_.empty())return false;
    for(unsigned k=0;k<kZ/kPool;++k)for(unsigned j=0;j<kY/kPool;++j)for(unsigned i=0;i<kX/kPool;++i)if(Warmth(i,j,k)>25)return true;
    return false;
}
bool GpuAir::Haze(const RenderFrameContext& ctx,ID3D12Resource* depth,D3D12_CPU_DESCRIPTOR_HANDLE to,unsigned toW,unsigned toH,
                  unsigned width,unsigned height,const Season& season,float clock){
    if(!haze_||!depth||!ctx.camera||!ctx.projection)return true;
    auto* cmd=ctx.cmd;
    if(!grained_){
        ID3D12DescriptorHeap* heaps[]={heap_.Get()};
        cmd->SetDescriptorHeaps(1,heaps);cmd->SetComputeRootSignature(root_.Get());
        Grain(cmd);
    }
    constexpr float noon[3]={0,1,0};
    if(!Aim(ctx,depth,width,height,noon,clock,season))return false;
    D3D12_VIEWPORT port{0,0,float(toW),float(toH),0,1};D3D12_RECT cut{0,0,LONG(toW),LONG(toH)};
    cmd->RSSetViewports(1,&port);cmd->RSSetScissorRects(1,&cut);
    cmd->OMSetRenderTargets(1,&to,FALSE,nullptr);
    cmd->SetPipelineState(haze_.Get());
    cmd->DrawInstanced(3,1,0,0);
    return true;
}
bool GpuAir::Draw(const RenderFrameContext& ctx,ID3D12Resource* depth,unsigned width,unsigned height,const float sun[3],float clock,D3D12PhaseTrace* timing){
    if(!live_||!serial_||!depth||!ctx.camera||!ctx.projection)return true;
    if(!Targets((width+1)/2,(height+1)/2))return false;
    if(timing)timing->Pass("Air/March");
    auto* cmd=ctx.cmd;
    cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
    D3D12_RESOURCE_BARRIER b[3]={InitResourceBarrier(depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        InitResourceBarrier(half_[0].Get(),readable,D3D12_RESOURCE_STATE_RENDER_TARGET),InitResourceBarrier(half_[1].Get(),readable,D3D12_RESOURCE_STATE_RENDER_TARGET)};
    cmd->ResourceBarrier(3,b);
    if(!Aim(ctx,depth,width,height,sun,clock,{}))return false;
    const auto rtv=rtv_->GetCPUDescriptorHandleForHeapStart();
    D3D12_VIEWPORT port{0,0,float(halfW_),float(halfH_),0,1};D3D12_RECT cut{0,0,LONG(halfW_),LONG(halfH_)};
    cmd->RSSetViewports(1,&port);cmd->RSSetScissorRects(1,&cut);
    cmd->OMSetRenderTargets(2,&rtv,TRUE,nullptr);
    cmd->SetPipelineState(march_.Get());
    cmd->DrawInstanced(3,1,0,0);
    std::swap(b[1].Transition.StateBefore,b[1].Transition.StateAfter);std::swap(b[2].Transition.StateBefore,b[2].Transition.StateAfter);
    cmd->ResourceBarrier(2,b+1);
    if(timing)timing->Pass("Air/Lay");
    port={0,0,float(width),float(height),0,1};cut={0,0,LONG(width),LONG(height)};
    cmd->RSSetViewports(1,&port);cmd->RSSetScissorRects(1,&cut);
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
    cmd->SetPipelineState(lay_.Get());
    cmd->DrawInstanced(3,1,0,0);
    std::swap(b[0].Transition.StateBefore,b[0].Transition.StateAfter);
    cmd->ResourceBarrier(1,b);
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    return true;
}
} // namespace Phys
