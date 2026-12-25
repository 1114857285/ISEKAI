#include "../../ThirdPersonCameraBoomRecovery.h"
#include "../../IsekaiSiegeWardCamera.h"

#include <cstdlib>
#include <cstdio>

using isekai::camera::BoomRecovery;
using isekai::camera::RecoverToSweptLimit;

static int checks;
#define REQUIRE(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (false)

int main() {
	constexpr float hold=.18f, damping=6.f;
	// Replay the existing room sample: a further wall still blocks the ideal
	// arm but does not justify holding the camera at its old doorway distance.
	BoomRecovery arm{.945377f,hold};
	const auto waiting=RecoverToSweptLimit(arm,3.28378f,hold,damping,.1f);
	REQUIRE(waiting.distance==arm.distance && waiting.holdSeconds>0.f);
	const auto opening=RecoverToSweptLimit(waiting,3.28378f,hold,damping,.1f);
	REQUIRE(opening.holdSeconds==0.f && opening.distance>arm.distance && opening.distance<3.28378f);
	for(int i=0;i<24;++i) {
		const auto next=RecoverToSweptLimit(arm,3.28378f,hold,damping,1.f/60.f);
		REQUIRE(next.distance>=arm.distance && next.distance<=3.28378f);
		arm=next;
	}
	REQUIRE(arm.distance>2.6f);
	const auto retracted=RecoverToSweptLimit(arm,.71f,hold,damping,1.f/60.f);
	REQUIRE(retracted.distance==.71f && retracted.holdSeconds==hold);
	const auto equal=RecoverToSweptLimit(retracted,.71f,hold,damping,.05f);
	REQUIRE(equal.distance==.71f && equal.holdSeconds<hold);
	const auto frozen=RecoverToSweptLimit(arm,4.35f,hold,damping,0.f);
	REQUIRE(frozen.distance==arm.distance && frozen.holdSeconds==arm.holdSeconds);
	const auto step=RecoverToSweptLimit({.95f,hold},3.28f,hold,damping,.31f);
	const auto twoStep=RecoverToSweptLimit(RecoverToSweptLimit({.95f,hold},3.28f,hold,damping,.11f),3.28f,hold,damping,.20f);
	REQUIRE(std::abs(step.distance-twoStep.distance)<1e-5f);

	using IsekaiSiegeTestMaps::Map;
	using isekai::camera::AllowSiegeFollowedActorNearCoverage;
	using isekai::camera::SiegeWardCameraScope;
	struct Rig {
		bool collisionRecoverWithinClearSpan=false;
		bool collisionDistanceInitialized=true;
		bool collisionWasBlocked=false;
		float collisionResolvedDistance=4.35f;
		float collisionAvailableDistance=4.35f;
	};
	for (const auto map:{Map::Castle,Map::City}) {
		Rig rig;
		SiegeWardCameraScope round;
		REQUIRE(!AllowSiegeFollowedActorNearCoverage(map,rig));
		round.Begin(map,rig);
		REQUIRE(rig.collisionRecoverWithinClearSpan && !rig.collisionDistanceInitialized);
		REQUIRE(!AllowSiegeFollowedActorNearCoverage(map,rig));
		rig.collisionDistanceInitialized=true;
		REQUIRE(!AllowSiegeFollowedActorNearCoverage(map,rig)); // open street
		rig.collisionWasBlocked=true;
		rig.collisionResolvedDistance=.945377f;
		rig.collisionAvailableDistance=3.28378f;
		REQUIRE(AllowSiegeFollowedActorNearCoverage(map,rig)); // doorframe / distant wall
		rig.collisionWasBlocked=false;
		REQUIRE(AllowSiegeFollowedActorNearCoverage(map,rig)); // still extending
		REQUIRE(!AllowSiegeFollowedActorNearCoverage(Map::Original,rig));
		rig.collisionResolvedDistance=rig.collisionAvailableDistance;
		REQUIRE(!AllowSiegeFollowedActorNearCoverage(map,rig));
		round.Begin(map,rig); // same visit must not overwrite original policy
		REQUIRE(rig.collisionDistanceInitialized);
		round.Restore(rig);
		REQUIRE(!rig.collisionRecoverWithinClearSpan && !rig.collisionDistanceInitialized);
	}
	Rig previousMode{true,true,true};
	SiegeWardCameraScope original;
	original.Begin(Map::Original,previousMode);
	original.Restore(previousMode);
	REQUIRE(previousMode.collisionRecoverWithinClearSpan && previousMode.collisionDistanceInitialized);
	SiegeWardCameraScope newVisit;
	newVisit.Begin(Map::City,previousMode);
	REQUIRE(!previousMode.collisionDistanceInitialized);
	previousMode.collisionDistanceInitialized=true;
	newVisit.Restore(previousMode);
	REQUIRE(previousMode.collisionRecoverWithinClearSpan && !previousMode.collisionDistanceInitialized);
	std::printf("Camera boom recovery: %d pure policy checks passed\n",checks);
}
