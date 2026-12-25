#pragma once

#include <cstdint>
#include <cmath>
#include <algorithm>
#include "InWorldPairedSequence.h"

namespace isekai::companion {

inline constexpr char kFollowupArrowImpact[] = "NiaFollowupArrowImpact";

// Runtime-only. Actor identity, live lane and arrow settlement stay in EcsWorld.
enum class FollowupPhase : uint8_t { None, Offered, Called, Drawing, Released, Hit, Lost, Missed };
enum class FollowupTier : uint8_t { None, Followup, Combo };
// An accepted in-world performance owns the beats, not either hit result.
// The participating actors still use their ordinary action/contact solvers.
struct SwordPairPerformance {
	enum class ExitInput : uint8_t { None, Light, Dodge };
	static constexpr float kLead = .18f;
	static constexpr float kArrowEarliest = .56f, kBowReveal = .105f;
	static constexpr float kReturn = 1.09f, kEnd = 1.30f, kQueueFrom = 1.15f;
	static constexpr float kImpactFollowThrough = .12f, kEarliestReturn = .82f;
	static constexpr float kThreatM = 4.5f;
	static constexpr isekai::performance::Definition kTake{"wayfarer_nia_sword_bow_r9", "SwordShieldPairReady",
		"player-wayfarer-pair-presentation-motion", "NiaPairSet", "NiaPairReturn",
		"SwordShieldLight", "BowDraw", "BowRelease", kLead, .25f, .37f};
	float age = 0.f;
	float returnStart = kReturn;
	ExitInput exitInput = ExitInput::None;
	bool active = false;
	bool completed = false;
	isekai::performance::PairedSequence sequence{};

	constexpr void Begin() { *this = {}; active = true; }
	constexpr bool BeginTake(const isekai::performance::Binding& binding) {
		if (active || !binding.Valid()) return false;
		Begin();
		return sequence.Begin(kTake, binding);
	}
	constexpr float End() const { return returnStart + (kEnd-kReturn); }
	constexpr float BufferFrom() const { return returnStart + (kQueueFrom-kReturn); }
	constexpr void ConfirmImpact() {
		if (active && age < returnStart)
			returnStart = (std::min)(returnStart,(std::max)(kEarliestReturn,age+kImpactFollowThrough));
	}
	constexpr void Tick(float dt) {
		if (!active || dt <= 0.f) return;
		const float end = End();
		age = (std::min)(end, age + dt);
		if (age >= end) { active = false; completed = true; }
	}
	constexpr bool CanBufferExit() const {
		return active && age >= BufferFrom() && exitInput == ExitInput::None;
	}
	constexpr bool Buffer(ExitInput input) {
		if (input == ExitInput::None || !CanBufferExit()) return false;
		exitInput = input;
		return true;
	}
	constexpr ExitInput TakeExitInput() {
		if (!completed) return ExitInput::None;
		const auto input = exitInput;
		exitInput = ExitInput::None;
		return input;
	}
};
enum class OfferStep : uint8_t { Waiting, Accepted, Expired, InputUnavailable };
enum class FollowupFailure : uint8_t {
	None, Missed, Interrupted, Shielded, Obstructed, OtherTarget, OutOfSync, LaneObstructed
};

// Before expiry neither body may close the available gap, even if the arrow
// advances during its spawn tick. This is only a release hint; actual hit,
// shielding and invulnerability still belong to the ordinary projectile.
inline bool ArrowStaysOutsideProtectedBody(float gap, float arrowSpeed, float brakingBodySpeed,
	float remainingPush, float protection, float step) {
	if (!(gap > 0.f && arrowSpeed > 0.f && brakingBodySpeed >= 0.f && remainingPush >= 0.f &&
		protection > 0.f && step > 0.f) || !std::isfinite(gap)) return false;
	const float reach = remainingPush + (arrowSpeed + brakingBodySpeed) * (protection + step);
	return std::isfinite(reach) && gap > reach;
}

// Coordinates in the current hero→enemy frame. The support archer stays on
// her own side, behind the target's near edge, outside both walking bodies.
struct FlankPoint { float along{}, side{}; };

// Pure lead-footwork policy. Along/side are the target's live coordinates in
// the committed direction, not a distance check on whether the sword hits.
// The motor still owns the path, and a close cut does not move either body
// backwards. Spare advance is lost, not saved as a later lunge.
inline float SwordPairAdvance(float step, float authoredTravel, FlankPoint foe, float combinedBodyRadius) {
	if (!(step > 0.f && authoredTravel > 0.f && combinedBodyRadius > 0.f) ||
		!std::isfinite(step) || !std::isfinite(authoredTravel) || !std::isfinite(combinedBodyRadius) ||
		!std::isfinite(foe.along) || !std::isfinite(foe.side)) return 0.f;
	// Retain half the authored step as elbow room ahead of the combined
	// body silhouettes. Ease toward that stop over the same length.
	const float brake = authoredTravel * .5f;
	const float radius = combinedBodyRadius + brake;
	const float side = std::abs(foe.side);
	if (foe.along <= 0.f || side >= radius) return step;
	const float free = foe.along - std::sqrt((radius-side)*(radius+side));
	if (free <= 0.f) return 0.f;
	const float weight = std::clamp(free/brake,0.f,1.f);
	return (std::min)(free,step*weight*weight*(3.f-2.f*weight));
}

constexpr FlankPoint SwordSupportFlank(float heroToEnemy, float side, float archerRadius,
	float heroRadius, float enemyRadius) {
	const float widerBody = heroRadius > enemyRadius ? heroRadius : enemyRadius;
	return {heroToEnemy-enemyRadius, (side<0.f ? -2.f : 2.f)*(archerRadius+widerBody)};
}

constexpr bool FlankWalkClearsBody(FlankPoint from, FlankPoint to, float bodyAlong, float clearance) {
	const float da=to.along-from.along, ds=to.side-from.side;
	const float span=da*da+ds*ds;
	const float projected=span>0.f ? ((bodyAlong-from.along)*da-from.side*ds)/span : 0.f;
	const float u = projected<0.f ? 0.f : projected>1.f ? 1.f : projected;
	const float a=from.along+u*da-bodyAlong, s=from.side+u*ds;
	return clearance>0.f && a*a+s*s > clearance*clearance;
}

// Qualifying native body contacts are counted once per action against the
// same target generation (the owner supplies that identity). No HP threshold.
struct BalancePressure {
	static constexpr unsigned kRequiredHits = 3;
	static constexpr float kChainSeconds = 4.0f;
	uint32_t actions[kRequiredHits]{};
	unsigned count = 0;
	float remaining = 0.f;
	constexpr bool Add(uint32_t serial) {
		if (!serial) return count >= kRequiredHits;
		for (unsigned i = 0; i < count; ++i) if (actions[i] == serial) return count >= kRequiredHits;
		if (count < kRequiredHits) actions[count++] = serial;
		remaining = kChainSeconds;
		return count >= kRequiredHits;
	}
	constexpr void Tick(float seconds) {
		if (seconds > 0.f && remaining > 0.f && (remaining -= seconds) <= 0.f) *this = {};
	}
};

struct FollowupWindow {
	static constexpr float kOfferSeconds = 1.35f;
	// An accepted order waits for the current ordinary shot to recover and for
	// Nia to turn; it does not extend the player's decision or enemy hit stun.
	static constexpr float kCommitSeconds = 1.65f;
	static constexpr float kCueSeconds = 0.85f;
	static constexpr float kAcknowledgeSeconds = 0.24f;
	static constexpr float kJointOutcomeSeconds = 2.65f;
	// Front pressure then supporting arrow: leave room for ordinary damage
	// i-frames, still close enough for the two impacts to read as one phrase.
	static constexpr float kFrontLead = .19f, kImpactSpan = .36f;
	FollowupPhase phase = FollowupPhase::None;
	FollowupTier tier = FollowupTier::None;
	FollowupFailure failure = FollowupFailure::None;
	float remaining = 0.0f;
	float jointRemaining = 0.f;
	float releaseCue = 0.0f;
	float acknowledgeCue = 0.0f;
	uint32_t actionSerial = 0;
	uint64_t projectileSerial = 0;
	uint32_t playerActionSerial = 0;
	uint64_t playerProjectileSerial = 0;
	bool playerHit = false;
	bool companionHit = false;
	float jointAge=0.f, playerImpactAt=-1.f, niaImpactAt=-1.f;

	constexpr bool Offer(bool inputAvailable, FollowupTier offered = FollowupTier::Followup) {
		if (!inputAvailable || offered == FollowupTier::None || phase != FollowupPhase::None) return false;
		phase = FollowupPhase::Offered;
		tier = offered;
		remaining = kOfferSeconds;
		return true;
	}
	constexpr bool Upgrade() {
		if (phase != FollowupPhase::Offered || tier != FollowupTier::Followup || remaining <= 0.f) return false;
		tier = FollowupTier::Combo;
		remaining = kOfferSeconds;
		return true;
	}
	constexpr bool Call(bool legal) {
		if (phase != FollowupPhase::Offered || !legal || remaining <= 0.0f) return false;
		phase = FollowupPhase::Called;
		remaining = kCommitSeconds;
		if (tier == FollowupTier::Combo) jointRemaining = kJointOutcomeSeconds;
		acknowledgeCue = kAcknowledgeSeconds;
		return true;
	}
	constexpr OfferStep ResolveOfferStep(float seconds, bool pressed, bool liveLane, bool inputAvailable) {
		if (phase != FollowupPhase::Offered) return OfferStep::Waiting;
		// A binding can disappear through the pause menu during an unaccepted
		// offer. Return the next shot to normal AI, without cancelling a call.
		if (!inputAvailable) {
			*this = {};
			return OfferStep::InputUnavailable;
		}
		// The input edge was taken while this offer was still on screen.
		// Revalidate it before applying the next simulation step's expiry.
		if (seconds > 0.0f && pressed && Call(liveLane)) return OfferStep::Accepted;
		Tick(seconds);
		return phase == FollowupPhase::None ? OfferStep::Expired : OfferStep::Waiting;
	}
	constexpr bool HoldsAutonomousShot(bool sameTarget, bool liveLane) const {
		return phase == FollowupPhase::Offered && remaining > 0.0f && sameTarget && liveLane;
	}
	constexpr bool ReadyToDraw() const {
		return phase == FollowupPhase::Called && remaining > 0.f;
	}
	constexpr bool TakeForScriptedPresentation() {
		// A presentation consumes only a fresh, confirmed major opening. It
		// cannot steal an ordinary call, an in-flight arrow or an outcome.
		if (phase != FollowupPhase::Called || tier != FollowupTier::Combo ||
			remaining <= 0.f || actionSerial || playerActionSerial || projectileSerial || playerProjectileSerial) return false;
		*this = {};
		return true;
	}
	constexpr bool PlayerBeatDue(float niaEta,float playerEta) const {
		return tier==FollowupTier::Combo && !playerActionSerial && !companionHit &&
			(phase==FollowupPhase::Drawing || phase==FollowupPhase::Released) &&
			actionSerial && niaEta>=0.f && playerEta>=0.f && niaEta <= playerEta+kFrontLead;
	}
	// A short-flight supporting arrow must not beat the sword and use up the
	// target's normal post-hit protection. For longer lanes retain flight-time
	// prediction: waiting for contact there can exceed the joint impact window.
	constexpr bool HoldCloseMeleeRelease(float flight, float meleeProtection, float step,
		bool frontCanStillConnect, float currentProtection) const {
		if (tier != FollowupTier::Combo || phase != FollowupPhase::Drawing ||
			!(flight >= 0.f && meleeProtection >= 0.f && step > 0.f &&
				flight + meleeProtection + 2.f*step < kImpactSpan)) return false;
		return playerHit ? currentProtection > 0.f : frontCanStillConnect;
	}
	constexpr bool Draw(uint32_t serial) {
		if (!ReadyToDraw() || !serial) return false;
		phase = FollowupPhase::Drawing;
		actionSerial = serial;
		remaining = 0.0f; // The real bow action owns release timing from here.
		return true;
	}
	constexpr bool Release(uint32_t serial, uint64_t actualProjectile, float flightSeconds) {
		if (phase != FollowupPhase::Drawing || !Matches(serial) || !actualProjectile || !(flightSeconds > 0.0f))
			return false;
		phase = FollowupPhase::Released;
		projectileSerial = actualProjectile;
		remaining = flightSeconds;
		releaseCue = kCueSeconds;
		return true;
	}
	constexpr bool Hit(uint32_t serial, uint64_t actualProjectile) {
		if (!MatchesFlight(serial, actualProjectile) || companionHit) return false;
		companionHit = true;
		niaImpactAt=jointAge;
		FinishOnContacts();
		return true;
	}
	constexpr bool Miss(uint32_t serial, uint64_t actualProjectile, FollowupFailure reason = FollowupFailure::Missed) {
		if (!MatchesFlight(serial, actualProjectile) || companionHit) return false;
		phase = FollowupPhase::Missed;
		failure = reason;
		remaining = kCueSeconds;
		releaseCue = 0.0f;
		return true;
	}
	constexpr bool PairPending() const {
		return tier == FollowupTier::Combo && (phase == FollowupPhase::Called || phase == FollowupPhase::Drawing ||
			phase == FollowupPhase::Released);
	}
	constexpr bool ClaimPlayerAction(uint32_t serial) {
		if (!PairPending() || !serial || playerActionSerial || companionHit) return false;
		playerActionSerial = serial;
		return true;
	}
	constexpr bool RegisterPlayerProjectile(uint32_t serial, uint64_t projectile) {
		if (!PairPending() || !serial || serial != playerActionSerial || !projectile || playerProjectileSerial) return false;
		playerProjectileSerial = projectile;
		return true;
	}
	constexpr bool PlayerContact(uint32_t serial, uint64_t projectile, bool ranged) {
		if (!PairPending() || !serial || serial != playerActionSerial || playerHit ||
			(ranged ? (!projectile || projectile != playerProjectileSerial) : (projectile != 0 || playerProjectileSerial != 0))) return false;
		playerHit = true;
		playerImpactAt=jointAge;
		FinishOnContacts();
		return true;
	}
	constexpr void FinishOnContacts() {
		if (companionHit && (tier != FollowupTier::Combo || playerHit)) {
			if (tier==FollowupTier::Combo && (playerImpactAt-niaImpactAt>kImpactSpan || niaImpactAt-playerImpactAt>kImpactSpan)) {
				Lose(FollowupFailure::OutOfSync);
				return;
			}
			phase = FollowupPhase::Hit;
			remaining = kCueSeconds;
		}
	}
	constexpr bool Matches(uint32_t serial) const { return actionSerial == serial; }
	constexpr bool MatchesFlight(uint32_t serial, uint64_t actualProjectile) const {
		return phase == FollowupPhase::Released && Matches(serial) &&
			actualProjectile != 0 && actualProjectile == projectileSerial;
	}
	constexpr bool FailRelease(uint32_t serial, FollowupFailure reason = FollowupFailure::Interrupted) {
		if (phase != FollowupPhase::Drawing || !Matches(serial)) return false;
		Lose(reason);
		return true;
	}
	constexpr void Lose(FollowupFailure reason = FollowupFailure::Interrupted) {
		phase = FollowupPhase::Lost; failure = reason; remaining = kCueSeconds; releaseCue = 0.f;
	}
	constexpr void Tick(float seconds) {
		if (phase == FollowupPhase::None || seconds <= 0.0f) return;
		acknowledgeCue = acknowledgeCue > seconds ? acknowledgeCue - seconds : 0.0f;
		if (PairPending()) {
			jointAge+=seconds;
			if ((jointRemaining-=seconds)<=0.f ||
				(playerHit && !companionHit && jointAge-playerImpactAt>kImpactSpan) ||
				(companionHit && !playerHit && jointAge-niaImpactAt>kImpactSpan)) { Lose(FollowupFailure::OutOfSync); return; }
		}
		if (phase == FollowupPhase::Drawing) return;
		releaseCue = releaseCue > seconds ? releaseCue - seconds : 0.0f;
		remaining -= seconds;
		if (remaining <= 0.0f) {
			if (phase == FollowupPhase::Called) Lose();
			else if (phase == FollowupPhase::Released) {
				if (!Miss(actionSerial, projectileSerial)) Lose();
			}
			else *this = {};
		}
	}
};

// F is the common unbound guard key. This reuses the installed keyboard
// bindings and leaves the guards, remapping file, and menu shortcuts intact.
template<class Bindings>
constexpr int FollowupKey(const Bindings& bindings, int guardKey) {
	constexpr int candidates[] = {'V', 'B', 'N', 'U', 'C', 'Y'};
	for (const int key : candidates) {
		bool occupied = key == guardKey;
		for (const int binding : bindings) occupied |= key == binding;
		if (!occupied) return key;
	}
	return 0;
}

} // namespace isekai::companion
