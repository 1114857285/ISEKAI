/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "SSAORenderer.h"
#include "AoAuditLog.h"
#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "DescriptorAllocator.h"
#include "FrameResources.h"
#include "UploadManager.h"

#include <cstdint>
#include <cerrno>
#include <cwchar>

static const char* SsaoStageName(SSAOFaultStage stage) {
    switch (stage) {
    case SSAOFaultStage::Prepare: return "prepare";
    case SSAOFaultStage::Raw: return "raw";
    case SSAOFaultStage::Blur: return "blur";
    default: return "none";
    }
}
static SSAOOneShotFault& SsaoFaultInjection() {
    static SSAOOneShotFault fault = [] {
        wchar_t stageText[16] = {}, afterText[32] = {};
        const DWORD stageLength = GetEnvironmentVariableW(L"DX12_SSAO_FAIL_ONCE_STAGE", stageText, _countof(stageText));
        if (stageLength == 0) return SSAOOneShotFault{};
        SSAOFaultStage stage = SSAOFaultStage::None;
        if (stageLength < _countof(stageText)) {
            if (_wcsicmp(stageText, L"prepare") == 0) stage = SSAOFaultStage::Prepare;
            else if (_wcsicmp(stageText, L"raw") == 0) stage = SSAOFaultStage::Raw;
            else if (_wcsicmp(stageText, L"blur") == 0) stage = SSAOFaultStage::Blur;
        }
        if (stage == SSAOFaultStage::None) {
            AoAuditPrintf("[SSAO.Fault] invalid_stage enabled=0 triggered=0\n");
            return SSAOOneShotFault{};
        }
        std::uint64_t afterFrame = 0;
        const DWORD afterLength = GetEnvironmentVariableW(L"DX12_SSAO_FAIL_ONCE_AFTER_FRAME", afterText, _countof(afterText));
        if (afterLength > 0) {
            bool digits = afterLength < _countof(afterText);
            if (digits) for (DWORD i = 0; i < afterLength; ++i) digits = digits && afterText[i] >= L'0' && afterText[i] <= L'9';
            wchar_t* end = nullptr;
            errno = 0;
            if (digits) afterFrame = std::wcstoull(afterText, &end, 10);
            if (!digits || errno == ERANGE || !end || *end != L'\0') {
                AoAuditPrintf("[SSAO.Fault] invalid_after_frame enabled=0 triggered=0\n");
                return SSAOOneShotFault{};
            }
        }
        AoAuditPrintf("[SSAO.Fault] armed stage=%s after_frame=%llu enabled=1 triggered=0 kind=descriptor_heap_failure_simulation\n",
            SsaoStageName(stage), static_cast<unsigned long long>(afterFrame));
        return SSAOOneShotFault{stage, afterFrame};
    }();
    return fault;
}
static bool InjectSsaoHeapFailure(SSAOFaultStage stage, std::uint64_t frame) {
    if (!SsaoFaultInjection().ShouldFail(stage, frame)) return false;
    AoAuditPrintf("[SSAO.Fault] stage=%s serial=%llu triggered=1 kind=descriptor_heap_failure_simulation\n",
        SsaoStageName(stage), static_cast<unsigned long long>(frame));
    return true;
}
static bool SsaoPassResult(SSAOFaultStage stage, std::uint64_t frame, bool success,
    const SSAOFrameValidity& validity, const char* reason) {
    const auto& fault = SsaoFaultInjection();
    if (fault.Triggered() && frame >= fault.TriggerFrame() && frame - fault.TriggerFrame() <= 2) {
        AoAuditPrintf("[SSAO.Frame] serial=%llu stage=%s success=%d prepared=%d raw=%d blurred=%d reason=%s\n",
            static_cast<unsigned long long>(frame), SsaoStageName(stage), success ? 1 : 0,
            validity.Prepared(frame) ? 1 : 0, validity.Raw(frame) ? 1 : 0, validity.Blurred(frame) ? 1 : 0, reason);
    }
    return success;
}

// ---------------------------------------------------------------------------
// Per-pass temp descriptor heap helper
// ---------------------------------------------------------------------------
struct TempDescHeap
{
    ID3D12DescriptorHeap* heap = nullptr;
    ID3D12Device* dev = nullptr;
    UINT inc = 0;
    int used = 0;
    bool valid = true;

    bool Init() {
        dev = GetDirect3DDevice();
        if (!dev) return false;
        inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        heap = DescriptorAllocator::AllocateTransientShaderHeap(16);
        return heap != nullptr;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE Cpu(int i) const {
        D3D12_CPU_DESCRIPTOR_HANDLE h = heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += i * inc; return h;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE Gpu(int i) const {
        D3D12_GPU_DESCRIPTOR_HANDLE h = heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr += i * inc; return h;
    }
    bool LooksLikeResourcePointer(ID3D12Resource* r) const {
        const uintptr_t value = reinterpret_cast<uintptr_t>(r);
        return value >= 0x10000000000ull && (value % alignof(void*) == 0);
    }
    int AddSrv(ID3D12Resource* r, DXGI_FORMAT fmt) {
        if (!r) { valid = false; printf("[TempDescHeap] AddSrv null resource at slot=%d\n", used); return used++; }
        if (!LooksLikeResourcePointer(r)) {
            valid = false;
            printf("[TempDescHeap] AddSrv suspicious resource pointer slot=%d r=%p srvFmt=%d\n",
                used, r, static_cast<int>(fmt));
            return used++;
        }
        D3D12_RESOURCE_DESC rd = r->GetDesc();
        printf("[TempDescHeap] AddSrv slot=%d r=%p resFmt=%d srvFmt=%d dim=%d\n",
            used,
            r,
            static_cast<int>(rd.Format),
            static_cast<int>(fmt),
            static_cast<int>(rd.Dimension));
        D3D12_SHADER_RESOURCE_VIEW_DESC s = {};
        s.Format = fmt; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(r, &s, Cpu(used));
        return used++;
    }
    int AddUav(ID3D12Resource* r, DXGI_FORMAT fmt) {
        if (!r || !LooksLikeResourcePointer(r)) { valid = false; return used++; }
        D3D12_UNORDERED_ACCESS_VIEW_DESC u = {};
        u.Format = fmt; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        dev->CreateUnorderedAccessView(r, nullptr, &u, Cpu(used));
        return used++;
    }
    void BindCs(ID3D12GraphicsCommandList* cmd, ID3D12RootSignature* rs, ID3D12PipelineState* pso,
                D3D12_GPU_VIRTUAL_ADDRESS cbv, int srvBase, int uavBase, int gx, int gy) {
        ID3D12DescriptorHeap* h[] = { heap };
        cmd->SetDescriptorHeaps(1, h);
        cmd->SetComputeRootSignature(rs);
        cmd->SetPipelineState(pso);
        cmd->SetComputeRootConstantBufferView(0, cbv);
        cmd->SetComputeRootDescriptorTable(1, Gpu(srvBase));
        cmd->SetComputeRootDescriptorTable(2, Gpu(uavBase));
        cmd->Dispatch(gx, gy, 1);
    }
};

// ---------------------------------------------------------------------------
// Utilities
// ---------------------------------------------------------------------------
static void MatToCol(const DirectX::XMMATRIX& m, float out[16]) {
    DirectX::XMFLOAT4X4 t;
    DirectX::XMStoreFloat4x4(&t, DirectX::XMMatrixTranspose(m));
    memcpy(out, &t, sizeof(t));
}
static bool MakeUavTex(ID3D12Resource*& r, GpuResourceHandle& h, DXGI_FORMAT f, int w, int h2, const wchar_t* n) {
    ID3D12Device* d = GetDirect3DDevice();
    if (!d || w <= 0 || h2 <= 0) return false;
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = (UINT64)w; desc.Height = (UINT)h2; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.Format = f; desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r))))
        return false;
    r->SetName(n);
    h = RegisterGpuResource(r, GpuResourceCategory::Texture, GpuResourceOwnerKind::FeatureOwned, 0, "SSAO");
    return true;
}
static D3D12_GPU_VIRTUAL_ADDRESS UploadConstants(const SSAORuntimeDesc& d) {
    if (d.OutputW() <= 0 || d.OutputH() <= 0) return 0;
    struct { float proj[16], invProj[16], view[16], params[4], screen[4], debug[4]; unsigned flags[4]; } c;
    memcpy(c.proj, d.proj, sizeof(c.proj));
    memcpy(c.invProj, d.invProj, sizeof(c.invProj));
    memcpy(c.view, d.view, sizeof(c.view));
    c.params[0]=d.radius; c.params[1]=d.intensity; c.params[2]=d.power; c.params[3]=d.thickness;
    c.screen[0]=(float)d.OutputW(); c.screen[1]=(float)d.OutputH();
    c.screen[2]=1.0f/d.OutputW();
    c.screen[3]=1.0f/d.OutputH();
    c.debug[0]=DebugSetting_SSAODepthDebugRange();
    c.debug[1]=0.0f;
    c.debug[2]=0.0f;
    c.debug[3]=0.0f;
    c.flags[0]=d.halfRes?1:0; c.flags[1]=(unsigned)d.debugMode;
    c.flags[2]=d.useNormalBuffer?1:0; c.flags[3]=(unsigned)DebugSetting_SSAODebugOverride();
    return UploadManager::UploadTransientConstants(&c, sizeof(c));
}
static ID3D12RootSignature* MakeCsSig(const wchar_t* nm) {
    ID3D12Device* dev = GetDirect3DDevice();
    D3D12_ROOT_PARAMETER p[3] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[0].Descriptor.ShaderRegister = 0;

    D3D12_DESCRIPTOR_RANGE srvR = {};
    srvR.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvR.NumDescriptors = 4; srvR.BaseShaderRegister = 0;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[1].DescriptorTable.NumDescriptorRanges = 1;
    p[1].DescriptorTable.pDescriptorRanges = &srvR;

    D3D12_DESCRIPTOR_RANGE uavR = {};
    uavR.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    uavR.NumDescriptors = 4; uavR.BaseShaderRegister = 0;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[2].DescriptorTable.NumDescriptorRanges = 1;
    p[2].DescriptorTable.pDescriptorRanges = &uavR;

    D3D12_STATIC_SAMPLER_DESC smp[2] = {};
    smp[0].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    smp[0].AddressU = smp[0].AddressV = smp[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp[0].ShaderRegister = 0; smp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    smp[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    smp[1].AddressU = smp[1].AddressV = smp[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    smp[1].ShaderRegister = 1; smp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC d = {};
    d.NumParameters = 3; d.pParameters = p;
    d.NumStaticSamplers = 2; d.pStaticSamplers = smp;

    ID3DBlob *s = nullptr, *e = nullptr;
    if (FAILED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &s, &e))) {
        if (e) { OutputDebugStringA((const char*)e->GetBufferPointer()); e->Release(); }
        return nullptr;
    }
    ID3D12RootSignature* rs = nullptr;
    dev->CreateRootSignature(0, s->GetBufferPointer(), s->GetBufferSize(), IID_PPV_ARGS(&rs));
    s->Release();
    if (rs) rs->SetName(nm);
    return rs;
}

// ---------------------------------------------------------------------------
// Init / Resize / Shutdown
// ---------------------------------------------------------------------------
bool SSAORenderer::Init(ID3D12GraphicsCommandList* cmd, int w, int h) {
    mDesc.screenWidth = w; mDesc.screenHeight = h;
    return Resize(cmd, w, h);
}
bool SSAORenderer::Resize(ID3D12GraphicsCommandList* cmd, int w, int h) {
    // Failure must never retain readiness for a previous allocation.
    mReady = false;
    mOutputValidity.Invalidate();
    mAllocatedWidth = mAllocatedHeight = 0;
    if (!cmd) {
        OutputDebugStringA("[SSAO] Resize called with null command list �?aborting.\n");
        return false;
    }
    if (w <= 0 || h <= 0) return false;
    mDesc.screenWidth = w; mDesc.screenHeight = h;
    mViewDepthUavState = UavState::Common;
    mAoUavState = UavState::Common;
    mBlurUavState = UavState::Common;
    int ow = mDesc.OutputW(), oh = mDesc.OutputH();

    if (mViewDepthResource)  { DeferredReleaseAndNull(mViewDepthResource,"S"); mViewDepthResourceHandle={}; }
    if (mViewNormalResource) { DeferredReleaseAndNull(mViewNormalResource,"S"); mViewNormalResourceHandle={}; }
    if (mAOResource)         { DeferredReleaseAndNull(mAOResource,"S"); mAOResourceHandle={}; }
    if (mBlurAOResource)     { DeferredReleaseAndNull(mBlurAOResource,"S"); mBlurAOResourceHandle={}; }

    if (!MakeUavTex(mViewDepthResource, mViewDepthResourceHandle, DXGI_FORMAT_R16_FLOAT, ow, oh, L"SSAO.VD")) return false;
    if (!MakeUavTex(mViewNormalResource, mViewNormalResourceHandle, DXGI_FORMAT_R16G16B16A16_FLOAT, ow, oh, L"SSAO.VN")) return false;
    if (!MakeUavTex(mAOResource, mAOResourceHandle, DXGI_FORMAT_R16_FLOAT, ow, oh, L"SSAO.AO")) return false;
    if (!MakeUavTex(mBlurAOResource, mBlurAOResourceHandle, DXGI_FORMAT_R16_FLOAT, ow, oh, L"SSAO.Blur")) return false;

    if (!mNoiseResource) CreateNoiseTexture(cmd);
    if (!mDummyNormalResource) {
        ID3D12Device* d = GetDirect3DDevice();
        D3D12_RESOURCE_DESC rd = {};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = 1; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; rd.SampleDesc.Count = 1;
        D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (SUCCEEDED(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&mDummyNormalResource)))) {
            mDummyNormalResource->SetName(L"SSAO.DummyNormal");
            mDummyNormalResourceHandle = RegisterGpuResource(mDummyNormalResource,
                GpuResourceCategory::Texture, GpuResourceOwnerKind::FeatureOwned, 0, "SSAO");
            // Encoded world normal (0,1,0) = (0.5, 1.0, 0.5) with w=1 for valid flag
            static constexpr int kRowPitch = 256; // D3D12 256-byte alignment
            float upData[kRowPitch / sizeof(float)] = {};
            upData[0] = 0.5f; // x: 0*0.5+0.5
            upData[1] = 1.0f; // y: 1*0.5+0.5
            upData[2] = 0.5f; // z: 0*0.5+0.5
            upData[3] = 1.0f; // w: valid
            ID3D12Resource* up = GenBufferObject(cmd, upData, sizeof(upData),
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            if (!up) {
                DeferredReleaseAndNull(mDummyNormalResource,"SSAODummyUploadFailed");
                mDummyNormalResourceHandle = {};
                return false;
            }
            D3D12_RESOURCE_BARRIER b = InitResourceBarrier(mDummyNormalResource,
                D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->ResourceBarrier(1, &b);
            D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {};
            dst.pResource = mDummyNormalResource;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = 0;
            src.pResource = up;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            src.PlacedFootprint.Footprint.Width = 1;
            src.PlacedFootprint.Footprint.Height = 1;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = kRowPitch;
            cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            b = InitResourceBarrier(mDummyNormalResource,
                D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);
            cmd->ResourceBarrier(1, &b);
            DeferredReleaseAndNull(up, "SSAODummyUp");
        }
    }

    if (!mPreparePso) {
        if (!mPrepareRootSig) mPrepareRootSig = MakeCsSig(L"SSAO.PrepareSig");
        if (!mPrepareRootSig) return false;
        mPreparePso = GenComputePipelineStateObject(mPrepareRootSig,
            GPUProgram::GetComputeProgram(L"Res/ssao_prepare_cs.hlsl"));
        if (mPreparePso) mPreparePso->SetName(L"SSAO.PreparePSO");
    }
    if (!mGTAOPso) {
        if (!mGTAORootSig) mGTAORootSig = MakeCsSig(L"SSAO.GTAOSig");
        if (!mGTAORootSig) return false;
        mGTAOPso = GenComputePipelineStateObject(mGTAORootSig,
            GPUProgram::GetComputeProgram(L"Res/ssao_gtao_cs.hlsl"));
        if (mGTAOPso) mGTAOPso->SetName(L"SSAO.GTAOPSO");
    }
    if (!mBlurPso) {
        if (!mBlurRootSig) mBlurRootSig = MakeCsSig(L"SSAO.BlurSig");
        if (!mBlurRootSig) return false;
        mBlurPso = GenComputePipelineStateObject(mBlurRootSig,
            GPUProgram::GetComputeProgram(L"Res/ssao_blur_cs.hlsl"));
        if (mBlurPso) mBlurPso->SetName(L"SSAO.BlurPSO");
    }
    mReady = (mPreparePso && mGTAOPso && mBlurPso &&
        mViewDepthResource && mViewNormalResource &&
        mAOResource && mBlurAOResource && mNoiseResource && mDummyNormalResource);
    if (mReady) {
        mAllocatedWidth = w;
        mAllocatedHeight = h;
        mAllocatedHalfRes = mDesc.halfRes;
        printf("[SSAO.Allocation] screen=%dx%d output=%dx%d half_res=%d\n", w, h, ow, oh, mAllocatedHalfRes ? 1 : 0);
    }
    return mReady;
}
bool SSAORenderer::EnsureResources(ID3D12GraphicsCommandList* cmd) {
    if (mReady && mAllocatedWidth == mDesc.screenWidth &&
        mAllocatedHeight == mDesc.screenHeight && mAllocatedHalfRes == mDesc.halfRes)
        return true;
    return Resize(cmd, mDesc.screenWidth, mDesc.screenHeight);
}
void SSAORenderer::Shutdown() {
    if (mBlurPso)          DeferredReleaseAndNull(mBlurPso,"S");
    if (mBlurRootSig)      DeferredReleaseAndNull(mBlurRootSig,"S");
    if (mGTAOPso)          DeferredReleaseAndNull(mGTAOPso,"S");
    if (mGTAORootSig)      DeferredReleaseAndNull(mGTAORootSig,"S");
    if (mPreparePso)       DeferredReleaseAndNull(mPreparePso,"S");
    if (mPrepareRootSig)   DeferredReleaseAndNull(mPrepareRootSig,"S");
    if (mNoiseResource)      DeferredReleaseAndNull(mNoiseResource,"S");
    if (mDummyNormalResource) DeferredReleaseAndNull(mDummyNormalResource,"S");
    if (mAOResource)       DeferredReleaseAndNull(mAOResource,"S");
    if (mBlurAOResource)   DeferredReleaseAndNull(mBlurAOResource,"S");
    if (mViewDepthResource) DeferredReleaseAndNull(mViewDepthResource,"S");
    if (mViewNormalResource)DeferredReleaseAndNull(mViewNormalResource,"S");
    mReady = false;
    mOutputValidity.Reset();
    mAllocatedWidth = mAllocatedHeight = 0;
}

// ---------------------------------------------------------------------------
// Noise texture
// ---------------------------------------------------------------------------
bool SSAORenderer::CreateNoiseTexture(ID3D12GraphicsCommandList* cmd) {
    static constexpr int N = 4;
    static constexpr UINT kRowPitch = 256; // D3D12 256-byte alignment
    static constexpr UINT kUploadSize = kRowPitch * N;
    std::vector<uint8_t> uploadData(kUploadSize, 0);
    for (int y = 0; y < N; ++y) {
        float* row = reinterpret_cast<float*>(uploadData.data() + y * kRowPitch);
        for (int x = 0; x < N; ++x) {
            float a = (float)(((y * N + x) * 1103 + 331) % 6283) / 1000.0f;
            row[x * 4 + 0] = cosf(a);
            row[x * 4 + 1] = sinf(a);
            row[x * 4 + 2] = 0.0f;
            row[x * 4 + 3] = 0.0f;
        }
    }
    ID3D12Device* dev = GetDirect3DDevice();
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width=N; rd.Height=N; rd.DepthOrArraySize=1; rd.MipLevels=1;
    rd.Format=DXGI_FORMAT_R32G32B32A32_FLOAT; rd.SampleDesc.Count=1;
    D3D12_HEAP_PROPERTIES hp={}; hp.Type=D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&mNoiseResource))))
        return false;
    mNoiseResource->SetName(L"SSAO.Noise");
    mNoiseResourceHandle=RegisterGpuResource(mNoiseResource,GpuResourceCategory::Texture,GpuResourceOwnerKind::FeatureOwned,0,"SSAO");

    ID3D12Resource* up=GenBufferObject(cmd,uploadData.data(),(int)kUploadSize,D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (!up) {
        DeferredReleaseAndNull(mNoiseResource,"SSAONoiseUploadFailed");
        mNoiseResourceHandle = {};
        return false;
    }
    D3D12_RESOURCE_BARRIER b=InitResourceBarrier(mNoiseResource,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->ResourceBarrier(1,&b);
    D3D12_TEXTURE_COPY_LOCATION dst={},src={};
    dst.pResource=mNoiseResource; dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex=0;
    src.pResource=up; src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
    src.PlacedFootprint.Footprint.Width=N; src.PlacedFootprint.Footprint.Height=N;
    src.PlacedFootprint.Footprint.Depth=1; src.PlacedFootprint.Footprint.RowPitch=kRowPitch;
    cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    b=InitResourceBarrier(mNoiseResource,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_GENERIC_READ);
    cmd->ResourceBarrier(1,&b);
    DeferredReleaseAndNull(up,"SN");
    return true;
}

// ---------------------------------------------------------------------------
// Passes
// ---------------------------------------------------------------------------
bool SSAORenderer::PrepareAO(const RenderFrameContext& ctx, ID3D12Resource* depthRes, ID3D12Resource* gbNormalRes) {
    const auto frame = FrameResources::GetStats().totalBegins;
    mOutputValidity.BeginPrepare(frame);
    if (!ctx.cmd || !depthRes || !EnsureResources(ctx.cmd))
        return SsaoPassResult(SSAOFaultStage::Prepare, frame, false, mOutputValidity, "inputs_or_resources_unavailable");
    ID3D12GraphicsCommandList* cmd = ctx.cmd;
    TempDescHeap dh;
    if (InjectSsaoHeapFailure(SSAOFaultStage::Prepare, frame) || !dh.Init())
        return SsaoPassResult(SSAOFaultStage::Prepare, frame, false, mOutputValidity, "descriptor_heap_unavailable");
    const auto looksLikeResourcePointer = [](ID3D12Resource* resource) {
        const uintptr_t value = reinterpret_cast<uintptr_t>(resource);
        return value >= 0x10000000000ull && (value % alignof(void*) == 0);
    };
    const bool hasGbNormal = (gbNormalRes != nullptr && mDesc.useNormalBuffer && looksLikeResourcePointer(gbNormalRes));
    if (mDesc.useNormalBuffer && !hasGbNormal) {
        // A required normal buffer cannot silently become an encoded world-up
        // dummy. Depth-derived normals are used only when explicitly selected.
        return SsaoPassResult(SSAOFaultStage::Prepare, frame, false, mOutputValidity, "required_normal_buffer_unavailable");
    }
    ID3D12Resource* normalSrv = hasGbNormal ? gbNormalRes : mDummyNormalResource;
    if (!normalSrv) { printf("[SSAO] ERROR: normalSrv null. gbNormalRes=%p dummy=%p useNormal=%d\n", gbNormalRes, mDummyNormalResource, mDesc.useNormalBuffer?1:0); return false; }
    // Validate inputs before transitions, so early failure cannot leave the
    // tracked textures in UAV while the next frame assumes GENERIC_READ.
    const auto constants = UploadConstants(mDesc);
    if (!constants) return SsaoPassResult(SSAOFaultStage::Prepare, frame, false, mOutputValidity, "constant_upload_failed");
    DXGI_FORMAT normalFmt = (normalSrv == mDummyNormalResource) ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
    printf("[SSAO] PrepareAO depthRes=%p gbNormalRes=%p dummy=%p useNormal=%d normalSrv=%p normalFmt=%d\n",
        depthRes,
        gbNormalRes,
        mDummyNormalResource,
        mDesc.useNormalBuffer?1:0,
        normalSrv,
        static_cast<int>(normalFmt));

    dh.AddSrv(depthRes, DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
    dh.AddSrv(normalSrv, normalFmt);
    int ub = dh.used;
    dh.AddUav(mViewDepthResource, DXGI_FORMAT_R16_FLOAT);
    dh.AddUav(mViewNormalResource, DXGI_FORMAT_R16G16B16A16_FLOAT);
    if (!dh.valid) return SsaoPassResult(SSAOFaultStage::Prepare, frame, false, mOutputValidity, "descriptor_bindings_invalid");
    D3D12_RESOURCE_STATES before = (mViewDepthUavState == UavState::Common) ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_GENERIC_READ;
    D3D12_RESOURCE_BARRIER preB[2] = {
        InitResourceBarrier(mViewDepthResource, before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
        InitResourceBarrier(mViewNormalResource, before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
    };
    cmd->ResourceBarrier(2, preB);
    int ow = mDesc.OutputW(), oh = mDesc.OutputH();
    dh.BindCs(cmd, mPrepareRootSig, mPreparePso, constants, 0, ub, (ow+15)/16, (oh+15)/16);
    D3D12_RESOURCE_BARRIER bb[2] = {
        InitResourceBarrier(mViewDepthResource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ),
        InitResourceBarrier(mViewNormalResource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ),
    };
    cmd->ResourceBarrier(2, bb);
    mViewDepthUavState = UavState::SrvRead;
    mOutputValidity.CompletePrepare(frame);
    return SsaoPassResult(SSAOFaultStage::Prepare, frame, true, mOutputValidity, "recorded");
}

bool SSAORenderer::RunGTAO(const RenderFrameContext& ctx) {
    const auto frame = FrameResources::GetStats().totalBegins;
    if (!mOutputValidity.BeginRaw(frame) || !IsReady() || !ctx.cmd)
        return SsaoPassResult(SSAOFaultStage::Raw, frame, false, mOutputValidity, "prepare_or_resources_invalid");
    ID3D12GraphicsCommandList* cmd = ctx.cmd;
    TempDescHeap dh;
    if (InjectSsaoHeapFailure(SSAOFaultStage::Raw, frame) || !dh.Init())
        return SsaoPassResult(SSAOFaultStage::Raw, frame, false, mOutputValidity, "descriptor_heap_unavailable");
    const auto constants = UploadConstants(mDesc);
    if (!constants) return SsaoPassResult(SSAOFaultStage::Raw, frame, false, mOutputValidity, "constant_upload_failed");
    dh.AddSrv(mViewDepthResource, DXGI_FORMAT_R16_FLOAT);
    dh.AddSrv(mViewNormalResource, DXGI_FORMAT_R16G16B16A16_FLOAT);
    dh.AddSrv(mNoiseResource, DXGI_FORMAT_R32G32B32A32_FLOAT);
    int ub = dh.used;
    dh.AddUav(mAOResource, DXGI_FORMAT_R16_FLOAT);
    if (!dh.valid) return SsaoPassResult(SSAOFaultStage::Raw, frame, false, mOutputValidity, "descriptor_bindings_invalid");
    D3D12_RESOURCE_STATES before = (mAoUavState == UavState::Common) ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_GENERIC_READ;
    D3D12_RESOURCE_BARRIER preB = InitResourceBarrier(mAOResource, before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cmd->ResourceBarrier(1, &preB);
    int ow = mDesc.OutputW(), oh = mDesc.OutputH();
    dh.BindCs(cmd, mGTAORootSig, mGTAOPso, constants, 0, ub, (ow+15)/16, (oh+15)/16);
    D3D12_RESOURCE_BARRIER b = InitResourceBarrier(mAOResource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ);
    cmd->ResourceBarrier(1, &b);
    mAoUavState = UavState::SrvRead;
    mOutputValidity.CompleteRaw(frame);
    return SsaoPassResult(SSAOFaultStage::Raw, frame, true, mOutputValidity, "recorded");
}

bool SSAORenderer::BlurAO(const RenderFrameContext& ctx) {
    const auto frame = FrameResources::GetStats().totalBegins;
    if (!mOutputValidity.BeginBlur(frame) || !IsReady() || !ctx.cmd)
        return SsaoPassResult(SSAOFaultStage::Blur, frame, false, mOutputValidity, "raw_or_resources_invalid");
    ID3D12GraphicsCommandList* cmd = ctx.cmd;
    TempDescHeap dh;
    if (InjectSsaoHeapFailure(SSAOFaultStage::Blur, frame) || !dh.Init())
        return SsaoPassResult(SSAOFaultStage::Blur, frame, false, mOutputValidity, "descriptor_heap_unavailable");
    const auto constants = UploadConstants(mDesc);
    if (!constants) return SsaoPassResult(SSAOFaultStage::Blur, frame, false, mOutputValidity, "constant_upload_failed");
    dh.AddSrv(mViewDepthResource, DXGI_FORMAT_R16_FLOAT);
    dh.AddSrv(mViewNormalResource, DXGI_FORMAT_R16G16B16A16_FLOAT);
    dh.AddSrv(mAOResource, DXGI_FORMAT_R16_FLOAT);
    int ub = dh.used;
    dh.AddUav(mBlurAOResource, DXGI_FORMAT_R16_FLOAT);
    if (!dh.valid) return SsaoPassResult(SSAOFaultStage::Blur, frame, false, mOutputValidity, "descriptor_bindings_invalid");
    D3D12_RESOURCE_STATES before = (mBlurUavState == UavState::Common) ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_GENERIC_READ;
    D3D12_RESOURCE_BARRIER preB = InitResourceBarrier(mBlurAOResource, before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cmd->ResourceBarrier(1, &preB);
    int ow = mDesc.OutputW(), oh = mDesc.OutputH();
    dh.BindCs(cmd, mBlurRootSig, mBlurPso, constants, 0, ub, (ow+15)/16, (oh+15)/16);
    D3D12_RESOURCE_BARRIER b = InitResourceBarrier(mBlurAOResource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ);
    cmd->ResourceBarrier(1, &b);
    mBlurUavState = UavState::SrvRead;
    mOutputValidity.CompleteBlur(frame);
    return SsaoPassResult(SSAOFaultStage::Blur, frame, true, mOutputValidity, "recorded");
}
