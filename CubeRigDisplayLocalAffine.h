#pragma once

#include "CubeRigAnimationRuntime.h"

namespace CubeRigAnimation {

// DirectXMath uses row vectors. In S*R*T, the first three rows have w=0
// and are simply the corresponding rotation rows scaled by S. S and R
// both have an identity fourth row, which T replaces with [x,y,z,1].
inline DirectX::XMMATRIX CubeRigDisplayLocalAffine(const CubeRigV1LocalNodePose& pose) {
	using namespace DirectX;
	const auto limit=XMVectorReplicate(1000000.f);
	if (!XMVector3InBounds(XMLoadFloat3(&pose.position),limit) ||
		!XMVector3InBounds(XMLoadFloat3(&pose.scale),limit)) {
		// Keep legacy handling for corrupt/non-finite or implausible inputs;
		// the affine simplification does not promise identical NaN propagation.
		return CubeRigLocalPoseMatrix(pose);
	}
	const auto q=CubeRigNormalizeQuaternionOrIdentity(pose.rotation);
	auto matrix=XMMatrixRotationQuaternion(XMLoadFloat4(&q));
	matrix.r[0]=XMVectorScale(matrix.r[0],pose.scale.x);
	matrix.r[1]=XMVectorScale(matrix.r[1],pose.scale.y);
	matrix.r[2]=XMVectorScale(matrix.r[2],pose.scale.z);
	matrix.r[3]=XMVectorSet(pose.position.x,pose.position.y,pose.position.z,1.f);
	return matrix;
}

inline bool EvaluateCubeRigV1DisplayModelPose(CubeRigV1Pose& pose) {
	return EvaluateCubeRigV1ModelPoseUsing(pose,CubeRigDisplayLocalAffine);
}
}
