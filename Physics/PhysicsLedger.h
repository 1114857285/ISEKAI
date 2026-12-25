#pragma once
// AI_NAV_PHYSICS_LEDGER
// Solid-volume ledger. Material moves between representations (intact
// structure -> blocks -> granular -> terrain -> dust, and water) but its
// solid volume is conserved. Every transfer goes through Move(), so a
// reviewer can verify conservation with Drift() at any time.
//
// Bulk (piled) volume is derived, never stored: it is the solid volume
// divided by (1 - porosity) for the granular and terrain representations.
//
// AI_NAV_PHYSICS_EXTEND: a new representation is one enumerator in Rep.

#include "PhysicsFormulas.h"
#include "PhysicsMaterials.h"
#include <array>

namespace Phys {

enum class Rep : unsigned char { Intact, Block, Granular, Terrain, Dust, Fluid, Count };

class Ledger {
    static constexpr std::size_t kMat = static_cast<std::size_t>(MaterialId::Count);
    static constexpr std::size_t kRep = static_cast<std::size_t>(Rep::Count);
    std::array<std::array<double, kRep>, kMat> solid_{};  // m^3 of solid
    std::array<double, kMat> created_{};                  // reference totals
    std::size_t rejected_ = 0;

    static std::size_t M(MaterialId m) { return static_cast<std::size_t>(m); }
    static std::size_t R(Rep r) { return static_cast<std::size_t>(r); }

public:
    // New material entering the world (map load, spawned rock). The only
    // call that changes a material's total.
    void Create(MaterialId m, Rep r, double volume) {
        if (!(volume > 0)) return;
        solid_[M(m)][R(r)] += volume;
        created_[M(m)] += volume;
    }
    // Transfer between representations. Refuses to move more than exists,
    // so a buggy layer cannot create mass. Returns the volume moved.
    double Move(MaterialId m, Rep from, Rep to, double volume) {
        if (!(volume > 0) || from == to) return 0.0;
        auto& src = solid_[M(m)][R(from)];
        if (volume > src * (1.0 + 1e-9)) { ++rejected_; volume = src; }
        src -= volume;
        solid_[M(m)][R(to)] += volume;
        return volume;
    }
    double Solid(MaterialId m, Rep r) const { return solid_[M(m)][R(r)]; }
    double TotalSolid(MaterialId m) const {
        double t = 0;
        for (double v : solid_[M(m)]) t += v;
        return t;
    }
    // Piled volume as the player sees it, including the voids.
    double Bulk(MaterialId m, Rep r) const {
        const double v = Solid(m, r);
        if (r == Rep::Granular || r == Rep::Terrain) return Granular::BulkVolume(v, Get(m).porosity);
        return v;
    }
    // Relative conservation error over all materials. Zero when sound.
    double Drift() const {
        double worst = 0;
        for (std::size_t i = 0; i < kMat; ++i) {
            if (created_[i] <= 0) continue;
            double t = 0;
            for (double v : solid_[i]) t += v;
            worst = std::max(worst, std::abs(t - created_[i]) / created_[i]);
        }
        return worst;
    }
    std::size_t RejectedMoves() const { return rejected_; }
};

} // namespace Phys
