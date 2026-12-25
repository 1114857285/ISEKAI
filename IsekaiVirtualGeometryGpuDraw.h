#pragma once

#include "IsekaiVirtualGeometryGpuVisibility.h"
#include "IsekaiVirtualGeometryIndirectLayout.h"
#include "IsekaiVirtualGeometryReceiverTypes.h"
#include <array>
#include <cstddef>

namespace IsekaiVirtualGeometry {

enum class CommandPreparation : std::uint8_t { Pending, Ready, Failed };

struct GeometryGpuDrawFrame {
    ID3D12Resource* commands{};
    D3D12_GPU_VIRTUAL_ADDRESS pageMemory{};
    std::uint64_t recording{};
    std::uint32_t instances{},viewLists{};
    bool reusedCommands{};
    std::uint32_t placementLane{};
    explicit operator bool() const noexcept { return commands&&pageMemory&&recording&&instances; }
};

struct GeometryGpuDrawReceipt {
    static constexpr std::uint32_t ViewCount=VisibilityCullUnion::MaxViews; // color, then sun cascade indices
    struct ViewWork { std::uint64_t amplification{},mesh{},meshOutputPrimitives{},pixel{}; };
    std::uint64_t recording{},fence{};
    std::uint32_t virtualCommands{},virtualTriangles{},nonEmptyMeshDispatches{},meshParentGroups{};
    bool legacy{};
    std::uint32_t measuredViews{};
    std::array<ViewWork,ViewCount> viewWork{};
    std::array<double,ViewCount> viewGpuMilliseconds{};
    bool timestamps{};
    bool pageWorkMeasured{};
    std::uint32_t scannedPages{};
    std::uint32_t commandViews{};
    struct ViewCommands { std::uint32_t commands{},triangles{},groups{},dispatches{}; };
    std::array<ViewCommands,ViewCount> commandWork{};
};

// Each placement has independent frame commands and a fail-closed GPU
// predicate. The optional per-view path uses material buckets only for color
// and one position-only command for each sun cascade.
class GeometryGpuDraw {
public:
    GeometryGpuDraw()=default;
    ~GeometryGpuDraw();
    GeometryGpuDraw(const GeometryGpuDraw&)=delete;
    GeometryGpuDraw& operator=(const GeometryGpuDraw&)=delete;

    bool Create(const std::uint32_t* materialCaps,std::uint32_t materials,std::uint64_t totalBudget,
        bool diagnosticReceipt=false,bool meshDispatch=false,bool amplifyMesh=false,bool viewStatistics=false,bool separateViews=false,
        bool inheritViews=false,bool viewTiming=false,bool nodeQueue=false,bool colorOccluders=false,bool receiverFootprint=false,
        std::uint32_t placementLanes=1);
    CommandPreparation AdvanceCreate(const std::uint32_t* materialCaps,std::uint32_t materials,std::uint64_t totalBudget,
        bool diagnosticReceipt,bool meshDispatch,bool amplifyMesh,bool viewStatistics,bool separateViews,
        bool inheritViews,bool viewTiming,bool nodeQueue,bool colorOccluders,bool receiverFootprint,bool warmupShader,
        std::uint32_t placementLanes=1);
    GeometryGpuDrawFrame Record(ID3D12GraphicsCommandList*,const StreamFrameView&,const VisibilityGpuResult&,
        const OpaqueWallConstants* walls=nullptr,const ReceiverCullConstants* receiver=nullptr,
        const VisibilityCullUnion* exactClip=nullptr);
    bool CollectReceipt(GeometryGpuDrawReceipt&,std::uint32_t placementLane=0);
    bool CanExecute(ID3D12GraphicsCommandList*,const GeometryGpuDrawFrame&,std::uint32_t materials) const;
    bool BeginViewWork(ID3D12GraphicsCommandList*,const GeometryGpuDrawFrame&,std::uint32_t view);
    void EndViewWork(ID3D12GraphicsCommandList*,std::uint32_t view,bool drew,std::uint32_t placementLane=0);
    // The caller must have preflighted every replacement PSO/material and
    // bound pass constants before disabling the legacy draw for the asset.
    bool ExecuteMaterial(ID3D12GraphicsCommandList*,const GeometryGpuDrawFrame&,std::uint32_t material,
        ID3D12CommandSignature*,std::uint32_t pageRootIndex,std::uint32_t meshCutRootIndex=UINT32_MAX) const;
    bool ExecuteShadowView(ID3D12GraphicsCommandList*,const GeometryGpuDrawFrame&,std::uint32_t cascade,
        ID3D12CommandSignature*,std::uint32_t pageRootIndex,std::uint32_t meshCutRootIndex) const;
    static ID3D12CommandSignature* CreateGraphicsSignature(ID3D12RootSignature*,std::uint32_t constantsRootIndex);
    static ID3D12CommandSignature* CreateMeshSignature();

private:
    struct RetainedInputs {
        const GeometryStream* owner{};
        std::uint64_t asset{},uploads{};
        D3D12_GPU_VIRTUAL_ADDRESS storage{},hierarchy{},offsets{};
        VisibilityCullUnion clip{};
        OpaqueWallConstants walls{};
        ReceiverCullConstants receiver{};
        bool Equals(const RetainedInputs&) const noexcept;
    };
    struct Slot {
        ID3D12Resource* data{},*report{};
        std::uint64_t recorded{},reportSerial{},reportFence{};
        std::uint32_t measuredViews{},begunViews{},endedViews{},viewLists{};
        bool duplicateView{};
        RetainedInputs retained{};
        std::uint64_t retainedRecording{},retainedFence{};
    };
    std::size_t FindSlot(int physicalSlot,std::uint32_t placementLane) const noexcept;
    ID3D12RootSignature* mComputeRoot{};
    ID3D12PipelineState* mComputePso{};
    ID3D12CommandSignature* mNodeDispatch{};
    ID3D12QueryHeap* mViewQueryHeap{};
    IndirectLayout mLayout;
    ShadowWorkLayout mShadowLayout;
    std::uint64_t mPerSlotBudget{};
    std::uint64_t mReportHeaderBytes{},mCommandReportBytes{},mViewReportOffset{},mReportBytes{};
    std::uint64_t mTimestampFrequency{},mViewReportStride{};
    std::vector<Slot> mSlots;
    std::uint32_t mPlacementLanes{1};
    bool mDiagnostic{},mAmplifyMesh{},mInheritViews{},mColorOccluders{},mReceiverFootprint{};
};

class LegacyGeometryScope {
public:
    LegacyGeometryScope(ID3D12GraphicsCommandList*,const GeometryGpuDrawFrame&);
    ~LegacyGeometryScope();
    LegacyGeometryScope(const LegacyGeometryScope&)=delete;
    LegacyGeometryScope& operator=(const LegacyGeometryScope&)=delete;
private:
    ID3D12GraphicsCommandList* mCmd{};
};
}
