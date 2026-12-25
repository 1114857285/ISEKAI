// AI_NAV_CROWN_DLSS. Included by CrownGame.cpp. One DIRECT queue, one
// submit per display. Switching modes happens after the last frame fence.
struct Reconstruction {
    using Quality=DlssRuntime::Quality;
    using Pose=Fracture::RigidTransform;
    static constexpr auto auxiliaryFormat=DXGI_FORMAT_R16_UNORM;
    static constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    static constexpr auto allRead=D3D12_RESOURCE_STATE_GENERIC_READ;
    static constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    DlssRasterPass pass;
    DlssRasterPass::CameraFrame frame{};
    Microsoft::WRL::ComPtr<ID3D12Resource> owners;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv;
    std::vector<Pose> previous;
    Quality quality=Quality::Off;
    U iw=0,ih=0,ow=0,oh=0,frameIndex=0,epoch=0;
    bool ready=false,dirty=false,reset=true,body=false,paused=false,mortal=true;
    // AI_NAV_DLSS_FRAME_GENERATION. DLSS-G needs depth and motion every frame,
    // also with SR off: then the guides run at native size without jitter.
    bool generation=false;
    bool Enabled() const {return quality!=Quality::Off;}
    bool Guides() const {return Enabled()||generation;}
    static void Change(Cmd cmd,ID3D12Resource* resource,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        if(!resource)return;
        auto barrier=InitResourceBarrier(resource,from,to);
        cmd->ResourceBarrier(1,&barrier);
    }
    void Release(){
        owners.Reset();
        rtv.Reset();
        pass.Shutdown();
        previous.clear();
        DlssRuntime::SetInactive();
    }
    Quality Next() const {
        switch(quality){
        case Quality::Quality:return Quality::Balanced;
        case Quality::Balanced:return Quality::Performance;
        case Quality::Performance:return Quality::Off;
        default:return Quality::Quality;
        }
    }
    bool Targets(){
        auto* d=GetDirect3DDevice();
        if(!d)return false;
        if(Enabled()){if(!DlssRuntime::GetRenderSize(quality,false,ow,oh,iw,ih))return false;}
        else{iw=ow;ih=oh;}
        if(!pass.Prepare(iw,ih,ow,oh)||!pass.PrepareObjectMotion())return false;
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors=1;
        if(!rtv&&FAILED(d->CreateDescriptorHeap(&heapDesc,IID_PPV_ARGS(rtv.GetAddressOf()))))return false;
        D3D12_RESOURCE_DESC image{};
        image.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width=iw;image.Height=ih;image.DepthOrArraySize=1;
        image.MipLevels=1;image.Format=auxiliaryFormat;image.SampleDesc.Count=1;
        image.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        D3D12_CLEAR_VALUE clear{};
        clear.Format=image.Format;
        if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&image,read,&clear,
            IID_PPV_ARGS(owners.ReleaseAndGetAddressOf()))))return false;
        owners->SetName(L"Crown.VisibleRigidSlots");
        d->CreateRenderTargetView(owners.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());
        return true;
    }
    void Configure(U w,U h,Quality mode){
        // The previous evaluation is fenced and its resources are still
        // alive here. Release the viewport before replacing its textures.
        DlssRuntime::ReleaseSuperResolution();
        ow=w;oh=h;dirty=false;reset=true;
        previous.clear();
        quality=ready?mode:Quality::Off;
        if(Enabled()&&!Targets()){
            std::printf("[CrownSR] prepare failed mode=%u reason=%s\n",U(mode),DlssRuntime::Snapshot().reason);
            quality=Quality::Off;
        }
        if(!Enabled()){
            Release();
            iw=ow;ih=oh;
            if(generation&&!Targets()){
                std::printf("[CrownSR] frame generation guides failed at %ux%u\n",ow,oh);
                generation=false;
                Release();
            }
        }
        std::printf("[CrownSR] mode=%u size=%ux%u output=%ux%u ready=%d generation=%d\n",
                    U(quality),iw,ih,ow,oh,int(ready),int(generation));
    }
    XMMATRIX Begin(const Play& game,FXMMATRIX view,CXMMATRIX projection,float elapsed){
        if(!Guides())return projection;
        const auto generation=game.Stats().generation;
        frame.reset=reset||epoch!=generation||game.ShowBody()!=body||game.hud.pause!=paused||elapsed>.2f||mortal!=game.hud.mortal;
        mortal=game.hud.mortal;
        epoch=generation;body=game.ShowBody();paused=game.hud.pause;
        frame.previousView=frame.view;
        frame.previousProjection=frame.projection;
        frame.previousJitter=frame.jitter;
        XMStoreFloat4x4(&frame.view,view);
        XMStoreFloat4x4(&frame.projection,projection);
        // Guides for frame generation alone use the exact projection: no jitter.
        frame.jitter=Enabled()?DlssRasterPass::JitterPixels(frameIndex,iw,ih,ow,oh):XMFLOAT2{0,0};
        if(frame.reset){
            frame.previousView=frame.view;
            frame.previousProjection=frame.projection;
            frame.previousJitter=frame.jitter;
        }
        auto raster=DlssRasterPass::JitterProjection(projection,frame.jitter,iw,ih);
        XMStoreFloat4x4(&frame.rasterProjection,raster);
        return raster;
    }
    size_t BeginOwners(Cmd cmd){
        if(!Guides())return 0;
        Change(cmd,owners.Get(),read,D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto handle=rtv->GetCPUDescriptorHandleForHeapStart();
        const float clear[4]{};
        cmd->ClearRenderTargetView(handle,clear,0,nullptr);
        return handle.ptr;
    }
    void EndOwners(Cmd cmd){
        if(Guides())Change(cmd,owners.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,read);
    }
    bool Matrices(const std::vector<Pose>& poses,DlssRasterPass::ObjectMotion& bindings){
        // Slot zero is static material. The R16 sentinel is reserved for
        // fine grains and any slot beyond the representable range.
        const U count=std::clamp(U(poses.size()),1u,65535u);
        auto slice=UploadManager::AllocateTransient(count*sizeof(XMFLOAT4X4),256);
        if(!slice)return false;
        bindings={owners.Get(),slice.resource,slice.offset,count};
        auto out=reinterpret_cast<XMFLOAT4X4*>(slice.cpuAddress);
        auto invProj=XMMatrixInverse(nullptr,XMLoadFloat4x4(&frame.rasterProjection));
        auto invView=XMMatrixInverse(nullptr,XMLoadFloat4x4(&frame.view));
        auto oldView=XMLoadFloat4x4(&frame.previousView);
        auto oldProj=XMLoadFloat4x4(&frame.previousProjection);
        auto rotation=[](const Pose& p){return XMVectorSet(p.q.x,p.q.y,p.q.z,p.q.w);};
        U valid=0;
        out[0]={};
        for(U i=1;i<count;++i){
            const auto& p=poses[i];
            if(frame.reset||!p.id||i>=previous.size()||previous[i].id!=p.id){
                out[i]={};
                continue;
            }
            const auto& old=previous[i];
            auto local=XMMatrixTranslation(-p.offset.x,-p.offset.y,-p.offset.z)*
                       XMMatrixRotationQuaternion(XMQuaternionConjugate(rotation(p)));
            auto prior=XMMatrixRotationQuaternion(rotation(old))*
                       XMMatrixTranslation(old.offset.x,old.offset.y,old.offset.z);
            const auto views=invView*local*prior*oldView;
            XMStoreFloat4x4(out+i,invProj*views*oldProj);
            ++valid;
        }
        if(frameIndex%240==0||frame.reset)
            std::printf("[CrownSR] frame=%u reset=%d slots=%u previous=%u\n",frameIndex,int(frame.reset),count-1,valid);
        return true;
    }
    ID3D12Resource* Resolve(Cmd cmd,FrameBuffer& scene,const Fracture::Device& device,Timings& times){
        guidesValid=false;
        if(!Guides())return scene.mColorBuffer;
        times.Pass("Guides");
        const auto& poses=device.DrawingTransforms();
        DlssRasterPass::ObjectMotion rigid{};
        ID3D12Resource* guides[]={pass.InputColor(),pass.HardwareDepth(),pass.Motion(),pass.ColorHistoryBias()};
        for(auto g:guides)Change(cmd,g,allRead,write);
        const bool ok=Matrices(poses,rigid)&&
            pass.RecordGuides(cmd,scene.mColorBuffer,scene.mDSBuffer,frame,&rigid);
        for(auto g:guides)Change(cmd,g,write,read);
        if(!Enabled()){
            // Frame generation alone: keep the guides, show the native scene.
            for(auto g:guides)Change(cmd,g,read,allRead);
            if(ok){
                reset=false;
                previous.assign(poses.begin(),poses.begin()+std::min<size_t>(65535,poses.size()));
                guidesValid=true;
            }
            ++frameIndex;
            return scene.mColorBuffer;
        }
        times.Pass("DLSS");
        Change(cmd,pass.Output(),allRead,write);
        const bool sampled=ok&&pass.Evaluate(cmd,quality,frameIndex,frame);
        Change(cmd,pass.Output(),write,read);
        times.Pass("Resolve");
        ID3D12Resource* result=pass.Output();
        if(sampled){
            reset=false;
            if(pass.HasDisocclusionProtection()){
                if(!frame.reset){
                    Change(cmd,pass.CompositedOutput(),allRead,write);
                    if(pass.CompositeDisocclusions(cmd,frame))result=pass.CompositedOutput();
                    Change(cmd,pass.CompositedOutput(),write,allRead);
                }
                Change(cmd,pass.HardwareDepth(),read,D3D12_RESOURCE_STATE_COPY_SOURCE);
                Change(cmd,pass.PreviousHardwareDepth(),allRead,D3D12_RESOURCE_STATE_COPY_DEST);
                reset=!pass.RecordHistoryDepth(cmd);
                Change(cmd,pass.HardwareDepth(),D3D12_RESOURCE_STATE_COPY_SOURCE,read);
                Change(cmd,pass.PreviousHardwareDepth(),D3D12_RESOURCE_STATE_COPY_DEST,allRead);
            }
            previous.assign(poses.begin(),poses.begin()+std::min<size_t>(65535,poses.size()));
        }else{
            std::printf("[CrownSR] frame=%u evaluation failed guides=%d reason=%s, restoring native\n",
                        frameIndex,int(ok),DlssRuntime::Snapshot().reason);
            // Show this frame's live scene. Rebuild at native size only
            // after this submission retires. Never present stale history.
            result=scene.mColorBuffer;
            dirty=true;
            quality=Quality::Off;
            DlssRuntime::SetInactive();
        }
        for(auto g:guides)Change(cmd,g,read,allRead);
        Change(cmd,pass.Output(),read,allRead);
        guidesValid=sampled;
        ++frameIndex;
        return result;
    }
    // Depth and motion of this frame, at render size, in GENERIC_READ.
    bool guidesValid=false;
    DlssRuntime::Frame Constants() const {
        DlssRuntime::Frame f;
        f.quality=quality;f.rayReconstruction=false;f.reset=frame.reset;
        f.inputWidth=iw;f.inputHeight=ih;f.outputWidth=ow;f.outputHeight=oh;
        f.view=frame.view;f.projection=frame.projection;
        f.previousView=frame.previousView;f.previousProjection=frame.previousProjection;
        f.jitter=frame.jitter;
        return f;
    }
};
