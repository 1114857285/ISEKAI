#pragma once

#include "IsekaiCastleClosingOrders.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiHighridgePerimeter.h"
#include "IsekaiHighridgeCourtyard.h"
#include "IsekaiMistbankDistrict.h"
#include "IsekaiMistbankRampart.h"

namespace IsekaiCastleBattle {

enum class FrontPlace { Outside, Court, Wall, Transit };
struct FrontPresence { FrontPlace place; unsigned stair=0; };

inline FrontPresence ReadFrontPresence(IsekaiCastleMap::Point feet,bool grounded,bool ladderTransit,bool breached,
	const IsekaiHighridgePerimeter::Course* perimeter=nullptr,bool mistbank=false) {
	using namespace IsekaiCastleMap;
	if (ladderTransit || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z))
		return {FrontPlace::Transit};
	const bool high=feet.y>kWallWalkY-.45f;
	const bool court=perimeter ? IsekaiHighridgeCourtyard::Inside(feet) :
		mistbank ? IsekaiMistbankDistrict::Inside(feet) : InsideCourtGuardLine(feet);
	if (grounded) {
		if (const unsigned stair=GroundedCourtTread(feet)) return {FrontPlace::Transit,stair};
		const auto onDeck=perimeter ? OnSharedSouthUpperDeck(feet,breached) || perimeter->OnExtendedDeck(feet) :
			OnCourtStairUpperDeck(feet,breached);
		if (onDeck) return {FrontPlace::Wall};
		if (perimeter && IsekaiHighridgePerimeter::GroundedSideTread(feet)) return {FrontPlace::Transit};
		if (mistbank) {
			if (IsekaiMistbankRampart::OnStair(feet)) return {FrontPlace::Transit};
			if (IsekaiMistbankRampart::OnDeck(feet)) return {FrontPlace::Wall};
		}
		if (perimeter && court)
			return {IsekaiHighridgeCourtyard::OnFloor(feet) ? FrontPlace::Court : FrontPlace::Transit};
		if (mistbank && court)
			return {IsekaiMistbankDistrict::OnFloor(feet) ? FrontPlace::Court : FrontPlace::Transit};
		// High terrain beyond the fortress is still outside. Within the
		// envelope, a roof, parapet or removed deck does not authorize a
		// floor transfer. Keep the live actor in the unresolved bucket.
		if (high && feet.x>=kCurtainSolids[3].lower.x && feet.x<=kCurtainSolids[4].upper.x &&
			feet.z>=kFrontOuterZ && feet.z<=kCurtainSolids[5].upper.z) return {FrontPlace::Transit};
	} else if (high || court) return {FrontPlace::Transit};
	if (court) return {FrontPlace::Court};
	return {FrontPlace::Outside};
}

inline void AccumulateFrontPresence(FrontPopulation& front,Side side,FrontPresence standing,bool canLeadAssault) {
	const bool attacking=side==Side::Attackers;
	++(attacking ? front.attackers : front.defenders);
	switch (standing.place) {
	case FrontPlace::Outside:
		++(attacking ? front.outsideAttackers : front.outsideDefenders);
		if (attacking && canLeadAssault) ++front.outsideAutonomousAssault;
		break;
	case FrontPlace::Court: ++(attacking ? front.courtAttackers : front.courtDefenders); break;
	case FrontPlace::Wall: ++(attacking ? front.wallAttackers : front.wallDefenders); break;
	case FrontPlace::Transit:
		++(attacking ? front.transitingAttackers : front.transitingDefenders);
		if (standing.stair>=1 && standing.stair<=2)
			++(attacking ? front.attackStair : front.defenseStair)[standing.stair-1];
		break;
	}
}

// Do not start a general new floor shift while there is an unconfirmed
// opponent in transit. If all remaining defenders are on grounded known
// treads, there is an actual target route instead of an empty floor.
inline constexpr unsigned OnlyDefenderTreadTarget(const FrontPopulation& front,float feetX) {
	const auto west=front.defenseStair[0],east=front.defenseStair[1];
	if (!front.defenders || west+east!=front.defenders || front.transitingDefenders!=front.defenders) return 0;
	return west && east ? IsekaiCastleMap::StairForDeckX(feetX,false) : west ? 1u : 2u;
}

inline bool IsCourtAscentWallTarget(IsekaiCastleMap::Point feet,bool grounded,bool breached,
	const IsekaiHighridgePerimeter::Course* perimeter=nullptr) {
	return ReadFrontPresence(feet,grounded,false,breached,perimeter).place==FrontPlace::Wall;
}

inline unsigned SelectCourtAttackAscent(IsekaiCastleMap::Point feet,bool grounded,bool breached,
	const FrontPopulation& front,const std::optional<IsekaiCastleMap::Point>& groundedWallTarget,
	const std::array<unsigned,2>& groundedSplitTargets,const IsekaiHighridgePerimeter::Course* perimeter=nullptr) {
	using namespace IsekaiCastleMap;
	if (!front.defenders || front.courtDefenders || !OnCourtyardResponseFloor(feet,grounded)) return 0;
	if (const auto tread=OnlyDefenderTreadTarget(front,feet.x)) return tread;
	if (!front.wallDefenders || !groundedWallTarget || !IsCourtAscentWallTarget(*groundedWallTarget,true,breached,perimeter))
		return 0;
	const auto split=breached ? ChooseSplitFrontFromCourt(feet.x,groundedSplitTargets) : 0;
	return split ? split : StairForDeckX(groundedWallTarget->x,breached);
}

// Existing 3.5 m wide courtyard stairs have three authored centrelines.
// Leave the original -1 downflow alone. Count real committed live orders, not
// everyone in the courtyard, and never reshuffle an actor already climbing.
struct CourtAscentQueue {
	std::array<std::array<unsigned,2>,2> load{}; // [stair][centre, right]
	std::array<unsigned,2> descending{};
	unsigned ForStair(unsigned lane) const { return load[lane-1][0]+load[lane-1][1]; }
	void Observe(const IsekaiCastleMap::CourtStairOrder& order,bool attacker=true) {
		if (order.lane<1 || order.lane>2) return;
		if (!order.ascend) ++descending[order.lane-1];
		else if (attacker) ++load[order.lane-1][order.line==0 ? 0u : 1u];
	}
};

inline IsekaiCastleMap::CourtStairOrder PlanCourtAttackAscent(IsekaiCastleMap::Point feet,bool grounded,bool breached,
	const FrontPopulation& front,const std::optional<IsekaiCastleMap::Point>& groundedWallTarget,
	const std::array<unsigned,2>& groundedSplitTargets,const CourtAscentQueue& queue,
	const IsekaiHighridgePerimeter::Course* perimeter=nullptr) {
	using namespace IsekaiCastleMap;
	const auto primary=SelectCourtAttackAscent(feet,grounded,breached,front,groundedWallTarget,groundedSplitTargets,perimeter);
	if (!primary) return {};
	auto lane=primary;
	const bool bothConfirmed=OnlyDefenderTreadTarget(front,feet.x) ? front.defenseStair[0] && front.defenseStair[1] :
		groundedSplitTargets[0] && groundedSplitTargets[1];
	if (bothConfirmed) {
		const auto cost=[&](unsigned candidate) {
			return std::fabs(feet.x-StairAxisX(candidate)) + 1.65f*static_cast<float>(queue.ForStair(candidate));
		};
		const unsigned other=3-primary;
		if (cost(other)+1.20f<cost(primary)) lane=other;
	}
	auto order=DirectedCourtStair(lane,true);
	const auto& lines=queue.load[lane-1];
	if (!queue.descending[lane-1] && lines[1]>=3u && lines[0]+1u<lines[1]) order.line=0;
	return order;
}

inline bool RecallCourtAttackAscent(const IsekaiCastleMap::CourtStairOrder& order,IsekaiCastleMap::Point feet,
	bool grounded,bool enemyLandedInCourt) {
	using namespace IsekaiCastleMap;
	return RecallCourtWallResponse(feet,grounded,
		order.lane && order.ascend && order.phase==CourtStairPhase::Approach,enemyLandedInCourt);
}

inline unsigned FrontWallThreatWing(IsekaiCastleMap::Point feet,FrontPresence standing,bool breached) {
	using namespace IsekaiCastleMap;
	if (standing.place!=FrontPlace::Wall || feet.z<kFrontOuterZ || feet.z>kCourtStairFront ||
		OnSideOrRearCurtain(feet)) return 0;
	return StairForDeckX(feet.x,breached);
}

inline bool RecallWallDefenseDescent(const IsekaiCastleMap::CourtStairOrder& order,IsekaiCastleMap::Point feet,
	FrontPresence standing,bool breached,const std::array<bool,2>& enemyOnFront) {
	using namespace IsekaiCastleMap;
	if ((order.lane!=1 && order.lane!=2) || order.ascend || order.phase!=CourtStairPhase::Approach || feet.z>kFrontInnerZ)
		return false;
	const auto wing=FrontWallThreatWing(feet,standing,breached);
	return wing && enemyOnFront[wing-1];
}

// A front guard's old spawn position is not a signed route across missing
// deck. When divided, return to local duties rather than reissuing that move.
inline bool CanReturnToFrontWallPost(IsekaiCastleMap::Point feet,IsekaiCastleMap::Point post,bool breached) {
	using namespace IsekaiCastleMap;
	if (!breached || feet.z>kFrontInnerZ || post.z>kFrontInnerZ) return true;
	return OnCourtStairUpperDeck(post,true) && StairForDeckX(feet.x,true)==StairForDeckX(post.x,true);
}

inline constexpr unsigned DescendToTreadTarget(float feetX,unsigned target,bool breachOpen) {
	if (target!=1 && target!=2) return 0;
	return breachOpen ? IsekaiCastleMap::StairForDeckX(feetX,true) : target;
}

} // namespace IsekaiCastleBattle
