#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "ShadowRenderer.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>

// Private output from the existing one-shot Mistbank depth audit. Lifetime,
// source frame, visibility and presentation fence remain owned by Capture.
class IsekaiMistbankGatherProbe {
public:
    static constexpr DWORD kBytes = 3u * 1152u * 48u;

    bool Record(ID3D12GraphicsCommandList* cmd, ID3D12Resource* source) {
        auto* device = GetDirect3DDevice();
        if (!device || !cmd || !source || mRows || mReadback) return false;
        const auto desc = source->GetDesc();
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{DXGI_FORMAT_R32_FLOAT};
        if (desc.Width != 2048 || desc.Height != 2048 || desc.DepthOrArraySize < 3 ||
            desc.Format != DXGI_FORMAT_R32_TYPELESS || desc.MipLevels != 1 || desc.SampleDesc.Count != 1 ||
            FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
            !(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_GATHER)) return false;
        if (!CreatePipeline(device)) return false;
        mRows = D3D12CreateDefaultBuffer(kBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, GpuResourceOwnerKind::Temporary, "Mistbank.Gather.Rows", L"Mistbank Gather Rows");
        mReadback = D3D12CreateReadbackBuffer(kBytes, GpuResourceOwnerKind::Temporary, "Mistbank.Gather.Readback", L"Mistbank Gather Readback");
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (!mRows || !mReadback || FAILED(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&mSrvHeap)))) return false;
        const auto srv = MakeShadowMapSrvDesc(source);
        device->CreateShaderResourceView(source, &srv, mSrvHeap->GetCPUDescriptorHandleForHeapStart());
        cmd->SetDescriptorHeaps(1, &mSrvHeap);
        cmd->SetComputeRootSignature(mRoot);
        cmd->SetPipelineState(mPipeline);
        cmd->SetComputeRootDescriptorTable(0, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
        cmd->SetComputeRootUnorderedAccessView(1, mRows->GetGPUVirtualAddress());
        cmd->Dispatch(18, 1, 3);
        const auto copy = InitResourceBarrier(mRows, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1, &copy);
        cmd->CopyBufferRegion(mReadback, 0, mRows, 0, kBytes);
        return true;
    }

    // Caller has proven the recorded DIRECT fence is complete.
    bool WriteRows(HANDLE file) const {
        if (!mReadback || file == INVALID_HANDLE_VALUE) return false;
        const D3D12_RANGE range{0, kBytes};
        void* rows = nullptr;
        if (FAILED(mReadback->Map(0, &range, &rows)) || !rows) return false;
        DWORD bytes = 0;
        const bool ok = WriteFile(file, rows, kBytes, &bytes, nullptr) && bytes == kBytes;
        const D3D12_RANGE noWrites{};
        mReadback->Unmap(0, &noWrites);
        return ok;
    }

    void Release() {
        DeferredReleaseAndNull(mRows, "Mistbank.Gather.Rows");
        DeferredReleaseAndNull(mReadback, "Mistbank.Gather.Readback");
        DeferredReleaseAndNull(mSrvHeap, "Mistbank.Gather.SrvHeap");
        DeferredReleaseAndNull(mRoot, "Mistbank.Gather.Root");
        DeferredReleaseAndNull(mPipeline, "Mistbank.Gather.Pipeline");
    }

private:
    bool CreatePipeline(ID3D12Device* device) {
        using Microsoft::WRL::ComPtr;
        ComPtr<ID3DBlob> cs, rootData, messages;
        if (FAILED(D3DCompileFromFile(L"Res/mistbank_shadow_gather_probe_cs.hlsl", nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,
            0, cs.GetAddressOf(), messages.GetAddressOf()))) {
            if (messages) std::printf("[MistbankShadowGatherProbe] compile_error=%s\n",
                static_cast<const char*>(messages->GetBufferPointer()));
            return false;
        }
        const D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 };
        D3D12_ROOT_PARAMETER rootParams[2]{};
        rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParams[0].DescriptorTable = {1, &range};
        rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        // Same ordinary wrap sampler class as terrain; gather ignores filtering.
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_ANISOTROPIC;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.MaxAnisotropy = 8;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        const D3D12_ROOT_SIGNATURE_DESC rootDesc{2, rootParams, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1,
            rootData.GetAddressOf(), nullptr)) || FAILED(device->CreateRootSignature(0, rootData->GetBufferPointer(),
            rootData->GetBufferSize(), IID_PPV_ARGS(&mRoot)))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = mRoot;
        pso.CS = {cs->GetBufferPointer(), cs->GetBufferSize()};
        return SUCCEEDED(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&mPipeline)));
    }

    ID3D12Resource* mRows{};
    ID3D12Resource* mReadback{};
    ID3D12DescriptorHeap* mSrvHeap{};
    ID3D12RootSignature* mRoot{};
    ID3D12PipelineState* mPipeline{};
};
