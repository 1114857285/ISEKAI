#include "../../CubeRigBowDraw.h"
#include "../../CombatMotionTiming.h"
#include "../../CubeRigLibraryPlayback.h"
#include "../../IsekaiCastleWallSupply.h"
#include "../../CharacterSiegeQuiver.h"

#include <fstream>
#include <iostream>
#include <limits>

namespace {
using namespace CubeRigAnimation;
using namespace isekai::character;
using N = CubeRigNodeId;
unsigned checks = 0, failures = 0;
void Check(bool pass, const char* reason) {
	++checks;
	if (!pass) { ++failures; if (failures <= 12) std::cerr << reason << '\n'; }
}

bool Same(const DirectX::XMFLOAT3& a,const DirectX::XMFLOAT3& b) {
	return a.x==b.x && a.y==b.y && a.z==b.z;
}
bool Same(const DirectX::XMFLOAT4& a,const DirectX::XMFLOAT4& b) {
	return a.x==b.x && a.y==b.y && a.z==b.z && a.w==b.w;
}
bool IsArm(N id) {
	return (id>=N::LeftClavicle && id<=N::LeftWrist) || (id>=N::RightClavicle && id<=N::RightWrist);
}
float Gap(const CubeRigV1Pose& pose,N a,N b) {
	const auto& left = pose.model[CubeRigNodeIndex(a)].matrix;
	const auto& right = pose.model[CubeRigNodeIndex(b)].matrix;
	return std::sqrt((left._41-right._41)*(left._41-right._41) + (left._42-right._42)*(left._42-right._42) +
		(left._43-right._43)*(left._43-right._43));
}
bool RightArm(N id) {
	return id==N::RightClavicle || id==N::RightShoulder || id==N::RightElbow || id==N::RightWrist;
}
void CheckResupply(const CubeRigClipV2Asset& take) {
	using namespace IsekaiCastleMap;
	using namespace isekai::character::siege_quiver;
	WallArrowSupply rack(10);
	CombatArrowQuiver manual(12), ai(12);
	CombatArrowQuiver unlimited, last(1);
	Check(Read(true,true,false,&last)==Witness::Carried && last.CommitRelease(false) &&
		Read(true,true,false,&last)==Witness::Empty && Read(true,false,true,&last)==Witness::Empty &&
		Read(true,true,false,&unlimited)==Witness::Carried && Read(false,true,false,&last)==Witness::Hidden &&
		Read(true,false,false,&last)==Witness::Hidden && Read(true,true,false,nullptr)==Witness::Hidden,
		"quiver presentation follows live loadout and real arrow stock");
	unsigned delivered=1;
	Check(last.TakeFrom(delivered,1)==1 && Read(true,true,false,&last)==Witness::Carried &&
		Read(true,false,true,&last)==Witness::Carried && delivered==0,
		"real resupply restores the bundle and a bow sidearm retains it");
	Check(ContactWeight(0.f)==0.f && ContactWeight(1.f)==0.f && ContactWeight(.48f)==1.f &&
		ContactWeight(std::numeric_limits<float>::quiet_NaN())==0.f,
		"stow targets the mouth only in the middle of the actual transfer cue");
	constexpr double now=2.;
	constexpr std::uint32_t action=41;
	constexpr std::uint64_t deployment=(1ull<<32u)+7u;
	const auto fromTransfer=[&](unsigned n) { return ArrowResupplyCue::FromTransfer(n,now,action,deployment); };
	Check(!fromTransfer(rack.TakeManually(true,true,manual)) && rack.Stock()==10,
		"full quiver does not emit a gesture or debit the rack");
	for (unsigned n=0;n<9;++n) { manual.CommitRelease(false); ai.CommitRelease(false); }
	Check(!fromTransfer(rack.TakeManually(false,true,manual)), "approach alone is not a transfer");
	const auto cue=fromTransfer(rack.TakeManually(true,true,manual));
	Check(cue && manual.Remaining()==11 && rack.Stock()==2, "manual cue follows real finite stock transfer");
	const WallSupplyUser actor{9u,2u};
	Check(rack.Claim(actor,ai) && !fromTransfer(rack.Collect(actor,false,kWallArrowPickupSeconds,ai)),
		"AI reservation and unsafe approach do not emit a gesture");
	Check(fromTransfer(rack.Collect(actor,true,kWallArrowPickupSeconds,ai)).has_value() &&
		ai.Remaining()==5 && rack.Stock()==0 && !fromTransfer(rack.Collect(actor,true,kWallArrowPickupSeconds,ai)),
		"AI gets one gesture after a successful partial transfer and the original rack empty state remains");
	if (cue) {
		Check(cue->ProgressFor(now,action,deployment)==0.f &&
			cue->ProgressFor(now+.28,action,deployment).value_or(0.f)>.49f &&
			!cue->ProgressFor(now+.28,action+1,deployment) &&
			!cue->ProgressFor(now+.28,action,7u) &&
			!cue->ProgressFor(now+1.,action,deployment) && !cue->ProgressFor(now-.01,action,deployment),
			"gear cue is visit-bounded, expires and cannot resume after combat or redeployment");
	}
	Check(!SampleArrowResupply(0.f) && !SampleArrowResupply(1.f) &&
		!SampleArrowResupply(std::numeric_limits<float>::quiet_NaN()), "no overlay outside the gesture");
	for (const auto* path:{"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_walk_forward.cuberigclip"}) {
		std::ifstream input(path);
		CubeRigClipV2Asset locomotion{};
		if (!input || !ReadCubeRigClipV2(locomotion,input)) {
			Check(false,"could not decode archer idle/walk");
			continue;
		}
		constexpr auto once=CubeRigClipSampling::Playback::Once;
		float weightBefore=0.f;
		for (unsigned i=0; i<=50; ++i) {
			const float p=i/50.f;
			CubeRigV1Pose base{}, gesture{};
			if (!SampleCubeRigClipV2Pose(locomotion,locomotion.duration*p,true,base,once)) {
				Check(false,"archer locomotion sample missing");
				continue;
			}
			auto result=base;
			if (const auto sample=SampleArrowResupply(p)) {
				Check(sample->seconds>=0.f && sample->seconds<take.duration*.5f &&
					std::fabs(sample->weight-weightBefore)<.18f,"gesture blends continuously inside the take's first half");
				if (!SampleCubeRigClipV2Pose(take,sample->seconds,true,gesture,once)) {
					Check(false,"authored stow sample missing");
					continue;
				}
				BlendArrowResupplyArm(sample->weight,result,gesture);
				weightBefore=sample->weight;
			}
			for (const auto& bone:kCubeRigV1NodeSpecs) {
				const auto id=CubeRigNodeIndex(bone.id);
				Check(Same(base.local[id].position,result.local[id].position),"stow keeps authored bone lengths and root");
				if (!RightArm(bone.id) || i==0 || i==50)
					Check(Same(base.local[id].rotation,result.local[id].rotation),"stow neither changes left bow or feet nor lingers at its endpoints");
			}
			Check(EvaluateCubeRigV1ModelPose(base) && EvaluateCubeRigV1ModelPose(result),"stow yields a valid production rig");
			{
				using namespace DirectX;
				const auto original=result.model[CubeRigNodeIndex(N::RightWrist)].matrix;
				auto wrist=original;
				auto shoulder=result.model[CubeRigNodeIndex(N::RightShoulder)].matrix;
				auto elbow=result.model[CubeRigNodeIndex(N::RightElbow)].matrix;
				const auto& chest=result.model[CubeRigNodeIndex(N::Chest)].matrix;
				const auto len=[](const XMFLOAT4X4& a,const XMFLOAT4X4& b) {
					return XMVectorGetX(XMVector3Length(XMLoadFloat4x4(&a).r[3]-XMLoadFloat4x4(&b).r[3]));
				};
				const auto beforeUpper=len(shoulder,elbow), beforeLower=len(elbow,wrist);
				constexpr XMFLOAT3 palm{0.f,-.08f,.02f};
				const auto moved=MatchStowHand(p,chest,palm,shoulder,elbow,wrist);
				Check(std::fabs(len(shoulder,elbow)-beforeUpper)<.0002f &&
					std::fabs(len(elbow,wrist)-beforeLower)<.0002f,"quiver move never stretches the original arm");
				if (ContactWeight(p)==0.f)
					Check(!moved && len(wrist,original)==0.f,"outside stow's contact interval original wrist remains unchanged");
				if (i==24) {
					const auto pivot=GripLocal();
					const auto bag=XMVector3TransformCoord(XMLoadFloat3(&pivot),XMLoadFloat4x4(&chest));
					const auto hand=XMVector3TransformCoord(XMLoadFloat3(&palm),XMLoadFloat4x4(&wrist));
					Check(moved && XMVectorGetX(XMVector3Length(bag-hand))<.025f,
						"authored right palm reaches the actual quiver mouth without stretching");
				}
			}
			if (i==9) {
				const auto& hand=result.model[CubeRigNodeIndex(N::RightHandSocket)].matrix;
				const auto& shoulder=result.model[CubeRigNodeIndex(N::RightShoulder)].matrix;
				Check(hand._43>shoulder._43+.18f,"the reaching hand approaches from the front of the shoulder");
			}
			if (i==24) {
				const auto& from=base.model[CubeRigNodeIndex(N::RightHandSocket)].matrix;
				const auto& to=result.model[CubeRigNodeIndex(N::RightHandSocket)].matrix;
				const auto& shoulder=result.model[CubeRigNodeIndex(N::RightShoulder)].matrix;
				// The base walk swing can already take the hand behind its hips.
				// The destination is behind the live shoulder, not behind the idle hand.
				Check(to._43<shoulder._43-.30f && std::fabs(to._42-shoulder._42)<.14f && to._42>from._42+.30f,
					"authored peak lifts the actual right grip behind the shoulder at quiver height");
			}
		}
	}
}
}

int main() {
	using Set = CubeRigV2AnimationSet;
	using Action = EcsCombatActionId;
	constexpr auto once = CubeRigClipSampling::Playback::Once;
	constexpr auto* recoilPath = "Res/Gameplay/CubeRig/Clips/archer/standing_aim_recoil.cuberigclip";
	CubeRigClipV2Asset take{}, recoil{};
	std::ifstream takeInput(kBowDrawClip), recoilInput(recoilPath);
	if (!takeInput || !ReadCubeRigClipV2(take,takeInput) || !MatchesBowDrawClip(take) ||
		!recoilInput || !ReadCubeRigClipV2(recoil,recoilInput)) {
		std::cerr << "could not decode the two production bow clips\n";
		return 1;
	}
	CubeRigLibrary::DetailClip details{};
	Check(CubeRigLibrary::ReadMatchingDetail(kBowDrawClip,take.duration,details),"the original draw asset includes its anatomical detail");
	const auto nan = std::numeric_limits<float>::quiet_NaN();
	Check(!SampleBowDrawStartup(Set::Archer,Action::HitReact,.05f,.24f) &&
		!SampleBowDrawStartup(Set::Archer,Action::Dodge,.05f,.24f) &&
		!SampleBowDrawStartup(Set::SwordShield,Action::EnemyShoot,.05f,.46f) &&
		!SampleBowDrawStartup(Set::Archer,Action::PlayerShoot,nan,.24f) &&
		!SampleBowDrawStartup(Set::Archer,Action::PlayerShoot,.05f,0.f),"draw is restricted to accepted timed archer shots");
	Check(BowNockingWeight(nan,.24f)==0.f && BowNockingWeight(.1f,0.f)==0.f,"invalid time cannot attach a string");
	float largestDrawChange = 0.f;
	for (auto action : {Action::PlayerShoot,Action::EnemyShoot}) {
		const float startup = action==Action::PlayerShoot ? .24f : .46f;
		const float active = action==Action::PlayerShoot ? .05f : .08f;
		const float duration = action==Action::PlayerShoot ? .72f : 1.15f;
		float lastNock = 0.f, previousTakeTime = 0.f;
		for (unsigned index=0; index<=120; ++index) {
			const float time = startup*(static_cast<float>(index)/100.f);
			CubeRigV1Pose oldPose{};
			const float originalTime = MapCombatActionTimeToClipTime(recoil.duration,.1725491f,.2392157f,
				time,duration,startup,active);
			Check(SampleCubeRigClipV2Pose(recoil,originalTime,true,oldPose,once),"original shot pose remains readable");
			auto result = oldPose;
			const auto sample = SampleBowDrawStartup(Set::Archer,action,time,startup);
			if (sample) {
				CubeRigV1Pose arms{};
				Check(sample->seconds>=take.duration*.5f && sample->seconds>previousTakeTime && sample->weight<=1.f &&
					SampleCubeRigClipV2Pose(take,sample->seconds,true,arms,once),"only the forward-arm window is sampled");
				previousTakeTime=sample->seconds;
				BlendBowDrawArms(sample->weight,result,arms);
			}
			for (const auto& bone : kCubeRigV1NodeSpecs) {
				const auto i = CubeRigNodeIndex(bone.id);
				Check(Same(oldPose.local[i].position,result.local[i].position),"no bind length or root motion changed");
				if (!sample || !IsArm(bone.id))
					Check(Same(oldPose.local[i].rotation,result.local[i].rotation),"no non-arm or release pose changed");
			}
			Check(EvaluateCubeRigV1ModelPose(oldPose) && EvaluateCubeRigV1ModelPose(result),"the blended arm chain remains a valid production rig");
			const float oldWidth = Gap(oldPose,N::LeftHandSocket,N::RightHandSocket);
			const float width = Gap(result,N::LeftHandSocket,N::RightHandSocket);
			largestDrawChange = (std::max)(largestDrawChange,std::fabs(oldWidth-width));
			if (index>=84u)
				Check(!sample && oldWidth==width,"the original release socket is fully restored before the live active window");
			const float nock = BowNockingWeight(time,startup);
			Check(nock>=lastNock && nock<=1.f,"shaft and string converge monotonically on the same nock");
			lastNock=nock;
		}
		Check(lastNock==1.f && BowNockingWeight(0.f,startup)==0.f,"string is relaxed at start and fully nocked before release");
	}
	Check(largestDrawChange>.20f,"new pose has a genuine hand motion, not a different label for old recoil");
	CheckResupply(take);
	std::cout << checks-failures << '/' << checks << " bow draw, resupply, rig and release contracts, no scene or physics executed\n";
	return failures ? 1 : 0;
}
