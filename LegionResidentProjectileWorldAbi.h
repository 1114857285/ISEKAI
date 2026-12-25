#pragma once

#include "LegionResidentProjectileBodyAbi.h"

#include <cstddef>
#include <cstdint>

namespace LegionResidentProjectileWorldAbi {
using LegionResidentProjectileBodyAbi::Candidate;

struct Dispatch {
	std::uint32_t rowBase, rowCount, stepLo, stepHi;
	std::uint32_t phaseToken, worldRevision, visitLo, visitHi;
	std::uint32_t epoch, catalogIndex, reserved0, reserved1;
};

struct Catalog {
	std::uint32_t revision, bodyCount, terrainMode, backend;
	std::uint32_t stepLo, stepHi, phaseToken, complete;
	std::uint32_t visitLo, visitHi, epoch, reserved;
};

struct Body {
	float center[3]; std::uint32_t role;
	float nativeHalf[3]; std::uint32_t layer;
	std::uint32_t ownerLo, ownerHi, bodyType, shape;
	std::uint32_t ordinal, flags, revision, reserved;
};

struct Terrain {
	float origin[3]; std::uint32_t sampleCount;
	float spacing; std::uint32_t ownerLo, ownerHi, layer;
	float flatSample; std::uint32_t revision, flags, reserved;
};

struct ActorScope {
	std::uint32_t entity, generation, actorRevision, deployed;
	std::uint32_t stepLo, stepHi, phaseToken, reserved;
};

struct ShaftResult {
	Candidate candidate;
	float position[3]; std::uint32_t status;
	float normal[3]; std::uint32_t bodyOrdinal;
	float travelMeters; std::uint32_t role, shape, reserved;
};

enum : std::uint32_t {
	KinematicFallback = 1u, TerrainAbsent = 0u, TerrainFlatZero = 1u, Trigger = 1u,
	BadCatalog = 0u, Miss = 1u, Hit = 2u, NativeNoShaft = 3u, BadFlight = 4u,
	UnsupportedBody = 5u, UnsupportedTerrain = 6u, InvalidRay = 7u,
	MaxDenseBodies = 4096u,
};

// Bind b0 Dispatch; both entries read t0 Segment, t2 immutable Catalog,
// t3 Body and t4 Terrain. Access also uses t1 Body job, t5 MotionResult,
// t6 ResidentActor, t7 Body Shape, t8 Select Actor and t9 ActorScope. ShaftMain
// writes u0 ShaftResult; AccessMain writes u1 BodyAccess at the candidate row.
// Scope: exact post-filtered native shape input, not a precomputed CPU ray.
// The provider must establish immutable geometry completeness and order from
// the active KinematicFallback publication, not from the motion-body export
// which omits layers and shape/type distinctions needed by this query.
// World prefixes are valid only when the current stamped result is Hit (one
// winner), Miss, or NativeNoShaft (zero). A failed result stays unpublished.
// The complete classifier also excludes unsupported special projectile modes.
static_assert(sizeof(Dispatch) == 48 && sizeof(Catalog) == 48 && sizeof(Body) == 64 && sizeof(Terrain) == 48 &&
	sizeof(ActorScope) == 32 && sizeof(ShaftResult) == 128);
static_assert(offsetof(Catalog, complete) == 28 && offsetof(Body, nativeHalf) == 16 &&
	offsetof(Body, ordinal) == 48 && offsetof(Terrain, flatSample) == 32 && offsetof(ActorScope, deployed) == 12 &&
	offsetof(ShaftResult, status) == 92 && offsetof(ShaftResult, normal) == 96 && offsetof(ShaftResult, travelMeters) == 112);
}
