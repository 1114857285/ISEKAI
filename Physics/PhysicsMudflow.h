#pragma once
// AI_NAV_PHYSICS_MUDFLOW. Soil that has lost its footing and runs.
//
// A height field can only sink where it stands. A bank that lets go does not:
// it slides forward as one piece, goes soft while it moves, spreads and is
// carried off. So the soil that goes is cut into parcels of a cubic metre or
// less, each with a place, a speed and a volume. Together they are a layer
// that is as thick as the parcels that lie on each other there (depth-
// integrated SPH, as used for landslides: Pastor et al. 2009, 2015; for lava
// in real time: SCA 2024). Forces on a parcel:
//   1. while it is still a block: the push of the water behind the bank;
//   2. once remoulded: the slope of its own surface, and water that lies on it;
//   3. friction of the bed (Coulomb, at the angle at which soaked grains
//      stop) and of turbulence (Voellmy);
//   4. drag of the flood, which also takes it apart: volume goes to `wash`.
// Parcels keep to the speed of their neighbours, clay longer than sand.
// The caller owns the ground: `bed` is the solid soil without this layer.
#include "PhysicsGranular.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Phys::Mudflow {

constexpr float kCell = .5f;        // m, grid of the layer
constexpr int kSide = 384;          // at most, columns along either axis
constexpr float kParcel = .8f;      // m^3 at launch
constexpr float kReach = 1.35f;     // m, radius of a parcel of that size
constexpr float kGravity = 9.81f;
constexpr float kFastest = 10.f;    // m/s

struct Parcel {
    float x = 0, z = 0, u = 0, w = 0;
    float offX = 0, offZ = 0;       // from the middle of the column it came from
    float volume = 0;
    float loose = 0;                // 0 a piece of the bank .. 1 mud
    float tint = 0;                 // 0 looks like the bank .. 1 looks like mud
    float pore = 0;                 // m^3 of water it gives up per m^3 of soil
    float wait = 0, age = 0, still = 0;
    float push = 0, wayX = 0, wayZ = 0;   // m/s^2 while it is a block, and where to
    unsigned seed = 0;
    Erosion::SoilKind kind = Erosion::SoilKind::Clay;
};
struct Flow { float depth = 0, u = 0, w = 0; };

// How a soil runs. `remould`: s of travel until it is mud. `stick`: 1/s at
// which mud takes on the speed around it. `wash`: how fast a current of 1 m/s
// takes metres off a parcel.
struct Law { float remould, stick, wash; };
inline Law Of(Erosion::SoilKind kind) {
    switch (kind) {
    case Erosion::SoilKind::DrySand: return {.5f, 1.2f, .110f};
    case Erosion::SoilKind::Clay: return {1.1f, 3.f, .075f};
    case Erosion::SoilKind::Snow: return {.6f, 1.6f, .130f};
    default: return {.8f, 2.f, .090f};
    }
}
// What water of `head` metres behind a bank does to a column `tall` metres
// high on a base that has gone soft. The static push on a whole section would
// give .8 m/s^2 for 5 m of water. A film also acts where the section parts, so
// thin parts go first; and the show is on a compressed clock.
inline float Push(float head, float tall) { return 1.8f * kGravity * head / std::max(.5f, head + tall); }

struct Field {
    // The layer on a grid of kCell around the parcels.
    struct Node { float thick = 0, mx = 0, mz = 0, ripe = 0, clay = 0, tint = 0; };
    std::vector<Parcel> parcels;
    std::vector<Node> nodes;
    int nx = 0, nz = 0;
    float x0 = 0, z0 = 0;
    double washed = 0;
    float fastest = 0, mean = 0;             // m/s, last step

    static constexpr float kSettle = 2.4f;   // s at rest until it is ground
    void Clear() { parcels.clear(); nodes.clear(); nx = nz = 0; washed = 0; }
    // Mud spreads: a broken parcel lies wider and thinner than a piece of bank.
    static float Reach(const Parcel& p) { return std::max(.6f, kReach * std::cbrt(p.volume / kParcel)) * (1.f + .5f * p.loose); }
    // The ground gives a parcel up within half a second and takes it back when
    // it has come to rest, so that nothing pops: `Grown` is how far it has left
    // the column it came from, `Ripe` how much of it shows its own shape.
    static float Grown(const Parcel& p) { const float t = std::clamp(p.age / .5f, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
    static float Ripe(const Parcel& p) { return Grown(p) * std::clamp((kSettle - p.still) / 1.2f, 0.f, 1.f); }
    // Where the 3 m ground keeps its volume.
    static float HomeX(const Parcel& p) { return p.x - p.offX * (1.f - Grown(p)); }
    static float HomeZ(const Parcel& p) { return p.z - p.offZ * (1.f - Grown(p)); }

    void Splat() {
        nx = nz = 0;
        nodes.clear();
        if (parcels.empty()) return;
        float x1 = -1.e9f, z1 = -1.e9f;
        x0 = z0 = 1.e9f;
        for (const auto& p : parcels) {
            x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
            z0 = std::min(z0, p.z); z1 = std::max(z1, p.z);
        }
        x0 = kCell * std::floor((x0 - 2.5f) / kCell); z0 = kCell * std::floor((z0 - 2.5f) / kCell);
        nx = std::min(kSide, int((x1 + 2.5f - x0) / kCell) + 2);
        nz = std::min(kSide, int((z1 + 2.5f - z0) / kCell) + 2);
        nodes.resize(size_t(nx) * nz);
        for (const auto& p : parcels) {
            const float r = Reach(p), fx = (p.x - x0) / kCell, fz = (p.z - z0) / kCell, span = r / kCell;
            const int a0 = std::max(0, int(std::ceil(fx - span))), a1 = std::min(nx - 1, int(fx + span));
            const int b0 = std::max(0, int(std::ceil(fz - span))), b1 = std::min(nz - 1, int(fz + span));
            const float peak = 3.f * p.volume / (3.14159265f * r * r), inv = 1.f / (span * span), show = Ripe(p);
            const float clay = p.kind == Erosion::SoilKind::DrySand ? 0.f : 1.f;
            for (int b = b0; b <= b1; ++b) {
                const float dz2 = (float(b) - fz) * (float(b) - fz);
                Node* row = nodes.data() + size_t(b) * nx;
                for (int a = a0; a <= a1; ++a) {
                    const float q = 1.f - ((float(a) - fx) * (float(a) - fx) + dz2) * inv;
                    if (q <= 0) continue;
                    const float h = peak * q * q;
                    Node& o = row[a];
                    o.thick += h; o.mx += h * p.u; o.mz += h * p.w;
                    o.ripe += h * show; o.clay += h * clay; o.tint += h * p.tint;
                }
            }
        }
    }

    // `bed(x, z)`: m, the solid ground. `water(x, z)`: Flow of the flood.
    // `blocked(x, z)`: something stands there. `wash(parcel, m3)`: volume that
    // the flood takes. `rest(parcel)`: it has become ground.
    template<class Bed, class Water, class Blocked, class Wash, class Rest>
    void Step(float dt, Bed&& bed, Water&& water, Blocked&& blocked, Wash&& wash, Rest&& rest) {
        if (parcels.empty()) return;
        if (!nx) Splat();
        // Ground and flood on the same grid, each node when first asked for.
        sites_.assign(nodes.size(), Site{});
        const auto site = [&](size_t k) -> const Site& {
            Site& s = sites_[k];
            if (!s.known) {
                const float x = x0 + kCell * float(k % size_t(nx)), z = z0 + kCell * float(k / size_t(nx));
                const Flow f = water(x, z);
                s = {bed(x, z), f.depth, f.u, f.w, true};
                s.top = s.bed + .54f * f.depth;   // the weight of the water on the mud
            }
            return s;
        };
        struct Local { float bed = 0, top = 0, thick = 0, mx = 0, mz = 0; Flow flood; };
        const auto at = [&](float x, float z) {
            Local o;
            const float fx = std::clamp((x - x0) / kCell, 0.f, float(nx) - 1.001f), fz = std::clamp((z - z0) / kCell, 0.f, float(nz) - 1.001f);
            const int a = int(fx), b = int(fz);
            const float s = fx - a, t = fz - b, w[4]{(1 - s) * (1 - t), s * (1 - t), (1 - s) * t, s * t};
            const size_t k = size_t(a) + size_t(b) * nx, id[4]{k, k + 1, k + nx, k + nx + 1};
            for (int n = 0; n < 4; ++n) {
                const Site& g = site(id[n]);
                const Node& m = nodes[id[n]];
                o.bed += w[n] * g.bed; o.top += w[n] * (g.top + m.thick);
                o.thick += w[n] * m.thick; o.mx += w[n] * m.mx; o.mz += w[n] * m.mz;
                o.flood.depth += w[n] * g.depth; o.flood.u += w[n] * g.u; o.flood.w += w[n] * g.w;
            }
            return o;
        };
        fastest = mean = 0;
        for (size_t n = 0; n < parcels.size();) {
            auto& p = parcels[n];
            if (p.wait > 0) { p.wait -= dt; ++n; continue; }
            const Law law = Of(p.kind);
            p.age += dt;
            const Local here = at(p.x, p.z);
            const float h = std::max(.05f, here.thick);
            const float under = std::clamp(here.flood.depth / .4f, 0.f, 1.f);
            constexpr float e = .75f;
            const float gx = (at(p.x + e, p.z).top - at(p.x - e, p.z).top) / (2 * e);
            const float gz = (at(p.x, p.z + e).top - at(p.x, p.z - e).top) / (2 * e);
            const float steep = std::sqrt(gx * gx + gz * gz), hold = steep > 1.f ? 1.f / steep : 1.f;
            const float block = 1.f - p.loose;
            p.u += dt * (p.push * p.wayX * block - kGravity * gx * hold * p.loose);
            p.w += dt * (p.push * p.wayZ * block - kGravity * gz * hold * p.loose);
            const float ru = here.flood.u - p.u, rw = here.flood.w - p.w, rel = std::sqrt(ru * ru + rw * rw);
            const float drag = 1.f - std::exp(-dt * .8f * under * rel / std::max(.3f, h));
            p.u += ru * drag; p.w += rw * drag;
            const float stick = 1.f - std::exp(-dt * (12.f * block + law.stick * p.loose));
            p.u += (here.mx / h - p.u) * stick; p.w += (here.mz / h - p.w) * stick;
            const float speed = std::sqrt(p.u * p.u + p.w * p.w);
            // Under water that moves the grains hardly touch each other.
            const float flat = Granular::Repose(p.kind, {1, 1, 0}) * (.3f + .7f * p.loose) * (1.f - .65f * under);
            float left = std::max(0.f, speed - dt * kGravity * flat);
            left = std::min(kFastest, left / (1.f + dt * kGravity * left / (400.f * h)));
            if (speed > 1.e-5f) { p.u *= left / speed; p.w *= left / speed; }
            p.loose = std::min(1.f, p.loose + dt * std::min(1.f, left / 1.5f) / law.remould);
            // It takes on the colour of mud more slowly than it breaks up.
            p.tint = std::min(1.f, p.tint + dt * p.loose * .45f / law.remould);
            // A wall of standing soil, or a building, turns it aside.
            const auto shut = [&](float x, float z, float move) {
                return at(x, z).bed > here.bed + 1.2f * std::fabs(move) + .06f || blocked(x, z);
            };
            const float mx = p.u * dt, mz = p.w * dt;
            if (shut(p.x + mx, p.z, mx)) p.u *= -.1f; else p.x += mx;
            if (shut(p.x, p.z + mz, mz)) p.w *= -.1f; else p.z += mz;
            fastest = std::max(fastest, left); mean += left;
            const float side = std::cbrt(p.volume);
            float kept = p.volume - dt * law.wash * p.loose * under * (.3f + rel) * side * side;
            if (kept < .04f) kept = 0;
            const float lost = p.volume - kept;
            if (lost > 0) { p.volume = kept; washed += lost; wash(p, lost); }
            if (kept <= 0) {
                p = parcels.back(); parcels.pop_back();
                continue;
            }
            p.still = left < .15f && (p.loose > .2f || p.age > 6.f) ? p.still + dt : 0.f;
            if (p.still > kSettle) {
                rest(p);
                p = parcels.back(); parcels.pop_back();
                continue;
            }
            ++n;
        }
        Splat();
    }

private:
    struct Site { float bed = 0, depth = 0, u = 0, w = 0; bool known = false; float top = 0; };
    std::vector<Site> sites_;
};

} // namespace Phys::Mudflow
