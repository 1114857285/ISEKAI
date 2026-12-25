#pragma once
// AI_NAV_PHYSICS_SEEPAGE. Water that soaks into a bank, and what it does to
// the soil. One rule for any earthwork, off everywhere unless a map asks for
// it on a small set of columns (Layer::breaches with Soil::Seep). No cell
// outside that set is ever visited.
//
//   1. Water stands against the soil and soaks in. Inside, the height of the
//      saturated soil s spreads as groundwater does (Dupuit-Boussinesq):
//      n ds/dt = div(K s grad(base + s)). No two metres of a bank let it
//      through equally fast, so the far side starts to leak in spots.
//   2. Wet soil slakes: the suction that holds the lumps together goes, and
//      with it the cohesion (Fredlund et al. 1978: apparent cohesion is
//      suction times tan phi_b). Pore water also carries part of the weight.
//   3. A face then stands less steep than it is built. Clay cracks behind the
//      edge first. The soaked soil turns to mud and runs down until it lies
//      nearly flat (Granular::Repose; Soil::Relax moves it), so the bank goes
//      from its toe upwards and its crest sinks.
//   4. What is left is pushed by the water, rho g H^2 / 2, and held by the
//      friction and cohesion along its base. Below one, it goes all at once.
//
// Weeks of seepage pass in some ten seconds: the conductivities are those of
// the game, about 1e4 times a sand. The water that is exchanged with the
// flood is scaled back (kExchange), or the bank would leak like a sieve.
#include "PhysicsGranular.h"

namespace Phys::Seepage {

using Granular::Of;
using Granular::State;
inline constexpr unsigned kWindow = 64;  // columns along a side whose state the ground shader sees
// What one column hands to the flood in one frame: metres of water (negative:
// soaked in), metres of silt, and a word for the ground shader or -1
// (crown_soak.hlsli). The GPU reads the same four floats (WaterSoak). An
// entry with cell = -1 - column carries the second word.
struct Trade { float cell, water, silt, look; };   // look -3: mud (PhysicsWaterMud.h), `water` with the soil in it; -4: crystals of ice (PhysicsElements.h Drags)
inline constexpr float kExchange = .04f;
inline constexpr float kWashed = 1.3f;   // softness of a bank that has leaked for 15 s
inline constexpr float kWater = 9.81f;   // kN/m^3

// Largest drop per metre that a bonded face keeps. Seepage along a slope
// halves its friction (infinite slope: gamma' / gamma). Slaked grains that
// the water leaving the face lifts apart hardly rest on each other at all.
// `now`: the column; `wet`: the share of this face that water runs out of.
inline float Hold(Erosion::SoilKind kind, const State& now, float wet, float thickness) {
    const auto& s = Erosion::Get(kind);
    const float full = std::clamp(wet, 0.f, 1.f) * (1.f - std::clamp(now.ice, 0.f, 1.f));
    const float grip = 1.f - .52f * full - Of(kind).runs * full * full * std::clamp(now.soft, 0.f, 1.f);
    return Erosion::Tan(s.holdDeg) * grip + Granular::Cohesion(kind, now) / (s.unitWeight * std::clamp(thickness, .3f, 4.f));
}

// One column across the line of the push. All lengths in metres.
struct Slice { float height = 0, pore = 0, pond = 0, cohesion = 0, grip = 1; };
// Resistance over push of a row of slices, one metre wide, above the plane
// `cut` metres over the base. `head`: the free water level over the base.
inline float Safety(const Slice* row, int count, float cut, float head, float pitch, const Erosion::Soil& soil) {
    const float push = .5f * kWater * std::max(0.f, head - cut) * std::max(0.f, head - cut);
    if (push <= 0) return 99.f;
    float weight = 0, bond = 0;
    for (int k = 0; k < count; ++k) {
        const float over = row[k].height - cut;
        if (over <= 0) continue;
        const float lift = std::clamp(row[k].pore - cut, 0.f, over);
        weight += pitch * row[k].grip * std::max(0.f, soil.unitWeight * over + kWater * (row[k].pond - lift));
        bond += pitch * row[k].cohesion;
    }
    return (weight * Erosion::Tan(soil.holdDeg) + bond) / push;
}

struct Cell {
    unsigned id = 0;               // column of the height field
    int side[4]{-1, -1, -1, -1};   // -x +x -z +z in the same set, or -1
    float base = 0;                // the ground the bank was built on
    float grain = 1;               // how freely this column lets water through
    float water = 0;               // height of the saturated soil
    float soft = 0, crack = 0;     // 0 firm .. 1 slaked .. kWashed; 0 .. 1
    float ice = 0;                 // height of the soil whose pores are frozen
    float celsius = 10;
    float calm = 0;                // s that it has been flat enough
    bool flows = false;            // mud on the move
    bool gone = false;             // pushed off its base
    Erosion::SoilKind kind = Erosion::SoilKind::Clay;
    State Now(float tall) const {
        return tall > .01f ? State{water / tall, soft, std::min(1.f, ice / tall)} : State{1, soft, 0};
    }
};

// A column that is pushed off its base: `metres`, all of it, after `wait`
// seconds and towards (wayX, wayZ), with `head` metres of water behind it.
struct Fall { unsigned cell; float metres; float wait; int wayX, wayZ; float head; };

struct Field {
    std::vector<Cell> cells;   // ascending id
    unsigned nx = 0;
    float pitch = 1;
    double soaked = 0, seeped = 0, held = 0;   // m^3 of pore water
    float least[2]{99.f, 99.f};                // lowest resistance over push

    void Clear() { cells.clear(); soaked = seeped = held = 0; }
    int Find(unsigned id) const {
        const auto at = std::lower_bound(cells.begin(), cells.end(), id, [](const Cell& c, unsigned v) { return c.id < v; });
        return at != cells.end() && at->id == id ? int(at - cells.begin()) : -1;
    }
    void Link(unsigned width, float l) {
        nx = width; pitch = l;
        for (auto& c : cells) {
            c.side[0] = Find(c.id - 1); c.side[1] = Find(c.id + 1);
            c.side[2] = Find(c.id - nx); c.side[3] = Find(c.id + nx);
        }
    }
    unsigned Beside(const Cell& c, int k) const {
        return k == 0 ? c.id - 1 : k == 1 ? c.id + 1 : k == 2 ? c.id - nx : c.id + nx;
    }
    // `level(id)`: soil surface; `depth(id)`: free water on it. `move(id, m)`:
    // metres of pore water that leave the soil there (negative: soak in).
    template<class Level, class Depth, class Move>
    void Step(float dt, Level&& level, Depth&& depth, Move&& move) {
        change_.assign(cells.size(), 0.f);
        for (size_t n = 0; n < cells.size(); ++n) {
            auto& c = cells[n];
            const auto law = Of(c.kind);
            const float tall = std::max(0.f, float(level(c.id)) - c.base);
            const float open = Granular::Conductivity(c.kind, c.Now(tall).ice);
            const float reach = open * c.grain * dt / law.porosity, pond = depth(c.id);
            if (pond > .05f) {
                const float in = std::min(std::max(0.f, tall - c.water - c.ice), reach);
                change_[n] += in;
                soaked += in * law.porosity * pitch * pitch;
                if (in > 0) move(c.id, -in * law.porosity);
            }
            const float head = c.base + c.water;
            for (int k = 0; k < 4; ++k) {
                if (c.side[k] >= 0) {
                    if (k & 1) continue;   // each pair once, from its upper end
                    const size_t m = size_t(c.side[k]);
                    auto& o = cells[m];
                    const float fall = head - o.base - o.water;
                    const float s = fall > 0 ? c.water : o.water;
                    const float q = open * std::sqrt(c.grain * o.grain) * s * fall * dt / (law.porosity * pitch * pitch);
                    change_[n] -= q; change_[m] += q;
                    continue;
                }
                const unsigned j = Beside(c, k);
                const float wet = depth(j), outside = float(level(j)) + wet, fall = head - outside;
                float q = 0;
                if (fall > 0) q = std::min(c.water * .2f, reach * c.water * fall / (pitch * pitch));
                else if (wet > .05f) q = std::max(-std::max(0.f, tall - c.water - c.ice) * .2f, reach * wet * fall / (pitch * pitch));
                if (q == 0) continue;
                change_[n] -= q;
                (q > 0 ? seeped : soaked) += std::fabs(q) * law.porosity * pitch * pitch;
                move(j, q * law.porosity);
            }
        }
        held = 0;
        for (size_t n = 0; n < cells.size(); ++n) {
            auto& c = cells[n];
            const auto law = Of(c.kind);
            const float tall = std::max(0.f, float(level(c.id)) - c.base);
            c.water = std::max(0.f, c.water + change_[n]);
            c.ice = std::min(c.ice, tall);
            if (c.water > tall - c.ice) {
                // It comes out of the face. Under a pond it has nowhere to go.
                const float out = c.water - tall + c.ice;
                if (depth(c.id) <= .05f || out > .01f) {
                    seeped += out * law.porosity * pitch * pitch;
                    move(c.id, out * law.porosity);
                }
                c.water = tall - c.ice;
            }
            held += c.water * law.porosity * pitch * pitch;
            // Slaked within seconds; after that the outflow goes on washing
            // fines from between the grains, far more slowly.
            c.soft = std::min(kWashed, c.soft + dt * Granular::Slaking(c.kind, c.Now(tall)) * (c.soft < 1 ? 1.f : .02f * law.slake));
        }
    }
    // Faces that are too steep for what is left of their strength crack and
    // begin to run; a row that the water can push off its base goes whole.
    template<class Level, class Depth>
    void Judge(float dt, Level&& level, Depth&& depth, std::vector<Fall>& falls) {
        for (auto& c : cells) {
            if (c.gone) continue;
            const float y = float(level(c.id)), tall = y - c.base;
            if (tall < .15f) { c.crack = 0; c.flows = false; continue; }
            float worst = 0, steep = 0;
            for (int k = 0; k < 4; ++k) {
                const unsigned j = Beside(c, k);
                const float foot = float(level(j)), fall = y - foot;
                if (fall < .1f) continue;
                // Water that stands against a face holds it up. Only what
                // runs out of it pushes the grains apart: the share of the
                // face between the free water and the water inside.
                const float wet = 1.4f * (c.base + c.water - foot - depth(j)) / fall;
                const float over = fall - pitch * Hold(c.kind, c.Now(tall), wet, .5f * fall);
                worst = std::max(worst, over);
                steep = std::max(steep, fall);
            }
            if (c.flows) {
                c.calm = steep < pitch * Granular::Repose(c.kind, c.Now(tall)) + .06f ? c.calm + dt : 0.f;
                if (c.calm > .8f) { c.flows = false; c.crack = 0; }
                continue;
            }
            c.crack = std::clamp(c.crack + dt * (worst > 0 ? std::min(1.4f, .35f + 1.1f * worst) : -.1f), 0.f, 1.f);
            if (c.crack >= 1) { c.flows = true; c.calm = 0; }
        }
        for (int axis = 0; axis < 2; ++axis) Slide(axis, level, depth, falls);
    }

private:
    struct Row { std::vector<int> member; float safety = 99.f, head = 0; int way = 1, line = 0, start = 0; };

    // Rows along one axis with water at one end. Rows lean on their
    // neighbours; one beside a hole has lost part of that support.
    template<class Level, class Depth>
    void Slide(int axis, Level&& level, Depth&& depth, std::vector<Fall>& falls) {
        const int low = 2 * axis, high = low + 1;
        std::vector<Row> rows;
        std::vector<Slice> slices;
        for (size_t n = 0; n < cells.size(); ++n) {
            if (cells[n].side[low] >= 0) continue;   // not the near end of a row
            Row r;
            for (int m = int(n); m >= 0; m = cells[size_t(m)].side[high]) r.member.push_back(m);
            const auto& a = cells[size_t(r.member.front())];
            const auto& b = cells[size_t(r.member.back())];
            r.line = int(axis ? a.id % nx : a.id / nx);
            r.start = int(axis ? a.id / nx : a.id % nx);
            const unsigned i = Beside(a, low), j = Beside(b, high);
            const float up = depth(i) > .3f ? float(level(i)) + depth(i) : -1.e9f;
            const float down = depth(j) > .3f ? float(level(j)) + depth(j) : -1.e9f;
            const float head = std::max(up, down);
            r.way = up >= down ? 1 : -1;
            if (head > -1.e8f) {
                float base = 1.e9f, crest = 0;
                slices.clear();
                for (int m : r.member) base = std::min(base, cells[size_t(m)].base);
                for (int m : r.member) {
                    const auto& c = cells[size_t(m)];
                    Slice s;
                    s.height = c.gone ? 0.f : float(level(c.id)) - base;
                    s.pore = c.base - base + c.water;
                    s.pond = depth(c.id);
                    s.cohesion = Granular::Cohesion(c.kind, c.Now(s.height));
                    s.grip = std::max(.05f, 1.f - 2.f * Of(c.kind).runs * c.soft);
                    crest = std::max(crest, s.height);
                    slices.push_back(s);
                }
                const auto& soil = Erosion::Get(a.kind);
                r.head = head - base;
                if (crest >= .3f)   // else it is open already
                    for (int k = 0; k < 4; ++k)
                        r.safety = std::min(r.safety, Safety(slices.data(), int(slices.size()), .2f * float(k) * crest, head - base, pitch, soil));
            }
            rows.push_back(std::move(r));
        }
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.line != b.line ? a.line < b.line : a.start < b.start; });
        least[axis] = 99.f;
        for (size_t n = 0; n < rows.size(); ++n) {
            auto& r = rows[n];
            if (r.safety >= 98.f) continue;
            const auto beside = [&](size_t m, int off) {
                if (m >= rows.size() || rows[m].line != r.line + off) return 2.f * r.safety;
                if (cells[size_t(rows[m].member.front())].gone) return .6f * r.safety;
                return std::min(rows[m].safety, 2.f * r.safety);
            };
            const float s = .5f * r.safety + .25f * (beside(n - 1, -1) + beside(n + 1, 1));
            least[axis] = std::min(least[axis], s);
            if (s >= 1.f) continue;
            // The whole row lets go together; the dry side a moment earlier,
            // so that it opens up as it slides.
            const auto& middle = cells[size_t(r.member[r.member.size() / 2])];
            const float wait = .25f + .4f * middle.grain / (1.f + middle.grain);
            for (size_t k = 0; k < r.member.size(); ++k) {
                auto& c = cells[size_t(r.member[k])];
                if (c.gone) continue;
                c.gone = true;
                c.crack = 1;
                const float behind = float(r.way > 0 ? r.member.size() - 1 - k : k);
                falls.push_back({c.id, std::max(0.f, float(level(c.id)) - c.base), wait + .05f * behind,
                                 axis ? 0 : r.way, axis ? r.way : 0, r.head});
            }
        }
    }
    std::vector<float> change_;
};

} // namespace Phys::Seepage
