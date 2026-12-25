// Definitions of GpuNappe (AI_NAV_WATER_BRINK), part of PhysicsGpuWater.cpp.
void GpuNappe::Release(){
    for(auto& p:pso_)p.Reset();
    root_.Reset();dispatch_.Reset();
    Retire(args_,"Nappe.Args");
    held_=seen_=live_=false;
}
bool GpuNappe::Init(){
    Release();
    auto* device=GetDirect3DDevice();
    static const bool on=GetEnvironmentFlag(L"DX12_CROWN_NAPPE",true);
    if(!on)return true;
    if(!device)return false;
    D3D12_ROOT_PARAMETER p[6]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,sizeof(Constants)/4};
    constexpr unsigned slots[]={0,2,3,4};
    for(unsigned k=0;k<4;++k){p[1+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[1+k].Descriptor={slots[k],0};}
    p[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[5].Descriptor={0,0};
    const D3D12_ROOT_SIGNATURE_DESC desc{6,p,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Microsoft::WRL::ComPtr<ID3DBlob> bytes,errors;
    if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))||
       FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root_))))return false;
    D3D12_INDIRECT_ARGUMENT_DESC arg{};arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    const D3D12_COMMAND_SIGNATURE_DESC groups{12,1,&arg,0};
    if(FAILED(device->CreateCommandSignature(&groups,nullptr,IID_PPV_ARGS(&dispatch_)))){Release();return false;}
    static constexpr const char* names[]={"ClearCrest","Crest","Brink","Begin","Shed","LipRows","Pick","Drape","PuffClear","PuffGather","PuffStore","PuffShow"};
    static_assert(std::size(names)==KernelCount);
    for(unsigned k=0;k<KernelCount;++k){
        Microsoft::WRL::ComPtr<ID3DBlob> code,messages;
        if(FAILED(CrownWaterPrograms::Nappe(names[k]).Load(code,messages))){
            std::printf("[Nappe] %s: %s\n",names[k],messages?static_cast<const char*>(messages->GetBufferPointer()):"compile failed");
            Release();return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature=root_.Get();ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
        if(FAILED(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso_[k])))){Release();return false;}
    }
    args_.Attach(D3D12CreateDefaultBuffer(32,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,
                                          owned,"Nappe.Args",L"Nappe.Args"));
    if(!args_){Release();return false;}
    std::printf("[Nappe] up to %u streams, edges on cells of a sixteenth\n",kStreams);
    return true;
}
GpuNappe::Constants GpuNappe::Fill(const GpuFlip::View& v) const {
    Constants c{};
    c.nx=v.nx;c.nz=v.nz;c.wx=x_;c.wz=z_;
    c.pitch=v.pitch;c.originX=v.originX;c.originZ=v.originZ;c.gravity=v.gravity;
    c.h=v.h;c.ready=held_?1u:0u;c.now=float(now_);
    c.eye[0]=eye_.x;c.eye[1]=eye_.y;c.eye[2]=eye_.z;c.wide=.42f;
    const float l=std::max(.001f,std::sqrt(eye_.lookX*eye_.lookX+eye_.lookY*eye_.lookY+eye_.lookZ*eye_.lookZ));
    c.look[0]=eye_.lookX/l;c.look[1]=eye_.lookY/l;c.look[2]=eye_.lookZ/l;c.dt=v.dt;c.focal=eye_.focal;
    return c;
}
void GpuNappe::Look(ID3D12GraphicsCommandList* cmd,const GpuFlip::View& v,D3D12_GPU_VIRTUAL_ADDRESS tiles,
                    D3D12_GPU_VIRTUAL_ADDRESS cellTiles,D3D12_GPU_VIRTUAL_ADDRESS owners,unsigned cells){
    if(!root_||!seen_)return;
    x_=wantX_;z_=wantZ_;held_=true;
    auto c=Fill(v);c.voxels=cells;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
    cmd->SetComputeRootShaderResourceView(1,v.ground);
    cmd->SetComputeRootShaderResourceView(2,tiles);
    cmd->SetComputeRootShaderResourceView(3,cellTiles);
    cmd->SetComputeRootShaderResourceView(4,owners);
    cmd->SetComputeRootUnorderedAccessView(5,v.state->GetGPUVirtualAddress());
    const auto run=[&](Kernel k,unsigned x,unsigned y){
        cmd->SetPipelineState(pso_[k].Get());cmd->Dispatch(x,y,1);
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=v.state;
        cmd->ResourceBarrier(1,&b);
    };
    run(KClearCrest,kCrest*kCrest/256,1);
    const unsigned groups=(cells+127)/128;
    run(KCrest,std::min(groups,65535u),(groups+65534)/65535);
    run(KBrink,kWindow/8,kWindow/8);
}
bool GpuNappe::Step(ID3D12GraphicsCommandList* cmd,const GpuFlip::View& v,std::uint64_t base,D3D12PhaseTrace* timing){
    if(!root_||!seen_)return false;
    const bool fresh=!live_;
    if(fresh)std::fill(std::begin(wet_),std::end(wet_),0u);
    now_+=v.dt;live_=true;
    if(timing)timing->Pass("Water/Brink");
    auto c=Fill(v);
    c.voxels=fresh?1u:0u;                          // dry walls (LipRows)
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0,sizeof(c)/4,&c,0);
    cmd->SetComputeRootShaderResourceView(1,v.ground);
    cmd->SetComputeRootUnorderedAccessView(5,v.state->GetGPUVirtualAddress());
    const auto turn=[](ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        return b;
    };
    cmd->SetPipelineState(pso_[KBegin].Get());cmd->Dispatch(1,1,1);
    D3D12_RESOURCE_BARRIER to[]={turn(v.state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE),
                                 turn(args_.Get(),D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,D3D12_RESOURCE_STATE_COPY_DEST)};
    cmd->ResourceBarrier(2,to);
    cmd->CopyBufferRegion(args_.Get(),0,v.state,base,16);
    cmd->CopyBufferRegion(args_.Get(),16,v.state,base+48,16);
    for(auto& b:to)std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    cmd->ResourceBarrier(2,to);
    cmd->SetPipelineState(pso_[KShed].Get());
    cmd->ExecuteIndirect(dispatch_.Get(),1,args_.Get(),0,nullptr,0);
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=v.state;
    cmd->ResourceBarrier(1,&b);
    if(timing)timing->Pass("Water/Drape");
    {   // Where water is, and where its marks are still on the walls. The first
        // time all of the map: the walls are dry.
        const auto down=[](unsigned a){return a/8*8;};
        const unsigned x=v.x0,z=v.z0,x1=std::min(v.nx,v.x0+v.wx),z1=std::min(v.nz,v.z0+v.wz);
        if(v.wx&&v.wz){
            const bool none=!wet_[2];
            wet_[0]=none?down(x):std::min(wet_[0],down(x));wet_[1]=none?down(z):std::min(wet_[1],down(z));
            wet_[2]=std::max(wet_[2],x1);wet_[3]=std::max(wet_[3],z1);
        }
        const unsigned area[4]={fresh?0u:wet_[0],fresh?0u:wet_[1],fresh?v.nx:wet_[2],fresh?v.nz:wet_[3]};
        const int window[2]={c.wx,c.wz};
        if(area[2]>area[0]&&area[3]>area[1]){
            cmd->SetComputeRoot32BitConstants(0,2,area,2);
            cmd->SetPipelineState(pso_[KLipRows].Get());
            cmd->Dispatch((area[2]-area[0]+7)/8,(area[3]-area[1]+7)/8,1);
            cmd->SetComputeRoot32BitConstants(0,2,window,2);
        }
    }
    cmd->ResourceBarrier(1,&b);
    cmd->SetPipelineState(pso_[KPick].Get());cmd->Dispatch(kFaces/64,1,1);
    cmd->ResourceBarrier(1,&b);
    cmd->SetPipelineState(pso_[KDrape].Get());cmd->Dispatch(kShown,1,1);
    if(timing)timing->Pass("Water/Puff");
    cmd->SetPipelineState(pso_[KPuffClear].Get());cmd->Dispatch(kPuffs/256,1,1);
    static const bool join=GetEnvironmentFlag(L"DX12_CROWN_PUFF",true);
    for(const auto k:{KPuffGather,KPuffStore,KPuffShow}){
        if(!join&&k!=KPuffShow)continue;
        cmd->ResourceBarrier(1,&b);
        cmd->SetPipelineState(pso_[k].Get());
        cmd->ExecuteIndirect(dispatch_.Get(),1,args_.Get(),16,nullptr,0);
    }
    cmd->ResourceBarrier(1,&b);
    return true;
}
