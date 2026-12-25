#pragma once

#include "CubeRigFootPlant.h"

namespace isekai::character {

struct CubeRigSupportGripSolution {
	DirectX::XMFLOAT4X4 shoulder{};
	DirectX::XMFLOAT4X4 elbow{};
	DirectX::XMFLOAT4X4 wrist{};
	float rawErrorMeters = 0.0f;
	float solvedErrorMeters = 0.0f;
};

namespace cube_rig_support_detail {

inline bool HasFiniteAffineBasis(DirectX::FXMMATRIX matrix) {
	using namespace DirectX;
	if (XMMatrixIsNaN(matrix) || XMMatrixIsInfinite(matrix) ||
		std::fabs(XMVectorGetW(matrix.r[0])) > 0.0001f ||
		std::fabs(XMVectorGetW(matrix.r[1])) > 0.0001f ||
		std::fabs(XMVectorGetW(matrix.r[2])) > 0.0001f ||
		std::fabs(XMVectorGetW(matrix.r[3]) - 1.0f) > 0.0001f) return false;
	const float determinant = XMVectorGetX(XMMatrixDeterminant(matrix));
	return std::isfinite(determinant) && std::fabs(determinant) > 0.000001f;
}

inline DirectX::XMFLOAT3 Translation(const DirectX::XMFLOAT4X4& matrix) {
	return { matrix._41, matrix._42, matrix._43 };
}

inline float SmoothUnit(float x) {
	x = std::clamp(x, 0.0f, 1.0f);
	return x * x * (3.0f - 2.0f * x);
}

} // namespace cube_rig_support_detail

// The weapon node and its right-hand chain are immutable. Move only the
// support arm, measuring distance between the visible palm and grip center.
// Success means a valid fixed-length solution, not necessarily a reached grip;
// the caller chooses a contact policy using solvedErrorMeters. On invalid input
// leave output untouched. Model-space offsets are applied exactly once.
[[nodiscard]] inline bool TrySolveCubeRigSupportGrip(
	const DirectX::XMFLOAT4X4& shoulder, const DirectX::XMFLOAT4X4& elbow,
	const DirectX::XMFLOAT4X4& wrist, const DirectX::XMFLOAT4X4& weapon,
	DirectX::XMFLOAT3 pivotLocal, DirectX::XMFLOAT3 palmLocal,
	CubeRigSupportGripSolution& output) {
	using namespace DirectX;
	using namespace cube_rig_support_detail;
	using namespace foot_plant_detail;
	const XMMATRIX wristModel = XMLoadFloat4x4(&wrist);
	const XMMATRIX weaponModel = XMLoadFloat4x4(&weapon);
	if (!HasFiniteAffineBasis(XMLoadFloat4x4(&shoulder)) || !HasFiniteAffineBasis(XMLoadFloat4x4(&elbow)) ||
		!HasFiniteAffineBasis(wristModel) || !HasFiniteAffineBasis(weaponModel) ||
		!IsFinite(pivotLocal) || !IsFinite(palmLocal)) return false;
	const XMFLOAT3 start = Translation(shoulder), mid = Translation(elbow), end = Translation(wrist);
	const XMVECTOR startPoint = XMLoadFloat3(&start);
	const float upperLength = Length(XMLoadFloat3(&mid) - startPoint);
	const float lowerLength = Length(XMLoadFloat3(&end) - XMLoadFloat3(&mid));
	if (!std::isfinite(upperLength) || !std::isfinite(lowerLength) ||
		upperLength <= kSegmentEpsilon || lowerLength <= kSegmentEpsilon) return false;
	const float maxReach = upperLength + lowerLength;
	const float minReach = std::fabs(upperLength - lowerLength);
	const XMVECTOR target = XMVector3TransformCoord(XMLoadFloat3(&pivotLocal), weaponModel);
	const XMVECTOR palmOffset = XMLoadFloat3(&palmLocal);
	const float rawError = Length(target - XMVector3TransformCoord(palmOffset, wristModel));
	const XMVECTOR originalWristTarget = target - XMVector3TransformNormal(palmOffset, wristModel);
	const float originalReach = Length(originalWristTarget - startPoint);
	if (!std::isfinite(rawError) || !std::isfinite(originalReach) || !std::isfinite(maxReach)) return false;

	// A closed CubeRig fist grasps across its local X axis; the hilt runs along
	// weapon-local Y. Choose the sign nearest the animation and rotate only by
	// the shortest swing. This preserves roll about the grip and avoids a snap
	// if the authored wrist is sideways, upside down or still out of reach.
	const XMVECTOR gripAxis = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0, 1, 0, 0), weaponModel));
	const XMVECTOR handAxis = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(1, 0, 0, 0), wristModel));
	const float alignment = std::clamp(XMVectorGetX(XMVector3Dot(handAxis, gripAxis)), -1.0f, 1.0f);
	if (!std::isfinite(alignment)) return false;
	const float reachMargin = (std::min)(maxReach - originalReach, originalReach - minReach);
	const float wristWeight = SmoothUnit(reachMargin / 0.055f) * SmoothUnit((std::fabs(alignment) - 0.35f) / 0.30f);
	XMMATRIX revisedWrist = wristModel;
	XMVECTOR wristTarget = originalWristTarget;
	if (wristWeight > 0.0f) {
		const XMVECTOR goalAxis = alignment < 0.0f ? XMVectorNegate(gripAxis) : gripAxis;
		const XMVECTOR swingAxis = XMVector3Cross(handAxis, goalAxis);
		const float sine = Length(swingAxis);
		if (sine > 0.000001f) {
			constexpr float kMaxWristSwing = 0.50f;
			const float angle = (std::min)(kMaxWristSwing, std::atan2(sine, std::fabs(alignment))) * wristWeight;
			const XMVECTOR rotation = XMQuaternionRotationNormal(XMVectorScale(swingAxis, 1.0f / sine), angle);
			// Row-vector model axes: rotate the original basis in model space.
			const XMMATRIX aimed = wristModel * XMMatrixRotationQuaternion(rotation);
			const XMVECTOR aimedWristTarget = target - XMVector3TransformNormal(palmOffset, aimed);
			const float aimedReach = Length(aimedWristTarget - startPoint);
			if (std::isfinite(aimedReach) && aimedReach >= minReach && aimedReach <= maxReach) {
				revisedWrist = aimed;
				wristTarget = aimedWristTarget;
			}
		}
	}

	XMFLOAT3 requestedWrist{}, nextElbow{}, nextWrist{};
	XMStoreFloat3(&requestedWrist, wristTarget);
	CubeRigSupportGripSolution result;
	if (!TrySolveFootPlantLeg(start, mid, end, requestedWrist, 1.0f, nextElbow, nextWrist) ||
		!RotateFootPlantBone(shoulder, mid, start, nextElbow, result.shoulder) ||
		!RotateFootPlantBone(elbow, end, nextElbow, nextWrist, result.elbow)) return false;
	revisedWrist.r[3] = XMVectorSet(nextWrist.x, nextWrist.y, nextWrist.z, 1.0f);
	XMStoreFloat4x4(&result.wrist, revisedWrist);
	result.rawErrorMeters = rawError;
	result.solvedErrorMeters = Length(target - XMVector3TransformCoord(palmOffset, revisedWrist));
	if (!std::isfinite(result.solvedErrorMeters)) return false;
	output = result;
	return true;
}

// Move the already solved support chain as one rigid assembly. Small deficits
// can be supplied by the shoulder girdle, but the correction fades away before
// a clearly unreachably authored pose starts dragging the shoulder after it.
// The caller translates the corresponding clavicle by the same model-space delta.
[[nodiscard]] inline bool TryProtractCubeRigSupportGrip(
	const CubeRigSupportGripSolution& base, const DirectX::XMFLOAT4X4& weapon,
	DirectX::XMFLOAT3 pivotLocal, DirectX::XMFLOAT3 palmLocal,
	CubeRigSupportGripSolution& output, DirectX::XMFLOAT3& shoulderTravel) {
	using namespace DirectX;
	using namespace cube_rig_support_detail;
	using namespace foot_plant_detail;
	const XMMATRIX wrist = XMLoadFloat4x4(&base.wrist);
	const XMMATRIX weaponModel = XMLoadFloat4x4(&weapon);
	if (!HasFiniteAffineBasis(wrist) || !HasFiniteAffineBasis(weaponModel) ||
		!HasFiniteAffineBasis(XMLoadFloat4x4(&base.shoulder)) || !HasFiniteAffineBasis(XMLoadFloat4x4(&base.elbow)) ||
		!IsFinite(pivotLocal) || !IsFinite(palmLocal) || !std::isfinite(base.rawErrorMeters)) return false;
	const auto target = XMVector3TransformCoord(XMLoadFloat3(&pivotLocal), weaponModel);
	const auto palm = XMVector3TransformCoord(XMLoadFloat3(&palmLocal), wrist);
	const XMVECTOR difference = target - palm;
	const float gap = Length(difference);
	constexpr float kMaxTravel = 0.10f;
	constexpr float kFadeStart = 0.12f;
	constexpr float kFadeEnd = 0.20f;
	constexpr float kMinGain = 0.000001f;
	if (!std::isfinite(gap) || gap <= kMinGain || gap >= kFadeEnd) return false;
	const float distance = (std::min)(gap, kMaxTravel) * (1.0f - SmoothUnit((gap - kFadeStart) / (kFadeEnd - kFadeStart)));
	if (distance <= kMinGain) return false;
	XMFLOAT3 delta{};
	XMStoreFloat3(&delta, XMVectorScale(difference, distance / gap));
	const auto translate = [&](XMFLOAT4X4& matrix) {
		matrix._41 += delta.x;
		matrix._42 += delta.y;
		matrix._43 += delta.z;
	};
	CubeRigSupportGripSolution revised = base;
	translate(revised.shoulder);
	translate(revised.elbow);
	translate(revised.wrist);
	revised.solvedErrorMeters = Length(target - XMVector3TransformCoord(XMLoadFloat3(&palmLocal), XMLoadFloat4x4(&revised.wrist)));
	if (!IsFinite(Translation(revised.shoulder)) || !IsFinite(Translation(revised.elbow)) ||
		!std::isfinite(revised.solvedErrorMeters) || revised.solvedErrorMeters >= gap - kMinGain) return false;
	output = revised;
	shoulderTravel = delta;
	return true;
}

} // namespace isekai::character
