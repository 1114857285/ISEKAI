#pragma once

#include "IsekaiMistbankStairTransit.h"

#include <limits>

namespace IsekaiMistbankWallPursuit {
using IsekaiCastleMap::Point;
using IsekaiMistbankRampart::WalkCourse;
using IsekaiMistbankStairTransit::Wing;
inline constexpr std::size_t None=(std::numeric_limits<std::size_t>::max)();

struct Detail {
	std::size_t actor=None,target=None;
};
using Orders=std::array<Detail,IsekaiMistbankStairTransit::kCount>;
inline constexpr bool Active(unsigned defenders,unsigned wallAttackers,unsigned wallDefenders) {
	return defenders>1 && wallAttackers && wallDefenders; // one remaining defender already has endgame orders
}

// Per-tactical-review assignment, not movement or damage authority. The
// caller only submits grounded, uncommitted assault infantry and live wall
// defenders. Retain existing pairs, allocate local objectives for both
// wings first, then allow an otherwise free wing to help via the real walk.
template<std::size_t N>
Orders Assign(const WalkCourse& course,const std::array<std::optional<Point>,N>& feet,
	std::size_t defenderBegin,const Orders& previous) {
	struct Position { WalkCourse::PursuitPosition walk; std::size_t wing; };
	std::array<std::optional<Position>,N> map{};
	for (std::size_t i=0;i<N;++i) if (feet[i])
		if (const auto p=course.ProjectForPursuit(*feet[i])) map[i]=Position{*p,Wing(*feet[i])};
	Orders result{};
	std::array<bool,N> used{};
	for (std::size_t wing=0;wing<result.size();++wing) {
		const auto pair=previous[wing];
		if (pair.actor>=defenderBegin || pair.actor>=N || pair.target<defenderBegin || pair.target>=N ||
			!map[pair.actor] || !map[pair.target] || used[pair.actor] || used[pair.target]) continue;
		if (!std::isfinite(course.PursuitDistance(map[pair.actor]->walk,map[pair.target]->walk))) continue;
		result[wing]=pair;
		used[pair.actor]=used[pair.target]=true;
	}
	for (const bool localOnly:{true,false}) for (std::size_t wing=0;wing<result.size();++wing) {
		auto& out=result[wing];
		if (out.actor!=None) continue;
		float best=(std::numeric_limits<float>::infinity)();
		for (std::size_t i=0;i<defenderBegin && i<N;++i) {
			if (!map[i] || used[i] || map[i]->wing!=wing) continue;
			for (std::size_t j=defenderBegin;j<N;++j) {
				if (!map[j] || used[j] || (localOnly && map[j]->wing!=wing)) continue;
				const auto cost=course.PursuitDistance(map[i]->walk,map[j]->walk);
				if (cost<best) { best=cost; out={i,j}; }
			}
		}
		if (out.actor!=None) used[out.actor]=used[out.target]=true;
	}
	return result;
}
}
