// AI_NAV_PHYSICS_WATER_LAB. GPU readback contract is shared with
// Res/physics_water_lab.hlsli and Tools/CrownFlow.py. No CPU wait or
// synchronous GPU mapping on the frame path.
namespace {
// A 384 m field sees both banks at the game's 3 m spacing. Changing
// recorder coverage must never change the solver activation envelope.
constexpr unsigned kProbeSide=128,kHitCount=2048,kTrackCount=49152,kStride=48;
constexpr unsigned kSprayMeters=544,kHydroMeters=kSprayMeters+64,kHydroKinds=7;
constexpr unsigned kLandingMeters=kHydroMeters+32*kHydroKinds;
constexpr unsigned kHitStart=kLandingMeters+48,kAirStart=kHitStart+kHitCount*kStride;
constexpr unsigned kGridStart=kAirStart+kTrackCount*kStride;
constexpr unsigned kProbeBytes=kGridStart+kProbeSide*kProbeSide*kStride;
struct FlowHeader {
    unsigned magic,version,nx,nz,side;
    float pitch,x0,z0,x,z,radius;
    GpuWater::TraceLayout layout;
};
struct FlowSample {
    unsigned step;
    float age;
    std::uint64_t volume[8];
    unsigned hits,air,savedHits,savedAir;
};
static_assert(sizeof(FlowHeader)==116&&sizeof(FlowSample)==88&&sizeof(GpuWater::Gauge)==64);
bool LocalShots(){
    wchar_t path[MAX_PATH]{};
    const auto n=GetCurrentDirectoryW(MAX_PATH,path);
    if(n<3||n>=MAX_PATH||path[1]!=L':'||path[0]==L'C'||path[0]==L'c')return false;
    for(wchar_t* p=path+3;;++p){
        if(*p && *p!=L'\\')continue;
        const auto end=*p;
        *p=0;
        const DWORD attr=GetFileAttributesW(path);
        if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        *p=end;
        if(!end)break;
    }
    for(auto dir:{L".codex-work",L".codex-work\\shots"}){
        if(!CreateDirectoryW(dir,nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
        const DWORD attr=GetFileAttributesW(dir);
        if(!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    }
    return true;
}
} // namespace

bool GpuWater::OpenRecord(){
    if(GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)<=0||!LocalShots())return false;
    wchar_t path[144]{};
    swprintf_s(path,L".codex-work\\shots\\crown-flow-%lu-%llu-%u.bin",
               GetCurrentProcessId(),GetTickCount64(),epoch_);
    if(_wfopen_s(&record_,path,L"wbx")||!record_)return false;
    const FlowHeader file{0x35574643u,5,nx_,nz_,kProbeSide,pitch_,originX_,originZ_,tracer_[0],tracer_[1],tracer_[2],layout_};
    if(std::fwrite(&file,sizeof(file),1,record_)!=1){
        std::fclose(record_);record_=nullptr;return false;
    }
    std::printf("[Dye] recording=%ls\n",path);
    return true;
}

bool GpuWater::Label(float x,float z,float radius,bool record,const TraceLayout* layout){
    if(!state_||!active_||!(radius>0)||!std::isfinite(x)||!std::isfinite(z)||!std::isfinite(radius))return false;
    StopTrace();
    if(!lab_)lab_.Attach(D3D12CreateDefaultBuffer(kProbeBytes+4ull*(2*kDrops+5ull*nx_*nz_),
             D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
             owned,"Water.Lab",L"Water.Lab"));
    if(!lab_)return false;
    for(auto& r:readback_){
        if(!r.probes)r.probes.Attach(D3D12CreateReadbackBuffer(kProbeBytes,owned,"Water.Probes",L"Water.Probes"));
        if(!r.probes||(!r.samples&&FAILED(r.probes->Map(0,nullptr,&r.samples))))return false;
    }
    ++epoch_;
    layout_=layout?*layout:TraceLayout{};
    if(!layout){
        layout_.centreX=x;layout_.centreZ=z;
        layout_.tagStep=steps_;
        for(int k=0;k<6;++k){
            layout_.points[k*2]=x+(k-2)*4.f*pitch_;
            layout_.points[k*2+1]=z;
        }
    }
    tracer_[0]=x;tracer_[1]=z;tracer_[2]=radius;tracer_[3]=0;
    if(record&&!OpenRecord()){
        std::printf("[Dye] cannot open local flow recording\n");return false;
    }
    tracing_=pulse_=tagPending_=true;
    std::printf("[Dye] pulse=%u centre=%.2f,%.2f R=%.2f step=%u\n",epoch_,x,z,radius,steps_);
    return true;
}
void GpuWater::StopTrace(){
    if(record_){
        const auto err=std::fclose(record_);
        std::printf("[Dye] end frames=%u closed=%u age=%.4f remaining=%.6f balance=%.7f\n",
                    recordCount_,unsigned(!err),trace_.age,trace_.high+trace_.low+trace_.air+trace_.spray,trace_.Residual());
        record_=nullptr;
    }
    observations_.clear();
    for(auto& g:gauges_)g={};
    lastHit_=recordCount_=0;tracing_=pulse_=false;trace_={};
}
D3D12_GPU_VIRTUAL_ADDRESS GpuWater::LabAddress() const{
    return tracing_&&!pulse_?lab_->GetGPUVirtualAddress():0;
}
void GpuWater::CaptureDye(ID3D12GraphicsCommandList* cmd,Readback& r){
    r.epoch=epoch_;r.age=tracer_[3];
    if(record_){r.nodes.swap(observations_);observations_.clear();}
    auto b=Transition(lab_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->ResourceBarrier(1,&b);
    cmd->CopyBufferRegion(r.probes.Get(),0,lab_.Get(),0,record_?kProbeBytes:kHitStart);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    cmd->ResourceBarrier(1,&b);
}
void GpuWater::ReadDye(const Readback& r){
    if(!r.samples||r.epoch!=epoch_||!tracing_)return;
    const auto* raw=static_cast<const unsigned char*>(r.samples);
    FlowSample frame{};
    frame.step=r.sample;frame.age=r.age;
    std::memcpy(frame.volume,raw,64);
    std::memcpy(&frame.hits,raw+64,8);
    std::memcpy(gauges_,raw+128,sizeof(gauges_));
    auto m=[&](unsigned n){return double(frame.volume[n])*(1./67108864);};
    trace_={m(0),m(1),m(2),m(3),m(4),m(5),m(6),m(7),frame.age,frame.step};
    if(!record_)return;
    // Cumulative integers only. No extra buffer, queue wait or file format.
    unsigned spray[16]{};
    std::memcpy(spray,raw+kSprayMeters,sizeof(spray));
    if((frame.step%30u)==1u){
        std::printf("[SprayMeter] tick=%u t=%.4f edge=%u post=%u wall=%u bed=%u denied=%u faces=%u wet=%u wiped=%u contactFull=%u bulkFull=%u head=%u lift=%u throat=%u discharge=%u impact=%u rebound=%u\n",
            frame.step,frame.age,spray[0],spray[1],spray[2],spray[3],spray[4],spray[5],spray[6],spray[7],
            spray[8],spray[9],spray[10],spray[11],spray[12],spray[13],spray[14],spray[15]);
    }
    // Volumes, normal momentum / density, area-time and range moments
    // (or vertical momentum / density and ballistic height moments).
    // Archive cumulative values to survive skipped or paused samples.
    std::uint64_t moments[kHydroKinds][4]{};
    std::memcpy(moments,raw+kHydroMeters,sizeof(moments));
    for(unsigned k=0;k<kHydroKinds;++k){
        if(!moments[k][0])continue;
        auto value=[&](unsigned c){return double(moments[k][c])*(1./67108864);};
        std::printf("[Hydro] step=%u t=%.7f kind=%u vol=%.8f normal=%.8f axis=%.8f extent=%.8f\n",
                    frame.step,frame.age,k,value(0),value(1),value(2),value(3));
    }
    // The six gauges and secondary bounce counts already own bytes 72..127.
    // Read both landing channels before the ring, independently of the dye.
    std::uint64_t landed[2][3]{};
    std::memcpy(landed,raw+kLandingMeters,sizeof(landed));
    for(unsigned k=0;k<2;++k){
        if(!landed[k][0])continue;
        auto value=[&](unsigned c){return double(landed[k][c])*(1./67108864);};
        std::printf("[JetLand] step=%u kind=%u vol=%.8f forward=%.8f back=%.8f\n",
                    frame.step,k?6u:0u,value(0),value(1),value(2));
    }
    // Four 64-bit integrated meter readings precede the existing ring.
    // Keep the binary replay schema intact. The log carries the extra data.
    std::uint64_t gate[4]{};
    std::memcpy(gate,raw+512,sizeof(gate));
    if(gate[0]||gate[3]){
        auto total=[&](unsigned j){return double(gate[j])*(1./67108864);};
        std::printf("[Breach] meter step=%u t=%.5f raw=%.7f filtered=%.7f admitted=%.7f seep=%.7f\n",
                    frame.step,frame.age,total(0),total(1),total(2),total(3));
    }
    frame.savedHits=std::min(kHitCount,frame.hits-lastHit_);
    frame.savedAir=std::min(kTrackCount,frame.air);
    const unsigned index=(frame.hits-frame.savedHits)%kHitCount;
    const unsigned chunk=std::min(frame.savedHits,kHitCount-index);
    auto save=[&](const void* p,size_t bytes){return bytes==0||std::fwrite(p,1,bytes,record_)==bytes;};
    const unsigned nodes=unsigned(r.nodes.size());
    static_assert(sizeof(Observed)==24);
    if(!save(&frame,sizeof(frame))||!save(&nodes,sizeof(nodes))||
        !save(r.nodes.data(),nodes*sizeof(Observed))||!save(gauges_,sizeof(gauges_))
        ||!save(raw+72,56)||!save(raw+kGridStart,kProbeBytes-kGridStart)
        ||!save(raw+kAirStart,kStride*frame.savedAir)
        ||!save(raw+kHitStart+kStride*index,kStride*chunk)
        ||!save(raw+kHitStart,kStride*(frame.savedHits-chunk))){
        std::printf("[Dye] recording failed at step=%u\n",r.steps);
        std::fclose(record_);record_=nullptr;return;
    }
    if(!(recordCount_++%20u))std::printf("[Dye] t=%.4f step=%u dose=%.5f high=%.5f low=%.5f air=%.5f spray=%.6f emitted=%.5f back=%.5f drains=%.6f bal=%.8f flight=%.8f nodes=%u hits=%u\n",
        trace_.age,r.steps,m(0),m(5),m(4),m(6),m(7),m(2),m(3),m(1),trace_.Residual(),m(2)-m(3)-m(6),frame.air,frame.hits);
    lastHit_=frame.hits;
}

// Only the lab can begin observing terrain before its source opens.
// No initial water or impulses are added to a dry observation window.
void GpuWater::Watch(float x,float z){
    const int cx=int(std::round((x-originX_)/pitch_)),cz=int(std::round((z-originZ_)/pitch_));
    constexpr int radius=32;
    rx0_=cx-radius;rz0_=cz-radius;
    rx1_=cx+radius;rz1_=cz+radius;
    active_=true;
}

bool GpuWater::NearestWet(float& x,float& z,float& y,float& vx,float& vz,float radius) const{
    if(summary_.empty())return false;
    const float aimX=x,aimZ=z;
    float best=radius*radius;
    bool found=false;
    for(unsigned bz=0;bz<blocksRead_.h;++bz)for(unsigned bx=0;bx<blocksRead_.w;++bx){
        const Block& b=summary_[bx+size_t(bz)*blocksRead_.w];
        if(!b.wetMask)continue;
        const float x0=originX_+4*pitch_*(bx+blocksRead_.x);
        const float z0=originZ_+4*pitch_*(bz+blocksRead_.z);
        for(unsigned k=0;k<16;++k){
            const bool upper=(b.wetMask&(1u<<(16+k)))!=0;
            if(!upper&&!(b.wetMask&(1u<<k)))continue;
            const float px=x0+pitch_*(k&3u),pz=z0+pitch_*(k>>2u);
            const float d=(px-aimX)*(px-aimX)+(pz-aimZ)*(pz-aimZ);
            if(d>=best)continue;
            best=d;found=true;x=px;z=pz;
            y=upper?b.upperY:b.surface;
            vx=upper?b.UpperU():b.u;vz=upper?b.UpperW():b.w;
        }
    }
    return found;
}
