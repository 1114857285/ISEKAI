#pragma once

#include "IsekaiCastleDeckContact.h"
#include "IsekaiCastleLadder.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiCastleWingDefense.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <limits>

namespace IsekaiCastleMap {

struct LadderDeckExit { std::size_t wing,channel; Point signedLanding; };
enum class DeckExitPhase { Invalid, AwaitSupport, SpreadSideways, JoinWallWalk, Clear };
struct DeckExitStep { DeckExitPhase phase=DeckExitPhase::Invalid; Point goal{}; };

inline constexpr float kDeckExitSideMeters=1.08f, kDeckExitTurnMeters=.84f;
inline constexpr float kDeckExitJoinTolerance=.22f;
static_assert(kDeckExitTurnMeters>2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+.035f);

// A combat-interrupted ascent never becomes a successful traversal. A body
// that actually lands on the outer edge can nevertheless walk inward, after
// the host validates these probes against the original upper support owner.
struct LadderLipWalk { Point supportProbe, goal; };
inline bool CanSeedLadderLipWalk(Point observed,Point crest,Point landing) {
	return std::isfinite(observed.x) && std::isfinite(observed.y) && std::isfinite(observed.z) &&
		std::fabs(observed.x-landing.x)<=.30f && std::fabs(observed.y-landing.y)<=.28f &&
		observed.z>=crest.z-.14f && observed.z<=landing.z+.18f;
}
inline std::optional<LadderLipWalk> PlanLadderLipWalk(const LadderDeckExit& exit,Point feet,float radius) {
	constexpr float wallEdgeInset=.008f, bodyEdgeSafety=.02f;
	if (exit.wing>=kClimbingRoutes.size() || exit.channel>=2 ||
		!InWingBattleStrip(exit.signedLanding,static_cast<unsigned>(exit.wing)) ||
		!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) ||
		!std::isfinite(radius) || radius<=bodyEdgeSafety || radius>.55f ||
		std::fabs(feet.x-exit.signedLanding.x)>.31f || std::fabs(feet.y-exit.signedLanding.y)>.052f ||
		feet.z>exit.signedLanding.z+.18f) return {};
	const Point probe{feet.x,feet.y,(std::max)(feet.z,kFrontOuterZ+wallEdgeInset)};
	if (probe.z-feet.z>radius-bodyEdgeSafety) return {};
	// Leave more than the normal final-alignment stopping error inside
	// the strip, otherwise the motor could stop before releasing the order.
	const Point goal{feet.x,feet.y,(std::max)(feet.z,kFrontOuterZ+kWingGuardMargin+.14f)};
	if (!InWingBattleStrip(goal,static_cast<unsigned>(exit.wing))) return {};
	return LadderLipWalk{probe,goal};
}

inline DeckExitStep PlanLadderDeckExit(const LadderDeckExit& exit,Point feet,bool grounded) {
	if (exit.wing>=kClimbingRoutes.size() || exit.channel>=2 || !std::isfinite(feet.x) || !std::isfinite(feet.z) ||
		!std::isfinite(exit.signedLanding.x) || !std::isfinite(exit.signedLanding.z) ||
		!InWingBattleStrip(exit.signedLanding,static_cast<unsigned>(exit.wing)) ||
		!InWingBattleStrip(feet,static_cast<unsigned>(exit.wing)) ||
		std::fabs(feet.y-exit.signedLanding.y)>.18f) return {};
	const auto center=kClimbingRoutes[exit.wing].clearExit;
	const float sign=exit.channel==0 ? -1.f : 1.f;
	// A knock across the other mouth is not permission to cross it back.
	if (!(sign*(exit.signedLanding.x-center.x)>.40f) || !(sign*(feet.x-center.x)>.22f)) return {};
	if (!grounded) return {DeckExitPhase::AwaitSupport,{}};
	if (sign*(feet.x-exit.signedLanding.x)<kDeckExitTurnMeters) {
		const Point side{exit.signedLanding.x+sign*kDeckExitSideMeters,feet.y,feet.z};
		return InWingBattleStrip(side,static_cast<unsigned>(exit.wing)) ? DeckExitStep{DeckExitPhase::SpreadSideways,side} : DeckExitStep{};
	}
	if (feet.z<=kStairDeckCrossZ+kDeckExitJoinTolerance) return {DeckExitPhase::Clear,{}};
	// Turn along the already-cleared flank. Never traverse back down the
	// adjacent arrival line just to reach the conventional stair centre.
	return {DeckExitPhase::JoinWallWalk,{feet.x,feet.y,kStairDeckCrossZ}};
}

inline float LadderDeckExitThreatSq(Point feet,Point opponent,float attackRange) {
	constexpr float rejected=(std::numeric_limits<float>::infinity)();
	if (!std::isfinite(attackRange) || !(attackRange>0.f) || !SameWingCombatContact(feet,opponent)) return rejected;
	const float localReach=(std::min)(attackRange,1.85f); // Ranged units do not stop for distant targets at the mouth.
	const float dx=feet.x-opponent.x,dz=feet.z-opponent.z;
	const float sq=dx*dx+dz*dz;
	return sq<=localReach*localReach ? sq : rejected;
}

struct DeckExitCapsule { float radius=0.f,height=0.f; };

inline constexpr IsekaiCastleLadder::ApproachAccess LadderFollowerAccess(
	IsekaiCastleLadder::ApproachAccess linkAccess,bool landedTeammateBlocksExit) {
	using Access=IsekaiCastleLadder::ApproachAccess;
	return linkAccess==Access::Entry && landedTeammateBlocksExit ? Access::Standby : linkAccess;
}

// This is a queue decision only. The host supplies a live body from this
// channel's completed ascent. A real rider ticket has already been released.
inline bool LandedTeammateBlocksLadderExit(const LadderDeckExit& exit,Point feet,bool grounded,
	DeckExitCapsule teammate,const IsekaiCastleLadder::Channel& channel,DeckExitCapsule rider,float skin) {
	if (!grounded || !std::isfinite(skin) || skin<0.f) return false;
	const auto phase=PlanLadderDeckExit(exit,feet,true).phase;
	if (phase!=DeckExitPhase::SpreadSideways && phase!=DeckExitPhase::JoinWallWalk) return false;
	const auto valid=[](DeckExitCapsule c) {
		return std::isfinite(c.radius) && c.radius>0.f && std::isfinite(c.height) && c.height>=2.f*c.radius;
	};
	if (!valid(teammate) || !valid(rider) || !IsekaiCastleLadder::detail::Finite(channel.crest) ||
		!IsekaiCastleLadder::detail::Finite(channel.upperLanding)) return false;
	const float radius=rider.radius+skin;
	const float height=(std::max)(rider.height,2.f*radius);
	const CharacterBodyContact::Point at{feet.x,feet.y,feet.z};
	const CharacterBodyContact::Body approach{{channel.crest.x,channel.crest.y,channel.crest.z},
		{channel.upperLanding.x,channel.upperLanding.y,channel.upperLanding.z},radius,height,1};
	return !IsekaiCastleBattle::LadderActorSegmentClear(approach,{at,at,teammate.radius,teammate.height,2});
}

// On the first outward leg, ordinary nearby contact is not enough to keep
// a landed NPC in the arrival lane. Detect an actual body along the chosen
// walk; once the actor spreads out, the ordinary close-contact rule returns.
inline bool BlocksLadderSideExit(const DeckExitStep& step,Point feet,DeckExitCapsule mover,
	Point opponent,DeckExitCapsule defender) {
	using CharacterBodyContact::Body;
	const auto valid=[](DeckExitCapsule c) {
		return std::isfinite(c.radius) && c.radius>0.f && std::isfinite(c.height) && c.height>=2.f*c.radius;
	};
	const auto finite=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (step.phase!=DeckExitPhase::SpreadSideways || !valid(mover) || !valid(defender) ||
		!finite(feet) || !finite(step.goal) || !finite(opponent)) return false;
	const float dx=step.goal.x-feet.x,dz=step.goal.z-feet.z;
	if (dx*dx+dz*dz<=1.e-8f) return false;
	const auto from=CharacterBodyContact::Point{feet.x,feet.y,feet.z};
	const auto to=CharacterBodyContact::Point{step.goal.x,feet.y,step.goal.z};
	const auto at=CharacterBodyContact::Point{opponent.x,opponent.y,opponent.z};
	constexpr float skin=.035f;
	const float buffered=mover.radius+skin;
	const float height=(std::max)(mover.height,2.f*buffered);
	const Body fixed{at,at,defender.radius,defender.height,2};
	// A moving start already overlapping a blocker on the forward side may
	// end past it with lower depth; a long intention is not an escape segment.
	if (dx*(at.x-from.x)+dz*(at.z-from.z)>0.f &&
		CharacterBodyContact::Depth({from,from,buffered,height,1},fixed)>.001f) return true;
	return !IsekaiCastleBattle::LadderActorSegmentClear({from,to,buffered,height,1},fixed);
}

} // namespace IsekaiCastleMap
