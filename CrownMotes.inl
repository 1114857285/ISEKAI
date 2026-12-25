// AI_NAV_CROWN_AIRBORNE. Included in CrownCanvas.cpp inside CrownCity.
// Only incoming material and the age of each arrival batch cross the CPU.
// All trajectories, compaction and indirect instance counts live on the GPU.
struct Canvas::Airborne {
    using Fine=Fracture::Fines;
    static constexpr U capacity=16384,mask=capacity-1;
    static constexpr float life=2.85f;
    static constexpr U recordBytes=48;
    static constexpr U headerBytes=sizeof(D3D12_DRAW_ARGUMENTS);
    static constexpr D3D12_RESOURCE_STATES readable=D3D12_RESOURCE_STATES(
        U(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT)|U(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
    static_assert(sizeof(Fine)==32 && std::is_trivially_copyable_v<Fine> && headerBytes==16 && !(capacity&mask));
    struct View {
        XMFLOAT4X4 vp;
        V eye;float time;
        V right;float lifetime;
        V up;float pixels;
        V sun;float clipA;
        XMFLOAT2 origin;float pitch,clipB;
        U nx,nz,first,count;
        U retained,wrap;float groundY;U pad;
    };
    static_assert(sizeof(View)==176);
    static constexpr U constants=sizeof(View)/4;
    struct Batch { float birth;U count; };
    // A single-particle arrival per frame is the worst case for this FIFO.
    std::array<Batch,capacity> batches{};
    U begin=0,batchCount=0,first=0,count=0;
    Handle<ID3D12RootSignature> root;
    Handle<ID3D12CommandSignature> draw;
    Handle<ID3D12PipelineState> select,paint;
    Handle<ID3D12Resource> empty,history,visible;
    ID3D12DescriptorHeap* sceneHeap=nullptr; // borrowed from Canvas::inputs
    D3D12_CPU_DESCRIPTOR_HANDLE readDepth{};
    D3D12_GPU_DESCRIPTOR_HANDLE depthSrv{};
    float screenHeight=0,previousTime=-1;
    XMFLOAT4X4 previousVP{};
    ~Airborne(){
        for(auto* buffer:{empty.Detach(),history.Detach(),visible.Detach()}){
            if(!buffer)continue;
            UnregisterGpuResource(buffer);
            ReleaseD3D12ObjectAfterGpuIdle(buffer,"Crown.Motes");
        }
    }
    bool Init(ID3D12Device* device){
        D3D12_ROOT_PARAMETER params[7]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,constants};
        for(U i=1;i<=5;++i){
            params[i].ParameterType=i<4?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            params[i].Descriptor={i<4?i-1:i-4,0};
        }
        D3D12_DESCRIPTOR_RANGE depth{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,3,0,0};
        params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[6].DescriptorTable={1,&depth};
        params[6].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC def{7,params,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Handle<ID3DBlob> bytes;
        if(FAILED(D3D12SerializeRootSignature(&def,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr))||
           FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        D3D12_INDIRECT_ARGUMENT_DESC arg{};
        arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        D3D12_COMMAND_SIGNATURE_DESC signature{headerBytes,1,&arg,0};
        if(FAILED(device->CreateCommandSignature(&signature,nullptr,IID_PPV_ARGS(&draw))))return false;

        constexpr auto file=L"Res/crown_motes.hlsl";
        Handle<ID3DBlob> cs,vs,ps;
        if(!Shader("DriftCS","cs_5_1",cs,file)||!Shader("MoteVS","vs_5_1",vs,file)||
           !Shader("MotePS","ps_5_1",ps,file))return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
        compute.pRootSignature=root.Get();
        compute.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
        if(FAILED(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&select))))return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics{};
        graphics.pRootSignature=root.Get();
        graphics.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        graphics.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        graphics.BlendState=InitDefaultBlendDesc();
        auto& blend=graphics.BlendState.RenderTarget[0];
        blend.BlendEnable=TRUE;
        blend.SrcBlend=D3D12_BLEND_ONE;
        blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|
            D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
        graphics.SampleMask=UINT_MAX;
        graphics.SampleDesc.Count=1;
        graphics.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        graphics.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        graphics.RasterizerState.DepthClipEnable=TRUE;
        graphics.DepthStencilState.DepthEnable=TRUE;
        graphics.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        graphics.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        graphics.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        graphics.NumRenderTargets=1;
        graphics.RTVFormats[0]=Canvas::Format;
        graphics.DSVFormat=FrameBuffer::DepthViewFormat;
        if(FAILED(device->CreateGraphicsPipelineState(&graphics,IID_PPV_ARGS(&paint))))return false;

        constexpr auto owner=GpuResourceOwnerKind::FeatureOwned;
        constexpr auto uav=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        // An empty command also supplies a safe SRV when no batch arrives.
        const U initial[8]={6,0,0,0,0,0,0,0};
        empty.Attach(D3D12CreateUploadBufferFromData(initial,sizeof(initial),owner,
            "Crown.Motes.Empty",L"Crown.Motes.Empty"));
        history.Attach(D3D12CreateDefaultBuffer(capacity*(sizeof(Fine)+sizeof(float)),uav,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,owner,"Crown.Motes.History",L"Crown.Motes.History"));
        visible.Attach(D3D12CreateDefaultBuffer(headerBytes+capacity*recordBytes,uav,readable,
            owner,"Crown.Motes.Visible",L"Crown.Motes.Visible"));
        return empty&&history&&visible;
    }
    bool Bind(FrameBuffer& frame,ID3D12DescriptorHeap* inputs,U stride){
        sceneHeap=inputs;
        depthSrv=inputs->GetGPUDescriptorHandleForHeapStart();
        depthSrv.ptr+=stride;
        readDepth=frame.GetDepthReadOnlyDsv();
        screenHeight=float(frame.mHeight);
        previousTime=-1;
        return readDepth.ptr!=0;
    }
    void Reset(){
        begin=batchCount=first=count=0;
        previousTime=-1;
    }
    // Retire whole arrival batches by simulation time. At capacity a partial
    // oldest batch can be shortened without touching any individual record.
    void Trim(float now,U incoming){
        while(batchCount){
            auto& oldest=batches[begin];
            const U over=count+incoming>capacity?count+incoming-capacity:0;
            if(!over && now-oldest.birth<life)break;
            const U erase=now-oldest.birth>=life?oldest.count:std::min(oldest.count,over);
            first=(first+erase)&mask;
            count-=erase;
            oldest.count-=erase;
            if(oldest.count)break;
            begin=(begin+1)&mask;
            --batchCount;
        }
    }
    void Compact(Cmd cmd,const View& view,UINT64 incoming,UINT64 ground){
        auto* output=visible.Get();
        const auto toCopy=InitResourceBarrier(output,readable,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->ResourceBarrier(1,&toCopy);
        cmd->CopyBufferRegion(output,0,empty.Get(),0,headerBytes);
        const auto toWrite=InitResourceBarrier(output,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->ResourceBarrier(1,&toWrite);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetPipelineState(select.Get());
        cmd->SetComputeRoot32BitConstants(0,constants,&view,0);
        cmd->SetComputeRootShaderResourceView(1,incoming);
        cmd->SetComputeRootShaderResourceView(2,ground);
        cmd->SetComputeRootUnorderedAccessView(4,history->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(5,output->GetGPUVirtualAddress());
        cmd->Dispatch((count+63)/64,1,1);
        D3D12_RESOURCE_BARRIER done[]={D3D12MakeUavBarrier(history.Get()),
            InitResourceBarrier(output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,readable)};
        cmd->ResourceBarrier(2,done);
        previousTime=view.time;
        previousVP=view.vp;
    }
    bool Draw(RenderFrameContext& ctx,const Play& game,const Params& camera){
        const float now=game.Pose().clock;
        if(game.hud.failed||now<previousTime)Reset();
        if(game.hud.failed||(!count&&game.fines.empty()))return false;
        const auto ground=game.device.GroundAddress();
        if(!ground||!ctx.sceneDepthResource)return false;
        U incoming=game.hud.pause?0:U(std::min<size_t>(capacity,game.fines.size()));
        UINT64 address=empty->GetGPUVirtualAddress();
        if(incoming){
            const size_t bytes=incoming*sizeof(Fine);
            auto upload=UploadManager::AllocateTransient(bytes,256);
            if(upload){
                std::memcpy(upload.cpuAddress,game.fines.data()+(game.fines.size()-incoming),bytes);
                address=upload.gpuAddress;
            }else{
                std::printf("[Crown] fine upload unavailable n=%u\n",incoming);
                incoming=0;
            }
        }
        Trim(now,incoming);
        const U retained=count;
        if(incoming){
            batches[(begin+batchCount++)&mask]={now,incoming};
            count+=incoming;
        }
        if(!count)return false;
        auto* cmd=ctx.cmd;
        const auto& soil=game.Ground();
        View view{};
        view.pad=Crown::TestBuild()?1u:0u;             // the bit after the kind of wood says: burnt
        XMStoreFloat4x4(&view.vp,ctx.camera->mViewMatrix**ctx.projection);
        view.eye=game.eye;view.time=now;
        view.right=camera.right;view.lifetime=life;
        view.up=camera.up;view.pixels=.5f*screenHeight*camera.vp._22;
        view.sun=camera.p;view.clipA=camera.vp._33;view.clipB=camera.vp._43;
        view.origin={soil.lower.x,soil.lower.z};view.pitch=soil.pitch;
        view.nx=soil.nx;view.nz=soil.nz;view.groundY=soil.lower.y;
        view.first=first;view.count=count;view.retained=retained;view.wrap=mask;
        if(incoming||now!=previousTime||std::memcmp(&view.vp,&previousVP,sizeof(view.vp)))
            Compact(cmd,view,address,ground);

        // The same D24 view supplies early rejection and the intersection
        // fade. Restore the original writable DSV for subsequent scene draws.
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
        auto barrier=InitResourceBarrier(ctx.sceneDepthResource,D3D12_RESOURCE_STATE_DEPTH_WRITE,
            D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->ResourceBarrier(1,&barrier);
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&readDepth);
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetPipelineState(paint.Get());
        cmd->SetDescriptorHeaps(1,&sceneHeap);
        cmd->SetGraphicsRoot32BitConstants(0,constants,&view,0);
        cmd->SetGraphicsRootShaderResourceView(3,visible->GetGPUVirtualAddress());
        cmd->SetGraphicsRootDescriptorTable(6,depthSrv);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->ExecuteIndirect(draw.Get(),1,visible.Get(),0,nullptr,0);
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        cmd->ResourceBarrier(1,&barrier);
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
        return true;
    }
};
