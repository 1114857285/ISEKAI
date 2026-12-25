/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "RenderFrameContext.h"
#include "SSAOFrameValidity.h"

enum class SSAODebugMode { Off = 0, LinearDepth = 1, ViewNormal = 2, RawAO = 3, BlurAO = 4, FinalAO = 5 };

struct SSAORuntimeDesc
{
    int screenWidth = 0, screenHeight = 0;
    bool halfRes = false;
    bool useNormalBuffer = true;
    SSAODebugMode debugMode = SSAODebugMode::Off;
    float radius = 0.5f, intensity = 0.45f, power = 1.2f;
    float thickness = 0.2f, minAO = 0.6f;
    float proj[16] = {}, invProj[16] = {}, view[16] = {};
    int OutputW() const { return halfRes ? (screenWidth+1)/2 : screenWidth; }
    int OutputH() const { return halfRes ? (screenHeight+1)/2 : screenHeight; }
};

class SSAORenderer
{
public:
    bool Init(ID3D12GraphicsCommandList* cmd, int w, int h);
    bool Resize(ID3D12GraphicsCommandList* cmd, int w, int h);
    bool EnsureResources(ID3D12GraphicsCommandList* cmd);
    bool IsReady() const { return mReady && mAllocatedWidth == mDesc.screenWidth &&
        mAllocatedHeight == mDesc.screenHeight && mAllocatedHalfRes == mDesc.halfRes; }
    void Shutdown();

    void BeginFrame(std::uint64_t frameSerial) { mOutputValidity.BeginFrame(frameSerial); }
    bool PrepareAO(const RenderFrameContext& ctx, ID3D12Resource* depthRes, ID3D12Resource* gbufferNormalRes);
    bool RunGTAO(const RenderFrameContext& ctx);
    bool BlurAO(const RenderFrameContext& ctx);

    bool IsPrepareValid(std::uint64_t frameSerial) const { return mOutputValidity.Prepared(frameSerial); }
    bool IsRawAOValid(std::uint64_t frameSerial) const { return mOutputValidity.Raw(frameSerial); }
    bool IsBlurAOValid(std::uint64_t frameSerial) const { return mOutputValidity.Blurred(frameSerial); }
    ID3D12Resource* GetValidAORawResource(std::uint64_t frameSerial) const { return IsRawAOValid(frameSerial) ? mAOResource : nullptr; }
    ID3D12Resource* GetValidBlurAOResource(std::uint64_t frameSerial) const { return IsBlurAOValid(frameSerial) ? mBlurAOResource : nullptr; }
    ID3D12Resource* GetValidViewDepthResource(std::uint64_t frameSerial) const { return IsPrepareValid(frameSerial) ? mViewDepthResource : nullptr; }
    ID3D12Resource* GetValidViewNormalResource(std::uint64_t frameSerial) const { return IsPrepareValid(frameSerial) ? mViewNormalResource : nullptr; }

    // Allocation accessors are for graph registration; consumers use GetValid*.
    ID3D12Resource* GetAORawResource()      const { return mAOResource; }
    ID3D12Resource* GetBlurAOResource()     const { return mBlurAOResource; }
    ID3D12Resource* GetViewDepthResource()  const { return mViewDepthResource; }
    ID3D12Resource* GetViewNormalResource() const { return mViewNormalResource; }
    void UpdateDesc(const SSAORuntimeDesc& d) { mDesc = d; mOutputValidity.Invalidate(); }
    const SSAORuntimeDesc& GetDesc() const { return mDesc; }

private:
    bool CreateNoiseTexture(ID3D12GraphicsCommandList* cmd);
    SSAORuntimeDesc mDesc = {};
    SSAOFrameValidity mOutputValidity;
    bool mReady = false;
    int mAllocatedWidth = 0, mAllocatedHeight = 0;
    bool mAllocatedHalfRes = false;

    ID3D12Resource* mAOResource = nullptr;        GpuResourceHandle mAOResourceHandle = {};
    ID3D12Resource* mBlurAOResource = nullptr;     GpuResourceHandle mBlurAOResourceHandle = {};
    ID3D12Resource* mViewDepthResource = nullptr;  GpuResourceHandle mViewDepthResourceHandle = {};
    ID3D12Resource* mViewNormalResource = nullptr; GpuResourceHandle mViewNormalResourceHandle = {};
    ID3D12Resource* mNoiseResource = nullptr;      GpuResourceHandle mNoiseResourceHandle = {};
    ID3D12Resource* mDummyNormalResource = nullptr; GpuResourceHandle mDummyNormalResourceHandle = {};

    ID3D12RootSignature* mPrepareRootSig = nullptr; ID3D12PipelineState* mPreparePso = nullptr;
    ID3D12RootSignature* mGTAORootSig = nullptr;    ID3D12PipelineState* mGTAOPso = nullptr;
    ID3D12RootSignature* mBlurRootSig = nullptr;    ID3D12PipelineState* mBlurPso = nullptr;

    // Per-resource UAV state tracking for correct barriers each frame
    enum class UavState { Common, SrvRead };
    UavState mViewDepthUavState = UavState::Common;
    UavState mAoUavState = UavState::Common;
    UavState mBlurUavState = UavState::Common;
};
