#pragma once

#include "IsekaiCastleSiegeAim.h"

#include <limits>

namespace IsekaiMistbankBoltField {
using IsekaiCastleMap::Point;

inline bool OutsideApproach(Point feet,bool grounded,bool traversing) {
	return grounded && !traversing && IsekaiCastleMap::FiniteAimPoint(feet) &&
		feet.z<IsekaiCastleMap::kFrontOuterZ;
}

// Stable top-K for the optional infantry fallback. Do not let geometry
// queries grow with the roster or replace the existing counter-device pass.
inline constexpr std::size_t kFirstContactBudget=3;
template<class Candidate,class Read,class Clear>
std::optional<Candidate> Select(std::size_t count,Point muzzle,Read read,Clear clear) {
	struct Rank { std::optional<Candidate> candidate; float planar=(std::numeric_limits<float>::infinity)(); };
	std::array<Rank,kFirstContactBudget> shortlist{};
	for (std::size_t i=0;i<count;++i) {
		const auto candidate=read(i);
		if (!candidate) continue;
		const float planar=std::hypot(candidate->aim.x-muzzle.x,candidate->aim.z-muzzle.z);
		if (!std::isfinite(planar) || planar>=shortlist.back().planar) continue;
		for (std::size_t j=0;j<shortlist.size();++j) if (planar<shortlist[j].planar) {
			for (std::size_t tail=shortlist.size()-1;tail>j;--tail) shortlist[tail]=shortlist[tail-1];
			shortlist[j]={candidate,planar};
			break;
		}
	}
	for (const auto& rank:shortlist) if (rank.candidate && clear(*rank.candidate)) return rank.candidate;
	return {};
}

} // namespace IsekaiMistbankBoltField
