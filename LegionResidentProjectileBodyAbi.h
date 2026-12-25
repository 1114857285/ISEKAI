#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// Mirror the device-only body/selection contracts. These PODs describe exact
// layout for binding and debug reflection, not permission to upload hit times.
// ResidentActor/MotionResult are provided by the existing motor owner.
namespace LegionResidentProjectileBodyAbi {
struct Key {
	std::uint32_t entity, generation, creationLo, creationHi;
	std::uint32_t stepLo, stepHi, phaseToken, worldRevision;
};

struct Dispatch {
	std::uint32_t jobBase, jobCount, stepLo, stepHi;
	std::uint32_t phaseToken, worldRevision, visitLo, visitHi;
	std::uint32_t residentEpoch, reserved0, reserved1, reserved2;
};

struct Job {
	Key key;
	std::uint32_t flightOrdinal, segmentRevision, sourceOrdinal, candidateRow;
	std::uint32_t actorOrdinal, motionIndex, residentIndex, actorRevision;
	std::uint32_t actorEntity, actorGeneration, flags, reserved;
};

struct Segment {
	Key key;
	float start[3]; std::uint32_t segmentRevision;
	float end[3]; std::uint32_t flags;
	float radius; std::uint32_t candidateBase, candidateCount, sourceOwner;
};

struct Shape {
	float nativeWorldOffset[3]; std::uint32_t entity;
	float localHalf[3]; std::uint32_t generation;
	float scale[3]; std::uint32_t revision;
	std::uint32_t flags, reserved0, reserved1, reserved2;
};

struct CombatActor {
	std::uint32_t entity, generation, revision, flags;
	float invulnerableRemaining;
	std::uint32_t stepLo, stepHi, phaseToken;
};

struct Access {
	Key key;
	float origin[3]; std::uint32_t sourceOwner;
	float endpoint[3]; std::uint32_t status;
	std::uint32_t flightOrdinal, segmentRevision, actorOrdinal, actorRevision;
	std::uint32_t actorEntity, actorGeneration, sourceOrdinal, reserved;
};

struct Candidate {
	Key key;
	std::uint32_t sourceOrdinal, flightOrdinal, segmentRevision, kind;
	std::uint32_t actorOrdinal, subjectLo, subjectHi, actorRevision;
	float worldMeters, bodyT, guardT;
	std::uint32_t flags;
};

enum : std::uint32_t {
	PairEligible = 1u, OriginalMode = 1u, WorldComplete = 2u, FlightMayGuard = 4u,
	NativeSoldierBounds = 1u, AccessClear = 1u, AccessBlocked = 2u,
	CandidateActor = 3u, BodyWithAccess = 1u, Unavailable = 0x80000000u,
	BadRecord = 1u, BadFlight = 2u, StaleActor = 3u, UnsupportedWorld = 4u,
	UnsupportedGuard = 5u, UnsupportedPose = 6u, UnknownAccess = 7u,
};

static_assert(sizeof(float) == 4 && sizeof(Key) == 32 && sizeof(Dispatch) == 48 &&
	sizeof(Job) == 80 && sizeof(Segment) == 80 && sizeof(Shape) == 64 &&
	sizeof(CombatActor) == 32 && sizeof(Access) == 96 && sizeof(Candidate) == 80);
static_assert(offsetof(Job, candidateRow) == 44 && offsetof(Job, actorEntity) == 64 &&
	offsetof(Segment, end) == 48 && offsetof(Segment, radius) == 64 &&
	offsetof(Shape, localHalf) == 16 && offsetof(Shape, flags) == 48 &&
	offsetof(Access, endpoint) == 48 && offsetof(Access, actorEntity) == 80 &&
	offsetof(Candidate, bodyT) == 68 && offsetof(Candidate, flags) == 76);
static_assert(std::is_standard_layout_v<Job> && std::is_standard_layout_v<Access> &&
	std::is_trivially_copyable_v<Segment> && std::is_trivially_copyable_v<Candidate>);
}
