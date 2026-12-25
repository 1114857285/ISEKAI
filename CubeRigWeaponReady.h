#pragma once

#include "CubeRigAnimationRuntime.h"
#include "CubeRigAnimationSet.h"

namespace isekai::character {
struct WeaponReadyTake {
	const char* path=nullptr;
	float duration=0.f,first=0.f,last=0.f;
	constexpr float Time(float progress) const { return first+(last-first)*progress; }
};

constexpr WeaponReadyTake WeaponReadyClip(CubeRigV2AnimationSet set) {
	if (set==CubeRigV2AnimationSet::SwordShield) return {
		"Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/draw_sword_1.cuberigclip",.50f,3.f/30.f,7.f/30.f};
	if (set==CubeRigV2AnimationSet::Archer) return {
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/standing_equip_bow.cuberigclip",.90f,12.f/30.f,23.f/30.f};
	return {};
}

inline float WeaponReadyBlend(float progress) {
	if (!(progress>0.f && progress<1.f)) return 0.f;
	const float t=(std::min)(1.f,(std::min)(progress/.22f,(1.f-progress)/.30f));
	return t*t*(3.f-2.f*t);
}

constexpr bool WeaponReadyAffects(CubeRigV2AnimationSet set,CubeRigAnimation::CubeRigNodeId id) {
	using N=CubeRigAnimation::CubeRigNodeId;
	if (set==CubeRigV2AnimationSet::Archer)
		return id==N::LeftClavicle || id==N::LeftShoulder || id==N::LeftElbow || id==N::LeftWrist || id==N::LeftHandSocket;
	if (set==CubeRigV2AnimationSet::SwordShield)
		return id==N::RightClavicle || id==N::RightShoulder || id==N::RightElbow || id==N::RightWrist || id==N::RightHandSocket;
	return false;
}

// Preserve bind lengths, base locomotion and the real attachment child.
// The weapon still belongs to the original hand socket after the overlay.
inline void BlendWeaponReadyArm(CubeRigV2AnimationSet set,float progress,
	CubeRigAnimation::CubeRigV1Pose& base,const CubeRigAnimation::CubeRigV1Pose& take) {
	using namespace CubeRigAnimation;
	const float weight=WeaponReadyBlend(progress);
	if (!(weight>0.f)) return;
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		if (!WeaponReadyAffects(set,spec.id)) continue;
		const auto i=CubeRigNodeIndex(spec.id);
		if (base.local[i].valid && take.local[i].valid)
			base.local[i].rotation=CubeRigSlerpShortest(base.local[i].rotation,take.local[i].rotation,weight);
	}
}
}
