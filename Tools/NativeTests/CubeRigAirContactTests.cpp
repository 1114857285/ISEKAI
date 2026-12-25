#include "../../CubeRigAirContact.h"
#include "../../CubeRigAirContactPose.h"
#include "../../CubeMeshHumanoidBind.h"
#include "../../CubeRigLibraryPlayback.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

using namespace isekai::character;
using namespace CubeRigAnimation;
using Phase=AirContactPhase;
using Support=AirContactSupport;
using Family=AirContactFamily;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "Air contact line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static void ExerciseTransitions() {
	AirContactState s;
	CHECK(ReadAirContactSupport(true,-6.f)==Support::Floor);
	CHECK(ReadAirContactSupport(false,-.001f)==Support::Descending);
	CHECK(ReadAirContactSupport(false,6.f)==Support::Rising);
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None); // spawn onto floor
	CHECK(s.Update(Family::Bow,Support::Rising,false,.02f).phase==Phase::None);
	const auto first=s.Update(Family::Bow,Support::Descending,false,.02f);
	CHECK(first.phase==Phase::Fall && first.progress==0.f);
	CHECK(s.Update(Family::Bow,Support::Descending,false,0.f).progress==0.f);
	CHECK(s.Update(Family::Bow,Support::Descending,true,.02f).progress>0.f);
	const auto land=s.Update(Family::Bow,Support::Floor,true,.02f);
	CHECK(land.phase==Phase::Land && land.progress==0.f);
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).progress>0.f);
	CHECK(s.Update(Family::Bow,Support::Floor,false,0.f).phase==Phase::None); // movement may interrupt before the motor updates
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(s.Update(Family::Bow,Support::Descending,true,.04f).phase==Phase::Fall);
	CHECK(s.Update(Family::Bow,Support::Floor,false,.04f).phase==Phase::None); // continue straight into locomotion
	CHECK(s.Update(Family::Bow,Support::Descending,true,.04f).phase==Phase::Fall);
	CHECK(s.Update(Family::Neutral,Support::Floor,true,.04f).phase==Phase::None); // equipment changes at touchdown
	CHECK(s.Update(Family::Neutral,Support::Descending,true,.04f).phase==Phase::Fall);
	for (int i=0;i<12;++i) s.Update(Family::Neutral,Support::Descending,false,.08f);
	CHECK(s.Update(Family::Neutral,Support::Descending,false,.02f).progress==1.f); // non-looping neutral take holds
	CHECK(s.Update(Family::Neutral,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(s.Update(Family::Bow,Support::Descending,true,.02f).progress==0.f);
	for (int i=0;i<10;++i) s.Update(Family::Bow,Support::Descending,false,.10f);
	const auto wrapped=s.Update(Family::Bow,Support::Descending,false,.10f);
	CHECK(wrapped.phase==Phase::Fall && wrapped.progress>0.f && wrapped.progress<.05f);
	CHECK(s.Update(Family::Bow,Support::Invalid,true,.02f).phase==Phase::None); // traversal, hit or action owns pose
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(s.Update(Family::Bow,Support::Descending,true,.04f).phase==Phase::Fall);
	CHECK(s.Update(Family::Bow,Support::Floor,true,.20f).phase==Phase::None); // lost a continuous sample
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(s.Update(Family::Bow,Support::Descending,true,.04f).phase==Phase::Fall);
	CHECK(s.Update(Family::Bow,Support::Floor,true,.04f).phase==Phase::Land);
	for (int i=0;i<8;++i) s.Update(Family::Bow,Support::Floor,true,.10f);
	CHECK(s.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(s.Update(static_cast<Family>(255),Support::Descending,false,.02f).phase==Phase::None);
}

static void ExerciseRunningLanding() {
	const auto travel=[](bool drive,bool aim,float dx,float dz,float vx,float vz) {
		return ReadBowRunLandingTravel(drive,aim,dx,dz,vx,vz,0.f,1.f,.04f,1.1f);
	};
	CHECK(travel(true,false,0.f,.096f,0.f,2.4f)==.096f);
	CHECK(!travel(false,false,0.f,.096f,0.f,2.4f)); // passive drift
	CHECK(!travel(true,true,0.f,.096f,0.f,2.4f)); // aiming or fresh jump
	CHECK(!travel(true,false,0.f,.01f,0.f,2.4f)); // held at an obstacle
	CHECK(!travel(true,false,0.f,.096f,0.f,-2.4f)); // a shove and backwards motor
	CHECK(!travel(true,false,0.f,-.096f,0.f,-2.4f)); // retreat
	CHECK(!travel(true,false,.096f,0.f,2.4f,0.f)); // strafe
	CHECK(!travel(true,false,0.f,1.4f,0.f,2.4f)); // discontinuous sample
	const auto land=[](AirContactState& state) {
		return state.Update(Family::Bow,Support::Floor,false,.04f,.096f);
	};
	AirContactState a,b;
	CHECK(land(a).phase==Phase::None); // walking at loaded/spawned ground is not landing
	for (auto* state:{&a,&b}) {
		CHECK(state->Update(Family::Bow,Support::Descending,false,.04f).phase==Phase::Fall);
		const auto contact=land(*state);
		CHECK(contact.phase==Phase::RunLand && contact.progress==0.f);
	}
	CHECK(a.Update(Family::Bow,Support::Floor,false,.02f,.048f).phase==Phase::RunLand);
	const auto split=a.Update(Family::Bow,Support::Floor,false,.02f,.048f);
	const auto single=land(b);
	CHECK(std::fabs(single.progress-split.progress)<1.e-6f && single.progress>0.f);
	CHECK(a.Update(Family::Bow,Support::Floor,true,.02f).phase==Phase::None); // no synthesized static landing on stop
	CHECK(land(a).phase==Phase::None);
	CHECK(b.Update(Family::Bow,Support::Invalid,false,.02f).phase==Phase::None); // hit/attack/ladder owns the layer
	CHECK(land(b).phase==Phase::None);
	CHECK(a.Update(Family::Bow,Support::Descending,false,.04f).phase==Phase::Fall);
	CHECK(a.Update(Family::HandAxe,Support::Floor,false,.04f,.096f).phase==Phase::None);
	CHECK(a.Update(Family::Bow,Support::Descending,false,.04f).phase==Phase::Fall);
	CHECK(land(a).phase==Phase::RunLand);
	for (int i=0;i<9;++i) CHECK(land(a).phase==Phase::RunLand);
	CHECK(land(a).phase==Phase::None && land(a).phase==Phase::None);
}

static void VerifyRunningLandingTake() {
	using namespace DirectX;
	using N=CubeRigNodeId;
	const auto take=AirContactClip(Family::Bow,Phase::RunLand);
	CHECK(take.path && !AirContactClip(Family::SwordShield,Phase::RunLand).path);
	CubeRigClipV2Asset source{},gait{};
	std::ifstream file(take.path),run("Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip");
	CHECK(file && ReadCubeRigClipV2(source,file) && run && ReadCubeRigClipV2(gait,run));
	CubeRigLibrary::DetailClip detail{};
	CHECK(CubeRigLibrary::ReadMatchingDetail(take.path,source.duration,detail));
	CHECK(std::any_of(source.markers.begin(),source.markers.end(),[&](const auto& mark){
		return mark.name=="LeftFootPlant" && std::fabs(mark.time-take.first)<.00001f; }));
	CHECK(std::any_of(source.markers.begin(),source.markers.end(),[](const auto& mark){
		return mark.name=="RightFootPlant" && std::fabs(mark.time-.3f)<.00001f; }));
	CHECK(!BowRunLandSeconds(source,-.1f) && !BowRunLandSeconds({},.5f));
	const auto root=CubeRigNodeIndex(N::Root),hips=CubeRigNodeIndex(N::Hips);
	const auto rootZ=source.tracks[root].keys[4].position.z;
	bool kneeAbsorbs=false;
	float prev=0.f, lowestChange=0.f,highestChange=0.f;
	for (unsigned i=0;i<=60;++i) {
		const float progress=static_cast<float>(i)/60.f;
		const auto time=BowRunLandSeconds(source,progress);
		CHECK(time && *time>prev && *time>=take.first-.00001f && *time<=take.last+.00001f);
		prev=*time;
		CubeRigV1LocalNodePose curve{};
		CHECK(SampleCubeRigClipV2Track(source.tracks[root],*time,curve));
		CHECK(std::fabs(curve.position.z-rootZ-progress*kBowRunLandDistance)<.00001f);
		CubeRigV1Pose authored{},base{};
		CHECK(SampleCubeRigClipV2Pose(source,*time,true,authored,CubeRigClipSampling::Playback::Once));
		CHECK(SampleCubeRigClipV2Pose(gait,gait.duration*progress,true,base));
		CHECK(std::fabs(authored.local[root].position.z)<.00001f);
		auto result=base;
		ApplyBowRunningLanding(progress,result,authored);
		CHECK(EvaluateCubeRigV1ModelPose(result) && EvaluateCubeRigV1ModelPose(base));
		CHECK(result.local[hips].position.x==base.local[hips].position.x && result.local[hips].position.z==base.local[hips].position.z);
		const auto deltaY=result.model[hips].position.y-base.model[hips].position.y;
		for (const auto node:{N::Root,N::Spine,N::Head,N::LeftHandSocket,N::RightHandSocket,N::WeaponTip}) {
			const auto n=CubeRigNodeIndex(node);
			const auto before=XMLoadFloat4x4(&base.model[n].matrix), after=XMLoadFloat4x4(&result.model[n].matrix);
			const auto eps=XMVectorReplicate(.00002f);
			for (unsigned axis=0;axis<3;++axis) CHECK(XMVector4NearEqual(before.r[axis],after.r[axis],eps));
			CHECK(XMVector4NearEqual(before.r[3]+XMVectorSet(0.f,node==N::Root ? 0.f : deltaY,0.f,0.f),after.r[3],eps));
		}
		const auto sole=[](const CubeRigV1Pose& pose) {
			const auto m=[&](N n){return XMLoadFloat4x4(&pose.model[CubeRigNodeIndex(n)].matrix);};
			return (std::min)(CubeMesh::BootSole(CubeMesh::MakeBootBind(false,false),m(N::LeftAnkle),m(N::LeftFootSocket),XMMatrixIdentity()).y,
				CubeMesh::BootSole(CubeMesh::MakeBootBind(false,true),m(N::RightAnkle),m(N::RightFootSocket),XMMatrixIdentity()).y);
		};
		const float rise=sole(result)-sole(base);
		CHECK(std::isfinite(rise) && std::fabs(rise)<.001f);
		lowestChange=(std::min)(lowestChange,rise); highestChange=(std::max)(highestChange,rise);
		const auto knee=CubeRigNodeIndex(N::LeftKnee);
		const auto angle=std::fabs(XMVectorGetX(XMQuaternionDot(XMLoadFloat4(&result.local[knee].rotation),
			XMLoadFloat4(&base.local[knee].rotation))));
		kneeAbsorbs|=deltaY<-.06f && angle<.995f;
		if (i==0 || i==60) CHECK(std::fabs(deltaY)<1.e-6f && std::fabs(rise)<1.e-6f && angle>.99999f);
	}
	CHECK(kneeAbsorbs);
	std::cout << "Run-landing sole separation from ordinary gait: " << lowestChange << ".." << highestChange << " m\n";
}

static void VerifyTake(Family family,Phase phase) {
	const auto take=AirContactClip(family,phase);
	CHECK(take.path && take.first>=0.f && take.Span()>0.f && take.Seconds(1.f)<=take.duration+.00001f);
	CubeRigClipV2Asset clip{};
	std::ifstream stream(take.path);
	CHECK(stream && ReadCubeRigClipV2(clip,stream) && clip.looping==take.looping && std::fabs(clip.duration-take.duration)<.001f);
	CubeRigLibrary::DetailClip detail{};
	CHECK(CubeRigLibrary::ReadMatchingDetail(take.path,clip.duration,detail));
	const auto root=CubeRigNodeIndex(CubeRigNodeId::Root);
	const auto bind=FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
	const auto leftFoot=CubeRigNodeIndex(CubeRigNodeId::LeftFootSocket);
	const auto rightFoot=CubeRigNodeIndex(CubeRigNodeId::RightFootSocket);
	const auto leftGrip=CubeRigNodeIndex(CubeRigNodeId::LeftHandSocket);
	const auto rightGrip=CubeRigNodeIndex(CubeRigNodeId::RightHandSocket);
	float minFloor=(std::numeric_limits<float>::infinity)(),maxFloor=-minFloor;
	float minGrip=minFloor,maxGrip=-minFloor;
	for (int i=0;i<=24;++i) {
		const auto t=take.Seconds(i/24.f);
		CubeRigV1Pose pose{};
		CubeRigLibrary::DetailPose hands{};
		CHECK(SampleCubeRigClipV2Pose(clip,t,true,pose,CubeRigClipSampling::Playback::Once) &&
			EvaluateCubeRigV1ModelPose(pose) && CubeRigLibrary::SampleDetail(detail,t,hands));
		CHECK(pose.local[root].position.x==bind.x && pose.local[root].position.z==bind.z);
		CHECK(pose.model[leftFoot].valid && pose.model[rightFoot].valid && pose.model[leftGrip].valid && pose.model[rightGrip].valid);
		const float lower=(std::min)(pose.model[leftFoot].position.y,pose.model[rightFoot].position.y);
		minFloor=(std::min)(minFloor,lower);
		maxFloor=(std::max)(maxFloor,lower);
		const auto l=pose.model[leftGrip].position,r=pose.model[rightGrip].position;
		const float grip=std::sqrt((l.x-r.x)*(l.x-r.x)+(l.y-r.y)*(l.y-r.y)+(l.z-r.z)*(l.z-r.z));
		minGrip=(std::min)(minGrip,grip);
		maxGrip=(std::max)(maxGrip,grip);
	}
	std::cout << take.path << ": lowest foot socket at " << minFloor << ".." << maxFloor << " m\n";
	if (phase==Phase::Land) {
		if (AirContactKeepsWeaponStance(family)) CHECK(minFloor>=0.f && maxFloor<.065f);
		else CHECK(minFloor>=0.f && maxFloor-minFloor<.03f);
	}
	if (family==Family::SwordShield || family==Family::GreatSword) {
		CHECK(minFloor>.03f && maxFloor<.14f);
		if (family==Family::GreatSword) CHECK(minGrip>.55f && maxGrip<.62f && maxGrip-minGrip<.025f);
	}
}

static void VerifyLowerBodyStance(Family family,const char* idlePath) {
	using namespace DirectX;
	using N=CubeRigNodeId;
	CubeRigClipV2Asset idle{},clip{};
	std::ifstream idleFile(idlePath);
	const auto land=AirContactClip(family,Phase::Land), fall=AirContactClip(family,Phase::Fall);
	std::ifstream contactFile(land.path);
	CHECK(idleFile && ReadCubeRigClipV2(idle,idleFile) && contactFile && ReadCubeRigClipV2(clip,contactFile));
	const auto sample=[](const CubeRigClipV2Asset& source,float t) {
		CubeRigV1Pose pose{};
		CHECK(SampleCubeRigClipV2Pose(source,t,true,pose,CubeRigClipSampling::Playback::Once));
		return pose;
	};
	const auto pelvis=CubeRigNodeIndex(N::Hips);
	const auto lowerSole=[&](const CubeRigV1Pose& pose) {
		const auto m=[&](N n){return XMLoadFloat4x4(&pose.model[CubeRigNodeIndex(n)].matrix);};
		return (std::min)(CubeMesh::BootSole(CubeMesh::MakeBootBind(false,false),m(N::LeftAnkle),m(N::LeftFootSocket),XMMatrixIdentity()).y,
			CubeMesh::BootSole(CubeMesh::MakeBootBind(false,true),m(N::RightAnkle),m(N::RightFootSocket),XMMatrixIdentity()).y);
	};
	for (float idleProgress:{0.f,.25f,.65f}) {
		auto base=sample(idle,idle.duration*idleProgress);
		CHECK(EvaluateCubeRigV1ModelPose(base));
		const auto foot=CubeRigNodeIndex(N::LeftFootSocket);
		const float bindSole=lowerSole(base);
		bool absorbsContact=false;
		for (unsigned i=0;i<=60;++i) {
			const auto progress=static_cast<float>(i)/60.f;
			auto pose=base;
			ApplyAirContactLowerBody(Phase::Land,progress,pose,sample(clip,land.Seconds(progress)));
			CHECK(EvaluateCubeRigV1ModelPose(pose));
			CHECK(pose.local[pelvis].position.x==base.local[pelvis].position.x &&
				pose.local[pelvis].position.z==base.local[pelvis].position.z);
			const auto vert=pose.model[pelvis].position.y-base.model[pelvis].position.y;
			const auto near=[](FXMVECTOR p,FXMVECTOR q) {return XMVector4NearEqual(p,q,XMVectorReplicate(2.e-5f));};
			for (const auto n:{N::Root,N::Chest,N::Head,N::RightWrist,N::LeftWrist,N::RightHandSocket,N::LeftHandSocket}) {
				const auto index=CubeRigNodeIndex(n);
				const auto original=XMLoadFloat4x4(&base.model[index].matrix);
				const auto changed=XMLoadFloat4x4(&pose.model[index].matrix);
				const auto delta=XMVectorSet(0.f,n==N::Root?0.f:vert,0.f,0.f);
				CHECK(near(original.r[0],changed.r[0])&&near(original.r[1],changed.r[1])&&near(original.r[2],changed.r[2])&&near(original.r[3]+delta,changed.r[3]));
			}
			const auto sole=lowerSole(pose);
			CHECK(std::isfinite(sole) && std::fabs(sole-bindSole)<.09f); // original presentation root offsets the same support shape
			const auto knee=CubeRigNodeIndex(N::LeftKnee);
			const auto kneeDot=std::fabs(XMVectorGetX(XMQuaternionDot(XMLoadFloat4(&pose.local[knee].rotation),
				XMLoadFloat4(&base.local[knee].rotation))));
			absorbsContact|=vert<-.06f && kneeDot<.995f;
			if (i==0) {
				auto outgoing=base;
				ApplyAirContactLowerBody(Phase::Fall,1.f,outgoing,sample(clip,fall.Seconds(1.f)));
				CHECK(EvaluateCubeRigV1ModelPose(outgoing));
				CHECK(near(XMLoadFloat3(&outgoing.model[foot].position),XMLoadFloat3(&pose.model[foot].position)));
			}
			if(i==60) CHECK(near(XMLoadFloat3(&base.model[foot].position),XMLoadFloat3(&pose.model[foot].position)));
		}
		CHECK(absorbsContact); // feet may stay planted; absorb with the pelvis and knee, not a foot lift
	}
}

static void VerifyArmedTransition(Family family) {
	CHECK(UsesBattlefieldAirContact(true,false,family));
	CHECK(!UsesBattlefieldAirContact(false,false,family));
	CHECK(!UsesBattlefieldAirContact(true,true,family));
	const auto fall=AirContactClip(family,Phase::Fall),land=AirContactClip(family,Phase::Land);
	CHECK(std::string(fall.path)==land.path && fall.Seconds(1.f)==land.Seconds(0.f));
	AirContactState playback;
	CHECK(playback.Update(family,Support::Rising,false,.02f).phase==Phase::None);
	CHECK(playback.Update(family,Support::Descending,false,.02f).progress==0.f);
	CHECK(playback.Update(family,Support::Descending,false,.10f).progress==1.f);
	CHECK(playback.Update(family,Support::Descending,false,.10f).progress==1.f);
	CHECK(playback.Update(family,Support::Floor,true,.02f).phase==Phase::Land);
	CHECK(playback.Update(family,Support::Floor,true,.02f).progress>0.f);
	CHECK(playback.Update(family,Support::Floor,false,.02f).phase==Phase::None);
	CHECK(playback.Update(family,Support::Descending,false,.02f).phase==Phase::Fall);
	CHECK(playback.Update(family,Support::Invalid,true,.02f).phase==Phase::None); // action/traversal takes precedence
	CHECK(playback.Update(family,Support::Floor,true,.02f).phase==Phase::None);
	CHECK(playback.Update(Family::Bow,Support::Descending,true,.02f).phase==Phase::Fall);
	CHECK(playback.Update(family,Support::Floor,true,.02f).phase==Phase::None); // changed loadout before touching down
}

int main() {
	CHECK(AirContactFor(CubeRigV2AnimationSet::Ambient,true)==Family::Neutral);
	CHECK(AirContactFor(CubeRigV2AnimationSet::Ambient,false)==Family::None);
	CHECK(AirContactFor(CubeRigV2AnimationSet::Archer,false)==Family::Bow);
	CHECK(AirContactFor(CubeRigV2AnimationSet::SwordShield,false)==Family::SwordShield);
	CHECK(AirContactFor(CubeRigV2AnimationSet::GreatSword,false)==Family::GreatSword);
	CHECK(!UsesBattlefieldAirContact(true,false,Family::None));
	CHECK(AirContactFor(CubeRigV2AnimationSet::Husk,true)==Family::None);
	for (const auto set:{CubeRigV2AnimationSet::Mage,CubeRigV2AnimationSet::Priest,
		CubeRigV2AnimationSet::FrostInvoker,CubeRigV2AnimationSet::ReedPriest})
		CHECK(AirContactFor(set,true)==Family::Staff);
	CHECK(AirContactFor(CubeRigV2AnimationSet::HandAxe,true)==Family::HandAxe);
	CHECK(!AirContactKeepsWeaponStance(Family::SwordShield) && !AirContactKeepsWeaponStance(Family::GreatSword) &&
		!AirContactKeepsWeaponStance(Family::Bow) && !AirContactKeepsWeaponStance(Family::Neutral));
	CHECK(AirContactKeepsWeaponStance(Family::Staff) && AirContactKeepsWeaponStance(Family::HandAxe));
	CHECK(!AirContactClip(Family::Neutral,Phase::Land).path);
	ExerciseTransitions();
	ExerciseRunningLanding();
	VerifyRunningLandingTake();
	VerifyTake(Family::Neutral,Phase::Fall);
	VerifyTake(Family::Bow,Phase::Fall);
	VerifyTake(Family::Bow,Phase::Land);
	for (const auto family:{Family::SwordShield,Family::GreatSword,Family::Staff,Family::HandAxe}) {
		VerifyArmedTransition(family);
		VerifyTake(family,Phase::Fall);
		VerifyTake(family,Phase::Land);
	}
	VerifyLowerBodyStance(Family::Staff,"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle.cuberigclip");
	VerifyLowerBodyStance(Family::Staff,"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_03.cuberigclip");
	VerifyLowerBodyStance(Family::Staff,"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle_04.cuberigclip");
	VerifyLowerBodyStance(Family::HandAxe,"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_idle.cuberigclip");
	std::cout << checks << " asset and air-contact presentation contracts; no scene executed.\n";
}
