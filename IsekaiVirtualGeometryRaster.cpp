#include "IsekaiVirtualGeometryRaster.h"
#include "Material.h"
#include "DxrPixelShader.h"

#include <array>
#include <cwchar>
#include <chrono>
#include <future>

ID3D12RootSignature* InitializeIvgMaterialRootSignature(bool,bool);
ID3D12RootSignature* InitializeIvgShadowRootSignature(bool,bool);
ID3D12PipelineState* GenIvgPbrPipeline(ID3D12RootSignature*,GPUProgram*,const StandardPsoDesc&);
ID3D12PipelineState* GenIvgShadowPipeline(ID3D12RootSignature*,GPUProgram*,DXGI_FORMAT,int,float);
ID3D12PipelineState* GenIvgMeshPbrPipeline(ID3D12RootSignature*,D3D12_SHADER_BYTECODE,D3D12_SHADER_BYTECODE,
    D3D12_SHADER_BYTECODE,const StandardPsoDesc&);
ID3D12PipelineState* GenIvgMeshShadowPipeline(ID3D12RootSignature*,D3D12_SHADER_BYTECODE,D3D12_SHADER_BYTECODE,DXGI_FORMAT,int,float);
bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace IsekaiVirtualGeometry {
namespace {
bool CompileVertex(const wchar_t* path,ID3DBlob*& code) {
    if (code) return true;
    ID3DBlob* errors=nullptr;
    const auto hr=D3DCompileFromFile(path,nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,"main","vs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if (errors) { if (FAILED(hr)) std::fprintf(stderr,"[IVG] %ls: %s\n",path,static_cast<const char*>(errors->GetBufferPointer()));errors->Release(); }
    return SUCCEEDED(hr)&&code;
}
bool Eligible(const Material* mat) {
    return mat&&mat->mGPUProgram&&mat->mGPUProgram->mFragmentShader.BytecodeLength&&
        mat->mGPUProgram->mPixelShaderPath==L"Res/gltf_pbr_ps.hlsl"&&
        !mat->mbEnableAlphaBlend&&!mat->mbUseStandardPsoDesc&&mat->GetRootSignature()==Material::mRootSignature&&
        mat->mD3D12_PRIMITIVE_TOPOLOGY_TYPE==D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
}
bool EligibleForColorVariant(const Material& mat,ColorVariant mode) {
    if (mode==ColorVariant::Original||!mat.mbEnableDepthTest||!mat.mbEnableWriteDepth||mat.mbEnableAlphaBlend) return false;
    if ((mode==ColorVariant::Early||mode==ColorVariant::Both)&&!mat.mbIvgOpaqueEarlyDepth) return false;
    if ((mode==ColorVariant::Packed||mode==ColorVariant::Both)&&!mat.mbIvgOpaquePackedOrm) return false;
    return true;
}
const char* ColorVariantLabel(ColorVariant mode) {
    switch (mode) {
    case ColorVariant::Early:return "early";
    case ColorVariant::Packed:return "packed";
    case ColorVariant::Both:return "both";
    default:return "original";
    }
}
bool SupportsMeshTier() {
    auto* device=GetDirect3DDevice();
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 caps{};
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_5};
    return device&&SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7,&caps,sizeof(caps)))&&
        caps.MeshShaderTier>=D3D12_MESH_SHADER_TIER_1&&
        SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&sm,sizeof(sm)))&&sm.HighestShaderModel>=D3D_SHADER_MODEL_6_5;
}
D3D12_SHADER_BYTECODE Dxil(IDxcBlob* code) { return code?D3D12_SHADER_BYTECODE{code->GetBufferPointer(),code->GetBufferSize()}:D3D12_SHADER_BYTECODE{}; }

using WarmupClock=std::chrono::steady_clock;
double WarmupMs(WarmupClock::time_point start) {
    return std::chrono::duration<double,std::milli>(WarmupClock::now()-start).count();
}
struct MeshCompileKey {
    bool passClip{},amplify{},pair{};
    ColorVariant color{};
    bool operator==(const MeshCompileKey& other) const {
        return passClip==other.passClip&&amplify==other.amplify&&pair==other.pair&&color==other.color;
    }
};
struct MeshBytecode {
    Microsoft::WRL::ComPtr<IDxcBlob> pbr,shadow,pixel,variant,pbrAmplify,shadowAmplify;
    double milliseconds{};
    bool Ready(const MeshCompileKey& key) const {
        return pbr&&shadow&&pixel&&(!key.amplify||(pbrAmplify&&shadowAmplify));
    }
};

MeshBytecode CompileMeshBytecode(MeshCompileKey key) {
    const auto start=WarmupClock::now();
    MeshBytecode result;
    constexpr auto source=L"Res/isekai_virtual_geometry_mesh.hlsl";
    const auto pbr=key.pair?L"IVG_MESH_VARIANT=12":key.amplify?L"IVG_MESH_VARIANT=4":key.passClip?L"IVG_MESH_VARIANT=2":L"IVG_MESH_VARIANT=0";
    const auto shadow=key.pair?L"IVG_MESH_VARIANT=13":key.amplify?L"IVG_MESH_VARIANT=5":key.passClip?L"IVG_MESH_VARIANT=3":L"IVG_MESH_VARIANT=1";
    result.pbr=DxrPixelShader::CompileEntry(source,L"ms_6_5",pbr,"IVG mesh PBR");
    result.shadow=DxrPixelShader::CompileEntry(source,L"ms_6_5",shadow,"IVG mesh shadow");
    if (key.amplify) {
        result.pbrAmplify=DxrPixelShader::CompileEntry(source,L"as_6_5",pbr,"IVG amplify PBR",L"amplify");
        result.shadowAmplify=DxrPixelShader::CompileEntry(source,L"as_6_5",shadow,"IVG amplify shadow",L"amplify");
    }
    result.pixel=DxrPixelShader::CompileEntry(L"Res/gltf_pbr_ps.hlsl",L"ps_6_5",nullptr,"IVG mesh pixel");
    if (result.Ready(key)&&key.color!=ColorVariant::Original) {
        const auto definition=key.color==ColorVariant::Early?L"IVG_COLOR_VARIANT=1":
            key.color==ColorVariant::Packed?L"IVG_COLOR_VARIANT=2":L"IVG_COLOR_VARIANT=3";
        result.variant=DxrPixelShader::CompileEntry(L"Res/gltf_pbr_ps.hlsl",L"ps_6_5",definition,"IVG opaque color variant");
    }
    result.milliseconds=WarmupMs(start);
    return result;
}

RasterPreparation AdvanceMeshBytecode(const MeshCompileKey& key,MeshBytecode& ready) {
    // One process-owned job and one completed key. The worker never sees a
    // renderer, device, resource registry or active recording. Releasing a
    // map/raster cannot block on a future, and matching reloads reuse bytecode.
    struct Job { bool tracked{};MeshCompileKey key{};std::future<MeshBytecode> pending;MeshBytecode shaders; };
    static Job job;
    if (job.pending.valid()) {
        if (job.pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return RasterPreparation::Pending;
        try { job.shaders=job.pending.get(); }
        catch (...) { job.shaders={}; }
        std::printf("[IsekaiIvgWarmup] stage=dxc status=%s color=%s compileMs=%.3f shaderVariant=%d\n",
            job.shaders.Ready(job.key)?"ready":"failed",ColorVariantLabel(job.key.color),
            job.shaders.milliseconds,job.shaders.variant?1:0);
    }
    if (!job.tracked||!(job.key==key)) {
        job.key=key;
        job.tracked=true;
        job.shaders={};
        try { job.pending=std::async(std::launch::async,CompileMeshBytecode,key); }
        catch (...) {
            std::printf("[IsekaiIvgWarmup] stage=dxc status=launch_failed color=%s\n",ColorVariantLabel(key.color));
            return RasterPreparation::Failed;
        }
        std::printf("[IsekaiIvgWarmup] stage=dxc status=pending color=%s clip=%d amplify=%d pair=%d\n",
            ColorVariantLabel(key.color),key.passClip?1:0,key.amplify?1:0,key.pair?1:0);
        return RasterPreparation::Pending;
    }
    if (!job.shaders.Ready(key)) return RasterPreparation::Failed;
    ready=job.shaders;
    return RasterPreparation::Ready;
}

bool SamePsoState(const StandardPsoDesc& a,const StandardPsoDesc& b) {
    return a.mVertexLayout==b.mVertexLayout&&a.mTopologyType==b.mTopologyType&&
        a.mEnableDepthTest==b.mEnableDepthTest&&a.mEnableDepthWrite==b.mEnableDepthWrite&&
        a.mEnableAlphaBlend==b.mEnableAlphaBlend&&a.mColorRTFormat==b.mColorRTFormat&&
        a.mDepthFormat==b.mDepthFormat&&a.mCullMode==b.mCullMode&&
        a.mFrontCounterClockwise==b.mFrontCounterClockwise&&a.mIndirectRTFormat==b.mIndirectRTFormat;
}
StandardPsoDesc MakeIvgForwardMaterialState(const Material& mat,const ForwardRenderTargetLayout& layout,bool depthOnly=false) {
    return {StandardVertexLayout::SkinnedPNTTangentBone,mat.mD3D12_PRIMITIVE_TOPOLOGY_TYPE,
        mat.mbEnableDepthTest,mat.mbEnableWriteDepth,false,depthOnly?DXGI_FORMAT_UNKNOWN:layout.formats[0],layout.depthFormat,
        mat.mD3D12_CULL_MODE,mat.mFrontCounterClockwise,!depthOnly&&layout.count==2?layout.formats[1]:DXGI_FORMAT_UNKNOWN};
}
}

GeometryRaster::~GeometryRaster() {
    ReleasePbrPipelines("IVG.PbrPSO");
    DeferredReleaseAndNull(mShadowPso,"IVG.ShadowPSO");
    if (mShadowSignature==mPbrSignature) mShadowSignature=nullptr;
    DeferredReleaseAndNull(mPbrSignature,"IVG.PbrSignature");
    DeferredReleaseAndNull(mShadowSignature,"IVG.ShadowSignature");
    DeferredReleaseAndNull(mPbrRoot,"IVG.PbrRoot");
    DeferredReleaseAndNull(mShadowRoot,"IVG.ShadowRoot");
    if (mShadowVertex) mShadowVertex->Release();
    if (mPbrVertex) mPbrVertex->Release();
    if (mMeshPixel) mMeshPixel->Release();
    if (mVariantPixel) mVariantPixel->Release();
    if (mPbrAmplify) mPbrAmplify->Release();
    if (mShadowAmplify) mShadowAmplify->Release();
    if (mShadowMesh) mShadowMesh->Release();
    if (mPbrMesh) mPbrMesh->Release();
}

RasterPreparation GeometryRaster::AdvanceCreate(bool meshShader,bool passClip,bool amplifyMesh,bool pairBlocks,
    ColorVariant color,bool warmupMeshShaders) {
    if ((pairBlocks&&!amplifyMesh)||(amplifyMesh&&(!meshShader||!passClip))||!GetDirect3DDevice()||IsDirect3DDeviceRemoved())
        return RasterPreparation::Failed;
    if (meshShader&&!SupportsMeshTier()) {
        std::printf("[IVG] mesh unsupported: requires Mesh Shader Tier 1 and shader model 6.5\n");
        return RasterPreparation::Failed;
    }
    mMeshShader=meshShader;
    mColorVariant=meshShader?color:ColorVariant::Original;
    mWarmupScoped=meshShader&&warmupMeshShaders;
    const MeshCompileKey key{passClip,amplifyMesh,pairBlocks,mColorVariant};
    MeshBytecode shaders;
    if (mWarmupScoped) {
        const auto step=AdvanceMeshBytecode(key,shaders);
        if (step!=RasterPreparation::Ready) return step;
    }
    const auto start=mWarmupScoped?WarmupClock::now():WarmupClock::time_point{};
    if (!mPbrRoot) {
        mPbrRoot=InitializeIvgMaterialRootSignature(meshShader,amplifyMesh);
        if (mPbrRoot) RegisterGpuResource(mPbrRoot,GpuResourceCategory::GlobalObject,GpuResourceOwnerKind::FeatureOwned,0,"IVG.PbrRoot");
    }
    if (!mShadowRoot) mShadowRoot=InitializeIvgShadowRootSignature(meshShader,amplifyMesh);
    if (!mPbrRoot||!mShadowRoot) return RasterPreparation::Failed;
    if (meshShader) {
        if (!mWarmupScoped) shaders=CompileMeshBytecode(key);
        if (!shaders.Ready(key)) {
            std::printf("[IVG] mesh DXIL unavailable\n");
            return RasterPreparation::Failed;
        }
        mPbrMesh=shaders.pbr.Detach();mShadowMesh=shaders.shadow.Detach();
        mMeshPixel=shaders.pixel.Detach();mVariantPixel=shaders.variant.Detach();
        mPbrAmplify=shaders.pbrAmplify.Detach();mShadowAmplify=shaders.shadowAmplify.Detach();
        mPbrSignature=GeometryGpuDraw::CreateMeshSignature();
        if (mWarmupScoped) std::printf("[IsekaiIvgWarmup] stage=root_signature status=%s color=%s pipelineMs=%.3f\n",
            mPbrSignature?"ready":"failed",ColorVariantLabel(mColorVariant),WarmupMs(start));
        if (!mPbrSignature) {std::printf("[IVG] mesh indirect signature unavailable\n");return RasterPreparation::Failed;}
        mShadowSignature=mPbrSignature; // signature changes no root arguments, so both passes can share it
        return RasterPreparation::Ready;
    }
    if (!mPbrSignature) mPbrSignature=GeometryGpuDraw::CreateGraphicsSignature(mPbrRoot,6);
    if (!mShadowSignature) mShadowSignature=GeometryGpuDraw::CreateGraphicsSignature(mShadowRoot,4);
    return mPbrSignature&&mShadowSignature&&CompileVertex(L"Res/isekai_virtual_geometry_pbr_vs.hlsl",mPbrVertex)&&
        CompileVertex(L"Res/isekai_virtual_geometry_shadow_vs.hlsl",mShadowVertex)?RasterPreparation::Ready:RasterPreparation::Failed;
}

void GeometryRaster::ReleasePbrPipelines(const char* reason) {
    if (mMeshShader) {
        for (auto& owned:mMeshPbrPipelines) DeferredReleaseAndNull(owned.pso,reason);
        mMeshPbrPipelines.clear();
        for (auto& entry:mMaterials) entry.pso=nullptr;
    } else {
        for (auto& entry:mMaterials) DeferredReleaseAndNull(entry.pso,reason);
    }
}

ID3D12PipelineState* GeometryRaster::GetMeshPbrPipeline(const StandardPsoDesc& state,bool specialized,bool depthOnly) {
    for (const auto& entry:mMeshPbrPipelines)
        if (entry.specialized==specialized&&entry.depthOnly==depthOnly&&SamePsoState(entry.state,state)) return entry.pso;
    const auto start=mWarmupScoped?WarmupClock::now():WarmupClock::time_point{};
    auto& entry=mMeshPbrPipelines.emplace_back();
    entry.state=state;entry.specialized=specialized;entry.depthOnly=depthOnly;
    entry.pso=GenIvgMeshPbrPipeline(mPbrRoot,Dxil(mPbrMesh),depthOnly?D3D12_SHADER_BYTECODE{}:Dxil(specialized?mVariantPixel:mMeshPixel),Dxil(mPbrAmplify),state);
    if (mWarmupScoped) std::printf("[IsekaiIvgWarmup] stage=%s status=%s color=%s pipelineMs=%.3f unique=%zu\n",depthOnly?"forward_depth_pso":"color_pso",
        entry.pso?"ready":"failed",ColorVariantLabel(specialized?mColorVariant:ColorVariant::Original),
        WarmupMs(start),mMeshPbrPipelines.size());
    return entry.pso;
}

bool GeometryRaster::PreparePbr(Material* const* materials,std::uint32_t count,const ForwardRenderTargetLayout& layout) {
    if ((!mMeshShader&&!mPbrVertex)||(mMeshShader&&(!mPbrMesh||!mMeshPixel))||!materials||!count||
        count>IndirectLayout::MaxMaterials||!layout.count||layout.count>2) return false;
    if (mLayout!=layout||mMaterials.size()!=count) {
        ReleasePbrPipelines("IVG.PbrPSO.Resize");
        mMaterials.assign(count,{});mLayout=layout;
        mColorVariantReported=false;
    }
    for (std::uint32_t i=0;i<count;++i) {
        auto* mat=materials[i];
        auto& cached=mMaterials[i];
        if (!Eligible(mat)) return false;
        const auto pso=MakeIvgForwardMaterialState(*mat,layout);
        if (mMeshShader) {
            auto* specialized=mVariantPixel&&EligibleForColorVariant(*mat,mColorVariant)?GetMeshPbrPipeline(pso,true):nullptr;
            auto* selected=specialized?specialized:GetMeshPbrPipeline(pso,false);
            if (cached.material!=mat||cached.pso!=selected) mColorVariantReported=false;
            cached={mat,selected,specialized!=nullptr};
        }
        else {
            if (cached.material==mat&&cached.pso) continue;
            DeferredReleaseAndNull(cached.pso,"IVG.PbrPSO.Replace");
            mColorVariantReported=false;
            cached.material=mat;
            cached.specialized=false;
            GPUProgram program;
            program.mVertexShader={mPbrVertex->GetBufferPointer(),mPbrVertex->GetBufferSize()};
            program.mFragmentShader=mat->mGPUProgram->mFragmentShader;
            cached.pso=GenIvgPbrPipeline(mPbrRoot,&program,pso);
        }
        if (!cached.pso) return false;
    }
    return true;
}

bool GeometryRaster::PrepareShadow(DXGI_FORMAT depth,int bias,float slope) {
    if ((!mMeshShader&&!mShadowVertex)||(mMeshShader&&!mShadowMesh)) return false;
    if (mShadowPso&&depth==mDepth&&bias==mBias&&slope==mSlope) return true;
    const auto start=mWarmupScoped?WarmupClock::now():WarmupClock::time_point{};
    DeferredReleaseAndNull(mShadowPso,"IVG.ShadowPSO.Replace");
    if (mMeshShader) mShadowPso=GenIvgMeshShadowPipeline(mShadowRoot,Dxil(mShadowMesh),Dxil(mShadowAmplify),depth,bias,slope);
    else {
        GPUProgram program;
        program.mVertexShader={mShadowVertex->GetBufferPointer(),mShadowVertex->GetBufferSize()};
        mShadowPso=GenIvgShadowPipeline(mShadowRoot,&program,depth,bias,slope);
    }
    mDepth=depth;mBias=bias;mSlope=slope;
    if (mWarmupScoped) std::printf("[IsekaiIvgWarmup] stage=shadow_pso status=%s pipelineMs=%.3f\n",
        mShadowPso?"ready":"failed",WarmupMs(start));
    return mShadowPso!=nullptr;
}

bool GeometryRaster::DrawPbr(ID3D12GraphicsCommandList* cmd,GeometryGpuDraw& lane,const GeometryGpuDrawFrame& frame,
    D3D12_GPU_VIRTUAL_ADDRESS object,Material* const* materials,std::uint32_t count) const
{
    if (!frame||frame.instances!=1||!object||!materials||count!=mMaterials.size()||!count||!mPbrSignature||
        !lane.CanExecute(cmd,frame,count)) return false;
    // Preflight every material before any GPU draw is queued. All following
    // BindResources calls use these same already-prepared frame snapshots.
    for (std::uint32_t i=0;i<count;++i)
        if (!mMaterials[i].pso||mMaterials[i].material!=materials[i]||!materials[i]->PrepareResources()) return false;
    if (!mMeshShader) cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(mPbrRoot);
    cmd->SetGraphicsRootConstantBufferView(0,object);
    for (std::uint32_t i=0;i<count;++i) {
        cmd->SetPipelineState(mMaterials[i].pso);
        materials[i]->BindResources(cmd);
        lane.ExecuteMaterial(cmd,frame,i,mPbrSignature,5,mMeshShader?6:UINT32_MAX);
    }
    if (mColorVariant!=ColorVariant::Original&&!mColorVariantReported) {
        std::uint32_t specialized=0;
        for (const auto& entry:mMaterials) specialized+=entry.specialized?1u:0u;
        std::printf("[IsekaiIvgColorVariant] requested=%s materials=%u specialized=%u\n",ColorVariantLabel(mColorVariant),count,specialized);
        mColorVariantReported=true;
    }
    return true;
}

bool GeometryRaster::DrawPbrDepth(ID3D12GraphicsCommandList* cmd,GeometryGpuDraw& lane,const GeometryGpuDrawFrame& frame,
    D3D12_GPU_VIRTUAL_ADDRESS object,Material* const* materials,std::uint32_t count,D3D12_CPU_DESCRIPTOR_HANDLE dsv)
{
    if (!cmd||!dsv.ptr||!mMeshShader||!mPbrMesh||!mPbrRoot||!mPbrSignature||mLayout.depthFormat==DXGI_FORMAT_UNKNOWN||
        !frame||frame.instances!=1||!object||!materials||!count||count!=mMaterials.size()||count>IndirectLayout::MaxMaterials||
        !lane.CanExecute(cmd,frame,count)) return false;
    std::array<ID3D12PipelineState*,IndirectLayout::MaxMaterials> pipelines{};
    // Any unavailable or non-opaque material disqualifies the entire cut. No
    // DSV binding or draw has happened, so the caller can use ordinary color.
    for (std::uint32_t i=0;i<count;++i) {
        auto* material=materials[i];
        if (!Eligible(material)||!material->mbIvgOpaqueEarlyDepth||!material->mbEnableDepthTest||!material->mbEnableWriteDepth||
            mMaterials[i].material!=material||!mMaterials[i].pso||!material->PrepareResources()) return false;
        pipelines[i]=GetMeshPbrPipeline(MakeIvgForwardMaterialState(*material,mLayout,true),false,true);
        if (!pipelines[i]) return false;
    }
    cmd->OMSetRenderTargets(0,nullptr,FALSE,&dsv);
    cmd->SetGraphicsRootSignature(mPbrRoot);
    cmd->SetGraphicsRootConstantBufferView(0,object);
    for (std::uint32_t i=0;i<count;++i) {
        cmd->SetPipelineState(pipelines[i]);
        // Identical mesh/amplification code and material lists to DrawPbr;
        // a GPU-rejected cut already has zero indirect dispatch counts.
        lane.ExecuteMaterial(cmd,frame,i,mPbrSignature,5,6);
    }
    return true;
}

bool GeometryRaster::DrawShadow(ID3D12GraphicsCommandList* cmd,GeometryGpuDraw& lane,const GeometryGpuDrawFrame& frame,
    D3D12_GPU_VIRTUAL_ADDRESS light,D3D12_GPU_VIRTUAL_ADDRESS object,std::uint32_t count,std::uint32_t cascade) const
{
    if (!frame||frame.instances!=1||!object||!light||!mShadowSignature||!mShadowPso||!lane.CanExecute(cmd,frame,count)) return false;
    if (!mMeshShader) cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(mShadowRoot);
    cmd->SetGraphicsRootConstantBufferView(0,light);
    cmd->SetGraphicsRootConstantBufferView(1,object);
    cmd->SetPipelineState(mShadowPso);
    if (frame.viewLists) return lane.ExecuteShadowView(cmd,frame,cascade,mShadowSignature,3,4);
    for (std::uint32_t i=0;i<count;++i) lane.ExecuteMaterial(cmd,frame,i,mShadowSignature,3,mMeshShader?4:UINT32_MAX);
    return true;
}
}
