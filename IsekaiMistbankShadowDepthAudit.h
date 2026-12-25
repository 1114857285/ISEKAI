#pragma once

#include "Direct3D12.h"
#include "AiVfxReadbackQueue.h"
#include "IsekaiMistbankGatherProbe.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

// Project-owned, one-shot diagnosis; not an AI Native frame-capture layer.
namespace IsekaiMistbankShadowDepthAudit {
inline constexpr unsigned kCascades=3;
inline constexpr unsigned kAllCascades=(1u<<kCascades)-1u;
inline constexpr std::uint64_t kMaxBytes=64ull<<20;
inline constexpr unsigned kMaxReplaySide=2048;
inline constexpr unsigned kMaxSlices=2*kCascades;
inline constexpr std::uint64_t kMaxReplayReadbackBytes=96ull<<20;

struct Frame {
    std::uint64_t frame{},visit{},round{},step{};
    unsigned rasterWidth{},rasterHeight{},writtenMask{};
    bool ordinaryFollow{},shadowEnabled{},viewer{},freeze{},decimation{},ivgRequested{},ivgPrepared{},receiverRestricted{};
    std::array<float,3> eye{},direction{};
    std::array<float,4> splits{},cascadeParams{},shadowParams{},lightDirection{};
    std::array<float,16> view{},projection{};
    std::array<std::array<float,16>,kCascades> lightViewProjection{};
};

class Capture {
public:
    bool Arm(const std::wstring& requested,const std::wstring& ownedRuntime,bool requestReplay=false,bool requestGather=false) {
        if (mState!=State::Idle || requested.empty()) return false;
        mState=State::Armed;
        mReplayRequested=requestReplay;
        mGatherRequested=requestGather;
        std::error_code error;
        const auto root=std::filesystem::current_path(error).lexically_normal();
        const auto runtime=std::filesystem::path(ownedRuntime).lexically_normal();
        mDirectory=std::filesystem::path(requested).lexically_normal();
        if (error || !runtime.is_absolute() || !mDirectory.is_absolute() ||
            runtime.filename()!=L"runtime" || runtime.parent_path().parent_path()!=root/L".codex-work" ||
            mDirectory!=runtime/L"shadow-depth" || !SafeDirectory()) {
            Reject("invalid_owned_output_directory"); return false;
        }
        // Success and payload names must not predate this owned capture.
        for (unsigned i=0;i<SliceCount();++i) {
            if (!MissingOutput(i)) { Reject("output_exists_or_unavailable"); return false; }
        }
        if (!MissingOutput(kMaxSlices)) { Reject("output_exists_or_unavailable"); return false; }
        if (mGatherRequested && (mReplayRequested || GetFileAttributesW(GatherPath().c_str())!=INVALID_FILE_ATTRIBUTES ||
            GetLastError()!=ERROR_FILE_NOT_FOUND)) { Reject("gather_probe_output_or_mode_conflict"); return false; }
        return true;
    }

    bool Armed() const { return mState==State::Armed; }

    // The graph already put the live resource in COPY_SOURCE. The replay may
    // only use the returned private DSVs, never the live map's DSV or states.
    bool PrepareReplay(ID3D12GraphicsCommandList* cmd,ID3D12Resource* source) {
        if (!Armed() || !mReplayRequested) return false;
        if (!IsD3D12ActiveMainRecordingList(cmd) || !source || mScratch || !GetD3D12CommandRecordingSerial()) {
            Reject("invalid_shadow_replay_recording"); return false;
        }
        const auto desc=source->GetDesc();
        auto* device=GetDirect3DDevice();
        if (!device || IsDirect3DDeviceRemoved() || !ValidDepth(desc) ||
            desc.Width>kMaxReplaySide || desc.Height>kMaxReplaySide) {
            Reject("unsupported_shadow_replay_source"); return false;
        }
        mRecording=GetD3D12CommandRecordingSerial();
        if (!AllocateReadback(device,desc)) return false;

        auto scratchDesc=desc;
        scratchDesc.Alignment=0;
        scratchDesc.DepthOrArraySize=kCascades;
        scratchDesc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_CLEAR_VALUE clear{};
        clear.Format=DXGI_FORMAT_D32_FLOAT;
        clear.DepthStencil.Depth=1.0f; // resource creation hint only; never clear the clone
        if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&scratchDesc,
            D3D12_RESOURCE_STATE_COPY_DEST,&clear,IID_PPV_ARGS(&mScratch))) || !mScratch) {
            Reject("shadow_replay_scratch_allocation"); return false;
        }
        mScratch->SetName(L"Isekai.Mistbank.ShadowDepthAuditReplay");
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        heapDesc.NumDescriptors=kCascades;
        if (FAILED(device->CreateDescriptorHeap(&heapDesc,IID_PPV_ARGS(&mReplayDsvs))) || !mReplayDsvs) {
            Reject("shadow_replay_dsv_allocation"); return false;
        }
        mReplayDsvs->SetName(L"Isekai.Mistbank.ShadowDepthAuditReplayDsvs");
        const auto base=mReplayDsvs->GetCPUDescriptorHandleForHeapStart();
        const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        if (!base.ptr || !stride) { Reject("shadow_replay_dsv_unavailable"); return false; }
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format=DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
        dsv.Texture2DArray.ArraySize=1;
        for (unsigned i=0;i<kCascades;++i) {
            mReplayHandles[i].ptr=base.ptr+static_cast<SIZE_T>(stride)*i;
            dsv.Texture2DArray.FirstArraySlice=i;
            device->CreateDepthStencilView(mScratch,&dsv,mReplayHandles[i]);
            auto src=TextureSubresource(source,i), dst=TextureSubresource(mScratch,i);
            cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        const auto write=InitResourceBarrier(mScratch,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        cmd->ResourceBarrier(1,&write);
        mReplaySource=source;
        return true;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE ReplayDsv(unsigned i) const {
        if (!Armed() || !mReplaySource || i>=kCascades || GetD3D12CommandRecordingSerial()!=mRecording) return {};
        return mReplayHandles[i];
    }

    void Record(ID3D12GraphicsCommandList* cmd,ID3D12Resource* source,const Frame& info,unsigned replayedMask=0) {
        if (!Armed()) return;
        if (!cmd || !IsD3D12ActiveMainRecordingList(cmd) || !source || !info.ordinaryFollow || !info.shadowEnabled || info.writtenMask!=kAllCascades ||
            info.viewer || info.freeze || info.decimation || !info.visit || !info.round || info.step<1020 ||
            !info.rasterWidth || !info.rasterHeight || !FrameFinite(info)) {
            Reject("source_frame_not_eligible"); return;
        }
        const auto recording=GetD3D12CommandRecordingSerial();
        if (!recording) { Reject("no_recording_serial"); return; }
        if (mReplayRequested) {
            if (mRecording!=recording || mReplaySource!=source || !mReadback || !mScratch || !mReplayDsvs ||
                replayedMask!=kAllCascades || !info.ivgRequested || !info.ivgPrepared || !info.receiverRestricted) {
                Reject("incomplete_unrestricted_shadow_replay"); return;
            }
            const auto copy=InitResourceBarrier(mScratch,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->ResourceBarrier(1,&copy);
        } else {
            auto* device=GetDirect3DDevice();
            const auto desc=source->GetDesc();
            if (replayedMask || !device || IsDirect3DDeviceRemoved() || !ValidDepth(desc)) {
                Reject("unsupported_shadow_depth_source"); return;
            }
            mRecording=recording;
            if (!AllocateReadback(device,desc)) return;
        }
        if (mGatherRequested && (info.shadowParams[3]!=2.0f || !mGather.Record(cmd,source))) {
            Reject("shadow_gather_probe_unavailable"); return;
        }
        for (unsigned i=0;i<SliceCount();++i) {
            auto src=TextureSubresource(i<kCascades?source:mScratch,i%kCascades);
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource=mReadback;
            dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint=mLayouts[i];
            cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr); // depth must copy the entire subresource
        }
        mReplayedMask=replayedMask;
        mFrame=info;
        mState=State::Pending;
    }

    // Called immediately after EndCommandList/Present, before any later
    // auxiliary submission, resize, or shutdown idle fence can advance it.
    void OnPresent(bool presented) {
        if (Armed() && mScratch) { Reject("shadow_replay_not_finished_in_recording"); return; }
        if (mState!=State::Pending || mFence) return;
        const auto stats=GetD3D12FrameConnectionStats();
        if (!presented || stats.deviceRemoved || !stats.currentFenceValue ||
            GetD3D12LastSuccessfulCommandSubmissionSerial()!=mRecording) {
            Reject("recorded_copy_not_submitted_and_presented"); return;
        }
        mFence=stats.currentFenceValue;
    }

    void Collect() {
        if (mState!=State::Pending) return;
        const auto stats=GetD3D12FrameConnectionStats();
        if (stats.deviceRemoved || stats.completedFenceValue>stats.currentFenceValue) {
            Reject("readback_device_removed"); return;
        }
        if (!mFence) { Reject("missing_presented_copy_fence"); return; }
        if (stats.completedFenceValue<mFence) return;
        if (!SafeDirectory()) { Reject("output_directory_changed"); return; }
        const D3D12_RANGE range{0,static_cast<SIZE_T>(mBytes)};
        void* data=nullptr;
        if (FAILED(mReadback->Map(0,&range,&data)) || !data) { Reject("shadow_depth_readback_map"); return; }
        std::array<std::uint64_t,kMaxSlices> fingerprints{};
        bool ok=true;
        for (unsigned i=0;i<SliceCount() && ok;++i)
            ok=WriteSlice(i,static_cast<const unsigned char*>(data),fingerprints[i]);
        const D3D12_RANGE noWrites{};
        mReadback->Unmap(0,&noWrites);
        if (!ok || (mGatherRequested && !WriteGather()) || !WriteManifest(fingerprints)) {
            Reject("shadow_depth_output_failed"); return;
        }
        Release();
        mState=State::Done;
        std::printf("[MistbankShadowDepthAudit] status=written frame=%llu visit=%llu round=%llu step=%llu recording=%llu fence=%llu width=%u height=%u writtenMask=0x%x receiverRestricted=%d unrestrictedReplay=%d replayedMask=0x%x\n",
            U(mFrame.frame),U(mFrame.visit),U(mFrame.round),U(mFrame.step),U(mRecording),U(mFence),mWidth,mHeight,
            mFrame.writtenMask,mFrame.receiverRestricted?1:0,mReplayRequested?1:0,mReplayedMask);
    }

    void Shutdown() {
        Collect();
        if (Armed() || mState==State::Pending) Reject("scene_ended_before_shadow_depth_capture");
    }

private:
    enum class State { Idle,Armed,Pending,Done,Failed };
    static unsigned long long U(std::uint64_t v) { return static_cast<unsigned long long>(v); }
    static const char* Flag(bool value) { return value?"true":"false"; }
    unsigned SliceCount() const { return mReplayRequested?kMaxSlices:kCascades; }

    static bool ValidDepth(const D3D12_RESOURCE_DESC& desc) {
        return desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Format==DXGI_FORMAT_R32_TYPELESS &&
            (desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) && desc.MipLevels==1 && desc.DepthOrArraySize>=kCascades &&
            desc.SampleDesc.Count==1 && desc.Width && desc.Height && desc.Width<=8192 && desc.Height<=8192;
    }
    static D3D12_TEXTURE_COPY_LOCATION TextureSubresource(ID3D12Resource* resource,unsigned i) {
        D3D12_TEXTURE_COPY_LOCATION location{};
        location.pResource=resource;
        location.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        location.SubresourceIndex=i; // directional depth, one plane and one mip
        return location;
    }

    bool AllocateReadback(ID3D12Device* device,const D3D12_RESOURCE_DESC& desc) {
        mWidth=static_cast<unsigned>(desc.Width);
        mHeight=desc.Height;
        std::array<UINT,kCascades> rows{};
        std::array<UINT64,kCascades> rowBytes{};
        UINT64 singleBytes=0;
        device->GetCopyableFootprints(&desc,0,kCascades,0,mLayouts.data(),rows.data(),rowBytes.data(),&singleBytes);
        if (!singleBytes || singleBytes>kMaxBytes) { Reject("shadow_depth_readback_budget"); return false; }
        std::uint64_t previousEnd=0;
        for (unsigned i=0;i<kCascades;++i) {
            const auto& layout=mLayouts[i];
            const auto end=layout.Offset+std::uint64_t{mHeight-1u}*layout.Footprint.RowPitch+rowBytes[i];
            if (rows[i]!=mHeight || rowBytes[i]!=mWidth*4ull || layout.Footprint.RowPitch<rowBytes[i] ||
                layout.Offset<previousEnd || end<layout.Offset || end>singleBytes) {
                Reject("unexpected_shadow_depth_footprint"); return false;
            }
            previousEnd=end;
        }
        mBytes=singleBytes;
        if (mReplayRequested) {
            constexpr std::uint64_t a=D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
            const std::uint64_t replayBase=(singleBytes+a-1u)&~(a-1u);
            mBytes=replayBase+singleBytes;
            if (mBytes>kMaxReplayReadbackBytes) { Reject("shadow_replay_readback_budget"); return false; }
            // Identical, independently addressed footprints from the same three
            // one-mip D32 subresources, offset by a whole aligned raw allocation.
            for (unsigned i=0;i<kCascades;++i) {
                mLayouts[i+kCascades]=mLayouts[i];
                mLayouts[i+kCascades].Offset+=replayBase;
            }
        }
        const auto heap=AiVfxReadbackQueue::MakeReadbackHeapProperties();
        const auto destination=AiVfxReadbackQueue::MakeReadbackBufferDesc(mBytes);
        if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&destination,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&mReadback))) || !mReadback) {
            Reject("shadow_depth_readback_allocation"); return false;
        }
        mReadback->SetName(L"Isekai.Mistbank.ShadowDepthAuditReadback");
        return true;
    }

    void Reject(const char* reason) {
        Release(); mState=State::Failed;
        std::printf("[MistbankShadowDepthAudit] status=rejected reason=%s recording=%llu fence=%llu\n",reason,U(mRecording),U(mFence));
    }
    void Release() {
        DeferredReleaseAndNull(mReadback,"Isekai.Mistbank.ShadowDepthAuditReadback");
        DeferredReleaseAndNull(mScratch,"Isekai.Mistbank.ShadowDepthAuditReplay");
        DeferredReleaseAndNull(mReplayDsvs,"Isekai.Mistbank.ShadowDepthAuditReplayDsvs");
        mGather.Release();
        mReplaySource=nullptr;
        mReplayHandles={};
    }

    bool SafeDirectory() const {
        for (auto path=mDirectory; !path.empty(); path=path.parent_path()) {
            const DWORD attr=GetFileAttributesW(path.c_str());
            if (attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) || (attr&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
            if (path==path.root_path()) break;
        }
        return !mDirectory.empty();
    }

    std::filesystem::path OutputPath(unsigned i) const {
        static const wchar_t* names[]={L"cascade-0.f32",L"cascade-1.f32",L"cascade-2.f32",
            L"unrestricted-cascade-0.f32",L"unrestricted-cascade-1.f32",L"unrestricted-cascade-2.f32",L"shadow-depth.json"};
        return mDirectory/names[i];
    }
    bool MissingOutput(unsigned i) const {
        return GetFileAttributesW(OutputPath(i).c_str())==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND;
    }

    static HANDLE CreateNew(const std::filesystem::path& path) {
        return CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    }

    std::filesystem::path GatherPath() const { return mDirectory/L"gather-probe.u32"; }
    bool WriteGather() const {
        const auto file=CreateNew(GatherPath());
        if (file==INVALID_HANDLE_VALUE) return false;
        const bool wrote=mGather.WriteRows(file);
        return (CloseHandle(file)!=0) && wrote;
    }
    static bool Write(HANDLE file,const void* data,DWORD bytes) {
        DWORD written=0;
        return WriteFile(file,data,bytes,&written,nullptr) && bytes==written;
    }

    bool WriteSlice(unsigned i,const unsigned char* mapped,std::uint64_t& hash) const {
        const auto out=OutputPath(i);
        const auto file=CreateNew(out);
        if (file==INVALID_HANDLE_VALUE) return false;
        const auto& layout=mLayouts[i];
        const DWORD rowBytes=mWidth*4u;
        const auto* first=mapped+layout.Offset;
        hash=14695981039346656037ull;
        bool ok=true;
        const auto hashBytes=[&](const unsigned char* p,std::size_t count) {
            for (std::size_t j=0;j<count;++j) { hash^=p[j]; hash*=1099511628211ull; }
        };
        if (layout.Footprint.RowPitch==rowBytes) {
            const DWORD bytes=rowBytes*mHeight;
            ok=Write(file,first,bytes);
            if (ok) hashBytes(first,bytes);
        } else {
            for (unsigned row=0;row<mHeight && ok;++row) {
                const auto* p=first+std::uint64_t{row}*layout.Footprint.RowPitch;
                ok=Write(file,p,rowBytes);
                if (ok) hashBytes(p,rowBytes);
            }
        }
        const bool closed=CloseHandle(file)!=0;
        return ok&&closed;
    }

    template<std::size_t N> static bool Finite(const std::array<float,N>& a) {
        for (const float v:a) if (!std::isfinite(v)) return false;
        return true;
    }
    static bool FrameFinite(const Frame& f) {
        if (!Finite(f.eye)||!Finite(f.direction)||!Finite(f.view)||!Finite(f.projection)||!Finite(f.splits)||
            !Finite(f.cascadeParams)||!Finite(f.shadowParams)||!Finite(f.lightDirection)) return false;
        for (const auto& m:f.lightViewProjection) if (!Finite(m)) return false;
        return true;
    }
    template<std::size_t N> static void Array(std::ostream& out,const std::array<float,N>& a) {
        out<<'[';
        for (std::size_t i=0;i<N;++i) { if (i) out<<','; out<<a[i]; }
        out<<']';
    }

    void WriteSliceDescriptors(std::ostream& json,const std::array<std::uint64_t,kMaxSlices>& hashes,bool replay) const {
        json<<'[';
        for (unsigned i=0;i<kCascades;++i) {
            if (i) json<<',';
            json<<"{\"index\":"<<i<<",\"file\":\""<<(replay?"unrestricted-":"")<<"cascade-"<<i<<".f32\",\"bytes\":"<<std::uint64_t{mWidth}*mHeight*4u
                <<",\"fnv1a64\":\""<<std::hex<<std::setfill('0')<<std::setw(16)<<hashes[i+(replay?kCascades:0)]<<std::dec
                <<"\",\"lightViewProjectionRowMajor\":";
            Array(json,mFrame.lightViewProjection[i]); json<<'}';
        }
        json<<']';
    }

    bool WriteManifest(const std::array<std::uint64_t,kMaxSlices>& hashes) const {
        std::ostringstream json;
        json.imbue(std::locale::classic());
        json<<std::setprecision(9)<<"{\"source\":\"ShadowRenderer.ShadowMap\",\"map\":\"mistbank-city\",\"side\":\"defenders\",\"format\":\"r32_float_le\""
            <<",\"width\":"<<mWidth<<",\"height\":"<<mHeight<<",\"rowBytes\":"<<mWidth*4u
            <<",\"rasterWidth\":"<<mFrame.rasterWidth<<",\"rasterHeight\":"<<mFrame.rasterHeight
            <<",\"frame\":"<<mFrame.frame<<",\"visit\":"<<mFrame.visit<<",\"round\":"<<mFrame.round<<",\"physicsStep\":"<<mFrame.step
            <<",\"recordingSerial\":"<<mRecording<<",\"submittedFence\":"<<mFence<<",\"writtenMask\":"<<mFrame.writtenMask
            <<",\"ordinaryFollow\":"<<Flag(mFrame.ordinaryFollow)<<",\"shadowEnabled\":"<<Flag(mFrame.shadowEnabled)
            <<",\"viewer\":"<<Flag(mFrame.viewer)<<",\"freeze\":"<<Flag(mFrame.freeze)<<",\"decimation\":"<<Flag(mFrame.decimation)
            <<",\"ivgRequested\":"<<Flag(mFrame.ivgRequested)<<",\"ivgPrepared\":"<<Flag(mFrame.ivgPrepared)
            <<",\"receiverRestricted\":"<<Flag(mFrame.receiverRestricted)<<",\"cameraEye\":";
        Array(json,mFrame.eye); json<<",\"cameraDirection\":"; Array(json,mFrame.direction);
        json<<",\"cameraViewRowMajor\":"; Array(json,mFrame.view);
        json<<",\"cameraProjectionRowMajor\":"; Array(json,mFrame.projection);
        json<<",\"cascadeSplits\":"; Array(json,mFrame.splits);
        json<<",\"cascadeParams\":"; Array(json,mFrame.cascadeParams);
        json<<",\"shadowParams\":"; Array(json,mFrame.shadowParams);
        json<<",\"lightDirection\":"; Array(json,mFrame.lightDirection);
        json<<",\"slices\":"; WriteSliceDescriptors(json,hashes,false);
        if (mReplayRequested) {
            json<<",\"unrestrictedReplay\":true,\"replayedMask\":"<<mReplayedMask
                <<",\"replaySource\":\"same_frame_restricted_depth_clone_with_unrestricted_replay\",\"replaySlices\":";
            WriteSliceDescriptors(json,hashes,true);
        }
        if (mGatherRequested) json<<",\"gatherProbe\":{\"file\":\"gather-probe.u32\",\"bytes\":"
            <<IsekaiMistbankGatherProbe::kBytes<<",\"samplesPerCascade\":1152,\"stride\":48}";
        json<<"}\n";
        const std::string bytes=json.str();
        const auto file=CreateNew(OutputPath(kMaxSlices));
        if (file==INVALID_HANDLE_VALUE) return false;
        const bool ok=Write(file,bytes.data(),static_cast<DWORD>(bytes.size()));
        const bool closed=CloseHandle(file)!=0;
        return ok&&closed;
    }

    State mState{State::Idle};
    std::filesystem::path mDirectory;
    ID3D12Resource* mReadback{};
    ID3D12Resource* mScratch{};
    ID3D12Resource* mReplaySource{}; // borrowed from the graph only in PrepareReplay/Record
    ID3D12DescriptorHeap* mReplayDsvs{};
    std::uint64_t mRecording{},mFence{},mBytes{};
    unsigned mWidth{},mHeight{},mReplayedMask{};
    bool mReplayRequested{},mGatherRequested{};
    IsekaiMistbankGatherProbe mGather;
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE,kCascades> mReplayHandles{};
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT,kMaxSlices> mLayouts{};
    Frame mFrame{};
};
}
