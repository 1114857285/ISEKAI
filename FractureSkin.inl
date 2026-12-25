// AI_NAV_FRACTURE_SKIN_DEVICE. One ownership atlas and one draw stream for
// standing masonry, compound rigid bodies and fine granular material.
// Included inside Fracture after Buffer, Receipt and Retire.
namespace {
enum class SurfaceOp:U { ClearSection,Impedance,Rubble,Exposure,Measure,Stress,Seam,Weld,Joint,Bearing,Publish,ClearBins,Scatter,Integrate,Clear,Uncut,Facades,Fragments,End };
constexpr const wchar_t* skinFiles[]={
    L"fracture_skin_ClearSection.cso",
    L"fracture_skin_Impedance.cso",L"fracture_skin_Rubble.cso",L"fracture_skin_Exposure.cso",
    L"fracture_skin_Measure.cso",
    L"fracture_skin_Stress.cso",
    L"fracture_skin_Seam.cso",
    L"fracture_skin_Weld.cso",
    L"fracture_skin_Joint.cso",
    L"fracture_skin_Bearing.cso",
    L"fracture_skin_Publish.cso",
    L"fracture_skin_ClearBins.cso",
    L"fracture_skin_Scatter.cso",
    L"fracture_skin_Integrate.cso",
    L"fracture_skin_Clear.cso",
    L"fracture_skin_Uncut.cso",
    L"fracture_skin_Facades.cso",
    L"fracture_skin_Fragments.cso"
};
constexpr U signalSize=16;
constexpr const char* dispatchNames[]={
    "ClearSection","Impedance","Rubble","Exposure","Measure","Stress","Seam","Weld",
    "Joint","Bearing","Publish","ClearBins","Scatter","Integrate","Clear","Uncut","Facades","Fragments"
};
static_assert(std::size(dispatchNames)==size_t(SurfaceOp::End));
struct SkinCommand {
    U total,tileCount,blockCount,faceCount;
    U bondCount,limit,indexCount,revision;
    V contact;float reach;
    V direction;float dt;
    V lower;float pitch;
    U nx,nz,stone,mode;
    V eye;float cone;
    V look;U count;
};
static_assert(sizeof(SkinCommand)==128 && std::size(skinFiles)==size_t(SurfaceOp::End));
// AI_NAV_FRACTURE_POSE_GATHER (P0-2c). With the rubble on the GPU solver the
// draw palette is built on the GPU (Res/fracture_pose.hlsl) from the bodies of
// the last two resolved steps and Assembly::sources, which changes only when
// a piece is made or removed. It replaces DisplayPose and its upload of 32
// bytes per slot each frame. DX12_FRACTURE_POSE_CHECK=1 also uploads the CPU
// palette and logs the largest difference (it must stay at rounding level).
struct PoseGather {
    struct Constants {
        U count,latestSerial,previousSerial,latestCount;
        U previousCount,grains,hasPrevious,patches;
        float blend,sleepTime,unused0,unused1;
    };
    struct PatchRecord { U index,unused[3]; Assembly::PoseSource s; };
    static_assert(sizeof(PatchRecord)==96&&sizeof(Assembly::Transform)==32);
    enum Op:U{Scatter,Gather,CheckClear,Check,Ops};
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso[Ops];
    Buffer table,display,checks;
    Receipt receipt;
    std::vector<PatchRecord> patches;
    std::vector<U> seen;
    U capacity=0,stamp=0;
    bool checking=false,ready=false,used=false;
    struct Tally { U frames=0,flagged=0,ids=0; float offset=0,turn=0; } tally;
    ~PoseGather(){for(auto& p:pso)Retire(p);Retire(root);}
    bool Init(ID3D12Device* d){
        D3D12_ROOT_PARAMETER p[10]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants={0,0,sizeof(Constants)/4};
        for(U i=1;i<10;++i){
            p[i].ParameterType=i<=6?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            p[i].Descriptor.ShaderRegister=i<=6?i-1:i-7;
        }
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters=10;desc.pParameters=p;
        ComPtr<ID3DBlob> blob;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr))||
           FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.PoseRoot",L"Volume");
        constexpr const wchar_t* files[Ops]={L"fracture_pose_Scatter.cso",L"fracture_pose_Gather.cso",
                                             L"fracture_pose_CheckClear.cso",L"fracture_pose_Check.cso"};
        for(U i=0;i<Ops;++i){
            ComPtr<ID3DBlob> cs;
            if(!LegionDevice::LoadShader(files[i],cs))return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();
            ps.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
            if(FAILED(d->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso[i]))))return false;
            RegisterGpuResource(pso[i].Get(),GpuResourceCategory::PipelineState,owned,0,"Fracture.PosePSO",files[i]);
        }
        checking=GetEnvironmentFlag(L"DX12_FRACTURE_POSE_CHECK",false);
        // DX12_FRACTURE_POSE_GATHER=0: the CPU palette, for comparisons.
        if(!GetEnvironmentFlag(L"DX12_FRACTURE_POSE_GATHER",true)){std::puts("[FracturePose] gather off (DX12_FRACTURE_POSE_GATHER=0)");return true;}
        ready=checks.Allocate(32,rw,"Fracture.PoseCheck")&&receipt.Allocate(5);
        return ready;
    }
    void Report(const Assembly& a){
        const U* x=receipt.Completed();
        if(!x)return;
        float offset,turn;
        std::memcpy(&offset,x,4);std::memcpy(&turn,x+1,4);
        ++tally.frames;tally.ids+=x[2];tally.flagged+=x[3]?1u:0u;
        tally.offset=std::max(tally.offset,offset);tally.turn=std::max(tally.turn,turn);
        if(x[2]||x[3]||tally.frames%240==0)
            std::printf("[FracturePose] checked=%u frames, flagged=%u; this frame: offset=%.6f m turn=%.3g ids=%u slots=%u; worst offset=%.6f m turn=%.3g\n",
                tally.frames,tally.flagged,offset,turn,x[2],x[3],tally.offset,tally.turn);
        if(x[3]&&tally.flagged<=40)a.DebugPose(x[4]);
        receipt.serial=0;
    }
    // Builds the draw palette (and the sediment records after it) in
    // `display` and returns its address, or 0 when the CPU palette must be
    // used: the Jolt world, no resolved step yet, or a failure.
    D3D12_GPU_VIRTUAL_ADDRESS Run(ID3D12GraphicsCommandList* cmd,Assembly& a,const std::vector<Grain>& sediment){
        if(!ready)return 0;
        PhysicsWorld::RenderBodies bodies;
        if(!a.RenderBodies(bodies))return 0;
        const U count=U(a.palette.size()),grains=U(sediment.size());
        if(a.sources.size()<count)a.sources.resize(count);
        if(count>capacity||!table.gpu){
            U grown=std::max(8192u,capacity);
            while(grown<count)grown*=2;
            Retire(table.gpu);Retire(display.gpu);
            if(!table.Allocate(sizeof(Assembly::PoseSource)*U64(grown),rw,"Fracture.PoseSources")||
               !display.Allocate(sizeof(Assembly::Transform)*U64(grown+maxGrains),rw,"Fracture.PosePalette")){ready=false;return 0;}
            capacity=grown;a.sourcesReset=true;
        }
        patches.clear();
        if(a.sourcesReset){
            patches.resize(count);
            for(U i=0;i<count;++i)patches[i]={i,{},a.sources[i]};
            a.sourcesReset=false;
        }else{
            // A slot freed and reused in one frame is listed twice: send it
            // once, or two threads of Scatter would race for it.
            if(seen.size()<count)seen.resize(count,0);
            ++stamp;
            for(U i:a.sourceDirty)if(i<count&&seen[i]!=stamp){seen[i]=stamp;patches.push_back({i,{},a.sources[i]});}
        }
        a.sourceDirty.clear();
        Constants k{count,bodies.latestSerial,bodies.previousSerial,bodies.latestCount,
                    bodies.previousCount,grains,bodies.previous?1u:0u,U(patches.size()),
                    a.DisplayBlend(),bodies.sleepTime,0,0};
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRoot32BitConstants(0,sizeof(k)/4,&k,0);
        auto uavBarrier=[&](Buffer& b){
            D3D12_RESOURCE_BARRIER u{};u.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;u.UAV.pResource=b.gpu.Get();
            cmd->ResourceBarrier(1,&u);
        };
        table.Change(cmd,rw);display.Change(cmd,rw);
        if(!patches.empty()){
            auto slice=UploadManager::AllocateTransient(patches.size()*sizeof(PatchRecord),256);
            if(!slice)return 0;
            std::memcpy(slice.cpuAddress,patches.data(),patches.size()*sizeof(PatchRecord));
            cmd->SetComputeRootShaderResourceView(5,slice.gpuAddress);
            cmd->SetComputeRootUnorderedAccessView(8,table.gpu->GetGPUVirtualAddress());
            cmd->SetPipelineState(pso[Scatter].Get());
            cmd->Dispatch(ceilDiv(U(patches.size()),64u),1,1);
            uavBarrier(table);
        }
        table.Change(cmd,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        D3D12_GPU_VIRTUAL_ADDRESS grainAddress=bodies.latest->GetGPUVirtualAddress();
        if(grains){
            auto slice=UploadManager::AllocateTransient(sediment.size()*sizeof(Grain),256);
            if(!slice)return 0;
            std::memcpy(slice.cpuAddress,sediment.data(),sediment.size()*sizeof(Grain));
            grainAddress=slice.gpuAddress;
        }
        cmd->SetComputeRootShaderResourceView(1,table.gpu->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(2,bodies.latest->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(3,(bodies.previous?bodies.previous:bodies.latest)->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(4,grainAddress);
        cmd->SetComputeRootUnorderedAccessView(7,display.gpu->GetGPUVirtualAddress());
        cmd->SetPipelineState(pso[Gather].Get());
        cmd->Dispatch(ceilDiv(count+grains,64u),1,1);
        uavBarrier(display);
        if(checking){
            Report(a);
            if(!receipt.serial){
                const auto& shown=a.DisplayPose();
                auto slice=UploadManager::AllocateTransient(U64(count)*sizeof(Assembly::Transform),256);
                if(slice){
                    std::memcpy(slice.cpuAddress,shown.data(),U64(count)*sizeof(Assembly::Transform));
                    checks.Change(cmd,rw);
                    cmd->SetComputeRootUnorderedAccessView(9,checks.gpu->GetGPUVirtualAddress());
                    cmd->SetPipelineState(pso[CheckClear].Get());
                    cmd->Dispatch(1,1,1);
                    uavBarrier(checks);
                    cmd->SetComputeRootShaderResourceView(6,slice.gpuAddress);
                    cmd->SetPipelineState(pso[Check].Get());
                    cmd->Dispatch(ceilDiv(count,64u),1,1);
                    uavBarrier(checks);
                    receipt.Copy(cmd,checks,0,5,0);
                }
            }
        }
        display.Change(cmd,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        used=true;
        return display.gpu->GetGPUVirtualAddress();
    }
};

struct SkinRuntime {    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso[size_t(SurfaceOp::End)];
    Buffer table[3],upload[3],owners,chips,nodes,section,report,arguments,geometry;
    Buffer occluders;
    ShadowStream shadow;
    ScreenCull screen;
    std::vector<StaticWorldGpuBatch::Bin> depthBins;
    std::vector<PrimitiveMeshKind> depthKinds;
    std::vector<StaticWorldGpuBatch::Bin> bins;
    SkinCommand data{};
    Receipt feedback,pressure;
    U waveBase=0;
    // Topology never creates a weld across structure IDs. Use enclosing
    // atlas intervals, not an assumption that map authors grouped the tiles.
    struct SiteRange {
        U first=~0u,end=0,bond=~0u,stop=0;
    };
    std::vector<SiteRange> ranges;
    U localEdits=0;
    std::uint64_t scannedCells=0;
    bool BuildRanges(const Topology& t) {
        ranges.assign(t.tiles.size()+1,SiteRange{});
        for(const auto& tile:t.tiles){
            if(tile.unused>=ranges.size())return false;
            auto& r=ranges[tile.unused];
            r.first=std::min(r.first,tile.base);
            r.end=std::max(r.end,tile.base+tile.count);
        }
        const auto& labels=assembly.CellTiles();
        for(U i=0;i<t.bonds.size();++i){
            const auto& edge=t.bonds[i];
            const U site=t.tiles[labels[edge.a]].unused;
            if(t.tiles[labels[edge.b]].unused!=site)return false;
            auto& r=ranges[site];
            r.bond=std::min(r.bond,i);
            r.stop=i+1u;
        }
        return true;
    }
    Assembly assembly;
    bool loadView=false;
    bool pendingFacades=false;
    U displayedLoads=~0u;
    U displayedCuts=0;
    std::vector<Grain> sediment;
    Impact last{},chipImpact{};
    float transmission=0;
    U samples=0,prior=0,reactivate=0;
    bool planned=false;
    bool clear=true,uploaded=false,failed=false;
    ~SkinRuntime(){
        if(assembly.Moving()){float unused;assembly.FinishMove(unused);}
        for(auto& p:pso)Retire(p);
        Retire(root);
    }
    bool Init(const Topology& t,const Heightfield& h,const Skin& s) {
        ID3D12Device* d=GetDirect3DDevice();
        if(!d||s.solids.size()!=t.tiles.size()||s.grid.size()<h.heights.size()+1+6*(t.tiles.size()+1)||
            s.grid.front()!=h.heights.size()+1+6*(t.tiles.size()+1)||
            h.nx!=s.nx||h.nz!=s.nz||s.step!=h.pitch||s.facings.size()>65535u*128u)return false;
        for(const auto& f:s.facings)if(f.cell>=t.total)return false;
        for(U i=0;i<t.tiles.size();++i)
            if(t.tiles[i].source!=i||t.tiles[i].unused>t.tiles.size()||t.tiles[i].mask)return false;
        D3D12_ROOT_PARAMETER p[17]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants={0,0,sizeof(SkinCommand)/4};
        for(U i=1;i<17;++i) {
            p[i].ParameterType=i<=8?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            p[i].Descriptor.ShaderRegister=i-(i<=8?1:9);
        }
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters=17;desc.pParameters=p;
        ComPtr<ID3DBlob> blob;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr)) ||
            FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"Fracture.SkinRoot",L"Volume");
        for(U i=0;i<std::size(pso);++i) {
            ComPtr<ID3DBlob> cs;
            if(!LegionDevice::LoadShader(skinFiles[i],cs))return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();
            ps.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
            if(FAILED(d->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso[i]))))return false;
            RegisterGpuResource(pso[i].Get(),GpuResourceCategory::PipelineState,owned,0,"Fracture.SkinPSO",skinFiles[i]);
        }
        auto input=[&](U idx,const auto& vec,const char* name) {
            const std::size_t stride=sizeof(vec[0]);
            std::array<char,sizeof(Facing)> empty{};
            auto totalBytes=std::max(stride,vec.size()*stride);
            const void* pData=vec.empty()?static_cast<const void*>(empty.data()):vec.data();
            return upload[idx].Upload(pData,totalBytes,name)&&
                table[idx].Allocate(totalBytes,D3D12_RESOURCE_STATE_COPY_DEST,name,false);
        };
        auto done=[](const char* stage){CrownShader::Boot(stage);return true;};
        data.bondCount=U(t.bonds.size());data.total=t.total;data.tileCount=U(t.tiles.size());
        data.blockCount=ceilDiv(t.total);data.faceCount=U(s.facings.size());
        data.lower=h.lower;data.pitch=h.pitch;data.nx=h.nx;data.nz=h.nz;
        data.stone=PrimitiveMaterialFlag_BlockSurface;
        data.limit=data.tileCount+data.faceCount+t.total+maxGrains;
        waveBase=std::max(65536u,16u*(data.tileCount+1u));
        std::printf("[FractureSkin] configure tiles=%u faces=%u limit=%u cells=%u grid=%zu\n",
            data.tileCount,data.faceCount,data.limit,t.total,s.grid.size());
        return input(0,s.solids,"Skin.Finishes")&&input(1,s.facings,"Skin.Decor")&&
            input(2,s.grid,"Skin.Bins")&&
            owners.Allocate(4ull*(t.total+2ull*data.tileCount+8ull*Assembly::mostCuts),rw,"Skin.Owners")&&
            nodes.Allocate(32ull*t.total,rw,"Skin.Nodes")&&
            section.Allocate(4ull*(waveBase+3u*pressureVolume),rw,"Skin.Section")&&pressure.Allocate(pressureVolume)&&
            chips.Allocate(sizeof(Assembly::Chip)*t.total,rw,"Skin.Chips")&&
            report.Allocate(4ull*signalSize,rw,"Skin.Events")&&feedback.Allocate(signalSize)&&
            arguments.Allocate(4u*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),rw,"Skin.DrawArgs")&&
            occluders.Allocate(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),D3D12_RESOURCE_STATE_COPY_DEST,"Skin.Occluders",false)&&
            done(" skin")&&shadow.Init(d,data.limit)&&screen.Init(d)&&gather.Init(d)&&done(" culling")&&
            geometry.Allocate(sizeof(PrimitiveInstanceData)*data.limit,rw,"Skin.Indirect")&&
            assembly.Init(t,s)&&done(" rubble")&&BuildRanges(t)&&assembly.Terrain(h,0,0,h.nx,h.nz)&&done(" land");
    }
    void Reset(const Heightfield* initial){
        failed=!assembly.Reset(initial!=nullptr);
        if(!failed&&initial)failed=!assembly.Terrain(*initial,0,0,initial->nx,initial->nz);
        moveFailures=0;
        sediment.clear();
        reactivate=prior=samples=0;last={};
        planned=false;granularTime=0;clear=true;pressure.serial=feedback.serial=0;data.revision=0;
    }
    void Read(){
        const U* x=feedback.Completed();
        if(!x)return;
        ++samples;
        if(prior!=x[0]||samples==1||samples%40==0||x[5]||x[7]){
            // enclosed: cells inside interior runs that were not drawn at all
            // (AI_NAV_PHYSICS_RENDER_INTERIOR); they still count as represented.
            std::printf("[FractureSkin] sample=%u edit=%u chipDraw=%u solidDraw=%u asleep=%u chips=%u invalid=%u visible=%u overflow=%u represented=%u liveCells=%u contacts=%u splits=%u peak=%u enclosed=%u\n",
                samples,x[0],x[1],x[2],x[3],x[4],x[5],x[6],x[7],x[8],
                assembly.liveCells,assembly.landings,assembly.splits,assembly.peakActive,x[9]);
            prior=x[0];
        }
        failed|=x[5]!=0||x[7]!=0;
        feedback.serial=0;
    }
    static bool Upload(ID3D12GraphicsCommandList* cmd,Buffer& to,const void* source,U64 bytes,U64 offset=0) {
        if(offset+bytes>to.gpu->GetDesc().Width)return false;
        auto slice=UploadManager::AllocateTransient(bytes,256);
        if(!slice)return false;
        std::memcpy(slice.cpuAddress,source,bytes);
        to.Change(cmd,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyBufferRegion(to.gpu.Get(),offset,slice.resource,slice.offset,bytes);
        to.Change(cmd,rw);
        return true;
    }
    // What changed of the owners since the last time (Assembly::stale).
    bool UploadOwners(ID3D12GraphicsCommandList* cmd){
        static const bool pages=GetEnvironmentFlag(L"DX12_FRACTURE_OWNER_PAGES",true);
        auto& a=assembly;
        const U n=U(a.owners.size()),last=(n-1)>>10;
        const auto stale=[&](U k){return k<=last&&(a.stale[k>>6]>>(k&63u)&1u);};
        struct Run {U from,to;};
        static std::vector<Run> runs;
        runs.clear();
        U words=0;
        if(!pages){runs.push_back({0,n});words=n;}
        else for(U k=0;k<=last;){
            if(!(k&63u)&&!a.stale[k>>6]){k+=64;continue;}
            if(!stale(k)){++k;continue;}
            const U from=k<<10;
            while(stale(k))++k;
            runs.push_back({from,std::min(n,k<<10)});words+=runs.back().to-from;
        }
        std::fill(a.stale.begin(),a.stale.end(),0ull);
        if(!words)return true;
        auto slice=UploadManager::AllocateTransient(words*sizeof(U),256);
        if(!slice)return false;
        owners.Change(cmd,D3D12_RESOURCE_STATE_COPY_DEST);
        U64 at=0;
        for(const auto& r:runs){
            const U64 bytes=U64(r.to-r.from)*sizeof(U);
            std::memcpy(slice.cpuAddress+at,a.owners.data()+r.from,bytes);
            cmd->CopyBufferRegion(owners.gpu.Get(),U64(r.from)*sizeof(U),slice.resource,slice.offset+at,bytes);
            at+=bytes;
        }
        owners.Change(cmd,rw);
        ownerWords+=words;++ownerCopies;
        if(ownerCopies%200==0){
            std::printf("[FractureOwners] %.0f KB in each of 200 updates, of %.0f\n",ownerWords/200.*sizeof(U)/1024.,n*sizeof(U)/1024.);
            ownerWords=0;
        }
        return true;
    }
    U64 ownerWords=0;
    U ownerCopies=0;
    // Rows of the input tables that have changed: decorations (Device::Decorate,
    // burnt and swaying leaves) and stems that lean. The last word on each counts.
    std::vector<std::pair<U,Facing>> redecorated;
    std::vector<std::pair<U,Finish>> leaning;
    std::vector<std::pair<U,U>> rewritten;          // row of the table, place in the list
    V gaze{0,0,1};         // of the camera, for whom nothing need be solved behind his back (Assembly::Foresee)
    template<class Row> bool Rewrite(ID3D12GraphicsCommandList* cmd,std::vector<std::pair<U,Row>>& rows,U index){
        if(rows.empty())return true;
        // A row is over a hundred bytes and a storm moves tens of thousands of
        // them: put their numbers in order and copy each once, to where it is read.
        auto& order=rewritten;
        order.resize(rows.size());
        for(U k=0;k<U(rows.size());++k)order[k]={rows[k].first,k};
        if(!std::is_sorted(order.begin(),order.end()))Phys::ParallelSort(order.begin(),order.end(),std::less<>{});
        size_t last=0;
        for(size_t k=1;k<order.size();++k){if(order[k].first!=order[last].first)++last;order[last]=order[k];}
        order.resize(last+1);
        auto& to=table[index];
        const auto was=to.state;
        to.Change(cmd,D3D12_RESOURCE_STATE_COPY_DEST);           // an input table: never writable by a shader
        for(size_t k=0;k<order.size();){
            size_t n=1;
            while(k+n<order.size()&&n<2048&&order[k+n].first==order[k].first+n)++n;
            auto slice=UploadManager::AllocateTransient(n*sizeof(Row),256);
            if(!slice)return false;
            for(size_t j=0;j<n;++j)std::memcpy(slice.cpuAddress+j*sizeof(Row),&rows[order[k+j].second].second,sizeof(Row));
            cmd->CopyBufferRegion(to.gpu.Get(),U64(order[k].first)*sizeof(Row),slice.resource,slice.offset,n*sizeof(Row));
            k+=n;
        }
        to.Change(cmd,was);
        rows.clear();
        return true;
    }
    bool Redecorate(ID3D12GraphicsCommandList* cmd){return Rewrite(cmd,redecorated,1)&&Rewrite(cmd,leaning,0);}
    const std::vector<Assembly::Transform>* shown=nullptr;
    PoseGather gather;
    bool cpuPoses=false;   // the DLSS guides read the drawn poses on the CPU (Device::DrawingTransforms)
    double poseMs=0;
    U64 poseSlots=0;
    U poseDraws=0;
    template<class T> bool Bind(T& s,bool draw=false) {
        if(failed)return false;
        auto* cmd=s.cmd;
        if(clear) {
            U zero[signalSize]{};
            if(!Upload(cmd,report,zero,sizeof(zero)))return false;
            clear=false;
        }
        if(assembly.changed) {
            auto& a=assembly;
            if(!UploadOwners(cmd))return false;
            if(!a.birth.empty()) {
                if(a.chipCount<a.birth.size()||!Upload(cmd,chips,a.birth.data(),
                    a.birth.size()*sizeof(Assembly::Chip),(a.chipCount-a.birth.size())*sizeof(Assembly::Chip)))return false;
                a.birth.clear();
            }
            a.changed=false;
        }
        // Tail after the ownership flags. The ordinary path never uploads
        // the heat map and physics never reads it back from rendering.
        if(draw&&loadView&&displayedLoads!=assembly.loadRevision){
            if(!Upload(cmd,owners,assembly.loadRatio.data(),assembly.loadRatio.size()*sizeof(float),
                       assembly.owners.size()*sizeof(U)))return false;
            displayedLoads=assembly.loadRevision;
        }
        if(displayedCuts!=assembly.cutRevision){
            static std::vector<float> planes;
            planes.assign(8*Assembly::mostCuts,0.f);
            for(size_t k=0;k<assembly.cuts.size();++k){
                const auto& c=assembly.cuts[k];
                const float row[8]={c.normal.x,c.normal.y,c.normal.z,c.normal.x*c.at.x+c.normal.y*c.at.y+c.normal.z*c.at.z,0,0,0,0};
                const float hole[8]={c.at.x,c.at.y,c.at.z,0,c.normal.x,c.normal.y,c.normal.z,c.hole};
                std::copy_n(c.hole>0?hole:row,8,&planes[8*k]);
            }
            if(!Upload(cmd,owners,planes.data(),planes.size()*sizeof(float),(U64(data.total)+2ull*data.tileCount)*sizeof(U)))return false;
            displayedCuts=assembly.cutRevision;
        }
        static_assert(sizeof(Grain)==sizeof(Assembly::Transform));
        // AI_NAV_FRACTURE_POSE_GATHER: the draw palette from the GPU world when
        // there is one; the upload otherwise, and for the edit passes (they
        // can run before this frame's steps, which may then rewrite the
        // bodies they would read).
        using PoseClock=std::chrono::steady_clock;
        const auto poseStart=PoseClock::now();
        D3D12_GPU_VIRTUAL_ADDRESS poseAddress=draw?gather.Run(cmd,assembly,sediment):0;
        if(poseAddress){
            shown=cpuPoses?&assembly.DisplayPose():&assembly.palette;
        }else{
            const auto bytes=assembly.palette.size()*sizeof(Assembly::Transform);
            const auto extra=draw?sediment.size()*sizeof(Grain):0;
            auto poses=UploadManager::AllocateTransient(bytes+extra,256);
            if(!poses)return false;
            const auto& transforms=draw?assembly.DisplayPose():assembly.palette;
            std::memcpy(poses.cpuAddress,transforms.data(),bytes);
            if(draw)shown=&transforms;
            if(extra)std::memcpy(static_cast<char*>(static_cast<void*>(poses.cpuAddress))+bytes,sediment.data(),extra);
            poseAddress=poses.gpuAddress;
        }
        if(draw){
            // The CPU cost of the draw palette, either way (AI_NAV_FRACTURE_POSE_GATHER).
            poseMs+=std::chrono::duration<double,std::milli>(PoseClock::now()-poseStart).count();
            poseSlots+=assembly.palette.size();
            if(++poseDraws==600){
                std::printf("[FracturePose] palette %s: %.3f ms per frame, %.0f slots\n",gather.used?"gpu":"cpu",poseMs/poseDraws,double(poseSlots)/poseDraws);
                poseMs=0;poseSlots=0;poseDraws=0;
            }
            gather.used=false;
        }
        cmd->SetComputeRootSignature(root.Get());
        const Buffer* inputs[]={s.tables,s.tables+1,table,table+1,table+2,s.tables+4,s.tables+2};
        Buffer* write[]={&nodes,&section,&owners,&chips,&report,&geometry,&arguments,&s.events};
        for(U i=0;i<7;++i)cmd->SetComputeRootShaderResourceView(1+i,inputs[i]->Address());
        cmd->SetComputeRootShaderResourceView(8,poseAddress);
        for(U i=0;i<8;++i)cmd->SetComputeRootUnorderedAccessView(9+i,write[i]->Address());
        return true;
    }
    template<class T> void Dispatch(T& s,SurfaceOp op,U n,bool lattice=false) {
        if(!n)return;
        if(s.trace)s.trace->Pass(dispatchNames[U(op)]);
        s.cmd->SetComputeRoot32BitConstants(0,sizeof(data)/4,&data,0);
        s.cmd->SetPipelineState(pso[U(op)].Get());
        s.cmd->Dispatch(lattice?std::min(n,65535u):n,lattice?ceilDiv(n,65535u):1u,1);
        s.Barrier();
    }
    template<class T> void Begin(T& s) {
        if(!uploaded) {
            for(U i=0;i<3;++i) {
                auto& dst=table[i];
                s.cmd->CopyBufferRegion(dst.gpu.Get(),0,upload[i].gpu.Get(),0,dst.gpu->GetDesc().Width);
                dst.Change(s.cmd,read);
            }
            uploaded=true;
        } else if(s.uploadSlot<0)for(auto& b:upload)Retire(b.gpu);
        Read();
        geometry.Change(s.cmd,rw);arguments.Change(s.cmd,rw);
    }
    // What a blow says to the edit kernels.
    void Aim(const Impact& h){
        data.revision=h.sequence;
        data.contact=h.contact;
        data.reach=std::max(h.carve.radii.x,h.carve.radii.z);
        data.direction=h.radial?h.normal:h.travel;
        const auto length=[](V v){return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);};
        if(length(data.direction)<.001f)data.direction=h.normal*-1.f;
        data.direction=data.direction*(1.f/std::max(.001f,length(data.direction)));
        data.mode=(h.carve.radii.y<data.reach*.8f?1u:0u)|(h.collision?2u:0u)|(h.radial?4u:0u)|(h.settlement?8u:0u);
    }
    // AI_NAV_CROWN_STRIKES: blows on structures that have nothing in common.
    // Every stage runs for all of them before the one barrier that ends it.
    template<class T> bool Blows(T& s,const Impact& h){
        data.revision=h.sequence;
        if(!Bind(s))return false;
        const auto view=data;
        struct Blow {decltype(data) at;U cells,edges;};
        static std::vector<Blow> blows;
        blows.clear();
        const auto add=[&](const Impact& i){
            data=view;Aim(i);
            data.revision=h.sequence;data.count=0;data.dt=0;
            if(i.struck>=ranges.size()||!ranges[i.struck].end)return;
            data.mode|=128u|(i.struck<<8);
            const auto& r=ranges[i.struck];
            data.faceCount=r.first;data.blockCount=r.end;
            data.indexCount=r.stop?r.bond:0u;data.bondCount=r.stop;
            blows.push_back({data,ceilDiv(r.end-r.first),r.stop?ceilDiv(r.stop-r.bond):0u});
            scannedCells+=r.end-r.first;++localEdits;
        };
        add(h);
        for(const auto& i:h.rest)add(i);
        data=view;
        if(blows.empty())return false;
        for(const auto op:{SurfaceOp::ClearSection,SurfaceOp::Measure,SurfaceOp::Stress,SurfaceOp::Seam,SurfaceOp::Weld,
                           SurfaceOp::Joint,SurfaceOp::Bearing,SurfaceOp::Publish}){
            if(s.trace)s.trace->Pass(dispatchNames[U(op)]);
            s.cmd->SetPipelineState(pso[U(op)].Get());
            for(const auto& i:blows){
                const U n=op==SurfaceOp::ClearSection||op==SurfaceOp::Stress?1u:op==SurfaceOp::Joint?i.edges:i.cells;
                if(!n)continue;
                s.cmd->SetComputeRoot32BitConstants(0,sizeof(i.at)/4,&i.at,0);
                const bool lattice=op!=SurfaceOp::Joint;
                s.cmd->Dispatch(lattice?std::min(n,65535u):n,lattice?ceilDiv(n,65535u):1u,1);
            }
            s.Barrier();
        }
        return true;
    }
    template<class T> bool Edit(T& s,const Impact& h) {
        last=h;
        if(!h.rest.empty())return Blows(s,h);
        Aim(h);
        if(h.squeeze)data.mode|=16u;
        // Hydraulic yield uses connectivity, not the radial cutter. The
        // high bits select exactly the failed structure, independent of map.
        if(h.slice)data.mode=8u|128u|(h.struck<<8);
        else if(h.flooded)data.mode=8u|32u|(h.ReleasedSite()<<8);
        else if(h.collision&&h.struck&&!h.body)data.mode|=128u|(h.struck<<8);
        else if(h.settlement){
            // The medium grid is scratch storage, rebuilt before a pressure
            // event. Never overwrite the two live pressure fields behind it.
            const U n=U(h.failedBearings.size());
            if(!n||n>pressureVolume||n>data.tileCount+1u)return false;
            if(!Upload(s.cmd,section,h.failedBearings.data(),sizeof(U)*n,sizeof(U)*waveBase))return false;
            data.mode=8u|64u|(n<<8);
        }
        data.count=assembly.Slot(h.body);
        transmission=h.radial?1.f:assembly.Transmission(h.body,data.reach);
        data.dt=transmission;
        if(!Bind(s))return false;
        // The edit kernels do not read the camera. Reuse its seven root
        // constants for the swept shape without increasing the D3D12 root.
        const auto view=data;
        if(h.slice){data.look=h.travel;data.cone=h.hole;data.eye={h.length,0,0};}
        if(h.squeeze){data.eye=h.carve.center;data.look=h.carve.radii;data.cone=h.overhang;}
        U blocks=data.blockCount,edges=data.bondCount,sections=ceilDiv(data.tileCount+1u);
        if(data.mode&(32u|128u)){
            const U site=data.mode>>8u;
            if(site>=ranges.size()||!ranges[site].end){data=view;return false;}
            const auto& r=ranges[site];
            // In single-site edits only: [nFaces,nBlocks) cells and
            // [indexCount,bondCount) edges. Restore the draw constants below.
            data.faceCount=r.first;data.blockCount=r.end;
            data.indexCount=r.stop?r.bond:0u;data.bondCount=r.stop;
            blocks=ceilDiv(r.end-r.first);edges=r.stop-data.indexCount;sections=1;
            scannedCells+=r.end-r.first;
            if(++localEdits==1||localEdits%100==0)
                std::printf("[FractureRange] n=%u site=%u cells=%u edges=%u meanCells=%.1f total=%u\n",
                    localEdits,site,r.end-r.first,edges,double(scannedCells)/localEdits,data.total);
        }
        Dispatch(s,SurfaceOp::ClearSection,sections);
        // A previous impact can have split this generation while its cast
        // was queued. Do not select the new occupant of a recycled slot.
        if(h.body&&!data.count){data=view;return true;}
        if(h.radial){
            Dispatch(s,SurfaceOp::Impedance,ceilDiv(pressureVolume));
            if(assembly.dirty)Dispatch(s,SurfaceOp::Rubble,data.blockCount,true);
            Dispatch(s,SurfaceOp::Exposure,ceilDiv(pressureVolume));
            if(s.trace)s.trace->Pass("PressureReadback");
            pressure.Copy(s.cmd,section,waveBase+pressureVolume*(1u+(h.sequence&1u)),pressureVolume,h.sequence);
        }
        Dispatch(s,SurfaceOp::Measure,blocks,true);
        Dispatch(s,SurfaceOp::Stress,sections);
        Dispatch(s,SurfaceOp::Seam,blocks,true);
        Dispatch(s,SurfaceOp::Weld,blocks,true);
        Dispatch(s,SurfaceOp::Joint,ceilDiv(edges));
        Dispatch(s,SurfaceOp::Bearing,blocks,true);
        Dispatch(s,SurfaceOp::Publish,blocks,true);
        data=view;
        return true;
    }
    bool Apply(std::vector<Assembly::Selection>& selected,std::vector<Assembly::Selection>& standing) {
        if(last.body&&!assembly.Slot(last.body))return selected.empty()&&standing.empty();
        assembly.wave=last.radial?pressure.Completed():nullptr;
        if(last.radial&&(!assembly.wave||pressure.revision!=last.sequence))return false;
        assembly.waveReach=last.carve.radii.x;
        struct ClearWave {
            Assembly& a;
            ~ClearWave(){a.wave=nullptr;}
        } done{assembly};
        if(!last.settlement&&!last.collision&&(!last.body||assembly.Slot(last.body))){
            reactivate=assembly.chipCount;
            chipImpact=last;
        }
        if(!last.rest.empty()){
            // Each its own cells, and its own push.
            const auto site=[&](const Assembly::Selection& i){return assembly.StructureOf(i.cell&0x7fffffffu);};
            std::stable_sort(standing.begin(),standing.end(),[&](const auto& a,const auto& b){return site(a)<site(b);});
            std::vector<Assembly::Selection> own;
            const auto release=[&](const Impact& h){
                const auto from=std::lower_bound(standing.begin(),standing.end(),h.struck,[&](const auto& a,U b){return site(a)<b;});
                auto to=from;
                while(to!=standing.end()&&site(*to)==h.struck)++to;
                own.assign(from,to);
                return own.empty()||assembly.Apply(own,h);
            };
            if(!release(last))return false;
            for(const auto& h:last.rest)if(!release(h))return false;
            return true;
        }
        if(!last.body)return assembly.Apply(standing,last);
        if(!assembly.Apply(selected,last))return false;
        if(standing.empty())return true;
        auto splash=last;splash.body=0;
        splash.carve.radii=splash.carve.radii*transmission;
        return assembly.Apply(standing,splash,false);
    }
    Phys::FrameTime PlanFrame(float wall) {
        planned=true;
        return assembly.PlanFrame(wall);
    }
    void Advance(bool waiting,bool overlap=false) {
        planned=false;
        if(failed)return;
        // Keep the target generation stable. Reserved ticks consume slots
        // from the next grant instead of creating an unbounded second debt.
        if(waiting&&last.body)return;
        const unsigned ticks=assembly.ReservedTicks();
        const bool ok=assembly.Move(overlap);
        if(!assembly.Moving())MoveResult(ok);
        granularTime+=float(ticks*Dynamics::tick);
    }
    void MoveResult(bool ok) {
        // A failed step is retried next frame; only 30 in a row stop the city.
        if(!ok){
            if(++moveFailures>=30){
                failed=true;
                std::puts("[Fracture] FAILED: the physics step failed 30 frames in a row");std::fflush(stdout);
            }else{std::printf("[Fracture] physics step failed (%u in a row), retrying\n",moveFailures);std::fflush(stdout);}
        }else moveFailures=0;
    }
    float granularTime=0;
    U moveFailures=0;
    template<class T> bool Draw(T& s,PrimitiveRenderer& renderer,const RenderFrameContext* camera) {
        data.indexCount=s.c.indexCount;
        const U grains=U(sediment.size());
        data.count=assembly.chipCount+grains;
        // One stream, packed from both ends. A chip replaces exactly one
        // original material cell. Assigning geometry by chip index gives
        // provably bounded bins even when every piece remains visible.
        U start=data.limit-data.count,indices=0;
        bins.assign(1,StaticWorldGpuBatch::Bin{0,start,data.indexCount});
        s.kinds.resize(1);
        for(U b=0;b<std::min(data.count,3u);++b){
            auto kind=PrimitiveMeshKind(U(PrimitiveMeshKind::FractureSpall)+b);
            const U indexCount=renderer.PrimitiveIndexCount(kind);
            if(!indexCount||indexCount>255u)return false;
            indices|=indexCount<<(8u*b);
            const U capacity=data.count/3u+U(b<data.count%3u);
            bins.push_back({start,capacity,indexCount});s.kinds.push_back(kind);
            start+=capacity;
        }
        geometry.Change(s.cmd,rw);arguments.Change(s.cmd,rw);
        if(!Bind(s,true))return false;
        data.count=assembly.chipCount;
        data.mode=0;
        if(data.count&&granularTime>0){
            if(reactivate){
                // Edit() may already have submitted the NEXT impact. The
                // chips need the spatial data for the published one.
                data.contact=chipImpact.contact;
                data.direction=chipImpact.travel;
                data.reach=std::max(chipImpact.carve.radii.x,chipImpact.carve.radii.z);
            }
            const float advance=std::min(granularTime,.2f);
            const U steps=U(std::clamp(std::ceil(advance*120.f),1.f,24.f));
            data.dt=advance/steps;
            granularTime-=advance;
            for(U j=0;j<steps;++j){
                data.mode=reactivate;
                if(reactivate&&chipImpact.radial)data.mode|=0x80000000u|((chipImpact.sequence&1u)<<30u);
                Dispatch(s,SurfaceOp::ClearBins,512u);
                Dispatch(s,SurfaceOp::Scatter,ceilDiv(data.count));
                Dispatch(s,SurfaceOp::Integrate,ceilDiv(data.count));
                reactivate=0;
            }
        }
        if(!data.count)granularTime=0;
        // The draw passes no longer use the impact centre. The additional
        // records follow the pose palette in this frame's upload slice.
        data.contact={float(assembly.palette.size()),float(data.count),float(grains)};
        data.reach=loadView?-1.f:0.f; // draw only, after granular integration
        data.count+=grains;
        data.mode=indices;
        Dispatch(s,SurfaceOp::Clear,1u);
        Dispatch(s,SurfaceOp::Uncut,ceilDiv(data.tileCount));
        // Use the current solid fragments as occluders too. Their depth
        // and colour passes share the same instance and vertex program.
        // Spall goes to separate bins and never enters this prefix.
        if(assembly.dirty)Dispatch(s,SurfaceOp::Fragments,data.blockCount,true);
        if(s.trace)s.trace->Pass("DepthArgs");
        depthBins.assign(1,bins.front());
        depthKinds.assign(1,s.kinds.front());
        arguments.Change(s.cmd,D3D12_RESOURCE_STATE_COPY_SOURCE);
        occluders.Change(s.cmd,D3D12_RESOURCE_STATE_COPY_DEST);
        s.cmd->CopyBufferRegion(occluders.gpu.Get(),0,arguments.gpu.Get(),0,sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        occluders.Change(s.cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        arguments.Change(s.cmd,rw);
        ScreenCull::Params view{};
        pendingFacades=camera&&!loadView&&data.faceCount&&ScreenCull::Plan(*camera,shadow,view);
        if(pendingFacades)data.mode|=0x80000000u;
        Dispatch(s,SurfaceOp::Facades,ceilDiv(data.faceCount+grains));
        data.mode=indices;
        if(s.trace){
            s.trace->Pass("IndirectReady");
            const U groups=std::min(65535u,data.blockCount)*ceilDiv(data.blockCount,65535u);
            std::printf("[FractureWork] serial=%llu edit=%u groups=%u launched=%u cells=%u broken=%u chips=%u grains=%u tiles=%u faces=%u bonds=%u\n",
                s.recording,s.c.revision,groups,groups*128u,data.total,U(assembly.dirty),assembly.chipCount,
                grains,data.tileCount,data.faceCount,data.bondCount);
        }
        arguments.Change(s.cmd,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        geometry.Change(s.cmd,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        if(!feedback.serial)feedback.Copy(s.cmd,report,0,signalSize,s.c.revision);
        return true;
    }
    StaticWorldGpuBatch::Frame View(U64 serial,U& view) const {
        return {geometry.gpu.Get(),arguments.gpu.Get(),serial,view,&view};
    }
};
} // namespace
