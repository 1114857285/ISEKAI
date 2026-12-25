#include "../../CubeRigCinderOperate.h"
#include "../../CubeRigPoseEvaluationPolicy.h"
#include "../../GameplayTestLevel.h"
#include "../../IsekaiCastleStationHandoff.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>

namespace {
using namespace CubeRigAnimation;
using namespace isekai::character;
using namespace IsekaiCinderOperateCue;
using N=CubeRigNodeId;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"Cinder cue line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); } } while(false)

void CheckClock() {
	using IsekaiCastleBattle::ResolveShotCompletion;
	constexpr float windup=.94f,recovery=3.f;
	CHECK(!Progress(false,false,0,windup,recovery));
	CHECK(!Progress(true,false,0,windup,recovery)); // reached zero but not actually emitted
	CHECK(!Progress(true,true,windup,windup,recovery));
	CHECK(!Progress(false,true,recovery+.01f,windup,recovery));
	CHECK(!Progress(false,true,recovery-kFollowThroughSeconds-.01f,windup,recovery));
	CHECK(!Progress(false,true,(std::numeric_limits<float>::quiet_NaN)(),windup,recovery));
	CHECK(!Progress(true,false,windup,0,recovery) && !Progress(true,false,-.01f,windup,recovery));
	CHECK(Progress(true,false,windup,windup,recovery)==0.f);
	CHECK(CinderOperateTime(*Progress(true,false,1.e-8f,windup,recovery))<kCinderOperateImpact);
	for (const auto byPlayer:{false,true}) {
		const auto fired=ResolveShotCompletion(true,byPlayer);
		const auto canceled=ResolveShotCompletion(false,byPlayer);
		CHECK(!Progress(false,canceled.spendRound,recovery*.5f,windup,recovery));
		const auto moment=Progress(false,fired.spendRound,recovery,windup,recovery);
		CHECK(moment==kReleaseProgress && CinderOperateTime(*moment)==kCinderOperateImpact);
		const auto follow=Progress(false,fired.spendRound,recovery-kFollowThroughSeconds*.5f,windup,recovery);
		CHECK(follow && CinderOperateTime(*follow)>kCinderOperateImpact && *follow<1.f);
	}
	for (float tick:{1.f/30.f,1.f/60.f,1.f/144.f}) {
		float previous=0.f;
		for (float left=windup;left>0.f;left-=tick) {
			const auto p=Progress(true,false,left,windup,recovery);
			CHECK(p && *p>=previous && CinderOperateTime(*p)<kCinderOperateImpact);
			previous=*p;
		}
	}
	CHECK(FacesDevice(0,0,2) && FacesDevice(3.14159265f,0,-2) &&
		!FacesDevice(0,0,-2) && !FacesDevice(0,2,0) && !FacesDevice(0,0,0));
	CHECK(CinderHasFreeLeftHand(1,false,false) && CinderHasFreeLeftHand(0x201,false,false));
	CHECK(!CinderHasFreeLeftHand(1,true,false) && !CinderHasFreeLeftHand(1,false,true));
	for (uint32_t mask:{2u,3u,4u,8u,0x10u,0x20u,0x100u,0x10000u,0x20000u})
		CHECK(!CinderHasFreeLeftHand(mask,false,false));
	CubeRigV2BattlefieldPoseRequest overlay{};
	overlay.contextAction=CubeRigV2ContextAction::CinderOperate;
	overlay.movingWeight=.4f; overlay.gaitPhase=2.f; overlay.braceWeight=.2f;
	CHECK(!NormalizeCubeRigFullOverrideCacheRequest(overlay) && overlay.movingWeight==.4f &&
		overlay.gaitPhase==2.f && overlay.braceWeight==.2f);
}

void CheckCookedTake() {
	CubeRigClipV2Asset source{},sword{};
	std::ifstream sourceFile(kCinderOperatePath),
		idleFile("Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle.cuberigclip");
	CHECK(sourceFile && ReadCubeRigClipV2(source,sourceFile) && MatchesCinderOperateTake(source));
	auto wrong=source;
	wrong.markers.clear(); CHECK(!MatchesCinderOperateTake(wrong));
	wrong=source; wrong.looping=true; CHECK(!MatchesCinderOperateTake(wrong));
	CHECK(idleFile && ReadCubeRigClipV2(sword,idleFile));
	CubeRigV1Pose idle{};
	CHECK(SampleCubeRigClipV2Pose(sword,0.f,true,idle) && EvaluateCubeRigV1ModelPose(idle));
	float maxPalmTravel=0.f;
	for (unsigned n=0;n<=32;++n) {
		const float p=static_cast<float>(n)/32.f;
		CubeRigV1Pose take{},actual=idle;
		CHECK(SampleCubeRigClipV2Pose(source,CinderOperateTime(p),true,take,CubeRigClipSampling::Playback::Once));
		BlendCinderOperateArm(p,actual,take);
		CHECK(EvaluateCubeRigV1ModelPose(actual));
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& a=actual.local[i]; const auto& b=idle.local[i];
			CHECK(a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z &&
				a.scale.x==b.scale.x && a.scale.y==b.scale.y && a.scale.z==b.scale.z);
			const bool left=spec.id==N::LeftClavicle || spec.id==N::LeftShoulder || spec.id==N::LeftElbow ||
				spec.id==N::LeftWrist || spec.id==N::LeftHandSocket;
			if (!left || n==0 || n==32)
				CHECK(a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y && a.rotation.z==b.rotation.z && a.rotation.w==b.rotation.w);
		}
		const auto delta=[&](N id) {
			const auto i=CubeRigNodeIndex(id);
			const auto a=actual.model[i].position,b=idle.model[i].position;
			return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z);
		};
		CHECK(delta(N::RightHandSocket)==0.f && delta(N::LeftFootSocket)==0.f && delta(N::RightFootSocket)==0.f);
		maxPalmTravel=(std::max)(maxPalmTravel,delta(N::LeftHandSocket));
	}
	CHECK(maxPalmTravel>.15f);
}
}

int main() {
	CheckClock(); CheckCookedTake();
	std::printf("Cinder operation: %u cooked pose, real-release clock and equipment safety checks (offline).\n",checks);
}
