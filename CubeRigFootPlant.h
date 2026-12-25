#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace isekai::character {

namespace foot_plant_detail {

inline constexpr float kSegmentEpsilon = 0.00001f;
inline constexpr float kPoleEpsilon = 0.0001f;

inline bool IsFinite(const DirectX::XMFLOAT3& value) {
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

inline float Length(DirectX::FXMVECTOR value) {
	return DirectX::XMVectorGetX(DirectX::XMVector3Length(value));
}

inline DirectX::XMVECTOR RejectAxis(DirectX::FXMVECTOR value, DirectX::FXMVECTOR axis) {
	return DirectX::XMVectorSubtract(value, DirectX::XMVectorMultiply(DirectX::XMVector3Dot(value, axis), axis));
}

inline DirectX::XMVECTOR StablePerpendicular(DirectX::FXMVECTOR axis) {
	using namespace DirectX;
	XMVECTOR pole = RejectAxis(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), axis);
	if (Length(pole) < kPoleEpsilon) {
		pole = RejectAxis(XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f), axis);
	}
	return XMVector3Normalize(pole);
}

} // namespace foot_plant_detail

// All points use one coordinate frame. The caller chooses the planted target
// and blend envelope; this solver never updates contacts, roots, or clocks.
// The effective weighted target is reach-clamped, not the authored leg lengths.
inline bool TrySolveFootPlantLeg(
	DirectX::XMFLOAT3 hip, DirectX::XMFLOAT3 knee, DirectX::XMFLOAT3 foot,
	DirectX::XMFLOAT3 desiredFoot, float weight,
	DirectX::XMFLOAT3& solvedKnee, DirectX::XMFLOAT3& solvedFoot) {
	using namespace DirectX;
	using namespace foot_plant_detail;
	if (!IsFinite(hip) || !IsFinite(knee) || !IsFinite(foot) || !IsFinite(desiredFoot) ||
		!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) return false;

	const XMVECTOR root = XMLoadFloat3(&hip);
	const XMVECTOR originalKnee = XMLoadFloat3(&knee);
	const XMVECTOR originalFoot = XMLoadFloat3(&foot);
	const XMVECTOR upper = XMVectorSubtract(originalKnee, root);
	const float upperLength = Length(upper);
	const float lowerLength = Length(XMVectorSubtract(originalFoot, originalKnee));
	if (!std::isfinite(upperLength) || !std::isfinite(lowerLength) ||
		upperLength <= kSegmentEpsilon || lowerLength <= kSegmentEpsilon) return false;
	if (weight == 0.0f || XMVector3Equal(originalFoot, XMLoadFloat3(&desiredFoot))) {
		solvedKnee = knee;
		solvedFoot = foot;
		return true;
	}

	const XMVECTOR weightedTarget = XMVectorLerp(originalFoot, XMLoadFloat3(&desiredFoot), weight);
	XMVECTOR axis = XMVectorSubtract(weightedTarget, root);
	const float targetDistance = Length(axis);
	if (!std::isfinite(targetDistance)) return false;
	if (targetDistance <= kSegmentEpsilon) {
		axis = XMVectorSubtract(originalFoot, root);
		if (Length(axis) <= kSegmentEpsilon) axis = upper;
	}
	axis = XMVector3Normalize(axis);

	const double upperMeters = upperLength;
	const double lowerMeters = lowerLength;
	const double maxReach = upperMeters + lowerMeters;
	const double minReach = (std::max)(std::fabs(upperMeters - lowerMeters),
		static_cast<double>(kSegmentEpsilon));
	const double reach = std::clamp(static_cast<double>(targetDistance), minReach, maxReach);
	// Project the original knee onto the new bend plane. A straight authored
	// leg carries no pole around its axis, so pick deterministic forward/right.
	XMVECTOR pole = RejectAxis(XMVectorScale(upper, 1.0f / upperLength), axis);
	if (Length(pole) < kPoleEpsilon) pole = StablePerpendicular(axis);
	else pole = XMVector3Normalize(pole);
	const double jointAlong = (upperMeters * upperMeters - lowerMeters * lowerMeters + reach * reach) / (2.0 * reach);
	const float jointOut = static_cast<float>(std::sqrt((std::max)(0.0, upperMeters * upperMeters - jointAlong * jointAlong)));
	XMFLOAT3 nextKnee{}, nextFoot{};
	XMStoreFloat3(&nextKnee, XMVectorAdd(root, XMVectorAdd(XMVectorScale(axis, static_cast<float>(jointAlong)),
		XMVectorScale(pole, jointOut))));
	XMStoreFloat3(&nextFoot, XMVectorAdd(root, XMVectorScale(axis, static_cast<float>(reach))));
	if (!IsFinite(nextKnee) || !IsFinite(nextFoot)) return false;
	solvedKnee = nextKnee;
	solvedFoot = nextFoot;
	return true;
}

// Prefer support height over horizontal lock when both cannot be met with the
// authored rigid limb. Intersect the reach sphere with the target Y plane;
// the standard radial fallback would otherwise lift the planted sole.
inline bool TrySolveFootPlantLegOnFloor(
	DirectX::XMFLOAT3 hip, DirectX::XMFLOAT3 knee, DirectX::XMFLOAT3 ankle,
	DirectX::XMFLOAT3 target, float weight,
	DirectX::XMFLOAT3& solvedKnee, DirectX::XMFLOAT3& solvedAnkle) {
	using namespace DirectX;
	using namespace foot_plant_detail;
	if (!IsFinite(hip) || !IsFinite(knee) || !IsFinite(ankle) || !IsFinite(target) ||
		!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) return false;
	const XMVECTOR h = XMLoadFloat3(&hip), k = XMLoadFloat3(&knee), a = XMLoadFloat3(&ankle);
	const float reach = Length(k - h) + Length(a - k) - 0.001f;
	if (!std::isfinite(reach) || reach <= kSegmentEpsilon || weight == 0.0f) {
		return TrySolveFootPlantLeg(hip, knee, ankle, target, weight, solvedKnee, solvedAnkle);
	}
	const XMVECTOR wanted = XMVectorLerp(a, XMLoadFloat3(&target), weight) - h;
	const float y = std::clamp(XMVectorGetY(wanted), -reach, reach);
	const float circle = std::sqrt((std::max)(0.0f, reach * reach - y * y));
	XMVECTOR planar = XMVectorSetY(wanted, 0.0f);
	const float magnitude = Length(planar);
	if (!std::isfinite(magnitude)) return false;
	if (magnitude > circle && magnitude > kSegmentEpsilon) planar *= circle / magnitude;
	XMFLOAT3 reachable;
	XMStoreFloat3(&reachable, h + XMVectorSetY(planar, y));
	return TrySolveFootPlantLeg(hip, knee, ankle, reachable, 1.0f, solvedKnee, solvedAnkle);
}

// Rotate the original model-space basis with the minimum swing taking its
// bone direction to the revised segment; keep authored scale and roll. With
// DirectXMath row vectors this is old basis * world-space swing, not the reverse.
inline bool RotateFootPlantBone(
	const DirectX::XMFLOAT4X4& original, DirectX::XMFLOAT3 originalEnd,
	DirectX::XMFLOAT3 revisedStart, DirectX::XMFLOAT3 revisedEnd, DirectX::XMFLOAT4X4& result) {
	using namespace DirectX;
	using namespace foot_plant_detail;
	const XMMATRIX originalMatrix = XMLoadFloat4x4(&original);
	if (XMMatrixIsNaN(originalMatrix) || XMMatrixIsInfinite(originalMatrix) ||
		!IsFinite(originalEnd) || !IsFinite(revisedStart) || !IsFinite(revisedEnd)) return false;
	const XMFLOAT3 originalStart{ original._41, original._42, original._43 };
	const XMVECTOR fromSegment = XMVectorSubtract(XMLoadFloat3(&originalEnd), XMLoadFloat3(&originalStart));
	const XMVECTOR toSegment = XMVectorSubtract(XMLoadFloat3(&revisedEnd), XMLoadFloat3(&revisedStart));
	const float fromLength = Length(fromSegment);
	const float toLength = Length(toSegment);
	if (!std::isfinite(fromLength) || !std::isfinite(toLength) ||
		fromLength <= kSegmentEpsilon || toLength <= kSegmentEpsilon) return false;

	const XMVECTOR from = XMVectorScale(fromSegment, 1.0f / fromLength);
	const XMVECTOR to = XMVectorScale(toSegment, 1.0f / toLength);
	const XMVECTOR cross = XMVector3Cross(from, to);
	const float sine = Length(cross);
	const float cosine = std::clamp(XMVectorGetX(XMVector3Dot(from, to)), -1.0f, 1.0f);
	XMVECTOR rotation = XMQuaternionIdentity();
	if (sine > 0.000001f) {
		rotation = XMQuaternionRotationNormal(XMVectorScale(cross, 1.0f / sine), std::atan2(sine, cosine));
	}
	else if (cosine < 0.0f) {
		rotation = XMVectorSetW(StablePerpendicular(from), 0.0f); // unit axis, pi radians
	}
	XMFLOAT4X4 next{};
	XMStoreFloat4x4(&next, XMMatrixMultiply(originalMatrix, XMMatrixRotationQuaternion(rotation)));
	next._41 = revisedStart.x;
	next._42 = revisedStart.y;
	next._43 = revisedStart.z;
	const XMMATRIX revisedMatrix = XMLoadFloat4x4(&next);
	if (XMMatrixIsNaN(revisedMatrix) || XMMatrixIsInfinite(revisedMatrix)) return false;
	result = next;
	return true;
}

} // namespace isekai::character
