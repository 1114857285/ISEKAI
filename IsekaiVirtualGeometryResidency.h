#pragma once

#include "IsekaiVirtualGeometryPages.h"
#include <map>

namespace IsekaiVirtualGeometry {

struct PageKey {
    std::uint64_t asset{}; // immutable archive incarnation, not a reusable scene slot
    std::uint32_t page{};
    auto operator<=>(const PageKey&) const = default;
};
struct PageReadTicket {
    PageKey key;
    std::uint64_t generation{};
    std::uint32_t slot=Invalid;
    explicit operator bool() const noexcept { return slot!=Invalid; }
};
struct ResidentPageAddress {
    std::uint32_t offset=Invalid,bytes{};
};
static_assert(sizeof(ResidentPageAddress)==8);

// Render-thread owner of slot identities. A worker only sees PageReadTicket
// and immutable input; it never writes page entries or upload allocations.
// Direct queue receipts are exact: submitted(serial,fence), then completed(fence).
class GeometryResidency {
public:
    static constexpr std::uint32_t MaxSlots=65535; // DWORD shader address space, Invalid is reserved

    bool Initialize(std::uint32_t capacity,std::uint32_t pinnedLimit) {
        // Never recycle generations on the same object, including resets.
        if (!capacity || capacity>MaxSlots || !pinnedLimit || pinnedLimit>capacity || !mSlots.empty()) return false;
        mSlots.resize(capacity);
        mPinnedLimit=pinnedLimit;
        return true;
    }

    // Call only when the GPU allocation is NOT going to be reused. A renderer
    // releasing an in-flight allocation must defer that allocation's destruction.
    void AbandonAllocation() noexcept {
        mSlots.clear();mLookup.clear();mRecordedCopies.clear();mRecordedReads.clear();
        mActiveSerial=mPreviousSerial=mCompleted=mLastSubmitted=0;
        mPinnedLimit=mPinned=0;mSnapshot=false;mFault=false;
    }

    bool Begin(std::uint64_t serial,std::uint64_t lastSubmittedSerial,std::uint64_t submittedFence,std::uint64_t completedFence) {
        if (mSlots.empty() || mFault || !serial || serial<=mPreviousSerial) return false;
        if (serial==mActiveSerial) return true;
        if (serial<mActiveSerial || completedFence>submittedFence || completedFence<mCompleted) return Fault();
        if (mActiveSerial && (!mRecordedCopies.empty()||!mRecordedReads.empty())) {
            // Do not publish a skipped/discarded list, nor guess sFenceValue+1.
            // After unknown execution (e.g. failed Signal) even reuse is unsafe.
            if (lastSubmittedSerial!=mActiveSerial || submittedFence<=mLastSubmitted) return Fault();
            for (auto slot:mRecordedCopies) {
                auto& s=mSlots[slot];
                s.stage=Stage::InFlight;
                s.copyFence=submittedFence;
            }
            for (auto slot:mRecordedReads) mSlots[slot].lastUseFence=submittedFence;
        }
        mRecordedCopies.clear();mRecordedReads.clear();
        mPreviousSerial=mActiveSerial;mActiveSerial=serial;
        mSnapshot=false;mCompleted=completedFence;mLastSubmitted=submittedFence;
        for (std::uint32_t i=0;i<mSlots.size();++i) {
            auto& s=mSlots[i];
            if (s.stage==Stage::InFlight && s.copyFence<=mCompleted) s.stage=Stage::Ready;
            if (s.retired && s.stage==Stage::Ready && s.lastUseFence<=mCompleted) Erase(i);
        }
        return true;
    }

    // A reservation cannot evict a pinned page, a pending copy, or an old
    // snapshot's page before the exact consuming fence has completed.
    PageReadTicket Reserve(PageKey key,std::uint32_t bytes,bool pinned) {
        if (!OpenForUploads()||!key.asset||bytes<PageDetail::PageHeaderBytes||bytes>GeometryPageBytes||bytes%4||
            mGeneration==std::numeric_limits<std::uint64_t>::max()) return {};
        if (auto it=mLookup.find(key);it!=mLookup.end()) {
            mSlots[it->second].lastDemand=mActiveSerial;
            return {};
        }
        if (pinned && mPinned==mPinnedLimit) return {};
        std::uint32_t best=Invalid;
        for (std::uint32_t i=0;i<mSlots.size();++i) {
            const auto& s=mSlots[i];
            if (s.stage==Stage::Empty) {best=i;break;}
            if (s.stage==Stage::Ready && !s.pinned && !s.retired && s.lastUseFence<=mCompleted && s.lastDemand<mActiveSerial &&
                (best==Invalid || s.lastDemand<mSlots[best].lastDemand)) best=i;
        }
        if (best==Invalid) return {};
        Erase(best);
        const auto generation=++mGeneration;
        auto& s=mSlots[best];
        s.key=key;s.generation=generation;s.bytes=bytes;s.pinned=pinned;s.stage=Stage::Reading;s.lastDemand=mActiveSerial;
        mPinned+=pinned;
        mLookup.emplace(key,best);
        return {key,generation,best};
    }

    // Feed visible/demanded pages from actual traversal feedback before reserving new I/O.
    void Touch(PageKey key) {
        if (!OpenForUploads()) return;
        if (const auto it=mLookup.find(key);it!=mLookup.end()) mSlots[it->second].lastDemand=mActiveSerial;
    }

    void ProtectDemand(std::uint64_t asset,std::span<const std::uint32_t> sortedPages) {
        if (!OpenForUploads()||sortedPages.empty()) return;
        for (auto it=mLookup.lower_bound({asset,0});it!=mLookup.end()&&it->first.asset==asset;++it)
            if (std::binary_search(sortedPages.begin(),sortedPages.end(),it->first.page))
                mSlots[it->second].lastDemand=mActiveSerial;
    }

    bool CanAdmitUnprotectedPage() const noexcept {
        return OpenForUploads()&&std::any_of(mSlots.begin(),mSlots.end(),[&](const auto& s) {
            return s.stage==Stage::Empty||(s.stage==Stage::Ready&&!s.pinned&&!s.retired&&
                s.lastUseFence<=mCompleted&&s.lastDemand<mActiveSerial);
        });
    }
    bool Contains(PageKey key) const { return mLookup.find(key)!=mLookup.end(); }

    bool PendingRead(const PageReadTicket& t,std::size_t bytes) const noexcept {
        return MatchesReading(t) && mSlots[t.slot].bytes==bytes;
    }
    bool CancelRead(const PageReadTicket& t) {
        if (!MatchesReading(t)) return false;
        Erase(t.slot);
        return true;
    }
    bool RecordCopy(const PageReadTicket& t,std::size_t bytes) {
        if (!OpenForUploads()||!PendingRead(t,bytes)) return false;
        mRecordedCopies.push_back(t.slot);
        mSlots[t.slot].stage=Stage::Recorded;
        return true;
    }

    // Once an address table was handed out, no slot can be overwritten in
    // that recording. Multiple assets may take snapshots of the same pool.
    bool MakeSnapshot(std::uint64_t asset,std::span<ResidentPageAddress> pages) {
        std::fill(pages.begin(),pages.end(),ResidentPageAddress{});
        if (!mActiveSerial||mFault||!asset) return false;
        mSnapshot=true;
        const auto first=mLookup.lower_bound({asset,0});
        for (auto it=first;it!=mLookup.end()&&it->first.asset==asset;++it) {
            auto& s=mSlots[it->second];
            if (s.stage!=Stage::Ready || s.retired || s.key.page>=pages.size()) continue;
            pages[s.key.page]={it->second*GeometryPageBytes,s.bytes};
            if (s.readSerial!=mActiveSerial) {
                mRecordedReads.push_back(it->second);
                s.readSerial=mActiveSerial;
            }
        }
        return true;
    }

    void RetireAsset(std::uint64_t id) {
        const auto first=mLookup.lower_bound({id,0});
        for (auto it=first;it!=mLookup.end()&&it->first.asset==id;) {
            const auto index=(it++)->second;
            auto& s=mSlots[index];
            if (s.stage==Stage::Reading) Erase(index);
            else s.retired=true;
        }
    }

    bool Healthy() const noexcept { return !mFault; }
    bool OpenForUploads() const noexcept { return mActiveSerial&&!mSnapshot&&!mFault; }
    std::uint64_t ActiveSerial() const noexcept { return mActiveSerial; }
    std::uint32_t Capacity() const noexcept { return static_cast<std::uint32_t>(mSlots.size()); }

private:
    enum class Stage { Empty,Reading,Recorded,InFlight,Ready };
    struct Slot {
        PageKey key;
        std::uint64_t generation{},copyFence{},lastUseFence{},lastDemand{},readSerial{};
        std::uint32_t bytes{};
        Stage stage=Stage::Empty;
        bool pinned{},retired{};
    };
    bool MatchesReading(const PageReadTicket& t) const noexcept {
        return t.slot<mSlots.size() && mSlots[t.slot].stage==Stage::Reading &&
            mSlots[t.slot].generation==t.generation && mSlots[t.slot].key==t.key;
    }
    void Erase(std::uint32_t i) {
        auto& s=mSlots[i];
        if (s.stage==Stage::Empty) return;
        mLookup.erase(s.key);mPinned-=s.pinned;s={};
    }
    bool Fault() noexcept { mFault=true;return false; }

    std::vector<Slot> mSlots;
    std::map<PageKey,std::uint32_t> mLookup;
    std::vector<std::uint32_t> mRecordedCopies,mRecordedReads;
    std::uint64_t mGeneration{},mActiveSerial{},mPreviousSerial{},mCompleted{},mLastSubmitted{};
    std::uint32_t mPinnedLimit{},mPinned{};
    bool mSnapshot{},mFault{};
};
}
