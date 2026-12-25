#pragma once

#include "IsekaiCastleApproach.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace IsekaiCastleBattle {

// Planning facts only. Never issue damage, count an actor dead or change a
// round result here. The role budgets remain the authored 144/96 roster.
struct FrontPopulation {
	unsigned attackers = 0, defenders = 0;
	unsigned outsideAttackers = 0, outsideAutonomousAssault = 0;
	unsigned courtAttackers = 0, wallAttackers = 0;
	unsigned courtDefenders = 0, wallDefenders = 0;
	unsigned transitingAttackers = 0, transitingDefenders = 0;
	unsigned outsideDefenders = 0;
	std::array<unsigned,2> attackStair{}, defenseStair{}; // Subsets of transiting, never extra survivors.
};

struct ClosingOrders {
	bool marchSupport = false;
	bool sendDeckToCourt = false;
	bool sendReserveOntoWall = false;
};

constexpr ClosingOrders SelectClosingOrders(const FrontPopulation& front, float quietSeconds) {
	if (!front.attackers || !front.defenders) return {};
	const bool lastAttackers = front.attackers <= 12;
	const bool longStall = quietSeconds >= 24.f && front.attackers <= 48;
	// A living assault soldier already crossing, on the wall, or in the
	// courtyard does not lead the ranged and engineer ranks still outside.
	const bool noneCanLead = front.outsideAutonomousAssault == 0;
	return {
		front.outsideAttackers && (lastAttackers || noneCanLead || longStall),
		!front.transitingAttackers && front.courtAttackers && !front.outsideAttackers && !front.wallAttackers,
		!front.transitingAttackers && !front.transitingDefenders && front.wallAttackers && front.courtDefenders && !front.wallDefenders && !front.courtAttackers &&
			(lastAttackers || longStall || front.defenders <= 8)
	};
}

// Outside archers should not stand in the same firing line indefinitely
// while the few remaining assault troops are being picked off. This is a
// separate test of offensive progress, not the round's outcome clock.
class AttackSupportRelay {
public:
	static constexpr float ProbeSeconds=14.f;
	static constexpr float CommitSeconds=32.f;
	void Observe(const FrontPopulation& f, bool groundEntry, float dt) {
		const bool defenderLoss=defenders_ && f.defenders<defenders_;
		defenders_=f.defenders;
		const bool stalled=groundEntry && f.attackers && f.attackers<=48 && f.outsideAttackers && f.defenders &&
			f.wallDefenders==f.defenders && f.wallAttackers<=3 &&
			f.wallAttackers+f.courtAttackers+f.transitingAttackers<=12;
		if (!stalled || defenderLoss) seconds_=0.f;
		else if (std::isfinite(dt) && dt>0.f && seconds_<CommitSeconds)
			seconds_=(std::min)(CommitSeconds,seconds_+dt);
		// Existing movement orders stay committed when a first group finally
		// gains ground. The reserve is only released if that attempt also stalls.
		if (seconds_>=ProbeSeconds) probe_=true;
		if (seconds_>=CommitSeconds) commit_=true;
	}
	bool Probe() const { return probe_; }
	bool Commit() const { return commit_; }
	float Seconds() const { return seconds_; }
private:
	float seconds_=0.f;
	unsigned defenders_=0;
	bool probe_=false,commit_=false;
};

// During closing combat, only use deployed/verified routes. In particular,
// "two soldiers can still lift a staged ladder" is not a usable passage.
constexpr std::optional<Approach> SelectOpenApproach(const Slot& actor, Approaches open) {
	if (open.gateOpen && open.rubbleOpen) return actor.zone == Zone::West ? Approach::Rubble : Approach::Gate;
	if (open.gateOpen) return Approach::Gate;
	if (open.rubbleOpen) return Approach::Rubble;
	if (open.ladderGear[0] && open.ladderGear[1]) {
		if (actor.zone == Zone::West) return Approach::WestLadder;
		if (actor.zone == Zone::East) return Approach::EastLadder;
		return actor.sideIndex % 2 ? Approach::EastLadder : Approach::WestLadder;
	}
	if (open.ladderGear[0]) return Approach::WestLadder;
	if (open.ladderGear[1]) return Approach::EastLadder;
	return std::nullopt;
}

} // namespace IsekaiCastleBattle
