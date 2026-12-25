#pragma once

#include "IsekaiCastleBattleRules.h"
#include "IsekaiCastleLadderApronRoute.h"

#include <array>
#include <cmath>
#include <limits>

namespace IsekaiCastleBattle {

// A relief operator comes from the existing local engineering detail, not
// a newly spawned fighter or an arbitrary soldier on another level.
inline constexpr bool IsLocalRelief(const Slot& slot, Side side, Zone zone) {
	return !slot.player && slot.role == Role::EngineCrew && slot.side == side && slot.zone == zone;
}

inline constexpr float kMaxReplacementTravel = 32.f;
inline float ReliefDistanceSq(float dx, float dy, float dz) {
	constexpr float kSameLevelTolerance = .80f;
	const auto distanceSq = dx*dx+dz*dz;
	constexpr float invalid = (std::numeric_limits<float>::infinity)();
	return std::isfinite(distanceSq) && std::isfinite(dy) &&
		std::fabs(dy) <= kSameLevelTolerance &&
		distanceSq <= kMaxReplacementTravel*kMaxReplacementTravel ? distanceSq : invalid;
}

template<class CandidateFeet>
std::size_t PickApronRelief(IsekaiCastleMap::LadderApronRoute& apron,
	IsekaiCastleMap::Point seat,std::size_t count,CandidateFeet&& feetAt) {
	auto chosen=count;
	float best=(std::numeric_limits<float>::infinity)();
	apron.WithApproachCosts({seat,std::nullopt},[&](const auto& cost) {
		for (std::size_t i=0;i<count;++i) {
			const auto feet=feetAt(i);
			if (!feet || !std::isfinite(ReliefDistanceSq(feet->x-seat.x,feet->y-seat.y,feet->z-seat.z))) continue;
			const auto path=cost(*feet)[0];
			if (path<best) { best=path; chosen=i; }
		}
	});
	return chosen;
}

enum class LadderReliefState { Assigned, Waiting, Exhausted };

enum class LadderCrewPhase { Staging, Fighting };

// An assigned carrier is present but parked until the roster is released.
inline constexpr bool AssignedLadderCarrier(LadderCrewPhase phase,bool livingDeployed,
	bool hasBrain,bool brainEnabled) {
	return livingDeployed && hasBrain && brainEnabled==(phase==LadderCrewPhase::Fighting);
}

struct LadderReliefCandidate {
	bool eligible = false; // Living engineer from this wing, including temporarily busy ones.
	std::array<float,2> seatCost{
		(std::numeric_limits<float>::infinity)(), (std::numeric_limits<float>::infinity)()};
};

struct LadderReliefPlan {
	LadderReliefState state = LadderReliefState::Exhausted;
	std::array<std::size_t,2> seats{};
};

// Candidates are unique roster slots. Keep both seats unmodified until a
// complete pair can claim them. Infinite cost is a temporary restriction.
template <std::size_t N>
LadderReliefPlan PlanLadderRelief(const std::array<LadderReliefCandidate,N>& candidates, std::size_t count) {
	LadderReliefPlan plan{};
	if (count>N) return plan;
	std::size_t eligible=0;
	for (std::size_t i=0; i<count; ++i) if (candidates[i].eligible) ++eligible;
	if (eligible<2) return plan;
	plan.state=LadderReliefState::Waiting;
	float best=(std::numeric_limits<float>::infinity)();
	for (std::size_t left=0; left<count; ++left) {
		if (!candidates[left].eligible || !std::isfinite(candidates[left].seatCost[0])) continue;
		for (std::size_t right=0; right<count; ++right) {
			if (right==left || !candidates[right].eligible || !std::isfinite(candidates[right].seatCost[1])) continue;
			const float cost=candidates[left].seatCost[0]+candidates[right].seatCost[1];
			if (cost<best) {
				best=cost;
				plan={LadderReliefState::Assigned,{left,right}};
			}
		}
	}
	return plan;
}

// Keep an incumbent's zero-cost seat and busy crew's infinite costs. For
// available replacements, rank only the already allowed level/range pairs
// by the very same route that will issue their walking orders.
template <std::size_t N>
LadderReliefPlan PlanApronLadderRelief(IsekaiCastleMap::LadderApronRoute& apron,
	const std::array<IsekaiCastleMap::Point,2>& seats,
	std::array<LadderReliefCandidate,N>& candidates,
	const std::array<std::optional<IsekaiCastleMap::Point>,N>& feet, std::size_t count) {
	if (count>N) return {};
	std::array<std::optional<IsekaiCastleMap::Point>,2> goals{};
	for (std::size_t i=0;i<count;++i) if (candidates[i].eligible && feet[i])
		for (std::size_t seat=0;seat<seats.size();++seat)
			if (std::isfinite(candidates[i].seatCost[seat])) goals[seat]=seats[seat];
	apron.WithApproachCosts(goals,[&](const auto& cost) {
		for (std::size_t i=0;i<count;++i) {
			if (!candidates[i].eligible || !feet[i] ||
				(!std::isfinite(candidates[i].seatCost[0]) && !std::isfinite(candidates[i].seatCost[1]))) continue;
			const auto lengths=cost(*feet[i]);
			for (std::size_t seat=0;seat<seats.size();++seat)
				if (std::isfinite(candidates[i].seatCost[seat])) candidates[i].seatCost[seat]=lengths[seat];
		}
	});
	return PlanLadderRelief(candidates,count);
}

} // namespace IsekaiCastleBattle
