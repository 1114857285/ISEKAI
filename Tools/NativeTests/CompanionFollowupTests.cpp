#include "../../CompanionFollowup.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

using isekai::companion::FollowupKey;
using isekai::companion::FollowupFailure;
using isekai::companion::FollowupPhase;
using isekai::companion::FollowupTier;
using isekai::companion::FollowupWindow;
using isekai::companion::OfferStep;

static unsigned checks;
static void Require(bool condition, const char* reason) {
	++checks;
	if (condition) return;
	std::fprintf(stderr, "%s\n", reason);
	std::exit(1);
}

static void CheckTiming(float step) {
	FollowupWindow window;
	Require(!window.Call(true) && !window.Draw(4) && !window.Hit(4, 101), "no call or shot without an opening");
	Require(window.Offer(true) && !window.Offer(true) && !window.Call(false), "one offer; invalid lane rejected");
	for (float seconds = 0.0f; seconds < .36f; seconds += step) window.Tick(step);
	Require(window.Call(true) && !window.Call(true), "exactly one accepted command");
	for (float seconds = 0.0f; seconds < .45f; seconds += step) window.Tick(step);
	Require(window.Draw(41) && !window.Draw(42), "one native action can claim the acceptance");
	for (float seconds = 0.0f; seconds < .46f; seconds += step) window.Tick(step);
	Require(!window.Release(40, 101, 2.f) && !window.Release(41, 0, 2.f) &&
		window.Release(41, 101, 2.f) && !window.Release(41, 102, 2.f), "only the matching real arrow releases");
	Require(!window.Hit(40, 101) && !window.Hit(41, 100) && window.Hit(41, 101) &&
		!window.Hit(41, 101), "only the exact projectile and serial confirm success once");
	for (float seconds = 0.0f; seconds < 1.f; seconds += step) window.Tick(step);
	Require(window.phase == FollowupPhase::None && window.Offer(true), "end of cue permits a new actual opening");
	for (float seconds = 0.0f; seconds < 1.48f; seconds += step) window.Tick(step);
	Require(window.phase == FollowupPhase::None && !window.Call(true), "ignored opening expires without a shot");
	Require(window.Offer(true) && window.Call(true), "fresh opening may be called");
	for (float seconds = 0.0f; seconds < FollowupWindow::kCommitSeconds + step; seconds += step) window.Tick(step);
	Require(window.phase == FollowupPhase::Lost && !window.Draw(42), "call waiting past its deadline never fires");
	window = {};
	Require(window.Offer(true), "new opening after the earlier one ended");
	window.Tick(FollowupWindow::kOfferSeconds - .02f);
	Require(window.Call(true) && !window.Call(true), "late accepted tap cannot silently expire during a normal shot");
	for (float seconds = 0.0f; seconds < 1.40f; seconds += step) window.Tick(step);
	Require(window.Draw(44) && !window.Draw(45), "accepted order can wait for recovery, not spawn two arrows");
	Require(!window.FailRelease(43, FollowupFailure::LaneObstructed) &&
		window.FailRelease(44, FollowupFailure::LaneObstructed) && !window.FailRelease(44) && !window.Release(44, 102, 1.f),
		"only the attempted support shot can record failure; no false release or retry");
	Require(window.phase == FollowupPhase::Lost && window.failure == FollowupFailure::LaneObstructed &&
		window.projectileSerial == 0 && !window.companionHit, "cover before release does not claim an arrow impact");
	window = {};
	Require(window.Offer(true) && window.Call(true) && window.Draw(42), "new round starts without stale order");
	window.Lose();
	Require(window.failure == FollowupFailure::Interrupted && !window.Release(42, 103, 2.f) && !window.Hit(42, 103),
		"interrupted draw cannot release or land and is not treated as cover");
	window = {};
	Require(window.Offer(true) && window.Call(true) && window.Draw(43) && window.Release(43, 104, .50f), "fresh shot may release");
	Require(!window.Miss(42, 103) && !window.Miss(43, 103), "retiring a previous normal arrow cannot close the current follow-up");
	for (float seconds = 0.0f; seconds < .70f; seconds += step) window.Tick(step);
	Require(window.phase == FollowupPhase::Missed && !window.Hit(43, 104) && !window.Miss(43, 104),
		"a missing arrow never presents a hit or a duplicate miss");
	window.Tick(FollowupWindow::kCueSeconds + .01f);
	Require(window.phase == FollowupPhase::None, "miss feedback disappears and accepts the next opening");
}

static void CheckInputBoundary(float step) {
	FollowupWindow window;
	Require(window.Offer(true), "opening is live in the previous presented frame");
	window.Tick(FollowupWindow::kOfferSeconds - step * .5f);
	Require(window.remaining > 0.f && window.remaining < step, "last valid input frame");
	Require(window.HoldsAutonomousShot(true, true) && !window.HoldsAutonomousShot(false, true) &&
		!window.HoldsAutonomousShot(true, false), "hold only uncommitted ready shot at this target");
	Require(window.ResolveOfferStep(step, true, true, true) == OfferStep::Accepted &&
		window.remaining == FollowupWindow::kCommitSeconds && !window.HoldsAutonomousShot(true, true),
		"valid press wins the same step that otherwise expires the offer; full commit time is preserved");
	Require(window.Draw(77) && window.acknowledgeCue > 0.0f,
		"same-step real draw still carries the accepted signal");
	window.Tick(FollowupWindow::kAcknowledgeSeconds + step);
	Require(window.acknowledgeCue == 0.f && window.phase == FollowupPhase::Drawing,
		"cue decays while actual action owns the drawing phase");
	Require(window.ResolveOfferStep(step, true, true, true) == OfferStep::Waiting,
		"second input doesn't interrupt or rearm the shot");
	window = {};
	Require(window.Offer(true), "new test window");
	window.Tick(FollowupWindow::kOfferSeconds - step * .5f);
	Require(window.ResolveOfferStep(step, true, false, true) == OfferStep::Expired && !window.Call(true),
		"late edge on blocked lane expires without holding an input for another target");
	Require(window.Offer(true), "negative no press");
	window.Tick(FollowupWindow::kOfferSeconds - step * .5f);
	Require(window.ResolveOfferStep(step, false, true, true) == OfferStep::Expired &&
		!window.HoldsAutonomousShot(true, true), "declining help never suppresses ordinary AI after the window");
}

static void CheckSwordPerformanceClock(float step) {
	using Director = isekai::companion::SwordPairPerformance;
	using ExitInput = Director::ExitInput;
	Director show;
	show.Begin();
	Require(!show.CanBufferExit() && !show.Buffer(ExitInput::Light),
		"entrance reports that the ordinary exit buffer cannot take input");
	Require(show.active && show.exitInput == ExitInput::None, "entry does not capture a combat input");
	Require(Director::kLead < Director::kArrowEarliest && Director::kArrowEarliest < Director::kReturn &&
		Director::kReturn < Director::kQueueFrom && Director::kQueueFrom < Director::kEnd, "author markers have one consistent order");
	while (show.age < Director::kQueueFrom) show.Tick(step);
	Require(show.active && !show.completed, "the input window precedes control handback");
	Require(show.CanBufferExit() && !show.Buffer(ExitInput::None) && show.Buffer(ExitInput::Dodge),
		"live exit reports the first real edge only");
	Require(!show.CanBufferExit() && !show.Buffer(ExitInput::Light),
		"after the first edge the same beat no longer accepts input");
	Require(show.TakeExitInput() == ExitInput::None && show.exitInput == ExitInput::Dodge,
		"first late edge wins and no input may leak during the take");
	while (show.active) show.Tick(step);
	Require(show.age == Director::kEnd && show.completed && show.TakeExitInput() == ExitInput::Dodge &&
		show.TakeExitInput() == ExitInput::None, "exact deadline and one delivery on the ordinary lane");
	show.Begin();
	show.Tick(Director::kQueueFrom);
	show.Buffer(ExitInput::Light);
	show = {};
	Require(!show.active && !show.completed && show.TakeExitInput() == ExitInput::None,
		"explicit abort or unbind never resurrects a staged combat input");
	show.Begin();
	show.Tick(.65f);
	show.ConfirmImpact();
	Require(show.returnStart == Director::kEarliestReturn && show.End() < Director::kEnd &&
		show.BufferFrom() > show.returnStart, "real early impact skips empty tail but retains blend and input interval");
	show.Tick(show.BufferFrom()-show.age);
	show.Buffer(ExitInput::Dodge);
	while (show.active) show.Tick(step);
	Require(show.TakeExitInput() == ExitInput::Dodge && show.TakeExitInput() == ExitInput::None,
		"early native impact moves playback and one-shot input ownership together");
	show.Begin();
	show.Tick(Director::kReturn-Director::kImpactFollowThrough*.5f);
	show.ConfirmImpact();
	Require(show.returnStart == Director::kReturn, "late contact cannot push handback beyond original deadline");
}

static void CheckBindingAvailability() {
	const auto key = FollowupKey(std::array{'V', 'B', 'N', 'U', 'C', 'Y'}, 'F');
	const auto keyAfterRebind = FollowupKey(std::array{'P', 'B', 'N', 'U', 'C', 'Y'}, 'F');
	Require(key == 0 && keyAfterRebind == 'V', "exhausted profile and the reopened key are real binding outcomes");
	FollowupWindow window;
	Require(!window.Offer(key != 0) && !window.HoldsAutonomousShot(true, true),
		"a round started without a key cannot create an invisible offer or reserve an arrow");
	Require(window.Offer(keyAfterRebind != 0) && window.HoldsAutonomousShot(true, true),
		"freeing a key immediately enables the next real opening");
	Require(window.ResolveOfferStep(1.f/60.f, true, true, key != 0) == OfferStep::InputUnavailable &&
		window.phase == FollowupPhase::None && !window.HoldsAutonomousShot(true,true),
		"losing the last key cancels an unaccepted window before a stale press or ordinary shot reserve");
	Require(window.Offer(true) && window.ResolveOfferStep(.02f,true,true,true) == OfferStep::Accepted &&
		window.ResolveOfferStep(.02f,false,true,false) == OfferStep::Waiting &&
		window.phase == FollowupPhase::Called && window.Draw(91),
		"a live rebinding cannot cancel an order the player already accepted");
}

static void CheckBalanceAndJointContacts() {
	using isekai::companion::BalancePressure;
	BalancePressure pressure;
	Require(!pressure.Add(0) && !pressure.Add(30) && !pressure.Add(30) && !pressure.Add(31) &&
		!pressure.Add(30) && pressure.Add(32), "same-action repeated contact cannot manufacture major imbalance");
	pressure.Tick(BalancePressure::kChainSeconds + .01f);
	Require(pressure.count == 0 && !pressure.Add(33), "stale pressure cannot seed a new opening");

	FollowupWindow window;
	Require(window.Offer(true) && window.Upgrade() && !window.Upgrade() && window.tier == FollowupTier::Combo,
		"one small opening becomes its highest-tier opportunity");
	Require(window.Call(true) && window.ReadyToDraw() && !window.PlayerBeatDue(.2f,.28f) && !window.ClaimPlayerAction(17),
		"V alone cannot start either damage or the player attack before a new native companion draw");
	Require(window.Draw(8) && !window.Draw(9) && !window.PlayerBeatDue(.71f,.28f) && window.PlayerBeatDue(.46f,.28f) &&
		!window.PlayerBeatDue(-.1f,.28f) && window.ClaimPlayerAction(17) && !window.ClaimPlayerAction(18),
		"real Nia draw leads; near-landing arrow cues exactly one new player action");
	Require(!window.PlayerContact(16, 0, false) && !window.PlayerContact(17, 0, true), "wrong player action and unregistered arrows are rejected");
	Require(!window.PlayerContact(17, 207, false), "an unrelated projectile cannot be relabelled as the pending melee contact");
	Require(window.PlayerContact(17, 0, false) && !window.PlayerContact(17, 0, false) && window.phase == FollowupPhase::Drawing,
		"a body contact before the ally shot is not a completed combo");
	Require(window.Release(8, 207, 2.f) && !window.Hit(8, 206) && !window.Hit(7, 207) && window.Hit(8, 207) &&
		window.phase == FollowupPhase::Hit && window.companionHit && window.playerHit,
		"stale arrows cannot complete the pair; both actual contacts can");

	window = {};
	Require(window.Offer(true, FollowupTier::Combo) && window.Call(true) && window.Draw(9) && window.Release(9, 301, 2.f) &&
		window.PlayerBeatDue(.25f,.10f) && window.ClaimPlayerAction(29) && window.RegisterPlayerProjectile(29, 309) &&
		window.Hit(9, 301), "actual ranged participants can land in either order");
	Require(window.phase == FollowupPhase::Released && !window.Miss(9, 301) &&
		!window.PlayerContact(29, 308, true) && !window.PlayerContact(29, 0, false) &&
		window.PlayerContact(29, 309, true) && window.phase == FollowupPhase::Hit,
		"retiring the contacted ally arrow cannot lose it; only the exact registered player projectile completes the combo");

	window = {};
	Require(window.Offer(true, FollowupTier::Combo) && window.Call(true) && window.Draw(9) &&
		window.ClaimPlayerAction(29) && window.RegisterPlayerProjectile(29, 310) &&
		!window.RegisterPlayerProjectile(29, 311) && window.PlayerContact(29, 310, true) &&
		window.Release(9, 301, 2.f) && window.Hit(9, 301) && window.phase == FollowupPhase::Hit,
		"a ranged player beat can land first but swallows no replacement projectile and must still await Nia");

	window = {};
	Require(window.Offer(true, FollowupTier::Combo) && window.Call(true) && window.Draw(10) && window.ClaimPlayerAction(31) &&
		window.Release(10, 401, 3.f) && window.Hit(10, 401), "ally can connect while player has yet to hit");
	window.Tick(FollowupWindow::kImpactSpan + .01f);
	Require(window.phase == FollowupPhase::Lost && window.companionHit && !window.playerHit &&
		window.failure == FollowupFailure::OutOfSync && !window.PlayerContact(31, 0, false),
		"a later ordinary hit cannot certify the same shared impact even before joint deadline");
	window={};
	Require(window.Offer(true,FollowupTier::Combo) && window.Call(true) && window.Draw(14) && window.ClaimPlayerAction(37) &&
		window.PlayerContact(37,0,false) && window.Release(14,403,1.f),"actual sword beat starts the response budget");
	window.Tick(.19f);
	Require(window.Hit(14,403) && window.phase==FollowupPhase::Hit &&
		window.niaImpactAt-window.playerImpactAt>.18f && window.niaImpactAt-window.playerImpactAt<.20f,
		"ordinary i-frame-sized gap allowed, both actual impact times exposed");
	window = {};
	Require(!window.PlayerContact(31, 0, false) && !window.Hit(10, 401), "round restart removes both actor action bindings");
}

static void CheckActualFailedArrowReason() {
	for (const auto reason : {FollowupFailure::Shielded, FollowupFailure::Obstructed, FollowupFailure::OtherTarget}) {
		FollowupWindow window{};
		Require(window.Offer(true) && window.Call(true) && window.Draw(7) && window.Release(7,23,1.0f),
			"new matching arrow for presentation failure test");
		Require(!window.Miss(7, 22, reason) && window.failure == FollowupFailure::None, "previous arrows cannot attribute a failure");
		Require(window.Miss(7, 23, reason) && window.failure == reason && !window.Hit(7, 23),
			"original physical arrow preserves failure type without playing a hit");
		window.Tick(FollowupWindow::kCueSeconds + .05f);
		Require(window.failure == FollowupFailure::None, "failure cue must not affect the next attempt");
	}
}

static void CheckCloseMeleeReleaseOrder() {
	constexpr float step = 1.f/60.f;
	constexpr float protection=.08f, speed=16.f, remainingPush=.25f, braking=1.7f;
	constexpr float boundary = remainingPush + (speed+braking)*(protection+step);
	Require(isekai::companion::ArrowStaysOutsideProtectedBody(2.4f,speed,braking,remainingPush,protection,step),
		"a ground shot with a clear protected prefix can use actual flight instead of holding the bow");
	Require(!isekai::companion::ArrowStaysOutsideProtectedBody(.4f,speed,0.f,0.f,protection,step),
		"point blank still waits; an arrow could already arrive during protection");
	Require(!isekai::companion::ArrowStaysOutsideProtectedBody(boundary,speed,braking,remainingPush,protection,step) &&
		!isekai::companion::ArrowStaysOutsideProtectedBody(boundary-.02f,speed,braking,remainingPush,protection,step),
		"touching the worst-case travel bound is not clearance");
	Require(!isekai::companion::ArrowStaysOutsideProtectedBody(2.4f,speed,braking,remainingPush,protection,.066f) &&
		!isekai::companion::ArrowStaysOutsideProtectedBody(2.4f,speed,braking,.9f,protection,step),
		"a longer simulation step or larger real push must not skip protection");
	FollowupWindow link;
	Require(link.Offer(true,FollowupTier::Combo) && link.Call(true) && link.Draw(4), "close duet starts only after acceptance");
	Require(link.HoldCloseMeleeRelease(.09f,.08f,step,true,0.f), "short arrow holds before the sword contact");
	Require(!link.HoldCloseMeleeRelease(3.57f/16.f,.08f,.032f,true,0.f) &&
		link.HoldCloseMeleeRelease(2.79f/16.f,.08f,.032f,true,0.f),
		"using the bow release point rather than actor centre preserves the near-threshold sequencing budget");
	Require(!link.HoldCloseMeleeRelease(.29f,.08f,step,true,0.f), "long shot still uses predictive release");
	Require(!link.HoldCloseMeleeRelease(.09f,.08f,step,false,0.f), "sword whiff can release the single arrow without fabricating a contact");
	Require(link.ClaimPlayerAction(5) && link.PlayerContact(5,0,false), "real front contact claims this beat");
	Require(link.HoldCloseMeleeRelease(.09f,.08f,step,false,.05f), "do not launch into the sword's real damage protection");
	Require(!link.HoldCloseMeleeRelease(.09f,.08f,step,false,0.f), "ordinary protection expiration releases the draw");
	Require(link.Release(4,18,1.f) && link.Hit(4,18) && link.phase==FollowupPhase::Hit,
		"only a later real arrow completes the paired hit");
	link={};
	Require(link.Offer(true) && link.Call(true) && link.Draw(12) &&
		!link.HoldCloseMeleeRelease(.09f,.08f,step,true,.05f), "small followup remains unsequenced");
	link={};
	Require(link.Offer(true,FollowupTier::Combo) && link.Call(true) && link.Draw(16), "second live close order");
	link.Tick(FollowupWindow::kJointOutcomeSeconds+step);
	Require(!link.HoldCloseMeleeRelease(.09f,.08f,step,true,0.f) && !link.Release(16,19,1.f),
		"release hold does not extend the existing joint deadline");
}

static void CheckSwordFlankGeometry() {
	using namespace isekai::companion;
	const auto right=SwordSupportFlank(.92f,2.1f,.35f,.34f,.41f);
	const auto left=SwordSupportFlank(.92f,-2.1f,.35f,.34f,.41f);
	Require(right.along==left.along && right.side==-left.side && right.along<.92f,
		"mirrored positions stay on the archer's current flank and below the target's front edge");
	Require(FlankWalkClearsBody({-2.9f,2.3f},right,0.f,.69f) && FlankWalkClearsBody({-2.9f,2.3f},right,.92f,.76f),
		"ordinary retreating archer can close from her current side without passing through either fighter");
	Require(!FlankWalkClearsBody({-2.f,-2.f},right,0.f,.69f),
		"an apparent shorter shot is not a walk through the player");
	Require(!FlankWalkClearsBody({.92f,-2.f},{.92f,2.f},.92f,.76f),
		"do not run through the target to reach the other flank");
	Require(FlankWalkClearsBody(right,right,0.f,.69f) && !FlankWalkClearsBody({0.f,.69f},{0.f,.69f},0.f,.69f),
		"standing clearance at an arrived mark cannot certify touching a body");
}

static void CheckSwordPairAdvance() {
	using isekai::companion::SwordPairAdvance;
	constexpr float travel=.34f, bodies=.748f, step=.016f;
	Require(SwordPairAdvance(step,travel,{.90f,0.f},bodies)==0.f,"already close: cut without forward or backward movement");
	Require(SwordPairAdvance(step,travel,{1.25f,0.f},bodies)==step,"outside the brake zone: spend the full authored step");
	Require(SwordPairAdvance(step,travel,{.9f,1.f},bodies)==step &&
		SwordPairAdvance(step,travel,{-.4f,0.f},bodies)==step,"a side or rear target does not shorten motion away from it");
	const float slight=SwordPairAdvance(step,travel,{.99f,0.f},bodies);
	Require(slight>0.f && slight<step && slight<.99f-bodies-travel*.5f,"ease along the live corridor without crossing the desired silhouette clearance");
	Require(SwordPairAdvance(step,travel,{.99f,.12f},bodies)==SwordPairAdvance(step,travel,{.99f,-.12f},bodies),
		"same projected clearance on either flank");
	Require(SwordPairAdvance(step,travel,{.99f,0.f},.83f)<slight,"wider actor stops earlier without a boss-only distance constant");
	Require(SwordPairAdvance(.9f,travel,{1.25f,0.f},bodies)<=1.25f-bodies-travel*.5f+1.e-6f,
		"a long step still cannot cross the desired stop");
	Require(SwordPairAdvance(step,travel,{std::numeric_limits<float>::infinity(),0.f},bodies)==0.f &&
		SwordPairAdvance(step,travel,{.99f,0.f},0.f)==0.f,"invalid geometry does not command a larger motion");
}

int main() {
	CheckSwordFlankGeometry();
	CheckSwordPairAdvance();
	for (float step : { .1f, .05f, 1.f / 60.f, 1.f / 120.f }) {
		CheckTiming(step);
		CheckInputBoundary(step);
		CheckSwordPerformanceClock(step);
	}
	Require(FollowupKey(std::array{'W', 'A', 'S', 'D', 'E'}, 'F') == 'V', "default V preserves guard F");
	Require(FollowupKey(std::array{'W', 'V'}, 'B') == 'N', "skip both configured controls and dynamic guard");
	Require(FollowupKey(std::array{'V', 'B', 'N', 'U', 'C'}, 'Y') == 0, "never use an occupied key");
	CheckBindingAvailability();
	CheckBalanceAndJointContacts();
	CheckCloseMeleeReleaseOrder();
	CheckActualFailedArrowReason();
	std::printf("Companion follow-up: %u rule checks passed.\n", checks);
}
