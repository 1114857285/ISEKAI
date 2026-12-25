// AI_NAV_CROWN_SUN. A cache contains only standing city geometry.
// Restore depth before drawing the live terrain, avatar and moving objects.
// No time slicing: even on a cache hit every new silhouette casts a shadow.
struct FixedSun {
    enum class Use { Full, Save, Restore };
    ID3D12Resource* image=nullptr;
    bool disabled=false,seen=false,valid=false;
    XMFLOAT4X4 light{};
    V eye{},look{};
    U generation=0,material=0,rest=0,ground=0;
    U byMaterial=0,byRest=0,byGround=0,byLight=0;   // R2 misses by cause
    U saves=0,hits=0,misses=0;
    // AI_NAV_CROWN_SHADOW_R2 (test build, F11). The cascade is anchored to a
    // world grid (ShadowSettings::anchoredFrom), so the key leaves out the
    // camera and adds the resting bodies; Select then runs before the
    // instance build, which a Save needs with an open view cone.
    bool anchored=false;
    Use planned=Use::Full;
    // Settling rubble and sliding soil change the resting set and the ground
    // every few frames. Refresh for those at most once per `softRefresh`
    // seconds; the cull (Device::Shadow) draws live whatever the cache lacks.
    static constexpr double softRefresh=1.0;
    std::chrono::steady_clock::time_point refreshed{};

    void End(){
        DeferredReleaseAndNull(image,"Crown.FixedSun");
    }
    bool Allocate(ID3D12Resource* atlas){
        if(image)return true;
        if(disabled)return false;
        auto desc=atlas->GetDesc();
        desc.DepthOrArraySize=1;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        auto* device=GetDirect3DDevice();
        if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_COPY_SOURCE,nullptr,IID_PPV_ARGS(&image)))){
            disabled=true;
            return false;
        }
        image->SetName(L"Crown.FixedSun");
        RegisterGpuResource(image,GpuResourceCategory::DepthStencil,GpuResourceOwnerKind::FeatureOwned,
                            4ull*desc.Width*desc.Height,"Crown.FixedSun",L"Static architecture shadow");
        return true;
    }
    Use Select(const Play& game,ID3D12Resource* atlas,const XMFLOAT4X4& matrix,bool volume,bool grid=false){
        // Sight() culls the instance stream before the light pass. Include
        // its exact inputs as well as the unjittered cascade transform.
        // material is incremented on publication, not spell submission.
        const auto g=game.Stats().generation;
        const auto m=game.device.ReleasedCells();
        const auto r=grid?game.device.RestEpoch():0u;
        const auto earth=grid?game.device.GroundRevision():0u;
        auto same=[](V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
        const bool camera=grid||(same(eye,game.eye)&&same(look,game.look));
        const bool lit=std::memcmp(&light,&matrix,sizeof(light))==0;
        const auto now=std::chrono::steady_clock::now();
        const bool soft=r!=rest||earth!=ground;
        const bool due=!grid||std::chrono::duration<double>(now-refreshed).count()>=softRefresh;
        if(!volume||!seen||g!=generation||m!=material||(soft&&due)||grid!=anchored||!camera||!lit){
            refreshed=now;
            if(grid&&seen&&volume){byMaterial+=U(m!=material);byRest+=U(r!=rest);byGround+=U(earth!=ground);byLight+=U(!lit);}
            seen=volume;valid=false;
            generation=g;material=m;rest=r;ground=earth;anchored=grid;eye=game.eye;look=game.look;light=matrix;
            ++misses;
            return Use::Full;
        }
        if(!Allocate(atlas))return Use::Full;
        if(valid){++hits;return Use::Restore;}
        ++saves;
        return Use::Save;
    }
    // The planned use, unless the static set changed after Select.
    Use Confirm(const Play& game,bool volume){
        if(planned!=Use::Full&&volume&&game.Stats().generation==generation&&
           game.device.ReleasedCells()==material)return planned;
        if(planned!=Use::Full){seen=valid=false;++misses;}
        return Use::Full;
    }
    void Transfer(Cmd cmd,ID3D12Resource* atlas,U slice,D3D12_CPU_DESCRIPTOR_HANDLE dsv,Use op){
        const bool store=op==Use::Save;
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        auto transition=InitResourceBarrier(atlas,D3D12_RESOURCE_STATE_DEPTH_WRITE,
            store?D3D12_RESOURCE_STATE_COPY_SOURCE:D3D12_RESOURCE_STATE_COPY_DEST);
        transition.Transition.Subresource=slice;
        auto cache=InitResourceBarrier(image,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_RESOURCE_BARRIER barriers[]={transition,cache};
        cmd->ResourceBarrier(store?2:1,barriers);
        D3D12_TEXTURE_COPY_LOCATION target{},source{};
        source.pResource=atlas;source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex=slice;
        target.pResource=image;target.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        if(!store)std::swap(target,source);
        // D32 depth must be copied as an entire subresource, never as a box.
        cmd->CopyTextureRegion(&target,0,0,0,&source,nullptr);
        for(auto& barrier:barriers)std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        cmd->ResourceBarrier(store?2:1,barriers);
        cmd->OMSetRenderTargets(0,nullptr,FALSE,&dsv);
        valid=true;
    }
};
