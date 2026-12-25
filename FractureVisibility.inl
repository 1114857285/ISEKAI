// AI_NAV_FRACTURE_VISIBILITY. Camera-only final compaction on the DIRECT
// queue. The shadow stream and dispatch scratch have no remaining readers.
// Included inside Fracture with Buffer, Receipt and ShadowStream.
namespace {
struct ScreenCull {
    struct Params {
        DirectX::XMFLOAT4 x,y,z,projection;
        U width,height,tilePitch,flagsOffset;
        DirectX::XMFLOAT2 pixelShift;
        U stoneFlag;
    };
    static_assert(sizeof(Params)==92);
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12CommandSignature> dispatch;
    ComPtr<ID3D12PipelineState> depth,classify,pair,move;
    Receipt counters;
    // AI_NAV_CROWN_CITY_PREPASS: instances kept by the last completed
    // readback (every 8 frames), for the per-frame depth prepass choice.
    U kept=~0u;

    ~ScreenCull(){Retire(move);Retire(pair);Retire(classify);Retire(depth);Retire(dispatch);Retire(root);}
    bool Init(ID3D12Device* dev){
        D3D12_ROOT_PARAMETER params[7]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,sizeof(Params)/4};
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={1,&range};
        for(U i=0;i<4;++i){
            params[i+2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
            params[i+2].Descriptor.ShaderRegister=i;
        }
        params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[6].Descriptor.ShaderRegister=1;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters=U(std::size(params));desc.pParameters=params;
        ComPtr<ID3DBlob> serialized;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&serialized,nullptr))||
           FAILED(dev->CreateRootSignature(0,serialized->GetBufferPointer(),serialized->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.CameraRoot",L"Camera culling");
        D3D12_INDIRECT_ARGUMENT_DESC action{};
        action.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        const D3D12_COMMAND_SIGNATURE_DESC signature{sizeof(D3D12_DISPATCH_ARGUMENTS),1,&action,0};
        if(FAILED(dev->CreateCommandSignature(&signature,nullptr,IID_PPV_ARGS(&dispatch))))return false;
        RegisterGpuResource(dispatch.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.CameraDispatch",L"Camera culling");
        auto compile=[&](const char* entry,ComPtr<ID3D12PipelineState>& p){
            ComPtr<ID3DBlob> code,messages;
            // The source is shared by executables with different root signatures.
            const D3D_SHADER_MACRO atlas[]={{"FRACTURE_FACADE_ATLAS","1"},{nullptr,nullptr}};
            auto hr=CrownShader::Compile(L"Res/fracture_visibility.hlsl",atlas,
                entry,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS,&code,&messages);
            if(messages)std::printf("[ScreenCull] %s: %s\n",entry,static_cast<const char*>(messages->GetBufferPointer()));
            if(FAILED(hr))return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
            if(FAILED(dev->CreateComputePipelineState(&ps,IID_PPV_ARGS(&p))))return false;
            RegisterGpuResource(p.Get(),GpuResourceCategory::PipelineState,owned,0,"Fracture.CameraCS",L"Camera culling");
            return true;
        };
        return compile("Depth",depth)&&compile("Classify",classify)&&compile("Pair",pair)&&compile("Move",move)&&
               counters.Allocate(4);
    }

    // Use the same eligibility check before emitting any deferred rows.
    static bool Plan(const RenderFrameContext& ctx,const ShadowStream& retired,Params& p){
        if(!ctx.sceneDepthResource||!ctx.projection||!ctx.camera)return false;
        DirectX::XMFLOAT4X4 v,m;
        DirectX::XMStoreFloat4x4(&v,ctx.camera->mViewMatrix);
        DirectX::XMStoreFloat4x4(&m,*ctx.projection);
        auto desc=ctx.sceneDepthResource->GetDesc();
        const U w=U(desc.Width),h=desc.Height,tx=(w+31)/32,ty=(h+31)/32;
        const U64 offset=16ull+68ull*tx*ty;
        // Only the finite LH projection with up to one pixel of jitter is supported.
        // Other cameras or very small scenes draw the complete stream.
        if(m._34!=1.f||m._44!=0.f||std::abs(m._31)*w>2.f||std::abs(m._32)*h>2.f||m._43>=0||m._33<=0||
           desc.SampleDesc.Count!=1||offset+8ull*retired.capacity>retired.stream.gpu->GetDesc().Width)return false;
        p={{v._11,v._21,v._31,v._41},{v._12,v._22,v._32,v._42},{v._13,v._23,v._33,v._43},
           {m._11,m._22,m._33,m._43},w,h,tx,U(offset),{.5f*m._31*w,-.5f*m._32*h},PrimitiveMaterialFlag_BlockSurface};
        return true;
    }
    bool Run(const RenderFrameContext& ctx,ID3D12DescriptorHeap* heap,Buffer& geometry,Buffer& args,
             ShadowStream& retired,const Buffer& decor,bool deferred,PhaseTrace* trace){
        auto* cmd=ctx.cmd;
        auto* surface=ctx.sceneDepthResource;
        if(!surface||!ctx.projection||!ctx.camera||!heap||!IsD3D12ActiveMainRecordingList(cmd))return false;
        if(const U* prev=counters.Completed()){
            if(trace&&GetD3D12CommandRecordingSerial()%60<8)
                std::printf("[ScreenCull] submitted=%u kept=%u holes=%u moved=%u\n",prev[0],prev[3],prev[1],prev[2]);
            if(prev[1]!=prev[2]||prev[3]>prev[0]||prev[0]>retired.capacity)return false;
            kept=prev[3];
            counters.serial=0;
        }
        Params p{};
        if(!Plan(ctx,retired,p))return !deferred;
        auto& temp=retired.stream;
        retired.recording=0;
        auto& jobs=retired.jobs;
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        auto barrier=InitResourceBarrier(surface,D3D12_RESOURCE_STATE_DEPTH_WRITE,read);
        cmd->ResourceBarrier(1,&barrier);
        geometry.Change(cmd,rw);args.Change(cmd,rw);temp.Change(cmd,rw);jobs.Change(cmd,rw);
        cmd->SetDescriptorHeaps(1,&heap);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRoot32BitConstants(0,sizeof(p)/4,&p,0);
        cmd->SetComputeRootDescriptorTable(1,heap->GetGPUDescriptorHandleForHeapStart());
        cmd->SetComputeRootUnorderedAccessView(2,geometry.Address());
        cmd->SetComputeRootUnorderedAccessView(3,args.Address());
        cmd->SetComputeRootUnorderedAccessView(4,temp.Address());
        cmd->SetComputeRootUnorderedAccessView(5,jobs.Address());
        cmd->SetComputeRootShaderResourceView(6,decor.Address());
        cmd->SetPipelineState(depth.Get());
        cmd->Dispatch(p.tilePitch,(p.height+31u)/32u,1);
        jobs.Change(cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        // The dispatch argument buffer ceases to be a UAV here.
        cmd->SetComputeRootUnorderedAccessView(5,temp.Address());
        D3D12_RESOURCE_BARRIER order{};
        order.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        for(auto* cs:{classify.Get(),pair.Get(),move.Get()}){
            cmd->ResourceBarrier(1,&order);
            cmd->SetPipelineState(cs);
            cmd->ExecuteIndirect(dispatch.Get(),1,jobs.gpu.Get(),0,nullptr,0);
        }
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        cmd->ResourceBarrier(1,&barrier);
        geometry.Change(cmd,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        args.Change(cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        if(!counters.serial&&GetD3D12CommandRecordingSerial()%8==0)
            counters.Copy(cmd,temp,0,4,0);
        if(ctx.commandStateCache)ctx.commandStateCache->Reset();
        return true;
    }
};
} // namespace
