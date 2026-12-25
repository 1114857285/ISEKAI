#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace LegionResidentOrder {

// This is only an ordering reference. Its caller must conservatively prove
// that an XZ footprint encloses every read or write for that source action
// (including dependent sweep/slide phases), not just the starting capsule.
// Non-spatial or otherwise unbounded effects must be Unknown, never Empty.
struct XzRect {
	float minX = 0.0f, minZ = 0.0f, maxX = 0.0f, maxZ = 0.0f;
};

enum class Extent : std::uint8_t { Empty, ClosedRect, Unknown };

struct Footprint {
	Extent extent = Extent::Empty;
	XzRect bounds{};

	static Footprint Local(XzRect bounds) noexcept { return {Extent::ClosedRect, bounds}; }
	static Footprint Unbounded() noexcept { return {Extent::Unknown, {}}; }
};

struct Access {
	Footprint reads{};
	Footprint writes{};
};

namespace Detail {
inline bool Valid(Footprint f) noexcept {
	switch (f.extent) {
	case Extent::Empty:
	case Extent::Unknown:
		return true; // No bounds are associated with either tag.
	case Extent::ClosedRect:
		return std::isfinite(f.bounds.minX) && std::isfinite(f.bounds.minZ) &&
			std::isfinite(f.bounds.maxX) && std::isfinite(f.bounds.maxZ) &&
			f.bounds.minX <= f.bounds.maxX && f.bounds.minZ <= f.bounds.maxZ;
	}
	return false;
}

inline bool Barrier(const Access& access) noexcept {
	return access.reads.extent == Extent::Unknown || access.writes.extent == Extent::Unknown;
}

inline bool Overlap(Footprint a, Footprint b) noexcept {
	return a.extent == Extent::ClosedRect && b.extent == Extent::ClosedRect &&
		a.bounds.minX <= b.bounds.maxX && b.bounds.minX <= a.bounds.maxX &&
		a.bounds.minZ <= b.bounds.maxZ && b.bounds.minZ <= a.bounds.maxZ;
}

inline bool Conflict(const Access& earlier, const Access& later) noexcept {
	return Overlap(earlier.writes, later.reads) ||  // RAW: next action reads the previous write.
		Overlap(earlier.reads, later.writes) ||     // WAR: first action must still read the old value.
		Overlap(earlier.writes, later.writes);     // WAW: retain the final source-order writer.
}
} // namespace Detail

// Allocate the earliest wave satisfying every earlier -> later conflict edge.
// Input ordinal is authoritative, not entity ID, spatial key or GPU completion
// order. Consumers apply a visibility barrier between waves. Unknown gets an
// exclusive wave and orders even otherwise independent/no-op rows across it.
// On invalid input no output is written. Complexity O(count^2) within a
// barrier-delimited span; this is a pure reference, not a runtime scheduler.
inline bool AssignEarliestWaves(const Access* accesses, std::size_t count,
	std::uint32_t* waves, std::size_t waveCapacity, std::uint32_t& waveCount) noexcept {
	if (count > waveCapacity || count > (std::numeric_limits<std::uint32_t>::max)() ||
		(count && (!accesses || !waves))) return false;
	for (std::size_t i = 0; i < count; ++i) {
		if (!Detail::Valid(accesses[i].reads) || !Detail::Valid(accesses[i].writes)) return false;
	}

	std::size_t spanStart = 0;
	std::uint32_t spanFloor = 0, used = 0;
	for (std::size_t i = 0; i < count; ++i) {
		const auto& access = accesses[i];
		if (Detail::Barrier(access)) {
			waves[i] = used++;
			spanFloor = used;
			spanStart = i + 1;
			continue;
		}
		std::uint32_t wave = spanFloor;
		for (std::size_t earlier = spanStart; earlier < i; ++earlier) {
			if (waves[earlier] >= wave && Detail::Conflict(accesses[earlier], access)) wave = waves[earlier] + 1;
		}
		waves[i] = wave;
		if (used <= wave) used = wave + 1;
	}
	waveCount = used;
	return true;
}

} // namespace LegionResidentOrder
