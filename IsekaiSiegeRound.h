#pragma once

#include <cstddef>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

// Game rules only. No scene construction, navigation, health writes or save I/O.
// The eventual battle owner supplies observations from its current native step.
namespace IsekaiSiege {

enum class BarrierKind { Gate, Wall };
enum class SiegeTool { Ram, ResonanceEngine, ArcCatapult, DefenseBallista, DefenseArcCatapult };
enum class Side { Attackers, Defenders };
enum class Finish { Fighting, Captured, AttackersRepelled, AttackersWithdrew, Aborted };
using LaneMask = std::uint64_t;

struct EntityRef {
	std::uint32_t id = 0;
	std::uint32_t generation = 0;
	constexpr bool Valid() const { return id != 0 && generation != 0; }
	constexpr bool operator==(const EntityRef& other) const { return id == other.id && generation == other.generation; }
	constexpr bool operator!=(const EntityRef& other) const { return !(*this == other); }
};

struct Lane {
	EntityRef barrier;
	BarrierKind kind = BarrierKind::Gate;
};

struct ImpactDecision {
	std::uint32_t damage = 0;
	std::uint32_t wardSpent = 0;
};

class StrokeSequence {
public:
	// Per session-local engine instance; a miss also consumes the stroke.
	bool Consume(std::uint32_t serial) {
		if (!serial || serial <= last_) return false;
		last_ = serial;
		return true;
	}
private:
	std::uint32_t last_ = 0;
};

enum class EnginePhase { Ready, Charging, Recovering };
enum class EngineCue { None, Release, Interrupted };

// One interaction owns one release. Recovery cannot be queued or shortened by
// a held key. Bad time samples and interrupted crews never deliver a release.
class EngineCycle {
public:
	bool Begin(float windupSeconds, float recoverySeconds) {
		if (phase_ != EnginePhase::Ready || !std::isfinite(windupSeconds) || !std::isfinite(recoverySeconds) ||
			windupSeconds <= 0 || recoverySeconds <= 0) return false;
		phase_ = EnginePhase::Charging;
		pending_ = duration_ = windupSeconds;
		recovery_ = recoverySeconds;
		return true;
	}
	EngineCue Advance(float seconds, bool crewReady) {
		if (phase_ == EnginePhase::Charging && !crewReady) {
			phase_ = EnginePhase::Ready;
			pending_ = 0;
			return EngineCue::Interrupted;
		}
		if (phase_ == EnginePhase::Ready || !std::isfinite(seconds) || seconds <= 0) return EngineCue::None;
		pending_ -= seconds;
		if (pending_ > 0) return EngineCue::None;
		if (phase_ == EnginePhase::Charging) {
			phase_ = EnginePhase::Recovering;
			pending_ = recovery_;
			return EngineCue::Release;
		}
		phase_ = EnginePhase::Ready;
		pending_ = 0;
		return EngineCue::None;
	}
	EnginePhase Phase() const { return phase_; }
	float Charge() const { return phase_ == EnginePhase::Charging ? 1.0f - pending_ / duration_ : 0.0f; }
private:
	EnginePhase phase_ = EnginePhase::Ready;
	float pending_ = 0, duration_ = 0, recovery_ = 0;
};

// Called only for confirmed structural contact. The game host obtains impact
// power and ward charge from the real tool and defender equipment, then commits
// both deltas once in its existing world-damage transaction. Not actor damage.
constexpr ImpactDecision ResolveStructuralContact(SiegeTool tool, BarrierKind barrier,
	std::uint32_t power, std::uint32_t wardCharge) {
	if (barrier != BarrierKind::Gate && barrier != BarrierKind::Wall) return {};
	if (tool != SiegeTool::ArcCatapult &&
		!(tool == SiegeTool::Ram && barrier == BarrierKind::Gate) &&
		!(tool == SiegeTool::ResonanceEngine && barrier == BarrierKind::Wall)) return {};
	// A ward delays one lane; it cannot make it invulnerable. Both tools retain
	// at least half of their power, and no impact creates or replenishes charge.
	// The same magic stone is strong against masonry, but a close ram is the
	// efficient answer to a gate in this game. No separate close-shot mode.
	if (tool == SiegeTool::ArcCatapult && barrier == BarrierKind::Gate && power > 0)
		power = power / 3u ? power / 3u : 1u;
	const auto absorbed = wardCharge < power / 2 ? wardCharge : power / 2;
	return { power - absorbed, absorbed };
}

// Authored fantasy flight, not a physical weapon model. Store the run's lock
// at release; impact consumers sample the travelled path in order.
inline constexpr float kArcCatapultSeconds = 1.10f, kArcCatapultCrown = 2.75f;
inline constexpr float kCatapultMinRange = 3.35f;
struct ArcPoint { float x, y, z; };
constexpr ArcPoint SampleCatapultArc(ArcPoint source, ArcPoint target, float t, float crown = kArcCatapultCrown) {
	return { source.x + (target.x - source.x) * t,
		source.y + (target.y - source.y) * t + 4.0f * crown * t * (1.0f - t),
		source.z + (target.z - source.z) * t };
}

inline constexpr unsigned kDefenseBallistaQuiver = 3;
inline constexpr float kDefenseBallistaMinReach = 2.50f;
inline constexpr float kDefenseBallistaMaxReach = 10.50f;
inline constexpr unsigned kDefenseArcAmmo = 2;
inline constexpr float kDefenseArcMinReach = 3.35f, kDefenseArcMaxReach = 10.0f;
inline constexpr float kDefenseArcSeconds = .82f, kDefenseArcCrown = 1.75f, kDefenseArcSplash = 1.75f;
constexpr bool HasLimitedSiegeAmmo(SiegeTool tool) {
	return tool == SiegeTool::DefenseBallista || tool == SiegeTool::DefenseArcCatapult;
}
inline bool CommitSiegeShot(StrokeSequence& strokes, uint32_t serial, unsigned& ammo) {
	if (!ammo || !strokes.Consume(serial)) return false;
	--ammo;
	return true;
}
inline bool DefenseArcCanAim(bool courtGround, float planarSq, float frontDot) {
	return courtGround && std::isfinite(planarSq) && std::isfinite(frontDot) && frontDot >= .42f &&
		planarSq >= kDefenseArcMinReach * kDefenseArcMinReach && planarSq <= kDefenseArcMaxReach * kDefenseArcMaxReach;
}
constexpr float DefenseArcGravity() { return 8.f * kDefenseArcCrown / (kDefenseArcSeconds * kDefenseArcSeconds); }
constexpr ArcPoint DefenseArcLaunchVelocity(ArcPoint source, ArcPoint target) {
	return { (target.x - source.x) / kDefenseArcSeconds,
		(target.y - source.y + 4.f * kDefenseArcCrown) / kDefenseArcSeconds,
		(target.z - source.z) / kDefenseArcSeconds };
}
// A fixed emplacement covers a front sector. Inputs describe the cast of a
// fictional game projectile, not construction or real-world specifications.
inline bool BallistaCanAim(float distanceSquared, float frontDot, float elevation) {
	return std::isfinite(distanceSquared) && std::isfinite(frontDot) && std::isfinite(elevation) &&
		distanceSquared >= kDefenseBallistaMinReach * kDefenseBallistaMinReach &&
		distanceSquared <= kDefenseBallistaMaxReach * kDefenseBallistaMaxReach &&
		frontDot >= .32f && std::fabs(elevation) <= .34f;
}

struct LaneObservation {
	EntityRef barrier;
	std::uint64_t observedPhysicsStep = 0;
	std::uint64_t geometryRevision = 0;
	std::uint64_t clearanceRevision = 0;
	std::uint64_t navigationRevision = 0;
	bool physicallyOpen = false;          // native gate pose / solid-to-breach swap
	bool supportAndClearanceBothWays = false; // actual support and calibrated sweeps
	bool navigationConnected = false;     // connection confirmed for this revision
};

struct Occupancy {
	std::uint16_t attackersPresent = 0;
	std::uint16_t defendersPresent = 0;
	EntityRef objective;
	// Count only eligible, living, grounded combatants actually inside the zone.
	// Remaining counts also include eligible uncommitted reserves; never revive
	// or spawn actors to satisfy these values.
	std::uint16_t attackersRemaining = 0;
	std::uint16_t defendersRemaining = 0;
};

struct Step {
	std::uint64_t round = 0;
	std::uint64_t physicsStep = 0;
	const std::vector<LaneObservation>& lanes;
	Occupancy occupancy;
};

struct CampaignAnchor {
	// Match these to canonical campaign IDs at the eventual game persistence seam.
	std::uint32_t node = 0;
	std::uint32_t incumbent = 0;
	std::uint32_t challenger = 0;
	std::uint64_t ownerRevision = 0;
	constexpr bool operator==(const CampaignAnchor& other) const {
		return node == other.node && incumbent == other.incumbent && challenger == other.challenger &&
			ownerRevision == other.ownerRevision;
	}
};

struct Definition {
	std::uint64_t round = 0;               // fresh identity for every Arena retry
	EntityRef objective;
	std::vector<Lane> lanes;               // lanes' vector order defines mask bits
	std::vector<LaneMask> waysToObjective; // alternative sets of required lanes
	std::uint32_t fixedStepsToCapture = 0;
	std::uint16_t attackerRosterLimit = 0;
	std::uint16_t defenderRosterLimit = 0;
	std::optional<CampaignAnchor> campaign; // null in the Arena; never write a save
};

struct Snapshot {
	Finish finish = Finish::Fighting;
	LaneMask traversableLanes = 0;
	std::uint32_t holdSteps = 0;
	std::uint64_t physicsStep = 0;
};

struct CaptureIntent {
	std::uint64_t round;
	CampaignAnchor compare;
	// The campaign owner must still atomically compare owner/revision and consume
	// this round exactly once. This is not a receipt or a write to campaign state.
};

class Round {
public:
	explicit Round(const Definition& definition) : definition_(definition) {
		const auto n = definition_.lanes.size();
		if (!definition_.round || !definition_.objective.Valid() || !n || n > 64 ||
			definition_.waysToObjective.empty() || !definition_.fixedStepsToCapture ||
			!definition_.attackerRosterLimit || !definition_.defenderRosterLimit) return;
		const auto allLanes = n == 64 ? (std::numeric_limits<LaneMask>::max)() : (LaneMask{1} << n) - 1;
		for (const auto route : definition_.waysToObjective)
			if (!route || (route & ~allLanes)) return;
		for (std::size_t i = 0; i < n; ++i) {
			const auto& lane = definition_.lanes[i];
			if (!lane.barrier.Valid() || lane.barrier == definition_.objective ||
				(lane.kind != BarrierKind::Gate && lane.kind != BarrierKind::Wall)) return;
			for (std::size_t j = 0; j < i; ++j)
				if (lane.barrier == definition_.lanes[j].barrier) return;
		}
		if (const auto& c = definition_.campaign; c &&
			(!c->node || !c->incumbent || !c->challenger || c->incumbent == c->challenger || !c->ownerRevision)) return;
		valid_ = true;
	}
	Round(const Round&) = delete;
	Round& operator=(const Round&) = delete;

	bool Valid() const { return valid_; }
	const Snapshot& State() const { return state_; }

	bool Observe(const Step& s) {
		if (!Fighting(s.round) || !s.physicsStep || s.physicsStep <= state_.physicsStep) return false;
		const bool first = state_.physicsStep == 0;
		const bool continuous = first || s.physicsStep - state_.physicsStep == 1;
		const auto previous = state_.traversableLanes;
		state_.physicsStep = s.physicsStep;
		state_.traversableLanes = 0;
		const auto failClosed = [&]() { state_.holdSteps = 0; return false; };
		const auto& o = s.occupancy;
		if (s.lanes.size() != definition_.lanes.size() || o.objective != definition_.objective ||
			o.attackersPresent > o.attackersRemaining || o.defendersPresent > o.defendersRemaining ||
			o.attackersRemaining > definition_.attackerRosterLimit || o.defendersRemaining > definition_.defenderRosterLimit)
			return failClosed();
		for (std::size_t i = 0; i < s.lanes.size(); ++i) {
			const auto& p = s.lanes[i];
			if (p.barrier != definition_.lanes[i].barrier) {
				state_.traversableLanes = 0;
				return failClosed();
			}
			if (p.observedPhysicsStep == s.physicsStep && p.geometryRevision &&
				p.geometryRevision == p.clearanceRevision && p.geometryRevision == p.navigationRevision &&
				p.physicallyOpen && p.supportAndClearanceBothWays && p.navigationConnected)
				state_.traversableLanes |= LaneMask{1} << i;
		}
		if (!o.attackersRemaining) {
			End(o.defendersRemaining ? Finish::AttackersRepelled : Finish::Aborted);
			return true;
		}
		// Do not stitch two different open approaches into one uninterrupted hold.
		// Use the intersection of every step's admitted routes over this hold.
		const auto lanes = state_.traversableLanes;
		if (!continuous || !o.attackersPresent || o.defendersPresent || !ReachesObjective(lanes)) {
			state_.holdSteps = 0;
			holdLanes_ = 0;
			return true;
		}
		if (!state_.holdSteps || !ReachesObjective(holdLanes_ & previous & lanes)) {
			state_.holdSteps = 0;
			holdLanes_ = lanes;
		} else {
			holdLanes_ &= lanes;
		}
		if (++state_.holdSteps == definition_.fixedStepsToCapture) End(Finish::Captured);
		return true;
	}

	bool Withdraw(std::uint64_t round, Side side) {
		if (!Fighting(round) || (side != Side::Attackers && side != Side::Defenders)) return false;
		End(side == Side::Attackers ? Finish::AttackersWithdrew : Finish::Aborted);
		return true;
	}

	std::optional<CaptureIntent> Result() const {
		if (state_.finish != Finish::Captured || !definition_.campaign) return std::nullopt;
		return CaptureIntent{definition_.round, *definition_.campaign};
	}

private:
	bool Fighting(std::uint64_t round) const {
		return valid_ && definition_.round == round && state_.finish == Finish::Fighting;
	}
	bool ReachesObjective(LaneMask lanes) const {
		for (const auto route : definition_.waysToObjective)
			if ((lanes & route) == route) return true;
		return false;
	}
	void End(Finish finish) {
		state_.finish = finish;
		state_.traversableLanes = 0;
		holdLanes_ = 0;
		if (finish != Finish::Captured) state_.holdSteps = 0;
	}
	Definition definition_;
	Snapshot state_;
	LaneMask holdLanes_ = 0;
	bool valid_ = false;
};

} // namespace IsekaiSiege
