#pragma once

#include "CubeRigAnimationRuntime.h"

namespace isekai::character {

inline constexpr const char* kSiegeVictoryClip="Res/Gameplay/CubeRig/Clips/ambient/victory.cuberigclip";
inline constexpr float kSiegeVictoryClipDuration=256.f/30.f;
inline constexpr float kSiegeVictoryClipFirst=20.f/30.f;
inline constexpr float kSiegeVictoryClipLast=81.f/30.f;

inline float SiegeVictoryWeight(float progress) {
	if (!(progress>0.f && progress<1.f)) return 0.f;
	const float t=(std::min)(1.f,(std::min)(progress/.16f,(1.f-progress)/.19f));
	return t*t*(3.f-2.f*t);
}

inline float SiegeVictorySampleSeconds(float progress) {
	const float t=std::isfinite(progress) ? std::clamp(progress,0.f,1.f) : 0.f;
	return kSiegeVictoryClipFirst+(kSiegeVictoryClipLast-kSiegeVictoryClipFirst)*t;
}

inline void AddSiegeVictoryGesture(float progress,bool freeLeftHand,CubeRigAnimation::CubeRigV1Pose& base,
	const CubeRigAnimation::CubeRigV1Pose& reference,const CubeRigAnimation::CubeRigV1Pose& take) {
	using namespace CubeRigAnimation;
	using namespace DirectX;
	using N=CubeRigNodeId;
	const float weight=SiegeVictoryWeight(progress);
	if (weight<=0.f) return;
	const auto rotate=[&](N node,float share) {
		const auto i=CubeRigNodeIndex(node);
		auto& dst=base.local[i];
		if (!dst.valid || !reference.local[i].valid || !take.local[i].valid) return;
		// Apply a local authored delta, not an unarmed bind pose. Multiplication
		// takes child then parent in DirectXMath. Never copy asset translations.
		XMFLOAT4 delta{};
		XMStoreFloat4(&delta,XMQuaternionNormalize(XMQuaternionMultiply(
			XMLoadFloat4(&take.local[i].rotation),
			XMQuaternionConjugate(XMLoadFloat4(&reference.local[i].rotation)))));
		const auto blend=CubeRigSlerpShortest({0,0,0,1},delta,weight*share);
		XMStoreFloat4(&dst.rotation,XMQuaternionNormalize(XMQuaternionMultiply(
			XMLoadFloat4(&blend),XMLoadFloat4(&dst.rotation))));
	};
	// Neither head bone is a weapon ancestor. Touch the left arm only when
	// the live equipment path guarantees there is no left-hand item or shield.
	rotate(N::Neck,.70f);
	rotate(N::Head,.70f);
	if (freeLeftHand) {
		rotate(N::LeftClavicle,.40f);
		rotate(N::LeftShoulder,.52f);
		rotate(N::LeftElbow,.46f);
	}
}
} // namespace isekai::character
