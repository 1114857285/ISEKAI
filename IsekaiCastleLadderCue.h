#pragma once

#include "IsekaiCastleLadder.h"

namespace IsekaiCastleBattle {
enum class LadderMouthCue { Hidden, Unavailable, GroundFirst, FinishAction, Align, OppositeFlow, Busy, WrongFooting, Obstructed, Ready };

struct LadderMouthFacts {
	bool found=false, valid=false, grounded=false, control=false, aligned=false;
	bool canApproach=false, opposing=false, occupied=false, correctSupport=false, clear=false, reservable=false;
};

constexpr LadderMouthCue ClassifyLadderMouth(const LadderMouthFacts& facts) {
	using Cue=LadderMouthCue;
	if (!facts.found) return Cue::Hidden;
	if (!facts.valid) return Cue::Unavailable;
	if (!facts.grounded) return Cue::GroundFirst;
	if (!facts.control) return Cue::FinishAction;
	if (!facts.aligned) return Cue::Align;
	if (!facts.canApproach) return facts.opposing ? Cue::OppositeFlow : facts.occupied ? Cue::Busy : Cue::Unavailable;
	if (!facts.correctSupport) return Cue::WrongFooting;
	if (!facts.clear) return Cue::Obstructed;
	return facts.reservable ? Cue::Ready : Cue::Unavailable;
}

struct LadderMouth {
	std::size_t lane=0, channel=0;
	IsekaiCastleLadder::Direction direction=IsekaiCastleLadder::Direction::Ascend;
	bool aligned=false;
};

// The caller supplies only verified links. This discovers an endpoint for
// presentation/input; it cannot grant a ticket or change a channel's state.
inline std::optional<LadderMouth> NearestLadderMouth(IsekaiCastleLadder::Point feet,
	const std::array<const IsekaiCastleLadder::LinkSpec*,2>& live) {
	using namespace IsekaiCastleLadder;
	constexpr float DiscoveryMeters=.85f;
	if (!detail::Finite(feet)) return {};
	std::optional<LadderMouth> result;
	float best=DiscoveryMeters*DiscoveryMeters;
	for (std::size_t lane=0;lane<live.size();++lane) {
		const auto* spec=live[lane];
		if (!spec || spec->channelCount>spec->channels.size()) continue;
		for (std::size_t channel=0;channel<spec->channelCount;++channel) {
			const auto& link=spec->channels[channel];
			for (const auto direction:{Direction::Ascend,Direction::Descend}) {
				const auto landing=direction==Direction::Ascend ? link.lowerLanding : link.upperLanding;
				const float dist=detail::DistanceSq(feet,landing);
				if (!(dist<=DiscoveryMeters*DiscoveryMeters)) continue;
				const bool aligned=detail::Near(feet,landing,spec->nearEndpoint);
				if (!result || (aligned!=result->aligned ? aligned : dist<best)) {
					result=LadderMouth{lane,channel,direction,aligned};
					best=dist;
				}
			}
		}
	}
	return result;
}

inline std::uint64_t LadderMouthSupport(const IsekaiCastleLadder::LinkSpec& spec,IsekaiCastleLadder::Direction direction) {
	return direction==IsekaiCastleLadder::Direction::Descend ? spec.upperOwner : spec.lowerOwner;
}
} // namespace IsekaiCastleBattle
