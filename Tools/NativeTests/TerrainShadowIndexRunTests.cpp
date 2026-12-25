#include "../../TerrainShadowIndexRun.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>

using TerrainShadowIndexRun::FullLod0;

namespace {
struct Range { std::uint32_t start, count; };

template <std::size_t Size>
std::uint32_t CountFor(const std::array<Range, Size>& ranges, std::uint64_t available) {
	FullLod0 run;
	for (const auto& range : ranges) run.Append(range.start, range.count);
	return run.Count(available);
}

// Independent small-buffer oracle: expand the draw sequence to its actual
// IB positions, then prove that it visits every position in original order.
bool SameIndexSequence(const Range* ranges, std::size_t used, std::uint32_t available) {
	std::array<std::uint32_t, 128> visited{};
	std::size_t write = 0;
	for (std::size_t i = 0; i < used; ++i) {
		const auto& range = ranges[i];
		if (!range.count || range.count % 3u || range.count > visited.size() - write) return false;
		for (std::uint32_t n = 0; n < range.count; ++n) visited[write++] = range.start + n;
	}
	if (!write || write != available) return false;
	for (std::size_t i = 0; i < write; ++i) if (visited[i] != i) return false;
	return true;
}
} // namespace

int main() {
	unsigned checks = 0, failed = 0;
	const auto check = [&](bool ok, const char* label) {
		++checks;
		if (!ok && ++failed <= 20) std::fprintf(stderr, "FAIL: %s\n", label);
	};
	check(FullLod0{}.Count(0) == 0 && FullLod0{}.Count(6) == 0, "empty stream is never admitted");
	check(CountFor(std::array{Range{0, 6}, Range{6, 3}}, 9) == 9, "adjacent triangles preserve every IB index");
	check(CountFor(std::array{Range{0, 6}, Range{9, 6}}, 15) == 0, "interleaved other LOD creates a real gap");
	check(CountFor(std::array{Range{0, 6}}, 9) == 0, "unselected tail cannot be drawn");
	check(CountFor(std::array{Range{0, 6}}, 3) == 0, "bound IB smaller than run cannot be drawn");
	check(CountFor(std::array{Range{0, 6}, Range{3, 3}}, 6) == 0, "overlap cannot be drawn twice");
	check(CountFor(std::array{Range{6, 3}, Range{0, 6}}, 9) == 0, "ranges may not be sorted into a new draw order");
	check(CountFor(std::array{Range{0, 0}, Range{0, 6}}, 6) == 0, "empty range invalidates this whole proof");
	check(CountFor(std::array{Range{0, 2}, Range{2, 4}}, 6) == 0, "preserve old TRIANGLELIST boundaries");
	FullLod0 poisoned;
	check(poisoned.Append(0, 6) && !poisoned.Append(9, 3) && !poisoned.Append(6, 3) && poisoned.Count(9) == 0,
		"later ranges cannot repair a previously invalid proof");
	constexpr auto max = (std::numeric_limits<std::uint32_t>::max)();
	FullLod0 limit;
	check(limit.Append(0, max - 3) && limit.Append(max - 3, 3) && limit.Count(max) == max, "exact uint32 draw limit");
	check(limit.Count(std::uint64_t{max} + 1) == 0 && !limit.Append(max, 3) && limit.Count(max) == 0,
		"overflow cannot wrap to a valid coverage claim");
	FullLod0 mistbank;
	constexpr std::uint32_t perChunk = 16u * 16u * 6u;
	for (std::uint32_t i = 0; i < 1024; ++i) mistbank.Append(i * perChunk, perChunk);
	check(mistbank.Count(512u * 512u * 6u) == 1572864u, "pinned Mistbank 32 by 32 LOD0 chunk ranges");

	std::uint32_t seed = 0xac3737a5u;
	const auto next = [&] {
		seed = 1664525u * seed + 1013904223u;
		return seed >> 12;
	};
	for (unsigned trial = 0; trial < 12000; ++trial) {
		std::array<Range, 8> ranges{};
		const auto used = next() % (ranges.size() + 1);
		std::uint32_t span = 0;
		for (std::size_t i = 0; i < used; ++i) {
			const auto n = (1u + next() % 5u) * 3u;
			ranges[i] = {span, n};
			span += n;
		}
		if (used) {
			const auto at = next() % used;
			switch (next() % 7u) {
			case 0: ranges[at].count = 0; break;
			case 1: ++ranges[at].count; break;
			case 2: ranges[at].start += 3; break;
			case 3: ranges[at].start -= (ranges[at].start ? 3u : 0u); break;
			case 4: if (span) --span; break;
			case 5: span += 3; break;
			default: break;
			}
		}
		FullLod0 test;
		for (std::size_t i = 0; i < used; ++i) test.Append(ranges[i].start, ranges[i].count);
		const auto expected = SameIndexSequence(ranges.data(), used, span) ? span : 0u;
		check(test.Count(span) == expected, "deterministic exact index-sequence comparison");
	}
	std::printf("Terrain shadow index-run proof: %u/%u passed\n", checks - failed, checks);
	return failed ? 1 : 0;
}
