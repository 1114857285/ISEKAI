#pragma once
#include "CrownVolleyView.h"
#include "Camera.h"
#include "CrownCanvas.h"
#include "CrownShader.h"
#include "Direct3D12.h"
#include "FrameBuffer.h"
#include "RenderFrameContext.h"
#include "UploadManager.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace CrownCity {
// The frame upload allocator owns each slice through its recording fence.
// A root SRV addresses the 32-byte records without a dedicated descriptor heap.
static_assert(sizeof(ArrowView)==32 && offsetof(ArrowView,tail)==12 &&
              offsetof(ArrowView,speed)==24 && offsetof(ArrowView,glow)==28);
struct VolleyProjection {
    DirectX::XMFLOAT4X4 clip;
    float width,height,focalPixels,pixelScale;
};
static_assert(sizeof(VolleyProjection)==20*sizeof(float));

inline bool VolleyView::Init(){
    if(pipeline)return true;
    auto* device=GetDirect3DDevice();
    if(!device)return false;
    using Microsoft::WRL::ComPtr;
    auto compile=[](const char* entry,const char* model,ComPtr<ID3DBlob>& out){
        ComPtr<ID3DBlob> log;
        const HRESULT result=CrownShader::Compile(L"Res/crown_volley.hlsl",nullptr,entry,model,
            D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,&out,&log);
        if(log)std::printf("[Volley] %s %s\n",entry,static_cast<const char*>(log->GetBufferPointer()));
        return SUCCEEDED(result)&&out;
    };
    ComPtr<ID3DBlob> vs,ps,signature;
    if(!compile("VolleyVS","vs_5_1",vs)||!compile("VolleyPS","ps_5_1",ps))return false;

    D3D12_ROOT_PARAMETER slots[2]{};
    slots[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    slots[0].Constants={0,0,sizeof(VolleyProjection)/4};
    slots[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
    slots[1].Descriptor={0,0};
    for(auto& slot:slots)slot.ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
    const D3D12_ROOT_SIGNATURE_DESC desc{2,slots,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3D12RootSignature> nextRoot;
    if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr))||
       FAILED(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),
                                          IID_PPV_ARGS(&nextRoot))))return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
    state.pRootSignature=nextRoot.Get();
    state.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
    state.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    state.BlendState=InitDefaultBlendDesc();
    auto& blend=state.BlendState.RenderTarget[0];
    blend.BlendEnable=TRUE;
    blend.SrcBlend=D3D12_BLEND_ONE;
    blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp=D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|
                                D3D12_COLOR_WRITE_ENABLE_BLUE;
    state.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    state.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    state.RasterizerState.DepthClipEnable=TRUE;
    state.DepthStencilState.DepthEnable=TRUE;
    state.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    state.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
    state.SampleMask=UINT_MAX;
    state.SampleDesc.Count=1;
    state.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    state.NumRenderTargets=1;
    state.RTVFormats[0]=Canvas::Format;
    state.DSVFormat=FrameBuffer::DepthViewFormat;
    if(FAILED(device->CreateGraphicsPipelineState(&state,IID_PPV_ARGS(&pipeline))))return false;
    root.Swap(nextRoot);
    pipeline->SetName(L"Crown.Volley");
    return true;
}

inline bool VolleyView::Draw(const RenderFrameContext& ctx,const ArrowView* data,unsigned count){
    if(!count)return true;
    if(count>4000||!data||!pipeline||!ctx.cmd||!ctx.camera||!ctx.projection||
       !ctx.colorRtv.ptr||!ctx.depthDsv.ptr)return false;
    VolleyProjection frame{};
    frame.width=ctx.gbufferParams.y;
    frame.height=ctx.gbufferParams.z;
    if(!(frame.width>0&&frame.height>0))return false;
    DirectX::XMStoreFloat4x4(&frame.clip,ctx.camera->mViewMatrix*(*ctx.projection));
    frame.focalPixels=.5f*frame.height*DirectX::XMVectorGetY(ctx.projection->r[1]);
    frame.pixelScale=std::clamp(std::sqrt(frame.height/1080.f),.78f,1.65f);
    const size_t bytes=count*sizeof(ArrowView);
    const auto page=UploadManager::AllocateTransient(bytes,256);
    if(!page)return false;
    std::memcpy(page.cpuAddress,data,bytes);

    auto* cmd=ctx.cmd;
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    cmd->SetGraphicsRootSignature(root.Get());
    cmd->SetPipelineState(pipeline.Get());
    cmd->SetGraphicsRoot32BitConstants(0,sizeof(frame)/4,&frame,0);
    cmd->SetGraphicsRootShaderResourceView(1,page.gpuAddress);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(12,count,0,0);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return true;
}

inline void VolleyView::End(){
    auto* pso=pipeline.Detach();
    auto* signature=root.Detach();
    DeferredReleaseAndNull(pso,"Crown.Volley");
    DeferredReleaseAndNull(signature,"Crown.Volley.Root");
}
} // namespace CrownCity
