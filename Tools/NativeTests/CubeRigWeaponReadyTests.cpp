#include "../../CubeRigWeaponReady.h"
#include "../../CubeRigShieldImpact.h"
#include "../../CubeRigPoseEvaluationPolicy.h"
#include "../../GameplayTestLevel.h"
#include "../../IsekaiCastleWallArcherSidearm.h"

#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace CubeRigAnimation;
using namespace isekai::character;
using namespace IsekaiCastleMap;
using N=CubeRigNodeId;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "WeaponReady line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while(false)

static void CheckCue() {
	WallArcherSidearmDecision state;
	CHECK(state.Advance(true,1.f,false,.02f)==WallArcherSwap::None);
	CHECK(!WallArcherReadyCue{}.Progress(0.));
	const WallArcherReadyCue draw{state.Advance(true,1.f,true,.02f),.125};
	CHECK(draw.kind==WallArcherSwap::DrawSword && draw.Progress(.125)==0.f);
	CHECK(!draw.Progress(.0) && !draw.Progress(.125+static_cast<double>(kWallArcherSwapTime)));
	CHECK(std::fabs(draw.Progress(.125+.5*kWallArcherSwapTime).value()-.5f)<.00001f);
	CHECK(!draw.Progress((std::numeric_limits<double>::quiet_NaN)()));
	const WallArcherReadyCue restore{state.Advance(true,100.f,true,kWallArcherClearTime),1.};
	CHECK(restore.kind==WallArcherSwap::ReadyBow && restore.Progress(1.)==0.f && !draw.Progress(1.));
}

static void CheckTake(CubeRigV2AnimationSet set,WeaponReadyTake take,const char* basePath,N palm,N otherPalm) {
	std::ifstream baked(take.path),baseFile(basePath);
	CubeRigClipV2Asset clip{},baseAsset{};
	CHECK(take.path && take.first<take.last && take.last<=take.duration);
	CHECK(baked && ReadCubeRigClipV2(clip,baked) && !clip.looping && std::fabs(clip.duration-take.duration)<.001f);
	CHECK(baseFile && ReadCubeRigClipV2(baseAsset,baseFile));
	CubeRigV1Pose base{};
	CHECK(SampleCubeRigClipV2Pose(baseAsset,0.f,true,base) && EvaluateCubeRigV1ModelPose(base));
	bool heldPalmMoved=false;
	for (int step=0;step<=16;++step) {
		const float progress=step/16.f;
		CubeRigV1Pose selected{},test=base;
		CHECK(SampleCubeRigClipV2Pose(clip,take.Time(progress),true,selected,CubeRigClipSampling::Playback::Once));
		BlendWeaponReadyArm(set,progress,test,selected);
		unsigned targeted=0;
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& b=base.local[i]; const auto& t=test.local[i];
			CHECK(b.position.x==t.position.x && b.position.y==t.position.y && b.position.z==t.position.z &&
				b.scale.x==t.scale.x && b.scale.y==t.scale.y && b.scale.z==t.scale.z);
			const bool affects=WeaponReadyAffects(set,spec.id);
			if (affects) ++targeted;
			if (!affects || step==0 || step==16)
				CHECK(b.rotation.x==t.rotation.x && b.rotation.y==t.rotation.y && b.rotation.z==t.rotation.z && b.rotation.w==t.rotation.w);
		}
		CHECK(targeted==5);
		CHECK(EvaluateCubeRigV1ModelPose(test));
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto& node=test.model[CubeRigNodeIndex(spec.id)];
			CHECK(node.valid && std::isfinite(node.position.x) && std::isfinite(node.position.y) && std::isfinite(node.position.z));
		}
		const auto deltaSq=[&](N n) {
			const auto i=CubeRigNodeIndex(n);
			const auto& a=test.model[i].position;
			const auto& b=base.model[i].position;
			const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
			return x*x+y*y+z*z;
		};
		CHECK(deltaSq(N::LeftFootSocket)==0.f && deltaSq(N::RightFootSocket)==0.f && deltaSq(N::Head)==0.f && deltaSq(otherPalm)==0.f);
		heldPalmMoved |= deltaSq(palm)>.03f*.03f;
	}
	CHECK(heldPalmMoved);
}

static void CheckShieldImpact() {
	using namespace CharacterShieldDefense;
	auto shield=Standard();
	CHECK(!ReadShieldImpactProgress(shield,true,true));
	CHECK(!Intercept(shield,true,false,8.f).Blocked() && !ReadShieldImpactProgress(shield,true,true));
	CHECK(InterceptAtPlate(shield,8.f).FullyBlocked());
	CHECK(ReadShieldImpactProgress(shield,true,true)==0.f && shield.remaining==kStandardDurability-8.f);
	shield.contactPulse=kContactPulseSeconds*.5f;
	CHECK(ReadShieldImpactProgress(shield,true,true)==.5f);
	CHECK(!ReadShieldImpactProgress(shield,false,true) && !ReadShieldImpactProgress(shield,true,false));
	CHECK(InterceptAtPlate(shield,99.f).broke && !ReadShieldImpactProgress(shield,true,true));
	shield=Standard();
	shield.contactPulse=(std::numeric_limits<float>::quiet_NaN)();
	CHECK(!ReadShieldImpactProgress(shield,true,true));
	shield.contactPulse=kContactPulseSeconds+.01f;
	CHECK(!ReadShieldImpactProgress(shield,true,true));
	CHECK(!ShieldImpactClip(CubeRigV2AnimationSet::Archer).path);
	CubeRigV2BattlefieldPoseRequest display{};
	display.contextAction=CubeRigV2ContextAction::ShieldImpact; display.movingWeight=.7f; display.braceWeight=.9f;
	CHECK(!NormalizeCubeRigFullOverrideCacheRequest(display) && display.movingWeight==.7f && display.braceWeight==.9f);
	CheckTake(CubeRigV2AnimationSet::SwordShield,ShieldImpactClip(CubeRigV2AnimationSet::SwordShield),
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip",N::RightHandSocket,N::LeftHandSocket);
}

int main() {
	CheckCue();
	CHECK(!WeaponReadyClip(CubeRigV2AnimationSet::GreatSword).path);
	CHECK(WeaponReadyBlend(0.f)==0.f && WeaponReadyBlend(.45f)==1.f && WeaponReadyBlend(1.f)==0.f);
	CHECK(WeaponReadyBlend((std::numeric_limits<float>::quiet_NaN)())==0.f);
	CubeRigV2BattlefieldPoseRequest request{};
	request.contextAction=CubeRigV2ContextAction::SiegeWeaponReady;
	request.movingWeight=.7f;
	CHECK(!NormalizeCubeRigFullOverrideCacheRequest(request) && request.movingWeight==.7f);
	CheckTake(CubeRigV2AnimationSet::SwordShield,WeaponReadyClip(CubeRigV2AnimationSet::SwordShield),
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle.cuberigclip",N::RightHandSocket,N::LeftHandSocket);
	CheckTake(CubeRigV2AnimationSet::Archer,WeaponReadyClip(CubeRigV2AnimationSet::Archer),
		"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",N::LeftHandSocket,N::RightHandSocket);
	CheckShieldImpact();
	std::cout << checks << " weapon-ready and shield impact contract/asset checks; no game executed.\n";
}
