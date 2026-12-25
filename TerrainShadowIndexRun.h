#pragma once

#include <cstdint>
#include <limits>

namespace TerrainShadowIndexRun {

// One append per original LOD0 draw, in original order. A successful Count
// proves these draws concatenate to the entire unchanged TRIANGLELIST IB.
// Selection (chunk side, culling, LOD) and equality of draw state are caller
// responsibilities; this proof only covers index ranges.
struct FullLod0 {
	constexpr bool Append(std::uint32_t start, std::uint32_t count) noexcept {
		if (!mValid || start != mCount || count == 0 || count % 3u != 0 ||
			count > (std::numeric_limits<std::uint32_t>::max)() - mCount) {
			mValid = false;
			return false;
		}
		mCount += count;
		return true;
	}

	constexpr std::uint32_t Count(std::uint64_t available) const noexcept {
		return mValid && available == mCount ? mCount : 0u;
	}

private:
	std::uint32_t mCount = 0;
	bool mValid = true;
};

} // namespace TerrainShadowIndexRun
