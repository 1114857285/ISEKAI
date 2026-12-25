#pragma once

#include <cstdint>

namespace GpuProjectileHurtboxBatch {
// Inclusive ranges in the existing CPU projectile hurtbox grid. Positions,
// eligibility, damage and physics query state do not enter this transport.
struct CellRect {
	std::int32_t minX, minZ, maxX, maxZ;
};

inline constexpr std::uint32_t MaxTargets = 4096;
inline constexpr std::uint32_t MaxQueries = 2048;
inline constexpr std::uint32_t MaxCandidates = 64;

struct CandidateRow {
	std::uint32_t count;
	std::uint32_t targetIndex[MaxCandidates];
};

// Main game thread only. Returns a row for every query in this invocation,
// never an older result. Candidates are unordered; count > MaxCandidates
// requires the caller to use the original CPU query for that row. False
// leaves results untouched and requires the CPU path for the entire batch.
bool Run(const CellRect* targets, std::uint32_t targetCount,
	const CellRect* queries, std::uint32_t queryCount, CandidateRow* results);

// Call before tearing down the active D3D12 device, outside the frame loop.
void Shutdown();
}
