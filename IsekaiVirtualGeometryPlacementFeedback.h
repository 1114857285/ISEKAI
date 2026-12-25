#pragma once

#include "IsekaiVirtualGeometryPlacement.h"

namespace IsekaiVirtualGeometry {

struct PlacementFeedbackMember {
    std::uint64_t recording{};
    std::uint32_t expectedMask{}; // Frozen by the producer for this recording.
    bool ready{}; // Exact submitted recording completed; its readback is eligible to map.
};

struct PlacementFeedbackBatch {
    std::size_t physicalSlot{NoPlacementSlot};
    std::uint64_t recording{};
    std::uint32_t mask{};
    explicit constexpr operator bool() const noexcept { return physicalSlot!=NoPlacementSlot; }
};

// The caller owns physicalSlotCount*placementLanes initialized entries and
// validates their fences before marking them ready. It still must successfully
// read every selected row before publishing. Never combine rows from separate
// physical slots, even when a broken producer assigns the same serial.
constexpr PlacementFeedbackBatch SelectPlacementFeedbackBatch(const PlacementFeedbackMember* slots,
    std::size_t physicalSlotCount,std::uint32_t placementLanes,std::uint64_t afterRecording) noexcept {
    if (!slots||!physicalSlotCount||!placementLanes||placementLanes>MaxPlacementLanes||
        physicalSlotCount>NoPlacementSlot/placementLanes) return {};
    const auto allowedMask=(std::uint32_t{1}<<placementLanes)-1u;
    PlacementFeedbackBatch newest{};
    std::uint64_t newestRecording=afterRecording;
    for (std::size_t physical=0;physical<physicalSlotCount;++physical) {
        const auto* members=slots+physical*placementLanes;
        for (std::uint32_t seed=0;seed<placementLanes;++seed) {
            const auto& candidate=members[seed];
            const auto mask=candidate.expectedMask;
            // Only the first declared lane can seed a batch. This visits each
            // complete local batch once without assuming lane 0 is active.
            const auto bit=std::uint32_t{1}<<seed;
            if (!candidate.ready||candidate.recording<newestRecording||candidate.recording<=afterRecording||
                (mask&~allowedMask)||!(mask&bit)||(mask&(bit-1u))) continue;
            bool complete=true;
            for (std::uint32_t lane=0;lane<placementLanes;++lane) {
                const auto& member=members[lane];
                if (mask&(std::uint32_t{1}<<lane)) {
                    if (!member.ready||member.recording!=candidate.recording||member.expectedMask!=mask) {complete=false;break;}
                } else if (member.recording==candidate.recording) {
                    // An undeclared sibling in this recording contradicts the
                    // producer, even if that sibling's fence is still pending.
                    complete=false;break;
                }
            }
            if (!complete) continue;
            if (candidate.recording==newestRecording) newest={}; // Ambiguous duplicate serial across batches.
            else {
                newest={physical,candidate.recording,mask};
                newestRecording=candidate.recording;
            }
        }
    }
    return newest;
}

}
