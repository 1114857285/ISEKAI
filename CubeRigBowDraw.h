#pragma once

#include "CubeRigAnimationRuntime.h"
#include "CubeRigAnimationSet.h"
#include "EcsWorld.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace isekai::character {

inline constexpr char kBowDrawClip[] =
	"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/standing_draw_arrow.cuberigclip";
inline constexpr float kBowDrawClipDuration = 31.f / 30.f;

struct BowDrawSample { float seconds, weight; };

inline std::optional<BowDrawSample> SampleBowDrawStartup(CubeRigV2AnimationSet set,
	EcsCombatActionId action, float elapsed, float startup) {
	if (set != CubeRigV2AnimationSet::Archer ||
		(action != EcsCombatActionId::PlayerShoot && action != EcsCombatActionId::EnemyShoot) ||
		!std::isfinite(elapsed) || !std::isfinite(startup) || !(startup > 0.f) || !(elapsed > 0.f)) return {};
	// Retain the original fully drawn pose for the end of the windup and
	// the entire contact/recoil phase. The bow never reads a second clock.
	const float phase = elapsed / startup;
	constexpr float end = .84f;
	if (!(phase > 0.f && phase < end)) return {};
	const float t = (std::min)(1.f, (std::min)(phase / .20f, (end - phase) / .24f));
	// The right hand is already in front of the shoulder here. Do not
	// bring the source's quiver-reaching gesture into the live held arrow.
	constexpr float first = kBowDrawClipDuration * .5f;
	return BowDrawSample{first + (kBowDrawClipDuration - first) * (phase / end), t * t * (3.f - 2.f * t)};
}

inline bool MatchesBowDrawClip(const CubeRigAnimation::CubeRigClipV2Asset& clip) {
	return clip.name == "lib_pro_longbow_pack_standing_draw_arrow" && !clip.looping &&
		std::fabs(clip.duration - kBowDrawClipDuration) < .001f;
}

inline float BowNockingWeight(float elapsed, float startup) {
	if (!std::isfinite(elapsed) || !std::isfinite(startup) || !(startup > 0.f)) return 0.f;
	const float t = std::clamp(elapsed / (std::max)(.035f, .32f * startup), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

inline void BlendBowDrawArms(float weight, CubeRigAnimation::CubeRigV1Pose& base,
	const CubeRigAnimation::CubeRigV1Pose& draw) {
	if (!(weight > 0.f && weight <= 1.f)) return;
	using namespace CubeRigAnimation;
	using N = CubeRigNodeId;
	constexpr N arms[] = {N::LeftClavicle, N::LeftShoulder, N::LeftElbow, N::LeftWrist,
		N::RightClavicle, N::RightShoulder, N::RightElbow, N::RightWrist};
	// No new root motion, head movement, bone lengths or grip offsets.
	for (auto bone : arms) {
		const auto i = CubeRigNodeIndex(bone);
		if (!base.local[i].valid || !draw.local[i].valid) continue;
		base.local[i].rotation = CubeRigSlerpShortest(base.local[i].rotation, draw.local[i].rotation, weight);
	}
}

inline constexpr float kArrowResupplyGestureSeconds = .56f;

// Real transfers own this short render-only window. An intervening action
// or deployment change cannot put an interrupted gesture back on the rig.
struct ArrowResupplyCue {
	double startSeconds;
	std::uint32_t actionSerial;
	std::uint64_t deploymentRevision;

	static std::optional<ArrowResupplyCue> FromTransfer(unsigned taken,double now,
		std::uint32_t action,std::uint64_t deployment) {
		if (!taken || !std::isfinite(now)) return {};
		return ArrowResupplyCue{now,action,deployment};
	}
	std::optional<float> Progress(double now) const {
		const double elapsed=now-startSeconds;
		if (!(elapsed>=0. && elapsed<kArrowResupplyGestureSeconds)) return {};
		return static_cast<float>(elapsed/kArrowResupplyGestureSeconds);
	}
	std::optional<float> ProgressFor(double now,std::uint32_t action,std::uint64_t deployment) const {
		return action==actionSerial && deployment==deploymentRevision ? Progress(now) : std::nullopt;
	}
};

inline std::optional<BowDrawSample> SampleArrowResupply(float progress) {
	if (!(progress>0.f && progress<1.f)) return {};
	const auto smooth=[](float x) {
		x=std::clamp(x,0.f,1.f);
		return x*x*(3.f-2.f*x);
	};
	// Reverse only the shoulder-to-quiver part of the authored take, then
	// return along its opening. Never borrow the bowstring/shot portion.
	constexpr float atQuiver=.48f;
	constexpr float bakedFrame=kBowDrawClipDuration/32.f;
	constexpr float quiverTime=7.f*bakedFrame, handForwardTime=15.f*bakedFrame;
	const float seconds=progress<atQuiver
		? handForwardTime+(quiverTime-handForwardTime)*smooth(progress/atQuiver)
		: quiverTime*(1.f-smooth((progress-atQuiver)/(1.f-atQuiver)));
	return BowDrawSample{seconds,smooth(progress/.18f)*smooth((1.f-progress)/.34f)};
}

inline void BlendArrowResupplyArm(float weight, CubeRigAnimation::CubeRigV1Pose& base,
	const CubeRigAnimation::CubeRigV1Pose& stow) {
	if (!(weight>0.f && weight<=1.f)) return;
	using namespace CubeRigAnimation;
	using N=CubeRigNodeId;
	constexpr N arm[]={N::RightClavicle,N::RightShoulder,N::RightElbow,N::RightWrist};
	for (const auto bone:arm) {
		const auto i=CubeRigNodeIndex(bone);
		if (base.local[i].valid && stow.local[i].valid)
			base.local[i].rotation=CubeRigSlerpShortest(base.local[i].rotation,stow.local[i].rotation,weight);
	}
}

} // namespace isekai::character
