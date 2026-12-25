#pragma once

#include <array>
#include <cstddef>

// Keep the same slots and strict comparisons as bounded vector + max_element.
// Equal distances retain the earlier candidate; the first maximum is replaced.
// Only a successful replacement can invalidate the cached maximum.
template<class Candidate, std::size_t Capacity>
class CombatStableNearestCandidates {
	static_assert(Capacity > 0, "Candidate capacity must be positive");
public:
	bool Insert(const Candidate& candidate, float distanceSquared) {
		if (mCount < Capacity) {
			mEntries[mCount] = candidate;
			mDistances[mCount++] = distanceSquared;
			if (mCount == Capacity) RecomputeFarthest();
			return true;
		}
		if (!(distanceSquared < mDistances[mFarthest])) return false;
		mEntries[mFarthest] = candidate;
		mDistances[mFarthest] = distanceSquared;
		RecomputeFarthest();
		return true;
	}

	std::size_t size() const { return mCount; }
	bool empty() const { return mCount == 0; }
	const Candidate* begin() const { return mEntries.data(); }
	const Candidate* end() const { return mEntries.data() + mCount; }
	const Candidate& operator[](std::size_t index) const { return mEntries[index]; }

private:
	void RecomputeFarthest() {
		mFarthest = 0;
		for (std::size_t index = 1; index < mCount; ++index) {
			// Match std::max_element even for equal, signed-zero or NaN keys.
			if (mDistances[mFarthest] < mDistances[index]) mFarthest = index;
		}
	}

	std::array<Candidate, Capacity> mEntries = {};
	std::array<float, Capacity> mDistances = {};
	std::size_t mCount = 0;
	std::size_t mFarthest = 0;
};
