#include "../../IsekaiCastleVictoryCue.h"
#include "../../CubeRigSiegeVictory.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

using namespace IsekaiCastleBattle;
using namespace isekai::character;
using namespace CubeRigAnimation;
using Map=IsekaiSiegeTestMaps::Map;
using N=CubeRigNodeId;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "Victory gesture line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static EntityRef Id(std::size_t i) {return {static_cast<std::uint32_t>(kRosterSize-i),5u};}

static SettlementSnapshot EndRound(Side player,Side winner) {
	Round round;
	const auto roster=BuildRoster(player);
	RosterFrame frame{};
	frame.step=1;
	for (std::size_t i=0;i<roster.size();++i) frame.members[i]={Id(i),Presence::Alive};
	CHECK(round.Start(74,player,frame));
	frame.step=2;
	for (std::size_t i=0;i<roster.size();++i)
		if (roster[i].side!=winner) frame.members[i].presence=Presence::Dead;
	CHECK(round.Observe(74,frame));
	SettlementRecord record;
	CHECK(record.Capture(74,round,{}));
	CHECK(record.ForVisit(74));
	return *record.ForVisit(74);
}

static void CheckVisit(Map map,Side player,Side winner) {
	const auto result=EndRound(player,winner);
	const auto roster=BuildRoster(player);
	CHECK(VerifiedVictorySide(result,map,RosterPreset::Standard,false)==winner);
	CHECK(!VerifiedVictorySide(result,Map::Original,RosterPreset::Standard,false));
	CHECK(!VerifiedVictorySide(result,map,RosterPreset::Standard,true));
	CHECK(!VerifiedVictorySide(result,map,RosterPreset::DefenderTrial,false));
	for (const auto outcome:{Outcome::Preparing,Outcome::Fighting,Outcome::Draw,Outcome::AttackersWithdrew,
		Outcome::DefendersWithdrew,Outcome::IntegrityLost}) {
		auto wrong=result;
		wrong.outcome=outcome;
		CHECK(!VerifiedVictorySide(wrong,map,RosterPreset::Standard,false));
	}
	auto wrong=result;
	++wrong.decisionStep;
	CHECK(!VerifiedVictorySide(wrong,map,RosterPreset::Standard,false));
	wrong=result;
	wrong.attackers.remaining=1; wrong.defenders.remaining=1;
	CHECK(!VerifiedVictorySide(wrong,map,RosterPreset::Standard,false));
	VisitVictoryCue cue;
	std::array<bool,kRosterSize> queried{};
	cue.Arm(result,12,map,RosterPreset::Standard,false,roster,[&](std::size_t i) {
		queried[i]=true;
		return i%7==0 ? EntityRef{} : Id(i); // no alive/ground/mount authorization
	});
	for (std::size_t i=0;i<roster.size();++i) {
		CHECK(queried[i]==(roster[i].side==winner && !roster[i].player));
		CHECK(cue.Progress(74,12,Id(i))==0.f);
	}
	cue.Advance(.04f);
	for (std::size_t i=0;i<roster.size();++i)
		CHECK((cue.Progress(74,12,Id(i))>0.f)==(queried[i] && i%7!=0 && roster[i].sideIndex%4==0));
	cue.Advance(.30f);
	cue.Advance(std::numeric_limits<float>::quiet_NaN());
	cue.Advance(-100.f);
	for (std::size_t i=0;i<roster.size();++i) {
		const float progress=cue.Progress(74,12,Id(i));
		CHECK((progress>0.f)==(queried[i] && i%7!=0));
		if (progress>0.f) CHECK(std::fabs(progress-(.34f-static_cast<float>(roster[i].sideIndex%4)*.08f)/kVictoryGestureSeconds)<.000001f);
		CHECK(cue.Progress(73,12,Id(i))==0.f);
		CHECK(cue.Progress(74,11,Id(i))==0.f);
		CHECK(cue.Progress(74,12,{Id(i).id,Id(i).generation+1})==0.f);
	}
	cue.Advance(10.f);
	cue.Arm(result,12,map,RosterPreset::Standard,false,roster,[](std::size_t){CHECK(false); return EntityRef{};});
	for (std::size_t i=0;i<roster.size();++i) CHECK(cue.Progress(74,12,Id(i))==0.f);
	CHECK(VisitVictoryCue{}.Progress(74,12,Id(3))==0.f);
}

static bool SameTriple(DirectX::XMFLOAT3 a,DirectX::XMFLOAT3 b) {return a.x==b.x && a.y==b.y && a.z==b.z;}
static bool SameRotation(DirectX::XMFLOAT4 a,DirectX::XMFLOAT4 b) {
	return std::fabs(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w)>.999999f;
}

static void CheckGesture(const char* idlePath, bool freeLeft, const CubeRigClipV2Asset& clip) {
	std::ifstream source(idlePath);
	CubeRigClipV2Asset idle{};
	CHECK(source && ReadCubeRigClipV2(idle,source));
	CubeRigV1Pose base{}, start{};
	CHECK(SampleCubeRigClipV2Pose(idle,.08f,true,base));
	CHECK(SampleCubeRigClipV2Pose(clip,kSiegeVictoryClipFirst,true,start,CubeRigClipSampling::Playback::Once));
	CHECK(EvaluateCubeRigV1ModelPose(base));
	unsigned neckHead=0,leftArm=0;
	for (unsigned step=0;step<=48;++step) {
		const auto t=static_cast<float>(step)/48.f;
		auto output=base;
		CubeRigV1Pose take{};
		CHECK(SampleCubeRigClipV2Pose(clip,SiegeVictorySampleSeconds(t),true,take,CubeRigClipSampling::Playback::Once));
		AddSiegeVictoryGesture(t,freeLeft,output,start,take);
		CHECK(EvaluateCubeRigV1ModelPose(output));
		for (std::size_t i=0;i<std::size(output.local);++i) {
			const auto& a=base.local[i];
			const auto& b=output.local[i];
			const bool head=i==CubeRigNodeIndex(N::Neck) || i==CubeRigNodeIndex(N::Head);
			const bool arm=i==CubeRigNodeIndex(N::LeftClavicle) || i==CubeRigNodeIndex(N::LeftShoulder) || i==CubeRigNodeIndex(N::LeftElbow);
			CHECK(a.valid==b.valid && SameTriple(a.position,b.position) && SameTriple(a.scale,b.scale));
			if (!a.valid) continue;
			CHECK(output.model[i].valid && std::isfinite(output.model[i].position.x) &&
				std::isfinite(output.model[i].position.y) && std::isfinite(output.model[i].position.z));
			if (step>0 && step<48 && (head || (freeLeft && arm))) {
				if (!SameRotation(a.rotation,b.rotation)) {if (head) ++neckHead; else ++leftArm;}
			} else CHECK(SameRotation(a.rotation,b.rotation));
		}
		for (auto node:{N::Root,N::Hips,N::LeftFootSocket,N::RightFootSocket,N::RightHandSocket,N::WeaponGrip})
			CHECK(SameTriple(output.model[CubeRigNodeIndex(node)].position,base.model[CubeRigNodeIndex(node)].position));
		if (!freeLeft) for (auto node:{N::LeftWrist,N::LeftHandSocket,N::ShieldGrip})
			CHECK(SameTriple(output.model[CubeRigNodeIndex(node)].position,base.model[CubeRigNodeIndex(node)].position));
	}
	CHECK(neckHead>=24);
	CHECK(freeLeft ? leftArm>=24 : leftArm==0);
}

int main() {
	for (auto map:{Map::Castle,Map::City}) for (auto player:{Side::Attackers,Side::Defenders})
		for (auto winner:{Side::Attackers,Side::Defenders}) CheckVisit(map,player,winner);
	std::ifstream source(kSiegeVictoryClip);
	CubeRigClipV2Asset victory{};
	CHECK(source && ReadCubeRigClipV2(victory,source));
	CHECK(victory.name=="ambient_victory" && !victory.looping && std::fabs(victory.duration-kSiegeVictoryClipDuration)<.001f);
	CHECK(std::fabs(kSiegeVictoryClipLast-kSiegeVictoryClipFirst-kVictoryGestureSeconds)<.000001f);
	CHECK(SiegeVictoryWeight(std::numeric_limits<float>::quiet_NaN())==0.f);
	CHECK(SiegeVictoryWeight(0.f)==0.f && SiegeVictoryWeight(1.f)==0.f && SiegeVictoryWeight(.5f)==1.f);
	CheckGesture("Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip",false,victory);
	CheckGesture("Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_idle.cuberigclip",true,victory);
	CheckGesture("Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",false,victory);
	std::cout << "SIEGE_VICTORY_GESTURE_CHECKS=" << checks << "; no scene executed.\n";
}
