#pragma once
#include "AiNativeRoomBounceBinding.h"
#include <utility>

// Publisher-only CPU candidate. No Live registration, ECS/world reads, GPU,
// history or second Journal. An adapter must verify ownership, revision and
// binding, gather current native geometry through its existing room selector,
// then revalidate these source-bound snapshots before its authoritative write.
// Opaque keys are equality tokens only; they do not confer mutation authority.
namespace AiNativeMaterialTransaction {
using SourceIdentity = std::uint64_t;
using Box = AiNativeFixtureLighting::Box;
using Volume = AiNativeFixtureLighting::Volume;
inline constexpr unsigned MaxFixtures = 16;
inline constexpr unsigned MaxSurfacesPerFixture = AiNativeDiffuseBounce::MaxSurfaces;
inline constexpr unsigned MaxTotalSamples = MaxFixtures * AiNativeDiffuseBounce::MaxSamples;

struct Parameters {
    DirectX::XMFLOAT3 baseColorLinear = {};
    float roughness = 0;
    float metallic = 0;
};
enum class SourceModel { Unsupported, NativeUntexturedAxisAlignedBox };
struct SelectedSurface {
    SourceIdentity sourceIdentity = 0;
    SourceModel sourceModel = SourceModel::Unsupported;
    Box bounds;
    Parameters material;
};
struct FixtureSnapshot {
    SourceIdentity fixtureIdentity = 0;
    Volume volume;
    DirectX::XMFLOAT3 lightPosition = {}, lightColorLinear = {};
    float intensityRelative = 0;
    float rangeMeters = 0;
    // Retained native source state, not additional Bake mathematical inputs.
    bool lightEnabled = true;
    bool castShadows = false;
    // Already filtered by the current native room Gather/Select boundary.
    // The kernel must not infer membership from room overlap or edit live data.
    std::vector<SelectedSurface> selectedSurfaces;
};
struct Budget {
    unsigned maxFixtures = MaxFixtures;
    unsigned maxSurfacesPerFixture = MaxSurfacesPerFixture;
    unsigned maxSamplesPerFixture = AiNativeDiffuseBounce::MaxSamples;
    unsigned maxTotalSamples = MaxTotalSamples;
};
enum class Error {
    None, InvalidTarget, InvalidMaterial, InvalidBudget, FixtureBudgetExceeded,
    DuplicateFixture, InvalidFixture, SurfaceBudgetExceeded, InvalidSource,
    UnsupportedSource, DuplicateSource, TargetBeforeMismatch,
    BakeFailed, SampleBudgetExceeded
};
struct Failure {
    Error code = Error::None;
    std::size_t fixtureIndex = (std::numeric_limits<std::size_t>::max)();
    std::size_t sourceIndex = (std::numeric_limits<std::size_t>::max)();
    AiNativeDiffuseBounce::Error bakeError = AiNativeDiffuseBounce::Error::None;
    unsigned bakeCount = 0;
};
enum class SnapshotMismatchCode {
    None, FixtureBudgetExceeded, SurfaceBudgetExceeded, InvalidIdentity,
    DuplicateIdentity, FixtureSetChanged, SourceSetChanged,
    FixtureStateChanged, SourceStateChanged
};
struct SnapshotMismatch {
    SnapshotMismatchCode code = SnapshotMismatchCode::None;
    SourceIdentity fixtureIdentity = 0;
    SourceIdentity sourceIdentity = 0;
    const char* fieldGroup = "";
};
struct FixtureProposal {
    FixtureSnapshot before;
    FixtureSnapshot candidate;
    // Existing renderer-compatible mathematical fingerprints stay unmodified.
    std::uint64_t beforeInputFingerprint = 0, candidateInputFingerprint = 0;
    // Separate exact source/material binding, including roughness and identity.
    // A fingerprint is not proof of a live world, permission or GPU consumption.
    std::uint64_t beforeSourceFingerprint = 0, candidateSourceFingerprint = 0;
    bool rebaked = false;
};
struct Prepared {
    SourceIdentity targetIdentity = 0;
    Parameters beforeMaterial, candidateMaterial;
    bool materialChanged = false;
    unsigned bakeCount = 0;
    unsigned totalSamples = 0;
    // Only affected fixtures. An empty set/no-op never fabricates a bake.
    std::vector<FixtureProposal> fixtures;
};

inline bool ValidateMaterial(const Parameters& p) {
    const float values[] = {p.baseColorLinear.x, p.baseColorLinear.y,
        p.baseColorLinear.z, p.roughness, p.metallic};
    for (float value : values)
        if (!std::isfinite(value) || value < 0 || value > 1) return false;
    return true;
}
inline bool SameMaterial(const Parameters& a, const Parameters& b) {
    return a.baseColorLinear.x == b.baseColorLinear.x &&
        a.baseColorLinear.y == b.baseColorLinear.y &&
        a.baseColorLinear.z == b.baseColorLinear.z &&
        a.roughness == b.roughness && a.metallic == b.metallic;
}
inline std::vector<AiNativeDiffuseBounce::Surface> BakeSurfaces(const FixtureSnapshot& fixture) {
    std::vector<AiNativeDiffuseBounce::Surface> result;
    result.reserve(fixture.selectedSurfaces.size());
    for (const auto& source : fixture.selectedSurfaces)
        result.push_back(AiNativeRoomBounceBinding::Surface(source.bounds,
            source.material.baseColorLinear, source.material.metallic));
    return result;
}

namespace Detail {
inline bool ExactFloatEqual(const float& a, const float& b) {
    std::uint32_t x = 0, y = 0;
    static_assert(sizeof(x) == sizeof(a), "32-bit float required");
    std::memcpy(&x, &a, sizeof(x)); std::memcpy(&y, &b, sizeof(y));
    return x == y;
}
inline bool ExactPointEqual(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return ExactFloatEqual(a.x,b.x) && ExactFloatEqual(a.y,b.y) && ExactFloatEqual(a.z,b.z);
}
inline bool ExactBoxEqual(const Box& a, const Box& b) {
    return ExactPointEqual(a.minimum,b.minimum) && ExactPointEqual(a.maximum,b.maximum);
}
inline bool ExactVolumeEqual(const Volume& a, const Volume& b) {
    if (a.enabled != b.enabled || !ExactBoxEqual(a.room,b.room) || a.receiverCount != b.receiverCount || a.blockerCount != b.blockerCount ||
        a.occlusionProfile!=b.occlusionProfile || a.exactBlockers.size()!=b.exactBlockers.size() ||
        a.blockerPartIds!=b.blockerPartIds || a.receiverFloorPartIds!=b.receiverFloorPartIds ||
        a.receiverCeilingPartIds!=b.receiverCeilingPartIds || a.blockerBvh.size()!=b.blockerBvh.size() ||
        a.diffuseBounceInputFingerprint != b.diffuseBounceInputFingerprint ||
        a.diffuseBounceSamples != b.diffuseBounceSamples) return false;
    // Compare complete retained state, including unused array slots. Matching
    // cache/input fingerprints alone never establish full snapshot equality.
    for (unsigned i = 0; i < AiNativeFixtureLighting::MaxReceiverBoxes; ++i)
        if (!ExactBoxEqual(a.receivers[i],b.receivers[i])) return false;
    for (unsigned i = 0; i < AiNativeFixtureLighting::MaxBlockers; ++i)
        if (!ExactBoxEqual(a.blockers[i],b.blockers[i])) return false;
    for(std::size_t i=0;i<a.exactBlockers.size();++i)
        if(!ExactBoxEqual(a.exactBlockers[i],b.exactBlockers[i]))return false;
    for(std::size_t i=0;i<a.blockerBvh.size();++i) {
        const auto& x=a.blockerBvh[i];const auto& y=b.blockerBvh[i];
        if(!ExactPointEqual(x.minimum,y.minimum)||!ExactPointEqual(x.maximum,y.maximum)||x.escape!=y.escape||x.maskAndLeaf!=y.maskAndLeaf)return false;
    }
    for (unsigned i = 0; i < AiNativeDiffuseBounce::IrradianceCount; ++i) {
        const auto& x = a.diffuseBounce[i]; const auto& y = b.diffuseBounce[i];
        if (!ExactFloatEqual(x.x,y.x) || !ExactFloatEqual(x.y,y.y) ||
            !ExactFloatEqual(x.z,y.z) || !ExactFloatEqual(x.w,y.w)) return false;
    }
    return true;
}
inline bool SnapshotReject(SnapshotMismatch& mismatch, SnapshotMismatchCode code,
    SourceIdentity fixture, SourceIdentity source, const char* fieldGroup) {
    mismatch = {code,fixture,source,fieldGroup};
    return false;
}
inline bool ValidateSnapshotIdentities(const std::vector<FixtureSnapshot>& snapshots, SnapshotMismatch& mismatch) {
    if (snapshots.size() > MaxFixtures)
        return SnapshotReject(mismatch,SnapshotMismatchCode::FixtureBudgetExceeded,0,0,"fixture_count");
    for (std::size_t i = 0; i < snapshots.size(); ++i) {
        const auto& f = snapshots[i];
        if (!f.fixtureIdentity)
            return SnapshotReject(mismatch,SnapshotMismatchCode::InvalidIdentity,0,0,"fixture_identity");
        for (std::size_t previous = 0; previous < i; ++previous)
            if (f.fixtureIdentity == snapshots[previous].fixtureIdentity)
                return SnapshotReject(mismatch,SnapshotMismatchCode::DuplicateIdentity,f.fixtureIdentity,0,"fixture_identity");
        if (f.selectedSurfaces.size() > MaxSurfacesPerFixture)
            return SnapshotReject(mismatch,SnapshotMismatchCode::SurfaceBudgetExceeded,f.fixtureIdentity,0,"source_count");
        for (std::size_t j = 0; j < f.selectedSurfaces.size(); ++j) {
            const auto key = f.selectedSurfaces[j].sourceIdentity;
            if (!key)
                return SnapshotReject(mismatch,SnapshotMismatchCode::InvalidIdentity,f.fixtureIdentity,0,"source_identity");
            for (std::size_t previous = 0; previous < j; ++previous)
                if (key == f.selectedSurfaces[previous].sourceIdentity)
                    return SnapshotReject(mismatch,SnapshotMismatchCode::DuplicateIdentity,f.fixtureIdentity,key,"source_identity");
        }
    }
    return true;
}
inline bool Finite(const DirectX::XMFLOAT3& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
inline double Component(const DirectX::XMFLOAT3& p, unsigned axis) {
    return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
}
inline bool ValidBox(const Box& box) {
    if (!Finite(box.minimum) || !Finite(box.maximum)) return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const double span = Component(box.maximum, axis) - Component(box.minimum, axis);
        if (!(span > 0) || span > (std::numeric_limits<float>::max)()) return false;
    }
    return true;
}
inline bool ValidFixture(const FixtureSnapshot& f) {
    if (!f.fixtureIdentity || !f.volume.enabled || !ValidBox(f.volume.room) || !AiNativeFixtureLighting::ValidateReceiverRegion(f.volume) ||
        !Finite(f.lightPosition) || !AiNativeFixtureLighting::ContainsReceiver(f.volume, f.lightPosition) ||
        !Finite(f.lightColorLinear) || f.lightColorLinear.x < 0 || f.lightColorLinear.y < 0 || f.lightColorLinear.z < 0 ||
        !std::isfinite(f.intensityRelative) || f.intensityRelative < 0 ||
        !std::isfinite(f.rangeMeters) || !(f.rangeMeters > 0) ||
        !AiNativeFixtureLighting::ValidateBlockers(f.volume)) return false;
    for (unsigned i = 0; i < f.volume.blockerCount; ++i) {
        const auto& blocker=AiNativeFixtureLighting::GetBlocker(f.volume,i);
        if (!ValidBox(blocker)) return false;
        // Same finite float-segment arithmetic safety boundary as real Bake.
        for (unsigned axis = 0; axis < 3; ++axis) {
            const double span = (std::max)(Component(f.volume.room.maximum, axis), Component(blocker.maximum, axis)) -
                (std::min)(Component(f.volume.room.minimum, axis), Component(blocker.minimum, axis));
            if (span > (std::numeric_limits<float>::max)()) return false;
        }
    }
    return true;
}
inline void HashWord(std::uint64_t& hash, std::uint32_t word) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        hash ^= (word >> shift) & 0xff;
        hash *= UINT64_C(1099511628211);
    }
}
inline void HashIdentity(std::uint64_t& hash, std::uint64_t key) {
    HashWord(hash, static_cast<std::uint32_t>(key));
    HashWord(hash, static_cast<std::uint32_t>(key >> 32));
}
inline void HashFloat(std::uint64_t& hash, float value) {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "32-bit float required");
    std::memcpy(&bits, &value, sizeof(bits));
    HashWord(hash, bits);
}
inline void HashPoint(std::uint64_t& hash, const DirectX::XMFLOAT3& p) {
    HashFloat(hash, p.x); HashFloat(hash, p.y); HashFloat(hash, p.z);
}
inline bool Reject(Failure& failure, Error code, std::size_t fixture,
    std::size_t source = (std::numeric_limits<std::size_t>::max)(), unsigned bakeCount = 0,
    AiNativeDiffuseBounce::Error bakeError = AiNativeDiffuseBounce::Error::None) {
    failure = {code, fixture, source, bakeError, bakeCount};
    return false;
}
} // namespace Detail

// Exact stored float bits, including signed zero. This is a state revalidation
// predicate, separate from SameMaterial's numeric no-op policy and validation.
inline bool ExactMaterialEqual(const Parameters& a, const Parameters& b) {
    return Detail::ExactPointEqual(a.baseColorLinear,b.baseColorLinear) &&
        Detail::ExactFloatEqual(a.roughness,b.roughness) && Detail::ExactFloatEqual(a.metallic,b.metallic);
}

// Compare ALL original Prepare input snapshots with a newly gathered set, not
// only Prepared.fixtures (which contains affected fixtures). Enumeration order
// is not state; exact opaque identity and every retained named scalar are.
// This is not an ownership/revision/binding gate and performs no live reads.
inline bool FixtureSnapshotsEqual(const std::vector<FixtureSnapshot>& before,
    const std::vector<FixtureSnapshot>& current, SnapshotMismatch& mismatch) {
    if (!Detail::ValidateSnapshotIdentities(before,mismatch) ||
        !Detail::ValidateSnapshotIdentities(current,mismatch)) return false;
    if (before.size() != current.size())
        return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::FixtureSetChanged,0,0,"fixture_count");
    for (const auto& a : before) {
        const FixtureSnapshot* matched = nullptr;
        for (const auto& f : current) if (f.fixtureIdentity == a.fixtureIdentity) { matched = &f; break; }
        if (!matched)
            return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::FixtureSetChanged,a.fixtureIdentity,0,"fixture_identity");
        const auto& b = *matched;
        if (a.lightEnabled != b.lightEnabled || a.castShadows != b.castShadows)
            return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::FixtureStateChanged,a.fixtureIdentity,0,"light_flags");
        if (!Detail::ExactPointEqual(a.lightPosition,b.lightPosition) || !Detail::ExactPointEqual(a.lightColorLinear,b.lightColorLinear) ||
            !Detail::ExactFloatEqual(a.intensityRelative,b.intensityRelative) || !Detail::ExactFloatEqual(a.rangeMeters,b.rangeMeters))
            return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::FixtureStateChanged,a.fixtureIdentity,0,"light_inputs");
        if (!Detail::ExactVolumeEqual(a.volume,b.volume))
            return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::FixtureStateChanged,a.fixtureIdentity,0,"volume");
        if (a.selectedSurfaces.size() != b.selectedSurfaces.size())
            return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::SourceSetChanged,a.fixtureIdentity,0,"source_count");
        for (const auto& x : a.selectedSurfaces) {
            const SelectedSurface* source = nullptr;
            for (const auto& s : b.selectedSurfaces) if (s.sourceIdentity == x.sourceIdentity) { source = &s; break; }
            if (!source)
                return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::SourceSetChanged,a.fixtureIdentity,x.sourceIdentity,"source_identity");
            if (x.sourceModel != source->sourceModel)
                return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::SourceStateChanged,a.fixtureIdentity,x.sourceIdentity,"source_model");
            if (!Detail::ExactBoxEqual(x.bounds,source->bounds))
                return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::SourceStateChanged,a.fixtureIdentity,x.sourceIdentity,"source_bounds");
            if (!ExactMaterialEqual(x.material,source->material))
                return Detail::SnapshotReject(mismatch,SnapshotMismatchCode::SourceStateChanged,a.fixtureIdentity,x.sourceIdentity,"source_material");
        }
    }
    mismatch = {};
    return true;
}

// Defined only for validated bounded snapshots. Canonical source ordering is
// by exact opaque identity, not position: coincident differently colored or
// metallic surfaces remain distinct, and enumeration order is not a change.
inline std::uint64_t SourceFingerprint(const FixtureSnapshot& f) {
    std::uint64_t hash = UINT64_C(14695981039346656037);
    Detail::HashWord(hash, 2); // v2 includes retained native light source flags.
    Detail::HashIdentity(hash, f.fixtureIdentity);
    Detail::HashWord(hash, f.lightEnabled ? 1 : 0);
    Detail::HashWord(hash, f.castShadows ? 1 : 0);
    Detail::HashIdentity(hash, AiNativeDiffuseBounce::InputFingerprint(f.volume,
        f.lightPosition, f.lightColorLinear, f.intensityRelative, f.rangeMeters, BakeSurfaces(f)));
    Detail::HashWord(hash, static_cast<std::uint32_t>(f.selectedSurfaces.size()));
    std::array<std::size_t, MaxSurfacesPerFixture> order = {};
    const auto count = (std::min)(f.selectedSurfaces.size(), static_cast<std::size_t>(MaxSurfacesPerFixture));
    for (std::size_t i = 0; i < count; ++i) order[i] = i;
    std::sort(order.begin(), order.begin() + count, [&](std::size_t a, std::size_t b) {
        return f.selectedSurfaces[a].sourceIdentity < f.selectedSurfaces[b].sourceIdentity;
    });
    for (std::size_t i = 0; i < count; ++i) {
        const auto& s = f.selectedSurfaces[order[i]];
        Detail::HashIdentity(hash, s.sourceIdentity);
        Detail::HashWord(hash, static_cast<std::uint32_t>(s.sourceModel));
        Detail::HashPoint(hash, s.bounds.minimum); Detail::HashPoint(hash, s.bounds.maximum);
        Detail::HashPoint(hash, s.material.baseColorLinear);
        Detail::HashFloat(hash, s.material.roughness); Detail::HashFloat(hash, s.material.metallic);
    }
    return hash;
}

inline bool Prepare(SourceIdentity targetIdentity, const Parameters& before,
    const Parameters& candidate, const std::vector<FixtureSnapshot>& fixtures,
    const Budget& budget, Prepared& output, Failure& failure) {
    const auto absent = (std::numeric_limits<std::size_t>::max)();
    if (!targetIdentity) return Detail::Reject(failure, Error::InvalidTarget, absent);
    if (!ValidateMaterial(before) || !ValidateMaterial(candidate))
        return Detail::Reject(failure, Error::InvalidMaterial, absent);
    // Caller budgets can only tighten these publisher hard limits.
    if (budget.maxFixtures > MaxFixtures || budget.maxSurfacesPerFixture > MaxSurfacesPerFixture ||
        budget.maxSamplesPerFixture > AiNativeDiffuseBounce::MaxSamples || budget.maxTotalSamples > MaxTotalSamples)
        return Detail::Reject(failure, Error::InvalidBudget, absent);
    if (fixtures.size() > budget.maxFixtures)
        return Detail::Reject(failure, Error::FixtureBudgetExceeded, absent);
    std::array<std::size_t, MaxFixtures> targetIndex = {};
    targetIndex.fill(absent);
    // Finish all input validation before the first expensive bake or proposal.
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const auto& f = fixtures[i];
        if (!Detail::ValidFixture(f)) return Detail::Reject(failure, Error::InvalidFixture, i);
        for (std::size_t previous = 0; previous < i; ++previous)
            if (fixtures[previous].fixtureIdentity == f.fixtureIdentity)
                return Detail::Reject(failure, Error::DuplicateFixture, i);
        if (f.selectedSurfaces.size() > budget.maxSurfacesPerFixture)
            return Detail::Reject(failure, Error::SurfaceBudgetExceeded, i);
        for (std::size_t j = 0; j < f.selectedSurfaces.size(); ++j) {
            const auto& s = f.selectedSurfaces[j];
            if (!s.sourceIdentity || !Detail::ValidBox(s.bounds) || !ValidateMaterial(s.material))
                return Detail::Reject(failure, Error::InvalidSource, i, j);
            if (s.sourceModel != SourceModel::NativeUntexturedAxisAlignedBox)
                return Detail::Reject(failure, Error::UnsupportedSource, i, j);
            for (std::size_t previous = 0; previous < j; ++previous)
                if (f.selectedSurfaces[previous].sourceIdentity == s.sourceIdentity)
                    return Detail::Reject(failure, Error::DuplicateSource, i, j);
            if (s.sourceIdentity == targetIdentity) {
                if (!SameMaterial(s.material, before))
                    return Detail::Reject(failure, Error::TargetBeforeMismatch, i, j);
                targetIndex[i] = j;
            }
        }
    }
    Prepared prepared;
    prepared.targetIdentity = targetIdentity;
    prepared.beforeMaterial = before; prepared.candidateMaterial = candidate;
    prepared.materialChanged = !SameMaterial(before, candidate);
    if (prepared.materialChanged) for (std::size_t i = 0; i < fixtures.size(); ++i) {
        if (targetIndex[i] == absent) continue; // Actual selected membership only.
        FixtureProposal proposal;
        proposal.before = fixtures[i]; proposal.candidate = fixtures[i];
        proposal.candidate.selectedSurfaces[targetIndex[i]].material = candidate;
        const auto oldSurfaces = BakeSurfaces(proposal.before);
        const auto newSurfaces = BakeSurfaces(proposal.candidate);
        proposal.beforeInputFingerprint = AiNativeDiffuseBounce::InputFingerprint(proposal.before.volume,
            proposal.before.lightPosition, proposal.before.lightColorLinear, proposal.before.intensityRelative,
            proposal.before.rangeMeters, oldSurfaces);
        proposal.candidateInputFingerprint = AiNativeDiffuseBounce::InputFingerprint(proposal.candidate.volume,
            proposal.candidate.lightPosition, proposal.candidate.lightColorLinear, proposal.candidate.intensityRelative,
            proposal.candidate.rangeMeters, newSurfaces);
        proposal.beforeSourceFingerprint = SourceFingerprint(proposal.before);
        proposal.candidateSourceFingerprint = SourceFingerprint(proposal.candidate);
        // Roughness is not a current bounce input. Preserve its exact new value
        // and source signature without rebaking an unchanged mathematical input.
        const auto& oldReflectance = oldSurfaces[targetIndex[i]].reflectanceLinear;
        const auto& newReflectance = newSurfaces[targetIndex[i]].reflectanceLinear;
        if (oldReflectance.x != newReflectance.x || oldReflectance.y != newReflectance.y ||
            oldReflectance.z != newReflectance.z) {
            const auto grid = AiNativeDiffuseBounce::Bake(proposal.candidate.volume,
                proposal.candidate.lightPosition, proposal.candidate.lightColorLinear,
                proposal.candidate.intensityRelative, proposal.candidate.rangeMeters, newSurfaces);
            ++prepared.bakeCount;
            if (!grid.valid || grid.inputFingerprint != proposal.candidateInputFingerprint)
                return Detail::Reject(failure, Error::BakeFailed, i, targetIndex[i], prepared.bakeCount, grid.error);
            if (grid.counters.sampleCount > budget.maxSamplesPerFixture ||
                grid.counters.sampleCount > budget.maxTotalSamples - prepared.totalSamples)
                return Detail::Reject(failure, Error::SampleBudgetExceeded, i, targetIndex[i], prepared.bakeCount);
            prepared.totalSamples += grid.counters.sampleCount;
            proposal.candidate.volume.diffuseBounce = grid.irradiance;
            proposal.candidate.volume.diffuseBounceInputFingerprint = grid.inputFingerprint;
            proposal.candidate.volume.diffuseBounceSamples = grid.counters.sampleCount;
            proposal.rebaked = true;
        }
        prepared.fixtures.push_back(std::move(proposal));
    }
    // Failure never touches output, any input, before fixtures or live state.
    output = std::move(prepared);
    failure = {};
    return true;
}
} // namespace AiNativeMaterialTransaction
