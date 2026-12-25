#pragma once

#include "LegionResidentProjectileBodyAbi.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileIntentAbi {
using LegionResidentProjectileBodyAbi::Key;

struct Dispatch {
	std::uint32_t rowBase, rowCount, stepLo, stepHi;
	std::uint32_t phaseToken, worldRevision, visitLo, visitHi;
	std::uint32_t epoch, reserved0, reserved1, reserved2;
};

struct Slice {
	Key key;
	std::uint32_t flightOrdinal, segmentRevision, jobOffset, candidateOffset;
	std::uint32_t candidateCount, published, visitLo, visitHi;
	std::uint32_t epoch, reserved0, reserved1, reserved2;
};

struct Selection {
	Key key;
	std::uint32_t status, kind, lane, flags;
	std::uint32_t queryOrdinal, candidateRow, subjectLo, subjectHi;
	float hitT, worldMeters;
	std::uint32_t actorOrdinal, segmentRevision;
};

struct Result {
	Selection selection;
	float position[3]; std::uint32_t positionValid;
	float worldNormal[3]; std::uint32_t worldRole;
	std::uint32_t worldShape, shaftStatus, rejectedSourceOrdinal, rejectedFlags;
	std::uint32_t guardTests, guardProbes, guardBlocked, reserved;
};

enum : std::uint32_t {
	Ok = 0u, BadQuery = 1u, StaleFlight = 2u, BadRange = 3u, BadSourceOrder = 4u,
	BadSample = 5u, StaleActor = 6u, WorldUnavailable = 7u, BodyUnavailable = 8u,
	GuardUnavailable = 9u, Unpublished = 10u,
	ContactNone = 0u, ContactSolid = 1u, ContactTerrain = 2u, ContactBody = 4u, ContactGuard = 5u,
	Requery = 0u, ContinueFlight = 1u, World = 2u, IFrame = 4u, Guard = 5u, Body = 6u,
	RememberTargetId = 1u, ExpireAfterCommit = 2u, NoRow = 0xffffffffu,
};

// One Slice for each Segment/ShaftResult, all sharing the current key. A known
// complete zero-actor slice is allowed, but published=0 is unavailable even
// with count=0. Actor candidates use sourceOrdinal [0,count) (no world slot).
// Expected/native impact records are comparison-only and not bound to shader.
static_assert(sizeof(Dispatch) == 48 && sizeof(Slice) == 80 && sizeof(Selection) == 80 && sizeof(Result) == 144);
static_assert(offsetof(Slice, jobOffset) == 40 && offsetof(Slice, candidateCount) == 48 && offsetof(Slice, epoch) == 64 &&
	offsetof(Selection, hitT) == 64 && offsetof(Result, position) == 80 && offsetof(Result, positionValid) == 92 &&
	offsetof(Result, worldShape) == 112 && offsetof(Result, rejectedFlags) == 124);
static_assert(std::is_trivially_copyable_v<Dispatch> && std::is_trivially_copyable_v<Slice> && std::is_trivially_copyable_v<Result>);
}
