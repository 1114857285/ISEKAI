#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>

// Hand-authored human practice. No AI Native route, evaluator or save contract.
namespace IsekaiSiegePractice {
inline constexpr const wchar_t* kEnvironment = L"DX12_ISEKAI_SIEGE_PRACTICE";
inline constexpr const wchar_t* kManagedRoundsEnvironment = L"DX12_ISEKAI_SIEGE_MANAGED_ROUNDS";
enum class Case { Off, Ram, Blocked, Guarded, Resonance, Assault, Garrison, Defense, Reserves };
inline bool IsAssault(Case scenario) { return scenario == Case::Assault || scenario == Case::Garrison; }
constexpr bool IsDefense(Case scenario) { return scenario == Case::Defense || scenario == Case::Reserves; }
inline bool HasCourt(Case scenario) { return IsAssault(scenario) || IsDefense(scenario); }
constexpr bool HasPairedRounds(Case scenario) { return scenario == Case::Garrison || scenario == Case::Defense; }
constexpr bool HasRematch(Case scenario) { return HasPairedRounds(scenario) || scenario == Case::Reserves || scenario == Case::Assault; }

// Explicit handoff to the already-running practice launcher after normal
// engine cleanup. These two values are not game save or SDK state.
inline constexpr int kRematchExit = 19121;
inline constexpr int kSwapSidesExit = 19122;
constexpr int RoundTransitionCode(Case scenario, bool managed, bool settled, int freshKey) {
	if (!managed || !settled) return 0;
	return freshKey == 'R' && HasRematch(scenario) ? kRematchExit :
		freshKey == 'X' && HasPairedRounds(scenario) ? kSwapSidesExit : 0;
}

inline Case Parse(std::wstring_view value) {
	if (value == L"Ram") return Case::Ram;
	if (value == L"Blocked") return Case::Blocked;
	if (value == L"Guarded") return Case::Guarded;
	if (value == L"Resonance") return Case::Resonance;
	if (value == L"Assault") return Case::Assault;
	if (value == L"Garrison") return Case::Garrison;
	if (value == L"Defense") return Case::Defense;
	if (value == L"Reserves") return Case::Reserves;
	return Case::Off;
}

enum class Stage { Preparing, Operate, Opening, Cross, Passed, BlockConfirmed, Failed };

struct Sample {
	bool fixtureFailed = false, ready = false, destroyed = false, openingPublished = false;
	bool braceContact = false, alive = true, grounded = false;
	float x = 0.0f, y = 0.0f, z = 0.0f; // player feet relative to fixture origin, in metres
};

class Round {
public:
	Stage Current() const { return stage_; }
	void Observe(Case scenario, const Sample& sample) {
		if (scenario == Case::Off || stage_ == Stage::Passed || stage_ == Stage::BlockConfirmed ||
			stage_ == Stage::Failed) return;
		if (sample.fixtureFailed || !sample.alive) { stage_ = Stage::Failed; return; }
		if (!sample.ready) return;
		if (scenario == Case::Blocked) {
			if (sample.destroyed || sample.openingPublished) { stage_ = Stage::Failed; return; }
			if (sample.braceContact) { stage_ = Stage::BlockConfirmed; return; }
		}
		if (!sample.destroyed || !sample.openingPublished) {
			stage_ = sample.destroyed ? Stage::Opening : Stage::Operate;
			approached_ = false;
			return;
		}
		stage_ = Stage::Cross;
		// Grounded walk through the actual centre, not reaching the rear by
		// walking around a sample wall. This is a game objective, not an SDK gate.
		if (!sample.grounded || !std::isfinite(sample.x) || !std::isfinite(sample.y) ||
			!std::isfinite(sample.z) || std::fabs(sample.y) > .15f || std::fabs(sample.x) > .88f ||
			sample.z < -2.1f || sample.z > 2.1f ||
			(approached_ && std::fabs(sample.z - previousZ_) > .60f)) {
			approached_ = false;
			return;
		}
		if (sample.z < -.85f) approached_ = true;
		else if (approached_ && sample.z >= .95f) stage_ = Stage::Passed;
		previousZ_ = sample.z;
	}
private:
	Stage stage_ = Stage::Preparing;
	bool approached_ = false;
	float previousZ_ = 0;
};

// Local coordinates of the native practice assembly, in metres, not grid cells.
inline constexpr float kGateOffset = -3.19f, kWallOffset = 3.20f;
inline constexpr float kFloorHalfWidth = 7.2f, kFloorHalfDepth = 7.8f;
inline constexpr float kCourtCenterZ = 4.25f;
enum class Route { None, Gate, Wall };
enum class AssaultStage { Preparing, Choose, Through, Engaged, Secured, Repelled, Unavailable, Draw };
constexpr bool IsAssaultSettled(AssaultStage stage) {
	return stage == AssaultStage::Secured || stage == AssaultStage::Repelled || stage == AssaultStage::Draw;
}

struct AssaultSample {
	Sample gate, wall; // each carries foot position in its own doorway coordinates
	bool alive = true, onSharedFloor = false;
	bool rosterValid = false;
	unsigned defendersAlive = 0;
	float x = 0, z = 0; // in overall practice assembly coordinates
};

class AssaultRound {
public:
	AssaultStage Current() const { return stage_; }
	Route Through() const { return through_; }
	Route WinningRoute() const { return victoryRoute_; }
	unsigned Remaining() const { return remaining_; }
	void Observe(const AssaultSample& sample) {
		if (IsAssaultSettled(stage_) || stage_ == AssaultStage::Unavailable) return;
		if (sample.gate.fixtureFailed || sample.wall.fixtureFailed) {
			stage_ = AssaultStage::Unavailable;
			return;
		}
		if (!sample.gate.ready || !sample.wall.ready) return;
		if (!sample.rosterValid || (!rosterConfirmed_ && !sample.defendersAlive)) {
			stage_ = AssaultStage::Unavailable;
			return;
		}
		rosterConfirmed_ = true;
		remaining_ = sample.defendersAlive;
		if (opened_ == Route::None) {
			const bool gate = sample.gate.destroyed && sample.gate.openingPublished;
			const bool wall = sample.wall.destroyed && sample.wall.openingPublished;
			if (gate || wall) opened_ = gate && (!wall || sample.x <= 0.f) ? Route::Gate : Route::Wall;
		}
		if (!sample.alive) {
			stage_ = !remaining_ && opened_ != Route::None ? AssaultStage::Draw : AssaultStage::Repelled;
			return;
		}
		const bool onPlan = std::isfinite(sample.x) && std::isfinite(sample.z) &&
			std::fabs(sample.x) <= kFloorHalfWidth - .15f && std::fabs(sample.z) <= kFloorHalfDepth - .15f;
		if (!onPlan || sample.z <= -.10f) {
			through_ = Route::None;
			if (gate_.Current() == Stage::Passed) gate_ = {};
			if (wall_.Current() == Stage::Passed) wall_ = {};
		}
		gate_.Observe(Case::Ram, sample.gate);
		wall_.Observe(Case::Resonance, sample.wall);
		if (onPlan && sample.onSharedFloor && through_ == Route::None) {
			if (gate_.Current() == Stage::Passed) through_ = Route::Gate;
			if (wall_.Current() == Stage::Passed) through_ = Route::Wall;
		}
		if (through_ != Route::None) lastCrossed_ = through_;
		// A real opening is needed, but no position, timer or ground check is
		// needed at victory: an ordinary arrow through an open doorway can win.
		if (opened_ != Route::None && !remaining_) {
			victoryRoute_ = lastCrossed_ != Route::None ? lastCrossed_ : opened_;
			stage_ = AssaultStage::Secured;
		} else {
			stage_ = through_ != Route::None ? AssaultStage::Engaged : opened_ != Route::None ? AssaultStage::Through : AssaultStage::Choose;
		}
	}
private:
	Round gate_, wall_;
	AssaultStage stage_ = AssaultStage::Preparing;
	Route through_ = Route::None, lastCrossed_ = Route::None, opened_ = Route::None, victoryRoute_ = Route::None;
	unsigned remaining_ = 0;
	bool rosterConfirmed_ = false;
};

struct CourtSite { float x, z; };
enum class CourtRoster { Sentries, Raiders };
enum class TrialRoster { Melee, Mixed };
inline constexpr unsigned kMixedPlayerArrows = 8, kMixedArcherArrows = 7;

inline constexpr bool DrillArcherCanDrawSword(bool insideCourt, bool ranged, bool actionIdle, bool hasArrow, bool pressed = false) {
	return insideCourt && ranged && actionIdle && (!hasArrow || pressed);
}
inline constexpr const wchar_t* kTrialRosterEnvironment = L"DX12_ISEKAI_SIEGE_TRIAL_ROSTER";
inline constexpr float kDrillBowMinRange = 1.40f, kDrillBowMaxRange = 4.85f;
inline constexpr float kDrillBowPostRadius = .26f, kDrillBowSteadySpeed = .25f;
inline constexpr bool UsesDrillArcher(TrialRoster style, CourtRoster roster, std::size_t slot) {
	return style == TrialRoster::Mixed && slot == (roster == CourtRoster::Sentries ? 1u : 3u);
}

enum class DrillBowDuty { Off, Station, Shoot };
inline DrillBowDuty ChooseDrillBowDuty(bool hasPost, bool insideCourt, bool targetInCourt,
	float postDistanceSquared, float speedSquared, float targetDistanceSquared) {
	if (!hasPost || !insideCourt) return DrillBowDuty::Off;
	if (!targetInCourt || !std::isfinite(postDistanceSquared) || !std::isfinite(speedSquared) || !std::isfinite(targetDistanceSquared))
		return DrillBowDuty::Station;
	return postDistanceSquared >= 0 && postDistanceSquared <= kDrillBowPostRadius * kDrillBowPostRadius &&
		speedSquared >= 0 && speedSquared <= kDrillBowSteadySpeed * kDrillBowSteadySpeed &&
		targetDistanceSquared >= kDrillBowMinRange * kDrillBowMinRange && targetDistanceSquared <= kDrillBowMaxRange * kDrillBowMaxRange
		? DrillBowDuty::Shoot : DrillBowDuty::Station;
}

inline constexpr std::array<CourtSite, 2> kSentrySites{{
	{ -1.12f, kCourtCenterZ - .38f }, { 1.08f, kCourtCenterZ + .56f },
}};
inline constexpr std::array<CourtSite, 4> kRaiderSites{{
	{ -.73f, kCourtCenterZ - 1.12f }, { 1.65f, kCourtCenterZ - 2.08f },
	{ -2.62f, 1.90f }, { 3.00f, 2.65f },
}};
inline constexpr CourtSite kDefenseArcCourtPosition{ 3.45f, 4.93f };
inline constexpr float kDefenseArcSeatOffset = 1.65f, kDefenseArcSeatRadius = .68f;
inline constexpr unsigned DefenseRaidSize(Case scenario) {
	return scenario == Case::Reserves ? 4u : scenario == Case::Defense ? 2u : 0u;
}
inline constexpr CourtSite DrillInterceptPost(Route route) {
	return route == Route::Gate ? CourtSite{ -2.62f, 2.45f } :
		route == Route::Wall ? CourtSite{ 2.62f, 2.45f } : CourtSite{};
}

// Choose once from an actual published opening, never a hit/cast or a timer.
class CourtResponse {
public:
	Route Assigned() const { return route_; }
	bool Observe(const Sample& gate, const Sample& wall, float playerX) {
		if (route_ != Route::None || !gate.ready || !wall.ready || gate.fixtureFailed || wall.fixtureFailed) return false;
		const bool gateOpen = gate.destroyed && gate.openingPublished;
		const bool wallOpen = wall.destroyed && wall.openingPublished;
		if (!gateOpen && !wallOpen) return false;
		route_ = gateOpen && (!wallOpen || playerX <= 0.0f) ? Route::Gate : Route::Wall;
		return true;
	}
private:
	Route route_ = Route::None;
};

// Tactical orders use verified openings, not the damage flag or the original
// first-opening debrief. Hold a new commitment briefly to avoid lane thrash.
class CourtDefenseDirector {
public:
	Route Assigned() const { return assigned_; }
	bool Observe(const Sample& gate, const Sample& wall, float playerX, Route crossing, float dt) {
		if (!gate.ready || !wall.ready || gate.fixtureFailed || wall.fixtureFailed) return false;
		const bool opensGate = gate.destroyed && gate.openingPublished;
		const bool opensWall = wall.destroyed && wall.openingPublished;
		Route wanted = Route::None;
		if (opensGate && opensWall) {
			if (std::isfinite(playerX) && std::fabs(playerX) >= 1.25f)
				wanted = playerX < 0 ? Route::Gate : Route::Wall;
			else if (crossing != Route::None) wanted = crossing;
			else wanted = assigned_ != Route::None ? assigned_ : Route::Gate;
		} else if (opensGate) wanted = Route::Gate;
		else if (opensWall) wanted = Route::Wall;
		if (wanted == assigned_) { candidate_ = Route::None; dwell_ = 0.f; return false; }
		const bool lostAssigned = (assigned_ == Route::Gate && !opensGate) || (assigned_ == Route::Wall && !opensWall);
		if (assigned_ != Route::None && !lostAssigned) {
			if (wanted != candidate_) { candidate_ = wanted; dwell_ = 0.f; }
			if (std::isfinite(dt) && dt > 0) dwell_ += (std::min)(dt, .10f);
			if (dwell_ < .80f) return false;
		}
		assigned_ = wanted;
		candidate_ = Route::None;
		dwell_ = 0.f;
		return true;
	}
private:
	Route assigned_ = Route::None, candidate_ = Route::None;
	float dwell_ = 0.f;
};

inline constexpr float kCourtWidth = 6.45f, kCourtNearZ = 1.55f, kCourtFarZ = 7.10f;
inline constexpr float kSentryInterceptionRadius = 3.55f, kCourtAcquireRadius = 14.0f;
inline bool InDrillCourt(float x, float y, float z) {
	return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::fabs(x) <= kCourtWidth &&
		std::fabs(y) <= .35f && z >= kCourtNearZ && z <= kCourtFarZ;
}

inline bool DrillTargetInCourt(float x, float y, float z) {
	// A jump does not take a live enemy out of the engagement.
	return std::isfinite(y) && std::fabs(y) <= 1.5f && InDrillCourt(x, 0.0f, z);
}

inline bool CourtActorCanReturn(float x, float y, float z) {
	return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
		std::fabs(x) <= kFloorHalfWidth - .15f && std::fabs(y) <= .35f && z >= 1.0f && z <= kFloorHalfDepth - .15f;
}
inline float CourtDistanceSquared(CourtSite a, CourtSite b) {
	const float dx = a.x - b.x, dz = a.z - b.z;
	return dx * dx + dz * dz;
}
inline CourtSite ClampToCourt(CourtSite site) {
	return { (std::clamp)(site.x, -kCourtWidth + .20f, kCourtWidth - .20f),
		(std::clamp)(site.z, kCourtNearZ + .20f, kCourtFarZ - .20f) };
}
enum class CourtOrder { Inactive, Station, Combat };
struct CourtIntent { CourtOrder order = CourtOrder::Inactive; CourtSite station{}; };
inline CourtIntent ChooseCourtIntent(CourtRoster roster, CourtSite here, float height, CourtSite home,
	CourtSite target, float targetHeight, bool permitted) {
	if (!CourtActorCanReturn(here.x, height, here.z) || !InDrillCourt(home.x, 0.f, home.z)) return {};
	const CourtIntent post{ CourtOrder::Station, home };
	if (!permitted) return post;
	const bool inCourt = DrillTargetInCourt(target.x, targetHeight, target.z);
	if (roster != CourtRoster::Sentries) {
		if (inCourt && InDrillCourt(here.x, height, here.z)) return { CourtOrder::Combat, home };
		// Approach the edge of the playable court, not across an unapproved doorway.
		if (std::isfinite(target.x) && std::isfinite(target.z) && std::isfinite(targetHeight))
			return { CourtOrder::Station, ClampToCourt(target) };
		return post;
	}
	constexpr float leashSq = kSentryInterceptionRadius * kSentryInterceptionRadius;
	if (inCourt && InDrillCourt(here.x, height, here.z) && CourtDistanceSquared(target, home) <= leashSq &&
		CourtDistanceSquared(here, home) <= leashSq) return { CourtOrder::Combat, home };
	return post;
}

inline constexpr CourtSite DrillBowPost(Route route) {
	return route == Route::Gate ? CourtSite{ -2.75f, 3.08f } :
		route == Route::Wall ? CourtSite{ 2.75f, 3.08f } : kSentrySites[1];
}
inline bool RaidFootprintsClear(unsigned size, float x, float z, float playerRadius) {
	if (size == 0 || size > kRaiderSites.size() || !std::isfinite(x) || !std::isfinite(z) ||
		!std::isfinite(playerRadius) || playerRadius <= 0.0f || playerRadius > .75f) return false;
	constexpr float actorRadius = .34f;
	const float safeRadius = playerRadius + actorRadius + .22f;
	for (unsigned i = 0; i < size; ++i) {
		if (CourtDistanceSquared({ x, z }, kRaiderSites[i]) < safeRadius * safeRadius) return false;
	}
	return true;
}
enum class DefenseStage { Preparing, Briefing, Engaged, Held, Fallen, Draw, Unavailable };

inline bool IsDefenseFinished(DefenseStage stage) {
	return stage == DefenseStage::Held ||
		stage == DefenseStage::Fallen || stage == DefenseStage::Draw || stage == DefenseStage::Unavailable;
}
constexpr bool IsDefenseSettled(DefenseStage stage) {
	return stage == DefenseStage::Held ||
		stage == DefenseStage::Fallen || stage == DefenseStage::Draw;
}

struct DefenseSample {
	bool ready = false, fixtureFailed = false, startRequested = false;
	bool defenderAlive = true, defenderOnCourt = false, rosterValid = false;
	unsigned attackersAlive = 0;
};

class DefenseRound {
public:
	void Reset(unsigned raidSize) { *this = DefenseRound{}; raidSize_ = raidSize; }
	DefenseStage Current() const { return stage_; }
	unsigned Remaining() const { return remaining_; }
	unsigned Deployed() const { return deployed_; }
	bool IsWaitingForStart() const { return stage_ == DefenseStage::Preparing || stage_ == DefenseStage::Briefing; }
	void Observe(const DefenseSample& sample) {
		if (IsDefenseFinished(stage_)) return;
		if (sample.fixtureFailed) { stage_ = DefenseStage::Unavailable; return; }
		if (!sample.ready) return;
		if (IsWaitingForStart()) {
			stage_ = DefenseStage::Briefing;
			if (!sample.startRequested || !sample.defenderAlive || !sample.defenderOnCourt) return;
			// The entire raid must be on the field before we commit the start.
			if (!raidSize_ || !sample.rosterValid || sample.attackersAlive != raidSize_) {
				stage_ = DefenseStage::Unavailable;
				return;
			}
			deployed_ = raidSize_;
			remaining_ = raidSize_;
		}
		if (!sample.rosterValid || sample.attackersAlive > remaining_) {
			stage_ = DefenseStage::Unavailable; // Disappeared or added troops are not legitimate outcomes.
			return;
		}
		remaining_ = sample.attackersAlive;
		if (!sample.defenderAlive) stage_ = remaining_ ? DefenseStage::Fallen : DefenseStage::Draw;
		else stage_ = remaining_ ? DefenseStage::Engaged : DefenseStage::Held;
	}
private:
	DefenseStage stage_ = DefenseStage::Preparing;
	unsigned raidSize_ = 2, remaining_ = 0, deployed_ = 0;
};

// The drill uses the same authored attack and defense rounds. Only a checked
// result crosses the process boundary; no game objects or save data do.
inline constexpr const wchar_t* kTrialEnvironment = L"DX12_ISEKAI_SIEGE_TRIAL";
inline constexpr float kTrialAttackSeconds = 180.0f, kTrialDefenseSeconds = 120.0f;
inline constexpr int kTrialGateExit = 19201;
inline constexpr int kTrialWallExit = 19202;
inline constexpr int kTrialRepelledExit = 19203;
inline constexpr int kTrialAttackTimeoutExit = 19204;
inline constexpr int kTrialHeldExit = 19205;
inline constexpr int kTrialFallenExit = 19207;
inline constexpr int kTrialDrawExit = 19208;
inline constexpr int kTrialDefenseTimeoutExit = 19209;
inline constexpr int kTrialUnavailableExit = 19211;
inline constexpr int kTrialAbortExit = 19212;
inline constexpr int kTrialRetryLegExit = 19213;
inline constexpr int kTrialReplayOffset = 20;
inline constexpr int kTrialAcceptKey = 0x0D, kTrialAbortKey = 0x78, kTrialCancelKey = 0x1B; // Enter, F9, Esc

enum class TrialResult { Pending, Gate, Wall, Repelled, Held, Fallen, Draw, Timeout, Unavailable, Withdrawn };
enum class TrialScope { Pair, SoloAttack, SoloDefense };
struct TrialEntry {
	bool active = false;
	TrialResult attack = TrialResult::Pending;
	TrialScope scope = TrialScope::Pair;
	constexpr bool SingleSide() const { return scope != TrialScope::Pair; }
};

// The attack score in a defense entry is from the previous leg, not its verdict.
inline constexpr bool TrialAllowsSimulation(TrialEntry entry, TrialResult currentLeg) {
	return !entry.active || currentLeg == TrialResult::Pending;
}

inline constexpr TrialRoster ParseTrialRoster(TrialEntry trial, std::wstring_view value) {
	return trial.active && value == L"Mixed" ? TrialRoster::Mixed : TrialRoster::Melee;
}

inline constexpr TrialEntry ParseTrial(Case scenario, std::wstring_view value) {
	if (scenario == Case::Garrison && value == L"Attack") return { true, TrialResult::Pending };
	if (scenario == Case::Garrison && value == L"SoloAttack") return { true, TrialResult::Pending, TrialScope::SoloAttack };
	if (scenario != Case::Reserves) return {};
	if (value == L"SoloDefense") return { true, TrialResult::Pending, TrialScope::SoloDefense };
	if (value == L"Gate") return { true, TrialResult::Gate };
	if (value == L"Wall") return { true, TrialResult::Wall };
	if (value == L"Repelled") return { true, TrialResult::Repelled };
	if (value == L"Draw") return { true, TrialResult::Draw };
	if (value == L"Timeout") return { true, TrialResult::Timeout };
	return {};
}

inline constexpr TrialResult TrialOutcome(AssaultStage stage, Route route) {
	switch (stage) {
	case AssaultStage::Secured:
		return route == Route::Gate ? TrialResult::Gate : route == Route::Wall ? TrialResult::Wall : TrialResult::Unavailable;
	case AssaultStage::Repelled: return TrialResult::Repelled;
	case AssaultStage::Draw: return TrialResult::Draw;
	case AssaultStage::Unavailable: return TrialResult::Unavailable;
	default: return TrialResult::Pending;
	}
}

inline constexpr TrialResult TrialOutcome(DefenseStage stage) {
	switch (stage) {
	case DefenseStage::Held: return TrialResult::Held;
	case DefenseStage::Fallen: return TrialResult::Fallen;
	case DefenseStage::Draw: return TrialResult::Draw;
	case DefenseStage::Unavailable: return TrialResult::Unavailable;
	default: return TrialResult::Pending;
	}
}

inline constexpr bool IsAttackCredit(TrialResult result) {
	return result == TrialResult::Gate || result == TrialResult::Wall;
}

inline constexpr int TrialResultCode(bool defending, TrialResult result) {
	if (result == TrialResult::Unavailable) return kTrialUnavailableExit;
	if (result == TrialResult::Timeout) return defending ? kTrialDefenseTimeoutExit : kTrialAttackTimeoutExit;
	if (result == TrialResult::Draw) return kTrialDrawExit;
	if (!defending) {
		if (result == TrialResult::Gate) return kTrialGateExit;
		if (result == TrialResult::Wall) return kTrialWallExit;
		if (result == TrialResult::Repelled) return kTrialRepelledExit;
		return 0;
	}
	switch (result) {
	case TrialResult::Held: return kTrialHeldExit;
	case TrialResult::Fallen: return kTrialFallenExit;
	default: return 0;
	}
}

inline constexpr int TrialTransitionCode(TrialEntry entry, bool defending, TrialResult result, int freshKey) {
	if (!entry.active || (entry.SingleSide() && defending != (entry.scope == TrialScope::SoloDefense))) return 0;
	if (result == TrialResult::Pending) return 0; // an edge here is only a confirmation prompt
	if (result == TrialResult::Withdrawn) {
		if (freshKey == 'R') return kTrialRetryLegExit;
		return freshKey == kTrialAcceptKey || freshKey == kTrialAbortKey ? kTrialAbortExit : 0;
	}
	if (freshKey == kTrialAbortKey) return kTrialAbortExit;
	const int code = TrialResultCode(defending, result);
	if (!code) return 0;
	if (freshKey == kTrialAcceptKey) return code;
	return (defending || entry.SingleSide()) && result != TrialResult::Unavailable && freshKey == 'R'
		? code + kTrialReplayOffset : 0;
}

class TrialWithdrawalPrompt {
public:
	bool Armed() const { return remaining_ > 0.f; }
	bool Update(float dt, int freshKey, bool acceptsInput) {
		if (!acceptsInput || !std::isfinite(dt) || freshKey == kTrialCancelKey) {
			remaining_ = 0.f;
			return false;
		}
		remaining_ = (std::max)(0.f, remaining_ - (std::max)(0.f, dt));
		if (freshKey != kTrialAbortKey) return false;
		if (Armed()) { remaining_ = 0.f; return true; }
		remaining_ = 3.f;
		return false;
	}
private:
	float remaining_ = 0.f;
};

// Per-leg facts only. The first verified opening is independent of whether
// a sentry responded, and a retreat outside does not erase an earlier crossing.
class TrialDebrief {
public:
	void ObserveAssault(const Sample& gate, const Sample& wall, float playerX, Route through) {
		first_.Observe(gate, wall, playerX);
		if (through != Route::None) crossed_ = through;
	}
	Route FirstOpening() const { return first_.Assigned(); }
	Route LastCrossing() const { return crossed_; }
private:
	CourtResponse first_;
	Route crossed_ = Route::None;
};

class TrialClock {
public:
	float Remaining(bool defending) const {
		return static_cast<float>((std::max)(0.0, (defending ? kTrialDefenseSeconds : kTrialAttackSeconds) - elapsed_));
	}
	TrialResult Result() const { return result_; }
	bool Finished() const { return result_ != TrialResult::Pending; }
	bool Withdraw() {
		if (Finished()) return false;
		result_ = TrialResult::Withdrawn;
		return true;
	}
	void Observe(bool defending, bool running, float dt, TrialResult nativeResult) {
		if (Finished()) return;
		// Native attainment/loss wins the same simulation step as expiry.
		if (const int code = TrialResultCode(defending, nativeResult); code && nativeResult != TrialResult::Timeout) {
			result_ = nativeResult;
			return;
		}
		if (!running || !std::isfinite(dt) || dt <= 0.0f) return;
		elapsed_ += (std::min)(dt, .10f);
		if (Remaining(defending) <= 0.0f) result_ = TrialResult::Timeout;
	}
private:
	double elapsed_ = 0.0;
	TrialResult result_ = TrialResult::Pending;
};
}
