#pragma once

#include "CubeRigSupportGrip.h"
#include "IsekaiCastleMapLayout.h"

#include <array>

namespace IsekaiRamTransportHandle {
using IsekaiCastleMap::Point;
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4X4;

// Two iron arms hinge into the rear timber and carry one rounded oak bar.
// The transport grip never changes the authored path, operator seat or hull.
inline constexpr float kHalfWidth=.53f, kHandSide=.25f, kOakDiameter=.072f;
inline constexpr float kHingeY=.71f, kHingeZ=-1.12f;
inline constexpr float kOpenY=1.31f, kOpenZ=-2.15f;
inline constexpr float kFoldRadians=.94f;
inline constexpr float kPalmToleranceMetres=.016f;
inline constexpr XMFLOAT3 kBlockPalm{0.f,-.05f,.02f};

inline float AdvanceDeployment(float current,bool hauling,float dt) {
	if (!std::isfinite(dt) || dt<=0.f || !std::isfinite(current)) return current;
	const float maxChange=4.5f*(std::min)(dt,.10f);
	const float desired=hauling?1.f:0.f;
	return std::clamp(current+std::clamp(desired-current,-maxChange,maxChange),0.f,1.f);
}

struct Frame {
	std::array<XMFLOAT3,2> hinges{},barEnds{};
	// Socket local Y is the axis of the actual crossbar.
	std::array<XMFLOAT4X4,2> palms{};
};
inline Frame At(Point origin,float pitch,float yaw,float extension) {
	using namespace DirectX;
	const float fold=(1.f-std::clamp(extension,0.f,1.f))*kFoldRadians;
	const float dy=kOpenY-kHingeY, dz=kOpenZ-kHingeZ;
	const float y=kHingeY+dy*std::cos(fold)-dz*std::sin(fold);
	const float z=kHingeZ+dy*std::sin(fold)+dz*std::cos(fold);
	const auto chassis=XMMatrixRotationX(pitch)*XMMatrixRotationY(yaw)*XMMatrixTranslation(origin.x,origin.y,origin.z);
	const auto contactAxis=XMMatrixRotationZ(-XM_PIDIV2);
	const auto position=[&](float x,float height,float depth) {
		XMFLOAT3 out{};
		XMStoreFloat3(&out,XMVector3TransformCoord(XMVectorSet(x,height,depth,1.f),chassis));
		return out;
	};
	Frame out;
	for (std::size_t i=0;i<2;++i) {
		const float side=i==0?-1.f:1.f;
		out.hinges[i]=position(side*kHalfWidth,kHingeY,kHingeZ);
		out.barEnds[i]=position(side*kHalfWidth,y,z);
		XMStoreFloat4x4(&out.palms[i],contactAxis*XMMatrixTranslation(side*kHandSide,y,z)*chassis);
	}
	return out;
}

struct Arm { XMFLOAT4X4 shoulder,elbow,wrist; };
inline bool SolvePair(const std::array<XMFLOAT4X4,2>& palms,DirectX::FXMMATRIX actorToWorld,float roleScale,
	const std::array<Arm,2>& arms,std::array<Arm,2>& output) {
	using namespace DirectX;
	using namespace isekai::character;
	if (!std::isfinite(roleScale) || roleScale<=.01f ||
		!cube_rig_support_detail::HasFiniteAffineBasis(actorToWorld)) return false;
	const auto inverse=XMMatrixInverse(nullptr,actorToWorld);
	std::array<Arm,2> result{};
	for (std::size_t i=0;i<2;++i) {
		XMFLOAT4X4 target;
		XMStoreFloat4x4(&target,XMLoadFloat4x4(&palms[i])*inverse);
		CubeRigSupportGripSolution grip;
		const auto& arm=arms[i];
		if (!TrySolveCubeRigSupportGrip(arm.shoulder,arm.elbow,arm.wrist,target,{},kBlockPalm,grip) ||
			grip.solvedErrorMeters*roleScale>kPalmToleranceMetres) return false;
		result[i]={grip.shoulder,grip.elbow,grip.wrist};
	}
	output=result; // Both hands reach; no one-handed or stretched fallback.
	return true;
}
inline bool SolvePair(const Frame& bar,DirectX::FXMMATRIX actorToWorld,float roleScale,
	const std::array<Arm,2>& arms,std::array<Arm,2>& output) {
	return SolvePair(bar.palms,actorToWorld,roleScale,arms,output);
}
}
