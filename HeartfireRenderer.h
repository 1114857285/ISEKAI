#pragma once

#include "Camera.h"
#include "FrameResources.h"
#include "RenderFrameContext.h"
#include "TntPractice.h"
#include <algorithm>
#include <cstdio>
#include <wrl/client.h>

namespace isekai::tnt {

// A single combat stamp owns the entire performance. No emitter timer, texture
// sheet, per-frame upload buffer, or persistent render-side cast identity.
class HeartfireRenderer {
    struct Constants {
        DirectX::XMFLOAT4X4 worldToClip;
        DirectX::XMFLOAT4 originRadius;
        DirectX::XMFLOAT4 eyeRight;
        DirectX::XMFLOAT4 eyeUp;
        DirectX::XMFLOAT4 phase;
        DirectX::XMFLOAT4 palmTravel;
    };
    static constexpr UINT kWords = sizeof(Constants) / sizeof(UINT);
    static_assert(kWords == 36);
    ID3D12RootSignature* signature = nullptr;
    ID3D12PipelineState* pso = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT depth = DXGI_FORMAT_UNKNOWN;
    bool failed = false;

    bool MakeSignature(ID3D12Device* device) {
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param.Constants = {0, 0, kWords};
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 1;
        desc.pParameters = &param;
        Microsoft::WRL::ComPtr<ID3DBlob> blob, errors;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors))) {
            if (errors) std::printf("[Heartfire] %s\n", static_cast<const char*>(errors->GetBufferPointer()));
            return false;
        }
        if (FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(&signature)))) return false;
        RegisterGpuResource(signature, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned,
            0, "Heartfire.Signature", L"Heartfire Signature");
        return true;
    }

    bool Initialize(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat) {
        if (format == colorFormat && depth == depthFormat && (pso || failed)) return pso != nullptr;
        DeferredReleaseAndNull(pso, "Heartfire.PSO");
        format = colorFormat;
        depth = depthFormat;
        failed = true;
        ID3D12Device* device = GetDirect3DDevice();
        if (!device || (!signature && !MakeSignature(device))) return false;
        auto* program = GPUProgram::GetGPUProgram(L"Res/tnt_heartfire_vs.hlsl", L"Res/tnt_heartfire_ps.hlsl");
        if (!program || !program->mVertexShader.BytecodeLength || !program->mFragmentShader.BytecodeLength)
            return false;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pass{};
        pass.pRootSignature = signature;
        pass.VS = program->mVertexShader;
        pass.PS = program->mFragmentShader;
        pass.SampleMask = UINT_MAX;
        pass.SampleDesc.Count = 1;
        pass.NumRenderTargets = 1;
        pass.RTVFormats[0] = colorFormat;
        pass.DSVFormat = depthFormat;
        pass.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pass.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pass.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pass.RasterizerState.DepthClipEnable = TRUE;
        pass.DepthStencilState.DepthEnable = TRUE;
        pass.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        pass.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        // Premultiplied radiance: dark borders and hot cores in the same draw.
        auto& blend = pass.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_ONE;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
        blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED |
            D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        const HRESULT hr = device->CreateGraphicsPipelineState(&pass, IID_PPV_ARGS(&pso));
        if (FAILED(hr)) {
            std::printf("[Heartfire] PSO error 0x%08X\n", static_cast<unsigned>(hr));
            return false;
        }
        RegisterGpuResource(pso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned,
            0, "Heartfire.PSO", L"Heartfire");
        failed = false;
        return true;
    }

public:
    static constexpr float kAfterglow = .56f;
    static constexpr float kReleaseTrail = .32f;
    static bool Visible(const EcsTntPracticeState& mark) {
        return mark.sessionId && mark.serial && mark.radius > 0.f && mark.duration > 0.f &&
            (mark.armed || (mark.burstAge >= 0.f && mark.burstAge < kAfterglow));
    }

    void Shutdown() {
        DeferredReleaseAndNull(pso, "Heartfire.PSO");
        DeferredReleaseAndNull(signature, "Heartfire.Signature");
        failed = false;
    }

    bool Draw(const RenderFrameContext& ctx, const EcsTntPracticeState& mark, const DirectX::XMFLOAT4& palmTravel,
              D3D12_CPU_DESCRIPTOR_HANDLE depthView, DXGI_FORMAT depthFormat) {
        using namespace DirectX;
        if (!Visible(mark) || !ctx.camera || !ctx.projection || !ctx.cmd || !depthView.ptr ||
            !ctx.colorRtv.ptr || !Initialize(ctx.colorFormat, depthFormat)) return false;
        Constants data{};
        XMStoreFloat4x4(&data.worldToClip, ctx.camera->mViewMatrix * *ctx.projection);
        const auto basis = XMMatrixTranspose(ctx.camera->mViewMatrix);
        XMStoreFloat4(&data.eyeRight, basis.r[0]);
        XMStoreFloat4(&data.eyeUp, basis.r[1]);
        data.originRadius = {mark.center.x, mark.center.y + .018f, mark.center.z, mark.radius};
        data.phase = {mark.armed ? -1.f : mark.burstAge, std::clamp(mark.remaining / mark.duration, 0.f, 1.f),
                      mark.empowered ? 1.f : 0.f, mark.triggeredByPlayer ? 1.f : 0.f};
        data.palmTravel = palmTravel;
        auto* cmd = ctx.cmd;
        cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, &depthView);
        cmd->SetGraphicsRootSignature(signature);
        cmd->SetPipelineState(pso);
        cmd->SetGraphicsRoot32BitConstants(0, kWords, &data, 0);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        // The short release trail and the petal fan are mutually exclusive.
        const UINT instances = mark.armed ? (palmTravel.w >= 0.f ? 14u : 2u) : 29u;
        cmd->DrawInstanced(6, instances, 0, 0);
        if (ctx.commandStateCache) ctx.commandStateCache->Reset();
        return true;
    }
};
} // namespace isekai::tnt
