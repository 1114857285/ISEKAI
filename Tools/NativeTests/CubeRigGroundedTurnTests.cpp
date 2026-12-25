#include "../../CubeRigGroundedTurnPose.h"
#include "../../CubeMeshHumanoidBind.h"
#include "../../CubeRigLibraryPlayback.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace CubeRigAnimation;
using namespace isekai::character;
using namespace DirectX;
using N=CubeRigNodeId;
using F=AirContactFamily;
using D=GroundTurnDirection;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"Ground turn line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); } } while(false)

void CheckTurnGate() {
	GroundTurnState turn;
	CHECK(!turn.Update(F::Staff,0.f,true,.016f).Active());
	CHECK(!turn.Update(F::Staff,.03f,true,.016f).Active()); // slight yaw settle is not a turn
	const auto right=turn.Update(F::Staff,.40f,true,.016f);
	CHECK(right.Active() && right.side==D::Right && right.sweep>.20f && right.sweep<.27f);
	const auto repeated=turn.Update(F::Staff,.40f,true,0.f);
	CHECK(repeated.sweep==right.sweep && repeated.weight==right.weight);
	const auto easing=turn.Update(F::Staff,.40f,true,.08f);
	CHECK(easing.sweep==right.sweep && easing.weight>0.f && easing.weight<right.weight);
	CHECK(!turn.Update(F::Staff,.40f,true,.08f).Active());
	CHECK(turn.Update(F::Staff,.08f,true,.016f).side==D::Left);
	CHECK(!turn.Update(F::Staff,.08f,false,.016f).Active()); // action, translation or missing footing
	CHECK(!turn.Update(F::Staff,-.4f,true,.016f).Active()); // reacquire, not an animation from a stale angle
	CHECK(!turn.Update(F::Staff,2.2f,true,.016f).Active()); // discontinuity
	CHECK(!turn.Update(F::HandAxe,3.10f,true,.016f).Active());
	CHECK(turn.Update(F::HandAxe,-2.96f,true,.016f).side==D::Right);
	// Different weapon resets the angular phase; a current draw/action clears
	// it again before the viewer can inherit a turn from the ready stance.
	CHECK(!turn.Update(F::Bow,-2.60f,true,.016f).Active());
	CHECK(turn.Update(F::Bow,-2.20f,true,.016f).side==D::Right);
	CHECK(!turn.Update(F::Bow,-1.80f,false,.016f).Active());
	CHECK(!turn.Update(F::Bow,-1.83f,true,.016f).Active());
	CHECK(!turn.Update(F::HandAxe,0.f,true,.11f).Active());
	CHECK(!GroundTurnClip(F::Neutral,D::Right).path);
	for (const auto family:{F::SwordShield,F::GreatSword,F::Bow}) {
		CHECK(GroundTurnSupports(family));
		CHECK(UsesBattlefieldGroundTurn(true,false,true,false,family)); // existing near actor
		CHECK(UsesBattlefieldGroundTurn(true,false,false,true,family)); // released ordinary siege NPC
		CHECK(!UsesBattlefieldGroundTurn(true,false,false,false,family)); // staged, not an adventurer
		CHECK(!UsesBattlefieldGroundTurn(false,false,true,true,family)); // mid/far
		CHECK(!UsesBattlefieldGroundTurn(true,true,true,true,family)); // strategic view
		CHECK(GroundTurnAIStopped(true,0.f,0.f,.03f,.04f));
		CHECK(!GroundTurnAIStopped(true,.06f,.06f,0.f,0.f)); // blocked, still trying to move
		CHECK(!GroundTurnAIStopped(false,0.f,0.f,0.f,0.f));
		CHECK(!GroundTurnAIStopped(true,0.f,0.f,0.f,.17f)); // residual translation
		CHECK(!GroundTurnAIStopped(true,0.f,0.f,NAN,0.f));
		GroundTurnState soldier;
		CHECK(!soldier.Update(family,.0f,true,.016f).Active());
		CHECK(soldier.Update(family,.42f,true,.016f).side==D::Right);
		CHECK(!soldier.Update(family,.60f,false,.016f).Active()); // combat / leaving support cancels
		CHECK(!soldier.Update(family,-.90f,true,.016f).Active()); // no stale turn after interruption
		CHECK(soldier.Update(family,-1.30f,true,.016f).side==D::Left);
	}
}

CubeRigV1Pose Sample(const CubeRigClipV2Asset& clip,float seconds) {
	CubeRigV1Pose pose{};
	CHECK(SampleCubeRigClipV2Pose(clip,seconds,true,pose,CubeRigClipSampling::Playback::Once));
	CHECK(EvaluateCubeRigV1ModelPose(pose));
	return pose;
}
auto Matrix(const CubeRigV1Pose& pose,N node) { return XMLoadFloat4x4(&pose.model[CubeRigNodeIndex(node)].matrix); }
float LowestBoot(const CubeRigV1Pose& pose) {
	return (std::min)(CubeMesh::BootSole(CubeMesh::MakeBootBind(false,false),Matrix(pose,N::LeftAnkle),
		Matrix(pose,N::LeftFootSocket),XMMatrixIdentity()).y,
		CubeMesh::BootSole(CubeMesh::MakeBootBind(false,true),Matrix(pose,N::RightAnkle),
		Matrix(pose,N::RightFootSocket),XMMatrixIdentity()).y);
}
float PelvisYaw(const CubeRigV1Pose& pose) {
	const auto q=XMLoadFloat4(&pose.local[CubeRigNodeIndex(N::Hips)].rotation);
	const auto f=XMVector3Rotate(XMVectorSet(0,0,1,0),q);
	return std::atan2(XMVectorGetX(f),XMVectorGetZ(f));
}

void CheckTake(F family,D side,const char* idlePath) {
	const auto take=GroundTurnClip(family,side);
	CubeRigClipV2Asset clip{},idle{};
	std::ifstream file(take.path),idleFile(idlePath);
	CHECK(file && idleFile && ReadCubeRigClipV2(clip,file) && ReadCubeRigClipV2(idle,idleFile));
	CHECK(!clip.looping && std::fabs(clip.duration-take.endFrame/30.f)<.001f);
	CubeRigLibrary::DetailClip detail{};
	CHECK(CubeRigLibrary::ReadMatchingDetail(take.path,clip.duration,detail));
	float maxLift=0.f;
	CHECK(take.Seconds(1.f)<=take.ReferenceEndSeconds()+.00001f &&
		take.ReferenceEndSeconds()<=clip.duration+.00001f);
	const auto start=Sample(clip,0.f),end=Sample(clip,take.ReferenceEndSeconds());
	for (unsigned i=1;i<=4;++i) {
		const auto source=Sample(clip,take.Seconds(i/4.f));
		const auto angle=std::remainder(PelvisYaw(source)-PelvisYaw(start),XM_2PI)*(side==D::Left ? -1.f : 1.f);
		CHECK(std::fabs(XMConvertToDegrees(angle)-22.5f*i)<8.f);
	}
	if ((family==F::SwordShield || family==F::GreatSword) && side==D::Right) {
		const auto tail=Sample(clip,clip.duration);
		CHECK(take.ReferenceEndSeconds()<clip.duration);
		CHECK(XMConvertToDegrees(std::remainder(PelvisYaw(tail)-PelvisYaw(start),XM_2PI))>100.f);
		CHECK(XMConvertToDegrees(std::remainder(PelvisYaw(end)-PelvisYaw(start),XM_2PI))<91.f);
	}
	for (const float phase:{0.f,.21f,.57f}) {
		const auto stance=Sample(idle,phase*idle.duration);
		bool changedFeet=false;
		for (unsigned i=0;i<=48;++i) {
			const float sweep=i/48.f;
			const float weight=GroundTurnSmooth((sweep-.07f)/.16f)*GroundTurnSmooth((1.f-sweep)/.20f);
			const auto authored=Sample(clip,take.Seconds(sweep));
			auto out=stance;
			ApplyGroundTurnPose({family,side,sweep,weight},out,authored,start,end);
			CHECK(EvaluateCubeRigV1ModelPose(out));
			const auto pelvis=CubeRigNodeIndex(N::Hips);
			const float pelvisLift=out.model[pelvis].position.y-stance.model[pelvis].position.y;
			maxLift=(std::max)(maxLift,std::fabs(pelvisLift));
			for (const auto n:{N::Root,N::Hips,N::Spine,N::Chest,N::Head,N::LeftHandSocket,N::RightHandSocket}) {
				const auto a=Matrix(stance,n),b=Matrix(out,n);
				for (unsigned row=0;row<4;++row) {
					const auto lift=XMVectorSet(0.f,row==3 && n!=N::Root ? pelvisLift : 0.f,0.f,0.f);
					CHECK(XMVector4NearEqual(a.r[row]+lift,b.r[row],XMVectorReplicate(2.e-6f)));
				}
			}
			const float feetOffset=LowestBoot(out)-LowestBoot(stance);
			CHECK(std::isfinite(feetOffset) && std::fabs(feetOffset)<.001f);
			const auto left=CubeRigNodeIndex(N::LeftFootSocket);
			const auto right=CubeRigNodeIndex(N::RightFootSocket);
			const float a=XMVectorGetX(XMVector3Length(XMLoadFloat3(&stance.model[left].position)-XMLoadFloat3(&out.model[left].position)));
			const float b=XMVectorGetX(XMVector3Length(XMLoadFloat3(&stance.model[right].position)-XMLoadFloat3(&out.model[right].position)));
			changedFeet|=(std::max)(a,b)>.04f;
			if (i==0 || i==48) CHECK(a<.00001f && b<.00001f);
		}
		CHECK(changedFeet);
	}
	// Root orientation/scale need not be identity in the pose being blended.
	// A raw local-Y correction would shift the hands and miss the sole plane.
	auto tilted=Sample(idle,.21f*idle.duration);
	auto& tiltedRoot=tilted.local[CubeRigNodeIndex(N::Root)];
	XMStoreFloat4(&tiltedRoot.rotation,XMQuaternionRotationRollPitchYaw(.29f,.71f,-.16f));
	tiltedRoot.scale={1.05f,.96f,1.10f};
	tiltedRoot.position={.13f,.08f,-.31f};
	CHECK(EvaluateCubeRigV1ModelPose(tilted));
	const auto authored=Sample(clip,take.Seconds(.56f));
	auto planted=tilted;
	ApplyGroundTurnPose({family,side,.56f,.90f},planted,authored,start,end);
	CHECK(EvaluateCubeRigV1ModelPose(planted));
	CHECK(std::fabs(LowestBoot(planted)-LowestBoot(tilted))<.001f);
	const auto handDelta=Matrix(planted,N::RightHandSocket).r[3]-Matrix(tilted,N::RightHandSocket).r[3];
	CHECK(std::fabs(XMVectorGetX(handDelta))<2.e-6f && std::fabs(XMVectorGetZ(handDelta))<2.e-6f);
	for (unsigned row=0;row<4;++row)
		CHECK(XMVector4NearEqual(Matrix(planted,N::Root).r[row],Matrix(tilted,N::Root).r[row],XMVectorReplicate(2.e-6f)));

	auto singular=tilted;
	singular.local[CubeRigNodeIndex(N::Root)].scale.y=0.f;
	const auto oldHips=singular.local[CubeRigNodeIndex(N::Hips)].position;
	const auto oldKnee=singular.local[CubeRigNodeIndex(N::LeftKnee)].rotation;
	ApplyGroundTurnPose({family,side,.56f,.90f},singular,authored,start,end);
	CHECK(XMVector3Equal(XMLoadFloat3(&oldHips),XMLoadFloat3(&singular.local[CubeRigNodeIndex(N::Hips)].position)));
	CHECK(XMVector4Equal(XMLoadFloat4(&oldKnee),XMLoadFloat4(&singular.local[CubeRigNodeIndex(N::LeftKnee)].rotation)));

	std::printf("Turn take %s: maximum visual pelvis lift %.4f m\n",take.path,maxLift);
}
}

int main() {
	CheckTurnGate();
	for (const auto side:{D::Left,D::Right}) {
		CheckTake(F::Staff,side,"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_idle.cuberigclip");
		CheckTake(F::HandAxe,side,"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_idle.cuberigclip");
		CheckTake(F::Bow,side,"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip");
		CheckTake(F::SwordShield,side,"Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip");
		CheckTake(F::GreatSword,side,"Res/Gameplay/CubeRig/Library/Clips/great_sword_pack/great_sword_idle.cuberigclip");
	}
	std::printf("Ground turn: %u authored curve, stance and local-space contracts (offline).\n",checks);
}
