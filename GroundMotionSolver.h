#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

// Bounded horizontal motion arithmetic. The caller supplies every real world
// query and owns grounding. This is not navigation or a penetration resolver.
namespace GroundMotion {

struct Vec { float x = 0.0f, z = 0.0f; };

// NPC walking capsule is relative to the entity's feet. A crowd correction
// must keep both the character's physical body and its next walk clear.
struct UprightCapsule {
    float radius = 0.34f, height = 1.75f, x = 0.0f, y = 0.875f, z = 0.0f;
};
inline UprightCapsule WalkingCapsule(float halfX, float halfY, float halfZ,
    float x, float y, float z) {
    const float radius=(std::max)(0.24f,(std::max)(halfX,halfZ)*0.82f);
    return {radius,(std::max)(radius*2.0f+0.05f,halfY*2.0f),x,y,z};
}
inline UprightCapsule CrowdWorldClearance(float bodyRadius, float bodyHeight, UprightCapsule walk) {
    // Capsule as a sphere swept on a vertical spine. Enclose both spines.
    // Merely taking max(height) clips the end caps when one radius is larger.
    const float radius=(std::max)(bodyRadius,walk.radius+std::hypot(walk.x,walk.z));
    const float low=(std::min)(bodyRadius,walk.y-walk.height*0.5f+walk.radius);
    const float high=(std::max)(bodyHeight-bodyRadius,walk.y+walk.height*0.5f-walk.radius);
    return {radius,high-low+radius*2.0f,0.0f,(low+high)*0.5f,0.0f};
}
inline constexpr float WalkingWallGapMeters=0.035f;

struct Contact {
    bool hit = false, startPenetrating = false;
    float distance = 0.0f;
    Vec normal = {};
    float normalY = 0.0f, penetrationDepth = 0.0f;
    uint64_t ownerKey = 0;
};
struct Segment {
    Vec offset = {}, request = {}, accepted = {};
    Contact contact = {};
};
struct Result {
    Vec delta = {};
    float pathMeters = 0.0f;
    unsigned queryCount = 0, segmentCount = 0;
    std::array<Segment, 3> segments = {};
    bool invalidContact = false, startPenetrating = false;
};

namespace Detail {
constexpr float MinTravel = 0.0001f;
constexpr float MaxNormalY = 0.0001f;
inline bool Finite(Vec v) { return std::isfinite(v.x) && std::isfinite(v.z); }
inline double Length(Vec v) { return std::hypot(static_cast<double>(v.x), static_cast<double>(v.z)); }
inline double Dot(Vec a, Vec b) { return static_cast<double>(a.x) * b.x + static_cast<double>(a.z) * b.z; }
inline Vec Scale(Vec v, double scale) { return { static_cast<float>(v.x * scale), static_cast<float>(v.z * scale) }; }
inline Vec Add(Vec a, Vec b) { return { a.x + b.x, a.z + b.z }; }
inline Vec Sub(Vec a, Vec b) { return { a.x - b.x, a.z - b.z }; }
inline Vec BoundLength(Vec value, double maximum) {
    double length = Length(value);
    if (length <= maximum) return value;
    value = Scale(value, maximum / length);
    // Float component rounding must not manufacture travel beyond the budget.
    for (unsigned i = 0; i < 3 && Length(value) > maximum; ++i) {
        value.x = std::nextafter(value.x, 0.0f);
        value.z = std::nextafter(value.z, 0.0f);
    }
    return Length(value) <= maximum ? value : Vec{};
}

inline bool ContactFinite(const Contact& c) {
    return std::isfinite(c.distance) && c.distance >= 0.0f && Finite(c.normal) &&
        std::isfinite(c.normalY) && std::isfinite(c.penetrationDepth) && c.penetrationDepth >= 0.0f;
}

// Project onto the intersection of the already encountered outward half-planes.
// In 2D the closest feasible vector is the original, a boundary projection, or
// zero. Re-clipping once per plane can reintroduce motion into an earlier wall.
inline Vec Constrain(Vec requested, const std::array<Vec, 3>& planes, unsigned count) {
    const double tolerance = 2.0e-7 * Length(requested);
    auto feasible = [&](Vec candidate) {
        if (!Finite(candidate)) return false;
        for (unsigned i = 0; i < count; ++i) {
            if (Dot(candidate, planes[i]) < -tolerance) return false;
        }
        return true;
    };
    if (feasible(requested)) return requested;
    Vec best = {};
    double bestError = Dot(requested, requested);
    for (unsigned i = 0; i < count; ++i) {
        const Vec candidate = Sub(requested, Scale(planes[i], Dot(requested, planes[i])));
        if (!feasible(candidate)) continue;
        const Vec difference = Sub(candidate, requested);
        const double error = Dot(difference, difference);
        if (std::isfinite(error) && error < bestError) { best = candidate; bestError = error; }
    }
    return best;
}
} // namespace Detail

inline bool TryHorizontalNormal(const Contact& contact, Vec& normal) {
    normal = {};
    if (!contact.hit || contact.startPenetrating || !Detail::ContactFinite(contact) ||
        std::fabs(contact.normalY) > Detail::MaxNormalY) return false;
    const double length = Detail::Length(contact.normal);
    if (!std::isfinite(length) || length <= 1.0e-6) return false;
    normal = Detail::Scale(contact.normal, 1.0 / length);
    return Detail::Finite(normal);
}

// Query has signature Contact(Vec offset, Vec delta). offset is relative to the
// original root position. Each segment records one query, including blocked or
// invalid queries with zero accepted motion. At most three queries are issued.
// On later failure, previously accepted safe segments remain in the result.
template<class Query>
Result Solve(Vec request, float skin, Query query) {
    Result result;
    if (!Detail::Finite(request) || !std::isfinite(skin) || skin < 0.0f) {
        result.invalidContact = true;
        return result;
    }
    const double initialLength = Detail::Length(request);
    if (!std::isfinite(initialLength) || initialLength > (std::numeric_limits<float>::max)()) {
        result.invalidContact = true;
        return result;
    }
    std::array<Vec, 3> planes = {};
    unsigned planeCount = 0;
    double path = 0.0;
    Vec remaining = request;
    for (unsigned iteration = 0; iteration < result.segments.size(); ++iteration) {
        double length = Detail::Length(remaining);
        const double budget = (std::max)(0.0, initialLength - path);
        if (!Detail::Finite(remaining) || !std::isfinite(length)) { result.invalidContact = true; break; }
        if (length <= Detail::MinTravel || budget <= Detail::MinTravel) break;
        if (length > budget) { remaining = Detail::BoundLength(remaining, budget); length = Detail::Length(remaining); }
        if (length <= Detail::MinTravel) break;

        Segment& segment = result.segments[result.segmentCount++];
        segment.offset = result.delta;
        segment.request = remaining;
        segment.contact = query(segment.offset, segment.request);
        ++result.queryCount;
        const Contact& contact = segment.contact;
        if (!Detail::ContactFinite(contact) || (contact.startPenetrating && !contact.hit)) {
            result.invalidContact = true;
            break;
        }
        if (contact.startPenetrating) { result.startPenetrating = true; break; }

        Vec normal = {};
        if (contact.hit && !TryHorizontalNormal(contact, normal)) {
            result.invalidContact = true;
            break;
        }
        const double acceptedLength = contact.hit
            ? (std::max)(0.0, (std::min)(length, static_cast<double>(contact.distance) - skin)) : length;
        if (acceptedLength > Detail::MinTravel) {
            const Vec accepted = Detail::BoundLength(Detail::Scale(remaining, acceptedLength / length), (std::min)(acceptedLength, budget));
            const Vec endpoint = Detail::Add(result.delta, accepted);
            const double actualLength = Detail::Length(accepted);
            if (!Detail::Finite(accepted) || !Detail::Finite(endpoint) || !std::isfinite(actualLength)) {
                result.invalidContact = true;
                break;
            }
            if (actualLength > Detail::MinTravel) {
                segment.accepted = accepted;
                result.delta = endpoint;
                path += actualLength;
                result.pathMeters = static_cast<float>(path);
            }
        }
        if (!contact.hit) break;

        planes[planeCount++] = normal;
        const Vec unconsumed = Detail::Sub(remaining, segment.accepted);
        const Vec constrained = Detail::Constrain(unconsumed, planes, planeCount);
        if (!Detail::Finite(constrained)) { result.invalidContact = true; break; }
        // A repeated tangent/away zero-distance report must not cause retries
        // without progress. No unchecked remainder is applied on termination.
        if (Detail::Length(segment.accepted) <= Detail::MinTravel &&
            Detail::Length(Detail::Sub(constrained, remaining)) <= Detail::MinTravel) break;
        remaining = constrained;
    }
    return result;
}
} // namespace GroundMotion
