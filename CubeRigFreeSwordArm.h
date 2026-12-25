#pragma once

#include "CubeRigAnimationRuntime.h"
#include <array>

namespace isekai::character {
inline constexpr char kFreeSwordIdle[]=
	"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/unarmed_idle.cuberigclip";
inline constexpr char kFreeSwordWalk[]=
	"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/unarmed_walk_forward.cuberigclip";
inline constexpr char kFreeSwordRun[]=
	"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/unarmed_run_forward.cuberigclip";

using FreeArmNode=CubeRigAnimation::CubeRigNodeId;
inline constexpr std::array kFreeSwordNodes{
	FreeArmNode::LeftClavicle, FreeArmNode::LeftShoulder, FreeArmNode::LeftElbow, FreeArmNode::LeftWrist};
using FreeArmRotations=std::array<DirectX::XMFLOAT4,kFreeSwordNodes.size()>;

// Only the four tracks consumed by the mask are sampled. Use the same
// authored-cycle closure as whole-pose playback.
inline bool SampleFreeSwordArm(const CubeRigAnimation::CubeRigClipV2Asset& clip,
	float seconds, FreeArmRotations& out) {
	using namespace CubeRigAnimation;
	namespace Sampling=CubeRigClipSampling;
	if (!clip.loaded || !(clip.duration>0.f) || !std::isfinite(seconds)) return false;
	const auto t=Sampling::Seconds(seconds,clip.duration,clip.looping,Sampling::Playback::AuthoredCycle);
	for (std::size_t i=0;i<kFreeSwordNodes.size();++i) {
		const auto& track=clip.tracks[CubeRigNodeIndex(kFreeSwordNodes[i])];
		CubeRigV1LocalNodePose value{};
		if (!SampleCubeRigClipV2Track(track,t,value)) return false;
		if (clip.canCloseLoop)
			Sampling::Apply(track.loopDelta,Sampling::ClosureWeight(t/clip.duration),value.position,value.rotation);
		out[i]=value.rotation;
	}
	return true;
}

inline bool ApplyFreeSwordArm(CubeRigAnimation::CubeRigV1Pose& base,
	const CubeRigAnimation::CubeRigClipV2Asset& idle,const CubeRigAnimation::CubeRigClipV2Asset* walk,
	const CubeRigAnimation::CubeRigClipV2Asset* run,float elapsed,float phase,float forwardWeight,float runWeight) {
	using namespace CubeRigAnimation;
	if (!(forwardWeight>=0.f && forwardWeight<=1.f && runWeight>=0.f && runWeight<=1.f)) return false;
	for (const auto node:kFreeSwordNodes)
		if (!base.local[CubeRigNodeIndex(node)].valid) return false;
	FreeArmRotations rest{},walkArm{},runArm{};
	if (!SampleFreeSwordArm(idle,elapsed,rest)) return false;
	if (forwardWeight>0.f) {
		if (runWeight<1.f && (!walk || !SampleFreeSwordArm(*walk,CubeRigClipV2LocomotionPhaseTime(*walk,phase),walkArm)))
			return false;
		if (runWeight>0.f && (!run || !SampleFreeSwordArm(*run,CubeRigClipV2LocomotionPhaseTime(*run,phase),runArm)))
			return false;
	}
	for (std::size_t i=0;i<kFreeSwordNodes.size();++i) {
		auto rotation=rest[i];
		if (forwardWeight>0.f) {
			const auto stride=runWeight==0.f ? walkArm[i] : runWeight==1.f ? runArm[i] :
				CubeRigSlerpShortest(walkArm[i],runArm[i],runWeight);
			rotation=CubeRigSlerpShortest(rotation,stride,forwardWeight);
		}
		// Neither the weapon arm nor any bind translation/orientation outside
		// the free-arm chain may change.
		base.local[CubeRigNodeIndex(kFreeSwordNodes[i])].rotation=rotation;
	}
	return true;
}
}
