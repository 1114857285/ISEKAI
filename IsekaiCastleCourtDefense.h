#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleGateApproach.h"
#include "IsekaiWorldUnits.h"
#include "MeleeDefenseTargetLimit.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace IsekaiCastleMap {

enum class CourtFront : unsigned { Gate=0, WestBreach=1 };
struct CourtGuardDuty { CourtFront front; unsigned post; };
inline constexpr float kCourtGuardFront=kFrontInnerZ+.15f;
inline constexpr float kCourtGuardHalfWidth=kCurtainSolids[4].lower.x-.20f;
inline constexpr float kCourtGuardRear=kNorthZ-.35f;

inline constexpr bool InsideCourtGuardLine(Point feet) {
	return feet.x>=-kCourtGuardHalfWidth && feet.x<=kCourtGuardHalfWidth &&
		feet.z>=kCourtGuardFront && feet.z<=kCourtGuardRear;
}

inline constexpr MeleeDefenseTargetLimit CourtMeleeLimit() {
	return {true,kWorldOriginX-kCourtGuardHalfWidth,kWorldOriginX+kCourtGuardHalfWidth,kWorldOriginZ+kCourtGuardFront,
		kWorldOriginZ+kCourtGuardRear,kWallWalkY-.45f};
}

inline constexpr std::optional<CourtGuardDuty> CourtReserveDuty(const Slot& slot) {
	using namespace IsekaiCastleBattle;
	if (slot.side!=Side::Defenders || slot.formation!=Formation::CourtReserve ||
		slot.role!=Role::Reserve || slot.player) return std::nullopt;
	const auto i=slot.formationIndex;
	if (i>=1 && i<=4) return CourtGuardDuty{CourtFront::WestBreach,static_cast<unsigned>(i-1)};
	if (i>=5 && i<=7) return CourtGuardDuty{CourtFront::Gate,static_cast<unsigned>(i-5)};
	if (i==11) return CourtGuardDuty{CourtFront::Gate,3};
	return std::nullopt;
}

inline constexpr bool CourtWallResponseEligible(const Slot& slot) {
	using namespace IsekaiCastleBattle;
	return slot.side==Side::Defenders && slot.formation==Formation::CourtReserve &&
		slot.role==Role::Reserve && !slot.player && !CourtReserveDuty(slot);
}

// Count round-owned commitments, not just orders issued in this physics tick.
// A reserve keeps its place while walking up, fighting on the deck or returning.
struct CourtWallReliefReview { unsigned from=0, alternative=0; };

class CourtWallResponseBudget {
public:
	static constexpr unsigned Limit=6;
	static constexpr double VacancySeconds=.75;
	bool Dispatch(std::size_t rosterIndex,const Slot& slot,bool onCourtyardFloor,unsigned stair) {
		if (rosterIndex>=IsekaiCastleBattle::kRosterSize || !onCourtyardFloor || (stair!=1 && stair!=2) ||
			!CourtWallResponseEligible(slot) || Contains(rosterIndex)) return false;
		for (auto& entry:committed_) if (!entry.actor) { entry={rosterIndex+1,stair}; return true; }
		return false;
	}
	bool Contains(std::size_t rosterIndex) const {
		if (rosterIndex>=IsekaiCastleBattle::kRosterSize) return false;
		for (const auto entry:committed_) if (entry.actor==rosterIndex+1) return true;
		return false;
	}
	void Release(std::size_t rosterIndex) {
		if (rosterIndex<IsekaiCastleBattle::kRosterSize)
			for (auto& entry:committed_) if (entry.actor==rosterIndex+1) entry={};
	}
	unsigned Count() const {
		const auto assigned=AssignedByStair();
		return assigned[0]+assigned[1];
	}
	std::array<unsigned,2> AssignedByStair() const {
		std::array<unsigned,2> assigned{};
		for (const auto entry:committed_) if (entry.actor) ++assigned[entry.stair-1];
		return assigned;
	}
	unsigned ChooseStair(const std::array<unsigned,2>& enemyOnDeck,const std::array<bool,2>& reachable,
		unsigned nearbyStair) const {
		const auto assigned=AssignedByStair();
		if (assigned[0]+assigned[1]>=Limit) return 0;
		const bool west=reachable[0] && enemyOnDeck[0],east=reachable[1] && enemyOnDeck[1];
		if (!west || !east) return west ? 1u : east ? 2u : 0u;
		if (!assigned[0] && assigned[1]) return 1;
		if (!assigned[1] && assigned[0]) return 2;
		// Compare pressure per assigned reserve (including the next one).
		// No floats or iteration ordering decide between otherwise equal wings.
		const auto left=std::uint64_t{enemyOnDeck[0]}*(assigned[1]+1);
		const auto right=std::uint64_t{enemyOnDeck[1]}*(assigned[0]+1);
		return left!=right ? (left>right ? 1u : 2u) : (nearbyStair==2 ? 2u : 1u);
	}

	std::optional<CourtWallReliefReview> InspectApproach(std::size_t rosterIndex,unsigned currentStair,
		bool onUncommittedCourtyard,bool attackInTransit,const std::array<unsigned,2>& wallPressure,float dt) {
		if (rosterIndex>=IsekaiCastleBattle::kRosterSize) return {};
		for (auto& entry:committed_) if (entry.actor==rosterIndex+1) {
			if (!onUncommittedCourtyard || entry.stair!=currentStair || attackInTransit || wallPressure[entry.stair-1] ||
				!std::isfinite(dt) || dt<=0.f || dt>.10f) {
				entry.vacantSeconds=0.;
				return {}; // Unknown or discontinuous samples cannot prove clear.
			}
			if (entry.vacantSeconds<VacancySeconds) entry.vacantSeconds+=static_cast<double>(dt);
			if (!VacantLongEnough(entry)) return {};
			const unsigned other=3-entry.stair;
			return CourtWallReliefReview{entry.stair,wallPressure[other-1] ? other : 0u};
		}
		return {};
	}

	bool RedirectApproach(std::size_t rosterIndex,CourtWallReliefReview review) {
		if (rosterIndex>=IsekaiCastleBattle::kRosterSize ||
			(review.from!=1 && review.from!=2) || review.alternative!=3-review.from) return false;
		for (auto& entry:committed_) if (entry.actor==rosterIndex+1 && entry.stair==review.from && VacantLongEnough(entry)) {
			entry.stair=review.alternative;
			entry.vacantSeconds=0.;
			return true;
		}
		return false;
	}
private:
	struct Commitment { std::size_t actor=0; unsigned stair=0; double vacantSeconds=0.; };
	static bool VacantLongEnough(const Commitment& entry) { return entry.vacantSeconds+1.e-7>=VacancySeconds; }
	std::array<Commitment,Limit> committed_{};
};

inline bool OnCourtyardResponseFloor(Point feet,bool grounded) {
	return grounded && std::fabs(feet.y-kCourtY)<=.18f && InsideCourtGuardLine(feet);
}

inline bool RecallCourtWallResponse(Point feet,bool grounded,bool beforeFirstRiser,bool groundedEnemyInCourt) {
	return beforeFirstRiser && groundedEnemyInCourt && OnCourtyardResponseFloor(feet,grounded);
}

inline constexpr float CourtFrontX(CourtFront front) { return front==CourtFront::Gate ? kGateX : kBreachX; }
inline constexpr float CourtOpeningHalf(CourtFront front) { return front==CourtFront::Gate ? kGateWidth*.5f : kBreachWidth*.5f; }
inline constexpr float GroundEntryExitZ(CourtFront front) {
	return front==CourtFront::Gate ? kGateCourtExitZ : kBreachInsideExitZ;
}

// Crossing the court's population boundary is not clearing the opening.
// A soldier with this verified ground order keeps its own column until it
// reaches the existing exit. The ordinary motor may stop .14m short.
inline std::optional<Point> GroundEntryCourtExit(Point feet,CourtFront front,bool verifiedOpen,bool grounded) {
	constexpr float motorArrivalSlack=.18f;
	const float usableHalf=CourtOpeningHalf(front)-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	const float exit=GroundEntryExitZ(front);
	if (!verifiedOpen || !OnCourtyardResponseFloor(feet,grounded) || feet.z>=exit-motorArrivalSlack)
		return std::nullopt;
	if (front==CourtFront::Gate && InGateShoulder(feet)) return ClearGateShoulder(feet);
	if (!(std::fabs(feet.x-CourtFrontX(front))<=usableHalf)) return std::nullopt;
	return Point{feet.x,feet.y,exit};
}
inline constexpr Point CourtGuardPost(CourtGuardDuty duty) {
	// Stagger the flanks without occupying the attackers' approach centerline.
	return {CourtFrontX(duty.front)+(duty.post%2 ? 1.f : -1.f)*(CourtOpeningHalf(duty.front)+.22f),
		kCourtY,3.15f+static_cast<float>(duty.post/2)*1.25f};
}

inline bool PressureAtCourtFront(Point feet,CourtFront front,bool verifiedOpen) {
	return verifiedOpen && std::fabs(feet.y-kCourtY)<.65f &&
		std::fabs(feet.x-CourtFrontX(front))<CourtOpeningHalf(front)+1.35f &&
		feet.z>=kFrontOuterZ-5.2f && feet.z<=kFrontInnerZ+6.6f;
}

inline bool CourtGuardContact(Point self,Point enemy) {
	if (!std::isfinite(self.y) || !std::isfinite(enemy.y) ||
		std::fabs(self.y-kCourtY)>.40f || std::fabs(enemy.y-self.y)>.55f ||
		!InsideCourtGuardLine(enemy)) return false;
	const float dx=self.x-enemy.x,dz=self.z-enemy.z;
	return dx*dx+dz*dz<=5.5f*5.5f;
}

inline bool OnGroundEntryThroat(Point feet,CourtFront front,bool verifiedOpen) {
	const float usableHalf=CourtOpeningHalf(front)-IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	return verifiedOpen && std::fabs(feet.y-kCourtY)<=.40f &&
		std::fabs(feet.x-CourtFrontX(front))<=usableHalf && feet.z>=kFrontOuterZ && feet.z<kCourtGuardFront;
}

// Supplies an intent handoff only. Do not extend reach, authorize damage,
// or use this estimate instead of the world's current weapon/obstacle tests.
inline float GroundEntryMeleeContactSq(Point feet,Point enemy,CourtFront front,bool verifiedOpen,float range,
	bool finishingCourtExit=false) {
	constexpr float rejected=(std::numeric_limits<float>::infinity)();
	const bool atEntry=OnGroundEntryThroat(feet,front,verifiedOpen) ||
		(finishingCourtExit && GroundEntryCourtExit(feet,front,verifiedOpen,true).has_value());
	if (!atEntry || !(range>0.f) || !std::isfinite(range) ||
		!(std::fabs(enemy.y-kCourtY)<=.40f) || !(std::fabs(enemy.y-feet.y)<=.55f) ||
		(!InsideCourtGuardLine(enemy) && !OnGroundEntryThroat(enemy,front,true))) return rejected;
	const float dx=enemy.x-feet.x,dz=enemy.z-feet.z;
	const float sq=dx*dx+dz*dz;
	return sq<=range*range ? sq : rejected;
}

template<class ContactScore,class Clear>
std::optional<std::size_t> SelectGroundEntryMeleeTarget(std::size_t first,std::size_t last,ContactScore score,Clear clear) {
	std::optional<std::size_t> closest;
	float best=(std::numeric_limits<float>::infinity)();
	for (std::size_t i=first; i<last; ++i) {
		const float sq=score(i);
		if (!(sq>=0.f && sq<best) || !clear(i)) continue;
		closest=i;
		best=sq;
	}
	return closest;
}

} // namespace IsekaiCastleMap
