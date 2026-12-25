#pragma once
// AI_NAV_PHYSICS_LOAD_GRAPH. Top-down weight accumulation on a support graph
// (the structural graph of Red Faction: Guerrilla, Eric Arnold and Rafael
// Rivera, GDC 2009 "Physics-driven destruction"): every node passes its own
// weight plus everything resting on it to the nodes below it, split by
// contact area; the ground takes its share and ends the path. A node whose
// load exceeds its capacity is crushed. The graph is evaluated only after
// damage, so a standing city costs nothing; crushing a few overloaded nodes
// per evaluation turns one lost support into a progressive collapse.
//
// Detachment (a part with no path to the ground) stays with the GPU
// union-find (fracture_skin.hlsl Bearing); this graph only judges loads.
#include <algorithm>
#include <cstdint>
#include <vector>

namespace Phys::LoadGraph {

struct Node {
    float weight = 0;      // kN
    float capacity = 0;    // kN the node's weakest horizontal section can carry
    float height = 0;      // m, for the top-down order
    float earth = 0;       // m^2 of contact with the ground
};
struct Edge { std::uint32_t lower, upper; float area; };   // `lower` carries `upper` over `area` m^2

// Area fraction of the original footing still in contact. A disturbed
// sample carries half the pressure of intact ground (specification 3.3).
inline float Bearing(float held, float loose, float initial) {
    if (initial <= 0) return 1.f;
    return std::clamp((held - .5f * std::clamp(loose, 0.f, held)) / initial, 0.f, 1.f);
}
// A broken bottom voxel can be missing from both the smallest section and
// the footprint. Those restrictions are in series: never square their loss.
inline float EffectiveSection(float section, float original, float held, float loose, float initial) {
    if (held <= 0 || initial <= 0) return section; // only other edges, if any, can carry the load
    return std::min(section, original * Bearing(held, 0, initial)) * Bearing(held, loose, held);
}

// Pre-sort once. Geometry edits change areas, not the order of the nodes.
// First trace live paths from ground to roof. A hanging pier, even if still
// joined to a beam, cannot take any of the beam's load. Only after this
// trace can the other piers receive their share of the weight.
struct Schedule {
    using U = std::uint32_t;
    std::vector<U> order, first, list;
    std::vector<float> supported;
    void Build(const std::vector<Node>& nodes, const std::vector<Edge>& edges) {
        const auto n = U(nodes.size());
        order.resize(n);
        supported.resize(n);
        for (U i = 0; i < n; ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](U a, U b) {
            return nodes[a].height == nodes[b].height ? a < b : nodes[a].height > nodes[b].height;
        });
        std::vector<U> rank(n);
        for (U r = 0; r < n; ++r) rank[order[r]] = r;
        first.assign(n + 1, 0);
        for (const auto& e : edges) if (rank[e.lower] > rank[e.upper]) ++first[e.upper + 1];
        for (U i = 0; i < n; ++i) first[i + 1] += first[i];
        list.resize(first[n]);
        auto fill = first;
        for (U k = 0; k < edges.size(); ++k) {
            const auto& e = edges[k];
            if (rank[e.lower] > rank[e.upper]) list[fill[e.upper]++] = k;
        }
    }
    void Evaluate(const std::vector<Node>& nodes, const std::vector<Edge>& edges, std::vector<float>& load) {
        load.resize(nodes.size());
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const U u = *it;
            float area = nodes[u].earth;
            for (U k = first[u]; k < first[u + 1]; ++k) {
                const auto& e = edges[list[k]];
                if (supported[e.lower] > 0) area += e.area;
            }
            supported[u] = area;
            load[u] = area > 0 ? nodes[u].weight : 0.f;
        }
        for (U u : order) {
            if (supported[u] <= 0) continue;
            const float pressure = load[u] / supported[u];
            for (U k = first[u]; k < first[u + 1]; ++k) {
                const auto& e = edges[list[k]];
                if (supported[e.lower] > 0) load[e.lower] += pressure * e.area;
            }
        }
    }
};

inline void Accumulate(const std::vector<Node>& nodes, const std::vector<Edge>& edges, std::vector<float>& load) {
    Schedule schedule;
    schedule.Build(nodes, edges);
    schedule.Evaluate(nodes, edges, load);
}

struct Overload { std::uint32_t node; float ratio; };
// Nodes past their capacity, worst first.
inline std::vector<Overload> Overloaded(const std::vector<Node>& nodes, const std::vector<float>& load) {
    std::vector<Overload> out;
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].capacity > 0 && load[i] > nodes[i].capacity) out.push_back({i, load[i] / nodes[i].capacity});
    std::sort(out.begin(), out.end(), [](const Overload& a, const Overload& b) { return a.ratio > b.ratio; });
    return out;
}

} // namespace Phys::LoadGraph
