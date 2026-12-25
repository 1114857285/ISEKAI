#pragma once

#include "IsekaiCastleLadderApproach.h"

#include <optional>

namespace IsekaiCastleMap {

// These strips are a subset of each existing continuous wall + wing deck.
// Keep a body clearance margin from the end and side edges. No new support
// surfaces or invisible blockers are created.
inline constexpr float kWingGuardMargin=.42f, kWingSentryZ=3.35f;
inline constexpr float kWingEngagementMeters=3.65f;

inline bool InWingBattleStrip(Point p,unsigned wing) {
	if (wing >= kClimbingRoutes.size() || !std::isfinite(p.y) ||
		std::fabs(p.y-kWallWalkY)>.28f) return false;
	const auto& landing=kCurtainSolids[6+wing];
	return p.x>=landing.lower.x+kWingGuardMargin && p.x<=landing.upper.x-kWingGuardMargin &&
		p.z>=kFrontOuterZ+kWingGuardMargin && p.z<=landing.upper.z-kWingGuardMargin;
}

inline std::optional<unsigned> WingSentryAssignment(const Slot& slot) {
	using namespace IsekaiCastleBattle;
	if (slot.side!=Side::Defenders || slot.role!=Role::WallGuard || slot.player ||
		(slot.formationIndex!=2 && slot.formationIndex!=5)) return std::nullopt;
	if (slot.zone==Zone::West) return 0u;
	if (slot.zone==Zone::East) return 1u;
	return std::nullopt;
}

inline Point WingSentryPost(const Slot& slot) {
	const auto home=SpawnFeet(slot);
	return {home.x,home.y,kWingSentryZ};
}

inline bool ThreatAtLadderFoot(Point feet,unsigned wing) {
	if (wing>=kClimbingRoutes.size()) return false;
	const auto& route=kClimbingRoutes[wing];
	const auto lower=route.foot.z-kLadderLowerLandingSetback;
	return std::fabs(feet.y-route.foot.y)<.80f && std::fabs(feet.x-route.foot.x)<4.5f &&
		feet.z>=lower-5.6f && feet.z<=route.foot.z+.65f;
}

inline bool SameWingCombatContact(Point a,Point b) {
	const auto wing=a.x<0.f ? 0u : 1u;
	if (!InWingBattleStrip(a,wing) || !InWingBattleStrip(b,wing) || std::fabs(a.y-b.y)>.55f) return false;
	const float dx=a.x-b.x,dz=a.z-b.z;
	return dx*dx+dz*dz<=kWingEngagementMeters*kWingEngagementMeters;
}

} // namespace IsekaiCastleMap
