#pragma once

#include "CubeRigGroundedTurn.h"
#include "CubeRigAnimationRuntime.h"
#include "CubeMeshHumanoidBind.h"

namespace isekai::character {

inline float GroundTurnBootPlane(const CubeRigAnimation::CubeRigV1Pose& pose,DirectX::FXMMATRIX root) {
	using namespace CubeRigAnimation;
	using namespace DirectX;
	using N=CubeRigNodeId;
	const auto local=[&](N n) { return CubeRigLocalPoseMatrix(pose.local[CubeRigNodeIndex(n)]); };
	const auto pelvis=local(N::Hips)*root;
	const auto sole=[&](bool right,N hip,N knee,N ankle,N foot) {
		const auto at=local(ankle)*local(knee)*local(hip)*pelvis;
		const auto toes=local(foot)*at;
		return CubeMesh::BootSole(CubeMesh::MakeBootBind(false,right),at,toes,XMMatrixIdentity()).y;
	};
	return (std::min)(sole(false,N::LeftHip,N::LeftKnee,N::LeftAnkle,N::LeftFootSocket),
		sole(true,N::RightHip,N::RightKnee,N::RightAnkle,N::RightFootSocket));
}

inline bool PreserveBootPlane(CubeRigAnimation::CubeRigV1Pose& pose,DirectX::FXMMATRIX root,
	DirectX::CXMMATRIX inverseRoot,float plane) {
	using namespace CubeRigAnimation;
	using namespace DirectX;
	const auto placed=GroundTurnBootPlane(pose,root);
	if (!std::isfinite(plane) || !std::isfinite(placed)) return false;
	// Only move the presentation pelvis vertically in world space. This also
	// keeps hands and torso rigidly attached while the legs absorb the contact.
	const auto lift=XMVector3TransformNormal(XMVectorSet(0.f,plane-placed,0.f,0.f),inverseRoot);
	auto& hips=pose.local[CubeRigNodeIndex(CubeRigNodeId::Hips)];
	XMStoreFloat3(&hips.position,XMLoadFloat3(&hips.position)+lift);
	return true;
}

// Take only the local leg rotation relative to the source stance. Copying
// the full source pose would add a second turn over the gameplay body yaw.
inline void ApplyGroundTurnPose(GroundTurnFrame cue,CubeRigAnimation::CubeRigV1Pose& stance,
	const CubeRigAnimation::CubeRigV1Pose& authored,const CubeRigAnimation::CubeRigV1Pose& first,
	const CubeRigAnimation::CubeRigV1Pose& last) {
	using namespace CubeRigAnimation;
	using namespace DirectX;
	using N=CubeRigNodeId;
	if (!cue.Active() || !(cue.sweep>=0.f && cue.sweep<=1.f && cue.weight<=1.f)) return;
	constexpr N legs[]{N::LeftHip,N::LeftKnee,N::LeftAnkle,N::LeftFootSocket,
		N::RightHip,N::RightKnee,N::RightAnkle,N::RightFootSocket};
	auto& hips=stance.local[CubeRigNodeIndex(N::Hips)];
	const auto& rootNode=stance.local[CubeRigNodeIndex(N::Root)];
	if (!hips.valid || !rootNode.valid) return;
	const auto root=CubeRigLocalPoseMatrix(rootNode);
	XMVECTOR determinant{};
	const auto inverseRoot=XMMatrixInverse(&determinant,root);
	if (!(std::fabs(XMVectorGetX(determinant))>.00001f) || XMMatrixIsNaN(inverseRoot) || XMMatrixIsInfinite(inverseRoot)) return;
	for (const auto node:legs) {
		const auto i=CubeRigNodeIndex(node);
		if (!stance.local[i].valid || !authored.local[i].valid || !first.local[i].valid || !last.local[i].valid) return;
	}
	const auto plane=GroundTurnBootPlane(stance,root);
	if (!std::isfinite(plane)) return;
	std::array<XMFLOAT4,std::size(legs)> original{};
	std::size_t part=0;
	for (const auto node:legs) {
		const auto i=CubeRigNodeIndex(node);
		auto& dst=stance.local[i];
		original[part++]=dst.rotation;
		const auto neutral=CubeRigSlerpShortest(first.local[i].rotation,last.local[i].rotation,cue.sweep);
		const auto delta=XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&neutral)),XMLoadFloat4(&authored.local[i].rotation));
		const auto goal=XMQuaternionMultiply(XMLoadFloat4(&dst.rotation),delta);
		XMFLOAT4 rotation{};
		XMStoreFloat4(&rotation,XMQuaternionNormalize(goal));
		dst.rotation=CubeRigSlerpShortest(dst.rotation,rotation,cue.weight);
	}
	if (!PreserveBootPlane(stance,root,inverseRoot,plane)) {
		for (std::size_t i=0;i<std::size(legs);++i) stance.local[CubeRigNodeIndex(legs[i])].rotation=original[i];
	}
}
}
