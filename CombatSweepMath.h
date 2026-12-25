#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Pure geometry used by fixed-step melee collision. Keeping it independent of
// the renderer allows frame-boundary and sweep regressions to run deterministically.
namespace CombatSweepMath {
struct Interval {
    float begin = 0.0f;
    float end = 0.0f;
    bool valid = false;
};

inline Interval IntersectActiveWindow(float previous, float current, float start, float end) {
    if (!std::isfinite(previous) || !std::isfinite(current) ||
        !std::isfinite(start) || !std::isfinite(end) || current <= previous || end <= start) {
        return {};
    }
    const float first = (std::max)(previous, start);
    const float last = (std::min)(current, end);
    // Include entering the exact first contact frame once, but never replay a
    // stationary hit-stop sample or the endpoint of an already consumed window.
    return { first, last, current >= start && previous < end && last >= first };
}

template<class V> inline V Subtract(const V& a, const V& b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}
template<class V> inline V Cross(const V& a, const V& b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
template<class V> inline float Dot(const V& a, const V& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

template<class V> struct ClipPlane { V normal; float offset; };
template<class V> struct TimedContact { bool hit = false; float t = 1.0f; V point{}; };

template<class V>
inline std::array<ClipPlane<V>, 6> AxisAlignedBoxPlanes(const V& half) {
    return {{{ {1,0,0}, half.x }, {{-1,0,0}, half.x}, {{0,1,0}, half.y},
        {{0,-1,0}, half.y}, {{0,0,1}, half.z}, {{0,0,-1}, half.z}}};
}

template<class V, std::size_t N>
inline TimedContact<V> FirstSweptBladeContact(const V& oldBase, const V& oldTip,
    const V& base, const V& tip, float radius, const std::array<ClipPlane<V>, N>& planes) {
    const auto finite = [](const V& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    if (!finite(oldBase) || !finite(oldTip) || !finite(base) || !finite(tip) ||
        !std::isfinite(radius) || radius < 0.f) return {};
    struct Vertex { V p; float time; };
    TimedContact<V> first{};
    // Same two triangles as SweptBladeAabb, but carry normalized substep
    // time with each vertex through the clip instead of just asking overlap.
    const auto triangle = [&](Vertex a, Vertex b, Vertex c) {
        std::array<Vertex, 3 + N> initial{ a, b, c }, scratch{};
        auto* polygon = initial.data();
        auto* clipped = scratch.data();
        std::size_t count = 3;
        for (const auto& plane : planes) {
            if (!count) return;
            const float limit = plane.offset + radius * std::sqrt(Dot(plane.normal, plane.normal));
            std::size_t nextCount = 0;
            for (std::size_t i = 0; i < count; ++i) {
                const Vertex& left = polygon[i];
                const Vertex& right = polygon[(i + 1u) % count];
                const float dl = Dot(plane.normal, left.p) - limit;
                const float dr = Dot(plane.normal, right.p) - limit;
                if (dl <= 0.f) {
                    if (nextCount == scratch.size()) return;
                    clipped[nextCount++] = left;
                }
                // Strict straddling: a vertex on the plane was already kept.
                if ((dl < 0.f && dr > 0.f) || (dl > 0.f && dr < 0.f)) {
                    if (nextCount == scratch.size()) return;
                    const float u = dl / (dl - dr);
                    clipped[nextCount++] = { { left.p.x + u * (right.p.x - left.p.x),
                        left.p.y + u * (right.p.y - left.p.y), left.p.z + u * (right.p.z - left.p.z) },
                        left.time + u * (right.time - left.time) };
                }
            }
            std::swap(polygon, clipped);
            count = nextCount;
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (!first.hit || polygon[i].time < first.t) first = { true, polygon[i].time, polygon[i].p };
        }
    };
    triangle({ oldBase, 0.f }, { oldTip, 0.f }, { tip, 1.f });
    triangle({ oldBase, 0.f }, { tip, 1.f }, { base, 1.f });
    return first;
}

template<class V>
inline bool SegmentAabb(const V& from, const V& to, const V& center, const V& half, float radius = 0.0f) {
    float nearT = 0.0f, farT = 1.0f;
    const float origins[] = { from.x - center.x, from.y - center.y, from.z - center.z };
    const float directions[] = { to.x - from.x, to.y - from.y, to.z - from.z };
    const float extents[] = { half.x + radius, half.y + radius, half.z + radius };
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(directions[axis]) <= 1.0e-7f) {
            if (std::fabs(origins[axis]) > extents[axis]) return false;
            continue;
        }
        float a = (-extents[axis] - origins[axis]) / directions[axis];
        float b = (extents[axis] - origins[axis]) / directions[axis];
        if (a > b) std::swap(a, b);
        nearT = (std::max)(nearT, a);
        farT = (std::min)(farT, b);
        if (nearT > farT) return false;
    }
    return true;
}

template<class V>
inline bool TriangleAabb(const V& worldA, const V& worldB, const V& worldC,
    const V& center, const V& half, float radius) {
    const V vertices[] = { Subtract(worldA, center), Subtract(worldB, center), Subtract(worldC, center) };
    const V edges[] = { Subtract(vertices[1], vertices[0]), Subtract(vertices[2], vertices[1]), Subtract(vertices[0], vertices[2]) };
    const V axes[] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const V expanded = { half.x + radius, half.y + radius, half.z + radius };
    const auto separated = [&](const V& axis) {
        if (Dot(axis, axis) < 1.0e-12f) return false;
        const float a = Dot(vertices[0], axis), b = Dot(vertices[1], axis), c = Dot(vertices[2], axis);
        const float reach = expanded.x * std::fabs(axis.x) + expanded.y * std::fabs(axis.y) + expanded.z * std::fabs(axis.z);
        return (std::min)(a, (std::min)(b, c)) > reach || (std::max)(a, (std::max)(b, c)) < -reach;
    };
    for (const V& axis : axes) if (separated(axis)) return false;
    if (separated(Cross(edges[0], edges[1]))) return false;
    for (const V& edge : edges) for (const V& axis : axes) if (separated(Cross(edge, axis))) return false;
    return true;
}

template<class V>
inline bool SweptBladeAabb(const V& oldBase, const V& oldTip, const V& base, const V& tip,
    float radius, const V& center, const V& half) {
    if (SegmentAabb(oldBase, oldTip, center, half, radius) ||
        SegmentAabb(base, tip, center, half, radius)) return true;
    // The two triangles cover the interior crossed by the complete blade, not
    // just the tip path. Temporal pose subdivision captures curved bone motion.
    return TriangleAabb(oldBase, oldTip, tip, center, half, radius) ||
        TriangleAabb(oldBase, tip, base, center, half, radius);
}
}
