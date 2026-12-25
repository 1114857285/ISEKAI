#pragma once

#include "LegionResidentProjectileBodyAbi.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileOrderedSampleAbi {
using LegionResidentProjectileBodyAbi::Key;

// Pure geometry source inputs; C++ does not upload sampled hit/access values.
struct Job {
	LegionResidentProjectileBodyAbi::Job body;
	std::uint32_t coverSourceOwner, plateIndex, flags, reserved;
};

// Eligible Unknown-body rows encode one small integral cause in bodyT. For
// Hit it is still the actual fraction; for Miss it is still zero. Ordered
// selection never reads a fraction from Unknown geometry.
enum class BodyUnknownCause : std::uint32_t {
	Unclassified, NoHostBinding, MotionIndexRange, ResidentIndexRange, MotionIdentity, ResidentIdentity,
	StepMismatch, VisitMismatch, EpochMismatch, ParityMissing, NonFiniteRoot, ResidentRootBits,
	NativeRootBits, ShapeUnavailable, ShapeNumeric, InvalidFlight, Count,
};
inline constexpr std::size_t BodyUnknownCauseCount = static_cast<std::size_t>(BodyUnknownCause::Count);

// Diagnostic layout of the GPU-produced geometry consumed by OrderedCommit.
struct Sample {
	Key key;
	std::uint32_t actorOrdinal, actorEntity, actorGeneration, geometryRevision;
	std::uint32_t sourceOrdinal, flags, bodyGeometry, bodyAccess;
	float bodyT, guardT;
	std::uint32_t guardGeometry, guardAccess;
};

// Independent read-only validation of the sample stream. Gameplay never consumes
// this receipt; a subsequent GPU pass uses the Sample buffer itself.
struct Receipt {
	std::uint32_t seen, malformed, eligible, excluded;
	std::uint32_t bodyHit, bodyMiss, bodyUnknown, bodyClear;
	std::uint32_t guardHit, guardMiss, guardUnknown, guardClear;
	std::uint32_t stepLo, stepHi, revision, epoch;
	std::uint32_t bodyUnknownCauses[BodyUnknownCauseCount];
};

enum : std::uint32_t {
	TargetDeployed = 1u, NativePlateAbsent = 2u, NativePlateProvided = 4u, PhysicalArrow = 8u,
	Malformed = 0x80000000u, Unknown = 0u, MissOrBlocked = 1u, HitOrClear = 2u,
};

static_assert(sizeof(Job) == 96 && sizeof(Sample) == 80 && std::is_trivially_copyable_v<Job> && std::is_standard_layout_v<Sample>);
static_assert(BodyUnknownCauseCount == 16 && sizeof(Receipt) == 128 && offsetof(Receipt, stepLo) == 48 &&
	offsetof(Receipt, bodyUnknownCauses) == 64);
static_assert(offsetof(Job, coverSourceOwner) == 80 && offsetof(Job, plateIndex) == 84 && offsetof(Job, flags) == 88 &&
	offsetof(Sample, sourceOrdinal) == 48 && offsetof(Sample, bodyT) == 64 && offsetof(Sample, guardAccess) == 76);
}
