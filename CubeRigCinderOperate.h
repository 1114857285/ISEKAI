#pragma once

#include "CubeRigAnimationRuntime.h"
#include "IsekaiCinderOperateCue.h"

namespace isekai::character {

inline constexpr const char* kCinderOperatePath=
	"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_1h_cast_spell_01.cuberigclip";
inline constexpr float kCinderOperateDuration=68.f/30.f;
inline constexpr float kCinderOperateFirst=2.f/30.f;
inline constexpr float kCinderOperateImpact=18.f/30.f;
inline constexpr float kCinderOperateLast=33.f/30.f;

constexpr bool CinderHasFreeLeftHand(uint32_t visibleEquipment,bool bowSelected,bool raisingShield) {
	// The head/waist decorations do not own a hand. Keep unfamiliar or
	// left-hand/two-hand loadouts untouched rather than move their grip.
	constexpr uint32_t nonHandheld=0x200u | 0x4000u | 0x8000u;
	const auto remaining=visibleEquipment & ~nonHandheld;
	return !bowSelected && !raisingShield && (remaining==0u || remaining==0x1u);
}

inline bool MatchesCinderOperateTake(const CubeRigAnimation::CubeRigClipV2Asset& clip) {
	if (clip.looping || std::fabs(clip.duration-kCinderOperateDuration)>.001f) return false;
	for (const auto& marker:clip.markers)
		if (marker.name=="Impact" && std::fabs(marker.time-kCinderOperateImpact)<.001f) return true;
	return false;
}

inline float CinderOperateTime(float progress) {
	constexpr float split=IsekaiCinderOperateCue::kReleaseProgress;
	if (!(progress>=0.f && progress<=1.f)) return kCinderOperateFirst;
	if (progress<split)
		return (std::min)(kCinderOperateFirst+(kCinderOperateImpact-kCinderOperateFirst)*progress/split,
			std::nextafter(kCinderOperateImpact,0.f));
	return kCinderOperateImpact+(kCinderOperateLast-kCinderOperateImpact)*(progress-split)/(1.f-split);
}

inline float CinderOperateWeight(float progress) {
	if (!(progress>0.f && progress<1.f)) return 0.f;
	constexpr float split=IsekaiCinderOperateCue::kReleaseProgress;
	const float t=(std::min)(1.f,(std::min)(progress/.22f,(1.f-progress)/(1.f-split)));
	return t*t*(3.f-2.f*t);
}

inline void BlendCinderOperateArm(float progress,CubeRigAnimation::CubeRigV1Pose& base,
	const CubeRigAnimation::CubeRigV1Pose& take) {
	using namespace CubeRigAnimation;
	using N=CubeRigNodeId;
	const float weight=CinderOperateWeight(progress);
	if (!(weight>0.f)) return;
	constexpr N left[]{N::LeftClavicle,N::LeftShoulder,N::LeftElbow,N::LeftWrist,N::LeftHandSocket};
	constexpr N right[]{N::RightClavicle,N::RightShoulder,N::RightElbow,N::RightWrist,N::RightHandSocket};
	for (unsigned n=0;n<5;++n) {
		auto& dst=base.local[CubeRigNodeIndex(left[n])];
		const auto& src=take.local[CubeRigNodeIndex(right[n])];
		if (!dst.valid || !src.valid) continue;
		const auto q=src.rotation;
		// Both chains use identical local rest axes. Reflect the rotation
		// across the rig's sagittal plane without copying bind translations.
		dst.rotation=CubeRigSlerpShortest(dst.rotation,{q.x,-q.y,-q.z,q.w},weight);
	}
}

} // namespace isekai::character
