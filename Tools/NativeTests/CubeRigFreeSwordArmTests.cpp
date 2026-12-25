#include "../../CubeRigFreeSwordArm.h"
#include "../../CombatWeaponGeometry.h"
#include "../../RoadwornEquipment.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace {
using namespace DirectX;
using namespace CubeRigAnimation;
using namespace isekai::character;
using N=CubeRigNodeId;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"Free sword arm line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); } } while(false)

auto Load(const char* path) {
	std::ifstream stream(path);
	CubeRigClipV2Asset clip{};
	CHECK(stream && ReadCubeRigClipV2(clip,stream) && clip.looping);
	return clip;
}
float PositionGap(const CubeRigV1Pose& a,const CubeRigV1Pose& b,N n) {
	const auto i=CubeRigNodeIndex(n);
	return XMVectorGetX(XMVector3Length(XMLoadFloat3(&a.model[i].position)-XMLoadFloat3(&b.model[i].position)));
}
bool SameRotation(DirectX::XMFLOAT4 a,DirectX::XMFLOAT4 b) {
	return std::fabs(XMVectorGetX(XMVector4Dot(XMQuaternionNormalize(XMLoadFloat4(&a)),
		XMQuaternionNormalize(XMLoadFloat4(&b)))))>.99999f;
}
void CheckGear() {
	using namespace isekai::equipment;
	CHECK(CombatHasFreeHandWithSword(0x1u));
	CHECK(CombatHasFreeHandWithSword(0x1u|InnerLinen|RoadVest|RoadIronFinish));
	for (const uint32_t other:{Shield,0x04u,0x20u,0x08u,0x10u,0x100u,kCombatHandAxe,kCombatBareHusk}) {
		CHECK(!CombatHasFreeHandWithSword(other));
		CHECK(!CombatHasFreeHandWithSword(other|0x01u));
	}
	CHECK(!CombatHasFreeHandWithSword(0u) && !CombatHasFreeHandWithSword(InnerLinen));
	CHECK(!CombatHasFreeHandWithSword(CombatPresentedEquipmentMask(0x01u,true)));
	CHECK(CombatHasTwoHandedGreatSwordGrip(0x10u|RoadVest));
	CHECK(!CombatHasTwoHandedGreatSwordGrip(0x10u|Shield));
}
void CheckSample(const CubeRigClipV2Asset& clip,float seconds) {
	CubeRigV1Pose full{};
	FreeArmRotations arm{};
	CHECK(SampleCubeRigClipV2Pose(clip,seconds,true,full));
	CHECK(SampleFreeSwordArm(clip,seconds,arm));
	for (std::size_t i=0;i<arm.size();++i)
		CHECK(SameRotation(arm[i],full.local[CubeRigNodeIndex(kFreeSwordNodes[i])].rotation));
}
}

int main() {
	CheckGear();
	const auto idle=Load(kFreeSwordIdle),walk=Load(kFreeSwordWalk),run=Load(kFreeSwordRun);
	for (const auto* clip:{&idle,&walk,&run})
		for (const float fraction:{.0f,.13f,.51f,.87f,.995f,1.f,1.123f})
			CheckSample(*clip,fraction*clip->duration);
	const auto shieldIdle=Load("Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip");
	const auto shieldStride=Load("Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk.cuberigclip");
	float longestChange=0.f, minimumOutside=10.f, maxForwardSwing=0.f;
	for (const auto* stance:{&shieldIdle,&shieldStride}) {
		for (int sample=0;sample<24;++sample) {
			const float phase=sample/24.f;
			CubeRigV1Pose base{};
			CHECK(SampleCubeRigClipV2Pose(*stance,phase*stance->duration,true,base));
			CHECK(EvaluateCubeRigV1ModelPose(base));
			for (const float forward:{0.f,.43f,1.f}) for (const float sprint:{0.f,.55f,1.f}) {
				auto out=base;
				CHECK(ApplyFreeSwordArm(out,idle,&walk,&run,phase*idle.duration,phase,forward,sprint));
				CHECK(EvaluateCubeRigV1ModelPose(out));
				for (const auto& spec:kCubeRigV1NodeSpecs) {
					const auto i=CubeRigNodeIndex(spec.id);
					const auto& a=base.local[i],&b=out.local[i];
					CHECK(a.valid==b.valid);
					CHECK(std::memcmp(&a.position,&b.position,sizeof(a.position))==0);
					CHECK(std::memcmp(&a.scale,&b.scale,sizeof(a.scale))==0);
					if (std::find(kFreeSwordNodes.begin(),kFreeSwordNodes.end(),spec.id)==kFreeSwordNodes.end())
						CHECK(std::memcmp(&a.rotation,&b.rotation,sizeof(a.rotation))==0);
				}
				for (const auto n:{N::Root,N::Hips,N::Chest,N::Head,N::RightWrist,N::RightHandSocket,N::WeaponGrip,
					N::LeftAnkle,N::RightAnkle}) CHECK(PositionGap(base,out,n)==0.f);
				const auto chest=XMLoadFloat4x4(&out.model[CubeRigNodeIndex(N::Chest)].matrix);
				const auto hand=XMLoadFloat3(&out.model[CubeRigNodeIndex(N::LeftWrist)].position);
				const auto wristInChest=XMVector3TransformCoord(hand,XMMatrixInverse(nullptr,chest));
				minimumOutside=(std::min)(minimumOutside,-XMVectorGetX(wristInChest));
				longestChange=(std::max)(longestChange,PositionGap(base,out,N::LeftWrist));
				if (forward==1.f) maxForwardSwing=(std::max)(maxForwardSwing,std::fabs(XMVectorGetZ(wristInChest)));
				if (forward==0.f && sprint==0.f) {
					auto missing=base;
					CHECK(!ApplyFreeSwordArm(missing,idle,nullptr,&run,0.f,phase,1.f,0.f));
					CHECK(std::memcmp(&missing.local,&base.local,sizeof(base.local))==0);
				}
			}
		}
	}
	CHECK(minimumOutside>.25f && longestChange>.15f && maxForwardSwing>.15f);
	std::printf("Free sword arm: %u checks; rig-space wrist offset >= %.3f, max change %.3f, stride extent %.3f\n",
		checks,minimumOutside,longestChange,maxForwardSwing);
	return 0;
}
