#pragma once
// AI_NAV_CROWN_ELEMENTS_VIEW. The picture of Elements on the ground: ice, soot
// and frost, loose blocks, rain, hail, lightning (Res/crown_elements.hlsl), and
// the bed of the water with the ice in it.
#include <cstdint>
#include <d3d12.h>
#include <memory>

struct RenderFrameContext;
struct ShadowRenderContext;
struct D3D12PhaseTrace;
namespace Phys { class GpuWater; class GpuMix; }
namespace CrownCity {
struct Soil;
class Elements;
class ElementView {
    struct State;
    std::unique_ptr<State> state_;
public:
    ElementView();
    ~ElementView();
    bool Init(const Soil&);
    // What has changed since the last frame, to the GPU. Returns the bed that
    // the water should run on: `ground` itself while there is no ice.
    std::uint64_t Update(ID3D12GraphicsCommandList*,Elements&,std::uint64_t ground,ID3D12Resource* groundBuffer,float clock);
    // Twice: `before` the water, what it covers and bends (stains, blocks, ice
    // that stands on the ground), and after it, what lies on it or falls.
    // `depth` in its write state.
    bool Draw(bool before,const RenderFrameContext&,const Elements&,std::uint64_t ground,const Phys::GpuWater* water,ID3D12Resource* depth,unsigned width,unsigned height,float clock,D3D12PhaseTrace* =nullptr);
    // The loose ice in one cascade of the sun.
    bool Shadow(const ShadowRenderContext&,const Elements&);
    float body[4]{};                     // where the player stands, and how tall: no part of the ground
    const Phys::GpuMix* mix=nullptr;     // AI_NAV_PHYSICS_MIX: sand, soil, snow and water as points
    // F4: the push of the flood and the warmth of the ground, in the colours of the loads.
    bool Heat(const RenderFrameContext&,std::uint64_t ground,const Phys::GpuWater*,ID3D12Resource* depth,unsigned width,unsigned height);
};
} // namespace CrownCity
