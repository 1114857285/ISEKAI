#include "../../CompanionPairCamera.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main() {
	using namespace isekai::companion;
	assert(PairHeadroomDolly(.6f,1.f)==0.f); // leave an already framed shot alone
	PairGroupFrame complete;
	complete.Include(-.5f,.6f,1.2f,.07f,1.f,1.2f);
	complete.Include(.75f,-.70f,1.2f,.08f,1.f,1.2f);
	assert(complete.Fits() && complete.PanTangent(1.f)==0.f);
	PairGroupFrame cutHand;
	cutHand.Include(-1.13f,0.f,1.2f,.13f,1.f,1.2f);
	cutHand.Include(.2f,.1f,1.2f,.08f,1.f,1.2f);
	assert(!cutHand.Fits() && cutHand.PanTangent(1.f)<0.f && cutHand.dollyM>0.f);
	PairGroupFrame cutFoot;
	cutFoot.Include(.2f,-1.05f,1.2f,.1f,1.f,1.2f);
	assert(!cutFoot.Fits() && cutFoot.PanTangent(1.f)==0.f && cutFoot.PitchTangent(1.2f)<0.f);
	PairGroupFrame cutBlade;
	cutBlade.Include(.2f,.97f,1.2f,.06f,1.f,1.2f);
	assert(!cutBlade.Fits() && cutBlade.PanTangent(1.f)==0.f && cutBlade.PitchTangent(1.2f)>0.f);
	PairGroupFrame behind;
	behind.Include(.0f,.0f,.05f,.08f,1.f,1.f);
	assert(!behind.Fits() && behind.PanTangent(1.f)==0.f);
	const float tallActorNeed = PairHeadroomDolly(1.05f,1.f);
	assert(tallActorNeed > .6f && tallActorNeed < 1.f);
	assert(PairHeadroomDolly(1.05f,1.f+tallActorNeed+.02f)==0.f);
	assert(PairHeadroomDolly(.2f, -2.f)>kPairHeadDollyMaxM); // no cinematic behind the lens
	assert(PairHeadroomDolly((std::numeric_limits<float>::quiet_NaN)(),1.f)>kPairHeadDollyMaxM);
	const PairScreenDisc hero{.07f,.08f,.09f}, sameDepthDifferentX{.35f,.08f,.11f};
	const PairScreenDisc nearLargeAndCentered{.08f,.10f,.20f}, verticalClearance{.08f,.45f,.14f};
	assert(PairScreenGap(hero,nearLargeAndCentered)<0.f); // three in-frame heads are not sufficient
	assert(PairScreenGap(hero,sameDepthDifferentX)>.05f && PairScreenGap(hero,verticalClearance)>.10f);
	assert(PairScreenGap(hero,PairScreenDisc{})==-100.f); // failed projection cannot win
	assert(PairForegroundGap(hero,3.f,nearLargeAndCentered,2.7f)<0.f);
	assert(PairForegroundGap(hero,3.f,nearLargeAndCentered,3.2f)>0.f);
	assert(PairPresentedEntryWeight(1.f,0.f)==0.f); // late preview does not snap to final eye
	assert(PairPresentedEntryWeight(1.f,.016f) < .05f);
	assert(PairPresentedEntryWeight(.6f,kPairCameraEnter)==.6f);
	// A held shot preserves the original optical side and both world paths.
	// The neutral band may be axial; the other side is never an escape hatch.
	assert(PairRetainedSideClear(1,.50f,.18f));
	assert(PairRetainedSideClear(-1,-.50f,.18f));
	assert(PairRetainedSideClear(1,-.18f,.18f));
	assert(!PairRetainedSideClear(1,-.19f,.18f));
	assert(!PairRetainedSideClear(0,0.f,.18f));
	assert(!PairRetainedSideClear(1,(std::numeric_limits<float>::quiet_NaN)(),.18f));
	assert(PairRetainedBoomClear(0.f,0.f));
	assert(PairRetainedBoomClear(3.f,2.99f));
	assert(!PairRetainedBoomClear(3.f,2.97f));
	assert(!PairRetainedBoomClear(3.f,0.f));
	assert(!PairRetainedBoomClear(3.f,(std::numeric_limits<float>::quiet_NaN)()));
	PairSwordContactCoverage handoff;
	assert(!handoff.Witness(0,true,true,true,true));
	assert(!handoff.Witness(5,false,true,true,true)); // clear windup is not contact
	assert(!handoff.Witness(5,true,false,true,true)); // don't infer from follow-through
	assert(!handoff.Witness(5,true,true,false,true)); // ordinary camera never qualifies
	assert(!handoff.Witness(5,true,true,true,false)); // real damage behind the rival
	assert(handoff.Subject(5,true,false)==PairCameraSubject::SwordContact);
	assert(handoff.Witness(5,true,true,true,true));
	assert(!handoff.Witness(5,true,true,true,true)); // one witness per motion
	assert(!handoff.Witness(6,true,true,true,true)); // never replace this opening's contact
	assert(handoff.Subject(4,true,false)==PairCameraSubject::SwordContact);
	assert(handoff.Subject(5,false,false)==PairCameraSubject::SwordContact);
	assert(handoff.Subject(5,true,false)==PairCameraSubject::CompanionRelease);
	assert(handoff.Subject(5,true,true)==PairCameraSubject::Result);
	assert(PairSwordContactCoverage{}.Subject(5,true,true)==PairCameraSubject::SwordContact);
	assert(PairForegroundGap(hero,0.f,nearLargeAndCentered,2.7f)==-100.f);
	constexpr float wide = 16.f/9.f;
	assert(PairMarkerFits(hero,wide));
	assert(!PairMarkerFits({.91f*wide,0.f,.09f},wide)); // center in the shot, grip clipped on the side
	assert(!PairMarkerFits({0.f,.88f,.09f},wide));      // likewise at the top edge
	assert(!PairMarkerFits(hero,0.f));
	// The same valid in-frame marker at the action moment can be hidden by
	// a closer rival during the camera blend; a body behind it cannot hide it.
	assert(PairMarkerFits(nearLargeAndCentered,wide));
	assert(PairForegroundGap(hero,3.f,nearLargeAndCentered,2.7f)<0.f);
	assert(PairForegroundGap(hero,3.f,nearLargeAndCentered,3.2f)>0.f);
	const PairScreenDisc bowTop{.07f,.60f,.025f}, bowBottom{.07f,-.40f,.025f};
	assert(PairScreenGap(hero,bowTop)>0.f && PairScreenGap(hero,bowBottom)>0.f);
	assert(PairForegroundSpanGap(hero,3.f,bowTop,2.6f,bowBottom,2.8f)<0.f); // shaft, not either end
	assert(PairForegroundSpanGap(hero,3.f,bowTop,3.6f,bowBottom,3.8f)>0.f); // same overlap, behind face
	assert(PairForegroundSpanGap(hero,3.f,bowTop,2.f,bowBottom,4.f)<0.f); // depth through screen midpoint
	assert(PairForegroundSpanGap(hero,3.f,bowTop,-1.f,bowBottom,4.f)==-100.f);
	const float frontWeapon = PairWeaponOverlap(PairForegroundSpanGap(hero,3.f,bowTop,2.f,bowBottom,2.8f));
	const float behindWeapon = PairWeaponOverlap(PairForegroundSpanGap(hero,3.f,bowTop,3.6f,bowBottom,3.8f));
	assert(frontWeapon > 0.f && behindWeapon == 0.f);
	assert(PairPreferShot(behindWeapon,.1f,frontWeapon,.9f));
	assert(!PairPreferShot(frontWeapon,.9f,behindWeapon,.1f));
	assert(PairPreferShot(0.f,.2f,0.f,.1f) && !PairPreferShot(0.f,.1f,0.f,.2f));
	assert(PairWeaponOverlap(-100.f)==0.f && PairWeaponOverlap((std::numeric_limits<float>::quiet_NaN)())==0.f);
	const PairScreenDisc edgeLeft{-.6f,-.82f,.06f}, edgeRight{.6f,-.82f,.06f};
	assert(PairLowerForegroundPressure(edgeLeft,1.f,edgeRight,3.f,3.5f,1.6f) > .15f);
	assert(PairLowerForegroundPressure(edgeLeft,5.f,edgeRight,6.f,3.5f,1.6f)==0.f);
	assert(PairLowerForegroundPressure({2.1f,-.82f,.06f},1.f,{3.f,-.82f,.06f},1.f,3.5f,1.6f)==0.f);
	assert(PairLowerForegroundPressure({-.6f,-.45f,.06f},1.f,{.6f,-.45f,.06f},1.f,3.5f,1.6f)==0.f);
	assert(PairLowerForegroundPressure({-.4f,-.55f,.05f},1.f,{.5f,-1.4f,.12f},1.f,3.5f,1.6f)>0.f);
	// An overlap appears during a newer draw, after an initially clear shot.
	assert(!PairBowOverlapNeedsReframe(0.f));
	assert(PairBowOverlapNeedsReframe(.05f));
	assert(PairBowReframeImproves(.05f,.047f,.026f));
	assert(!PairBowReframeImproves(.05f,.053f,0.f)); // destination alone is not enough
	assert(!PairBowReframeImproves(.05f,.026f,.046f)); // avoid chasing a near tie
	assert(!PairBowReframeImproves(.05f,-1.f,0.f)); // offscreen/missing sample
	assert(!PairBowReframeImproves(.01f,0.f,0.f)); // tiny overlap keeps the current shot
	assert(PairUsesPreviousPresentation(70,69));
	assert(!PairUsesPreviousPresentation(70,70) && !PairUsesPreviousPresentation(70,68));
	assert(!PairUsesPreviousPresentation(1,0) && !PairUsesPreviousPresentation(0,(std::numeric_limits<uint64_t>::max)()));
	assert(PairPresentedSwordPart(0x1u,18,64) && PairPresentedSwordPart(0x1u,19,64));
	assert(!PairPresentedSwordPart(0x1u,29,64) && !PairPresentedSwordPart(0x1u,20,64));
	assert(PairPresentedSwordPart(0x10u,28,64) && PairPresentedSwordPart(0x10u,30,64));
	assert(!PairPresentedSwordPart(0x10u,19,64) && !PairPresentedSwordPart(0x4u,19,64));
	assert(!PairPresentedSwordPart(0x1u,19,11) && !PairPresentedSwordPart(0x10u,29,11));
	assert(PairReframeStep(0.f,2.f)==0.f);
	assert(PairReframeStep(.016f,-1.f)==0.f);
	assert(PairReframeStep((std::numeric_limits<float>::quiet_NaN)(),2.f)==0.f);
	assert(PairReframeStep(.016f,0.f)>0.f && PairReframeStep(.016f,0.f)<.25f);
	assert(PairReframeStep(.30f,5.f)==PairReframeStep(.10f,5.f));
	for (const float hz : {30.f,60.f,144.f}) {
		const float dt=1.f/hz;
		float distance=2.f;
		for (float time=0.f; time<.25f; time+=dt) {
			const float step=distance*PairReframeStep(dt,distance);
			assert(step>0.f && step<distance && step<=kPairHeadDollyMaxM*dt/kPairCameraEnter+.00001f);
			distance-=step;
		}
		assert(distance<.10f);
	}
	assert(FollowupDollyRequest(.5f, .3f, 1.f) == 0.f);
	assert(std::fabs(FollowupDollyRequest(1.64f, 0.f, .65f) - 1.35f) < 1.e-5f);
	assert(std::fabs(FollowupDollyRequest(0.f, -1.7f, .9f) - 1.10f) < 1.e-5f);
	assert(FollowupDollyRequest(0.f, 0.f, -3.f) > kFollowupDollyMaxM);
	assert(FollowupDollyRequest((std::numeric_limits<float>::quiet_NaN)(), 0.f, 1.f) > kFollowupDollyMaxM);
	assert(StepFollowupDolly(.02f, 1.5f, 1.5f, .2f) == .2f); // wall cuts travel first
	assert(StepFollowupDolly(.02f, 1.5f, 1.5f, 0.f) == 0.f);
	assert(StepFollowupDolly(.03f, 0.f, 0.f, 2.f) == 0.f);
	for (const float dt : {1.f/30.f, 1.f/60.f, 1.f/144.f}) {
		float shoulder = 0.f;
		for (float t=0; t<.5f; t+=dt) {
			const float next = StepFollowupDolly(dt, shoulder, 1.4f, 1.8f);
			assert(next >= shoulder && next <= 1.4f);
			shoulder = next;
		}
		assert(shoulder > 1.35f);
		for (float t=0; t<.55f; t+=dt) {
			const float next = StepFollowupDolly(dt, shoulder, 0.f, 1.8f);
			assert(next >= 0.f && next <= shoulder);
			shoulder = next;
		}
		assert(shoulder == 0.f);
		PairCameraBeat beat;
		for (unsigned i = 0; i < 20; ++i) beat.Tick(dt, 0.f, false, false, false);
		assert(!beat.started && beat.Weight() == 0.f);
		float combatAge = dt;
		beat.Tick(dt, combatAge, true, false, false);
		assert(beat.started && beat.Weight() > 0.f && beat.Weight() < 1.f);
		for (float t=0; t<.25f; t+=dt) beat.Tick(dt, combatAge+=dt, true, false, false);
		assert(beat.Weight() == 1.f && beat.crossing == 0.f);
		for (float t=0; t<.30f; t+=dt) beat.Tick(dt, combatAge+=dt, true, true, false);
		assert(beat.Weight() == 1.f && beat.crossing == 1.f);
		float prior = beat.Weight();
		for (float t=0; t<.30f; t+=dt) {
			beat.Tick(dt, combatAge, false, false, true);
			assert(beat.Weight() <= prior);
			prior = beat.Weight();
		}
		assert(beat.Weight() == 0.f);
		PairCameraBeat landed;
		for (float t=0; t<.45f; t+=dt) landed.Tick(dt,t,true,true,false);
		assert(landed.Weight() == 1.f);
		while (landed.landedElapsed < kPairCameraLandedHold - dt - .0001f) {
			landed.Tick(dt,.45f,false,true,true,true);
			assert(!landed.returning && landed.Weight()==1.f);
		}
		for (float t=0; t<kPairCameraLandedHold+kPairCameraExit+.05f; t+=dt) landed.Tick(dt,.45f,false,true,true,true);
		assert(landed.returning && landed.Weight()==0.f);
		PairCameraBeat aborted;
		PairCameraBeat closeFlank;
		for (float t=0.f; t<.22f; t+=dt) closeFlank.Tick(dt,t,true,false,false);
		assert(closeFlank.crossing==0.f); // a single archer's preparation is not the crossing cue
		for (float t=0.f; t<.125f; t+=dt) closeFlank.Tick(dt,.22f+t,true,true,false);
		assert(PairEase(closeFlank.crossing)>.5f); // both motions actually committed before fast contact
		closeFlank.Tick(dt,.36f,false,true,true,true);
		assert(!closeFlank.returning && closeFlank.Weight()>.99f);
		aborted.Tick(dt, 0.f, true, false, false);
		aborted.KeepGameplayView();
		aborted.Tick(dt, dt, true, true, false);
		assert(aborted.Weight() == 0.f && aborted.crossing == 0.f);
		PairCameraBeat stalled;
		stalled.Tick((std::numeric_limits<float>::quiet_NaN)(), 0.f, true, false, false);
		assert(stalled.Weight() == 0.f);
		for (float t=0; t<kPairCameraStallLimit+kPairCameraExit+.1f; t+=dt) stalled.Tick(dt,0.f,true,false,false);
		assert(stalled.returning && stalled.Weight()==0.f && stalled.crossing==0.f);
	}
	// Reproduce accumulated presentation time overtaking still-live native
	// combat under sparse frames. The old 1.40 s shot cap began to return here.
	PairCameraBeat sparse;
	for (int i=1; i<18; ++i) {
		sparse.Tick(.176f, i/24.f, true, i>=12, false);
		assert(!sparse.returning);
	}
	assert(sparse.elapsed > kPairCameraStallLimit && sparse.crossing == 1.f);
	// Both real contacts now resolve; impact is visible before returning.
	sparse.Tick(.176f, .75f, false, true, true, true);
	assert(!sparse.returning && sparse.Weight() == 1.f);
	for (int i=0; i<4; ++i) sparse.Tick(.176f, .75f, false, true, true, true);
	assert(sparse.returning && sparse.Weight() == 0.f);
	std::puts("PASS: shoulder/pair framing, interruption and return at 30/60/144 Hz; sparse contact and idle watchdog");
}
