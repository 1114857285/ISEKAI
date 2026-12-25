#pragma once

#include "IsekaiCastleBattleRules.h"
#include "IsekaiSiegeTestMapId.h"

#include <optional>

namespace IsekaiCastleBattle {

struct RetiredVisitRoots {
	std::size_t checked=0, live=0;
	EntityRef firstLive{};
};

template<class Roots,class Identity,class IsAlive>
RetiredVisitRoots ObserveRetiredVisitRoots(const Roots& roots,Identity sharedPlayer,IsAlive&& isAlive) {
	RetiredVisitRoots out{};
	for (const auto root:roots) {
		const EntityRef identity{root.id,root.generation};
		if (!identity.Valid() || (root.id==sharedPlayer.id && root.generation==sharedPlayer.generation)) continue;
		++out.checked;
		if (!isAlive(root)) continue;
		if (!out.live) out.firstLive=identity;
		++out.live;
	}
	return out;
}

struct VisitReleaseReceipt {
	RetiredVisitRoots roster,geometry,fixtures,masonry,projectiles,combatProjectiles;
	RosterPreset preset=RosterPreset::Standard;
	bool sameWorld=false,scopeReleased=false,playerReturned=false,campaignPhysicsReady=false;

	constexpr bool ReleasedArena() const {
		return (preset==RosterPreset::Standard || preset==RosterPreset::DefenderTrial) &&
			sameWorld && scopeReleased && playerReturned &&
			roster.checked==RosterAttackerCount(preset)+kDefenderCount-1 &&
			geometry.checked && fixtures.checked && masonry.checked &&
			!roster.live && !geometry.live && !fixtures.live && !masonry.live && !projectiles.live &&
			!combatProjectiles.live;
	}
	constexpr bool AllowsRematch() const { return ReleasedArena() && campaignPhysicsReady; }
};

// Cancelling before the first arena physics frame can leave campaign physics
// resident throughout. Once the arena owns physics, return must replace it.
inline constexpr bool HasReturnedScenePhysics(bool destinationReady,bool arenaPhysicsWasActive,
	std::uint64_t previousGeneration,std::uint64_t currentGeneration) {
	return destinationReady && currentGeneration &&
		(!arenaPhysicsWasActive || (previousGeneration && previousGeneration!=currentGeneration));
}

inline constexpr bool IsVisitOwnedTransient(EntityRef owner,EntityRef participant,std::uint64_t serial,
	std::uint64_t baseline,std::uint64_t through) {
	return owner.Valid() && owner==participant && serial>baseline && serial<=through;
}

// A partial mount can fail before creating a single root. Verify only the
// roots it attempted rather than requiring a complete battle's roster.
struct VisitMountRollbackReceipt {
	RetiredVisitRoots roots;
	bool sameWorld=false,scopeReleased=false,preparationReleased=false,mapReleased=false,campaignRetained=false;
	constexpr bool AllowsRetry() const {
		return sameWorld && scopeReleased && preparationReleased && mapReleased && campaignRetained && !roots.live;
	}
};

inline constexpr bool MatchesReturnAnchor(float dx,float dy,float dz) {
	constexpr float metres=.01f;
	return dx*dx+dy*dy+dz*dz<metres*metres;
}

enum class VisitReentryState { Ready, AwaitingDestination, CleanupFailed };
enum class VisitReturnStatus { Returned, AwaitingDestination, Unverified };

// All modes share the same player and destination physics. A siege reserves
// that slot before staging any actors and retains it until a verified return.
enum class ArenaCommandHold { None, PreparingSiege, InSiege, Returning, CleanupUnverified };

constexpr ArenaCommandHold ReadArenaCommandHold(VisitReentryState reentry, bool currentVisit,
	EntryRoute pendingEntry, bool departed) {
	switch (reentry) {
	case VisitReentryState::CleanupFailed: return ArenaCommandHold::CleanupUnverified;
	case VisitReentryState::AwaitingDestination: return ArenaCommandHold::Returning;
	default: break;
	}
	if (!currentVisit) return ArenaCommandHold::None;
	if (departed) return ArenaCommandHold::InSiege;
	return pendingEntry!=EntryRoute::None ? ArenaCommandHold::PreparingSiege : ArenaCommandHold::None;
}

struct ConfirmedRematch {
	std::uint64_t world=0,visit=0;
	EntityRef player{};
	std::uint32_t arenaNode=0;
	Side side=Side::Attackers;
	IsekaiSiegeTestMaps::Map map=IsekaiSiegeTestMaps::Map::Original;

	constexpr bool Valid() const {
		return world && visit && player.Valid() && arenaNode && IsSide(side) &&
			IsekaiSiegeTestMaps::IsKnown(map);
	}
};

// Failure survives destruction of travel metadata, but not a new world.
// Only an independently clean arena can await its destination publication.
class VisitReentryInterlock {
public:
	constexpr void ObserveRelease(std::uint64_t world,std::uint64_t visit,bool verified) {
		if (!verified && world && visit) {
			world_=world; visit_=visit; state_=VisitReentryState::CleanupFailed;
			player_={}; previousPhysics_=0; replacedArenaPhysics_=false;
			rematch_={};
		}
	}
	constexpr VisitReturnStatus ObserveReturn(std::uint64_t world,std::uint64_t visit,const VisitReleaseReceipt& receipt,
		bool mapReleased,EntityRef player,bool arenaPhysicsWasActive,std::uint64_t previousPhysics) {
		if (!world || !visit) return VisitReturnStatus::Unverified;
		const auto state=State(world);
		if (state==VisitReentryState::CleanupFailed ||
			(state==VisitReentryState::AwaitingDestination && (visit_!=visit || !(player_==player))))
			return VisitReturnStatus::Unverified;
		if (!mapReleased || !player.Valid() || !receipt.ReleasedArena()) {
			ObserveRelease(world,visit,false);
			return VisitReturnStatus::Unverified;
		}
		if (state==VisitReentryState::AwaitingDestination) return VisitReturnStatus::AwaitingDestination;
		if (receipt.campaignPhysicsReady) return VisitReturnStatus::Returned;
		world_=world; visit_=visit; state_=VisitReentryState::AwaitingDestination;
		player_=player; previousPhysics_=previousPhysics; replacedArenaPhysics_=arenaPhysicsWasActive;
		rematch_={};
		return VisitReturnStatus::AwaitingDestination;
	}
	constexpr std::uint64_t AwaitedVisit(std::uint64_t world) const {
		return State(world)==VisitReentryState::AwaitingDestination ? visit_ : 0;
	}
	constexpr bool RememberRematch(ConfirmedRematch request) {
		if (!request.Valid() || AwaitedVisit(request.world)!=request.visit || !(player_==request.player) || rematch_.Valid())
			return false;
		rematch_=request;
		return true;
	}
	constexpr bool HasRematch(std::uint64_t world,EntityRef player) const {
		return AwaitedVisit(world) && player==player_ && rematch_.Valid();
	}
	constexpr std::optional<ConfirmedRematch> CancelRematch(std::uint64_t world,EntityRef player) {
		if (!HasRematch(world,player)) return std::nullopt;
		const auto request=rematch_;
		rematch_={};
		return request; // Cancel only the next entry, never the return in progress.
	}
	constexpr bool CompleteDestination(std::uint64_t world,std::uint64_t visit,EntityRef player,
		bool campaignReady,std::uint64_t currentPhysics,ConfirmedRematch* confirmed=nullptr) {
		if (confirmed) *confirmed={};
		if (!visit || AwaitedVisit(world)!=visit || !(player_==player) ||
			!HasReturnedScenePhysics(campaignReady,replacedArenaPhysics_,previousPhysics_,currentPhysics)) return false;
		if (confirmed) *confirmed=rematch_;
		*this={};
		return true;
	}
	constexpr VisitReentryState State(std::uint64_t world) const {
		return visit_ && world_==world ? state_ : VisitReentryState::Ready;
	}
	constexpr bool AllowsEntry(std::uint64_t world) const { return State(world)==VisitReentryState::Ready; }
private:
	std::uint64_t world_=0,visit_=0,previousPhysics_=0;
	EntityRef player_{};
	VisitReentryState state_=VisitReentryState::Ready;
	bool replacedArenaPhysics_=false;
	ConfirmedRematch rematch_{};
};

} // namespace IsekaiCastleBattle
