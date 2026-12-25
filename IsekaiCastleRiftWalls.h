#pragma once

#include "FractureDevice.h"
#include "RigidSurfaceCut.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class EcsWorld;
struct EcsEntity;
namespace IsekaiCastleBattle { class BattlefieldVisit; }
namespace IsekaiCastleBreach { class Panel; }
namespace IsekaiCastleMap { class Geometry; }

namespace IsekaiCastleRift {

// All operation, rubble and changed region coordinates are local metres.
struct Change : Fracture::Delta {
    Fracture::Box bounds{};
    bool failed = false;
};

// Scene owns one of these per visit. Bind once after map and panel mount;
// Clear before releasing either owner. The caller synchronizes physics after
// a successful change, before publishing a route or accepting another hit.
class Walls {
public:
    Walls();
    ~Walls();
    Walls(const Walls&) = delete;
    Walls& operator=(const Walls&) = delete;

    bool Bind(EcsWorld&, IsekaiCastleBattle::BattlefieldVisit&, IsekaiCastleBreach::Panel&);
    void Clear(EcsWorld&);
    Change Apply(EcsWorld&, const Fracture::Carve&);
    Change Publish(EcsWorld&, const Fracture::Publication&);
    bool BayLive() const;
    Fracture::Device& Gpu(){return gpu_;}
    bool Owns(std::uint64_t owner) const;
    bool OwnsBay(std::uint64_t owner) const;
    bool BayEdited() const;
    const std::vector<EcsEntity>& ExtraRoots() const;

    RigidSurfaceCut::Snapshot CurtainCuts() const;
    RigidSurfaceCut::Snapshot BattlementCuts() const;
    RigidSurfaceCut::Snapshot WardCuts() const;
    RigidSurfaceCut::Snapshot BayCuts() const;
    RigidSurfaceCut::Snapshot GatehouseCuts() const;
    RigidSurfaceCut::Snapshot SupplyCuts() const;
    // One bit per surviving stock row. Order: shared W/E, Mistbank W/E.
    static std::array<std::uint8_t,4> SupplySlots(const EcsWorld&,const IsekaiCastleMap::Geometry&);

private:
    struct State;
    std::unique_ptr<State> state_;
    Fracture::Device gpu_;
    Change Edit(EcsWorld&,const Fracture::Carve*,const Fracture::Publication*);
};
}
