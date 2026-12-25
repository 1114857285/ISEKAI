#include "Direct3D12.h"
#include "IsekaiVirtualGeometryGpuVisibility.h"
#include "IsekaiVirtualGeometryPlacement.h"
#include "UploadManager.h"

#include <cmath>
#include <cstring>
#include <wrl/client.h>
#include <algorithm>
#include <intrin.h>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace IsekaiVirtualGeometry {
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT64 Alignment=D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
constexpr UINT64 MaxRawBytes=0xfffffffcu;

D3D12_RESOURCE_DESC RawBuffer(UINT64 bytes,D3D12_RESOURCE_FLAGS flags) noexcept {
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width=bytes;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;
    d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=flags;
    return d;
}

bool FixedBuffer(ID3D12Device* device,UINT64 bytes,UINT64 budget,D3D12_RESOURCE_FLAGS flags,
    D3D12_RESOURCE_STATES start,const char* tag,const wchar_t* name,ID3D12Resource*& out,
    D3D12_HEAP_TYPE heapType=D3D12_HEAP_TYPE_DEFAULT)
{
    const auto desc=RawBuffer(bytes,flags);
    const auto info=device->GetResourceAllocationInfo(0,1,&desc);
    const auto heap=InitD3D12HeapProperties(heapType);
    if (!info.SizeInBytes||info.SizeInBytes>budget||FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        start,nullptr,IID_PPV_ARGS(&out)))||!out) return false;
    out->SetName(name);
    RegisterGpuResource(out,GpuResourceCategory::Buffer,GpuResourceOwnerKind::FeatureOwned,info.SizeInBytes,tag,name);
    return true;
}

bool ValidView(const VisibilityView& v) noexcept {
    for (const auto* a:{&v.clipX,&v.clipY,&v.clipW,&v.viewport})
        for (float x:*a) if (!std::isfinite(x)) return false;
    return v.viewport[0]>0&&v.viewport[1]>0&&v.viewport[2]>=0&&v.viewport[3]>0;
}

bool ValidCullUnion(const VisibilityCullUnion& v) noexcept {
    if (v.header[0]<2||v.header[0]>v.views.size()) return false;
    for (std::uint32_t i=0;i<v.header[0];++i) {
        const auto& p=v.views[i];
        for (const auto& side:p.sides) for (float x:side) if (!std::isfinite(x)) return false;
        for (const auto* r:{&p.roundoffX,&p.roundoffY}) for (float x:*r) if (!std::isfinite(x)||x<0) return false;
    }
    return true;
}
}

GeometryGpuVisibility::~GeometryGpuVisibility() { Release(); }

bool GeometryGpuVisibility::Create(UINT64 hierarchyBudget,UINT64 totalResultBudget,UINT64 totalFeedbackBudget,bool parallel,bool stableDemand,
    bool earlyCull,bool selectedPages,bool inheritViews,bool nodeQueue,bool rootTraversal,std::uint32_t placementLanes) {
    auto* device=GetDirect3DDevice();
    if (mPipeline||!device||IsDirect3DDeviceRemoved()||(inheritViews&&(!earlyCull||!selectedPages))||(nodeQueue&&!inheritViews)||
        (rootTraversal&&(!nodeQueue||parallel))||!placementLanes||placementLanes>MaxPlacementLanes) return false;
    const auto slots=GetD3D12CommandSlotCount();
    if (!slots||hierarchyBudget<Alignment) return false;
    // All placement lanes share the original asset budget. The AUX slot is
    // not dispatched into; budgeting for it is conservative.
    const UINT64 laneSlots=UINT64(slots)*placementLanes;
    const UINT64 bytes=(totalResultBudget/laneSlots)&~(Alignment-1);
    const UINT64 feedback=(totalFeedbackBudget/laneSlots)&~(Alignment-1);
    if (!bytes||bytes>MaxRawBytes||!feedback||feedback>MaxRawBytes) return false;
    D3D12_ROOT_PARAMETER args[6]{};
    for (UINT i=0;i<4;++i) {
        args[i].ParameterType=i<3?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
        args[i].Descriptor.ShaderRegister=i<3?i:0;
        args[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    }
    args[4].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    args[4].Constants.Num32BitValues=3;
    args[4].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    args[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    args[5].Descriptor.ShaderRegister=1;
    args[5].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.pParameters=args;rs.NumParameters=earlyCull?_countof(args):_countof(args)-1;
    ComPtr<ID3DBlob> signature,bytecode,error;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
    if (FAILED(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&signature,&error)) ||
        FAILED(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
    const D3D_SHADER_MACRO macros[]{{"IVG_STABLE_PAGE_DEMAND",stableDemand?"1":"0"},
        {"IVG_EARLY_VIEW_CULL",earlyCull?"1":"0"},{"IVG_SELECTED_PAGE_WORK",selectedPages&&!nodeQueue?"1":"0"},
        {"IVG_NODE_QUEUE",nodeQueue?"1":"0"},{"IVG_ROOT_TRAVERSAL",rootTraversal?"1":"0"},
        {"IVG_INHERIT_VIEW_MASKS",inheritViews?"1":"0"},{nullptr,nullptr}};
    if (FAILED(D3DCompileFromFile(L"Res/isekai_virtual_geometry_visibility_cs.hlsl",macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,parallel?"ParallelMain":"main","cs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytecode,&error))) return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature=root.Get();
    pipeline.CS={bytecode->GetBufferPointer(),bytecode->GetBufferSize()};
    if (FAILED(device->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&pso)))) return false;
    ComPtr<ID3D12PipelineState> residentPso;
    if (rootTraversal) {
        bytecode.Reset();error.Reset();
        if (FAILED(D3DCompileFromFile(L"Res/isekai_virtual_geometry_visibility_cs.hlsl",macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "ResidentMain","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytecode,&error))) return false;
        pipeline.CS={bytecode->GetBufferPointer(),bytecode->GetBufferSize()};
        if (FAILED(device->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&residentPso)))) return false;
    }
    mSlots.resize(static_cast<std::size_t>(laneSlots));
    if (stableDemand&&placementLanes>1) mStableFeedback.resize(mSlots.size());
    mPlacementLanes=placementLanes;
    mParallel=parallel;
    mStableDemand=stableDemand;
    mEarlyCull=earlyCull;
    mSelectedPages=selectedPages;
    mInheritViews=inheritViews;
    mNodeQueue=nodeQueue;
    mResidentPipeline=residentPso.Detach();
    mRoot=root.Detach();mPipeline=pso.Detach();mMetadataBudget=hierarchyBudget;mPerResultBudget=bytes;mPerFeedbackBudget=feedback;
    RegisterGpuResource(mRoot,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.VisibilityRoot");
    RegisterGpuResource(mPipeline,GpuResourceCategory::PipelineState,GpuResourceOwnerKind::FeatureOwned,0,"IVG.VisibilityPSO");
    if (mResidentPipeline) RegisterGpuResource(mResidentPipeline,GpuResourceCategory::PipelineState,
        GpuResourceOwnerKind::FeatureOwned,0,"IVG.ResidentVisibilityPSO");
    return true;
}

void GeometryGpuVisibility::Release() {
    for (auto& slot:mSlots) {
        DeferredReleaseAndNull(slot.result,"IVG.VisibilityResults");
        DeferredReleaseAndNull(slot.feedback,"IVG.VisibilityFeedback");
    }
    mSlots.clear();
    mStableFeedback.clear();mMergedStableWords.clear();mStablePages.clear();mLastStablePlacementRecording=0;
    mPlacementLanes=1;
    mLevelOffsets.clear();
    DeferredReleaseAndNull(mHierarchy,"IVG.VisibilityHierarchy");
    DeferredReleaseAndNull(mResidentPipeline,"IVG.ResidentVisibilityPSO");
    DeferredReleaseAndNull(mPipeline,"IVG.VisibilityPSO");
    DeferredReleaseAndNull(mRoot,"IVG.VisibilityRoot");
    mStream=nullptr;mAsset=0;
}

bool GeometryGpuVisibility::UploadHierarchy(ID3D12GraphicsCommandList* cmd,const GeometryStream& stream,const StreamHierarchy& hierarchy) {
    if (mHierarchy) return mAsset==hierarchy.asset && mStream==&stream;
    if (!hierarchy||hierarchy.wordCount<8||hierarchy.wordCount>MaxRawBytes/4) return false;
    const std::uint64_t bytes=hierarchy.wordCount*4ull;
    if (bytes>mMetadataBudget) return false;
    if (mParallel) {
        const auto levels=hierarchy.words[3],base=hierarchy.words[6],order=hierarchy.words[7],nodes=hierarchy.words[0];
        if (!levels||levels>65||base>=hierarchy.wordCount||levels>=hierarchy.wordCount-base||
            order<=base||order-base!=levels+1||order>hierarchy.wordCount||
            (mNodeQueue?std::uint64_t(nodes)*3>=hierarchy.wordCount-order:nodes!=hierarchy.wordCount-order)||
            nodes>64u*D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) return false;
        const auto* begin=hierarchy.words+base;
        if (*begin||begin[levels]!=nodes||!std::is_sorted(begin,begin+levels+1)) return false;
        mLevelOffsets.assign(begin,begin+levels+1);
    }
    const auto upload=UploadManager::AllocateTransient(bytes,16);
    if (!upload||!FixedBuffer(GetDirect3DDevice(),bytes,mMetadataBudget,D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_COPY_DEST,"IVG.VisibilityHierarchy",L"IVG Visibility Hierarchy",mHierarchy)) return false;
    std::memcpy(upload.cpuAddress,hierarchy.words,static_cast<std::size_t>(bytes));
    cmd->CopyBufferRegion(mHierarchy,0,upload.resource,upload.offset,bytes);
    const auto barrier=InitResourceBarrier(mHierarchy,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    cmd->ResourceBarrier(1,&barrier);
    mAsset=hierarchy.asset;mStream=&stream;mNodes=hierarchy.words[0];mPages=hierarchy.words[1];
    return true;
}

std::uint32_t GeometryGpuVisibility::CollectStablePlacementFeedback(GeometryStream& stream,std::uint64_t activeRecording,std::uint32_t words) {
    const auto count=mSlots.size()/mPlacementLanes;
    if (!words||mStableFeedback.size()!=mSlots.size()) return 0;
    for (std::size_t i=0;i<mSlots.size();++i) {
        const auto& slot=mSlots[i];
        const auto recorded=slot.feedbackSerial;
        // Look up the exact submitted physical slot, not the flattened lane
        // index or whichever submission happened most recently on the queue.
        const bool ready=slot.feedback&&slot.feedbackInstances&&recorded>mLastStablePlacementRecording&&
            recorded<activeRecording&&GetD3D12CompletedMainSubmissionFenceForSlot(static_cast<int>(i/mPlacementLanes),recorded)!=0;
        mStableFeedback[i]={recorded,slot.feedbackPlacementMask,ready};
    }
    const auto group=SelectPlacementFeedbackBatch(mStableFeedback.data(),count,mPlacementLanes,mLastStablePlacementRecording);
    if (!group) return 0;
    mMergedStableWords.assign(words,0);
    for (std::uint32_t lane=0;lane<mPlacementLanes;++lane) if (group.mask&(1u<<lane)) {
        const auto& slot=mSlots[group.physicalSlot*mPlacementLanes+lane];
        const auto rowWords=std::size_t(words)+1; // prefix is the exact GPU cut-valid bit
        const D3D12_RANGE range{0,rowWords*slot.feedbackInstances*4};
        void* mapped=nullptr;
        if (FAILED(slot.feedback->Map(0,&range,&mapped))) return 0;
        if (!mapped) {
            const D3D12_RANGE noWrites{};slot.feedback->Unmap(0,&noWrites);
            return 0;
        }
        const auto* masks=static_cast<const std::uint32_t*>(mapped);
        bool allValid=true;
        for (std::uint32_t i=0;i<slot.feedbackInstances;++i) {
            const auto* row=masks+std::size_t(i)*rowWords;
            if (row[0]!=1) {allValid=false;break;}
            for (std::uint32_t j=0;j<words;++j) mMergedStableWords[j]|=row[1+j];
        }
        const D3D12_RANGE noWrites{};slot.feedback->Unmap(0,&noWrites);
        if (!allValid) return 0;
    }
    mStablePages.clear();
    for (std::uint32_t word=0;word<words;++word) {
        auto mask=mMergedStableWords[word];
        unsigned long bit=0;
        while (_BitScanForward(&bit,mask)) {
            const auto page=word*32+bit;
            if (page<mPages) mStablePages.push_back(page);
            mask&=mask-1;
        }
    }
    // A partial publish can evict pages still in use by a sibling. Any
    // missing or unreadable row above leaves the previous working set intact.
    stream.SetFineDemand(mAsset,group.recording,mStablePages.data(),mStablePages.size());
    mLastStablePlacementRecording=group.recording;
    return static_cast<std::uint32_t>(mStablePages.size());
}

std::uint32_t GeometryGpuVisibility::CollectFeedback(GeometryStream& stream) {
    if (!mAsset||mStream!=&stream||IsDirect3DDeviceRemoved()) return 0;
    const auto serial=GetD3D12CommandRecordingSerial();
    const auto submitted=GetD3D12LastSuccessfulCommandSubmissionSerial();
    const auto stats=GetD3D12FrameConnectionStats();
    if (!serial||stats.completedFenceValue>stats.currentFenceValue) return 0;
    const auto words=(mPages+31u)/32u;
    if (mStableDemand&&mPlacementLanes>1) return CollectStablePlacementFeedback(stream,serial,words);
    std::vector<std::uint32_t> merged;
    std::uint64_t newest=0;
    for (auto& slot:mSlots) {
        if (!slot.feedbackSerial||slot.feedbackSerial>=serial) continue;
        if (!slot.feedbackFence) {
            if (slot.feedbackSerial!=submitted) {slot.feedbackSerial=0;continue;}
            slot.feedbackFence=stats.currentFenceValue;
        }
        if (slot.feedbackFence>stats.completedFenceValue) continue;
        // Only the exact, submitted and completed recording may be mapped.
        // The copied rows contain packed requests, not the full node buffer.
        const D3D12_RANGE range{0,std::size_t(words)*slot.feedbackInstances*4};
        void* raw=nullptr;
        if (SUCCEEDED(slot.feedback->Map(0,&range,&raw))&&raw) {
            const auto* requests=static_cast<const std::uint32_t*>(raw);
            if (!mStableDemand||slot.feedbackSerial>newest) {
                if (mStableDemand||merged.empty()) merged.assign(words,0);
                for (std::uint32_t i=0;i<slot.feedbackInstances;++i)
                    for (std::uint32_t j=0;j<words;++j) merged[j]|=requests[std::size_t(i)*words+j];
                newest=slot.feedbackSerial;
            }
            const D3D12_RANGE noWrites{};
            slot.feedback->Unmap(0,&noWrites);
        }
        slot.feedbackSerial=slot.feedbackFence=0;
    }
    std::vector<std::uint32_t> demand;
    for (std::uint32_t word=0;word<merged.size();++word) {
        auto mask=merged[word];
        unsigned long bit=0;
        while (_BitScanForward(&bit,mask)) {
            const auto p=word*32+bit;
            if (p<mPages) demand.push_back(p);
            mask&=mask-1;
        }
    }
    if (mStableDemand) {
        if (newest) stream.SetFineDemand(mAsset,newest,demand.data(),demand.size());
    } else if (!demand.empty()) stream.RequestFine(mAsset,demand.data(),demand.size());
    return static_cast<std::uint32_t>(demand.size());
}

VisibilityGpuResult GeometryGpuVisibility::Record(ID3D12GraphicsCommandList* cmd,GeometryStream& stream,std::uint64_t asset,
    const StreamFrameView& frame,const VisibilityView* views,std::uint32_t count,const VisibilityCullUnion* cullUnion,
    bool allowFlatResidentLeaf,std::uint32_t placementLane,std::uint32_t activePlacementMask)
{
    if (!mPipeline||!IsD3D12ActiveMainRecordingList(cmd)||!frame||frame.owner!=&stream||frame.asset!=asset||!views||!count||
        count>D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION||frame.recording!=GetD3D12CommandRecordingSerial()||
        placementLane>=mPlacementLanes||!(activePlacementMask&(1u<<placementLane))||activePlacementMask>=(1u<<mPlacementLanes)) return {};
    // For a shared page snapshot collect once before Service, never between
    // placements. The existing singleton path still collects opportunistically.
    if (mPlacementLanes==1) CollectFeedback(stream);
    const auto slotId=PlacementSlotIndex(GetD3D12RecordingCommandSlot(),placementLane,mPlacementLanes,mSlots.size()/mPlacementLanes);
    if (slotId==NoPlacementSlot||mSlots[slotId].recorded==frame.recording) return {};
    const auto hierarchy=stream.Hierarchy(asset);
    if (!hierarchy||hierarchy.wordCount<8||hierarchy.words[1]!=frame.pageCount) return {};
    if (mNodeQueue&&(!frame.blockOffsets||count!=1||hierarchy.words[0]>32u*D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION)) return {};
    const auto layout=MakeVisibilityResultLayout(hierarchy.words[0],frame.pageCount,mSelectedPages,mNodeQueue);
    const auto requests=layout.maskBytes,stride=layout.stride;
    const std::uint64_t validityBytes=mStableDemand&&mPlacementLanes>1?sizeof(std::uint32_t):0;
    const auto feedbackStride=requests+validityBytes;
    if (!hierarchy.words[0]||stride*count>mPerResultBudget||stride*count>MaxRawBytes||feedbackStride*count>mPerFeedbackBudget) return {};
    // Count comes from the exact immutable CPU snapshot uploaded to t1 for
    // this recording, not from earlier readback. Missing pages keep the old cut.
    const bool walkResident=mResidentPipeline&&frame.residentPages==frame.pageCount&&
        stride+std::uint64_t(hierarchy.words[0])*8<=mPerResultBudget;
    for (std::uint32_t i=0;i<count;++i) if (!ValidView(views[i])) return {};
    // This CBV represents the exact model transform for a single placement.
    // Incomplete clip context must not become a partially masked cut.
    D3D12_GPU_VIRTUAL_ADDRESS clipConstants=0;
    if (mEarlyCull) {
        if (count!=1||!cullUnion||!ValidCullUnion(*cullUnion)) return {};
        clipConstants=UploadManager::UploadTransientConstants(cullUnion,sizeof(*cullUnion));
        if (!clipConstants) return {};
    }
    auto& slot=mSlots[slotId];
    const bool flat=allowFlatResidentLeaf&&mNodeQueue&&mEarlyCull&&clipConstants&&
        CanUseFlatResidentLeaf(hierarchy.leafOnly,frame.residentPages,frame.pinnedPages,frame.pageCount);
    if (flat) {
        const auto keyBase=std::uint64_t(hierarchy.words[7])+std::uint64_t(hierarchy.words[0])*3;
        if (keyBase<hierarchy.wordCount&&hierarchy.wordCount-keyBase<=32u*D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) {
            if (!UploadHierarchy(cmd,stream,hierarchy)) return {};
            slot.recorded=frame.recording;
            return {nullptr,mNodes,mPages,1,0,0,frame.recording,asset,&stream,clipConstants,cullUnion->header[0],mInheritViews,
                0,mHierarchy->GetGPUVirtualAddress(),false,true,placementLane};
        }
    }
    if (!slot.result && !FixedBuffer(GetDirect3DDevice(),mPerResultBudget,mPerResultBudget,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON,"IVG.VisibilityResults",L"IVG Visibility Frame Result",slot.result)) return {};
    if (!slot.feedback && !FixedBuffer(GetDirect3DDevice(),mPerFeedbackBudget,mPerFeedbackBudget,D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_COPY_DEST,"IVG.VisibilityFeedback",L"IVG Visibility Feedback",slot.feedback,D3D12_HEAP_TYPE_READBACK)) return {};
    const auto viewBytes=std::uint64_t(count)*sizeof(VisibilityView);
    const auto upload=UploadManager::AllocateTransient(viewBytes,16);
    if (!upload||!UploadHierarchy(cmd,stream,hierarchy)) return {};
    std::memcpy(upload.cpuAddress,views,static_cast<std::size_t>(viewBytes));
    cmd->SetComputeRootSignature(mRoot);
    cmd->SetPipelineState(walkResident?mResidentPipeline:mPipeline);
    cmd->SetComputeRootShaderResourceView(0,mHierarchy->GetGPUVirtualAddress());
    cmd->SetComputeRootShaderResourceView(1,frame.pageTable);
    cmd->SetComputeRootShaderResourceView(2,upload.gpuAddress);
    cmd->SetComputeRootUnorderedAccessView(3,slot.result->GetGPUVirtualAddress());
    if (clipConstants) cmd->SetComputeRootConstantBufferView(5,clipConstants);
    if (!mParallel) cmd->Dispatch(count,1,1);
    else {
        D3D12_RESOURCE_BARRIER order{};
        order.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;order.UAV.pResource=slot.result;
        const auto dispatch=[&](UINT phase,UINT begin,UINT end) {
            if (end<=begin) return;
            const UINT work[]{phase,begin,end};
            cmd->SetComputeRoot32BitConstants(4,_countof(work),work,0);
            cmd->Dispatch((end-begin+63u)/64u,count,1);
            cmd->ResourceBarrier(1,&order);
        };
        const auto levels=mLevelOffsets.size()-1;
        dispatch(0,0,static_cast<UINT>(requests/4));
        for (std::size_t i=0;i<levels;++i) dispatch(1,mLevelOffsets[i],mLevelOffsets[i+1]);
        dispatch(2,0,1);
        for (auto i=levels;i>0;--i) dispatch(3,mLevelOffsets[i-1],mLevelOffsets[i]);
        if (mNodeQueue) dispatch(4,0,1);
    }
    auto readState=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (mNodeQueue) readState|=D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    const auto toRead=InitResourceBarrier(slot.result,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,readState);
    cmd->ResourceBarrier(1,&toRead);
    for (std::uint32_t i=0;i<count;++i) {
        if (validityBytes) cmd->CopyBufferRegion(slot.feedback,i*feedbackStride,slot.result,i*stride,validityBytes);
        cmd->CopyBufferRegion(slot.feedback,i*feedbackStride+validityBytes,slot.result,i*stride+layout.requestOffset,requests);
    }
    slot.feedbackSerial=frame.recording;slot.feedbackFence=0;slot.feedbackInstances=count;
    slot.feedbackPlacementMask=activePlacementMask;
    slot.recorded=frame.recording;
    return {slot.result,mNodes,mPages,count,static_cast<std::uint32_t>(stride),static_cast<std::uint32_t>(layout.selectedPageOffset),
        frame.recording,asset,&stream,clipConstants,clipConstants?cullUnion->header[0]:0u,mInheritViews,
        static_cast<std::uint32_t>(layout.nodeQueueOffset),mNodeQueue?mHierarchy->GetGPUVirtualAddress():0,walkResident,false,placementLane};
}
}
