// Definitions of GpuSwell (AI_NAV_WATER_SWELL), part of PhysicsGpuWater.cpp.
namespace {constexpr auto pictureState=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;}
bool GpuSwell::Init(){
    Release();
    auto* device=GetDirect3DDevice();
    static const bool on=GetEnvironmentFlag(L"DX12_CROWN_SWELL",true);
    if(!on)return true;
    if(!device)return false;
    D3D12_ROOT_PARAMETER p[4]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,sizeof(Constants)/4};
    p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[1].Descriptor={0,0};
    p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[2].Descriptor={2,0};
    p[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[3].Descriptor={0,0};
    const D3D12_ROOT_SIGNATURE_DESC desc{4,p,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Microsoft::WRL::ComPtr<ID3DBlob> bytes,errors;
    if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))||
       FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root_))))return false;
    static constexpr const char* names[]={"Press","Transform","Travel","Rise","Froth","Shrink","Publish"};
    static_assert(std::size(names)==KernelCount);
    for(unsigned k=0;k<KernelCount;++k){
        Microsoft::WRL::ComPtr<ID3DBlob> code,messages;
        if(FAILED(CrownWaterPrograms::Swell(names[k]).Load(code,messages))){
            std::printf("[Swell] %s: %s\n",names[k],messages?static_cast<const char*>(messages->GetBufferPointer()):"compile failed");
            Release();return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature=root_.Get();ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
        if(FAILED(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso_[k])))){Release();return false;}
    }
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=kSide;d.DepthOrArraySize=1;d.MipLevels=kLevels;
    d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.SampleDesc.Count=1;
    const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,pictureState,nullptr,IID_PPV_ARGS(&picture_)))){Release();return false;}
    picture_->SetName(L"Water.Swell");
    std::printf("[Swell] %u x %u cells of %.2f m\n",kSide,kSide,kPitch);
    return true;
}
void GpuSwell::Release(){
    for(auto& p:pso_)p.Reset();
    root_.Reset();Restart();
    if(picture_)ReleaseD3D12ObjectAfterGpuIdle(picture_.Detach(),"Water.Swell");
}
void GpuSwell::Paint(ID3D12GraphicsCommandList* cmd,ID3D12Resource* state,std::uint64_t base){
    if(!picture_||!live_)return;
    auto b=Transition(picture_.Get(),pictureState,D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->ResourceBarrier(1,&b);
    D3D12_TEXTURE_COPY_LOCATION from{state,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},to{picture_.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    std::uint64_t at=(base+64+36ull*kSide*kSide+511)&~511ull;   // swellShown in physics_water_fields.hlsli
    for(unsigned level=0;level<kLevels;++level){
        const unsigned side=kSide>>level;
        from.PlacedFootprint={at,{DXGI_FORMAT_R16G16B16A16_FLOAT,side,side,1,8*side}};
        to.SubresourceIndex=level;
        cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        at+=8ull*side*side;
    }
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    cmd->ResourceBarrier(1,&b);
}
bool GpuSwell::Step(ID3D12GraphicsCommandList* cmd,const GpuFlip::View& v,D3D12_GPU_VIRTUAL_ADDRESS solids,D3D12PhaseTrace* timing){
    if(!root_)return false;
    const bool on=depth_>.1f;
    if(!on&&!shown_)return false;
    if(timing)timing->Pass("Water/Base");
    const auto first=[](float p){return int(std::floor(p/(16*kPitch)))*16-int(kSide/2);};
    Constants c{};
    c.nx=v.nx;c.nz=v.nz;c.ox=first(x_);c.oz=first(z_);c.px=px_;c.pz=pz_;
    c.flags=(live_?0u:1u)|(on?2u:0u)|(salt_?4u:0u);
    c.pitch=v.pitch;c.originX=v.originX;c.originZ=v.originZ;c.dx=kPitch;
    c.dt=v.dt;c.gravity=v.gravity;c.depth=depth_;c.h=v.h;c.u=v.u;c.w=v.w;
    static const float gain=GetEnvironmentFloat(L"DX12_CROWN_SWELL_GAIN",1.f),
                       wind=GetEnvironmentFloat(L"DX12_CROWN_SWELL_WIND",1.f);
    c.gain=gain;c.fade=.03f;c.most=.55f;
    // 5.5 m/s over 700 m of open water: 1.5 m long, 6 cm high.
    constexpr float U=5.5f,X=700.f,g=9.81f;
    static const float alpha=.076f*std::pow(g*X/(U*U),-.22f),omega=22.f*std::cbrt(g*g/(U*X));
    c.breeze=.25f*std::sqrt(alpha)*wind;c.peak=omega*omega/g;
    c.ping=serial_&1u;c.serial=serial_++;
    std::memcpy(c.drop,drop_,sizeof(drop_));drop_[2]=0;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
    cmd->SetComputeRootShaderResourceView(1,v.ground);
    cmd->SetComputeRootShaderResourceView(2,solids);
    cmd->SetComputeRootUnorderedAccessView(3,v.state->GetGPUVirtualAddress());
    const auto run=[&](Kernel k,unsigned axis,unsigned x,unsigned y){
        cmd->SetComputeRoot32BitConstant(0,axis,7);
        cmd->SetPipelineState(pso_[k].Get());cmd->Dispatch(x,y,1);
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=v.state;
        cmd->ResourceBarrier(1,&b);
    };
    run(KPublish,0,1,1);
    shown_=on;live_=on;px_=c.ox;pz_=c.oz;
    if(!on)return true;
    run(KPress,0,kSide/8,kSide/8);
    run(KTransform,0,kSide/kRows,1);run(KTransform,1,kSide/kRows,1);
    run(KTravel,0,kSide/8,kSide/8);
    run(KTransform,3,kSide/kRows,1);run(KTransform,2,kSide/kRows,1);
    run(KRise,0,kSide/8,kSide/8);
    run(KFroth,0,kFroth/64,1);
    for(unsigned level=1;level<kLevels;++level)run(KShrink,level,(kSide>>level)/8,(kSide>>level)/8);
    return true;
}
