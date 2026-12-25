#pragma once

#include "AdventurerActionTransition.h"
#include <DirectXMath.h>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace isekai::adventurer {

// Take one contiguous recovery interval, never infer velocity across a frame
// gap, reset, hit-stop plateau, or preview stall. This clock is the previous
// native action clock, not the clip's rescaled source clock.
inline float SwordRecoveryHistoryStep(uint64_t formerFrame, uint64_t frame,
	float formerNativeTime, float nativeTime) {
	const float dt = nativeTime - formerNativeTime;
	if (frame <= formerFrame || frame - formerFrame != 1u || !std::isfinite(dt) ||
		dt <= 0.f || dt > .05f) return 0.f;
	return dt;
}

// Cubic source extension: zero displacement at both ends; slope 1 at entry,
// 0 when the current entry envelope ends. Limit extrapolation to one observed
// step. Destination action, elapsed time and contact are not retimed.
inline float SwordArmCarryFraction(float time, float duration, float startup, float active, float historyStep) {
	if (!std::isfinite(historyStep) || historyStep <= 0.f ||
		ChainedSwordEntryWeight(time, duration, startup, active) <= 0.f) return 0.f;
	const float horizon = (std::min)(.10f, .5f * startup);
	if (time >= horizon) return 0.f;
	const float remain = 1.f - time / horizon;
	return (std::min)(1.f, (time * remain * remain) / historyStep);
}

using SwordPoseJoints = std::vector<std::pair<std::string, DirectX::XMFLOAT4X4>>;

// Known approved Wayfarer chain only. Extend parent-local rotation and keep
// each captured local translation/scale, so mounts move with the same hand and
// no fictitious limb length, shield/torso motion, or planted-foot travel is added.
inline bool ExtendWayfarerSwordArm(const SwordPoseJoints& earlier, const SwordPoseJoints& latest,
	float fraction, SwordPoseJoints& extended) {
	using namespace DirectX;
	constexpr std::array<const char*,8> chain{
		"Chest","RightClavicle","RightShoulder","RightElbow","RightWrist","RightHandSocket","WeaponGrip","WeaponTip"};
	if (earlier.size() != latest.size() || !std::isfinite(fraction) || fraction <= 0.f || fraction > 1.f)
		return false;
	std::array<size_t,chain.size()> at{};
	std::array<XMFLOAT4X4,chain.size()> result{};
	for (size_t k=0;k<chain.size();++k) {
		const auto a=std::find_if(latest.begin(),latest.end(),[&](const auto& p){return p.first==chain[k];});
		if (a==latest.end()) return false;
		at[k]=static_cast<size_t>(a-latest.begin());
		if (earlier[at[k]].first!=a->first) return false;
		const auto b=XMLoadFloat4x4(&a->second);
		const auto p=XMLoadFloat4x4(&earlier[at[k]].second);
		if (XMMatrixIsNaN(b)||XMMatrixIsInfinite(b)||XMMatrixIsNaN(p)||XMMatrixIsInfinite(p)) return false;
		if (k==0) { result[k]=a->second; continue; }
		const auto bParent=XMLoadFloat4x4(&latest[at[k-1]].second);
		const auto pParent=XMLoadFloat4x4(&earlier[at[k-1]].second);
		XMVECTOR bs,br,bt,ps,pr,pt;
		if (!XMMatrixDecompose(&bs,&br,&bt,b*XMMatrixInverse(nullptr,bParent)) ||
			!XMMatrixDecompose(&ps,&pr,&pt,p*XMMatrixInverse(nullptr,pParent))) return false;
		br=XMQuaternionNormalize(br); pr=XMQuaternionNormalize(pr);
		// A gross discontinuity is not a velocity sample. Keep the authored
		// position blend in that case instead of extrapolating a joint flip.
		const float dot=std::fabs(XMVectorGetX(XMQuaternionDot(pr,br)));
		if (!std::isfinite(dot) || dot < std::cos(XM_PIDIV4*.5f)) return false;
		const auto q=XMQuaternionNormalize(XMQuaternionSlerp(pr,br,1.f+fraction));
		const auto local=XMMatrixScalingFromVector(bs)*XMMatrixRotationQuaternion(q)*XMMatrixTranslationFromVector(bt);
		const auto model=local*XMLoadFloat4x4(&result[k-1]);
		if (XMMatrixIsNaN(model)||XMMatrixIsInfinite(model)) return false;
		XMStoreFloat4x4(&result[k],model);
	}
	extended=latest;
	for (size_t k=1;k<chain.size();++k) extended[at[k]].second=result[k];
	return true;
}

} // namespace isekai::adventurer
