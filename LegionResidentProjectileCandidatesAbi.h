#pragma once

#include "LegionResidentProjectileBodyAbi.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileCandidatesAbi {
using LegionResidentProjectileBodyAbi::Key;
inline constexpr std::uint32_t EntriesPerFlight = 256, MaxActors = 4096;

enum : std::uint32_t {
	ScopeRequired = 1u, ScopeAlwaysIneligible = 2u, ScopeNativePlayer = 4u,
	InvalidInput = 1u, Duplicate = 2u, Overflow = 4u, UnknownScope = 8u,
	StaleGeometry = 16u, GeometryUnavailable = 32u, InvalidCapacity = 64u,
	InvalidSegment = 128u, CoverageMismatch = 256u, NativePlayerOverlap = 512u, Complete = 0x80000000u,
};

struct Dispatch {
	std::uint32_t segmentBase, segmentCount, actorCount, reserved0;
	std::uint32_t step[2], visit[2];
	std::uint32_t epoch, revision, phaseToken, reserved1;
};

// Exact-span SRV: one row for each frozen hurtbox ordinal, not just a list of
// host-plausible candidates. Absent/unknown actors are never implicitly missed.
// AlwaysIneligible must hold for ALL flights in this dispatch, not just one
// faction, guard state, or damage-history observation.
struct ActorScope {
	std::uint32_t entity, generation, actorOrdinal, flags;
	std::uint32_t step[2], visit[2];
	std::uint32_t epoch, revision, phaseToken, reserved;
};

struct Entry {
	std::int32_t firstZ, firstX;
	std::uint32_t actorOrdinal, residentIndex;
};

// Read exactly [entryBase, entryBase + count) only on Complete and exact key,
// segment revision/ordinal, visit/epoch. Rejection has invalid entryBase;
// its fixed storage may retain older entries, which are never a receipt. On
// failure only, reserved may identify the first actor witnessing the rejection.
struct Result {
	Key key;
	std::uint32_t segmentOrdinal, segmentRevision, status, count;
	std::uint32_t observedCount, entryBase, owner, actorCount;
	std::uint32_t visit[2], epoch, reserved;
};

enum : std::uint32_t { DiagnosticMissing = 1u, DiagnosticCrossing = 2u };

struct ActorWitness {
	std::uint32_t ordinal, entity, generation, geometryReason;
	std::uint32_t geometryFlags, scopeFlags, seedFlags, rejectStatus;
};

// A bounded diagnostic on the rejected flight only, never a candidate input.
// Missing and crossing witnesses are different actors when the failures differ.
struct Diagnostic {
	std::uint32_t step[2], visit[2];
	std::uint32_t epoch, revision, phaseToken, flightOrdinal;
	std::uint32_t projectile, projectileGeneration, segmentRevision, witnessMask;
	ActorWitness missing, crossing;
	std::int32_t nativeCells[4], deviceCells[4], queryCells[4];
	std::uint32_t nativeRootBits[3], nativeMotionIndex;
	std::uint32_t deviceRootBits[3], residentIndex;
};

enum : std::uint32_t { PlateAbsent = 0u, PlateReady = 1u, PlateUnknown = 2u, SamplePhysicalArrow = 1u };

// The sample path embeds native Phase::ActorFlags, not eligibility decisions
// or live vitals. The actor ordinal also indexes the immutable plate table.
struct SampleActor {
	std::uint32_t entity, generation, flags, faction;
	std::uint32_t actorOrdinal, plateState, reserved0, reserved1;
};

// One row per supported geometry flight; hit spans index the whole untouched
// dense prior-hit list. Incoming vector/length are inputs, not a guard result.
struct SampleFlight {
	std::uint32_t owner, faction, coverOwner, flags;
	std::uint32_t hitOffset, hitCount, flightOrdinal, reserved0;
	float incomingXZ[2], incomingLength;
	std::uint32_t reserved1;
};

static_assert(sizeof(Dispatch) == 48 && sizeof(ActorScope) == 48 && sizeof(Entry) == 16 && sizeof(Result) == 80);
static_assert(sizeof(ActorWitness) == 32 && sizeof(Diagnostic) == 192 && offsetof(Diagnostic, missing) == 48 &&
	offsetof(Diagnostic, crossing) == 80 && offsetof(Diagnostic, nativeCells) == 112 && offsetof(Diagnostic, nativeRootBits) == 160 &&
	std::is_standard_layout_v<Diagnostic> && std::is_trivially_copyable_v<Diagnostic>);
static_assert(offsetof(Dispatch, step) == 16 && offsetof(Dispatch, epoch) == 32 &&
	offsetof(ActorScope, flags) == 12 && offsetof(ActorScope, visit) == 24 && offsetof(ActorScope, phaseToken) == 40 &&
	offsetof(Entry, actorOrdinal) == 8 && offsetof(Result, segmentOrdinal) == 32 && offsetof(Result, status) == 40 &&
	offsetof(Result, entryBase) == 52 && offsetof(Result, visit) == 64 && offsetof(Result, epoch) == 72);
static_assert(std::is_standard_layout_v<Dispatch> && std::is_standard_layout_v<ActorScope> &&
	std::is_trivially_copyable_v<Entry> && std::is_trivially_copyable_v<Result>);
static_assert(sizeof(SampleActor) == 32 && sizeof(SampleFlight) == 48 &&
	offsetof(SampleActor, actorOrdinal) == 16 && offsetof(SampleActor, plateState) == 20 &&
	offsetof(SampleFlight, hitOffset) == 16 && offsetof(SampleFlight, flightOrdinal) == 24 &&
	offsetof(SampleFlight, incomingXZ) == 32 && offsetof(SampleFlight, incomingLength) == 40 &&
	std::is_standard_layout_v<SampleActor> && std::is_standard_layout_v<SampleFlight> &&
	std::is_trivially_copyable_v<SampleActor> && std::is_trivially_copyable_v<SampleFlight>);
}
