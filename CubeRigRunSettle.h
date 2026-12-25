#pragma once

#include "CubeRigAnimationSet.h"
#include "CubeRigAnimationRuntime.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace isekai::character {
enum class RunSettleFamily : uint8_t { None, Neutral, Bow, SwordShield, GreatSword, HandAxe };

struct RunSettleTake {
	const char* path=nullptr;
	float duration=0.f, first=0.f;
};

constexpr RunSettleFamily RunSettleFor(CubeRigV2AnimationSet set,bool standardAmbient) {
	if (set==CubeRigV2AnimationSet::Ambient && standardAmbient) return RunSettleFamily::Neutral;
	if (set==CubeRigV2AnimationSet::Archer) return RunSettleFamily::Bow;
	if (set==CubeRigV2AnimationSet::SwordShield) return RunSettleFamily::SwordShield;
	if (set==CubeRigV2AnimationSet::GreatSword) return RunSettleFamily::GreatSword;
	if (set==CubeRigV2AnimationSet::HandAxe) return RunSettleFamily::HandAxe;
	return RunSettleFamily::None;
}

constexpr bool RunSettleKeepsWeaponStance(RunSettleFamily family) {
	return family==RunSettleFamily::SwordShield || family==RunSettleFamily::GreatSword || family==RunSettleFamily::HandAxe;
}

constexpr RunSettleTake RunSettleClip(RunSettleFamily family) {
	// Use just the settled end of each cooked take, not its running steps.
	// At the entry below the authored root is within 4 cm of its end.
	if (family==RunSettleFamily::Neutral || RunSettleKeepsWeaponStance(family)) return {
		"Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/run_to_stop.cuberigclip",.90f,.70f};
	if (family==RunSettleFamily::Bow) return {
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/standing_run_forward_stop.cuberigclip",.90f,.80f};
	return {};
}

constexpr float RunSettleSourceTime(RunSettleTake take,float progress) {
	return take.first+(take.duration-take.first)*progress;
}

constexpr bool UsesRunSettle(bool nearLod,bool strategic,bool localFootwork,bool releasedSoldier,RunSettleFamily family) {
	return nearLod && !strategic && family!=RunSettleFamily::None &&
		(localFootwork || (releasedSoldier && family!=RunSettleFamily::Neutral));
}

enum class SettleSteering { Hold, Approach, Other };
struct SoldierSettleSample {
	SettleSteering steering=SettleSteering::Other;
	float desiredX=0.f, desiredZ=0.f, acceptedX=0.f, acceptedZ=0.f;
	float dx=0.f, dz=0.f, forwardX=0.f, forwardZ=0.f, seconds=0.f, runBlendStart=0.f;
};
struct SoldierSettleCue {
	bool intentHeld=false, ranForward=false, stationary=false, brakingForward=false;
};

inline std::optional<SoldierSettleCue> ReadSoldierSettle(SoldierSettleSample s) {
	for (const float v:{s.desiredX,s.desiredZ,s.acceptedX,s.acceptedZ,s.dx,s.dz,
		s.forwardX,s.forwardZ,s.seconds,s.runBlendStart}) if (!std::isfinite(v)) return {};
	if (s.seconds<0.f || s.seconds>.10f || !(s.runBlendStart>0.f)) return {};
	const float desired=std::hypot(s.desiredX,s.desiredZ);
	const float accepted=std::hypot(s.acceptedX,s.acceptedZ);
	const float travelled=std::hypot(s.dx,s.dz);
	if (!std::isfinite(desired) || !std::isfinite(accepted) || !std::isfinite(travelled) || travelled>.70f) return {};
	const bool held=s.steering!=SettleSteering::Hold || desired>.06f;
	const bool stopped=!held && accepted<=.15f && travelled<=.06f*s.seconds;
	const auto matches=[&](float x,float z,float magnitude) {
		return magnitude>0.f && s.dx*x+s.dz*z>=.85f*travelled*magnitude;
	};
	// Motion after the controller has stopped is not an old run completing.
	// Require actual movement to agree with residual motor travel while braking.
	if (!held && s.seconds>0.f && travelled>.06f*s.seconds &&
		(accepted<=.06f || !matches(s.acceptedX,s.acceptedZ,accepted))) return {};
	if (s.steering!=SettleSteering::Approach || desired<=.06f || accepted<=.06f ||
		!(s.seconds>0.f) || travelled<=.06f*s.seconds) return SoldierSettleCue{held,false,stopped,false};
	// Authoring and simulation are separate. Neither input alone nor a
	// collision-caused displacement can stand in for a forward approach.
	if (!matches(s.forwardX,s.forwardZ,std::hypot(s.forwardX,s.forwardZ)) ||
		!matches(s.desiredX,s.desiredZ,desired) || !matches(s.acceptedX,s.acceptedZ,accepted))
		return SoldierSettleCue{held,false,stopped,false};
	const bool fast=travelled>s.runBlendStart*s.seconds && accepted>s.runBlendStart;
	return SoldierSettleCue{held,fast,stopped,!fast};
}

// Borrow the leg rotations without changing the live weapon stance, grip,
// pelvis, root, or local translations. The window eases into and out of gait.
inline void ApplyArmedRunSettleLegs(float progress,CubeRigAnimation::CubeRigV1Pose& stance,
	const CubeRigAnimation::CubeRigV1Pose& authored) {
	if (!(progress>0.f && progress<1.f)) return;
	using namespace CubeRigAnimation;
	using namespace DirectX;
	using N=CubeRigNodeId;
	const float edge=(std::min)(1.f,(std::min)(progress/.25f,(1.f-progress)/.40f));
	const float weight=edge*edge*(3.f-2.f*edge);
	const auto pelvis=CubeRigNodeIndex(N::Hips);
	if (!stance.local[pelvis].valid || !authored.local[pelvis].valid) return;
	// The authored thigh orientation is relative to the source pelvis;
	// remap it under the live one instead of rotating the torso or weapon.
	const auto reframe=XMQuaternionMultiply(XMLoadFloat4(&authored.local[pelvis].rotation),
		XMQuaternionInverse(XMLoadFloat4(&stance.local[pelvis].rotation)));
	constexpr N legs[]{N::LeftHip,N::LeftKnee,N::LeftAnkle,N::LeftFootSocket,
		N::RightHip,N::RightKnee,N::RightAnkle,N::RightFootSocket};
	for (auto bone:legs) {
		auto& dst=stance.local[CubeRigNodeIndex(bone)];
		const auto& src=authored.local[CubeRigNodeIndex(bone)];
		if (!dst.valid || !src.valid) continue;
		auto rotation=src.rotation;
		if (bone==N::LeftHip || bone==N::RightHip)
			XMStoreFloat4(&rotation,XMQuaternionMultiply(XMLoadFloat4(&rotation),reframe));
		dst.rotation=CubeRigSlerpShortest(dst.rotation,rotation,weight);
	}
}

// Presentation only: actual movement arms the gesture; an input release and
// stationary samples consume it once. An attack, fall, re-equip or fresh
// movement cancels immediately. The motor never reads this state.
class RunSettleState {
public:
	std::optional<float> Update(RunSettleFamily family,bool intentHeld,bool acceptedForwardRun,
		bool stationary,float dt,bool brakingForward=false) {
		if (family==RunSettleFamily::None || !std::isfinite(dt) || dt<0.f || dt>.10f) {
			*this={};
			return {};
		}
		if (family_!=family) { *this={}; family_=family; }
		if (intentHeld) {
			if (dt==0.f) return {};
			const auto take=RunSettleClip(family);
			// An already armed soldier may brake along the same direction for
			// at most the authored tail span. A slow walk cannot arm or renew it.
			const bool keepsRun=brakingForward && phase_==Phase::Armed && brakeSeconds_+dt<take.duration-take.first;
			brakeSeconds_=keepsRun && !acceptedForwardRun ? brakeSeconds_+dt : 0.f;
			phase_=acceptedForwardRun || keepsRun ? Phase::Armed : Phase::Idle;
			stillSeconds_=playSeconds_=0.f;
			return {};
		}
		if (phase_==Phase::Armed) {
			if (dt<=0.f) return {};
			if (!stationary) { stillSeconds_=0.f; return {}; }
			stillSeconds_+=dt;
			if (stillSeconds_<.04f) return {};
			phase_=Phase::Playing;
			return 0.f;
		}
		if (phase_!=Phase::Playing) return {};
		if (!stationary && dt>0.f) { phase_=Phase::Idle; return {}; }
		const auto take=RunSettleClip(family_);
		const float duration=take.duration-take.first;
		playSeconds_+=dt;
		if (playSeconds_>=duration) { phase_=Phase::Idle; return {}; }
		return playSeconds_/duration;
	}
private:
	enum class Phase : uint8_t { Idle, Armed, Playing };
	RunSettleFamily family_=RunSettleFamily::None;
	Phase phase_=Phase::Idle;
	float stillSeconds_=0.f,playSeconds_=0.f,brakeSeconds_=0.f;
};
}
