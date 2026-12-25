#pragma once

#include <cstdint>
#include <memory>

struct RenderFrameContext;
struct D3D12PhaseTrace;
struct ShadowRenderContext;
struct ID3D12Resource;

namespace Phys { class GpuWater; }

namespace CrownCity {
struct Soil;
// Uses the live GPU grid for both the HDR colour pass and sun cascades.
// The immutable initial heights only describe the original surface finish.
class Films;
class Horizon {
    struct State;
    std::unique_ptr<State> state_;
public:
    Horizon();
    ~Horizon();
    bool Init(const Soil& initial,bool civicPaving=true);
    // Original ground elevation followed by paving fraction on the same grid.
    std::uint64_t GroundReference() const;
    // AI_NAV_CROWN_GROUND_ONCE. Lay writes only the depth; Seen, any time later
    // in the same frame, colours what is still in front. All does both at once.
    enum class Part {All,Lay,Seen};
    bool Draw(const RenderFrameContext& ctx,std::uint64_t address,const Soil* inspect=nullptr,const Phys::GpuWater* wet=nullptr,
              const Soil* banks=nullptr, // AI_NAV_CROWN_SOAK_SKIN: Soil::cracked
              Part part=Part::All);
    bool Shadow(const ShadowRenderContext& ctx,std::uint64_t address);
    // AI_NAV_PHYSICS_WATER: the flood surface over the same lattice, after
    // the ground. `fields`: depth | u << 8 | w << 16 in the water state.
    bool Water(const RenderFrameContext& ctx,std::uint64_t address,const Phys::GpuWater& water,float clock,bool debug,
               ID3D12Resource* color,ID3D12Resource* sky,std::uint64_t ownerRtv,D3D12PhaseTrace* timing=nullptr,
               const Films* films=nullptr); // AI_NAV_WATER_FILM: solids that drip
    // Make what Water needs before there is any: its pictures and targets cost
    // the first frame of a flood 50 ms.
    bool PrepareWater(const RenderFrameContext& ctx,ID3D12Resource* color,ID3D12Resource* sky);
    ID3D12Resource* DepthBeforeWater() const;
};
} // namespace CrownCity
