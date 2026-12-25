#pragma once

#include <cstddef>
#include <cstdint>

namespace LegionResidentNearestTarget {

// ABI for the ordinary dense-order fallback in EcsWorld's
// findNearestHostileTarget, not the tactical Score or stationary LOS policy.
// One group per actual refresh query, Dispatch(queryCount, 1, 1).
// t2 binds the shared 80-byte ResidentActor allocation; its declaration
// remains owned by legion_resident_actor_state.hlsli.
inline constexpr std::uint32_t MaxRows = 4096;
inline constexpr std::uint32_t NoOrdinal = 0xffffffffu;

enum : std::uint32_t {
	CompleteDenseRoster = 1u << 0,
	AuthoritativeOrderedBoundary = 1u << 1,
	HasOrderedPrevious = 1u << 2,
};

// Reading a valid generation from a same-step render result alone cannot
// authorize AI. The publisher must certify metadata and roots at this
// precise point in the ordered AI wave. Earlier and later actors can have
// different last-written steps. No target in the roster may be omitted.
struct Batch {
	std::uint32_t queryCount, rosterCount, residentCount, resultCapacity;
	std::uint32_t stepLo, stepHi, previousStepLo, previousStepHi;
	std::uint32_t visitLo, visitHi, epoch, waveToken;
	std::uint32_t flags, reserved0, reserved1, reserved2;
};

enum : std::uint32_t {
	Known = 1u << 0,
	SlotAlive = 1u << 1,
	SimulationActive = 1u << 2,
	CombatAlive = 1u << 3,
	HasTransform = 1u << 4,
	HurtboxDisabled = 1u << 5,
	WorldTarget = 1u << 6,
	UsesPreviousRoot = 1u << 7,
};

// t1: one record at each mCombatStats dense ordinal, including known
// ineligible actors; no truncation to the GPU-rendered soldier roster.
struct RosterRow {
	std::uint32_t entity, generation, residentIndex, life;
	std::uint32_t faction, flags, sourceOrdinal, reserved;
};

enum : std::uint32_t { ExcludeWorldTargets = 1u << 0 };

// t0: ordinary fallback refresh only. The host does not submit an action's
// committed target, stationary ranged acquisition or authored defense limits.
struct Query {
	std::uint32_t selfOrdinal, selfEntity, selfGeneration, selfLife;
	std::uint32_t waveToken, flags;
	float maxFootDeltaMeters; // Native 0 disables the height check.
	std::uint32_t reserved;
};

enum : std::uint32_t { Unavailable = 0u, Selected = 1u, NoTarget = 2u };
enum : std::uint32_t {
	BadBatch = 1u << 0,
	UnsupportedQuery = 1u << 1,
	IncompleteRoster = 1u << 2,
	UnavailablePose = 1u << 3,
	UnsupportedWorldTarget = 1u << 4,
};

// u0, same query index. Unavailable is a fallback, not no target. Consumers
// must match wave/step/visit/epoch and both identities before accepting.
struct Result {
	std::uint32_t selfEntity, selfGeneration, targetEntity, targetGeneration;
	std::uint32_t status, targetOrdinal;
	float distanceSq;
	std::uint32_t failure;
	std::uint32_t stepLo, stepHi, visitLo, visitHi;
	std::uint32_t epoch, waveToken, selfLife, targetLife;
};

static_assert(sizeof(Batch) == 64 && offsetof(Batch, flags) == 48);
static_assert(sizeof(RosterRow) == 32 && offsetof(RosterRow, flags) == 20);
static_assert(sizeof(Query) == 32 && offsetof(Query, maxFootDeltaMeters) == 24);
static_assert(sizeof(Result) == 64 && offsetof(Result, stepLo) == 32 && offsetof(Result, waveToken) == 52);

} // namespace LegionResidentNearestTarget
