#pragma once

#include "CombatArrowQuiver.h"
#include "CubeRigLadderPose.h"

namespace isekai::character::siege_quiver {
// Chest-space measurements in metres on the standing 1.80 m model.
inline constexpr DirectX::XMFLOAT3 kShellDimensions{.152f,.610f,.142f};
inline constexpr float kLean=-.43f;
inline constexpr DirectX::XMFLOAT3 kShellCenter{.105f,-.133f,-.213f};
inline constexpr DirectX::XMFLOAT3 kFletchDimensions{.133f,.160f,.107f};
inline constexpr unsigned kShellPart=171u, kFletchPart=172u, kHarnessPart=173u;

enum class Witness { Hidden, Empty, Carried };
inline constexpr Witness Read(bool inSiege,bool usesBow,bool bowSidearm,const CombatArrowQuiver* arrows) {
	if (!inSiege || !(usesBow || bowSidearm) || !arrows) return Witness::Hidden;
	// Only an authoritative finite supply can become visibly empty. This
	// bundle is a stock indication, not a one-model-per-arrow counter.
	return arrows->HasArrow() ? Witness::Carried : Witness::Empty;
}

inline DirectX::XMFLOAT3 AlongCase(float fromCenterY) {
	return {kShellCenter.x-std::sin(kLean)*fromCenterY,kShellCenter.y+std::cos(kLean)*fromCenterY,kShellCenter.z};
}
inline DirectX::XMFLOAT3 GripLocal() { return AlongCase(kShellDimensions.y*.5f+.054f); }

inline float ContactWeight(float progress) {
	if (!(progress>.22f && progress<.74f)) return 0.f;
	const float a=std::clamp((progress-.22f)/.19f,0.f,1.f);
	const float b=std::clamp((.74f-progress)/.19f,0.f,1.f);
	const float w=(std::min)(a,b);
	return w*w*(3.f-2.f*w);
}

// Presentation only. Use the same fixed-length limb solution already used
// for climbing. The live chest and palm's orientation are immutable.
inline bool MatchStowHand(float progress,const DirectX::XMFLOAT4X4& chest,DirectX::XMFLOAT3 palmLocal,
	DirectX::XMFLOAT4X4& shoulder,DirectX::XMFLOAT4X4& elbow,DirectX::XMFLOAT4X4& wrist) {
	using namespace DirectX;
	const float weight=ContactWeight(progress);
	if (!(weight>0.f)) return false;
	const auto matrix=XMLoadFloat4x4(&chest);
	if (XMMatrixIsNaN(matrix) || XMMatrixIsInfinite(matrix)) return false;
	const auto pivot=GripLocal();
	XMFLOAT3 target{};
	XMStoreFloat3(&target,XMVector3TransformCoord(XMLoadFloat3(&pivot),matrix)-
		XMVector3TransformNormal(XMLoadFloat3(&palmLocal),XMLoadFloat4x4(&wrist)));
	return SolveCubeRigLadderLimb(shoulder,elbow,wrist,target,weight);
}
}
