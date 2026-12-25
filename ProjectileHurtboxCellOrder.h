#pragma once

#include "GpuProjectileHurtboxBatch.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace ProjectileHurtboxCellOrder {
using GpuProjectileHurtboxBatch::CandidateRow;
using GpuProjectileHurtboxBatch::CellRect;
using GpuProjectileHurtboxBatch::MaxCandidates;

inline bool Valid(const CellRect& r) noexcept {
	return r.minX <= r.maxX && r.minZ <= r.maxZ;
}

inline bool Same(const CellRect& a, const CellRect& b) noexcept {
	return a.minX == b.minX && a.minZ == b.minZ && a.maxX == b.maxX && a.maxZ == b.maxZ;
}

using OrderedIndices = std::array<std::uint32_t, MaxCandidates>;

// The existing CPU walk visits Z rows, then X columns, then original hurtbox
// storage order, suppressing repeats after the first common cell. A compute
// workgroup can emit in any order; collisions must not inherit atomic order.
inline bool Restore(const CellRect& query, const CellRect* targets, std::size_t targetCount,
	const CandidateRow& row, OrderedIndices& indices) noexcept {
	struct Candidate { std::int32_t z, x; std::uint32_t index; };
	if (!Valid(query) || row.count > MaxCandidates || row.count > targetCount || (row.count && !targets)) return false;
	std::array<Candidate, MaxCandidates> sorted;
	for (std::uint32_t i = 0; i < row.count; ++i) {
		const auto index = row.targetIndex[i];
		if (index >= targetCount) return false;
		const auto& r = targets[index];
		const auto x = (std::max)(query.minX, r.minX), z = (std::max)(query.minZ, r.minZ);
		if (x > (std::min)(query.maxX, r.maxX) || z > (std::min)(query.maxZ, r.maxZ)) return false;
		sorted[i] = {z, x, index};
	}
	std::sort(sorted.begin(), sorted.begin() + row.count, [](const Candidate& a, const Candidate& b) {
		return a.z != b.z ? a.z < b.z : a.x != b.x ? a.x < b.x : a.index < b.index;
	});
	for (std::uint32_t i = 0; i < row.count; ++i) {
		if (i && sorted[i - 1].index == sorted[i].index) return false;
		indices[i] = sorted[i].index;
	}
	return true;
}
}
