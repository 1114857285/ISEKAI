#pragma once

#include <d3d12.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// The primary DIRECT queue, one graphics/submission thread. This measures the
// GPU interval between the two recorded markers, not CPU time, GPU utilization,
// Present/compositor latency, or work on independent queues. Opt-in only.
// https://learn.microsoft.com/windows/win32/direct3d12/timing
// https://learn.microsoft.com/windows/win32/direct3d12/queries
namespace IsekaiMapGpuFrameTiming {
struct Sample {
    std::uint64_t frameId=0, beginVisitId=0, endVisitId=0, submissionFence=0;
    std::uint64_t beginTicks=0, endTicks=0, frequencyHz=0;
    double milliseconds=0.0;
};

struct Stats {
    std::uint64_t recorded=0, submitted=0, collected=0;
    std::uint64_t ringFull=0, cancelledBeforeExecute=0, unfenced=0, invalid=0;
};

class Sampler final {
public:
    Sampler() = default;
    Sampler(const Sampler&) = delete;
    Sampler& operator=(const Sampler&) = delete;

    // Call once after the actual queue and its existing completion fence exist.
    // No private fence, extra queue Signal, GPU wait, file IO or GPU work on opt-out.
    [[nodiscard]] bool Initialize(ID3D12Device* device, ID3D12CommandQueue* queue,
        ID3D12Fence* submissionFence, bool enabled=false) noexcept {
        if (mHeap) return false; // an initialized instance must be drained first
        if (!enabled) return true;
        if (!device || !queue || !submissionFence || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)
            return InitFailure(E_INVALIDARG);

        UINT64 frequency=0;
        HRESULT hr=queue->GetTimestampFrequency(&frequency);
        if (FAILED(hr) || frequency==0) return InitFailure(FAILED(hr) ? hr : E_FAIL);
        const UINT nodeMask=queue->GetDesc().NodeMask;
        D3D12_QUERY_HEAP_DESC query{};
        query.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        query.Count=SlotCount*2;
        query.NodeMask=nodeMask;
        Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
        hr=device->CreateQueryHeap(&query,IID_PPV_ARGS(heap.GetAddressOf()));
        if (FAILED(hr)) return InitFailure(hr);

        D3D12_HEAP_PROPERTIES properties{};
        properties.Type=D3D12_HEAP_TYPE_READBACK;
        properties.CreationNodeMask=properties.VisibleNodeMask=nodeMask ? nodeMask : 1u;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width=SlotCount*SlotBytes;
        buffer.Height=1;
        buffer.DepthOrArraySize=1;
        buffer.MipLevels=1;
        buffer.SampleDesc.Count=1;
        buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        hr=device->CreateCommittedResource(&properties,D3D12_HEAP_FLAG_NONE,&buffer,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(readback.GetAddressOf()));
        if (FAILED(hr)) return InitFailure(hr);
        void* mapped=nullptr;
        const D3D12_RANGE whole{0,SlotCount*SlotBytes};
        hr=readback->Map(0,&whole,&mapped);
        if (FAILED(hr) || !mapped) return InitFailure(FAILED(hr) ? hr : E_FAIL);

        mHeap=heap;
        mReadback=readback;
        mMapped=static_cast<const std::byte*>(mapped);
        mFence=submissionFence;
        mFrequency=frequency;
        mStatus=S_OK;
        return true;
    }

    [[nodiscard]] bool IsActive() const noexcept { return mHeap && SUCCEEDED(mStatus); }
    [[nodiscard]] HRESULT Status() const noexcept { return mStatus; }
    [[nodiscard]] Stats Counters() const noexcept { return mStats; }

    // Call before this frame's first measured command. Use the real engine
    // render frame/visit, never the swapchain backbuffer index or count of reads.
    [[nodiscard]] bool BeginFrame(ID3D12GraphicsCommandList* list, std::uint64_t frameId,
        std::uint64_t mapVisitId) noexcept {
        if (!IsActive()) return false;
        if (!list || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT || !frameId ||
            frameId<=mLastFrame || mActiveIndex!=SlotCount) {
            ++mStats.invalid;
            return false;
        }
        mLastFrame=frameId;
        UINT slot=0;
        while (slot<SlotCount && mSlots[slot].phase!=Phase::Free) ++slot;
        if (slot==SlotCount) { ++mStats.ringFull; return false; }
        mActiveIndex=slot;
        mList=list;
        mSlots[slot]={Phase::Recording,frameId,mapVisitId,0,0,false};
        list->EndQuery(mHeap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot*2);
        ++mStats.recorded;
        return true;
    }

    // Call after the last measured GPU command, on that same open list. The
    // resolve goes after both query writes, outside the reported interval.
    void EndFrame(ID3D12GraphicsCommandList* list, std::uint64_t renderedVisitId) noexcept {
        if (!OwnsRecording(list)) return;
        auto& slot=mSlots[mActiveIndex];
        if (slot.resolved) return;
        const UINT first=mActiveIndex*2;
        list->EndQuery(mHeap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,first+1);
        list->ResolveQueryData(mHeap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,first,2,
            mReadback.Get(),mActiveIndex*SlotBytes);
        // A world transition can commit after BeginFrame; retain both visit
        // identities rather than silently putting its frame in the old cohort.
        slot.endVisit=renderedVisitId;
        slot.resolved=true;
    }

    // Call immediately after ExecuteCommandLists AND successful Signal to the
    // same existing queue fence passed at Initialize. Do not infer a fence value.
    void OnSubmitted(ID3D12GraphicsCommandList* list, std::uint64_t fenceValue) noexcept {
        if (!OwnsRecording(list)) return;
        if (!fenceValue || fenceValue<=mLastFence || fenceValue==MaxFence) {
            OnSignalFailedAfterExecute(list,E_INVALIDARG);
            return;
        }
        auto& slot=mSlots[mActiveIndex];
        slot.phase=Phase::InFlight;
        slot.fence=fenceValue;
        mLastFence=fenceValue;
        ClearRecording();
        ++mStats.submitted;
    }

    // Safe to release only when this list was definitely never queued.
    void OnNotExecuted(ID3D12GraphicsCommandList* list) noexcept {
        if (!OwnsRecording(list)) return;
        mSlots[mActiveIndex]={};
        ClearRecording();
        ++mStats.cancelledBeforeExecute;
    }

    // The GPU may still write this slot. Stop taking new measurements, but
    // do not reuse or destroy the slot until a real queue idle/device teardown.
    void OnSignalFailedAfterExecute(ID3D12GraphicsCommandList* list, HRESULT error) noexcept {
        if (!OwnsRecording(list)) return;
        mSlots[mActiveIndex].phase=Phase::Unfenced;
        ClearRecording();
        mStatus=FAILED(error) ? error : E_FAIL;
        ++mStats.unfenced;
    }

    // Map is not a synchronization primitive. Readers acquire only completed
    // ranges by the actual submission fence, in submission order. No waiting.
    [[nodiscard]] bool TryReadCompleted(Sample& sample) noexcept {
        if (!mFence || !mMapped) return false;
        const UINT64 completed=mFence->GetCompletedValue();
        if (completed==MaxFence) { mStatus=DXGI_ERROR_DEVICE_REMOVED; return false; }
        for (;;) {
            UINT index=SlotCount;
            UINT64 best=MaxFence;
            for (UINT i=0;i<SlotCount;++i) {
                const auto& slot=mSlots[i];
                if (slot.phase==Phase::InFlight && slot.fence<=completed && slot.fence<best) {
                    best=slot.fence;
                    index=i;
                }
            }
            if (index==SlotCount) return false;
            const Slot slot=mSlots[index];
            mSlots[index]={};
            if (!slot.resolved) { ++mStats.invalid; continue; }
            UINT64 ticks[2]{};
            std::memcpy(ticks,mMapped+index*SlotBytes,sizeof(ticks));
            if (ticks[1]<=ticks[0]) { ++mStats.invalid; continue; }
            const double milliseconds=static_cast<double>(ticks[1]-ticks[0])*1000.0/
                static_cast<double>(mFrequency);
            sample={slot.frame,slot.beginVisit,slot.endVisit,slot.fence,ticks[0],ticks[1],mFrequency,milliseconds};
            ++mStats.collected;
            return true;
        }
    }

    // Owner already waited for this DIRECT queue to idle, or has proved device
    // removal. Drain samples and read Counters first; do not call on a live queue.
    void ShutdownAfterQueueIdle() noexcept {
        if (mReadback && mMapped) {
            const D3D12_RANGE noCpuWrites{0,0};
            mReadback->Unmap(0,&noCpuWrites);
        }
        mMapped=nullptr;
        mReadback.Reset();
        mHeap.Reset();
        mFence.Reset();
        mSlots={};
        mStats={};
        mFrequency=mLastFence=mLastFrame=0;
        mStatus=S_FALSE;
        ClearRecording();
    }

private:
    static constexpr UINT SlotCount=16;
    static constexpr std::size_t SlotBytes=2*sizeof(UINT64);
    static constexpr UINT64 MaxFence=(std::numeric_limits<UINT64>::max)();
    enum class Phase : std::uint8_t { Free, Recording, InFlight, Unfenced };
    struct Slot {
        Phase phase=Phase::Free;
        std::uint64_t frame=0, beginVisit=0, endVisit=0, fence=0;
        bool resolved=false;
    };
    bool InitFailure(HRESULT error) noexcept { mStatus=error; return false; }
    bool OwnsRecording(ID3D12GraphicsCommandList* list) const noexcept {
        return mActiveIndex!=SlotCount && list && list==mList;
    }
    void ClearRecording() noexcept { mActiveIndex=SlotCount; mList=nullptr; }

    Microsoft::WRL::ComPtr<ID3D12QueryHeap> mHeap;
    Microsoft::WRL::ComPtr<ID3D12Resource> mReadback;
    Microsoft::WRL::ComPtr<ID3D12Fence> mFence;
    const std::byte* mMapped=nullptr;
    ID3D12GraphicsCommandList* mList=nullptr;
    std::array<Slot,SlotCount> mSlots{};
    Stats mStats{};
    UINT mActiveIndex=SlotCount;
    UINT64 mFrequency=0, mLastFence=0, mLastFrame=0;
    HRESULT mStatus=S_FALSE;
};

// Existing Scene and D3D submission callsites can share this header-only owner
// without adding a project entry. The D3D teardown remains its lifetime owner.
inline Sampler& DirectQueueSampler() noexcept {
    static Sampler sampler;
    return sampler;
}
} // namespace IsekaiMapGpuFrameTiming
