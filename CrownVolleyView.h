#pragma once
#include <DirectXMath.h>
#include <d3d12.h>
#include <wrl/client.h>

struct RenderFrameContext;

namespace CrownCity {
// AI_NAV_CROWN_VOLLEY: one current world-space segment per flying instance.
struct ArrowView {
    DirectX::XMFLOAT3 head,tail;
    float speed,glow;
};

class VolleyView {
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
public:
    bool Init();
    bool Draw(const RenderFrameContext& ctx,const ArrowView* data,unsigned count);
    void End();
};
} // namespace CrownCity
