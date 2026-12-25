#include "../../IsekaiSiegeRound.h"
#include "../../IsekaiSiegePractice.h"
#include "../../CharacterShieldDefense.h"
#include "../../CombatArrowQuiver.h"
#include "../../CombatShieldHud.h"

#include <cstdlib>
#include <iostream>

using namespace IsekaiSiege;

// Compile-time checks; this runner does not start the game, ECS or physics.
static_assert(ResolveStructuralContact(SiegeTool::Ram, BarrierKind::Gate, 100, 70).damage == 50);
static_assert(ResolveStructuralContact(SiegeTool::ResonanceEngine, BarrierKind::Wall, 99, 60).damage == 50);
static_assert(ResolveStructuralContact(SiegeTool::Ram, BarrierKind::Wall, 100, 70).damage == 0);
static_assert(ResolveStructuralContact(SiegeTool::ResonanceEngine, BarrierKind::Gate, 100, 70).wardSpent == 0);
static_assert(ResolveStructuralContact(SiegeTool::ArcCatapult, BarrierKind::Gate, 20, 0).damage == 6);
static_assert(ResolveStructuralContact(SiegeTool::ArcCatapult, BarrierKind::Gate, 1, 0).damage == 1);
static_assert(ResolveStructuralContact(SiegeTool::ArcCatapult, BarrierKind::Wall, 20, 8).wardSpent == 8);
static_assert(ResolveStructuralContact(SiegeTool::ArcCatapult, static_cast<BarrierKind>(99), 20, 0).damage == 0);
constexpr ArcPoint kArcTestOrigin{ 4.55f, 2.36f, -4.63f };
constexpr ArcPoint kArcTestImpact{ -3.19f, 1.08f, .08f };
static_assert(SampleCatapultArc(kArcTestOrigin, kArcTestImpact, 0).y == kArcTestOrigin.y);
static_assert(SampleCatapultArc(kArcTestOrigin, kArcTestImpact, 1).y == kArcTestImpact.y);
static_assert(SampleCatapultArc(kArcTestOrigin, kArcTestImpact, .5f).y >
	kArcTestOrigin.y + 1.8f);
static_assert(ResolveStructuralContact(SiegeTool::DefenseBallista, BarrierKind::Gate, 25, 0).damage == 0);
static_assert(ResolveStructuralContact(SiegeTool::DefenseBallista, BarrierKind::Wall, 25, 0).damage == 0);
static_assert(ResolveStructuralContact(SiegeTool::DefenseArcCatapult, BarrierKind::Gate, 28, 20).damage == 0);
static_assert(ResolveStructuralContact(SiegeTool::DefenseArcCatapult, BarrierKind::Wall, 28, 20).wardSpent == 0);

int checks = 0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static void CheckDefenseBallista() {
	EngineCycle cycle;
	StrokeSequence releases;
	unsigned bolts = kDefenseBallistaQuiver;
	CHECK(!BallistaCanAim(4.f, 1.f, 0.f));        // Pressed in melee.
	CHECK(!BallistaCanAim(16.f, -.1f, 0.f));     // Behind the mount.
	CHECK(!BallistaCanAim(16.f, .8f, .70f));     // No arcing over cover.
	CHECK(!BallistaCanAim(150.f, 1.f, 0.f));     // Outside this emplacement.
	CHECK(!BallistaCanAim((std::numeric_limits<float>::quiet_NaN)(), 1.f, 0.f));
	CHECK(BallistaCanAim(16.f, .8f, .03f));
	CHECK(cycle.Begin(.92f, 2.05f));
	CHECK(cycle.Advance(.4f, true) == EngineCue::None && bolts == kDefenseBallistaQuiver);
	CHECK(cycle.Advance(.2f, false) == EngineCue::Interrupted);
	CHECK(releases.Consume(1)); // Retire the interrupted stroke.
	CHECK(!CommitSiegeShot(releases, 1, bolts) && bolts == kDefenseBallistaQuiver);
	for (uint32_t serial = 2; serial <= 4; ++serial) {
		CHECK(cycle.Begin(.92f, 2.05f));
		CHECK(cycle.Advance(1.f, true) == EngineCue::Release);
		CHECK(CommitSiegeShot(releases, serial, bolts));
		CHECK(!CommitSiegeShot(releases, serial, bolts));
		CHECK(!cycle.Begin(.92f, 2.05f));
		CHECK(cycle.Advance(3.f, false) == EngineCue::None);
	}
	CHECK(bolts == 0 && !CommitSiegeShot(releases, 5, bolts));
}

static void CheckDefenseArc() {
	using namespace IsekaiSiegePractice;
	CHECK(HasLimitedSiegeAmmo(SiegeTool::DefenseArcCatapult));
	CHECK(!HasLimitedSiegeAmmo(SiegeTool::ArcCatapult));
	constexpr float seat = kDefenseArcCourtPosition.z + kDefenseArcSeatOffset;
	CHECK(InDrillCourt(kDefenseArcCourtPosition.x, 0.f, seat));
	CHECK(RaidFootprintsClear(4, kDefenseArcCourtPosition.x, seat, .34f));
	CHECK(!DefenseArcCanAim(false, 25.f, 1.f)); // No shooting walls or through the sky.
	CHECK(!DefenseArcCanAim(true, 9.f, 1.f));   // No close mode.
	CHECK(!DefenseArcCanAim(true, 25.f, .2f));
	CHECK(!DefenseArcCanAim(true, 101.f, 1.f));
	CHECK(!DefenseArcCanAim(true, 25.f, (std::numeric_limits<float>::quiet_NaN)()));
	const auto dx = .42f - kDefenseArcCourtPosition.x;
	const auto dz = 2.85f - kDefenseArcCourtPosition.z;
	CHECK(DefenseArcCanAim(true, dx*dx + dz*dz, -dz/std::sqrt(dx*dx + dz*dz)));
	EngineCycle cycle;
	StrokeSequence releases;
	unsigned ammo = kDefenseArcAmmo;
	CHECK(cycle.Begin(.62f, 2.20f));
	CHECK(cycle.Advance(.35f, true) == EngineCue::None);
	CHECK(cycle.Advance(.30f, false) == EngineCue::Interrupted);
	CHECK(releases.Consume(1));
	CHECK(!CommitSiegeShot(releases, 1, ammo) && ammo == kDefenseArcAmmo);
	CHECK(CommitSiegeShot(releases, 2, ammo) && ammo == 1);
	CHECK(!CommitSiegeShot(releases, 2, ammo) && ammo == 1);
	CHECK(CommitSiegeShot(releases, 3, ammo) && ammo == 0);
	CHECK(!CommitSiegeShot(releases, 4, ammo));
	// Compare native constant-acceleration stepping against the render guide
	// at several time resolutions, including the exact ground point.
	constexpr ArcPoint source{ 3.45f, 2.36f, 4.38f }, target{ .42f, 0.f, 2.85f };
	for (const int steps : { 1, 30, 49, 75 }) {
		auto position = source;
		auto velocity = DefenseArcLaunchVelocity(source, target);
		float elapsed = 0.f;
		for (int step = 0; step < steps; ++step) {
			const float end = kDefenseArcSeconds * (step + 1.f) / steps;
			const float dt = end - elapsed;
			elapsed = end;
			const float gravityStep = DefenseArcGravity() * dt;
			velocity.y -= gravityStep;
			position.x += velocity.x * dt;
			position.y += (velocity.y + .5f * gravityStep) * dt;
			position.z += velocity.z * dt;
			const auto preview = SampleCatapultArc(source, target, elapsed / kDefenseArcSeconds, kDefenseArcCrown);
			CHECK(std::fabs(preview.x - position.x) < .0001f && std::fabs(preview.y - position.y) < .0001f &&
				std::fabs(preview.z - position.z) < .0001f);
		}
	}
}

static void CheckHumanPractice() {
	using IsekaiSiegePractice::Case;
	using IsekaiSiegePractice::Round;
	using IsekaiSiegePractice::Sample;
	using IsekaiSiegePractice::Stage;
	CHECK(IsekaiSiegePractice::Parse(L"Guarded") == Case::Guarded);
	CHECK(IsekaiSiegePractice::Parse(L"Simulate") == Case::Off);
	Round trial;
	Sample sample{};
	trial.Observe(Case::Ram, sample);
	CHECK(trial.Current() == Stage::Preparing);
	sample.ready = sample.grounded = true;
	trial.Observe(Case::Ram, sample);
	CHECK(trial.Current() == Stage::Operate);
	sample.destroyed = true;
	trial.Observe(Case::Ram, sample);
	CHECK(trial.Current() == Stage::Opening);
	sample.openingPublished = true;
	// Merely appearing behind the gate, moving outside the centre, or
	// jumping across won't satisfy the ordered grounded crossing.
	sample.z = 1.0f;
	trial.Observe(Case::Ram, sample);
	CHECK(trial.Current() == Stage::Cross);
	sample.z = -1.0f;
	trial.Observe(Case::Ram, sample);
	sample.z = 1.0f;
	trial.Observe(Case::Ram, sample);
	CHECK(trial.Current() == Stage::Cross);
	sample.z = -1.0f;
	trial.Observe(Case::Ram, sample);
	sample.z = -.5f;
	sample.x = 1.25f;
	trial.Observe(Case::Ram, sample);
	sample.x = 0;
	for (float z : { 0.f, .5f, 1.f }) {
		sample.z = z;
		trial.Observe(Case::Ram, sample);
	}
	CHECK(trial.Current() == Stage::Cross);
	for (float z : { -1.f, -.5f, 0.f, .5f, 1.f }) {
		sample.z = z;
		trial.Observe(Case::Ram, sample);
	}
	CHECK(trial.Current() == Stage::Passed);
	Round wall;
	sample.openingPublished = sample.destroyed = false;
	sample.alive = false;
	wall.Observe(Case::Resonance, sample);
	CHECK(wall.Current() == Stage::Failed);
	Round brace;
	sample.alive = true;
	brace.Observe(Case::Blocked, sample);
	CHECK(brace.Current() == Stage::Operate);
	sample.braceContact = true;
	brace.Observe(Case::Blocked, sample);
	CHECK(brace.Current() == Stage::BlockConfirmed);
	Round brokenBrace;
	sample.destroyed = true;
	brokenBrace.Observe(Case::Blocked, sample);
	CHECK(brokenBrace.Current() == Stage::Failed);
	CHECK(Round{}.Current() == Stage::Preparing);
}

static void CheckCombinedPractice() {
	using namespace IsekaiSiegePractice;
	CHECK(Parse(L"Assault") == Case::Assault && IsAssault(Case::Garrison));
	CHECK(!IsAssault(Case::Ram));
	const auto readySample = [] {
		AssaultSample sample{};
		sample.gate.ready = sample.wall.ready = sample.onSharedFloor = sample.rosterValid = true;
		sample.gate.grounded = sample.wall.grounded = true;
		sample.defendersAlive = 2;
		return sample;
	};
	const auto pose = [](AssaultSample& sample, float x, float z) {
		sample.x = x;
		sample.z = sample.gate.z = sample.wall.z = z;
		sample.gate.x = x - kGateOffset;
		sample.wall.x = x - kWallOffset;
	};
	for (const auto route : { Route::Gate, Route::Wall }) {
		AssaultRound round;
		auto sample = readySample();
		pose(sample, 0, -5.6f);
		round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Choose && round.Remaining() == 2);
		auto& barrier = route == Route::Gate ? sample.gate : sample.wall;
		barrier.destroyed = true;
		round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Choose);
		barrier.openingPublished = true;
		pose(sample, 0, kCourtCenterZ); // a side walk is not a recorded crossing
		for (int i = 0; i < 40; ++i) round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Through && round.Through() == Route::None);
		auto ranged = round;
		auto shot = sample;
		pose(shot, 0, -2.0f);
		shot.defendersAlive = 0; // a real final hit through the opening, not occupation
		ranged.Observe(shot);
		CHECK(ranged.Current() == AssaultStage::Secured && ranged.Through() == Route::None && ranged.WinningRoute() == route);
		for (float z : { -1.0f, -.5f, 0.0f, .5f, 1.0f }) {
			pose(sample, route == Route::Gate ? kGateOffset : kWallOffset, z);
			round.Observe(sample);
		}
		CHECK(round.Current() == AssaultStage::Engaged && round.Through() == route);
		pose(sample, 3.6f, 5.0f);
		sample.defendersAlive = 1;
		for (int i = 0; i < 100; ++i) round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Engaged && round.Remaining() == 1);
		auto invalid = round;
		auto missing = sample;
		missing.rosterValid = false;
		missing.defendersAlive = 0;
		invalid.Observe(missing);
		CHECK(invalid.Current() == AssaultStage::Unavailable);
		auto trade = round;
		sample.defendersAlive = 0;
		sample.onSharedFloor = false;
		round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Secured && round.WinningRoute() == route && round.Remaining() == 0);
		sample.alive = false;
		round.Observe(sample);
		CHECK(round.Current() == AssaultStage::Secured);
		trade.Observe(sample);
		CHECK(trade.Current() == AssaultStage::Draw);
	}
	auto sample = readySample();
	AssaultRound repelled;
	sample.alive = false;
	repelled.Observe(sample);
	CHECK(repelled.Current() == AssaultStage::Repelled);
	AssaultRound invalid;
	sample.wall.fixtureFailed = true;
	invalid.Observe(sample);
	CHECK(invalid.Current() == AssaultStage::Unavailable);
	AssaultRound empty;
	sample = readySample();
	sample.defendersAlive = 0;
	empty.Observe(sample);
	CHECK(empty.Current() == AssaultStage::Unavailable);
}

static void CheckDefensePractice() {
	using namespace IsekaiSiegePractice;
	CHECK(Parse(L"Defense") == Case::Defense && HasCourt(Case::Defense) && !IsAssault(Case::Defense));
	DefenseRound round;
	DefenseSample sample{};
	sample.startRequested = true;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Preparing);
	sample.ready = true;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Briefing && round.Remaining() == 0);
	sample.defenderOnCourt = sample.rosterValid = true;
	sample.attackersAlive = 2;
	sample.startRequested = false;
	CHECK(!IsDefenseSettled(round.Current()));
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Briefing);
	sample.startRequested = true;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Engaged && round.Remaining() == 2);
	sample.startRequested = sample.defenderOnCourt = false;
	for (int i = 0; i < 100; ++i) round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Engaged); // leaving the old circle cannot lose
	auto invalid = round;
	auto empty = sample;
	empty.rosterValid = false;
	empty.attackersAlive = 0;
	invalid.Observe(empty);
	CHECK(invalid.Current() == DefenseStage::Unavailable);
	auto draw = round;
	auto fallen = round;
	sample.attackersAlive = 0;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Held && round.Remaining() == 0);
	sample.defenderAlive = false;
	draw.Observe(sample);
	CHECK(draw.Current() == DefenseStage::Draw);
	sample.attackersAlive = 1;
	fallen.Observe(sample);
	CHECK(fallen.Current() == DefenseStage::Fallen);
	DefenseRound failed;
	sample.defenderAlive = sample.defenderOnCourt = sample.startRequested = true;
	sample.attackersAlive = 0;
	failed.Observe(sample);
	CHECK(failed.Current() == DefenseStage::Unavailable);
	CHECK(DefenseRound{}.Current() == DefenseStage::Preparing);
}

static void CheckPracticeRotation() {
	using namespace IsekaiSiegePractice;
	CHECK(IsAssaultSettled(AssaultStage::Secured) && IsAssaultSettled(AssaultStage::Repelled));
	CHECK(!IsAssaultSettled(AssaultStage::Engaged) && !IsAssaultSettled(AssaultStage::Unavailable));
	CHECK(IsDefenseSettled(DefenseStage::Held) && IsDefenseSettled(DefenseStage::Fallen));
	CHECK(IsDefenseSettled(DefenseStage::Fallen) && IsDefenseSettled(DefenseStage::Draw));
	CHECK(!IsDefenseSettled(DefenseStage::Briefing) && !IsDefenseSettled(DefenseStage::Unavailable));
	for (const auto scenario : { Case::Garrison, Case::Defense }) {
		CHECK(RoundTransitionCode(scenario, true, true, 'R') == kRematchExit);
		CHECK(RoundTransitionCode(scenario, true, true, 'X') == kSwapSidesExit);
		CHECK(!RoundTransitionCode(scenario, true, true, 'E'));
		CHECK(!RoundTransitionCode(scenario, true, false, 'X'));
		CHECK(!RoundTransitionCode(scenario, false, true, 'R'));
	}
	for (const auto scenario : { Case::Off, Case::Ram, Case::Blocked, Case::Guarded, Case::Resonance })
		CHECK(!RoundTransitionCode(scenario, true, true, 'R') && !RoundTransitionCode(scenario, true, true, 'X'));
	CHECK(RoundTransitionCode(Case::Assault, true, true, 'R') == kRematchExit);
	CHECK(!RoundTransitionCode(Case::Assault, true, true, 'X'));
	CHECK(RoundTransitionCode(Case::Reserves, true, true, 'R') == kRematchExit);
	CHECK(!RoundTransitionCode(Case::Reserves, true, true, 'X'));
}

static void CheckFullRaidDeployment() {
	using namespace IsekaiSiegePractice;
	const auto scenario = Parse(L"Reserves"); // Legacy launcher token, not a timed reserve.
	CHECK(scenario == Case::Reserves && IsDefense(scenario));
	CHECK(DefenseRaidSize(Case::Defense) == 2 && DefenseRaidSize(scenario) == 4 && DefenseRaidSize(Case::Garrison) == 0);
	CHECK(RaidFootprintsClear(4, 0, kCourtCenterZ + .48f, .34f));
	CHECK(RaidFootprintsClear(2, kRaiderSites[2].x, kRaiderSites[2].z, .34f));
	CHECK(!RaidFootprintsClear(5, 0, kCourtCenterZ, .34f));
	CHECK(!RaidFootprintsClear(4, 0, kCourtCenterZ, 0.0f));
	for (std::size_t i = 0; i < kRaiderSites.size(); ++i) {
		const auto site = kRaiderSites[i];
		CHECK(InDrillCourt(site.x, 0, site.z) && site.z < kCourtCenterZ + .48f);
		CHECK(!RaidFootprintsClear(4, site.x, site.z, .34f));
		for (std::size_t j = 0; j < i; ++j)
			CHECK(CourtDistanceSquared(site, kRaiderSites[j]) >= .9f * .9f);
	}
	DefenseRound round;
	round.Reset(4);
	DefenseSample sample{};
	sample.ready = sample.defenderOnCourt = true;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Briefing && round.Deployed() == 0);
	auto partial = round;
	sample.startRequested = sample.rosterValid = true;
	sample.attackersAlive = 2;
	partial.Observe(sample);
	CHECK(partial.Current() == DefenseStage::Unavailable && partial.Deployed() == 0);
	sample.attackersAlive = 4;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Engaged && round.Deployed() == 4 && round.Remaining() == 4);
	sample.attackersAlive = 2;
	for (int i = 0; i < 160; ++i) round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Engaged && round.Deployed() == 4 && round.Remaining() == 2);
	auto lateSpawn = round;
	sample.attackersAlive = 3;
	lateSpawn.Observe(sample);
	CHECK(lateSpawn.Current() == DefenseStage::Unavailable);
	sample.attackersAlive = 0;
	round.Observe(sample);
	CHECK(round.Current() == DefenseStage::Held && round.Deployed() == 4 && round.Remaining() == 0);
	round.Reset(4);
	CHECK(round.Current() == DefenseStage::Preparing && round.Deployed() == 0);
}

static void CheckTwoLegTrial() {
	using namespace IsekaiSiegePractice;
	const auto attack = ParseTrial(Case::Garrison, L"Attack");
	const auto defense = ParseTrial(Case::Reserves, L"Wall");
	CHECK(attack.active && attack.attack == TrialResult::Pending);
	CHECK(defense.active && defense.attack == TrialResult::Wall);
	CHECK(ParseTrial(Case::Reserves, L"Gate").attack == TrialResult::Gate);
	CHECK(ParseTrial(Case::Reserves, L"Repelled").attack == TrialResult::Repelled);
	CHECK(ParseTrial(Case::Reserves, L"Timeout").attack == TrialResult::Timeout);
	CHECK(!ParseTrial(Case::Garrison, L"Gate").active);
	CHECK(!ParseTrial(Case::Reserves, L"Attack").active);
	CHECK(!ParseTrial(Case::Defense, L"Wall").active);
	CHECK(!ParseTrial(Case::Reserves, L"Held").active);
	CHECK(!ParseTrial(Case::Garrison, L"").active);
	CHECK(!TrialTransitionCode({}, false, TrialResult::Gate, kTrialAcceptKey));
	CHECK(!TrialTransitionCode({}, false, TrialResult::Pending, kTrialAbortKey));
	CHECK(!TrialTransitionCode(attack, false, TrialResult::Pending, kTrialAbortKey));
	CHECK(!TrialTransitionCode(attack, false, TrialResult::Pending, kTrialAcceptKey));
	CHECK(!TrialTransitionCode(attack, false, TrialResult::Gate, 'R'));
	CHECK(!TrialTransitionCode(attack, false, TrialResult::Gate, 'X'));
	CHECK(TrialTransitionCode(attack, false, TrialOutcome(AssaultStage::Secured, Route::Gate), kTrialAcceptKey) == kTrialGateExit);
	CHECK(TrialTransitionCode(attack, false, TrialOutcome(AssaultStage::Secured, Route::Wall), kTrialAcceptKey) == kTrialWallExit);
	CHECK(TrialTransitionCode(attack, false, TrialOutcome(AssaultStage::Secured, Route::None), kTrialAcceptKey) == kTrialUnavailableExit);
	CHECK(TrialTransitionCode(attack, false, TrialOutcome(AssaultStage::Repelled, Route::None), kTrialAcceptKey) == kTrialRepelledExit);
	CHECK(TrialTransitionCode(attack, false, TrialResult::Timeout, kTrialAcceptKey) == kTrialAttackTimeoutExit);
	CHECK(TrialTransitionCode(defense, true, TrialOutcome(DefenseStage::Held), kTrialAcceptKey) == kTrialHeldExit);
	CHECK(TrialTransitionCode(defense, true, TrialOutcome(DefenseStage::Fallen), 'R') == kTrialFallenExit + kTrialReplayOffset);
	CHECK(TrialResultCode(true, TrialOutcome(DefenseStage::Fallen)) == kTrialFallenExit);
	CHECK(TrialResultCode(true, TrialOutcome(DefenseStage::Draw)) == kTrialDrawExit);
	CHECK(TrialResultCode(true, TrialResult::Timeout) == kTrialDefenseTimeoutExit);
	CHECK(!TrialTransitionCode(defense, true, TrialOutcome(DefenseStage::Engaged), kTrialAcceptKey));
	CHECK(!TrialTransitionCode(defense, true, TrialOutcome(DefenseStage::Briefing), 'R'));
	CHECK(!TrialTransitionCode(defense, true, TrialOutcome(DefenseStage::Unavailable), 'R'));
	CHECK(!TrialTransitionCode(defense, true, TrialResult::Held, 'X'));
	CHECK(!TrialResultCode(true, TrialResult::Wall) && !TrialResultCode(false, TrialResult::Held));
	CHECK(IsAttackCredit(TrialResult::Gate) && IsAttackCredit(TrialResult::Wall) && !IsAttackCredit(TrialResult::Repelled));
	TrialClock clock;
	for (int i = 0; i < 2100; ++i) clock.Observe(true, false, .10f, TrialResult::Pending);
	CHECK(clock.Remaining(true) == kTrialDefenseSeconds && !clock.Finished());
	clock.Observe(true, true, (std::numeric_limits<float>::quiet_NaN)(), TrialResult::Pending);
	clock.Observe(true, true, -5.0f, TrialResult::Pending);
	CHECK(clock.Remaining(true) == kTrialDefenseSeconds);
	clock.Observe(true, true, 200.0f, TrialResult::Gate); // invalid side and unbounded time jump
	CHECK(std::fabs(clock.Remaining(true) - 119.9f) < .002f && !clock.Finished());
	for (int i = 1; i < 1199; ++i) clock.Observe(true, true, .10f, TrialResult::Pending);
	CHECK(clock.Remaining(true) > .09f && clock.Remaining(true) < .11f);
	auto succeedsOnBell = clock;
	succeedsOnBell.Observe(true, true, .1f, TrialResult::Held);
	CHECK(succeedsOnBell.Result() == TrialResult::Held);
	clock.Observe(true, true, .1f, TrialResult::Pending);
	CHECK(clock.Finished() && clock.Result() == TrialResult::Timeout);
	clock.Observe(true, true, 0, TrialResult::Held);
	CHECK(clock.Result() == TrialResult::Timeout);
	clock = {};
	CHECK(clock.Remaining(false) == kTrialAttackSeconds && !clock.Finished());
	clock.Observe(false, false, 0, TrialResult::Unavailable);
	CHECK(clock.Finished() && clock.Result() == TrialResult::Unavailable);
	clock = {};
	for (int i = 0; i < 1799; ++i) clock.Observe(false, true, .10f, TrialResult::Pending);
	CHECK(!clock.Finished() && clock.Remaining(false) > .09f && clock.Remaining(false) < .11f);
	clock.Observe(false, true, .1f, TrialResult::Pending);
	CHECK(clock.Result() == TrialResult::Timeout);

	// Link the actual court rules to the handoff codes. Samples here are test
	// inputs, not live position, collision, rendering or damage receipts.
	AssaultRound court;
	TrialClock attacking;
	AssaultSample assault{};
	assault.gate.ready = assault.wall.ready = assault.onSharedFloor = assault.rosterValid = true;
	assault.gate.grounded = assault.wall.grounded = true;
	assault.wall.destroyed = assault.wall.openingPublished = true;
	const auto stepAttack = [&](float x, float z, unsigned remaining) {
		assault.x = x;
		assault.z = assault.gate.z = assault.wall.z = z;
		assault.gate.x = x - kGateOffset;
		assault.wall.x = x - kWallOffset;
		assault.defendersAlive = remaining;
		court.Observe(assault);
		attacking.Observe(false, true, .1f, TrialOutcome(court.Current(), court.WinningRoute()));
	};
	for (float z : { -1.f, -.5f, 0.f, .5f, 1.f }) stepAttack(kWallOffset, z, 1);
	for (int i = 0; i < 20; ++i) stepAttack(0, kCourtCenterZ, 1);
	CHECK(court.Current() == AssaultStage::Engaged && !attacking.Finished());
	stepAttack(3.6f, 5.2f, 0);
	CHECK(TrialTransitionCode(attack, false, attacking.Result(), kTrialAcceptKey) == kTrialWallExit);
	DefenseRound hold;
	hold.Reset(4);
	TrialClock defending;
	DefenseSample raid{};
	raid.ready = raid.defenderOnCourt = raid.rosterValid = true;
	const auto stepDefense = [&] {
		hold.Observe(raid);
		defending.Observe(true, !hold.IsWaitingForStart(), .1f, TrialOutcome(hold.Current()));
	};
	stepDefense();
	CHECK(hold.Current() == DefenseStage::Briefing && defending.Remaining(true) == kTrialDefenseSeconds);
	raid.startRequested = true;
	raid.attackersAlive = 4;
	stepDefense();
	CHECK(hold.Deployed() == 4 && !defending.Finished());
	raid.startRequested = false;
	raid.attackersAlive = 2;
	stepDefense();
	CHECK(hold.Current() == DefenseStage::Engaged && !defending.Finished());
	raid.attackersAlive = 0;
	stepDefense();
	CHECK(TrialTransitionCode(defense, true, defending.Result(), 'R') == kTrialHeldExit + kTrialReplayOffset);
}

static void CheckCourtResponse() {
	using namespace IsekaiSiegePractice;
	{
		CourtDefenseDirector defense;
		Sample gate{}, wall{};
		gate.ready = wall.ready = gate.destroyed = wall.destroyed = true;
		CHECK(!defense.Observe(gate, wall, -3.f, Route::None, .1f));
		gate.openingPublished = true;
		CHECK(defense.Observe(gate, wall, 3.f, Route::None, .1f));
		CHECK(defense.Assigned() == Route::Gate);
		wall.openingPublished = true;
		for (int i = 0; i < 5; ++i) {
			CHECK(!defense.Observe(gate, wall, 3.f, Route::None, .1f));
			CHECK(!defense.Observe(gate, wall, -3.f, Route::None, .1f));
		}
		for (int i = 0; i < 7; ++i) CHECK(!defense.Observe(gate, wall, 3.f, Route::None, .1f));
		CHECK(defense.Observe(gate, wall, 3.f, Route::None, .1f) && defense.Assigned() == Route::Wall);
		wall.openingPublished = false;
		CHECK(defense.Observe(gate, wall, 3.f, Route::None, .1f) && defense.Assigned() == Route::Gate);
		gate.openingPublished = false;
		CHECK(defense.Observe(gate, wall, -3.f, Route::None, .1f) && defense.Assigned() == Route::None);
	}
	Sample gate{}, wall{};
	CourtResponse response;
	CHECK(response.Assigned() == Route::None);
	gate.ready = wall.ready = true;
	gate.openingPublished = true;
	CHECK(!response.Observe(gate, wall, -3.2f)); // presentation without actual destruction
	gate.destroyed = true;
	wall.fixtureFailed = true;
	CHECK(!response.Observe(gate, wall, -3.2f));
	wall.fixtureFailed = false;
	wall.ready = false;
	CHECK(!response.Observe(gate, wall, -3.2f));
	wall.ready = true;
	CHECK(response.Observe(gate, wall, -3.2f) && response.Assigned() == Route::Gate);
	wall.destroyed = wall.openingPublished = true;
	CHECK(!response.Observe(gate, wall, 3.2f) && response.Assigned() == Route::Gate);
	response = {};
	CHECK(response.Observe(gate, wall, 3.2f) && response.Assigned() == Route::Wall);
	response = {};
	gate.openingPublished = false;
	CHECK(response.Observe(gate, wall, -3.2f) && response.Assigned() == Route::Wall);
	response = {};
	wall.openingPublished = false;
	CHECK(!response.Observe(gate, wall, 0.0f));
	for (auto route : { Route::Gate, Route::Wall }) {
		const auto post = DrillInterceptPost(route);
		CHECK(InDrillCourt(post.x, 0, post.z));
		CHECK((post.x < 0) == (route == Route::Gate));
		CHECK(post.z > 2.0f);
	}
	CHECK(!InDrillCourt(kGateOffset, 0, 0));
	CHECK(!InDrillCourt(kWallOffset, 0, -1.0f));
	CHECK(!InDrillCourt(0, .65f, kCourtCenterZ));
	CHECK(DrillTargetInCourt(0, .65f, kCourtCenterZ));
	CHECK(!DrillTargetInCourt(0, 1.6f, kCourtCenterZ));
	CHECK(!DrillTargetInCourt(kGateOffset, .40f, 0.0f));
	const auto nan = (std::numeric_limits<float>::quiet_NaN)();
	CHECK(!InDrillCourt(nan, 0, kCourtCenterZ));

	// Same target distance, different roles. The attackers leave their post
	// without needing point ownership or an opponent in melee range.
	const auto post = kSentrySites[0];
	const CourtSite deep{ 5.6f, 5.0f }, close{ -2.45f, 2.45f }, outside{ -3.f, -2.f };
	for (auto roster : { CourtRoster::Raiders }) {
		CHECK(ChooseCourtIntent(roster, post, 0, post, deep, 0, true).order == CourtOrder::Combat);
		CHECK(ChooseCourtIntent(roster, post, 0, post, deep, .9f, true).order == CourtOrder::Combat);
		const auto edge = ChooseCourtIntent(roster, post, 0, post, outside, 0, true);
		CHECK(edge.order == CourtOrder::Station && edge.station.z > kCourtNearZ);
		CHECK(InDrillCourt(edge.station.x, 0.f, edge.station.z));
		CHECK(ChooseCourtIntent(roster, post, 0, post, deep, 0, false).order == CourtOrder::Station);
	}
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, post, 0, post, deep, 0, true).order == CourtOrder::Station);
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, post, 0, post, close, 0, true).order == CourtOrder::Combat);
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, close, 0, post, outside, 0, true).order == CourtOrder::Station);
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, close, 0, post, close, 0, false).order == CourtOrder::Station);
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, { nan, 0 }, 0, post, close, 0, true).order == CourtOrder::Inactive);
	CHECK(ChooseCourtIntent(CourtRoster::Sentries, { 6.6f, 6.2f }, 0, post, close, 0, true).order == CourtOrder::Station);
}

static void CheckMixedDrill() {
	using namespace IsekaiSiegePractice;
	CHECK(ParseTrialRoster({}, L"Mixed") == TrialRoster::Melee);
	const auto attacker = ParseTrial(Case::Garrison, L"Attack");
	const auto defender = ParseTrial(Case::Reserves, L"Repelled");
	CHECK(ParseTrialRoster(attacker, L"Mixed") == TrialRoster::Mixed);
	CHECK(ParseTrialRoster(defender, L"Mixed") == TrialRoster::Mixed);
	CHECK(ParseTrialRoster(attacker, L"") == TrialRoster::Melee);
	CHECK(ParseTrialRoster(attacker, L"mixed") == TrialRoster::Melee);
	CHECK(ParseTrialRoster(ParseTrial(Case::Defense, L"Wall"), L"Mixed") == TrialRoster::Melee);
	for (const auto roster : { CourtRoster::Sentries, CourtRoster::Raiders }) {
		CHECK(!UsesDrillArcher(TrialRoster::Melee, roster, 0) && !UsesDrillArcher(TrialRoster::Melee, roster, 1));
		CHECK(!UsesDrillArcher(TrialRoster::Mixed, roster, 0) && !UsesDrillArcher(TrialRoster::Mixed, roster, 2));
		CHECK(UsesDrillArcher(TrialRoster::Mixed, roster, 1) == (roster == CourtRoster::Sentries));
		CHECK(UsesDrillArcher(TrialRoster::Mixed, roster, 3) == (roster == CourtRoster::Raiders));
		CHECK(!UsesDrillArcher(TrialRoster::Melee, roster, 3));
	}
	const auto duty = [](bool post, bool here, bool target, float toPost, float speed, float range) {
		return ChooseDrillBowDuty(post, here, target, toPost * toPost, speed * speed, range * range);
	};
	CHECK(duty(false, true, true, 0, 0, 2) == DrillBowDuty::Off);
	CHECK(duty(true, false, true, 0, 0, 2) == DrillBowDuty::Off);
	CHECK(duty(true, true, false, 0, 0, 2) == DrillBowDuty::Station);
	CHECK(duty(true, true, true, .31f, 0, 2) == DrillBowDuty::Station);
	CHECK(duty(true, true, true, .18f, .28f, 2) == DrillBowDuty::Station);
	CHECK(duty(true, true, true, .18f, .05f, 2) == DrillBowDuty::Shoot);
	CHECK(duty(true, true, true, .18f, .05f, 1.30f) == DrillBowDuty::Station);
	CHECK(duty(true, true, true, .18f, .05f, 4.86f) == DrillBowDuty::Station);
	CHECK(duty(true, true, true, .18f, .05f, 4.70f) == DrillBowDuty::Shoot);
	CHECK(ChooseDrillBowDuty(true, true, true, 0, 0, (std::numeric_limits<float>::quiet_NaN)()) == DrillBowDuty::Station);
	CHECK(ChooseDrillBowDuty(true, true, true, -1, 0, 9) == DrillBowDuty::Station);
	for (const auto route : { Route::Gate, Route::Wall }) {
		const auto site = DrillBowPost(route);
		CHECK(site.z > 2.5f && InDrillCourt(site.x, 0, site.z));
		const float nearLane = route == Route::Gate ? kGateOffset : kWallOffset;
		const float farLane = route == Route::Gate ? kWallOffset : kGateOffset;
		const auto laneDistance = [site](float x) {
			const float dx = x - site.x, dz = 1.65f - site.z;
			return std::sqrt(dx * dx + dz * dz);
		};
		CHECK(duty(true, true, true, 0, 0, laneDistance(nearLane)) == DrillBowDuty::Shoot);
		CHECK(duty(true, true, true, 0, 0, laneDistance(farLane)) == DrillBowDuty::Station);
	}
}

static void CheckSoloTrialAndRecap() {
	using namespace IsekaiSiegePractice;
	const auto attacker = ParseTrial(Case::Garrison, L"SoloAttack");
	const auto defender = ParseTrial(Case::Reserves, L"SoloDefense");
	const auto fullAttack = ParseTrial(Case::Garrison, L"Attack");
	CHECK(attacker.active && attacker.SingleSide() && attacker.scope == TrialScope::SoloAttack);
	CHECK(defender.active && defender.SingleSide() && defender.scope == TrialScope::SoloDefense);
	CHECK(defender.attack == TrialResult::Pending && fullAttack.active && !fullAttack.SingleSide());
	CHECK(!ParseTrial(Case::Garrison, L"SoloDefense").active);
	CHECK(!ParseTrial(Case::Reserves, L"SoloAttack").active);
	CHECK(!ParseTrial(Case::Assault, L"SoloAttack").active);
	CHECK(!ParseTrial(Case::Defense, L"SoloDefense").active);
	CHECK(ParseTrialRoster(defender, L"Mixed") == TrialRoster::Mixed);
	CHECK(!TrialTransitionCode(attacker, false, TrialResult::Pending, 'R'));
	CHECK(!TrialTransitionCode(defender, true, TrialResult::Pending, kTrialAcceptKey));
	CHECK(!TrialTransitionCode(attacker, true, TrialResult::Held, 'R'));
	CHECK(!TrialTransitionCode(defender, false, TrialResult::Gate, kTrialAcceptKey));
	CHECK(!TrialTransitionCode(fullAttack, false, TrialResult::Gate, 'R'));
	CHECK(TrialTransitionCode(attacker, false, TrialResult::Gate, 'R') == kTrialGateExit + kTrialReplayOffset);
	CHECK(TrialTransitionCode(attacker, false, TrialResult::Repelled, kTrialAcceptKey) == kTrialRepelledExit);
	CHECK(TrialTransitionCode(defender, true, TrialResult::Fallen, 'R') == kTrialFallenExit + kTrialReplayOffset);
	CHECK(TrialTransitionCode(defender, true, TrialResult::Held, kTrialAcceptKey) == kTrialHeldExit);
	CHECK(!TrialTransitionCode(attacker, false, TrialResult::Unavailable, 'R'));
	CHECK(!TrialTransitionCode(defender, true, TrialResult::Pending, kTrialAbortKey));

	TrialDebrief recap;
	Sample gate{}, wall{};
	gate.ready = wall.ready = gate.destroyed = true;
	recap.ObserveAssault(gate, wall, -3.19f, Route::None);
	CHECK(recap.FirstOpening() == Route::None && recap.LastCrossing() == Route::None);
	gate.openingPublished = true;
	recap.ObserveAssault(gate, wall, -3.19f, Route::None);
	CHECK(recap.FirstOpening() == Route::Gate && recap.LastCrossing() == Route::None);
	wall.destroyed = wall.openingPublished = true;
	recap.ObserveAssault(gate, wall, 3.20f, Route::Wall);
	CHECK(recap.FirstOpening() == Route::Gate && recap.LastCrossing() == Route::Wall);
	recap.ObserveAssault(gate, wall, 3.20f, Route::None);
	CHECK(recap.FirstOpening() == Route::Gate && recap.LastCrossing() == Route::Wall);
	recap.ObserveAssault(gate, wall, -3.19f, Route::Gate);
	CHECK(recap.LastCrossing() == Route::Gate);
	recap = {};
	CHECK(recap.FirstOpening() == Route::None && recap.LastCrossing() == Route::None);

}

static void CheckTrialCeasefire() {
	using namespace IsekaiSiegePractice;
	const auto attack = ParseTrial(Case::Garrison, L"Attack");
	const auto defense = ParseTrial(Case::Reserves, L"Gate");
	const auto soloAttack = ParseTrial(Case::Garrison, L"SoloAttack");
	const auto soloDefense = ParseTrial(Case::Reserves, L"SoloDefense");
	CHECK(defense.attack == TrialResult::Gate); // prior score cannot freeze the new leg
	for (const auto entry : { attack, defense, soloAttack, soloDefense }) {
		CHECK(entry.active && TrialAllowsSimulation(entry, TrialResult::Pending));
		for (const auto verdict : { TrialResult::Gate, TrialResult::Wall, TrialResult::Repelled,
			TrialResult::Held, TrialResult::Fallen, TrialResult::Draw,
			TrialResult::Timeout, TrialResult::Unavailable, TrialResult::Withdrawn }) {
			CHECK(!TrialAllowsSimulation(entry, verdict));
			CHECK(TrialAllowsSimulation({}, verdict)); // legacy/campaign does not share the drill freeze
		}
	}
	TrialClock clock;
	clock.Observe(true, true, 0.0f, TrialResult::Fallen);
	CHECK(!TrialAllowsSimulation(soloDefense, clock.Result()));
	clock.Observe(true, true, 0.1f, TrialResult::Held);
	CHECK(clock.Result() == TrialResult::Fallen);
	CHECK(TrialTransitionCode(soloDefense, true, clock.Result(), kTrialAcceptKey) == kTrialFallenExit);
	CHECK(TrialTransitionCode(soloDefense, true, clock.Result(), 'R') == kTrialFallenExit + kTrialReplayOffset);
	CHECK(TrialTransitionCode(soloDefense, true, clock.Result(), kTrialAbortKey) == kTrialAbortExit);
	clock = {}; // a fresh leg has no retained verdict, including when its entry carries an attack score
	CHECK(TrialAllowsSimulation(defense, clock.Result()));
}

static void CheckTrialWithdrawal() {
	using namespace IsekaiSiegePractice;
	TrialWithdrawalPrompt prompt;
	CHECK(!prompt.Update(.01f, 0, true) && !prompt.Armed());
	CHECK(!prompt.Update(.01f, kTrialAbortKey, false) && !prompt.Armed()); // another window/panel cannot arm
	CHECK(!prompt.Update(.01f, kTrialAbortKey, true) && prompt.Armed());
	CHECK(!prompt.Update(.10f, 0, true) && prompt.Armed()); // keeping the key held has no fresh edge
	CHECK(!prompt.Update(.10f, kTrialCancelKey, true) && !prompt.Armed());
	CHECK(!prompt.Update(.01f, kTrialAbortKey, true) && prompt.Armed());
	CHECK(!prompt.Update(.10f, 0, false) && !prompt.Armed()); // focus loss cancels
	CHECK(!prompt.Update(.10f, kTrialAbortKey, true) && prompt.Armed());
	CHECK(!prompt.Update(3.01f, kTrialAbortKey, true) && prompt.Armed()); // expired prompt re-arms, not confirms
	CHECK(prompt.Update(.20f, kTrialAbortKey, true) && !prompt.Armed());
	CHECK(!prompt.Update(.10f, kTrialAbortKey, true) && prompt.Armed());
	CHECK(!prompt.Update((std::numeric_limits<float>::quiet_NaN)(), kTrialAbortKey, true) && !prompt.Armed());
	const auto attack = ParseTrial(Case::Garrison, L"Attack");
	const auto defense = ParseTrial(Case::Reserves, L"Wall");
	TrialClock clock;
	clock.Observe(true, true, .1f, TrialResult::Pending);
	const auto elapsedRemaining = clock.Remaining(true);
	CHECK(clock.Withdraw() && clock.Finished() && clock.Result() == TrialResult::Withdrawn);
	CHECK(!clock.Withdraw() && !TrialAllowsSimulation(defense, clock.Result()));
	clock.Observe(true, true, .1f, TrialResult::Held);
	CHECK(clock.Remaining(true) == elapsedRemaining && clock.Result() == TrialResult::Withdrawn);
	CHECK(TrialResultCode(true, TrialResult::Withdrawn) == 0 && !IsAttackCredit(TrialResult::Withdrawn));
	CHECK(TrialTransitionCode(attack, false, clock.Result(), 'R') == kTrialRetryLegExit);
	CHECK(TrialTransitionCode(defense, true, clock.Result(), 'R') == kTrialRetryLegExit && defense.attack == TrialResult::Wall);
	CHECK(TrialTransitionCode(defense, true, clock.Result(), kTrialAcceptKey) == kTrialAbortExit);
	CHECK(!TrialTransitionCode(defense, true, clock.Result(), kTrialCancelKey));
	CHECK(!TrialTransitionCode({}, true, clock.Result(), 'R'));
	const auto soloDefense = ParseTrial(Case::Reserves, L"SoloDefense");
	CHECK(TrialTransitionCode(soloDefense, true, clock.Result(), 'R') == kTrialRetryLegExit);
	CHECK(!TrialTransitionCode(soloDefense, false, clock.Result(), 'R'));
	clock = {};
	clock.Observe(true, true, .0f, TrialResult::Held);
	CHECK(!clock.Withdraw() && clock.Result() == TrialResult::Held); // natural result is never overwritten
}

static void CheckDrillQuivers() {
	using namespace IsekaiSiegePractice;
	CombatArrowQuiver oldBow;
	CHECK(!oldBow.Limited() && oldBow.HasArrow());
	CHECK(oldBow.CommitRelease(false) && oldBow.HasArrow());
	CHECK(!oldBow.CommitRelease(true));
	CombatArrowQuiver player(kMixedPlayerArrows);
	CombatArrowQuiver archer(kMixedArcherArrows);
	CHECK(player.Limited() && player.Capacity() == 8 && player.Remaining() == 8);
	CHECK(archer.Capacity() == 7 && archer.Remaining() == 7);
	CHECK(player.HasArrow() && player.HasArrow() && player.Remaining() == 8); // aim and cancel do not spend
	for (unsigned remaining = 8; remaining > 0; --remaining) {
		CHECK(player.HasArrow() && player.CommitRelease(false));
		CHECK(!player.CommitRelease(true) && player.Remaining() == remaining - 1);
	}
	CHECK(!player.HasArrow() && !player.CommitRelease(false) && player.Remaining() == 0);
	CHECK(archer.Remaining() == 7); // actor-local, never linked to player
	for (unsigned shot = 0; shot < kMixedArcherArrows; ++shot) {
		CHECK(!DrillArcherCanDrawSword(true, true, true, archer.HasArrow()));
		CHECK(archer.CommitRelease(false));
	}
	CHECK(!DrillArcherCanDrawSword(true, true, false, archer.HasArrow())); // last shot still recovering
	CHECK(!DrillArcherCanDrawSword(false, true, true, archer.HasArrow())); // no switch outside court
	CHECK(DrillArcherCanDrawSword(true, true, true, archer.HasArrow()));
	CHECK(!DrillArcherCanDrawSword(true, false, true, archer.HasArrow())); // no second transition
	CHECK(DrillArcherCanDrawSword(true, true, true, true, true)); // pressed at close range with ammo
	CHECK(!DrillArcherCanDrawSword(true, true, false, true, true)); // never while drawing/recovering
	const CombatArrowQuiver newRound(kMixedPlayerArrows);
	CHECK(newRound.Remaining() == 8 && player.Remaining() == 0);
}

static void CheckCharacterShields() {
	using namespace CharacterShieldDefense;
	CHECK(ChoosePracticeGuardKey(std::array<int, 3>{'W', 'E', 'Q'}) == 'F');
	CHECK(ChoosePracticeGuardKey(std::array<int, 3>{'W', 'F', 'V'}) == 'B');
	CHECK(ChoosePracticeGuardKey(std::array<int, 8>{'F', 'V', 'B', 'N', 'U', 'C', 'T', 'Y'}) == 0);
	CHECK(PracticePlayerIntent(true, true, true, false));
	CHECK(!PracticePlayerIntent(false, true, true, false)); // ordinary game, no trial kit
	CHECK(!PracticePlayerIntent(true, false, true, false)); // released
	CHECK(!PracticePlayerIntent(true, true, false, false)); // menu, tool or no control
	CHECK(!PracticePlayerIntent(true, true, true, true)); // attack, dodge or jump wins
	CHECK(PracticePlayerReady(true, 1, true));
	CHECK(!PracticePlayerReady(false, 1, true));
	CHECK(!PracticePlayerReady(true, 2, true)); // bow equipped
	CHECK(!PracticePlayerReady(true, 1, false)); // airborne
	// An ordinary admitted siege can guard without setting legacy practice
	// equipment or gaining permission in staging, return or a later visit.
	for (const bool oldPractice : {false,true})
		for (const bool scoped : {false,true})
			for (const std::uint64_t active : {0u,14u,15u})
				for (const std::uint64_t issued : {0u,14u,15u})
					CHECK(PlayerGuardAuthorized(oldPractice,scoped,active,issued) ==
						(oldPractice || (scoped && active && active==issued)));
	const State campaign{36.f,0.f,.12f};
	const auto unequipped=FreshArenaShield(campaign,false);
	CHECK(unequipped.maximum==campaign.maximum && unequipped.remaining==campaign.remaining &&
		unequipped.contactPulse==campaign.contactPulse);
	auto roundShield=FreshArenaShield(campaign,true);
	CHECK(roundShield.maximum==36.f && roundShield.remaining==36.f && roundShield.contactPulse==0.f);
	CHECK(FreshArenaShield({},true).remaining==kStandardDurability);
	CHECK(!CanRaise(roundShield,false,PlayerGuardAuthorized(false,true,14,14),true,true));
	CHECK(CanRaise(roundShield,true,PlayerGuardAuthorized(false,true,14,14),true,true));
	CHECK(!CanRaise(roundShield,true,PlayerGuardAuthorized(false,true,15,14),true,true));
	CHECK(Intercept(roundShield,true,true,36.f).broke && !CanRaise(roundShield,true,true,true,true));
	CHECK(Broken(campaign) && campaign.contactPulse==.12f); // fighting never spent the return snapshot
	CHECK(FreshArenaShield(campaign,true).remaining==36.f); // same/opposite side starts a new shield state
	auto shield = Standard();
	CHECK(CanRaise(shield, true, true, true, true));
	CHECK(!CanRaise(shield, false, true, true, true));
	CHECK(!CanRaise(shield, true, false, true, true));
	CHECK(!CanRaise(shield, true, true, false, true)); // attacking/recovering
	CHECK(!CanRaise(shield, true, true, true, false)); // hit stunned/airborne
	CHECK(IsFrontal(0, 1, 0, 5));
	CHECK(IsFrontal(4, 0, 7, 0)); // rotated actor and non-unit vectors
	CHECK(IsFrontal(0, 1, -1, 1) && IsFrontal(0, 1, 1, 1));
	CHECK(!IsFrontal(0, 1, 1, .5f));
	CHECK(!IsFrontal(0, 1, 5, 0));
	CHECK(!IsFrontal(0, 1, 0, -3));
	CHECK(!IsFrontal(0, 1, 0, 0));
	CHECK(!IsFrontal(0, 0, 0, 1));
	const float nan = (std::numeric_limits<float>::quiet_NaN)();
	CHECK(!IsFrontal(nan, 1, 0, 1));
	CHECK(!Intercept(shield, true, true, nan).Blocked());
	CHECK(!Intercept(shield, true, true, 0.0f).Blocked());
	CHECK(!Intercept(shield, false, true, 12.0f).Blocked());
	CHECK(!Intercept(shield, true, false, 12.0f).Blocked() && shield.remaining == kStandardDurability);
	const auto first = Intercept(shield, true, true, 20.0f);
	CHECK(first.FullyBlocked() && !first.broke && first.absorbed == 20.f);
	CHECK(shield.remaining == 32.0f && shield.contactPulse == kContactPulseSeconds);
	const auto overshoot = Intercept(shield, true, true, 40.f);
	CHECK(overshoot.Blocked() && !overshoot.FullyBlocked() && overshoot.broke);
	CHECK(overshoot.absorbed == 32.f && overshoot.bodyDamage == 8.f && Broken(shield));
	CHECK(!CanRaise(shield, true, true, true, true));
	CHECK(Intercept(shield, true, true, 22.f).bodyDamage == 22.f && !Intercept(shield, true, true, 22.f).Blocked());
	shield = Standard(); // fresh actor in a new leg
	const auto exact = Intercept(shield, true, true, kStandardDurability);
	CHECK(exact.FullyBlocked() && exact.broke && Broken(shield));
	CHECK(!Broken({})); // unarmed actors are not treated as having lost equipment
}

static void CheckFirstArrowShieldContact() {
	using namespace CharacterShieldDefense;
	CHECK(PlateShapeForEquipment(kEquipmentBit) == PlateShape::Standard);
	CHECK(PlateShapeForEquipment(kEquipmentBit | kTimberFinishEquipmentBit) == PlateShape::Timber);
	struct Vec { float x, y, z; };
	const auto verticalShot = [](float x, float y, PlateShape shape, float radius = 0.0f) {
		return SweepPlate(Vec{ x, y, 1.f }, Vec{ x, y, -1.f }, radius, shape);
	};
	const auto center = verticalShot(0.f, .15f, PlateShape::Standard);
	CHECK(center.hit && std::fabs(center.t - .4225f) < 0.0001f); // visible boss, not the panel behind it
	CHECK(verticalShot(.275f, .18f, PlateShape::Standard).hit); // rim even with no body candidate
	CHECK(verticalShot(-.298f, -.20f, PlateShape::Standard).hit); // visible left wedge outside the old taper
	CHECK(!verticalShot(-.326f, -.20f, PlateShape::Standard).hit);
	CHECK(!verticalShot(.33f, .18f, PlateShape::Standard).hit);
	CHECK(verticalShot(.30f, .18f, PlateShape::Standard, .015f).hit);
	CHECK(!verticalShot(0.f, .52f, PlateShape::Standard, .025f).hit);
	CHECK(verticalShot(.045f, -.30f, PlateShape::Standard).hit);
	CHECK(!verticalShot(.07f, -.30f, PlateShape::Standard).hit);
	CHECK(!verticalShot(.17f, -.30f, PlateShape::Standard).hit);
	CHECK(!verticalShot(.245f, 0.f, PlateShape::Timber).hit);
	CHECK(!verticalShot(.20f, .29f, PlateShape::Timber).hit); // shorter side plank
	CHECK(verticalShot(.04f, .29f, PlateShape::Timber).hit); // taller center plank
	CHECK(verticalShot(0.f, .20f, PlateShape::Timber).hit);
	CHECK(!SweepPlate(Vec{ 0.f, .15f, -1.f }, Vec{ 0.f, .15f, 1.f }, 0.f, PlateShape::Standard).hit);
	CHECK(!SweepPlate(Vec{ 0.f, .15f, 1.f }, Vec{ 0.f, .15f, .4f }, 0.f, PlateShape::Standard).hit);
	CHECK(!SweepPlate(Vec{ -1.f, .15f, .1f }, Vec{ 1.f, .15f, .1f }, .025f, PlateShape::Standard).hit);
	CHECK(!SweepPlate(Vec{ 0.f, .15f, 1.0f }, Vec{ 0.f, .15f, -1.f }, -1.f, PlateShape::Standard).hit);
	CHECK(PlateFirst(center, 1.0001f)); // shot misses body, no wall
	CHECK(PlateFirst(center, .65f));   // body or wall beyond the shield
	CHECK(!PlateFirst(center, .40f));  // obstruction or another actor is earlier
	CHECK(!PlateFirst(center, center.t)); // tied: established world/body contact wins
	CHECK(!PlateFirst({}, 1.0001f));
	auto shield = Standard();
	const auto arrow = InterceptAtPlate(shield, shield.remaining + 17.f);
	CHECK(arrow.broke && arrow.FullyBlocked() && arrow.absorbed == kStandardDurability);
	CHECK(!CanRaise(shield, true, true, true, true));
	shield = Standard();
	CHECK(InterceptAtPlate(shield, 18.f).FullyBlocked() && shield.remaining == 34.f);
	CHECK(!InterceptAtPlate(shield, (std::numeric_limits<float>::infinity)()).Blocked() && shield.remaining == 34.f);
}

static void CheckFirstMeleeShieldContact() {
	using namespace CharacterShieldDefense;
	using namespace CombatSweepMath;
	struct Vec { float x, y, z; };
	const Vec oldBase{ -.09f, .15f, 1.f }, oldTip{ .09f, .15f, 1.f };
	const Vec newBase{ -.09f, .15f, -1.f }, newTip{ .09f, .15f, -1.f };
	const auto plate = SweepBladePlate(oldBase, oldTip, newBase, newTip, .015f, PlateShape::Standard);
	CHECK(plate.hit && std::fabs(plate.t - .415f) < .0001f && std::fabs(plate.point.z - .170f) < .0001f);
	const auto bodyAt = [&](float z) {
		return FirstSweptBladeContact(Subtract(oldBase, Vec{ 0, 0, z }), Subtract(oldTip, Vec{ 0, 0, z }),
			Subtract(newBase, Vec{ 0, 0, z }), Subtract(newTip, Vec{ 0, 0, z }), .015f,
			AxisAlignedBoxPlanes(Vec{ .22f, .42f, .18f }));
	};
	const auto lateBody = bodyAt(-.35f), earlyBody = bodyAt(.06f);
	CHECK(lateBody.hit && PlateFirst({ plate.hit, plate.t }, lateBody.t));
	CHECK(earlyBody.hit && !PlateFirst({ plate.hit, plate.t }, earlyBody.t));
	CHECK(!PlateFirst({ plate.hit, plate.t }, plate.t)); // body/plate tie
	CHECK(MeleePlateFirst({ true, 0.f }, 0.f, true)); // frontal shield/own broad hurtbox initial overlap
	CHECK(!MeleePlateFirst({ true, 0.f }, 0.f, false)); // no rear tie exception
	CHECK(!MeleePlateFirst({}, 0.f, true)); // no magical protection outside geometry
	CHECK(!MeleePlateFirst({ true, .4f }, .3f, true)); // real earlier body hit
	const auto sideSwipe = [](float y) {
		return SweepBladePlate(Vec{ -1.f, y, .03f }, Vec{ -1.f, y+.08f, .03f },
			Vec{ 1.f, y, .03f }, Vec{ 1.f, y+.08f, .03f }, .01f, PlateShape::Standard);
	};
	const auto lateral = sideSwipe(.13f);
	CHECK(lateral.hit && lateral.t > .34f && lateral.t < .355f && lateral.point.x < -.28f);
	CHECK(!sideSwipe(.49f).hit); // clear shoulder height; do not cone-block
	CHECK(SweepBladePlate(Vec{.275f,.15f,1}, Vec{.279f,.20f,1},
		Vec{.275f,.15f,-1}, Vec{.279f,.20f,-1}, 0.f, PlateShape::Standard).hit); // rim only
	CHECK(!SweepBladePlate(Vec{.19f,-.36f,1}, Vec{.20f,-.35f,1},
		Vec{.19f,-.36f,-1}, Vec{.20f,-.35f,-1}, 0.f, PlateShape::Standard).hit); // narrow tip
	const auto edgeHit = SweepBladePlate(Vec{-.298f,-.20f,.6f}, Vec{-.297f,-.18f,.6f},
		Vec{-.298f,-.20f,-.5f}, Vec{-.297f,-.18f,-.5f}, 0.f, PlateShape::Standard);
	CHECK(edgeHit.hit);
	std::array<MeleeContactOrder, 4> unordered{{{.9f,false},{edgeHit.t,true},{.2f,false},{1.4f,false}}};
	std::sort(unordered.begin(), unordered.end(), EarlierMeleeContact);
	CHECK(unordered[0].time == .2f && !unordered[0].plate && unordered[1].plate && unordered[2].time == .9f);
	CHECK(EarlierMeleeContact({.2f,false},{.2f,true}) && !EarlierMeleeContact({.2f,true},{.2f,false}));
	CHECK(!SweepBladePlate(oldBase, oldTip, newBase, newTip, -1.f, PlateShape::Standard).hit);
	CHECK(SweepBladePlate(Vec{-.1f,.15f,.03f}, Vec{.1f,.15f,.03f},
		Vec{-.1f,.15f,.03f}, Vec{.1f,.15f,.03f}, 0.f, PlateShape::Standard).t == 0.f);
	// Timed contact is used only to order an already valid native body hit.
	// Compare it independently with the original SAT path on non-boundary sweeps.
	unsigned seed = 0xab52d351u;
	const auto coordinate = [&] { seed = seed * 1664525u + 1013904223u; return ((seed >> 16u) / 32768.f - 1.f) * 1.4f; };
	const auto point = [&] { return Vec{ coordinate(), coordinate(), coordinate() }; };
	const Vec half{ .25f, .39f, .30f };
	unsigned hits = 0, misses = 0;
	for (int i = 0; i < 160; ++i) {
		const auto a = point(), b = point(), c = point(), d = point();
		const auto timed = FirstSweptBladeContact(a, b, c, d, .018f, AxisAlignedBoxPlanes(half));
		CHECK(timed.hit == SweptBladeAabb(a, b, c, d, .018f, Vec{}, half));
		if (timed.hit) {
			++hits;
			CHECK(timed.t >= 0.f && timed.t <= 1.f);
		} else ++misses;
	}
	CHECK(hits > 0 && misses > 0);
}

static void CheckForgivingRaisedGuard() {
	using namespace CharacterShieldDefense;
	struct Vec { float x, y, z; };
	const auto standard = RaisedGuardVolume(PlateShape::Standard);
	CHECK(standard.half.x * 2.f > 1.0f && standard.half.y * 2.f > 1.1f && standard.half.z * 2.f > .60f);
	const float x = standard.half.x + std::fabs(standard.center.x);
	const float y = standard.half.y + std::fabs(standard.center.y);
	const float z = standard.half.z + std::fabs(standard.center.z);
	CHECK(x*x+y*y+z*z < kGuardLocalBoundRadiusMeters*kGuardLocalBoundRadiusMeters);
	CHECK(IsFrontal(0, 1, .6f, 1.f) && !IsFrontal(0, 1, 1.f, .35f) && !IsFrontal(0, 1, 0, -1.f));
	const auto incoming = SweepGuardVolume(Vec{.43f,.18f,1.f}, Vec{.43f,.18f,-.6f}, 0.f, PlateShape::Standard);
	CHECK(incoming.hit && !SweepPlate(Vec{.43f,.18f,1.f}, Vec{.43f,.18f,-.6f}, 0.f, PlateShape::Standard).hit);
	CHECK(PlateFirst(incoming, .75f) && !PlateFirst(incoming, .2f)); // wall earlier still blocks
	const auto guardBlade = SweepBladeGuard(Vec{.43f,.18f,.80f}, Vec{.43f,.27f,.8f},
		Vec{.43f,.18f,-.5f}, Vec{.43f,.27f,-.5f}, .015f, PlateShape::Standard);
	CHECK(guardBlade.hit);
	const auto alreadyBehind = SweepBladeGuard(Vec{.18f,.24f,-.45f}, Vec{.18f,.24f,-.70f},
		Vec{.18f,.24f,-.55f}, Vec{.18f,.24f,-.85f}, .015f, PlateShape::Standard);
	CHECK(!alreadyBehind.hit); // later active poses alone never cross the shield
	CHECK(SweepGuardVolume(Vec{.18f,.24f,1.f}, Vec{.18f,.24f,-.53f}, .015f, PlateShape::Standard).hit);
	CHECK(SweepGuardVolume(Vec{.18f,.24f,.10f}, Vec{.18f,.24f,-.53f}, .015f, PlateShape::Standard).hit); // very close
	CHECK(!SweepGuardVolume(Vec{.18f,.24f,-.45f}, Vec{.18f,.24f,-.53f}, .015f, PlateShape::Standard).hit); // source behind
	CHECK(!SweepGuardVolume(Vec{.18f,.68f,1.f}, Vec{.18f,.68f,-.53f}, .015f, PlateShape::Standard).hit); // over guard
	CHECK(!SweepGuardVolume(Vec{.60f,.24f,1.f}, Vec{.60f,.24f,-.53f}, .015f, PlateShape::Standard).hit); // alongside
	CHECK(!SweepGuardVolume(Vec{.50f,.24f,1.f}, Vec{.50f,.24f,-.53f}, .015f, PlateShape::Timber).hit);
}

static void CheckShieldTargetReadout() {
	using namespace CombatShieldHud;
	auto shield = CharacterShieldDefense::Standard();
	auto view = Project(shield, true, true, true, false);
	CHECK(view.Visible() && view.stance == Stance::Raised && view.hasDurability && view.durability == 1.f);
	CHECK(!view.recentPlayerBlock && CardExtension(view) == kCardExtraHeight);
	const auto whileAttacking = Project(shield, true, true, false, false);
	CHECK(whileAttacking.stance == Stance::Lowered && whileAttacking.durability == view.durability);
	CharacterShieldDefense::InterceptAtPlate(shield, 26.f);
	view = Project(shield, true, true, true, true);
	CHECK(view.recentPlayerBlock && view.durability == .50f && view.stance == Stance::Raised);
	CHECK(!Project(shield, true, true, true, false).recentPlayerBlock); // third-party or expired contact
	CHECK(Project(shield, true, true, false, true).stance == Stance::Lowered);
	const auto unlocked = Project(shield, false, true, true, true); // unlock, defeat or recap
	CHECK(!unlocked.Visible() && !unlocked.recentPlayerBlock && CardExtension(unlocked) == 0.f);
	CHECK(!Project(shield, true, false, true, true).Visible()); // never copy a prior target's shield to an archer
	CharacterShieldDefense::InterceptAtPlate(shield, 99.f);
	view = Project(shield, true, true, true, true);
	CHECK(view.stance == Stance::Broken && view.hasDurability && view.durability == 0.f && !view.recentPlayerBlock);
	const auto fresh = Project(CharacterShieldDefense::Standard(), true, true, true, false);
	CHECK(fresh.stance == Stance::Raised && fresh.durability == 1.f && !fresh.recentPlayerBlock);
	const auto notInitialized = Project({}, true, true, true, true);
	CHECK(notInitialized.stance == Stance::Lowered && !notInitialized.hasDurability && !notInitialized.recentPlayerBlock);
	shield = CharacterShieldDefense::Standard();
	shield.remaining = (std::numeric_limits<float>::quiet_NaN)();
	CHECK(!Project(shield, true, true, true, true).hasDurability);
	shield.remaining = shield.maximum * 2.f;
	CHECK(Project(shield, true, true, true, false).durability == 1.f);
	CHECK(kBlockSparkSeconds < CharacterShieldDefense::kContactNoticeSeconds &&
		kBreakSparkSeconds < CharacterShieldDefense::kContactNoticeSeconds);
}

int main() {
	CheckDefenseBallista();
	CheckDefenseArc();
	CheckHumanPractice();
	CheckCombinedPractice();
	CheckDefensePractice();
	CheckPracticeRotation();
	CheckFullRaidDeployment();
	CheckTwoLegTrial();
	CheckCourtResponse();
	CheckMixedDrill();
	CheckSoloTrialAndRecap();
	CheckTrialCeasefire();
	CheckTrialWithdrawal();
	CheckDrillQuivers();
	CheckCharacterShields();
	CheckFirstArrowShieldContact();
	CheckFirstMeleeShieldContact();
	CheckForgivingRaisedGuard();
	CheckShieldTargetReadout();
	EngineCycle use;
	CHECK(!use.Begin(0, 1));
	CHECK(use.Begin(.74f, 1.15f));
	CHECK(!use.Begin(.1f, .1f));
	CHECK(use.Advance(.3f, true) == EngineCue::None && use.Charge() > 0);
	CHECK(use.Advance(.6f, false) == EngineCue::Interrupted);
	CHECK(use.Advance(10, true) == EngineCue::None);
	CHECK(use.Begin(.74f, 1.15f));
	CHECK(use.Advance((std::numeric_limits<float>::quiet_NaN)(), true) == EngineCue::None && use.Charge() == 0);
	CHECK(use.Advance(.75f, true) == EngineCue::Release && use.Phase() == EnginePhase::Recovering);
	CHECK(!use.Begin(.74f, 1.15f));
	CHECK(use.Advance(.8f, true) == EngineCue::None && use.Phase() == EnginePhase::Recovering);
	CHECK(use.Advance(.4f, true) == EngineCue::None && use.Phase() == EnginePhase::Ready);
	CHECK(use.Begin(.74f, 1.15f));

	StrokeSequence strokes;
	CHECK(!strokes.Consume(0));
	CHECK(strokes.Consume(2));
	CHECK(!strokes.Consume(2));
	CHECK(!strokes.Consume(1));
	CHECK(strokes.Consume(3));
	StrokeSequence replacement;
	CHECK(replacement.Consume(1));

	const Definition town{12, {9, 1}, {{{1, 1}, BarrierKind::Gate}, {{2, 1}, BarrierKind::Wall}},
		{1, 2}, 3, 12, 12, std::nullopt};
	auto castle = town;
	castle.round = 13;
	castle.lanes.push_back({{3, 1}, BarrierKind::Gate});
	castle.waysToObjective = {5, 6}; // shared inner gate plus either outer approach
	castle.campaign = CampaignAnchor{4, 5, 6, 22};

	// This fabricates domain inputs only, never native evidence or map admission.
	const auto feed = [](Round& round, const Definition& d, std::uint64_t step, LaneMask physical,
		LaneMask evidence, Occupancy o, int error = 0, std::uint64_t wrongRound = 0) {
		std::vector<LaneObservation> observations;
		for (std::size_t i = 0; i < d.lanes.size(); ++i) {
			const LaneMask lane = LaneMask{1} << i;
			observations.push_back({d.lanes[i].barrier, step, 7, evidence & lane ? 7u : 6u,
				7, (physical & lane) != 0, true, true});
		}
		if (error == 1) ++observations.back().barrier.generation;
		if (error == 2) observations.front().observedPhysicsStep = step - 1;
		if (error == 3) observations.front().navigationConnected = false;
		if (error == 4) observations.front().supportAndClearanceBothWays = false;
		if (error == 5) ++observations.front().navigationRevision;
		return round.Observe({wrongRound ? wrongRound : d.round, step, observations, o});
	};
	const Occupancy inside{2, 0, town.objective, 7, 6};
	auto disputed = inside;
	disputed.defendersPresent = 1;
	auto nobody = inside;
	nobody.attackersPresent = 0;

	Round market(town);
	CHECK(market.Valid());
	CHECK(feed(market, town, 1, 0, 3, inside));
	CHECK(market.State().holdSteps == 0);
	CHECK(feed(market, town, 2, 1, 0, inside)); // Physically open, stale clearance.
	CHECK(market.State().traversableLanes == 0 && market.State().holdSteps == 0);
	for (int err = 2; err <= 5; ++err) {
		CHECK(feed(market, town, 1 + err, 1, 1, inside, err));
		CHECK(market.State().traversableLanes == 0 && market.State().holdSteps == 0);
	}
	CHECK(feed(market, town, 7, 1, 1, inside));
	CHECK(market.State().traversableLanes == 1 && market.State().holdSteps == 1);
	CHECK(!feed(market, town, 7, 1, 1, inside)); // duplicate
	CHECK(!feed(market, town, 8, 1, 1, inside, 0, 11)); // previous round
	CHECK(market.State().physicsStep == 7 && market.State().holdSteps == 1);
	CHECK(feed(market, town, 8, 1, 1, disputed));
	CHECK(market.State().holdSteps == 0);
	CHECK(feed(market, town, 9, 1, 1, nobody));
	CHECK(market.State().holdSteps == 0);
	CHECK(feed(market, town, 10, 1, 1, inside));
	CHECK(!feed(market, town, 11, 3, 3, inside, 1)); // recycled actor ID != same entity
	CHECK(market.State().traversableLanes == 0 && market.State().holdSteps == 0);
	CHECK(feed(market, town, 12, 1, 1, inside));
	CHECK(feed(market, town, 13, 2, 2, inside));
	CHECK(market.State().holdSteps == 1);
	CHECK(feed(market, town, 15, 2, 2, inside)); // missing fixed step breaks hold
	CHECK(market.State().holdSteps == 0);
	for (std::uint64_t step = 16; step < 19; ++step) CHECK(feed(market, town, step, 2, 2, inside));
	CHECK(market.State().finish == Finish::Captured && market.State().traversableLanes == 0);
	CHECK(!market.Result()); // Arena victory never produces campaign write intent.
	CHECK(!market.Withdraw(town.round, Side::Attackers));

	Round keep(castle);
	CHECK(feed(keep, castle, 1, 3, 3, inside)); // open outer ring is not enough
	CHECK(keep.State().holdSteps == 0 && !keep.Result());
	CHECK(feed(keep, castle, 2, 7, 7, inside));
	CHECK(feed(keep, castle, 3, 5, 5, inside));
	CHECK(feed(keep, castle, 4, 6, 6, inside));
	CHECK(keep.State().holdSteps == 1 && !keep.Result()); // no common through-route
	CHECK(feed(keep, castle, 5, 6, 6, inside));
	CHECK(feed(keep, castle, 6, 6, 6, inside));
	CHECK(keep.Result() && keep.Result()->compare == *castle.campaign && keep.Result()->round == castle.round);
	CHECK(!feed(keep, castle, 7, 0, 0, nobody));

	Round retreat(castle);
	CHECK(!retreat.Withdraw(town.round, Side::Attackers));
	CHECK(retreat.Withdraw(castle.round, Side::Attackers));
	CHECK(retreat.State().finish == Finish::AttackersWithdrew && !retreat.Result());
	Round defenderLeaves(castle);
	CHECK(defenderLeaves.Withdraw(castle.round, Side::Defenders));
	CHECK(defenderLeaves.State().finish == Finish::Aborted && !defenderLeaves.Result());
	Round defense(castle);
	auto fallen = inside;
	fallen.attackersRemaining = fallen.attackersPresent = 0;
	CHECK(feed(defense, castle, 12, 7, 7, fallen));
	CHECK(defense.State().finish == Finish::AttackersRepelled && !defense.Result());
	fallen.defendersRemaining = 0;
	Round mutual(castle);
	CHECK(feed(mutual, castle, 1, 7, 7, fallen));
	CHECK(mutual.State().finish == Finish::Aborted);

	Round retry(town);
	CHECK(retry.State().holdSteps == 0 && retry.State().physicsStep == 0);
	auto bad = inside; ++bad.objective.generation;
	CHECK(!feed(retry, town, 1, 3, 3, bad));
	bad = inside; bad.attackersRemaining = 1;
	CHECK(!feed(retry, town, 2, 3, 3, bad));
	bad = inside; bad.defendersRemaining = 13;
	CHECK(!feed(retry, town, 3, 3, 3, bad));
	CHECK(retry.State().holdSteps == 0);
	CHECK(feed(retry, town, 4, 3, 3, inside));

	auto invalid = castle;
	invalid.waysToObjective = {8};
	CHECK(!Round(invalid).Valid());
	invalid = castle; invalid.campaign->challenger = invalid.campaign->incumbent;
	CHECK(!Round(invalid).Valid());
	invalid = castle; invalid.lanes[2].barrier = invalid.lanes[0].barrier;
	CHECK(!Round(invalid).Valid());
	invalid = castle; invalid.waysToObjective = {0};
	CHECK(!Round(invalid).Valid());
	invalid = castle; invalid.fixedStepsToCapture = 0;
	CHECK(!Round(invalid).Valid());

	for (std::uint32_t power = 0; power <= 100; ++power) {
		for (std::uint32_t charge = 0; charge <= 100; ++charge) {
			const auto hit = ResolveStructuralContact(SiegeTool::ResonanceEngine, BarrierKind::Wall, power, charge);
			CHECK(hit.damage + hit.wardSpent == power && hit.wardSpent <= power / 2 && hit.wardSpent <= charge);
		}
	}
	std::cout << "Siege round: " << checks << " rule assertions passed; no runtime, physics, or campaign write.\n";
}
