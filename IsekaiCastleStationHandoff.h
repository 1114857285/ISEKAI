#pragma once

#include "IsekaiSiegeTestMapId.h"

#include <algorithm>
#include <cmath>

namespace IsekaiCastleBattle {

// Call only once per fixed step, when this crew could otherwise start a new
// action. Standing nearby gives the human a moment, not ownership of the
// loaded device. Only an accepted start (or a new station) reopens the offer.
class ManualStationOffer {
public:
	static constexpr float kWindowSeconds=1.10f;
	// Presence is observed during loading/recovery as well, when the
	// ordinary ready-only arbitration has no reason to run.
	void ObservePresence(bool playerAtPost) { if (!playerAtPost) remaining_=0.f; }

	bool DeferReadyCrew(bool playerAtPost,float dt) {
		ObservePresence(playerAtPost);
		if (!playerAtPost) return false;
		if (!std::isfinite(dt) || dt<=0.f) return false;
		if (!offered_) {
			offered_=true;
			remaining_=kWindowSeconds;
		}
		remaining_=(std::max)(0.f,remaining_-(std::min)(.10f,dt));
		return remaining_>.0001f;
	}

	void OnAcceptedStart() { *this={}; }

private:
	bool offered_=false;
	float remaining_=0.f;
};

// Each ladder stages once per visit. A player seeing the interaction can
// give the order, but standing nearby is not a permanent claim. Publication
// still revalidates the physical device, both operators and native support.
class LadderLaunchOrder {
public:
	enum class Source { None, Player, Crew };
	Source IssuedBy() const { return source_; }
	bool Issued() const { return source_!=Source::None; }
	bool RequestPlayer(bool selectedDeviceStillReady) {
		if (Issued() || !selectedDeviceStillReady) return false;
		source_=Source::Player;
		return true;
	}
	bool TryCrew(bool crewCanStart,bool playerCanOrder,float dt) {
		if (Issued() || !std::isfinite(dt) || dt<=0.f) return false;
		if (!crewCanStart) { offer_.ObservePresence(playerCanOrder); return false; }
		if (offer_.DeferReadyCrew(playerCanOrder,dt)) return false;
		source_=Source::Crew;
		return true;
	}
private:
	ManualStationOffer offer_{};
	Source source_=Source::None;
};

struct StationOperatorFooting {
	bool hit=false,ground=false,stationFloor=false;
	float actorY=0.f,surfaceY=0.f,normalY=0.f;
};
inline bool CanUseStationFooting(StationOperatorFooting f) {
	return f.hit && f.ground && f.stationFloor && std::isfinite(f.actorY) && std::isfinite(f.surfaceY) &&
		std::isfinite(f.normalY) && std::fabs(f.actorY-f.surfaceY)<=.075f && f.normalY>=.78f && f.normalY<=1.001f;
}

enum class StationOperatorAccess { Ready, NotReady, WrongFooting };

constexpr bool RequiresNativeStationFloor(IsekaiSiegeTestMaps::Map map) {
	using IsekaiSiegeTestMaps::Map;
	return map==Map::Castle || map==Map::City;
}

// Players and crews share the registered operating surface. The native read
// stays lazy: moving actors and maps without that contract cannot spend a ray.
template<class ReadFooting>
StationOperatorAccess CheckStationOperatorAccess(IsekaiSiegeTestMaps::Map map,bool bodyReady,ReadFooting readFooting) {
	if (!bodyReady || !IsekaiSiegeTestMaps::IsKnown(map)) return StationOperatorAccess::NotReady;
	if (RequiresNativeStationFloor(map) && !readFooting()) return StationOperatorAccess::WrongFooting;
	return StationOperatorAccess::Ready;
}

inline bool CanContinueStationCharge(StationOperatorAccess access,bool byPlayer,bool aimStillValid,float startHealth,float health) {
	return access==StationOperatorAccess::Ready && std::isfinite(startHealth) && std::isfinite(health) && health>=startHealth &&
		(byPlayer || aimStillValid);
}

// No native projectile handle means no release, regardless of an aim plan
// or the animation reaching the end of its windup.
struct ShotCompletion {
	bool spendRound=false, fullRecovery=false, playerInterrupted=false;
};
constexpr ShotCompletion ResolveShotCompletion(bool nativeShotReleased,bool byPlayer) {
	return {nativeShotReleased,nativeShotReleased,byPlayer && !nativeShotReleased};
}
}
