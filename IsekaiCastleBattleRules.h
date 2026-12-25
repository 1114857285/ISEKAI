#pragma once

#include "IsekaiSiegeRound.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

// Authored castle battle roster and round rules. The host owns real spawn,
// deployment, health/equipment, movement, and battle presentation.
namespace IsekaiCastleBattle {

using Side = IsekaiSiege::Side;
using EntityRef = IsekaiSiege::EntityRef;
enum class Zone : std::uint8_t { Gate, West, East, Courtyard };
enum class Role : std::uint8_t { Assault, Archer, EngineCrew, WallGuard, Reserve };
enum class Formation : std::uint8_t { AdvanceLine, CoverLine, EngineDetail, WallWalk, WallGuard, CourtReserve };

inline constexpr std::size_t kAttackerCount = 144;
inline constexpr std::size_t kDefenderCount = 96;
inline constexpr std::size_t kRosterSize = kAttackerCount + kDefenderCount;
inline constexpr float kMeleeFootDeltaMeters = .95f;
inline constexpr std::array<Zone, 3> kApproachZones{ Zone::Gate, Zone::West, Zone::East };
inline constexpr unsigned kRamCrewSlot=1, kArcCrewSlot=3;
inline constexpr std::array<std::array<unsigned,2>,2> kLadderCrewSlots{{{{1u,3u}},{{0u,2u}}}};

// The player keeps the same entity, but never the same move/action visit.
// Reserve room for both boundaries; restoring campaign vitals must not rewind
// this simulation-local revision and reconnect an old controller or action.
inline constexpr std::uint64_t NextTravelRevision(std::uint64_t revision) {
	return revision < (std::numeric_limits<std::uint64_t>::max)() ? revision+1 : revision;
}
inline constexpr bool CanBeginTravel(std::uint64_t revision) {
	return revision <= (std::numeric_limits<std::uint64_t>::max)()-2;
}
inline constexpr std::uint64_t ReturnTravelRevision(std::uint64_t campaignBefore, std::uint64_t current) {
	const auto entry=NextTravelRevision(campaignBefore);
	return NextTravelRevision(current > entry ? current : entry);
}

inline constexpr bool IsArenaReturnNode(std::uint32_t savedId, std::uint32_t currentArenaId,
	bool isArena, bool withinEntrance) {
	return savedId && savedId==currentArenaId && isArena && withinEntrance;
}

enum class EntryRoute : std::uint8_t { None, ArenaMenu, RecapRematch };

inline constexpr bool HasEntrySource(EntryRoute route, EntityRef requested) {
	return route==EntryRoute::ArenaMenu ? requested.Valid() :
		route==EntryRoute::RecapRematch && requested==EntityRef{};
}

// First entry must carry the visible live marker. Only a recap confirming a
// rematch can resolve a new marker using its separately validated stable node.
inline constexpr bool IsCurrentArenaProjection(EntryRoute route, EntityRef requested,
	EntityRef current, bool currentAlive) {
	return HasEntrySource(route,requested) && current.Valid() && currentAlive &&
		(route==EntryRoute::RecapRematch || requested==current);
}

enum class ArenaProjectionBinding : std::uint8_t { Reject, WaitForReturn, Proceed };
inline constexpr double kRematchProjectionWaitSeconds=1.0;

// Call only after validating the live player/world, stable arena node and
// host. Waiting is exclusive to a confirmed recap; it grants no admission.
inline constexpr ArenaProjectionBinding DecideArenaProjectionBinding(EntryRoute route, EntityRef requested,
	EntityRef current, bool currentAlive, double secondsQueued) {
	if (!HasEntrySource(route,requested)) return ArenaProjectionBinding::Reject;
	if (route==EntryRoute::RecapRematch && !(secondsQueued>=0. && secondsQueued<kRematchProjectionWaitSeconds))
		return ArenaProjectionBinding::Reject;
	if (IsCurrentArenaProjection(route,requested,current,currentAlive)) return ArenaProjectionBinding::Proceed;
	return route==EntryRoute::RecapRematch ? ArenaProjectionBinding::WaitForReturn : ArenaProjectionBinding::Reject;
}

inline constexpr bool MatchesEntryPlayer(EntityRef requested, EntityRef current,
	std::uint64_t requestedWorld, std::uint64_t currentWorld) {
	return requested.Valid() && requested==current && requestedWorld==currentWorld;
}

inline constexpr bool OwnsBattleTransitionInput(EntryRoute pending, bool staged, bool settlement, bool otherPanel) {
	// Both accepted entry paths stage the battle behind a still-visible arena.
	// The arena closing is not permission for its toolbar to receive another click.
	return pending!=EntryRoute::None || settlement || (staged && !otherPanel);
}

template<class Actions>
Actions ReturnCampaignActions(const Actions& saved) {
	Actions idle{}; // No active/queued attacks or one-shot inputs cross the map boundary.
	idle.equippedWeaponSlot=saved.equippedWeaponSlot;
	idle.combatArtSlots=saved.combatArtSlots;
	idle.combatArtCooldownRemaining=saved.combatArtCooldownRemaining;
	idle.rangedCooldownRemaining=saved.rangedCooldownRemaining;
	idle.actionSerial=saved.actionSerial;
	return idle;
}

struct Slot {
	Side side = Side::Attackers;
	Role role = Role::Assault;
	Zone zone = Zone::Gate;
	Formation formation = Formation::AdvanceLine;
	std::uint16_t formationIndex = 0; // Index within (side, zone, formation).
	std::uint16_t sideIndex = 0;
	bool player = false;             // Reuse the real player; do not spawn an NPC in this slot.
};
using Roster = std::array<Slot, kRosterSize>;

constexpr bool IsSide(Side side) { return side == Side::Attackers || side == Side::Defenders; }

constexpr Roster BuildRoster(Side playerSide) {
	Roster slots{};
	std::size_t at = 0;
	const auto append = [&](Side side, Zone zone, Role role, Formation formation, std::uint16_t count, bool playerGroup = false) {
		for (std::uint16_t i = 0; i < count; ++i) {
			slots[at] = { side, role, zone, formation, i,
				static_cast<std::uint16_t>(at - (side == Side::Attackers ? 0 : kAttackerCount)),
				playerGroup && side == playerSide && i == 0 };
			++at;
		}
	};
	for (Zone zone : kApproachZones) {
		append(Side::Attackers, zone, Role::Assault, Formation::AdvanceLine, 36, zone == Zone::Gate);
		append(Side::Attackers, zone, Role::Archer, Formation::CoverLine, 8);
		append(Side::Attackers, zone, Role::EngineCrew, Formation::EngineDetail, 4);
	}
	for (Zone zone : kApproachZones) {
		append(Side::Defenders, zone, Role::Archer, Formation::WallWalk, 12);
		append(Side::Defenders, zone, Role::WallGuard, Formation::WallGuard, 8);
		append(Side::Defenders, zone, Role::EngineCrew, Formation::EngineDetail, 4);
	}
	append(Side::Defenders, Zone::Courtyard, Role::Reserve, Formation::CourtReserve, 24, true);
	return slots;
}

enum class RosterPreset : std::uint8_t { Standard, DefenderTrial };
inline constexpr std::size_t kDefenderTrialAttackerCount=20;

// Keep native slot identities, including every required equipment seat. Empty
// slots are never spawned, counted as casualties, or given a replacement.
constexpr bool IsRosterSlotSelected(const Slot& slot,RosterPreset preset) {
	if (preset==RosterPreset::Standard || slot.side==Side::Defenders) return true;
	if (slot.role==Role::Assault) return slot.formationIndex<(slot.zone==Zone::Gate ? 4u : 3u);
	if (slot.role==Role::Archer) return slot.formationIndex<(slot.zone==Zone::Gate ? 2u : 1u);
	if (slot.role!=Role::EngineCrew) return false;
	if (slot.zone==Zone::Gate) return slot.formationIndex==kRamCrewSlot || slot.formationIndex==kArcCrewSlot;
	const auto seats=kLadderCrewSlots[slot.zone==Zone::West ? 0u : 1u];
	return slot.formationIndex==seats[0] || slot.formationIndex==seats[1];
}

constexpr std::size_t RosterAttackerCount(RosterPreset preset) {
	return preset==RosterPreset::DefenderTrial ? kDefenderTrialAttackerCount : kAttackerCount;
}

// Presence::Dead must come from authoritative death for this exact entity,
// not invisibility, a disabled AI, "not found", or an objective trigger.
enum class Presence : std::uint8_t { Missing, Undeployed, Alive, Dead, BelowBattlefield };

// Reuse the ordinary player's existing safety boundary. Going below it is
// a lost battlefield observation, never evidence of a combat death.
inline constexpr float kBattlefieldSafetyFloorY=-12.f;
inline constexpr bool BelowBattlefieldFloor(float feetY) { return feetY<kBattlefieldSafetyFloorY; }
inline constexpr Presence LivingRosterPresence(float feetY,bool player) {
	return !player && BelowBattlefieldFloor(feetY) ? Presence::BelowBattlefield : Presence::Alive;
}
struct MemberObservation {
	EntityRef member{};
	Presence presence = Presence::Missing;
};

struct RosterFrame {
	std::uint64_t step = 0;
	std::array<MemberObservation, kRosterSize> members{};
};

// Recap fixture input only. Keep exact admitted identities and leave the ECS,
// hit results, deployment and world untouched. The ordinary Round still
// decides the outcome and rejects integrity failures or stale samples.
inline bool InjectDefenderRecapTrial(RosterFrame& frame,RosterPreset preset) {
	if (preset!=RosterPreset::DefenderTrial || !frame.step) return false;
	std::size_t active=0;
	for (std::size_t i=0;i<kAttackerCount;++i) {
		const auto& member=frame.members[i];
		if (member.member.Valid() && (member.presence==Presence::Alive || member.presence==Presence::Dead)) ++active;
	}
	if (active!=kDefenderTrialAttackerCount) return false;
	for (std::size_t i=0;i<kAttackerCount;++i)
		if (frame.members[i].presence==Presence::Alive) frame.members[i].presence=Presence::Dead;
	return true;
}

enum class Outcome : std::uint8_t {
	Preparing, Fighting, AttackersWin, DefendersWin, Draw, AttackersWithdrew, DefendersWithdrew, IntegrityLost
};

struct SideCount {
	std::uint16_t initial = 0;
	std::uint16_t remaining = 0;
};

class Round {
public:
	bool Start(std::uint64_t roundId, Side playerSide, const RosterFrame& frame,RosterPreset preset=RosterPreset::Standard) {
		return state_ == Outcome::Preparing && Initialize(roundId, playerSide, frame,preset);
	}

	// Only a finished round can retry. Keep the old result if initial deployment fails;
	// a new round ID prevents stale observations from advancing the replacement.
	bool Retry(std::uint64_t roundId, Side playerSide, const RosterFrame& frame,RosterPreset preset=RosterPreset::Standard) {
		return Finished() && Initialize(roundId, playerSide, frame,preset);
	}

	bool Observe(std::uint64_t roundId, const RosterFrame& frame) {
		if (state_ != Outcome::Fighting || roundId != roundId_ || frame.step <= lastStep_) return false;
		auto death = dead_;
		SideCount attackers{attackers_.initial, 0};
		SideCount defenders{defenders_.initial, 0};
		for (std::size_t i = 0; i < kRosterSize; ++i) {
			const auto& sample = frame.members[i];
			if (!identities_[i].Valid()) {
				if (sample.member!=EntityRef{} || sample.presence!=Presence::Missing) return Invalidate(frame.step);
				continue;
			}
			// Once a real death was seen, the corpse may be culled. Never
			// accept a live replacement of either generation in the same slot.
			if (death[i]) {
				if ((sample.member.Valid() && sample.member != identities_[i]) ||
					(sample.presence != Presence::Dead && sample.presence != Presence::Missing && sample.presence != Presence::Undeployed) ||
					(sample.presence == Presence::Dead && sample.member != identities_[i])) return Invalidate(frame.step);
				continue;
			}
			if (sample.member==identities_[i] && sample.presence==Presence::BelowBattlefield) {
				belowBattlefield_=sample.member;
				return Invalidate(frame.step);
			}
			if (sample.member != identities_[i] || (sample.presence != Presence::Alive && sample.presence != Presence::Dead))
				return Invalidate(frame.step);
			death[i] = sample.presence == Presence::Dead;
			if (!death[i]) ++(i < kAttackerCount ? attackers : defenders).remaining;
		}
		dead_ = death;
		attackers_ = attackers;
		defenders_ = defenders;
		lastStep_ = frame.step;
		if (!attackers.remaining && !defenders.remaining) state_ = Outcome::Draw;
		else if (!defenders.remaining) state_ = Outcome::AttackersWin;
		else if (!attackers.remaining) state_ = Outcome::DefendersWin;
		if (Finished()) decisionStep_ = frame.step;
		return true;
	}

	bool Withdraw(std::uint64_t roundId, Side side) {
		if (state_ != Outcome::Fighting || roundId != roundId_ || !IsSide(side)) return false;
		state_ = side == Side::Attackers ? Outcome::AttackersWithdrew : Outcome::DefendersWithdrew;
		decisionStep_ = lastStep_;
		return true;
	}

	Outcome State() const { return state_; }
	bool Finished() const { return state_ != Outcome::Preparing && state_ != Outcome::Fighting; }
	Side PlayerSide() const { return playerSide_; }
	std::uint64_t RoundId() const { return roundId_; }
	std::uint64_t LastVerifiedStep() const { return lastStep_; }
	std::uint64_t DecisionStep() const { return decisionStep_; }
	EntityRef BelowBattlefieldMember() const { return belowBattlefield_; }
	SideCount Attackers() const { return attackers_; }
	SideCount Defenders() const { return defenders_; }

private:
	bool Initialize(std::uint64_t roundId, Side side, const RosterFrame& frame,RosterPreset preset) {
		if (roundId <= roundId_ || !IsSide(side) || (preset!=RosterPreset::Standard && preset!=RosterPreset::DefenderTrial)) return false;
		const auto slots=BuildRoster(side);
		std::size_t attackers=0,defenders=0;
		std::array<EntityRef, kRosterSize> identities{};
		for (std::size_t i = 0; i < kRosterSize; ++i) {
			const auto& sample = frame.members[i];
			if (!IsRosterSlotSelected(slots[i],preset)) {
				if (sample.member!=EntityRef{} || sample.presence!=Presence::Missing) return false;
				continue;
			}
			if (!sample.member.Valid() || sample.presence != Presence::Alive) return false;
			// The engine cannot publish two live generations for one entity ID.
			// Exact O(n²) scan is limited to the one-time roster admission.
			for (std::size_t j = 0; j < i; ++j)
				if (identities[j].id == sample.member.id) return false;
			identities[i] = sample.member;
			++(i<kAttackerCount ? attackers : defenders);
		}
		if (attackers!=RosterAttackerCount(preset) || defenders!=kDefenderCount) return false;
		identities_ = identities;
		dead_ = {};
		belowBattlefield_={};
		attackers_ = {static_cast<std::uint16_t>(attackers),static_cast<std::uint16_t>(attackers)};
		defenders_ = {static_cast<std::uint16_t>(defenders),static_cast<std::uint16_t>(defenders)};
		playerSide_ = side;
		roundId_ = roundId;
		lastStep_ = frame.step;
		decisionStep_ = 0;
		state_ = Outcome::Fighting;
		return true;
	}

	bool Invalidate(std::uint64_t step) {
		state_ = Outcome::IntegrityLost;
		decisionStep_ = step;
		return false;
	}

	std::array<EntityRef, kRosterSize> identities_{};
	std::array<bool, kRosterSize> dead_{};
	EntityRef belowBattlefield_{};
	Outcome state_ = Outcome::Preparing;
	Side playerSide_ = Side::Attackers;
	SideCount attackers_{};
	SideCount defenders_{};
	std::uint64_t roundId_ = 0;
	std::uint64_t lastStep_ = 0;
	std::uint64_t decisionStep_ = 0;
};

} // namespace IsekaiCastleBattle
