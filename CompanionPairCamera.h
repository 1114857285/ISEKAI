#pragma once

#include "CompanionFollowup.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace isekai::companion {
// View-only choreography. Simulation phase changes lead the cuts; no phase,
// clock or combat timing can be set by the camera.
inline constexpr float kPairCameraStallLimit = 1.40f;
inline constexpr float kPairCameraEnter = .13f;
inline constexpr float kPairCameraExit = .20f;
inline constexpr float kPairCameraLandedHold = .18f;
inline constexpr float kPairCameraRadiusM = .18f;
inline constexpr float kPairCameraThreatM = SwordPairPerformance::kThreatM;
// Reserve the top 18 percent for the battle/quest HUD. Only the cinematic
// destination moves; the ordinary view and the player's FOV stay unchanged.
inline constexpr float kPairHeadTopNdc = .64f;
inline constexpr float kPairHeadDollyMaxM = 1.8f;

inline float PairHeadroomDolly(float clipY, float clipW) {
	if (!std::isfinite(clipY) || !std::isfinite(clipW)) return kPairHeadDollyMaxM + 1.f;
	const float requiredDepth = (std::max)(.35f, clipY/kPairHeadTopNdc);
	return (std::max)(0.f, requiredDepth-clipW);
}

// Whole-shot safe rectangle; retain authored quest/HUD headroom without
// enforcing a theatrical close-up on a pair shooting from separate lanes.
struct PairGroupFrame {
	static constexpr float Side = .92f;
	static constexpr float Bottom = .91f;
	float left=1.e6f, right=-1.e6f, low=1.e6f, high=-1.e6f, dollyM=0.f;
	unsigned points=0;
	bool valid=true;

	void Include(float clipX, float clipY, float depth, float radiusM, float focalX, float focalY) {
		if (!std::isfinite(clipX) || !std::isfinite(clipY) || !std::isfinite(depth) || !std::isfinite(radiusM) ||
			!std::isfinite(focalX) || !std::isfinite(focalY) || radiusM<0.f || focalX<=0.f || focalY<=0.f) {
			valid=false; return;
		}
		const float front=depth-radiusM;
		const float x=radiusM*focalX, y=radiusM*focalY;
		const float required=(std::max)({.35f,(std::abs(clipX)+x)/Side,
			(clipY+y)/kPairHeadTopNdc,(y-clipY)/Bottom});
		dollyM=(std::max)(dollyM,required-front);
		if (!(front>.10f)) { valid=false; return; }
		// Use the far face for a same-sign bound nearer the optical axis.
		// The outer side of the extent always uses the nearer face.
		const float back=depth+radiusM;
		left=(std::min)(left,(clipX-x)/(clipX-x<0.f?front:back));
		right=(std::max)(right,(clipX+x)/(clipX+x>0.f?front:back));
		low=(std::min)(low,(clipY-y)/(clipY-y<0.f?front:back));
		high=(std::max)(high,(clipY+y)/(clipY+y>0.f?front:back));
		++points;
	}
	bool Fits(float toleranceM=.015f) const { return valid && points && dollyM<=toleranceM; }
	static float AimTangent(float lowEdge,float highEdge,float safeLow,float safeHigh,float focal) {
		if (!(focal>0.f) || !std::isfinite(focal) || (lowEdge>=safeLow && highEdge<=safeHigh)) return 0.f;
		const float needLow=lowEdge-safeLow, needHigh=highEdge-safeHigh;
		const float offset=needHigh<=needLow ? std::clamp(0.f,needHigh,needLow) : (needLow+needHigh)*.5f;
		return std::clamp(offset/focal,-.22f,.22f); // then reproject, never trust the estimate
	}
	float PanTangent(float focalX) const {return valid && points ? AimTangent(left,right,-Side,Side,focalX) : 0.f;}
	float PitchTangent(float focalY) const {return valid && points ? AimTangent(low,high,-Bottom,kPairHeadTopNdc,focalY) : 0.f;}
};

// A subject is more than an in-frame point. This is the distance between
// projected silhouette envelopes in one common screen unit, not a combat
// collision test. Negative gap means one envelope can cover the other.
struct PairScreenDisc {
	float x = 0.f, y = 0.f, radius = 0.f;
};
inline bool ValidPairScreenDisc(PairScreenDisc disc) {
	return disc.radius > 0.f && std::isfinite(disc.radius) && std::isfinite(disc.x) && std::isfinite(disc.y);
}
inline float PairScreenGap(PairScreenDisc a, PairScreenDisc b) {
	if (!ValidPairScreenDisc(a) || !ValidPairScreenDisc(b)) return -100.f;
	return std::hypot(a.x-b.x,a.y-b.y) - a.radius - b.radius;
}
// Directional visibility. An overlapping silhouette behind the point of
// interest does not occlude it. Depths refer to the nearer surface.
inline float PairForegroundGap(PairScreenDisc point, float pointDepth,
	PairScreenDisc occluder, float occluderNearDepth) {
	if (!(pointDepth > 0.f && occluderNearDepth > 0.f) ||
		!std::isfinite(pointDepth) || !std::isfinite(occluderNearDepth)) return -100.f;
	return occluderNearDepth >= pointDepth ? 1.f : PairScreenGap(point, occluder);
}

// Radius uses the screen's vertical scale on both axes. Convert horizontal
// NDC to the same unit before testing the entire marker against picture safe.
inline bool PairMarkerFits(PairScreenDisc marker, float xScale) {
	return xScale > 0.f && std::isfinite(xScale) && marker.radius > 0.f && std::isfinite(marker.radius) &&
		std::fabs(marker.x) + marker.radius <= .94f*xScale && std::fabs(marker.y) + marker.radius <= .93f;
}

// A limb is not represented by the actor's torso. Test the projected span
// nearest the other actor's landmark with perspective-correct depth.
inline float PairForegroundSpanGap(PairScreenDisc point, float pointDepth,
	PairScreenDisc a, float nearA, PairScreenDisc b, float nearB) {
	if (!(nearA > 0.f && nearB > 0.f) || !std::isfinite(nearA) || !std::isfinite(nearB) ||
		!ValidPairScreenDisc(point) || !ValidPairScreenDisc(a) || !ValidPairScreenDisc(b)) return -100.f;
	const float x = b.x-a.x, y = b.y-a.y;
	const float square = x*x+y*y;
	if (square <= 1e-8f) return PairForegroundGap(point,pointDepth,
		{a.x,a.y,(std::max)(a.radius,b.radius)},(std::min)(nearA,nearB));
	const float t = std::clamp(((point.x-a.x)*x+(point.y-a.y)*y)/square,0.f,1.f);
	const float u = 1.f-t;
	return PairForegroundGap(point,pointDepth,{a.x+x*t,a.y+y*t,a.radius*u+b.radius*t},
		1.f/(u/nearA+t/nearB));
}

// A visible weapon is a shot-quality preference, not a gameplay collision
// or camera-safety gate. A cleaner foreground wins before body composition;
// missing evidence neither blocks a shot nor gets a fictitious reward.
inline float PairWeaponOverlap(float gap) {
	return std::isfinite(gap) && gap > -100.f ? (std::max)(0.f,-gap) : 0.f;
}

// Reserve the lower HUD lane when a foreshortened foreground weapon fills
// it. Clip the span to the actual visible band first: a weapon wholly off
// screen or behind the action should not drive a dolly.
inline float PairLowerForegroundPressure(PairScreenDisc a, float nearA, PairScreenDisc b,
	float nearB, float actionDepth, float xScale) {
	if (!ValidPairScreenDisc(a) || !ValidPairScreenDisc(b) ||
		!(nearA > 0.f && nearB > 0.f && actionDepth > 0.f && xScale > 0.f) ||
		!std::isfinite(nearA) || !std::isfinite(nearB) || !std::isfinite(actionDepth) || !std::isfinite(xScale)) return 0.f;
	const float r = (std::max)(a.radius,b.radius);
	float lo = 0.f, hi = 1.f;
	const auto clip = [&](float from, float to, float low, float high) {
		const float delta = to-from;
		if (std::abs(delta) <= 1e-5f) return from >= low && from <= high;
		const float t0=(low-from)/delta, t1=(high-from)/delta;
		lo=(std::max)(lo,(std::min)(t0,t1));
		hi=(std::min)(hi,(std::max)(t0,t1));
		return hi >= lo;
	};
	if (!clip(a.x,b.x,-xScale-r,xScale+r) || !clip(a.y,b.y,-1.f-r,-.70f+r)) return 0.f;
	const float t = nearA < nearB ? lo : hi;
	const float nearSurface = 1.f/((1.f-t)/nearA+t/nearB);
	const float extent = r + (hi-lo)*std::hypot(b.x-a.x,b.y-a.y);
	return std::clamp(1.f-nearSurface/actionDepth,0.f,1.f)*(std::min)(.35f,extent);
}

inline bool PairPreferShot(float overlap, float composition, float previousOverlap, float previousComposition) {
	return overlap < previousOverlap || (overlap == previousOverlap && composition > previousComposition);
}

inline bool PairBowOverlapNeedsReframe(float overlap) {
	// Screen height is two units. Smaller touches should not churn the cut.
	return std::isfinite(overlap) && overlap > .018f;
}
inline bool PairBowReframeImproves(float prior, float presented, float destination) {
	return PairBowOverlapNeedsReframe(prior) && std::isfinite(presented) && std::isfinite(destination) &&
		presented >= 0.f && destination >= 0.f && presented+.001f < prior && destination+.010f < prior;
}

// A retargeted camera starts at the rendered eye, not the ordinary player
// camera. Reuse the entry response and its authored maximum dolly travel.
inline float PairReframeStep(float dt, float distanceM) {
	if (!std::isfinite(dt) || !std::isfinite(distanceM) || dt <= 0.f || distanceM < 0.f) return 0.f;
	const float elapsed = (std::min)(dt,.10f);
	const float response = -std::expm1(-2.f*elapsed/kPairCameraEnter);
	return distanceM <= 0.f ? response :
		(std::min)(response,kPairHeadDollyMaxM*elapsed/(kPairCameraEnter*distanceM));
}

inline bool PairUsesPreviousPresentation(uint64_t frame, uint64_t submitted) {
	return frame > 1 && submitted == frame - 1;
}

// Match only authored CPU part ranges. Compact rigs reuse the IDs for body
// pieces and must not be mistaken for the inspected weapon.
inline bool PairPresentedSwordPart(uint32_t equipment, uint32_t id, std::size_t partCount) {
	return partCount > 11u && (((equipment & 0x1u) && (id == 18u || id == 19u)) ||
		((equipment & 0x10u) && id >= 28u && id <= 30u));
}

// Small followup: preserve the player's optical axis and projection. Pull
// the shoulder camera back only as far as the composition actually needs.
inline constexpr float kFollowupDollyMaxM = 2.7f;
inline float FollowupDollyRequest(float clipX, float clipY, float clipW) {
	if (!std::isfinite(clipX) || !std::isfinite(clipY) || !std::isfinite(clipW))
		return kFollowupDollyMaxM + 1.f;
	const float requiredDepth = (std::max)({.35f, std::fabs(clipX)/.82f, std::fabs(clipY)/.85f});
	return (std::max)(0.f, requiredDepth - clipW);
}

inline float StepFollowupDolly(float dt, float appliedM, float desiredM, float clearanceM) {
	if (!std::isfinite(dt) || !std::isfinite(appliedM) || !std::isfinite(desiredM) ||
		!std::isfinite(clearanceM) || clearanceM <= 0.f) return 0.f;
	const float alpha = 1.f - std::exp(-(desiredM > appliedM ? 12.f : 9.f) * std::clamp(dt, 0.f, .10f));
	const float next = std::clamp(appliedM + (desiredM-appliedM)*alpha,
		0.f, (std::min)(clearanceM, kFollowupDollyMaxM));
	return next < .02f ? 0.f : next;
}

inline float PairEase(float t) {
	t = std::clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// Seeing a suitable composition late must not jump straight to its final
// position just because combat has been progressing in the normal view.
inline float PairPresentedEntryWeight(float timelineWeight, float visibleSeconds) {
	return (std::min)(timelineWeight, PairEase(visibleSeconds/kPairCameraEnter));
}

// Reusing a shot is a new decision about current geometry, not permission to
// finish a once-valid cinematic behind a wall or across the action axis.
inline bool PairRetainedBoomClear(float spanM, float clearanceM) {
	return std::isfinite(spanM) && spanM >= 0.f && std::isfinite(clearanceM) &&
		clearanceM >= 0.f && (spanM <= .05f || clearanceM >= spanM - .02f);
}

inline bool PairRetainedSideClear(int side, float distanceM, float deadBandM) {
	return (side == -1 || side == 1) && std::isfinite(distanceM) &&
		std::isfinite(deadBandM) && deadBandM >= 0.f && distanceM*static_cast<float>(side) >= -deadBandM;
}

enum class PairCameraSubject { SwordContact, CompanionRelease, Result };

// Owned by one accepted opening. A hit is not itself visual evidence; we can
// only change subject after the actual contact pose was published in frame.
struct PairSwordContactCoverage {
	uint32_t presentedAction = 0;

	bool Witness(uint32_t action, bool hit, bool inContactPose, bool jointView, bool sightClear) {
		if (!action || presentedAction || !hit || !inContactPose || !jointView || !sightClear) return false;
		presentedAction = action;
		return true;
	}
	PairCameraSubject Subject(uint32_t action, bool playerHit, bool partnerHit) const {
		if (!action || presentedAction != action || !playerHit) return PairCameraSubject::SwordContact;
		return partnerHit ? PairCameraSubject::Result : PairCameraSubject::CompanionRelease;
	}
};

struct PairCameraBeat {
	float elapsed = 0.f;
	float exitElapsed = 0.f;
	float landedElapsed = 0.f;
	float crossing = 0.f;
	float lastCombatAge = 0.f;
	float noCombatProgress = 0.f;
	bool started = false;
	bool returning = false;

	void KeepGameplayView() { returning = true; exitElapsed = kPairCameraExit; }

	void Tick(float renderDt, float combatAge, bool actorMotionStarted, bool coordinatedMotion,
		bool ended, bool safeJointImpact = false) {
		const float presentDt = std::isfinite(renderDt) ? (std::max)(0.f, renderDt) : 0.f;
		const float dt = (std::min)(presentDt, .10f);
		if (!started && actorMotionStarted) {
			started = true;
			lastCombatAge = std::isfinite(combatAge) ? combatAge : 0.f;
		}
		if (!started) return;
		elapsed += dt;
		// Combat owns the real deadline. A slow render frame can cover only a
		// capped amount of combat time; do not eject a still progressing pair
		// before its second contact. The independent watchdog only covers a
		// wedged action with no more simulated progress.
		if (std::isfinite(combatAge) && combatAge > lastCombatAge) {
			lastCombatAge = combatAge;
			noCombatProgress = 0.f;
		} else if (!ended) noCombatProgress += presentDt;
		// Keep the actual two-person composition across the joint contact
		// accent; a failure or an unsafe view never earns that hold.
		if (safeJointImpact) landedElapsed += dt;
		returning |= ended ? (!safeJointImpact || landedElapsed >= kPairCameraLandedHold) :
			noCombatProgress >= kPairCameraStallLimit;
		if (returning) exitElapsed += dt;
		else if (coordinatedMotion) crossing = (std::min)(1.f, crossing + dt / .22f);
	}

	float Weight() const {
		return started ? PairEase(elapsed / kPairCameraEnter) *
			(1.f - PairEase(exitElapsed / kPairCameraExit)) : 0.f;
	}
};
} // namespace isekai::companion
