// AI_NAV_FRACTURE_SHADOWS. One scratch stream reused in DIRECT queue order.
// Include inside Fracture after Buffer and Retire. The main draw still owns
// the original instance stream and the per-mesh indirect arguments.
namespace {
struct ShadowStream {
    using Frame=StaticWorldGpuBatch::Frame;
    using Bin=StaticWorldGpuBatch::Bin;
    static constexpr U meshes=4,layers=StaticWorldGpuBatch::ViewCount-1;
    struct Params {
        DirectX::XMFLOAT4 axisX,axisY;
        U first[meshes],capacity[meshes];
        U flags,cascade,mesh,count;
        U restWords,unused[3];   // AI_NAV_CROWN_SHADOW_R2: Assembly::restBits words (0: none)
    };
    // An indirect dispatch supplies its own bin number and live population.
    struct Job { U mesh,count; D3D12_DISPATCH_ARGUMENTS dispatch; };
    static_assert(Frame::ShadowStride==64 && sizeof(PrimitiveInstanceData)==208);
    static_assert(offsetof(PrimitiveInstanceData,textureUvClampRect)==176);
    static_assert(sizeof(Params)==96 && offsetof(Params,mesh)==72 && sizeof(Job)==20);
    static_assert(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)==20 && layers==4);

    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12CommandSignature> dispatch;
    ComPtr<ID3D12PipelineState> prepare,cull;
    Buffer jobs,draws,stream;
    U capacity=0,readyView=0;
    U64 recording=0;
    ~ShadowStream(){Retire(cull);Retire(prepare);Retire(dispatch);Retire(root);}

    bool Init(ID3D12Device* device,U limit){
        if(!device||!limit||limit>UINT32_MAX/sizeof(PrimitiveInstanceData)||root)return false;
        D3D12_ROOT_PARAMETER parameters[6]{};
        parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[0].Constants={0,0,sizeof(Params)/4};
        for(U i=1;i<5;++i){
            parameters[i].ParameterType=i<3?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            parameters[i].Descriptor.ShaderRegister=(i-1)&1u;
        }
        parameters[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        parameters[5].Descriptor.ShaderRegister=2;   // t2: resting bodies
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters=6;desc.pParameters=parameters;
        ComPtr<ID3DBlob> serialized;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&serialized,nullptr))||
           FAILED(device->CreateRootSignature(0,serialized->GetBufferPointer(),serialized->GetBufferSize(),
                                              IID_PPV_ARGS(&root))))return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.ShadowRoot",L"Shadow culling");
        D3D12_INDIRECT_ARGUMENT_DESC actions[2]{};
        actions[0].Type=D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
        actions[0].Constant={0,offsetof(Params,mesh)/4,2};
        actions[1].Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        const D3D12_COMMAND_SIGNATURE_DESC signature{sizeof(Job),2,actions,0};
        if(FAILED(device->CreateCommandSignature(&signature,root.Get(),IID_PPV_ARGS(&dispatch))))return false;
        RegisterGpuResource(dispatch.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.ShadowDispatch",L"Shadow culling");
        auto compile=[&](const char* entry,ComPtr<ID3D12PipelineState>& target){
            ComPtr<ID3DBlob> code,messages;
            // FRACTURE_SHADOW_REST: the R2 layout (restWords, t2). Without it the file
            // compiles to the original layout, which older executables still use.
            const D3D_SHADER_MACRO rest[]={{"FRACTURE_SHADOW_REST","1"},{nullptr,nullptr}};
            const HRESULT result=CrownShader::Compile(L"Res/fracture_shadows.hlsl",rest,
                entry,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS,&code,&messages);
            if(messages)std::printf("[ShadowStream] %s: %s\n",entry,static_cast<const char*>(messages->GetBufferPointer()));
            if(FAILED(result))return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
            if(FAILED(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&target))))return false;
            RegisterGpuResource(target.Get(),GpuResourceCategory::PipelineState,owned,0,"Fracture.ShadowCS",L"Shadow culling");
            return true;
        };
        constexpr size_t drawBytes=meshes*(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)+layers*2*sizeof(U));
        const size_t streamBytes=size_t(limit)*Frame::ShadowStride;
        if(!compile("Prepare",prepare)||!compile("Cull",cull)||
           !jobs.Allocate(meshes*sizeof(Job),rw,"Fracture.ShadowJobs")||
           !draws.Allocate(drawBytes,rw,"Fracture.ShadowCounts")||
           !stream.Allocate(streamBytes,rw,"Fracture.ShadowRows"))return false;
        capacity=limit;
        std::printf("[ShadowStream] capacity=%u stride=%u rowBytes=%zu bins=%u\n",limit,Frame::ShadowStride,streamBytes,meshes);
        return true;
    }

    bool Cull(const ShadowRenderContext& ctx,Buffer& geometry,Buffer& arguments,const std::vector<Bin>& bins,U casters,
              D3D12_GPU_VIRTUAL_ADDRESS rest=0,U restWords=0){
        recording=0;
        auto* cmd=ctx.cmd;
        if(!capacity||!cmd||!ctx.lightViewProjection||ctx.cascadeIndex>=layers||
           !IsD3D12ActiveMainRecordingList(cmd)||bins.empty()||bins.size()>meshes||
           !geometry.gpu||!arguments.gpu||arguments.gpu->GetDesc().Width<bins.size()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS))
            return false;
        Params p{};
        U end=0;
        for(U i=0;i<bins.size();++i){
            const auto& b=bins[i];
            if(!b.capacity||!b.indexCount||b.first<end||b.first>capacity||b.capacity>capacity-b.first)return false;
            p.first[i]=b.first;p.capacity[i]=b.capacity;
            end=b.first+b.capacity;
        }
        if(U64(end)*sizeof(PrimitiveInstanceData)>geometry.gpu->GetDesc().Width)return false;
        const auto& m=*ctx.lightViewProjection;
        p.axisX={m._11,m._21,m._31,m._41};
        p.axisY={m._12,m._22,m._32,m._42};
        p.flags=U(m._14==0&&m._24==0&&m._34==0&&m._44==1)|(casters<<1);
        // AI_NAV_PHYSICS_RENDER_SHADOW_SIZE. Skip casters whose projected
        // half extent is under minTexels shadow-map texels in this cascade.
        // DX12_CROWN_SHADOW_MIN_TEXELS adjusts it (0 disables). The cutoff
        // is in light clip space (2 units per map), packed as 2^-20 steps
        // into flags bits 8..31; the shader keeps bits 1..2 for the caster set.
        static const float minTexels=std::max(0.f,GetEnvironmentFloat(L"DX12_CROWN_SHADOW_MIN_TEXELS",2.f));
        if(ctx.mapResolution&&minTexels>0.f){
            const double halfExtent=double(minTexels)/double(ctx.mapResolution); // 1 texel = 2/res, half = 1/res
            p.flags|=U(std::min(halfExtent*1048576.0,16777215.0))<<8;
        }
        p.cascade=ctx.cascadeIndex;
        p.restWords=rest?restWords:0;

        // The two source buffers remain unmodified. Record each skyline
        // against the same generation as the main draw, without a CPU count.
        const auto oldGeometry=geometry.state,oldArguments=arguments.state;
        geometry.Change(cmd,read);arguments.Change(cmd,read);
        jobs.Change(cmd,rw);draws.Change(cmd,rw);stream.Change(cmd,rw);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRoot32BitConstants(0,sizeof(p)/4,&p,0);
        cmd->SetComputeRootShaderResourceView(1,geometry.Address());
        cmd->SetComputeRootShaderResourceView(2,arguments.Address());
        cmd->SetComputeRootUnorderedAccessView(3,draws.Address());
        cmd->SetComputeRootUnorderedAccessView(4,jobs.Address());
        cmd->SetComputeRootShaderResourceView(5,rest?rest:geometry.Address());
        cmd->SetPipelineState(prepare.Get());
        cmd->Dispatch(1,1,1);
        D3D12_RESOURCE_BARRIER clear{};
        clear.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        clear.UAV.pResource=draws.gpu.Get();
        cmd->ResourceBarrier(1,&clear);
        jobs.Change(cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        cmd->SetComputeRootUnorderedAccessView(4,stream.Address());
        cmd->SetPipelineState(cull.Get());
        cmd->ExecuteIndirect(dispatch.Get(),U(bins.size()),jobs.gpu.Get(),0,nullptr,0);
        stream.Change(cmd,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        draws.Change(cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        geometry.Change(cmd,oldGeometry);arguments.Change(cmd,oldArguments);
        readyView=ctx.cascadeIndex+1;
        recording=GetD3D12CommandRecordingSerial();
        return true;
    }
    Frame View(U64 serial,U& view) const {
        if(!serial||serial!=recording||view!=readyView)return {};
        return {stream.gpu.Get(),draws.gpu.Get(),serial,view,&view,true};
    }
};
} // namespace
