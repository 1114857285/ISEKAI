#include "../../IsekaiVirtualGeometryPlacement.h"
#include "../../IsekaiVirtualGeometryPlacementFeedback.h"

#include <array>
#include <cstdlib>
#include <iostream>

using namespace IsekaiVirtualGeometry;
namespace {
unsigned checks=0;
void Check(bool condition) {
    ++checks;
    if (!condition) {std::cerr << "placement check " << checks << " failed\n";std::exit(1);}
}

void CheckBatch(const PlacementFeedbackBatch& batch,std::size_t physical,std::uint64_t recording,std::uint32_t mask) {
    Check(static_cast<bool>(batch)&&batch.physicalSlot==physical&&batch.recording==recording&&batch.mask==mask);
}

void TestFeedback() {
    using Member=PlacementFeedbackMember;
    const std::array<Member,6> good{{{10,3,true},{10,3,true},{20,3,true},{20,3,false},{},{}}};
    CheckBatch(SelectPlacementFeedbackBatch(good.data(),3,2,0),0,10,3); // newest incomplete
    Check(!SelectPlacementFeedbackBatch(good.data(),3,2,10)); // older already published
    auto batch=good;
    batch[3].ready=true;
    CheckBatch(SelectPlacementFeedbackBatch(batch.data(),3,2,0),1,20,3);
    Check(!SelectPlacementFeedbackBatch(batch.data(),3,2,20));
    Check(!SelectPlacementFeedbackBatch(batch.data(),3,2,30));
    const std::array<Member,4> split{{{25,3,true},{},{},{25,3,true}}};
    Check(!SelectPlacementFeedbackBatch(split.data(),2,2,0)); // never borrow a lane from another slot
    const std::array<Member,2> mixedSerials{{{25,3,true},{24,3,true}}};
    Check(!SelectPlacementFeedbackBatch(mixedSerials.data(),1,2,0));
    const std::array<Member,2> contradictory{{{25,3,true},{25,2,true}}};
    Check(!SelectPlacementFeedbackBatch(contradictory.data(),1,2,0));
    const std::array<Member,2> extraLane{{{25,1,true},{25,2,true}}};
    Check(!SelectPlacementFeedbackBatch(extraLane.data(),1,2,0));
    auto pendingExtra=extraLane;
    pendingExtra[1].ready=false;
    Check(!SelectPlacementFeedbackBatch(pendingExtra.data(),1,2,0));
    const std::array<Member,2> staleLeft{{{17,3,true},{25,2,true}}};
    CheckBatch(SelectPlacementFeedbackBatch(staleLeft.data(),1,2,0),0,25,2);
    const std::array<Member,2> staleRight{{{25,1,true},{17,3,true}}};
    CheckBatch(SelectPlacementFeedbackBatch(staleRight.data(),1,2,0),0,25,1);
    const std::array<Member,2> oneLane{{{10,1,true},{15,1,true}}};
    CheckBatch(SelectPlacementFeedbackBatch(oneLane.data(),2,1,0),1,15,1);
    const std::array<Member,2> duplicate{{{10,1,true},{10,1,true}}};
    Check(!SelectPlacementFeedbackBatch(duplicate.data(),2,1,0));
    const std::array<Member,3> higherAfterDuplicate{{{10,1,true},{10,1,true},{11,1,true}}};
    CheckBatch(SelectPlacementFeedbackBatch(higherAfterDuplicate.data(),3,1,0),2,11,1);
    const std::array<Member,1> badMask{{{10,3,true}}};
    Check(!SelectPlacementFeedbackBatch(badMask.data(),1,1,0));
    const std::array<Member,1> emptyMask{{{10,0,true}}};
    Check(!SelectPlacementFeedbackBatch(emptyMask.data(),1,1,0));
    Check(!SelectPlacementFeedbackBatch(nullptr,1,2,0));
    Check(!SelectPlacementFeedbackBatch(good.data(),0,2,0));
    Check(!SelectPlacementFeedbackBatch(good.data(),3,0,0));
    Check(!SelectPlacementFeedbackBatch(good.data(),3,MaxPlacementLanes+1,0));
    Check(!SelectPlacementFeedbackBatch(good.data(),NoPlacementSlot,2,0));
}
}

int main() {
    Check(PlacementSlotIndex(-1,0,1,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(3,0,2,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,1,1,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,2,2,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,0,0,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,0,3,3)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,0,1,0)==NoPlacementSlot);
    Check(PlacementSlotIndex(0,0,2,NoPlacementSlot)==NoPlacementSlot);
    Check(PlacementSlotBudget(123,2,NoPlacementSlot)==0);
    Check(PlacementSlotBudget(123,0,3)==0);
    Check(PlacementSlotBudget(123,3,3)==0);
    Check(PlacementSlotBudget(123,1,0)==0);
    constexpr std::uint64_t total=2u*1024*1024;
    for (int physical=1;physical<=16;++physical) {
        const auto single=PlacementSlotBudget(total,1,physical);
        const auto pair=PlacementSlotBudget(total,2,physical);
        Check(single==total/physical);
        Check(pair*2<=single&&single-pair*2<2);
        Check(pair*2*physical<=total);
        for (int slot=0;slot<physical;++slot) {
            Check(PlacementSlotIndex(slot,0,1,physical)==std::size_t(slot));
            Check(PlacementSlotIndex(slot,0,2,physical)==std::size_t(2*slot));
            Check(PlacementSlotIndex(slot,1,2,physical)==std::size_t(2*slot+1));
        }
    }
    TestFeedback();
    std::cout << "IVG placement slot, total budget and complete feedback checks " << checks << '/' << checks << '\n';
}
