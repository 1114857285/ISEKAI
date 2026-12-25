#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "IsekaiCastleFrontPresence.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleMap {
inline constexpr float kWallArcherDrawDistance = 2.05f;
inline constexpr float kWallArcherDrawDistanceSq = kWallArcherDrawDistance*kWallArcherDrawDistance;
inline constexpr float kWallArcherKeepDistance = 2.85f;
inline constexpr float kWallArcherMaxFootGap = .40f;
inline constexpr float kWallArcherClearTime = .80f;
inline constexpr float kWallArcherSwapTime = .24f;
inline constexpr float kWallArcherSwordRange = 1.55f;
inline constexpr float kWallArcherApproachSpeed = .80f;

inline constexpr float DefenderBowContactPreference(IsekaiSiegeTestMaps::Map map,
	IsekaiCastleBattle::FrontPlace place,bool holdingBow) {
	using IsekaiCastleBattle::FrontPlace;
	using IsekaiSiegeTestMaps::Map;
	// The city guard can defend from the street/room floor as well as from the wall.
	// Do not let the wider ranged contact cache hide a real threat on either surface.
	const bool urgentSurface=map==Map::Castle ||
		(map==Map::City && (place==FrontPlace::Wall || place==FrontPlace::Court));
	return holdingBow && urgentSurface ? kWallArcherDrawDistanceSq : (std::numeric_limits<float>::infinity)();
}

inline constexpr bool AssaultBowCanDefend(IsekaiCastleBattle::FrontPlace place, bool grounded,
	bool routeOwnsMovement) {
	return grounded && !routeOwnsMovement && place!=IsekaiCastleBattle::FrontPlace::Transit;
}

inline constexpr bool AssaultBowSharesDefenseSurface(IsekaiCastleBattle::FrontPlace self,
	IsekaiCastleBattle::FrontPlace other,bool connectedDeck) {
	using IsekaiCastleBattle::FrontPlace;
	return self==other && (self==FrontPlace::Outside || self==FrontPlace::Court ||
		(self==FrontPlace::Wall && connectedDeck));
}

inline float WallArcherThreatScore(bool sameCombatSurface, float footGap, float distanceSq) {
	if (!sameCombatSurface || !std::isfinite(footGap) || std::fabs(footGap)>kWallArcherMaxFootGap ||
		!(distanceSq>=0.f && distanceSq<=kWallArcherKeepDistance*kWallArcherKeepDistance))
		return (std::numeric_limits<float>::infinity)();
	return distanceSq;
}

inline float AssaultBowThreatScore(bool swordDrawn, bool sameCombatSurface,float footGap,float distanceSq) {
	// The wider retention band applies only after drawing. Otherwise a retained
	// target in that band can hide one that just stepped into drawing range.
	if (!swordDrawn && distanceSq>kWallArcherDrawDistanceSq)
		return (std::numeric_limits<float>::infinity)();
	return WallArcherThreatScore(sameCombatSurface,footGap,distanceSq);
}

enum class WallArcherSwap { None, DrawSword, ReadyBow };
struct WallArcherReadyCue {
	WallArcherSwap kind=WallArcherSwap::None;
	double began=0.;
	std::optional<float> Progress(double now) const {
		const auto t=now-began;
		if (kind==WallArcherSwap::None || !(t>=0. && t<kWallArcherSwapTime)) return {};
		return static_cast<float>(t/kWallArcherSwapTime);
	}
};
struct WallArcherSidearmDecision {
	float clearTime=0.f;
	bool sword=false;
	WallArcherSwap Advance(bool canDefendHere, float threatSq, bool free, float dt) {
		if (!(std::isfinite(dt) && dt>0.f)) return WallArcherSwap::None;
		const bool threatened=canDefendHere && threatSq>=0.f && threatSq<=kWallArcherKeepDistance*kWallArcherKeepDistance;
		if (!sword) {
			if (free && threatened && threatSq<=kWallArcherDrawDistanceSq) {
				sword=true;
				return WallArcherSwap::DrawSword;
			}
			return WallArcherSwap::None;
		}
		clearTime=threatened ? 0.f : (std::min)(kWallArcherClearTime,clearTime+dt);
		if (free && (!canDefendHere || clearTime>=kWallArcherClearTime)) {
			*this={};
			return WallArcherSwap::ReadyBow;
		}
		return WallArcherSwap::None;
	}
};
}
