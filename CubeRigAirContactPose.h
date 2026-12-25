#pragma once

#include "CubeRigAirContact.h"
#include "CubeRigAnimationRuntime.h"
#include "CubeRigGroundedTurnPose.h"

namespace isekai::character {

inline std::optional<float> BowRunLandSeconds(const CubeRigAnimation::CubeRigClipV2Asset& clip,float progress) {
	using namespace CubeRigAnimation;
	if (!(progress>=0.f && progress<=1.f) || clip.looping) return {};
	constexpr std::size_t first=4,last=21;
	const auto take=AirContactClip(AirContactFamily::Bow,AirContactPhase::RunLand);
	const auto& keys=clip.tracks[CubeRigNodeIndex(CubeRigNodeId::Root)].keys;
	if (keys.size()<=last || std::fabs(clip.duration-take.duration)>.001f ||
		std::fabs(keys[first].time-take.first)>.001f || std::fabs(keys[last].time-take.last)>.001f ||
		!(std::fabs(keys[last].position.z-keys[first].position.z-kBowRunLandDistance)<.001f)) return {};
	for (auto i=first+1;i<=last;++i)
		if (!(keys[i].position.z>keys[i-1].position.z && keys[i].time>keys[i-1].time)) return {};
	const auto z=CubeRigLerp(keys[first].position.z,keys[last].position.z,progress);
	const auto next=std::lower_bound(keys.begin()+first+1,keys.begin()+last, z,
		[](const auto& key,float target){return key.position.z<target;});
	const auto& from=*(next-1);
	return CubeRigLerp(from.time,next->time,CubeRigClamp01((z-from.position.z)/(next->position.z-from.position.z)));
}

// The contact take supplies knees, feet and pelvis compression. Keep the
// live Root, pelvis orientation and X/Z, weapon joints and both hand sources.
// A staff or axe follows the matching stance as the character absorbs impact.
inline void ApplyAirContactLowerBody(AirContactPhase phase,float progress,
	CubeRigAnimation::CubeRigV1Pose& stance,const CubeRigAnimation::CubeRigV1Pose& authored) {
	using namespace CubeRigAnimation;
	using N=CubeRigNodeId;
	if ((phase!=AirContactPhase::Fall && phase!=AirContactPhase::Land && phase!=AirContactPhase::RunLand) ||
		!(progress>=0.f && progress<=1.f)) return;
	const float remaining=phase==AirContactPhase::RunLand ? (std::min)({1.f,progress/.18f,2.f*(1.f-progress)}) :
		phase==AirContactPhase::Land ? (std::min)(1.f,2.f*(1.f-progress)) : 1.f;
	const float weight=remaining*remaining*(3.f-2.f*remaining);
	if (!(weight>0.f)) return;
	const auto pelvis=CubeRigNodeIndex(N::Hips);
	if (!stance.local[pelvis].valid || !authored.local[pelvis].valid) return;
	stance.local[pelvis].position.y=CubeRigLerp(stance.local[pelvis].position.y,authored.local[pelvis].position.y,weight);
	using namespace DirectX;
	// Re-express the thigh roots in the live pelvis frame. Copying a thigh's
	// local rotation alone also copies its assumption about the source pelvis
	// tilt; a weapon-ready pelvis can then drive both soles below the contact.
	const auto reframe=XMQuaternionMultiply(XMLoadFloat4(&authored.local[pelvis].rotation),
		XMQuaternionInverse(XMLoadFloat4(&stance.local[pelvis].rotation)));
	const auto partial=XMQuaternionSlerp(XMQuaternionIdentity(),reframe,weight);
	constexpr N legs[]{N::LeftHip,N::LeftKnee,N::LeftAnkle,N::LeftFootSocket,
		N::RightHip,N::RightKnee,N::RightAnkle,N::RightFootSocket};
	for (auto bone:legs) {
		auto& dst=stance.local[CubeRigNodeIndex(bone)];
		const auto& src=authored.local[CubeRigNodeIndex(bone)];
		if (!dst.valid || !src.valid) continue;
		auto rotation=src.rotation;
		if (bone==N::LeftHip || bone==N::RightHip) {
			XMStoreFloat4(&rotation,XMQuaternionMultiply(XMLoadFloat4(&rotation),reframe));
			XMStoreFloat3(&dst.position,XMVector3Rotate(XMLoadFloat3(&dst.position),partial));
		}
		// Keep the stance's existing local limb lengths and retargeted sockets.
		dst.rotation=CubeRigSlerpShortest(dst.rotation,rotation,weight);
	}
}

// The running take's pelvis assumes its own long first stride. When layered
// over today's gait it can put a foot below the ground. Use the same boot
// support plane as grounded turns instead of raising the whole entity.
inline void ApplyBowRunningLanding(float progress,CubeRigAnimation::CubeRigV1Pose& stance,
	const CubeRigAnimation::CubeRigV1Pose& authored) {
	using namespace CubeRigAnimation;
	using namespace DirectX;
	if (!(progress>0.f && progress<1.f)) return;
	const auto& rootNode=stance.local[CubeRigNodeIndex(CubeRigNodeId::Root)];
	if (!rootNode.valid) return;
	const auto root=CubeRigLocalPoseMatrix(rootNode);
	XMVECTOR determinant{};
	const auto inverse=XMMatrixInverse(&determinant,root);
	if (!(std::fabs(XMVectorGetX(determinant))>.00001f) || XMMatrixIsNaN(inverse) || XMMatrixIsInfinite(inverse)) return;
	auto result=stance;
	ApplyAirContactLowerBody(AirContactPhase::RunLand,progress,result,authored);
	if (PreserveBootPlane(result,root,inverse,GroundTurnBootPlane(stance,root))) stance=result;
}

} // namespace isekai::character
