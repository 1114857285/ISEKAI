#pragma once

#include "IsekaiCastleMapLayout.h"

#include <limits>

namespace IsekaiCastleMap {

inline constexpr float kLadderStagingZ = kLadderCampZ;
inline constexpr float kLadderCarryCenterZ = -3.29f, kLadderCarryHalfZ = 3.58f;
inline constexpr float kLadderCarryHalfX = 1.16f, kLadderCarryHalfY = .35f;
inline constexpr float kLadderLowerLandingSetback = .80f, kOpenLadderQueueGap = 5.80f;
inline constexpr float kLadderStandbySetback = 1.80f, kLadderStandbyArrival = .17f;

inline constexpr Point LadderStandbyPoint(Point lowerLanding) {
	return {lowerLanding.x,lowerLanding.y,lowerLanding.z-kLadderStandbySetback};
}

inline bool AtLadderStandbyPoint(Point feet,Point standby) {
	const float x=feet.x-standby.x, z=feet.z-standby.z;
	return std::fabs(feet.y-standby.y)<=.25f && x*x+z*z<=kLadderStandbyArrival*kLadderStandbyArrival;
}

inline constexpr Point LadderQueueAnchor(const TowerApproach& route, bool open) {
	return open ? Point{route.foot.x,route.foot.y,route.foot.z-kLadderLowerLandingSetback-kOpenLadderQueueGap}
		: route.staging;
}

// Match the closest distinct soldiers to the actual open mouths. There are
// only two channels; the two best choices per channel suffice for an exact
// minimum-cost assignment without allocating or sorting the whole roster.
class LadderHeadPlanner {
public:
	static constexpr std::size_t None=(std::numeric_limits<std::size_t>::max)();
	explicit LadderHeadPlanner(std::array<bool,2> ready) : ready_(ready) {}
	void Consider(std::size_t slot,std::array<float,2> distanceSq) {
		if (slot == None) return;
		for (std::size_t i=0;i<ready_.size();++i) {
			const float score=distanceSq[i];
			if (!ready_[i] || !std::isfinite(score) || score < 0.f) continue;
			auto& choices=top_[i];
			if (choices[0].slot == slot || choices[1].slot == slot) continue;
			if (Ahead(slot,score,choices[0])) { choices[1]=choices[0]; choices[0]={slot,score}; }
			else if (Ahead(slot,score,choices[1])) choices[1]={slot,score};
		}
	}
	std::array<std::size_t,2> Assign() const {
		const auto& a=top_[0];
		const auto& b=top_[1];
		if (a[0].slot != b[0].slot || a[0].slot == None) return {a[0].slot,b[0].slot};
		if (a[1].slot == None && b[1].slot == None)
			return a[0].score <= b[0].score ? std::array<std::size_t,2>{a[0].slot,None}
				: std::array<std::size_t,2>{None,b[0].slot};
		if (b[1].slot == None || (a[1].slot != None && a[1].score-a[0].score < b[1].score-b[0].score))
			return {a[1].slot,b[0].slot};
		return {a[0].slot,b[1].slot};
	}
private:
	struct Pick { std::size_t slot=None; float score=(std::numeric_limits<float>::infinity)(); };
	static bool Ahead(std::size_t slot,float score,const Pick& other) {
		return score < other.score || (score == other.score && slot < other.slot);
	}
	std::array<bool,2> ready_{};
	std::array<std::array<Pick,2>,2> top_{};
};

inline constexpr Point LadderQueueTarget(Point staging, unsigned index, float divertedDistance, bool open) {
	const auto col = index%6;
	const float x = open ? (static_cast<float>(col)-2.5f)*1.35f
		: (col<3 ? -1.f : 1.f)*(3.10f+static_cast<float>(col%3)*1.32f);
	return {staging.x+x,staging.y,staging.z-divertedDistance-static_cast<float>(index/6)*1.38f};
}

// Staged and moving vehicles keep the same real envelope. Route the approach
// to the reserved waiting slot around that envelope, including its operators.
// This is an ordinary motor intent, not a collision waiver or a forced move.
inline constexpr Point LadderQueueStep(Point carrier, Point feet, Point goal) {
	constexpr float flankClear = kLadderCrewX+.90f, endClear = .85f, arrival = .18f;
	const float goalSide = goal.x < carrier.x ? -1.f : 1.f;
	const float x = feet.x-carrier.x;
	if (goalSide*x >= flankClear) return goal;
	const float south = carrier.z+kLadderCarryCenterZ-kLadderCarryHalfZ-endClear;
	const float north = carrier.z+kLadderCarryCenterZ+kLadderCarryHalfZ+endClear;
	if ((feet.z <= south+arrival && goal.z <= south+arrival) ||
		(feet.z >= north-arrival && goal.z >= north-arrival)) return goal;
	if (feet.z <= south+arrival || feet.z >= north-arrival) return {goal.x,feet.y,feet.z};
	if (x > -flankClear && x < flankClear) {
		// A unit displaced next to a moving cart first gives it room on
		// the side it is already on. Do not cross the crew strip to change sides.
		return {carrier.x+(x<0.f ? -3.10f : 3.10f),feet.y,feet.z};
	}
	return {feet.x,feet.y,south};
}
}
