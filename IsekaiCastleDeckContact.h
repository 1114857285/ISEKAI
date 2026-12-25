#pragma once

#include "CharacterBodyContact.h"

namespace IsekaiCastleBattle {

// Character-pair separation changes XZ only. Preserve the current standing
// floor instead of turning a crowd correction into an implicit step/fall.
inline constexpr float kContactFloorUp=.075f, kContactFloorDown=.090f;
inline constexpr float kContactFloorNormalY=.65f;
inline constexpr float kContactRouteSampleMeters=.18f, kContactEdgeBufferMeters=.018f;
inline constexpr unsigned kContactRouteSamples=8, kContactEdgeRefinements=4;

inline bool IsStandingContactFloor(float feetY, bool hit, std::uint64_t owner, float supportY, float normalY) {
	if (!hit || !owner || !std::isfinite(normalY) || normalY < kContactFloorNormalY) return false;
	const float rise=supportY-feetY;
	return std::isfinite(rise) && rise <= kContactFloorUp && rise >= -kContactFloorDown;
}

// Only apply this to a body whose motor currently has a real standing floor.
// A hit reaction which already left the floor must not be caught or moved
// back. The callback is read-only; neither it nor this helper writes height.
template<class Supports>
float SupportedContactShare(CharacterBodyContact::Point from,float nx,float nz,float length,Supports&& supports) {
	if (!std::isfinite(length) || length<=.00001f || !std::isfinite(nx) || !std::isfinite(nz)) return 0.f;
	if (!supports(from)) return length;
	const auto position=[&](float d) { return CharacterBodyContact::Point{from.x+nx*d,from.y,from.z+nz*d}; };
	float previous=0.f;
	// Bound the unverified distance, not just the number of ray queries. A
	// large correction is split by the ordinary pair solver, not skipped.
	const float limit=(std::min)(length,kContactRouteSampleMeters*static_cast<float>(kContactRouteSamples));
	for (unsigned i=1; i<=kContactRouteSamples; ++i) {
		const float next=(std::min)(limit,kContactRouteSampleMeters*static_cast<float>(i));
		if (!supports(position(next))) {
			float good=previous, bad=next;
			for (unsigned test=0;test<kContactEdgeRefinements;++test) {
				const float midpoint=(good+bad)*.5f;
				if (supports(position(midpoint))) good=midpoint;
				else bad=midpoint;
			}
			const float kept=(std::max)(0.f,good-kContactEdgeBufferMeters);
			return kept<=.00001f || supports(position(kept)) ? kept : 0.f;
		}
		previous=next;
		if (next>=limit) break;
	}
	return previous;
}

// Normal ladder steps are short. Detect also handles a grazing XY path
// whose endpoint is clear. If already touching, only allow separation;
// a stationary mount or dismount may not start inside another capsule.
inline bool LadderActorSegmentClear(const CharacterBodyContact::Body& traveller,
	const CharacterBodyContact::Body& occupant) {
	using namespace CharacterBodyContact;
	constexpr float contactSlop=.001f;
	auto start=traveller;
	start.end=start.start;
	const float before=Depth(start,occupant);
	const float after=Depth(traveller,occupant);
	if (before>contactSlop) return after<=contactSlop || after<before-contactSlop;
	return after<=contactSlop && Detect(traveller,occupant).correction<=contactSlop;
}
}
