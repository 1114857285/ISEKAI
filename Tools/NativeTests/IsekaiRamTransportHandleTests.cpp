#include "../../IsekaiRamTransportHandle.h"
#include "../../IsekaiLadderTransportGrip.h"
#include "../../IsekaiMistbankLadderCarry.h"
#include "../../IsekaiCastleWorkMarch.h"
#include "../../CubeMeshHumanoidBind.h"
#include "../../CubeRigLibraryPlayback.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace DirectX;
using namespace IsekaiRamTransportHandle;
namespace {
unsigned checks=0;
void Require(bool ok,const char* reason) {
	++checks;
	if (!ok) { std::fprintf(stderr,"Ram transport art: %s\n",reason); std::exit(1); }
}
float dist(FXMVECTOR vec) { return XMVectorGetX(XMVector3Length(vec)); }
XMVECTOR centre(const XMFLOAT4X4& matrix) { return XMLoadFloat4x4(&matrix).r[3]; }
void TestFrame(const Frame& frame) {
	const auto a=XMLoadFloat3(&frame.barEnds[0]),b=XMLoadFloat3(&frame.barEnds[1]),axis=XMVector3Normalize(b-a);
	Require(std::fabs(dist(b-a)-2.f*kHalfWidth)<.0001f,"crossbar keeps its width under pitch, yaw and folding");
	for (std::size_t i=0;i<2;++i) {
		const auto contact=centre(frame.palms[i]),fromA=contact-a;
		const float along=XMVectorGetX(XMVector3Dot(fromA,axis));
		Require(along>0.f && along<2.f*kHalfWidth && dist(fromA-along*axis)<.0001f,"palm lies on the same timber submitted to render");
		Require(XMVectorGetX(XMVector3Dot(XMLoadFloat4x4(&frame.palms[i]).r[1],axis))>.9999f,"wrist grip axis follows the bar");
		Require(std::fabs(dist(XMLoadFloat3(&frame.barEnds[i])-XMLoadFloat3(&frame.hinges[i]))-
			std::hypot(kOpenY-kHingeY,kOpenZ-kHingeZ))<.0001f,"fold rotates each arm around the fixed anchor without scaling");
	}
}
}
int main() {
	using namespace IsekaiLadderTransportGrip;
	AdvanceWitness witness;
	Require(!witness.Allows(true,true,true,0.f),"an uncommitted transport order cannot animate either ladder worker");
	witness.Published(-30.f,-30.f);
	Require(!witness.Allows(true,true,true,0.f),"no forward publication cannot attach a crew");
	witness.Published(-30.f,-29.99f);
	Require(witness.Allows(true,true,true,0.f),"forward publication while hauling can attach the crew");
	Require(!witness.Allows(false,true,true,0.f) && !witness.Allows(true,true,true,.001f) &&
		!witness.Allows(true,false,true,0.f) && !witness.Allows(true,true,false,0.f),
		"raising, broken work and absent or interrupted crew cancel both grips");
	witness.BeginStep();
	Require(!witness.Allows(true,true,true,0.f),"the next blocked or idle fixed step cannot reuse the last step");
	float deployment=0.f;
	for(int i=0;i<20;++i) deployment=AdvanceDeployment(deployment,true,1.f/60.f);
	Require(deployment==1.f,"fixed step reaches open travel grip");
	for(int i=0;i<20;++i) deployment=AdvanceDeployment(deployment,false,1.f/60.f);
	Require(deployment==0.f,"grip folds at the dock and stops");
	const auto stored=At({0,0,0},0.f,0.f,0.f);
	Require(stored.barEnds[0].z-.5f*kOakDiameter>
		IsekaiCastleMap::kRamTransportCenter.z-IsekaiCastleMap::kRamTransportHalf.z,"folded spare handle fits the original rear hull");
	for (float pitch:{-.19f,0.f,.19f}) for (float yaw:{-.45f,0.f,.45f}) for (float fold:{0.f,.35f,1.f})
		TestFrame(At({4,2,-9},pitch,yaw,fold));

	using namespace CubeRigAnimation;
	CubeRigClipV2Asset carry;
	std::ifstream carryFile("Res/Gameplay/CubeRig/Clips/ambient/carry_case_stop.cuberigclip",std::ios::binary);
	Require(ReadCubeRigClipV2(carry,carryFile),"load the cooked two-handed carry");
	CubeRigV1Pose carryPose{};
	Require(SampleCubeRigClipV2Pose(carry,carry.duration,true,carryPose,CubeRigClipSampling::Playback::Once) &&
		EvaluateCubeRigV1ModelPose(carryPose),"read the last held pose from the actual CarryStop clip");
	unsigned frames=0,reach=0,ladderFrames=0,ladderReach=0;
	for (const char* clip:{
		"Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/idle.cuberigclip",
		"Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/walking.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_idle.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_walk.cuberigclip"}) {
		CubeRigClipV2Asset motion;
		std::ifstream motionFile(clip,std::ios::binary);
		Require(ReadCubeRigClipV2(motion,motionFile),"load both real neutral and soldier locomotion clips");
		for (unsigned i=0;i<=24;++i) {
			CubeRigV1Pose pose{};
			Require(SampleCubeRigClipV2Pose(motion,motion.duration*static_cast<float>(i)/24.f,true,pose) &&
				EvaluateCubeRigV1ModelPose(pose),"read actual arm and boot transforms");
			const auto m=[&](CubeRigNodeId id)->const XMFLOAT4X4& {return pose.model[CubeRigNodeIndex(id)].matrix;};
			const auto fromCarry=[&](CubeRigNodeId id) {return carryPose.model[CubeRigNodeIndex(id)].matrix;};
			const auto hipOffset=centre(m(CubeRigNodeId::Hips))-centre(fromCarry(CubeRigNodeId::Hips));
			const auto upper=[&](CubeRigNodeId id) {
				auto value=XMLoadFloat4x4(&carryPose.model[CubeRigNodeIndex(id)].matrix);
				value.r[3]+=hipOffset;
				XMFLOAT4X4 result;
				XMStoreFloat4x4(&result,value);
				return result;
			};
			const std::array<Arm,2> arms{{
				{upper(CubeRigNodeId::LeftShoulder),upper(CubeRigNodeId::LeftElbow),upper(CubeRigNodeId::LeftWrist)},
				{upper(CubeRigNodeId::RightShoulder),upper(CubeRigNodeId::RightElbow),upper(CubeRigNodeId::RightWrist)}}};
			const auto sole=[&](bool right) {
				return CubeMesh::BootSole(CubeMesh::MakeBootBind(false,right),
					XMLoadFloat4x4(&m(right?CubeRigNodeId::RightAnkle:CubeRigNodeId::LeftAnkle)),
					XMLoadFloat4x4(&m(right?CubeRigNodeId::RightFootSocket:CubeRigNodeId::LeftFootSocket)),
					XMMatrixIdentity()).y;
			};
			const float rootFloor=(std::min)(sole(false),sole(true));
			using namespace IsekaiCastleMap;
			for (std::size_t lane=0;lane<kClimbingRoutes.size();++lane) for (unsigned p=0;p<=18u;++p) {
				const auto z=kLadderStagingZ+(kClimbingRoutes[lane].foot.z-kLadderStagingZ)*static_cast<float>(p)/18.f;
				const auto rack=IsekaiMistbankLadderCarry::CarryPose(lane,z);
				Require(bool(rack),"read the same two authored transport trajectories as the fixed step");
				for (std::size_t seat=0;seat<2u;++seat) {
					const auto sx=rack->feet.x+(seat==0 ? -kLadderCrewX : kLadderCrewX),sz=rack->feet.z+kLadderCrewZ;
					const auto sy=SampleTerrainTriangle(sx,sz);
					const auto grip=IsekaiLadderTransportGrip::At(rack->feet,rack->pitch,seat);
					const auto a=XMLoadFloat3(&grip.ends[0]),b=XMLoadFloat3(&grip.ends[1]),dir=XMVector3Normalize(b-a);
					Require(dist((a+b)*.5f-XMLoadFloat3(&grip.stanchionTop))<.00001f &&
						std::fabs(dist(b-a)-2.f*kBarHalf)<.0001f,"the visible brace terminates at the same full-width grip");
					for (const auto& palm:grip.palms) {
						const auto delta=centre(palm)-a;
						const auto along=XMVectorGetX(XMVector3Dot(delta,dir));
						Require(along>0.f && along<2.f*kBarHalf && dist(delta-along*dir)<.0001f,
							"palm contact lies inside the actual rendered crossbar");
					}
					for (float scale:{.95f,1.f,1.05f}) {
						const auto root=XMMatrixScaling(scale,scale,scale)*XMMatrixTranslation(sx,sy-rootFloor*scale,sz);
						std::array<Arm,2> solved{};
						++ladderFrames;
						if (!SolvePair(grip.palms,root,scale,arms,solved)) continue;
						++ladderReach;
						for (std::size_t hand=0;hand<2u;++hand) {
							const auto contact=XMVector3TransformCoord(XMLoadFloat3(&kBlockPalm),XMLoadFloat4x4(&solved[hand].wrist)*root);
							Require(dist(contact-centre(grip.palms[hand]))<=kPalmToleranceMetres+.00001f &&
								std::fabs(dist(centre(solved[hand].elbow)-centre(solved[hand].shoulder))-
									dist(centre(arms[hand].elbow)-centre(arms[hand].shoulder)))<.00002f &&
								std::fabs(dist(centre(solved[hand].wrist)-centre(solved[hand].elbow))-
									dist(centre(arms[hand].wrist)-centre(arms[hand].elbow)))<.00002f,
								"both actual ladder palms reach without scaling either arm segment");
						}
						Require(!SolvePair(grip.palms,root*XMMatrixTranslation(0.f,0.f,-1.f),scale,arms,solved),
							"off-post arms do not stretch through a missed transport grip");
					}
				}
			}
			for (unsigned p=0;p<=18;++p) {
				using namespace IsekaiCastleMap;
				const float z=kRamCampZ+(kGateRam.origin.z-kRamCampZ)*static_cast<float>(p)/18.f;
				const auto track=MarchPose(kRamLaneX,z,kRamTrack);
				Require(bool(track),"sample the unchanged authored carriage rail");
				const float seatZ=z+kRamMarchCrewOffsetZ,seatY=SampleTerrainTriangle(kRamLaneX,seatZ);
				const Frame bar=At(track->feet,track->pitch,0.f,1.f);
				for (float scale:{.95f,1.f,1.05f}) {
					const auto root=XMMatrixScaling(scale,scale,scale)*XMMatrixTranslation(kRamLaneX,seatY-rootFloor*scale,seatZ);
					std::array<Arm,2> solved{};
					++frames;
					if (!SolvePair(bar,root,scale,arms,solved)) {
						static unsigned noted=0;
						if (noted++<6u) for (std::size_t side=0;side<2;++side) {
							const auto s=XMVector3TransformCoord(centre(arms[side].shoulder),root);
							const auto delta=centre(bar.palms[side])-s;
							const auto span=scale*(dist(centre(arms[side].elbow)-centre(arms[side].shoulder))+
								dist(centre(arms[side].wrist)-centre(arms[side].elbow)));
							std::printf("gap %s scale %.2f pitch %.3f delta=(%.3f %.3f %.3f) arm %.3f\n",
								clip,scale,track->pitch,
								XMVectorGetX(delta),XMVectorGetY(delta),XMVectorGetZ(delta),span);
						}
						continue;
					}
					++reach;
					for (std::size_t arm=0;arm<2;++arm) {
						const auto& a=arms[arm]; const auto& b=solved[arm];
						Require(dist(centre(b.shoulder)-centre(a.shoulder))<.00001f &&
							std::fabs(dist(centre(b.elbow)-centre(b.shoulder))-dist(centre(a.elbow)-centre(a.shoulder)))<.00002f &&
							std::fabs(dist(centre(b.wrist)-centre(b.elbow))-dist(centre(a.wrist)-centre(a.elbow)))<.00002f,
							"both arm segments and shoulder location remain fixed");
						const auto contact=XMVector3TransformCoord(XMLoadFloat3(&kBlockPalm),XMLoadFloat4x4(&b.wrist)*root);
						Require(dist(contact-centre(bar.palms[arm]))<=kPalmToleranceMetres+.00001f,"rig actually reaches rendered oak");
					}
					Require(!SolvePair(bar,root*XMMatrixTranslation(0.f,0.f,-1.f),scale,arms,solved),
						"proximity from a distant/wrong station never stretches a posed chain");
				}
			}
		}
	}
	std::printf("Ram transport handle: %u checks; both palms reachable at %u/%u authored seat and clip samples (no engine scene).\n",checks,reach,frames);
	Require(reach==frames,"all nominal marching seats on the signed rail reach with both arms in each library sample");
	std::printf("Mistbank ladder transport: both palms reachable at %u/%u signed seats, slopes and authored samples.\n",ladderReach,ladderFrames);
	Require(ladderReach==ladderFrames,"all nominal seats on both ladder routes reach without stretching");
}
