#pragma once
#include "AiNativeFixtureLighting.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// Shared, bounded CPU quadrature for architectural diffuse first bounce.
// This is not a path tracer, specular GI, dynamic geometry solver or evidence
// that any renderer pixel consumed the result. Units match the native relative
// point-light model; these values are not calibrated lux.
namespace AiNativeDiffuseBounce {
using Box = AiNativeFixtureLighting::Box;
using Volume = AiNativeFixtureLighting::Volume;
inline constexpr unsigned ProbeCount = 8;
inline constexpr unsigned DirectionCount = 6;
inline constexpr unsigned IrradianceCount = ProbeCount * DirectionCount;
inline constexpr unsigned MaxSurfaces = 128;
inline constexpr unsigned FaceSubdivisions = 4;
inline constexpr unsigned MaxRefinementDepth = 2;
inline constexpr unsigned MaxSamples = MaxSurfaces * 6 * 16 * 16;
inline constexpr float ProbeLowFraction = 0.17f;
inline constexpr float ProbeHighFraction = 0.83f;
inline constexpr float RayOffsetMeters = 0.001f;

struct Surface {
    Box bounds;
    // Caller supplies linear diffuse reflectance, including its metallic
    // policy. Do not include overlapping visual trim as another reflector.
    DirectX::XMFLOAT3 reflectanceLinear = {};
};
struct Counters {
    unsigned surfaceCount = 0;
    unsigned sampleCount = 0;
    unsigned refinedCellCount = 0;
    unsigned litSampleCount = 0;
    unsigned validProbeCount = 0;
    unsigned lightBlockedSampleCount = 0;
    unsigned probeBlockedSegmentCount = 0;
};
enum class Error {
    None, DisabledVolume, InvalidInput, SurfaceBudgetExceeded,
    InvalidSurface, SampleBudgetExceeded, NumericalOverflow
};
struct Grid {
    bool valid = false;
    Error error = Error::None;
    // Exact mathematical inputs only, not Runtime/world identity evidence.
    std::uint64_t inputFingerprint = 0;
    Counters counters;
    // Probe index = xBit | (yBit << 1) | (zBit << 2).
    std::array<DirectX::XMFLOAT3, ProbeCount> positions = {};
    // probe * 6 + axis, axes = +X,-X,+Y,-Y,+Z,-Z. RGB is irradiance;
    // w=1 means this probe is outside every supplied architectural blocker.
    // Receiver BRDF and runtime global intensity remain caller-owned.
    std::array<DirectX::XMFLOAT4, IrradianceCount> irradiance = {};
};

namespace Detail {
inline double Component(const DirectX::XMFLOAT3& p, unsigned axis) {
    return axis == 0 ? p.x : (axis == 1 ? p.y : p.z);
}
inline bool Finite(const DirectX::XMFLOAT3& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
inline bool ValidBox(const Box& b) {
    if (!Finite(b.minimum) || !Finite(b.maximum)) return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const double span = Component(b.maximum, axis) - Component(b.minimum, axis);
        if (!(span > 0) || span > (std::numeric_limits<float>::max)()) return false;
    }
    return true;
}
inline bool ValidColor(const DirectX::XMFLOAT3& p, bool reflectance) {
    if (!Finite(p)) return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const double value = Component(p, axis);
        if (value < 0 || (reflectance && value > 1)) return false;
    }
    return true;
}
inline DirectX::XMFLOAT3 Point(const double p[3]) {
    return {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
}
inline double DistanceSquared(const double p[3], const DirectX::XMFLOAT3& q) {
    double result = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const double d = Component(q, axis) - p[axis];
        result += d * d;
    }
    return result;
}
inline bool Blocked(const Volume& volume, const DirectX::XMFLOAT3& from,
                    const DirectX::XMFLOAT3& to) {
    return AiNativeFixtureLighting::VolumeBlocks(volume,from,to);
}
inline void HashWord(std::uint64_t& hash, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        hash ^= (value >> shift) & 0xff;
        hash *= UINT64_C(1099511628211);
    }
}
inline void HashFloat(std::uint64_t& hash, float value) {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "32-bit float required");
    std::memcpy(&bits, &value, sizeof(bits));
    HashWord(hash, bits);
}
inline std::uint32_t FloatBits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}
inline bool BoxLess(const Box& a, const Box& b) {
    for (unsigned end = 0; end < 2; ++end) for (unsigned axis = 0; axis < 3; ++axis) {
        const auto av = FloatBits(static_cast<float>(Component(end ? a.maximum : a.minimum, axis)));
        const auto bv = FloatBits(static_cast<float>(Component(end ? b.maximum : b.minimum, axis)));
        if (av != bv) return av < bv;
    }
    return false;
}
inline std::array<std::size_t, MaxSurfaces> CanonicalOrder(const std::vector<Surface>& surfaces) {
    std::array<std::size_t, MaxSurfaces> order = {};
    const auto count = (std::min)(surfaces.size(), static_cast<std::size_t>(MaxSurfaces));
    for (std::size_t i = 0; i < count; ++i) order[i] = i;
    std::sort(order.begin(), order.begin() + count, [&](std::size_t a, std::size_t b) {
        if (BoxLess(surfaces[a].bounds, surfaces[b].bounds)) return true;
        if (BoxLess(surfaces[b].bounds, surfaces[a].bounds)) return false;
        for (unsigned axis = 0; axis < 3; ++axis) {
            const auto av = FloatBits(static_cast<float>(Component(surfaces[a].reflectanceLinear, axis)));
            const auto bv = FloatBits(static_cast<float>(Component(surfaces[b].reflectanceLinear, axis)));
            if (av != bv) return av < bv;
        }
        return false;
    });
    return order;
}
inline void HashPoint(std::uint64_t& hash, const DirectX::XMFLOAT3& p) {
    HashFloat(hash, p.x); HashFloat(hash, p.y); HashFloat(hash, p.z);
}
inline void HashBox(std::uint64_t& hash, const Box& box) {
    HashPoint(hash, box.minimum); HashPoint(hash, box.maximum);
}
struct BakeContext {
    const Volume& volume;
    DirectX::XMFLOAT3 lightPosition, lightColorLinear;
    double intensity, radiusSquared;
    Grid& grid;
    std::array<bool, ProbeCount> probeValid = {};
    std::array<std::array<double, 3>, IrradianceCount> sum = {};
};

inline void IntegrateCell(BakeContext& ctx, const Surface& surface,
                          unsigned normalAxis, double sign, double plane,
                          unsigned uAxis, unsigned vAxis,
                          double u0, double u1, double v0, double v1, unsigned depth) {
    double sample[3] = {};
    sample[normalAxis] = plane;
    sample[uAxis] = (u0 + u1) * 0.5;
    sample[vAxis] = (v0 + v1) * 0.5;
    // Refine only near a source/probe, always within a fixed depth and total
    // sample bound. Every child has its actual area. There is no energy gain
    // or empirical form-factor cap. This remains midpoint quadrature and does
    // not claim an exact near-field integral of a finite rectangle.
    const double span = (std::max)(u1 - u0, v1 - v0);
    bool refine = DistanceSquared(sample, ctx.lightPosition) < span * span;
    for (unsigned probe = 0; probe < ProbeCount && !refine; ++probe)
        refine = ctx.probeValid[probe] && DistanceSquared(sample, ctx.grid.positions[probe]) < span * span;
    if (refine && depth < MaxRefinementDepth) {
        ++ctx.grid.counters.refinedCellCount;
        const double um = (u0 + u1) * 0.5, vm = (v0 + v1) * 0.5;
        for (unsigned child = 0; child < 4; ++child)
            IntegrateCell(ctx, surface, normalAxis, sign, plane, uAxis, vAxis,
                child & 1 ? um : u0, child & 1 ? u1 : um,
                child & 2 ? vm : v0, child & 2 ? v1 : vm, depth + 1);
        return;
    }
    if (ctx.grid.counters.sampleCount >= MaxSamples) {
        ctx.grid.error = Error::SampleBudgetExceeded;
        return;
    }
    ++ctx.grid.counters.sampleCount;
    // The bounding grid may span an L-shaped recess or stair opening. A sample
    // outside the exact native receiver union carries no reflecting area.
    if(!AiNativeFixtureLighting::ContainsReceiver(ctx.volume,Point(sample),-.00001f))return;
    const double lightDistanceSquared = DistanceSquared(sample, ctx.lightPosition);
    if (!(lightDistanceSquared > 1e-12) || lightDistanceSquared >= ctx.radiusSquared) return;
    const double lightCosine = sign * (Component(ctx.lightPosition, normalAxis) - plane) /
        std::sqrt(lightDistanceSquared);
    if (!(lightCosine > 0)) return;
    double exterior[3] = {sample[0], sample[1], sample[2]};
    exterior[normalAxis] += sign * RayOffsetMeters;
    const auto rayOrigin = Point(exterior);
    if (Blocked(ctx.volume, ctx.lightPosition, rayOrigin)) {
        ++ctx.grid.counters.lightBlockedSampleCount;
        return;
    }
    const double range = 1.0 - lightDistanceSquared / ctx.radiusSquared;
    // Matches current native point-light range cutoff and .25 m^2 near clamp.
    // Global runtime intensity is NOT included here; the shader applies it once.
    const double direct = ctx.intensity * range * range * lightCosine /
        (std::max)(lightDistanceSquared, 0.25);
    constexpr double InvPi = 0.31830988618379067154;
    double outgoing[3] = {};
    for (unsigned channel = 0; channel < 3; ++channel)
        outgoing[channel] = Component(surface.reflectanceLinear, channel) *
            Component(ctx.lightColorLinear, channel) * direct * InvPi;
    if (!(outgoing[0] > 0 || outgoing[1] > 0 || outgoing[2] > 0)) return;
    ++ctx.grid.counters.litSampleCount;
    const double area = (u1 - u0) * (v1 - v0);
    for (unsigned probe = 0; probe < ProbeCount; ++probe) {
        if (!ctx.probeValid[probe]) continue;
        const auto& position = ctx.grid.positions[probe];
        const double distanceSquared = DistanceSquared(sample, position);
        if (!(distanceSquared > 1e-12)) continue;
        const double inverseDistance = 1.0 / std::sqrt(distanceSquared);
        const double surfaceCosine = sign * (Component(position, normalAxis) - plane) * inverseDistance;
        if (!(surfaceCosine > 0)) continue;
        if (Blocked(ctx.volume, rayOrigin, position)) {
            ++ctx.grid.counters.probeBlockedSegmentCount;
            continue;
        }
        const double coupling = surfaceCosine * area / distanceSquared;
        for (unsigned axis = 0; axis < 3; ++axis) {
            const double incoming = (sample[axis] - Component(position, axis)) * inverseDistance;
            const unsigned direction = axis * 2 + (incoming >= 0 ? 0 : 1);
            const double projectedCoupling = coupling * std::fabs(incoming);
            for (unsigned channel = 0; channel < 3; ++channel)
                ctx.sum[probe * DirectionCount + direction][channel] += outgoing[channel] * projectedCoupling;
        }
    }
}
} // namespace Detail

inline std::uint64_t InputFingerprint(const Volume& volume,
    const DirectX::XMFLOAT3& lightPosition, const DirectX::XMFLOAT3& lightColorLinear,
    float intensityRelative, float rangeMeters, const std::vector<Surface>& surfaces) {
    std::uint64_t hash = UINT64_C(14695981039346656037);
    // Version mathematical choices too, so changed quadrature cannot reuse an
    // old bake. Canonical exact-float ordering avoids enumeration-order dirty
    // events; bit ordering also stays well-defined for rejected NaN inputs.
    Detail::HashWord(hash, 2); Detail::HashWord(hash, FaceSubdivisions);
    Detail::HashWord(hash, MaxRefinementDepth); Detail::HashFloat(hash, RayOffsetMeters);
    Detail::HashFloat(hash, ProbeLowFraction); Detail::HashFloat(hash, ProbeHighFraction);
    Detail::HashWord(hash, volume.enabled ? 1 : 0); Detail::HashBox(hash, volume.room);
    Detail::HashWord(hash, volume.receiverCount);
    std::array<unsigned,AiNativeFixtureLighting::MaxReceiverBoxes> receiverOrder={};
    const auto receiverCount=(std::min)(volume.receiverCount,AiNativeFixtureLighting::MaxReceiverBoxes);
    for(unsigned i=0;i<receiverCount;++i)receiverOrder[i]=i;
    std::sort(receiverOrder.begin(),receiverOrder.begin()+receiverCount,[&](unsigned a,unsigned b){
        return Detail::BoxLess(volume.receivers[a],volume.receivers[b]);});
    for(unsigned i=0;i<receiverCount;++i)Detail::HashBox(hash,volume.receivers[receiverOrder[i]]);
    Detail::HashWord(hash, volume.blockerCount);
    std::array<unsigned, AiNativeFixtureLighting::MaxExactBlockers> blockerOrder = {};
    const auto blockerCount = AiNativeFixtureLighting::SafeBlockerCount(volume);
    for (unsigned i = 0; i < blockerCount; ++i) blockerOrder[i] = i;
    std::sort(blockerOrder.begin(), blockerOrder.begin() + blockerCount, [&](unsigned a, unsigned b) {
        return Detail::BoxLess(AiNativeFixtureLighting::GetBlocker(volume,a), AiNativeFixtureLighting::GetBlocker(volume,b));
    });
    for (unsigned i = 0; i < blockerCount; ++i) Detail::HashBox(hash, AiNativeFixtureLighting::GetBlocker(volume,blockerOrder[i]));
    // Do not change legacy fingerprints. New profiles are separate cache data.
    if(volume.occlusionProfile) Detail::HashWord(hash,0xB0000000u|volume.occlusionProfile);
    Detail::HashPoint(hash, lightPosition); Detail::HashPoint(hash, lightColorLinear);
    Detail::HashFloat(hash, intensityRelative); Detail::HashFloat(hash, rangeMeters);
    Detail::HashWord(hash, static_cast<std::uint32_t>(surfaces.size()));
    const auto order = Detail::CanonicalOrder(surfaces);
    for (std::size_t i = 0; i < (std::min)(surfaces.size(), static_cast<std::size_t>(MaxSurfaces)); ++i) {
        Detail::HashBox(hash, surfaces[order[i]].bounds);
        Detail::HashPoint(hash, surfaces[order[i]].reflectanceLinear);
    }
    return hash;
}

inline Grid Bake(const Volume& inputVolume, const DirectX::XMFLOAT3& lightPosition,
    const DirectX::XMFLOAT3& lightColorLinear, float intensityRelative,
    float rangeMeters, const std::vector<Surface>& surfaces) {
    // Rebuild from all current exact source boxes, never trust an old derived
    // tree after material/history/source edits. Legacy storage stays unchanged.
    Volume volume=inputVolume;
    const bool blockersValid=AiNativeFixtureLighting::BuildVolumeBvh(volume);
    Grid result;
    result.inputFingerprint = InputFingerprint(volume, lightPosition, lightColorLinear,
        intensityRelative, rangeMeters, surfaces);
    if (!volume.enabled) { result.error = Error::DisabledVolume; return result; }
    if (!Detail::ValidBox(volume.room) || !AiNativeFixtureLighting::ValidateReceiverRegion(volume) || !Detail::Finite(lightPosition) ||
        !AiNativeFixtureLighting::ContainsReceiver(volume, lightPosition) ||
        !Detail::ValidColor(lightColorLinear, false) || !std::isfinite(intensityRelative) ||
        intensityRelative < 0 || !std::isfinite(rangeMeters) || !(rangeMeters > 0) ||
        !blockersValid) {
        result.error = Error::InvalidInput; return result;
    }
    if (surfaces.size() > MaxSurfaces) { result.error = Error::SurfaceBudgetExceeded; return result; }
    for (unsigned i = 0; i < volume.blockerCount; ++i) {
        const auto& blocker=AiNativeFixtureLighting::GetBlocker(volume,i);
        if (!Detail::ValidBox(blocker)) { result.error = Error::InvalidInput; return result; }
        // Existing Blocks uses float subtractions: reject inputs that could
        // overflow its finite-segment/slab arithmetic instead of hiding NaNs.
        for (unsigned axis = 0; axis < 3; ++axis) {
            const double span = (std::max)(Detail::Component(volume.room.maximum, axis), Detail::Component(blocker.maximum, axis)) -
                (std::min)(Detail::Component(volume.room.minimum, axis), Detail::Component(blocker.minimum, axis));
            if (span > (std::numeric_limits<float>::max)()) { result.error = Error::InvalidInput; return result; }
        }
    }
    for (const auto& surface : surfaces)
        if (!Detail::ValidBox(surface.bounds) || !Detail::ValidColor(surface.reflectanceLinear, true)) {
            result.error = Error::InvalidSurface; return result;
        }
    result.counters.surfaceCount = static_cast<unsigned>(surfaces.size());
    Detail::BakeContext context{volume, lightPosition, lightColorLinear, intensityRelative,
        static_cast<double>(rangeMeters) * rangeMeters, result};
    for (unsigned probe = 0; probe < ProbeCount; ++probe) {
        double point[3] = {};
        for (unsigned axis = 0; axis < 3; ++axis) {
            const double minimum = Detail::Component(volume.room.minimum, axis);
            const double span = Detail::Component(volume.room.maximum, axis) - minimum;
            point[axis] = minimum + span * (probe & (1u << axis) ? ProbeHighFraction : ProbeLowFraction);
        }
        result.positions[probe] = Detail::Point(point);
        bool valid = AiNativeFixtureLighting::ContainsReceiver(volume,result.positions[probe]);
        for (unsigned i = 0; i < volume.blockerCount && valid; ++i)
            valid = !AiNativeFixtureLighting::Contains(AiNativeFixtureLighting::GetBlocker(volume,i), result.positions[probe]);
        context.probeValid[probe] = valid;
        result.counters.validProbeCount += valid ? 1 : 0;
    }
    // Iterate only caller-provided physical faces. Clip their tangent spans to
    // the room; never project an outside face onto a fabricated room boundary.
    const auto order = Detail::CanonicalOrder(surfaces);
    if (intensityRelative > 0) for (std::size_t surfaceIndex = 0; surfaceIndex < surfaces.size(); ++surfaceIndex) {
        const auto& surface = surfaces[order[surfaceIndex]];
        for (unsigned axis = 0; axis < 3; ++axis) for (unsigned side = 0; side < 2; ++side) {
            const double plane = Detail::Component(side ? surface.bounds.maximum : surface.bounds.minimum, axis);
            if (plane < Detail::Component(volume.room.minimum, axis) ||
                plane > Detail::Component(volume.room.maximum, axis)) continue;
            const unsigned uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
            const double u0 = (std::max)(Detail::Component(surface.bounds.minimum, uAxis), Detail::Component(volume.room.minimum, uAxis));
            const double u1 = (std::min)(Detail::Component(surface.bounds.maximum, uAxis), Detail::Component(volume.room.maximum, uAxis));
            const double v0 = (std::max)(Detail::Component(surface.bounds.minimum, vAxis), Detail::Component(volume.room.minimum, vAxis));
            const double v1 = (std::min)(Detail::Component(surface.bounds.maximum, vAxis), Detail::Component(volume.room.maximum, vAxis));
            if (!(u1 > u0 && v1 > v0)) continue;
            for (unsigned u = 0; u < FaceSubdivisions; ++u) for (unsigned v = 0; v < FaceSubdivisions; ++v)
                Detail::IntegrateCell(context, surface, axis, side ? 1.0 : -1.0, plane, uAxis, vAxis,
                    u0 + (u1 - u0) * u / FaceSubdivisions, u0 + (u1 - u0) * (u + 1) / FaceSubdivisions,
                    v0 + (v1 - v0) * v / FaceSubdivisions, v0 + (v1 - v0) * (v + 1) / FaceSubdivisions, 0);
        }
    }
    if (result.error != Error::None) return result;
    for (unsigned i = 0; i < IrradianceCount; ++i) {
        for (unsigned channel = 0; channel < 3; ++channel)
            if (!std::isfinite(context.sum[i][channel]) || context.sum[i][channel] < 0 ||
                context.sum[i][channel] > (std::numeric_limits<float>::max)()) {
                result.error = Error::NumericalOverflow; result.irradiance = {}; return result;
            }
        result.irradiance[i] = {static_cast<float>(context.sum[i][0]), static_cast<float>(context.sum[i][1]),
            static_cast<float>(context.sum[i][2]), context.probeValid[i / DirectionCount] ? 1.0f : 0.0f};
    }
    result.valid = true;
    return result;
}
} // namespace AiNativeDiffuseBounce
