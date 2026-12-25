#include "Direct3D12.h"
#include "IsekaiVirtualGeometryGpuDraw.h"
#include "IsekaiVirtualGeometryPlacement.h"
#include "UploadManager.h"

#include <cstdio>
#include <cstring>
#include <chrono>
#include <future>
#include <optional>
#include <wrl/client.h>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace IsekaiVirtualGeometry {
namespace {
using Microsoft::WRL::ComPtr;
constexpr std::uint32_t GroupSize=32;
constexpr auto ViewCount=GeometryGpuDrawReceipt::ViewCount;
constexpr UINT ViewSampleStride=60;

struct ArgumentAbi { UINT block,instance;D3D12_DRAW_ARGUMENTS draw; };
static_assert(sizeof(ArgumentAbi)==IndirectLayout::ArgumentBytes&&offsetof(ArgumentAbi,draw)==8);

bool IsCurrent(const ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& draw) {
    return draw&&draw.recording==GetD3D12CommandRecordingSerial()&&IsD3D12ActiveMainRecordingList(cmd);
}

using CommandWarmupClock=std::chrono::steady_clock;
double CommandWarmupMs(CommandWarmupClock::time_point start) {
    return std::chrono::duration<double,std::milli>(CommandWarmupClock::now()-start).count();
}
enum CommandFxcFeature : unsigned { PerView=1u, Inherit=2u, NodeQueue=4u, ColorOccluders=8u, ReceiverFootprint=16u };
struct CommandBytecode { ComPtr<ID3DBlob> shader;HRESULT status=E_FAIL;double milliseconds{}; };

CommandBytecode CompileCommandBytecode(unsigned key) {
    const auto start=CommandWarmupClock::now();
    const D3D_SHADER_MACRO defines[]{{"IVG_PER_VIEW_COMMANDS",(key&PerView)?"1":"0"},
        {"IVG_INHERIT_VIEW_MASKS",(key&Inherit)?"1":"0"},{"IVG_NODE_QUEUE",(key&NodeQueue)?"1":"0"},
        {"IVG_COLOR_OCCLUDERS",(key&ColorOccluders)?"1":"0"},{"IVG_RECEIVER_FOOTPRINT",(key&ReceiverFootprint)?"1":"0"},
        {nullptr,nullptr}};
    CommandBytecode result;
    ComPtr<ID3DBlob> error;
    result.status=D3DCompileFromFile(L"Res/isekai_virtual_geometry_commands_cs.hlsl",defines,D3D_COMPILE_STANDARD_FILE_INCLUDE,
        "main","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&result.shader,&error);
    if (FAILED(result.status)) result.shader.Reset();
    result.milliseconds=CommandWarmupMs(start);
    return result;
}

CommandPreparation AdvanceCommandBytecode(unsigned key,ComPtr<ID3DBlob>& ready) {
    // One process job, keyed only by the five FXC defines. It owns no scene
    // or D3D device state; map release never waits on the worker.
    struct Job { bool tracked{};unsigned key{};std::future<CommandBytecode> pending;CommandBytecode result; };
    static Job job;
    if (job.pending.valid()) {
        if (job.pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return CommandPreparation::Pending;
        try { job.result=job.pending.get(); }
        catch (...) { job.result={}; }
        std::printf("[IsekaiIvgWarmup] stage=command_fxc status=%s defines=%u compileMs=%.3f hr=0x%08X\n",
            job.result.shader?"ready":"failed",job.key,job.result.milliseconds,static_cast<unsigned>(job.result.status));
    }
    if (!job.tracked||job.key!=key) {
        job.tracked=true;
        job.key=key;
        job.result={};
        try { job.pending=std::async(std::launch::async,CompileCommandBytecode,key); }
        catch (...) {
            std::printf("[IsekaiIvgWarmup] stage=command_fxc status=launch_failed defines=%u\n",key);
            return CommandPreparation::Failed;
        }
        std::printf("[IsekaiIvgWarmup] stage=command_fxc status=pending defines=%u\n",key);
        return CommandPreparation::Pending;
    }
    if (!job.result.shader) return CommandPreparation::Failed;
    ready=job.result.shader;
    return CommandPreparation::Ready;
}
}

GeometryGpuDraw::~GeometryGpuDraw() {
    for (auto& s:mSlots) {
        DeferredReleaseAndNull(s.data,"IVG.Indirect.Buffer");
        DeferredReleaseAndNull(s.report,"IVG.Indirect.Report");
    }
    DeferredReleaseAndNull(mComputePso,"IVG.Indirect.PSO");
    DeferredReleaseAndNull(mNodeDispatch,"IVG.Indirect.NodeDispatch");
    DeferredReleaseAndNull(mComputeRoot,"IVG.Indirect.Root");
    DeferredReleaseAndNull(mViewQueryHeap,"IVG.Indirect.ViewQueries");
}

bool GeometryGpuDraw::Create(const std::uint32_t* caps,std::uint32_t materials,std::uint64_t totalBudget,
    bool diagnosticReceipt,bool meshDispatch,bool amplifyMesh,bool viewStatistics,bool separateViews,bool inheritViews,bool viewTiming,bool nodeQueue,bool colorOccluders,bool receiverFootprint,
    std::uint32_t placementLanes) {
    return AdvanceCreate(caps,materials,totalBudget,diagnosticReceipt,meshDispatch,amplifyMesh,viewStatistics,separateViews,
        inheritViews,viewTiming,nodeQueue,colorOccluders,receiverFootprint,false,placementLanes)==CommandPreparation::Ready;
}

CommandPreparation GeometryGpuDraw::AdvanceCreate(const std::uint32_t* caps,std::uint32_t materials,std::uint64_t totalBudget,
    bool diagnosticReceipt,bool meshDispatch,bool amplifyMesh,bool viewStatistics,bool separateViews,bool inheritViews,
    bool viewTiming,bool nodeQueue,bool colorOccluders,bool receiverFootprint,bool warmupShader,std::uint32_t placementLanes) {
    auto* device=GetDirect3DDevice();
    const auto frameSlots=GetD3D12CommandSlotCount();
    if (!frameSlots||!placementLanes||placementLanes>MaxPlacementLanes||frameSlots>UINT32_MAX/(2*ViewCount*placementLanes))
        return CommandPreparation::Failed;
    const auto slots=frameSlots*placementLanes;
    // Share one pipeline and divide the existing indirect budget among its
    // frame/placement buffers; adding a placement never expands that budget.
    const auto perSlotBudget=PlacementSlotBudget(totalBudget,placementLanes,frameSlots);
    if ((amplifyMesh&&!meshDispatch)||(inheritViews&&!separateViews)||(nodeQueue&&!inheritViews)||((colorOccluders||receiverFootprint)&&!nodeQueue)||(viewStatistics&&viewTiming)||!device||mComputePso||IsDirect3DDeviceRemoved()||
        !BuildIndirectLayout(caps,materials,perSlotBudget,mLayout,meshDispatch,diagnosticReceipt&&viewStatistics)) return CommandPreparation::Failed;
    mPerSlotBudget=perSlotBudget;
    if (separateViews&&(!amplifyMesh||!BuildShadowWorkLayout(mLayout,ViewCount-1,mPerSlotBudget,mShadowLayout))) return CommandPreparation::Failed;
    const unsigned key=(separateViews?PerView:0u)|(inheritViews?Inherit:0u)|(nodeQueue?NodeQueue:0u)|
        (colorOccluders?ColorOccluders:0u)|(receiverFootprint?ReceiverFootprint:0u);
    ComPtr<ID3DBlob> shader;
    if (warmupShader) {
        const auto step=AdvanceCommandBytecode(key,shader);
        if (step!=CommandPreparation::Ready) return step;
    }
    const auto rootStart=warmupShader?CommandWarmupClock::now():CommandWarmupClock::time_point{};
    D3D12_ROOT_PARAMETER p[12]{};
    for (UINT i=0;i<6;++i) {
        p[i].ParameterType=i<4?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        p[i].Descriptor.ShaderRegister=i<4?i:i-4;
    }
    p[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[6].Constants.Num32BitValues=nodeQueue?15u:separateViews?13u:10u; // Work b0
    p[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[7].Descriptor.ShaderRegister=1;
    p[7].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    for (UINT i=8;i<10;++i) {
        p[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[i].Descriptor.ShaderRegister=i-4;
        p[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    }
    p[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[10].Descriptor.ShaderRegister=2;
    p[10].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    p[11].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[11].Descriptor.ShaderRegister=3;
    p[11].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters=receiverFootprint?12u:colorOccluders?11u:nodeQueue?10u:separateViews?8u:7u;desc.pParameters=p;
    ComPtr<ID3DBlob> rs,error;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
    const auto serialized=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&rs,&error);
    const auto rootStatus=FAILED(serialized)?serialized:
        device->CreateRootSignature(0,rs->GetBufferPointer(),rs->GetBufferSize(),IID_PPV_ARGS(&root));
    const auto rootMs=warmupShader?CommandWarmupMs(rootStart):0.0;
    if (FAILED(rootStatus)) {
        if (warmupShader) std::printf("[IsekaiIvgWarmup] stage=command_pso status=root_failed defines=%u rootMs=%.3f hr=0x%08X\n",
            key,rootMs,static_cast<unsigned>(rootStatus));
        return CommandPreparation::Failed;
    }
    if (!warmupShader) shader=CompileCommandBytecode(key).shader;
    if (!shader) return CommandPreparation::Failed;
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
    compute.pRootSignature=root.Get();compute.CS={shader->GetBufferPointer(),shader->GetBufferSize()};
    const auto psoStart=warmupShader?CommandWarmupClock::now():CommandWarmupClock::time_point{};
    const auto psoStatus=device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&pso));
    if (warmupShader) std::printf("[IsekaiIvgWarmup] stage=command_pso status=%s defines=%u rootMs=%.3f pipelineMs=%.3f hr=0x%08X\n",
        SUCCEEDED(psoStatus)?"ready":"failed",key,rootMs,CommandWarmupMs(psoStart),static_cast<unsigned>(psoStatus));
    if (FAILED(psoStatus)) return CommandPreparation::Failed;
    if (nodeQueue) {
        D3D12_INDIRECT_ARGUMENT_DESC argument{};
        argument.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        D3D12_COMMAND_SIGNATURE_DESC spec{};
        spec.ByteStride=sizeof(D3D12_DISPATCH_ARGUMENTS);spec.NumArgumentDescs=1;spec.pArgumentDescs=&argument;
        if (FAILED(device->CreateCommandSignature(&spec,nullptr,IID_PPV_ARGS(&mNodeDispatch)))) return CommandPreparation::Failed;
        RegisterGpuResource(mNodeDispatch,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.Indirect.NodeDispatch");
    }
    mSlots.resize(slots);mPlacementLanes=placementLanes;mComputeRoot=root.Detach();mComputePso=pso.Detach();
    mDiagnostic=diagnosticReceipt;mAmplifyMesh=amplifyMesh;mInheritViews=inheritViews;mColorOccluders=colorOccluders;
    mReceiverFootprint=receiverFootprint;
    mReportHeaderBytes=(mLayout.meshDispatchBase||mLayout.scannedPageCounter)?mLayout.argumentBase:IndirectLayout::HeaderBytes;
    mCommandReportBytes=mReportHeaderBytes+(separateViews?(ViewCount-1)*ShadowWorkLayout::HeaderBytes:0);
    mReportBytes=mCommandReportBytes;
    if (viewStatistics) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS9 features{};
        D3D12_QUERY_HEAP_DESC queries{};
        queries.Type=D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS1;queries.Count=slots*ViewCount;
        if (meshDispatch&&mDiagnostic&&SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS9,&features,sizeof(features)))&&
            features.MeshShaderPipelineStatsSupported&&SUCCEEDED(device->CreateQueryHeap(&queries,IID_PPV_ARGS(&mViewQueryHeap)))) {
            mViewReportStride=sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS1);
            D3D12_FEATURE_DATA_D3D12_OPTIONS12 detail{};
            const auto mode=SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12,&detail,sizeof(detail)))?
                detail.MSPrimitivesPipelineStatisticIncludesCulledPrimitives:D3D12_TRI_STATE_UNKNOWN;
            std::printf("[IVG] viewWorkSupport=1 sampleStride=%u msPrimitivesIncludesCulled=%d\n",ViewSampleStride,static_cast<int>(mode));
            RegisterGpuResource(mViewQueryHeap,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::Temporary,0,"IVG.Indirect.ViewQueries");
        } else std::printf("[IVG] viewWorkSupport=0\n");
    }
    if (viewTiming) {
        auto* queue=GetDirect3DCommandQueue();
        UINT64 freq=0;
        D3D12_QUERY_HEAP_DESC queries{};
        queries.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;queries.Count=slots*ViewCount*2;
        if (mDiagnostic&&queue&&SUCCEEDED(queue->GetTimestampFrequency(&freq))&&freq&&
            SUCCEEDED(device->CreateQueryHeap(&queries,IID_PPV_ARGS(&mViewQueryHeap)))) {
            mTimestampFrequency=freq;mViewReportStride=sizeof(UINT64)*2;
            RegisterGpuResource(mViewQueryHeap,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::Temporary,0,"IVG.Indirect.ViewTimeQueries");
        }
        std::printf("[IVG] viewTimeSupport=%d sampleStride=%u frequencyHz=%llu\n",mTimestampFrequency?1:0,
            ViewSampleStride,static_cast<unsigned long long>(mTimestampFrequency));
    }
    if (mViewQueryHeap) {
        mViewReportOffset=(mCommandReportBytes+7u)&~std::uint64_t{7};
        mReportBytes=mViewReportOffset+ViewCount*mViewReportStride;
    }
    RegisterGpuResource(mComputeRoot,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.Indirect.Root");
    RegisterGpuResource(mComputePso,GpuResourceCategory::PipelineState,GpuResourceOwnerKind::FeatureOwned,0,"IVG.Indirect.PSO");
    return CommandPreparation::Ready;
}

std::size_t GeometryGpuDraw::FindSlot(int physicalSlot,std::uint32_t placementLane) const noexcept {
    return PlacementSlotIndex(physicalSlot,placementLane,mPlacementLanes,mSlots.size()/mPlacementLanes);
}

bool GeometryGpuDraw::CollectReceipt(GeometryGpuDrawReceipt& out,std::uint32_t placementLane) {
    out={};
    if (!mDiagnostic||placementLane>=mPlacementLanes||IsDirect3DDeviceRemoved()) return false;
    const auto serial=GetD3D12CommandRecordingSerial();
    const auto submitted=GetD3D12LastSuccessfulCommandSubmissionSerial();
    const auto stamps=GetD3D12FrameConnectionStats();
    if (!serial||stamps.completedFenceValue>stamps.currentFenceValue) return false;
    for (std::size_t i=placementLane;i<mSlots.size();i+=mPlacementLanes) {
        auto& s=mSlots[i];
        if (!s.reportSerial||s.reportSerial>=serial) continue;
        if (!s.reportFence) {
            if (mPlacementLanes>1) {
                s.reportFence=GetD3D12CompletedMainSubmissionFenceForSlot(static_cast<int>(i/mPlacementLanes),s.reportSerial);
                if (!s.reportFence) continue;
            } else {
                if (s.reportSerial!=submitted) {s.reportSerial=0;continue;}
                s.reportFence=stamps.currentFenceValue;
            }
        }
        if (s.reportFence>stamps.completedFenceValue) continue;
        const auto measuredViews=s.duplicateView?0u:s.measuredViews;
        const D3D12_RANGE read{0,static_cast<SIZE_T>(measuredViews?mReportBytes:mCommandReportBytes)};
        void* raw=nullptr;
        if (SUCCEEDED(s.report->Map(0,&read,&raw))&&raw) {
            const auto* words=static_cast<const std::uint32_t*>(raw);
            if (s.reportSerial>out.recording&&words[2]<=1&&words[3]==0) {
                const bool legacy=words[2]!=0;
                std::uint32_t groups=0,nonempty=0;
                bool valid=true;
                if (mLayout.meshDispatchBase) for (std::size_t i=0;i<mLayout.buckets.size();++i) {
                    const auto* dispatch=words+mLayout.meshDispatchBase/4+i*(IndirectLayout::MeshDispatchRecordBytes/4);
                    const auto blocks=words[IndirectLayout::HeaderBytes/4+i];
                    valid=valid&&dispatch[1]==1&&dispatch[2]==1&&dispatch[3]==(blocks!=0?1u:0u)&&
                        (blocks?dispatch[0]>0&&dispatch[0]<=blocks:dispatch[0]==0)&&
                        (mAmplifyMesh||dispatch[0]==blocks);
                    groups+=dispatch[0];nonempty+=dispatch[3];
                }
                if (valid&&nonempty==words[1]) {
                    out={s.reportSerial,s.reportFence,legacy?0:words[4],legacy?0:words[5],
                        legacy?0:nonempty,legacy?0:groups,legacy};
                    if (mLayout.scannedPageCounter) {
                        out.pageWorkMeasured=true;
                        out.scannedPages=words[mLayout.scannedPageCounter/4];
                    }
                    const auto* gpu=static_cast<const unsigned char*>(raw);
                    if (!legacy&&s.viewLists) {
                        out.commandViews=s.viewLists;
                        out.commandWork[0]={words[4],words[5],groups,nonempty};
                        for (UINT view=1;view<s.viewLists;++view) {
                            const auto* shadow=words+(mReportHeaderBytes+(view-1)*ShadowWorkLayout::HeaderBytes)/4;
                            const auto blockCount=shadow[0],groupCount=shadow[4];
                            const auto ok=blockCount<=mShadowLayout.capacity&&groupCount==(blockCount+31)/32&&
                                shadow[5]==1&&shadow[6]==1&&shadow[7]==(groupCount?1u:0u)&&
                                (blockCount?shadow[1]>=blockCount:shadow[1]==0);
                            if (!ok) {out={};break;}
                            out.commandWork[view]={blockCount,shadow[1],groupCount,shadow[7]};
                        }
                    }
                    if (!legacy) for (UINT i=0;i<ViewCount;++i) if (measuredViews&(1u<<i)) {
                        const auto* view=gpu+mViewReportOffset+i*mViewReportStride;
                        if (mTimestampFrequency) {
                            UINT64 ticks[2]{};
                            std::memcpy(ticks,view,sizeof(ticks));
                            if (ticks[1]<ticks[0]) continue;
                            out.timestamps=true;
                            out.viewGpuMilliseconds[i]=double(ticks[1]-ticks[0])*1000.0/mTimestampFrequency;
                        } else {
                            D3D12_QUERY_DATA_PIPELINE_STATISTICS1 counts{};
                            std::memcpy(&counts,view,sizeof(counts));
                            out.viewWork[i]={counts.ASInvocations,counts.MSInvocations,counts.MSPrimitives,counts.PSInvocations};
                        }
                        out.measuredViews|=1u<<i;
                    }
                }
            }
            const D3D12_RANGE noWrites{};s.report->Unmap(0,&noWrites);
        }
        s.reportSerial=s.reportFence=0;
    }
    return out.recording!=0;
}

bool GeometryGpuDraw::RetainedInputs::Equals(const RetainedInputs& other) const noexcept {
    return owner==other.owner&&asset==other.asset&&uploads==other.uploads&&storage==other.storage&&
        hierarchy==other.hierarchy&&offsets==other.offsets&&
        std::memcmp(&clip,&other.clip,sizeof(clip))==0&&std::memcmp(&walls,&other.walls,sizeof(walls))==0&&
        std::memcmp(&receiver,&other.receiver,sizeof(receiver))==0;
}

GeometryGpuDrawFrame GeometryGpuDraw::Record(ID3D12GraphicsCommandList* cmd,const StreamFrameView& pages,const VisibilityGpuResult& v,
    const OpaqueWallConstants* walls,const ReceiverCullConstants* receiver,const VisibilityCullUnion* exactClip) {
    if (!mComputePso||!IsD3D12ActiveMainRecordingList(cmd)||!pages||!v||pages.owner!=v.owner||pages.asset!=v.asset||
        pages.recording!=GetD3D12CommandRecordingSerial()||v.recording!=pages.recording||v.pages!=pages.pageCount) return {};
    constexpr UINT maxGroups=D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
    const bool nodeQueue=mNodeDispatch!=nullptr;
    const bool flat=v.flatResidentLeaf;
    const auto layout=MakeVisibilityResultLayout(v.nodes,v.pages,v.selectedPageOffset!=0,nodeQueue);
    if (flat ? (!nodeQueue||v.buffer||v.strideBytes||v.selectedPageOffset||v.nodeQueueOffset||v.instances!=1) :
        (v.strideBytes!=layout.stride||v.selectedPageOffset!=layout.selectedPageOffset||v.nodeQueueOffset!=layout.nodeQueueOffset)) return {};
    const bool separateViews=mShadowLayout.bytes!=0;
    if (v.inheritedViews!=mInheritViews) return {};
    if (separateViews&&(!v.clipConstants||v.clipViews<2||v.clipViews>ViewCount||(!v.selectedPageOffset&&!nodeQueue))) return {};
    if ((mLayout.meshDispatchBase&&v.instances!=1)||v.instances>maxGroups||v.pages>maxGroups*GroupSize||std::uint64_t(v.instances)*v.pages*315*124>UINT32_MAX||
        (!flat&&std::uint64_t(v.instances)*v.strideBytes>v.buffer->GetDesc().Width)) return {};
    const auto hierarchy=pages.owner->Hierarchy(pages.asset);
    if (!hierarchy||hierarchy.materials!=mLayout.buckets.size()||hierarchy.words[0]!=v.nodes||hierarchy.words[1]!=v.pages) return {};
    if (flat&&(!separateViews||!CanUseFlatResidentLeaf(hierarchy.leafOnly,pages.residentPages,pages.pinnedPages,pages.pageCount))) return {};
    std::uint32_t blockCount=0;
    if (nodeQueue) {
        if (!pages.blockOffsets||!v.indexedHierarchy||v.instances!=1||hierarchy.wordCount<8) return {};
        const auto end=std::uint64_t(hierarchy.words[7])+std::uint64_t(v.nodes)*3;
        if (end>=hierarchy.wordCount||hierarchy.wordCount-end>(1u<<22)) return {};
        blockCount=static_cast<std::uint32_t>(hierarchy.wordCount-end);
        if (flat&&blockCount>maxGroups*GroupSize) return {};
    }
    static constexpr OpaqueWallConstants noWalls{};
    static constexpr ReceiverCullConstants noReceiver{};
    const auto* effectiveWalls=mColorOccluders&&flat&&walls&&walls->header[0]<=OpaqueWallConstants::MaxWalls?walls:&noWalls;
    const auto* effectiveReceiver=mReceiverFootprint&&flat&&receiver?receiver:&noReceiver;
    const int physicalSlot=GetD3D12RecordingCommandSlot();
    const auto slotId=FindSlot(physicalSlot,v.placementLane);
    if (slotId==NoPlacementSlot) return {};
    auto& slot=mSlots[slotId];
    if (slot.recorded==pages.recording) return {};
    if (!slot.data) {
        auto* device=GetDirect3DDevice();
        if (!device) return {};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=separateViews?mShadowLayout.bytes:mLayout.bytes;d.Height=1;
        d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        const auto info=device->GetResourceAllocationInfo(0,1,&d);
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        if (!info.SizeInBytes||info.SizeInBytes>mPerSlotBudget||FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&slot.data)))) return {};
        RegisterGpuResource(slot.data,GpuResourceCategory::Buffer,GpuResourceOwnerKind::FeatureOwned,info.SizeInBytes,"IVG.Indirect.Buffer");
    }
    if (mDiagnostic&&!slot.report) {
        auto* device=GetDirect3DDevice();
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=mReportBytes;d.Height=1;
        d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_READBACK);
        if (device&&SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&slot.report)))) {
            const auto info=device->GetResourceAllocationInfo(0,1,&d);
            RegisterGpuResource(slot.report,GpuResourceCategory::Buffer,GpuResourceOwnerKind::Temporary,info.SizeInBytes,"IVG.Indirect.Report");
        }
    }
    auto readState=D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    if (slot.report) readState|=D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (mLayout.meshDispatchBase) readState|=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    const auto registerCurrentRecording=[&](bool wasReused) {
        if (slot.report) {
            cmd->CopyBufferRegion(slot.report,0,slot.data,0,mReportHeaderBytes);
            if (separateViews) for (UINT view=1;view<v.clipViews;++view) {
                cmd->CopyBufferRegion(slot.report,mReportHeaderBytes+(view-1)*ShadowWorkLayout::HeaderBytes,
                    slot.data,mShadowLayout.start+(view-1)*mShadowLayout.stride,ShadowWorkLayout::HeaderBytes);
            }
            slot.reportSerial=pages.recording;slot.reportFence=0;
        }
        slot.measuredViews=slot.begunViews=slot.endedViews=0;slot.duplicateView=false;
        slot.recorded=pages.recording;
        slot.viewLists=separateViews?v.clipViews:0u;
        return GeometryGpuDrawFrame{slot.data,pages.storage,pages.recording,v.instances,slot.viewLists,wasReused,v.placementLane};
    };
    // Ready pinned pages cannot be relocated or evicted within an archive's
    // lifetime. Snapshot still binds the current table and protects page use.
    // Never retain transient constant/table addresses or a previous draw frame.
    const bool retain=flat&&exactClip&&exactClip->header[0]==v.clipViews&&slot.report&&!IsDirect3DDeviceRemoved();
    std::optional<RetainedInputs> current;
    if (retain) {
        current.emplace(RetainedInputs{pages.owner,pages.asset,pages.uploadsRecorded,pages.storage,v.indexedHierarchy,pages.blockOffsets,
            *exactClip,*effectiveWalls,*effectiveReceiver});
        if (slot.retainedRecording&&current->Equals(slot.retained)) {
            if (!slot.retainedFence) {
                const auto fence=GetD3D12CompletedMainSubmissionFenceForSlot(physicalSlot,slot.retainedRecording);
                if (fence) {
                    const D3D12_RANGE check{2*sizeof(std::uint32_t),4*sizeof(std::uint32_t)};
                    void* mapped=nullptr;
                    if (SUCCEEDED(slot.report->Map(0,&check,&mapped))&&mapped) {
                        const auto* words=static_cast<const std::uint32_t*>(mapped);
                        if (words[2]==0&&words[3]==0) slot.retainedFence=fence; // native non-legacy predicate and no overflow
                        const D3D12_RANGE noWrites{};
                        slot.report->Unmap(0,&noWrites);
                    }
                }
            }
            if (slot.retainedFence) {
                // A completed DIRECT submission decays this buffer to COMMON.
                // This recording reads both the arguments and mesh cut data.
                const auto toRead=InitResourceBarrier(slot.data,D3D12_RESOURCE_STATE_COMMON,readState);
                cmd->ResourceBarrier(1,&toRead);
                return registerCurrentRecording(true);
            }
        }
    }
    D3D12_GPU_VIRTUAL_ADDRESS wallView=0,receiverView=0;
    if (mColorOccluders) {
        wallView=UploadManager::UploadTransientConstants(effectiveWalls,sizeof(*effectiveWalls));
        if (!wallView) return {};
    }
    if (mReceiverFootprint) {
        receiverView=UploadManager::UploadTransientConstants(effectiveReceiver,sizeof(*effectiveReceiver));
        if (!receiverView) return {};
    }
    const auto bytes=mLayout.buckets.size()*sizeof(IndirectBucket);
    const auto upload=UploadManager::AllocateTransient(bytes,16);
    if (!upload) return {};
    std::memcpy(upload.cpuAddress,mLayout.buckets.data(),bytes);
    const auto addr=slot.data->GetGPUVirtualAddress();
    cmd->SetComputeRootSignature(mComputeRoot);
    cmd->SetPipelineState(mComputePso);
    cmd->SetComputeRootShaderResourceView(0,pages.storage);
    cmd->SetComputeRootShaderResourceView(1,pages.pageTable);
    // The flat phase never reads t2. Bind a live resource nonetheless so the
    // shared root signature has a valid descriptor for every branch.
    cmd->SetComputeRootShaderResourceView(2,flat?v.indexedHierarchy:v.buffer->GetGPUVirtualAddress());
    cmd->SetComputeRootShaderResourceView(3,upload.gpuAddress);
    cmd->SetComputeRootUnorderedAccessView(4,addr+mLayout.argumentBase);
    cmd->SetComputeRootUnorderedAccessView(5,addr);
    const auto materials=static_cast<UINT>(mLayout.buckets.size());
    const UINT work[]{v.pages,v.nodes,v.strideBytes,materials,v.instances,0,mLayout.meshDispatchBase,mAmplifyMesh?1u:0u,
        v.selectedPageOffset,mLayout.scannedPageCounter,mShadowLayout.start,mShadowLayout.stride,mShadowLayout.capacity,v.nodeQueueOffset,blockCount};
    cmd->SetComputeRoot32BitConstants(6,nodeQueue?15u:separateViews?13u:10u,work,0);
    if (separateViews) cmd->SetComputeRootConstantBufferView(7,v.clipConstants);
    if (nodeQueue) {
        cmd->SetComputeRootShaderResourceView(8,v.indexedHierarchy);
        cmd->SetComputeRootShaderResourceView(9,pages.blockOffsets);
    }
    if (wallView) cmd->SetComputeRootConstantBufferView(10,wallView);
    else if (receiverView) cmd->SetComputeRootConstantBufferView(10,v.clipConstants); // unused b2 in receiver-only variant
    if (receiverView) cmd->SetComputeRootConstantBufferView(11,receiverView);
    cmd->Dispatch((materials+6+GroupSize-1)/GroupSize,1,1);
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;uav.UAV.pResource=slot.data;
    cmd->ResourceBarrier(1,&uav);
    cmd->SetComputeRoot32BitConstant(6,flat?3u:1u,5);
    if (flat) cmd->Dispatch((blockCount+GroupSize-1)/GroupSize,1,1);
    else if (nodeQueue) cmd->ExecuteIndirect(mNodeDispatch,1,v.buffer,std::uint64_t(v.nodeQueueOffset)+4,nullptr,0);
    else cmd->Dispatch((v.pages+GroupSize-1)/GroupSize,v.instances,1);
    cmd->ResourceBarrier(1,&uav);
    cmd->SetComputeRoot32BitConstant(6,2,5);
    cmd->Dispatch((materials+GroupSize-1)/GroupSize,1,1);
    const auto toDraw=InitResourceBarrier(slot.data,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,readState);
    cmd->ResourceBarrier(1,&toDraw);
    slot.retainedRecording=retain?pages.recording:0;
    slot.retainedFence=0;
    if (current) slot.retained=*current;
    return registerCurrentRecording(false);
}

ID3D12CommandSignature* GeometryGpuDraw::CreateGraphicsSignature(ID3D12RootSignature* root,std::uint32_t rootConstantIndex) {
    auto* device=GetDirect3DDevice();
    if (!device||!root||IsDirect3DDeviceRemoved()) return nullptr;
    D3D12_INDIRECT_ARGUMENT_DESC args[2]{};
    args[0].Type=D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
    args[0].Constant.RootParameterIndex=rootConstantIndex;
    args[0].Constant.Num32BitValuesToSet=2;
    args[1].Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
    const D3D12_COMMAND_SIGNATURE_DESC d{sizeof(ArgumentAbi),_countof(args),args,0};
    ID3D12CommandSignature* signature=nullptr;
    if (FAILED(device->CreateCommandSignature(&d,root,IID_PPV_ARGS(&signature)))) return nullptr;
    RegisterGpuResource(signature,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.GraphicsIndirect");
    return signature;
}

ID3D12CommandSignature* GeometryGpuDraw::CreateMeshSignature() {
    auto* device=GetDirect3DDevice();
    if (!device||IsDirect3DDeviceRemoved()) return nullptr;
    static_assert(sizeof(D3D12_DISPATCH_MESH_ARGUMENTS)==IndirectLayout::MeshDispatchRecordBytes-4);
    D3D12_INDIRECT_ARGUMENT_DESC arg{};
    arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH;
    const D3D12_COMMAND_SIGNATURE_DESC d{sizeof(D3D12_DISPATCH_MESH_ARGUMENTS),1,&arg,0};
    ID3D12CommandSignature* signature=nullptr;
    if (FAILED(device->CreateCommandSignature(&d,nullptr,IID_PPV_ARGS(&signature)))) return nullptr;
    RegisterGpuResource(signature,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.MeshIndirect");
    return signature;
}

bool GeometryGpuDraw::ExecuteMaterial(ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& draw,std::uint32_t material,
    ID3D12CommandSignature* signature,std::uint32_t pageRootIndex,std::uint32_t meshCutRootIndex) const
{
    if (material>=mLayout.buckets.size()||!signature||(mLayout.meshDispatchBase!=0)!=(meshCutRootIndex!=UINT32_MAX)||
        !CanExecute(cmd,draw,static_cast<std::uint32_t>(mLayout.buckets.size()))) return false;
    const auto& b=mLayout.buckets[material];
    if (!b.capacity) return true; // unused material; emit kernel rejects if anything needs it
    cmd->SetGraphicsRootShaderResourceView(pageRootIndex,draw.pageMemory);
    const auto listOffset=mLayout.argumentBase+b.byteOffset;
    if (mLayout.meshDispatchBase) {
        const auto record=mLayout.meshDispatchBase+material*IndirectLayout::MeshDispatchRecordBytes;
        cmd->SetGraphicsRootShaderResourceView(meshCutRootIndex,draw.commands->GetGPUVirtualAddress()+listOffset);
        cmd->ExecuteIndirect(signature,1,draw.commands,record,draw.commands,record+sizeof(D3D12_DISPATCH_MESH_ARGUMENTS));
    } else cmd->ExecuteIndirect(signature,b.capacity,draw.commands,listOffset,draw.commands,IndirectLayout::HeaderBytes+material*4);
    return true;
}

bool GeometryGpuDraw::ExecuteShadowView(ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& draw,std::uint32_t cascade,
    ID3D12CommandSignature* signature,std::uint32_t pageRootIndex,std::uint32_t meshCutRootIndex) const {
    if (!signature||!mShadowLayout.bytes||draw.viewLists<2||cascade>=draw.viewLists-1||
        !CanExecute(cmd,draw,static_cast<std::uint32_t>(mLayout.buckets.size()))) return false;
    const auto base=mShadowLayout.start+std::uint64_t(cascade)*mShadowLayout.stride;
    const auto dispatch=base+ShadowWorkLayout::DispatchOffset;
    cmd->SetGraphicsRootShaderResourceView(pageRootIndex,draw.pageMemory);
    cmd->SetGraphicsRootShaderResourceView(meshCutRootIndex,draw.commands->GetGPUVirtualAddress()+base+ShadowWorkLayout::HeaderBytes);
    // Count zero is intentional for a valid, empty cascade: no AS/MS invocation.
    cmd->ExecuteIndirect(signature,1,draw.commands,dispatch,draw.commands,dispatch+sizeof(D3D12_DISPATCH_MESH_ARGUMENTS));
    return true;
}

bool GeometryGpuDraw::BeginViewWork(ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& draw,std::uint32_t view) {
    if (!mViewQueryHeap||view>=ViewCount||draw.recording%ViewSampleStride!=0||
        !CanExecute(cmd,draw,static_cast<std::uint32_t>(mLayout.buckets.size()))) return false;
    const auto slotId=FindSlot(GetD3D12RecordingCommandSlot(),draw.placementLane);
    auto& slot=mSlots[slotId];
    if (!slot.report||slot.reportSerial!=draw.recording) return false;
    const auto bit=1u<<view;
    if (slot.begunViews&bit) {slot.duplicateView=true;return false;}
    slot.begunViews|=bit;
    const auto query=static_cast<UINT>(slotId)*ViewCount+view;
    if (mTimestampFrequency) cmd->EndQuery(mViewQueryHeap,D3D12_QUERY_TYPE_TIMESTAMP,query*2);
    else cmd->BeginQuery(mViewQueryHeap,D3D12_QUERY_TYPE_PIPELINE_STATISTICS1,query);
    return true;
}

void GeometryGpuDraw::EndViewWork(ID3D12GraphicsCommandList* cmd,std::uint32_t view,bool drew,std::uint32_t placementLane) {
    // Called in the same scope only after BeginViewWork opens the query.
    if (!mViewQueryHeap||view>=ViewCount||!IsD3D12ActiveMainRecordingList(cmd)) return;
    const auto slotId=FindSlot(GetD3D12RecordingCommandSlot(),placementLane);
    if (slotId==NoPlacementSlot) return;
    auto& slot=mSlots[slotId];
    const auto bit=1u<<view;
    if (slot.reportSerial!=GetD3D12CommandRecordingSerial()||!(slot.begunViews&bit)||(slot.endedViews&bit)) return;
    slot.endedViews|=bit;
    const auto query=static_cast<UINT>(slotId)*ViewCount+view;
    const bool timing=mTimestampFrequency!=0;
    const auto type=timing?D3D12_QUERY_TYPE_TIMESTAMP:D3D12_QUERY_TYPE_PIPELINE_STATISTICS1;
    cmd->EndQuery(mViewQueryHeap,type,timing?query*2+1:query);
    if (!drew) return;
    cmd->ResolveQueryData(mViewQueryHeap,type,timing?query*2:query,timing?2:1,slot.report,
        mViewReportOffset+view*mViewReportStride);
    slot.measuredViews|=bit;
}

bool GeometryGpuDraw::CanExecute(ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& draw,std::uint32_t materials) const {
    if (!IsCurrent(cmd,draw)||materials!=mLayout.buckets.size()) return false;
    const auto slot=FindSlot(GetD3D12RecordingCommandSlot(),draw.placementLane);
    return slot!=NoPlacementSlot&&mSlots[slot].recorded==draw.recording&&
        mSlots[slot].data==draw.commands&&mSlots[slot].viewLists==draw.viewLists;
}

LegacyGeometryScope::LegacyGeometryScope(ID3D12GraphicsCommandList* cmd,const GeometryGpuDrawFrame& frame) {
    if (IsCurrent(cmd,frame)) {
        mCmd=cmd;
        mCmd->SetPredication(frame.commands,IndirectLayout::LegacyPredicate,D3D12_PREDICATION_OP_EQUAL_ZERO);
    }
}
LegacyGeometryScope::~LegacyGeometryScope() {
    if (mCmd) mCmd->SetPredication(nullptr,0,D3D12_PREDICATION_OP_EQUAL_ZERO);
}
}
