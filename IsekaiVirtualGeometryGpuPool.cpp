#include "Direct3D12.h"
#include "IsekaiVirtualGeometryGpuPool.h"
#include "UploadManager.h"

#include <cstring>

// Narrow bridge to the renderer's own command-list slots; a caller may not
// pass an arbitrary DIRECT list and have its copy attributed to a game fence.
bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace IsekaiVirtualGeometry {

GeometryGpuPool::~GeometryGpuPool() { Release(); }

bool GeometryGpuPool::Create(std::uint64_t budget,std::uint32_t pinnedLimit,std::uint64_t indexBudget) {
    auto* device=GetDirect3DDevice();
    const auto slots=budget/GeometryPageBytes;
    if (!device||IsDirect3DDeviceRemoved()||mStorage||!slots||slots>GeometryResidency::MaxSlots||
        !mPages.Initialize(static_cast<std::uint32_t>(slots),pinnedLimit)) return false;
    const auto requested=slots*GeometryPageBytes;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=requested;
    desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto allocation=device->GetResourceAllocationInfo(0,1,&desc);
    const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    if (allocation.SizeInBytes>budget||FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&mStorage)))) {
        mPages.AbandonAllocation();
        return false;
    }
    mStorage->SetName(L"Isekai Virtual Geometry Pages");
    RegisterGpuResource(mStorage,GpuResourceCategory::Buffer,GpuResourceOwnerKind::FeatureOwned,
        allocation.SizeInBytes,"IsekaiVirtualGeometry.Storage",L"Isekai Virtual Geometry Pages");
    if (indexBudget) {
        desc.Width=slots*GeometryPageBlockIndexStride*sizeof(std::uint32_t);
        const auto indexAllocation=device->GetResourceAllocationInfo(0,1,&desc);
        if (indexAllocation.SizeInBytes>indexBudget||FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&mBlockOffsets)))) { Release();return false; }
        RegisterGpuResource(mBlockOffsets,GpuResourceCategory::Buffer,GpuResourceOwnerKind::FeatureOwned,
            indexAllocation.SizeInBytes,"IVG.ResidentBlockOffsets");
    }
    return true;
}

void GeometryGpuPool::Release() {
    DeferredReleaseAndNull(mBlockOffsets,"IVG.ResidentBlockOffsets");
    DeferredReleaseAndNull(mStorage,"IsekaiVirtualGeometry.Storage");
    mPages.AbandonAllocation();
    mSnapshot.clear();mRecordingList=nullptr;mCopyDest=false;
}

bool GeometryGpuPool::BeginRecording(ID3D12GraphicsCommandList* cmd) {
    if (!mStorage||!IsD3D12ActiveMainRecordingList(cmd)) return false;
    const auto serial=GetD3D12CommandRecordingSerial();
    const auto stats=GetD3D12FrameConnectionStats();
    const auto previous=mPages.ActiveSerial();
    if (!mPages.Begin(serial,GetD3D12LastSuccessfulCommandSubmissionSerial(),stats.currentFenceValue,stats.completedFenceValue))
        return false;
    // Each main DIRECT list is executed in a separate ExecuteCommandLists.
    // D3D12 buffers decay to COMMON at that boundary; copy is a promotion.
    if (serial!=previous) mCopyDest=false;
    mRecordingList=cmd;
    return true;
}

PageReadTicket GeometryGpuPool::Reserve(std::uint64_t asset,const GeometryDirectory& d,std::uint32_t page) {
    if (!mStorage||page>=d.pages.size()||mPages.ActiveSerial()!=GetD3D12CommandRecordingSerial()) return {};
    return mPages.Reserve({asset,page},d.pages[page].bytes,page<d.pinnedPages);
}

bool GeometryGpuPool::RecordUpload(ID3D12GraphicsCommandList* cmd,const GeometryDirectory& d,const PageReadTicket& t,
    std::span<const std::uint8_t> bytes)
{
    if (!cmd||cmd!=mRecordingList||!IsD3D12ActiveMainRecordingList(cmd)||!mStorage||t.key.page>=d.pages.size()||
        !mPages.OpenForUploads()||mPages.ActiveSerial()!=GetD3D12CommandRecordingSerial()||!mPages.PendingRead(t,bytes.size())) return false;
    const auto& page=d.pages[t.key.page];
    if (bytes.size()<PageDetail::PageHeaderBytes||bytes.size()!=page.bytes||PageDetail::Read32(bytes,0)!=PageDetail::PageMagic||
        PageDetail::Read32(bytes,4)!=t.key.page||PageDetail::Crc(bytes)!=page.checksum) return false;
    // The same slot lifetime and copy command recording protect offsets and payload.
    std::array<std::uint32_t,GeometryPageBlockIndexStride> offsets{};
    if (mBlockOffsets) {
        if (page.blockCount>=offsets.size()) return false;
        std::size_t cursor=PageDetail::PageHeaderBytes;
        for (std::uint32_t i=0;i<page.blockCount;++i) {
            if (cursor>bytes.size()||bytes.size()-cursor<PageDetail::BlockHeaderBytes) return false;
            offsets[i]=static_cast<std::uint32_t>(cursor);
            const auto packed=PageDetail::Read32(bytes,cursor+8);
            cursor+=(PageDetail::BlockHeaderBytes+(packed&65535u)*GeometryVertexWords*4+(packed>>16)*3+3)&~std::size_t{3};
        }
        if (cursor!=bytes.size()) return false;
    }
    const auto indexBytes=mBlockOffsets?page.blockCount*sizeof(std::uint32_t):0;
    const auto upload=UploadManager::AllocateTransient(bytes.size()+indexBytes,4);
    if (!upload||!mPages.RecordCopy(t,bytes.size())) return false;
    std::memcpy(upload.cpuAddress,bytes.data(),bytes.size());
    cmd->CopyBufferRegion(mStorage,std::uint64_t(t.slot)*GeometryPageBytes,upload.resource,upload.offset,bytes.size());
    if (mBlockOffsets) {
        std::memcpy(upload.cpuAddress+bytes.size(),offsets.data(),indexBytes);
        cmd->CopyBufferRegion(mBlockOffsets,std::uint64_t(t.slot)*sizeof(offsets),upload.resource,upload.offset+bytes.size(),indexBytes);
    }
    mCopyDest=true;
    return true;
}

GeometryGpuFrameView GeometryGpuPool::Snapshot(ID3D12GraphicsCommandList* cmd,std::uint64_t asset,const GeometryDirectory& d,bool countResidents) {
    if (!cmd||cmd!=mRecordingList||!IsD3D12ActiveMainRecordingList(cmd)||!mStorage||!mPages.Healthy()||!asset||d.pages.empty()||
        mPages.ActiveSerial()!=GetD3D12CommandRecordingSerial()) return {};
    mSnapshot.resize(d.pages.size());
    if (!mPages.MakeSnapshot(asset,mSnapshot)||!d.pinnedPages||d.pinnedPages>d.pages.size()||
        std::any_of(mSnapshot.begin(),mSnapshot.begin()+d.pinnedPages,[](const auto& p){return p.offset==Invalid;})) return {};
    const auto bytes=mSnapshot.size()*sizeof(ResidentPageAddress);
    const auto upload=UploadManager::AllocateTransient(bytes,16);
    if (!upload) return {};
    std::memcpy(upload.cpuAddress,mSnapshot.data(),bytes);
    if (mCopyDest) {
        const auto toSrv=InitResourceBarrier(mStorage,D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->ResourceBarrier(1,&toSrv);
        if (mBlockOffsets) {
            const auto toBlockSrv=InitResourceBarrier(mBlockOffsets,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            cmd->ResourceBarrier(1,&toBlockSrv);
        }
        mCopyDest=false;
    }
    const auto residents=countResidents?std::count_if(mSnapshot.begin(),mSnapshot.end(),[](const auto& p){return p.offset!=Invalid;}):0;
    return {mStorage->GetGPUVirtualAddress(),upload.gpuAddress,static_cast<std::uint32_t>(mSnapshot.size()),mPages.ActiveSerial(),
        static_cast<std::uint32_t>(residents),d.pinnedPages,mBlockOffsets?mBlockOffsets->GetGPUVirtualAddress():0};
}
}
