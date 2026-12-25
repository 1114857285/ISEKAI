#include "../../CubeRigRunSettle.h"
#include "../../CubeRigLibraryPlayback.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

using namespace isekai::character;
using namespace CubeRigAnimation;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "Run settle line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static void ExerciseState(RunSettleFamily family) {
	RunSettleState s;
	for (int i=0;i<8;++i) CHECK(!s.Update(family,false,false,true,.02f)); // idle is not a stop
	CHECK(!s.Update(family,true,false,true,.08f)); // a wall blocked the run
	CHECK(!s.Update(family,false,false,true,.08f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(!s.Update(family,false,false,false,.08f)); // motor is still braking
	CHECK(!s.Update(family,false,false,true,.02f));
	CHECK(!s.Update(family,false,false,false,.02f)); // position moved again
	CHECK(!s.Update(family,false,false,true,.02f));
	CHECK(s.Update(family,false,false,true,.02f)==0.f);
	CHECK(s.Update(family,false,false,true,0.f)==0.f); // same-frame duplicate
	const auto step=s.Update(family,false,false,true,.02f);
	CHECK(step && *step>0.f && *step<1.f);
	CHECK(!s.Update(family,true,false,true,.02f)); // new input cancels even before next displacement
	CHECK(!s.Update(family,false,false,true,.08f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(s.Update(family,false,false,true,.05f)==0.f);
	CHECK(!s.Update(RunSettleFamily::None,false,false,true,.02f)); // started an action, fell, or lost identity
	CHECK(!s.Update(family,false,false,true,.05f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(!s.Update(family,false,false,true,.11f)); // culled or stalled
	CHECK(!s.Update(family,false,false,true,.08f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(!s.Update(family==RunSettleFamily::Bow ? RunSettleFamily::Neutral : RunSettleFamily::Bow,false,false,true,.05f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(s.Update(family,false,false,true,.05f)==0.f);
	float prev=0.f;
	for (int i=0;i<30;++i) if (const auto t=s.Update(family,false,false,true,.01f)) {
		CHECK(*t>prev && *t<1.f);
		prev=*t;
	}
	CHECK(prev>.8f && !s.Update(family,false,false,true,.05f));
	CHECK(!s.Update(family,true,true,false,.02f));
	CHECK(!s.Update(family,false,false,true,std::numeric_limits<float>::infinity()));
	CHECK(!s.Update(family,false,false,true,.05f));
}

static void CheckSoldierStops() {
	constexpr auto infantry=RunSettleFamily::SwordShield;
	CHECK(UsesRunSettle(true,false,false,true,infantry));
	CHECK(UsesRunSettle(true,false,false,true,RunSettleFamily::Bow));
	CHECK(!UsesRunSettle(false,false,false,true,infantry));
	CHECK(!UsesRunSettle(true,true,false,true,infantry));
	CHECK(!UsesRunSettle(true,false,false,false,infantry));
	CHECK(!UsesRunSettle(true,false,false,true,RunSettleFamily::Neutral));
	CHECK(UsesRunSettle(true,false,true,false,RunSettleFamily::Neutral));
	CHECK(!UsesRunSettle(true,false,true,true,RunSettleFamily::None));

	// Ordinary roster speed (2.05), actual sword walking blend start, and
	// a sample accepted by the motor. No native scene or movement is run.
	constexpr float dt=.02f, blendStart=1.5733508f/1.1f*1.08f;
	const SoldierSettleSample run{SettleSteering::Approach,0,2.05f,0,2.05f,0,.041f,0,1,dt,blendStart};
	const SoldierSettleSample walk{SettleSteering::Approach,0,.85f,0,.85f,0,.017f,0,1,dt,blendStart};
	const SoldierSettleSample hold{SettleSteering::Hold,0,0,0,0,0,0,0,1,dt,blendStart};
	RunSettleState state;
	const auto step=[&](SoldierSettleSample s,RunSettleFamily family=RunSettleFamily::SwordShield) {
		const auto cue=ReadSoldierSettle(s);
		if (!cue) { state={}; return std::optional<float>{}; }
		return state.Update(family,cue->intentHeld,cue->ranForward,cue->stationary,s.seconds,cue->brakingForward);
	};
	const auto expectNoStop=[&](SoldierSettleSample s) {
		state={}; CHECK(!step(run)); CHECK(!step(s)); CHECK(!step(hold)); CHECK(!step(hold));
	};
	CHECK(ReadSoldierSettle(run)->ranForward && ReadSoldierSettle(walk)->brakingForward);
	CHECK(ReadSoldierSettle(hold)->stationary);
	CHECK(!step(walk) && !step(hold) && !step(hold)); // never armed by walking
	CHECK(!step(run) && !step(walk) && !step(walk)); // regular NPC approaches can brake before Hold
	CHECK(!step(hold) && step(hold)==0.f);
	const auto progress=step(hold);
	CHECK(progress && *progress>0.f);
	CHECK(!step(run)); // resume requested, even before interpolating the new pose
	CHECK(!step(hold) && step(hold)==0.f);
	CHECK(!step(hold,RunSettleFamily::GreatSword)); // equipped a different gait family

	auto sample=run;
	sample.dx=sample.dz=0.f; // wants speed but blocked
	expectNoStop(sample);
	sample=run; sample.steering=SettleSteering::Other;
	expectNoStop(sample); // a retreat, orbit or ability is not an approach
	sample=run; sample.desiredZ=-2.05f;
	expectNoStop(sample); // physical motion disagrees with the controller
	sample=run; sample.forwardX=1.f; sample.forwardZ=0.f;
	expectNoStop(sample); // body facing sideways, not a forward clip
	sample=run; sample.acceptedZ=0.f;
	expectNoStop(sample); // colliding mover's displacement cannot arm it alone
	sample=run; sample.dz=.71f;
	expectNoStop(sample); // discontinuity
	sample=run; sample.forwardX=std::numeric_limits<float>::quiet_NaN();
	expectNoStop(sample);

	state={}; CHECK(!step(run));
	for (int i=0;i<16;++i) CHECK(!step(walk));
	CHECK(!step(hold) && !step(hold)); // no stale fast run after a long walk
	state={}; CHECK(!step(run));
	sample=hold; sample.acceptedZ=.25f;
	CHECK(!ReadSoldierSettle(sample)->stationary && !step(sample));
	CHECK(!step(hold) && step(hold)==0.f); // waits for accepted movement to finish
	state={}; CHECK(!step(run));
	sample=hold; sample.desiredZ=.35f;
	CHECK(ReadSoldierSettle(sample)->intentHeld);
	CHECK(!step(sample) && !step(hold) && !step(hold));
	state={}; CHECK(!step(run));
	sample=hold; sample.dx=.015f;
	CHECK(!ReadSoldierSettle(sample));
	CHECK(!step(sample) && !step(hold) && !step(hold)); // shoved while already parked
	state={}; CHECK(!step(run));
	sample=hold; sample.dz=.005f; sample.acceptedZ=.25f;
	CHECK(ReadSoldierSettle(sample) && !ReadSoldierSettle(sample)->stationary && !step(sample));
	CHECK(!step(hold) && step(hold)==0.f); // residual own movement is normal braking
}

static float Gap(DirectX::XMFLOAT3 a,DirectX::XMFLOAT3 b) {
	return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);
}

static void ReadCookedTail(RunSettleFamily family) {
	const auto take=RunSettleClip(family);
	CubeRigClipV2Asset clip{};
	std::ifstream stream(take.path);
	CHECK(stream && ReadCubeRigClipV2(clip,stream) && !clip.looping && std::fabs(clip.duration-take.duration)<.001f);
	CubeRigLibrary::DetailClip detail;
	CHECK(CubeRigLibrary::ReadMatchingDetail(take.path,clip.duration,detail));
	const auto ri=CubeRigNodeIndex(CubeRigNodeId::Root);
	const auto li=CubeRigNodeIndex(CubeRigNodeId::LeftFootSocket);
	const auto fi=CubeRigNodeIndex(CubeRigNodeId::RightFootSocket);
	const auto end=clip.tracks[ri].keys.back().position;
	const auto bind=FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
	CubeRigV1Pose endPose{};
	CHECK(SampleCubeRigClipV2Pose(clip,take.duration,true,endPose,CubeRigClipSampling::Playback::Once));
	CHECK(EvaluateCubeRigV1ModelPose(endPose));
	float rootGap=0.f,footGap=0.f;
	for (const auto& key:clip.tracks[ri].keys) if (key.time>=take.first-.00001f) rootGap=(std::max)(rootGap,Gap(key.position,end));
	CHECK(rootGap<.04f);
	for (int i=0;i<=10;++i) {
		const auto t=RunSettleSourceTime(take,i*.10f);
		CHECK(t>=take.first && t<=take.duration);
		CubeRigV1Pose pose{};
		CubeRigLibrary::DetailPose hands{};
		CHECK(SampleCubeRigClipV2Pose(clip,t,true,pose,CubeRigClipSampling::Playback::Once) &&
			EvaluateCubeRigV1ModelPose(pose) && CubeRigLibrary::SampleDetail(detail,t,hands));
		CHECK(pose.local[ri].position.x==bind.x && pose.local[ri].position.z==bind.z);
		for (auto f:{li,fi}) {
			CHECK(pose.model[f].valid);
			footGap=(std::max)(footGap,Gap(pose.model[f].position,endPose.model[f].position));
		}
	}
	std::cout << take.path << ": source root tail " << rootGap << " m, foot socket variation " << footGap << " m\n";
	CHECK(footGap<.08f); // no late traveling steps in an in-place take
}

static bool SameRotation(DirectX::XMFLOAT4 a,DirectX::XMFLOAT4 b) {
	using namespace DirectX;
	return std::fabs(XMVectorGetX(XMVector4Dot(XMLoadFloat4(&a),XMLoadFloat4(&b))))>.999999f;
}

static void CheckArmedLayer(RunSettleFamily family,const char* idlePath) {
	using N=CubeRigNodeId;
	const auto take=RunSettleClip(family);
	CubeRigClipV2Asset neutral{},armed{};
	std::ifstream source(take.path),idle(idlePath);
	CHECK(source && ReadCubeRigClipV2(neutral,source) && idle && ReadCubeRigClipV2(armed,idle));
	CubeRigV1Pose baseline{};
	CHECK(SampleCubeRigClipV2Pose(armed,.0f,true,baseline));
	CHECK(EvaluateCubeRigV1ModelPose(baseline));
	constexpr N legs[]{N::LeftHip,N::LeftKnee,N::LeftAnkle,N::LeftFootSocket,
		N::RightHip,N::RightKnee,N::RightAnkle,N::RightFootSocket};
	for (const float phase:{-1.f,0.f,.25f,.5f,.75f,1.f,std::numeric_limits<float>::quiet_NaN()}) {
		auto pose=baseline;
		CubeRigV1Pose authored{};
		CHECK(SampleCubeRigClipV2Pose(neutral,RunSettleSourceTime(take,.5f),true,authored));
		ApplyArmedRunSettleLegs(phase,pose,authored);
		CHECK(EvaluateCubeRigV1ModelPose(pose));
		unsigned changed=0;
		for (std::size_t i=0;i<std::size(pose.local);++i) {
			const auto& actual=pose.local[i];
			const auto& original=baseline.local[i];
			const bool leg=std::any_of(std::begin(legs),std::end(legs),[&](N id){return CubeRigNodeIndex(id)==i;});
			CHECK(actual.valid==original.valid && Gap(actual.position,original.position)==0.f);
			if (!actual.valid) continue;
			const bool same=SameRotation(actual.rotation,original.rotation);
			if (leg && !same) ++changed;
			if (!leg) {
				CHECK(same);
				CHECK(Gap(pose.model[i].position,baseline.model[i].position)<.00001f);
			}
		}
		CHECK((phase>0.f && phase<1.f) ? changed>=4u : changed==0u);
	}
}

int main() {
	CHECK(RunSettleFor(CubeRigV2AnimationSet::Ambient,true)==RunSettleFamily::Neutral);
	CHECK(RunSettleFor(CubeRigV2AnimationSet::Ambient,false)==RunSettleFamily::None);
	CHECK(RunSettleFor(CubeRigV2AnimationSet::Archer,false)==RunSettleFamily::Bow);
	CHECK(RunSettleFor(CubeRigV2AnimationSet::SwordShield,true)==RunSettleFamily::SwordShield);
	CHECK(RunSettleFor(CubeRigV2AnimationSet::GreatSword,true)==RunSettleFamily::GreatSword);
	CHECK(RunSettleFor(CubeRigV2AnimationSet::HandAxe,true)==RunSettleFamily::HandAxe);
	CheckSoldierStops();
	for (const auto role:{CubeRigV2AnimationSet::Mage,CubeRigV2AnimationSet::Priest,CubeRigV2AnimationSet::Husk})
		CHECK(RunSettleFor(role,true)==RunSettleFamily::None);
	for (const auto family:{RunSettleFamily::Neutral,RunSettleFamily::Bow}) {
		ExerciseState(family);
		ReadCookedTail(family);
	}
	CheckArmedLayer(RunSettleFamily::SwordShield,"Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip");
	CheckArmedLayer(RunSettleFamily::GreatSword,"Res/Gameplay/CubeRig/Library/Clips/great_sword_pack/great_sword_idle.cuberigclip");
	CheckArmedLayer(RunSettleFamily::HandAxe,"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_idle.cuberigclip");
	for (const auto armed:{RunSettleFamily::SwordShield,RunSettleFamily::GreatSword,RunSettleFamily::HandAxe}) {
		CHECK(RunSettleKeepsWeaponStance(armed));
		ExerciseState(armed);
	}
	RunSettleState swap;
	CHECK(!swap.Update(RunSettleFamily::SwordShield,true,true,false,.02f));
	CHECK(!swap.Update(RunSettleFamily::GreatSword,false,false,true,.05f));
	std::cout << checks << " deterministic settle decisions and asset checks; no scene executed.\n";
}
