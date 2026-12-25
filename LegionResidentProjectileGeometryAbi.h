#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileGeometryAbi {
enum : std::uint32_t {
	SeedShape = 1u, SeedShield = 2u, SeedNativePlayer = 4u,
	Ready = 1u, ExactRoot = 2u, CellParity = 4u, BoundPose = 8u,
	PoseBound = 0u, NoHostBinding = 1u, MotionIndexRange = 2u, ResidentIndexRange = 3u,
	MotionIdentity = 4u, ResidentIdentity = 5u, StepMismatch = 6u, VisitMismatch = 7u,
	EpochMismatch = 8u, ParityMissing = 9u, NonFiniteRoot = 10u, ResidentRootBits = 11u,
	NativeRootBits = 12u, ShapeUnavailable = 13u, ShapeNumeric = 14u, InvalidDispatch = 15u,
};

// One row per pre-phase hurtbox ordinal. The CPU root and cells are witnesses,
// and the sampled shield center is used only relative to that root.
struct Seed {
	float root[3]; std::uint32_t entity;
	float offset[3]; std::uint32_t generation;
	float half[3]; std::uint32_t motionIndex;
	float scale[3]; std::uint32_t residentIndex;
	float shieldCenterXZ[2]; float shieldRadius; std::uint32_t flags;
	std::int32_t cells[4]; // minX, minZ, maxX, maxZ
};

struct Row {
	float root[3]; std::uint32_t entity;
	float center[3]; std::uint32_t generation;
	float half[3]; std::uint32_t flags;
	std::int32_t cells[4];
	std::uint32_t life, residentIndex, actorOrdinal, reason;
	std::uint32_t step[2], visit[2];
	std::uint32_t epoch, revision, phaseToken, reserved;
};

static_assert(sizeof(Seed) == 96 && sizeof(Row) == 112);
static_assert(offsetof(Seed, offset) == 16 && offsetof(Seed, motionIndex) == 44 &&
	offsetof(Seed, residentIndex) == 60 && offsetof(Seed, shieldCenterXZ) == 64 &&
	offsetof(Seed, cells) == 80 && offsetof(Row, center) == 16 && offsetof(Row, flags) == 44 &&
	offsetof(Row, cells) == 48 && offsetof(Row, life) == 64 && offsetof(Row, reason) == 76 &&
	offsetof(Row, step) == 80 && offsetof(Row, visit) == 88 && offsetof(Row, epoch) == 96);
static_assert(std::is_standard_layout_v<Seed> && std::is_standard_layout_v<Row> &&
	std::is_trivially_copyable_v<Seed> && std::is_trivially_copyable_v<Row>);
}
