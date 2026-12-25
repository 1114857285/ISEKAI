#pragma once

#include <d3d12.h>
#include "IsekaiVirtualGeometryResidency.h"

namespace IsekaiVirtualGeometry {

struct GeometryGpuFrameView {
    D3D12_GPU_VIRTUAL_ADDRESS storage{},pageTable{};
    std::uint32_t pageCount{};
    std::uint64_t recording{};
    std::uint32_t residentPages{},pinnedPages{};
    D3D12_GPU_VIRTUAL_ADDRESS blockOffsets{};
    explicit operator bool() const noexcept { return storage&&pageTable&&pageCount&&recording; }
};

// Render-thread class. Record uploads before taking the first view on the main
// DIRECT list. A view refers to the existing frame-slot upload allocator and
// is valid for that recording only; do not persist it on a material or model.
class GeometryGpuPool {
public:
    ~GeometryGpuPool();
    GeometryGpuPool()=default;
    GeometryGpuPool(const GeometryGpuPool&)=delete;
    GeometryGpuPool& operator=(const GeometryGpuPool&)=delete;

    bool Create(std::uint64_t gpuBudgetBytes,std::uint32_t pinnedLimit,std::uint64_t indexBudget=0);
    void Release();
    bool BeginRecording(ID3D12GraphicsCommandList*);
    PageReadTicket Reserve(std::uint64_t asset,const GeometryDirectory&,std::uint32_t page);
    void Touch(PageKey key) { mPages.Touch(key); }
    void ProtectDemand(std::uint64_t asset,std::span<const std::uint32_t> sortedPages) { mPages.ProtectDemand(asset,sortedPages); }
    bool CanAdmitUnprotectedPage() const { return mPages.CanAdmitUnprotectedPage(); }
    bool Contains(PageKey key) const { return mPages.Contains(key); }
    bool CancelRead(const PageReadTicket& t) { return mPages.CancelRead(t); }
    void RetireAsset(std::uint64_t id) { mPages.RetireAsset(id); }

    // Data arrived from the range reader; recheck the expected page ID/CRC
    // before copying. Budget or upload allocation failure leaves a retryable ticket.
    bool RecordUpload(ID3D12GraphicsCommandList*,const GeometryDirectory&,const PageReadTicket&,
        std::span<const std::uint8_t> bytes);
    GeometryGpuFrameView Snapshot(ID3D12GraphicsCommandList*,std::uint64_t asset,const GeometryDirectory&,bool countResidents);

private:
    ID3D12Resource* mStorage{};
    ID3D12Resource* mBlockOffsets{};
    ID3D12GraphicsCommandList* mRecordingList{};
    GeometryResidency mPages;
    std::vector<ResidentPageAddress> mSnapshot;
    bool mCopyDest{};
};
}
