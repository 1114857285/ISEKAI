#pragma once

#include "IsekaiVirtualGeometryStream.h"
#include "IsekaiVirtualGeometryVisibilityTypes.h"
#include "IsekaiVirtualGeometryPlacementFeedback.h"
#include <vector>

namespace IsekaiVirtualGeometry {

struct VisibilityGpuResult {
    ID3D12Resource* buffer{}; // NON_PIXEL_SHADER_RESOURCE | COPY_SOURCE after Record
    std::uint32_t nodes{},pages{},instances{},strideBytes{},selectedPageOffset{};
    std::uint64_t recording{},asset{};
    const GeometryStream* owner{};
    D3D12_GPU_VIRTUAL_ADDRESS clipConstants{};
    std::uint32_t clipViews{};
    bool inheritedViews{};
    std::uint32_t nodeQueueOffset{};
    D3D12_GPU_VIRTUAL_ADDRESS indexedHierarchy{};
    bool residentTraversal{};
    bool flatResidentLeaf{};
    std::uint32_t placementLane{};
    explicit operator bool() const noexcept { return (buffer||(flatResidentLeaf&&indexedHierarchy))&&nodes&&pages&&instances&&recording&&asset&&owner; }
};

// Placements share the admitted asset's hierarchy and pipeline, not their
// mutable visibility, feedback or clip constants in a recording slot.
class GeometryGpuVisibility {
public:
    GeometryGpuVisibility()=default;
    ~GeometryGpuVisibility();
    GeometryGpuVisibility(const GeometryGpuVisibility&)=delete;
    GeometryGpuVisibility& operator=(const GeometryGpuVisibility&)=delete;

    bool Create(std::uint64_t hierarchyBudget,std::uint64_t totalResultBudget,std::uint64_t totalFeedbackBudget,
        bool parallel=false,bool stableDemand=false,bool earlyCull=false,bool selectedPages=false,bool inheritViews=false,bool nodeQueue=false,
        bool rootTraversal=false,std::uint32_t placementLanes=1);
    VisibilityGpuResult Record(ID3D12GraphicsCommandList*,GeometryStream&,std::uint64_t asset,
        const StreamFrameView&,const VisibilityView* views,std::uint32_t instanceCount,const VisibilityCullUnion* cullUnion=nullptr,
        bool allowFlatResidentLeaf=false,std::uint32_t placementLane=0,std::uint32_t activePlacementMask=1);
    // Call before the stream's Service, so this frame can already consume
    // completed feedback; Record also calls it to keep the handoff safe.
    std::uint32_t CollectFeedback(GeometryStream&);

private:
    struct Slot {
        ID3D12Resource* result{};
        ID3D12Resource* feedback{};
        std::uint64_t recorded{},feedbackSerial{},feedbackFence{};
        std::uint32_t feedbackInstances{},feedbackPlacementMask{};
    };
    bool UploadHierarchy(ID3D12GraphicsCommandList*,const GeometryStream&,const StreamHierarchy&);
    std::uint32_t CollectStablePlacementFeedback(GeometryStream&,std::uint64_t activeRecording,std::uint32_t words);
    void Release();

    ID3D12Resource* mHierarchy{};
    ID3D12RootSignature* mRoot{};
    ID3D12PipelineState* mPipeline{};
    ID3D12PipelineState* mResidentPipeline{};
    const GeometryStream* mStream{};
    std::vector<Slot> mSlots;
    std::vector<PlacementFeedbackMember> mStableFeedback;
    std::vector<std::uint32_t> mMergedStableWords,mStablePages;
    std::uint64_t mLastStablePlacementRecording{};
    std::vector<std::uint32_t> mLevelOffsets;
    std::uint64_t mAsset{},mMetadataBudget{},mPerResultBudget{},mPerFeedbackBudget{};
    std::uint32_t mNodes{},mPages{},mPlacementLanes{1};
    bool mParallel{},mStableDemand{},mEarlyCull{},mSelectedPages{},mInheritViews{},mNodeQueue{};
};
}
