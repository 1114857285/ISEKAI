#pragma once

#include "IsekaiCastleGateApproach.h"

#include <limits>
#include <optional>

namespace IsekaiCastleMap {

inline constexpr float kWorkCornerMargin=.40f; // room for motor arrival/braking before a corner
struct WorkApproachStrip { float minZ,maxZ; };

inline constexpr Bounds WorkFootprint(Point root,Point offset,Point half) {
	return GateApproachWork{root,offset,half}.Footprint();
}

// One local obstacle, plus an optional authored floor strip. Only an XZ
// steering goal: world collisions, live actors, floor ownership and the
// actual operator's action/arrival remain the engine's responsibility.
inline std::optional<Point> ApproachWorkSeat(Point from,Point seat,Bounds box,float pad,
	std::optional<WorkApproachStrip> strip=std::nullopt) {
	const auto finite=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (!finite(from) || !finite(seat) || !finite(box.lower) || !finite(box.upper) || !std::isfinite(pad) || pad<=0.f ||
		box.lower.x>=box.upper.x || box.lower.z>=box.upper.z) return {};
	const auto usable=[&](Point p) { return !strip || (p.z>=strip->minZ && p.z<=strip->maxZ); };
	const auto distance=[](Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z); };
	const auto hit=[&](Point a,Point b) { return GatePathHits(a,b,box,pad); };
	seat.y=from.y; // a distant post cannot impose a different feet height as an order
	if (!usable(seat) || hit(seat,seat)) return {};
	if (!hit(from,seat)) return seat;
	const float loX=box.lower.x-pad-kWorkCornerMargin, hiX=box.upper.x+pad+kWorkCornerMargin;
	const float loZ=box.lower.z-pad-kWorkCornerMargin, hiZ=box.upper.z+pad+kWorkCornerMargin;
	constexpr float inf=(std::numeric_limits<float>::infinity)();
	float best=inf;
	std::optional<Point> next;
	if (hit(from,from)) {
		// If a hit reaction left the actor within the padded outline, only
		// propose a short outward intent. The motor may decline it; no warp.
		const std::array<Point,4> exits{{{loX,from.y,from.z},{hiX,from.y,from.z},{from.x,from.y,loZ},{from.x,from.y,hiZ}}};
		for (auto p:exits) if (usable(p)) {
			const float cost=distance(from,p)+.01f*distance(p,seat);
			if (cost<best) { best=cost; next=p; }
		}
		return next;
	}
	const std::array<Point,4> corners{{{loX,from.y,loZ},{hiX,from.y,loZ},{hiX,from.y,hiZ},{loX,from.y,hiZ}}};
	std::array<float,4> tail{inf,inf,inf,inf};
	for (std::size_t i=0;i<corners.size();++i)
		if (usable(corners[i]) && !hit(corners[i],seat)) tail[i]=distance(corners[i],seat);
	for (std::size_t repeat=0;repeat<corners.size();++repeat) for (std::size_t i=0;i<corners.size();++i) {
		if (!usable(corners[i])) continue;
		for (const auto j:{(i+1)%corners.size(),(i+corners.size()-1)%corners.size()})
			if (usable(corners[j])) tail[i]=(std::min)(tail[i],tail[j]+distance(corners[i],corners[j]));
	}
	for (std::size_t i=0;i<corners.size();++i) {
		const auto p=corners[i];
		const float leg=distance(from,p), cost=leg+tail[i];
		if (leg>.155f && cost<best && !hit(from,p)) { best=cost; next=p; }
	}
	return next;
}
}
