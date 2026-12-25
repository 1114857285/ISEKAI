#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace isekai::character {

namespace spine_pinned_grip_detail {

inline constexpr float kMaxTurn = 68.0f * 0.017453292519943295f;
inline constexpr float kReachTolerance = 0.00001f;

inline bool Finite(const DirectX::XMFLOAT3& a) {
	return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

inline float Length(DirectX::FXMVECTOR a) {
	return DirectX::XMVectorGetX(DirectX::XMVector3Length(a));
}

inline float Dot(DirectX::FXMVECTOR a, DirectX::FXMVECTOR b) {
	return DirectX::XMVectorGetX(DirectX::XMVector3Dot(a, b));
}

struct ReachArc {
	DirectX::XMVECTOR axis = DirectX::XMVectorSet(0, 1, 0, 0);
	float angle = 0.0f;
};

// The points are measured relative to the fixed spine. PlaneNormal is zero
// for a free short arc; otherwise it restricts the rotation to that one axis.
inline ReachArc ShortReachArc(DirectX::FXMVECTOR from, DirectX::FXMVECTOR target,
	float reach, DirectX::FXMVECTOR planeNormal) {
	using namespace DirectX;
	if (Length(target - from) <= reach) return {};
	const float fromAxial = Dot(from, planeNormal);
	const float targetAxial = Dot(target, planeNormal);
	const XMVECTOR fromPlane = from - planeNormal * fromAxial;
	const XMVECTOR targetPlane = target - planeNormal * targetAxial;
	const float width = Length(fromPlane), distance = Length(targetPlane);
	if (width <= kReachTolerance || distance <= kReachTolerance) return {};
	const XMVECTOR source = fromPlane * (1.0f / width), destination = targetPlane * (1.0f / distance);
	const XMVECTOR axis = XMVector3Cross(source, destination);
	const float sine = Length(axis), cosine = std::clamp(Dot(source, destination), -1.0f, 1.0f);
	if (sine <= 0.000001f || !std::isfinite(sine) || !std::isfinite(cosine)) return {};
	const float axialGap = targetAxial - fromAxial;
	const float radialGap = distance - width;
	const float halfSinSquared = std::clamp((reach * reach - axialGap * axialGap - radialGap * radialGap) /
		(4.0f * width * distance), 0.0f, 1.0f);
	const float limit = 2.0f * std::asin(std::sqrt(halfSinSquared));
	float angle = std::clamp(std::atan2(sine, cosine) - limit, 0.0f, kMaxTurn);
	if (cosine < 0.0f) {
		// There is no useful hard pole at an antipodal target. Suppress jumps
		// while moving through that ambiguous arc instead of inventing a twist.
		const float t = std::clamp(sine / 0.052335956f, 0.0f, 1.0f);
		angle *= t * t * (3.0f - 2.0f * t);
	}
	return { axis * (1.0f / sine), angle };
}

inline float ResidualAfterGlide(float gap) {
	// The caller's rigid support shoulder translation is capped to ten cm
	// and fades over 12–20 cm. Use the same envelope to score candidates.
	const float t = std::clamp((gap - 0.12f) / 0.08f, 0.0f, 1.0f);
	return gap - (std::min)(gap, 0.10f) * (1.0f - t * t * (3.0f - 2.0f * t));
}

} // namespace spine_pinned_grip_detail

// Model-space torso rotation around the real Spine point, with both arm
// lengths free to be solved but the original right wrist retained. LeftVirtual
// includes the palm offset that rotates with the original left wrist basis.
// This function proposes a correction only: the caller solves both arms,
// applies the left glide if needed, and never transforms the chosen weapon.
[[nodiscard]] inline bool TryComputeCubeRigSpinePinnedGrip(
	DirectX::XMFLOAT3 spine, DirectX::XMFLOAT3 leftVirtual, DirectX::XMFLOAT3 targetPalm, float leftReach,
	DirectX::XMFLOAT3 rightShoulder, DirectX::XMFLOAT3 rightWrist, float rightMin, float rightMax,
	DirectX::XMFLOAT4X4& correction) {
	using namespace DirectX;
	using namespace spine_pinned_grip_detail;
	if (!Finite(spine) || !Finite(leftVirtual) || !Finite(targetPalm) ||
		!Finite(rightShoulder) || !Finite(rightWrist) || !std::isfinite(leftReach) ||
		!std::isfinite(rightMin) || !std::isfinite(rightMax) || leftReach <= kReachTolerance ||
		rightMin < 0.0f || rightMax <= rightMin + kReachTolerance) return false;

	const XMVECTOR pivot = XMLoadFloat3(&spine);
	const XMVECTOR left = XMLoadFloat3(&leftVirtual) - pivot;
	const XMVECTOR leftTarget = XMLoadFloat3(&targetPalm) - pivot;
	const XMVECTOR right = XMLoadFloat3(&rightShoulder) - pivot;
	const XMVECTOR rightTarget = XMLoadFloat3(&rightWrist) - pivot;
	const float leftDistance = Length(leftTarget - left), rightDistance = Length(rightTarget - right);
	if (!std::isfinite(leftDistance) || !std::isfinite(rightDistance) ||
		rightDistance < rightMin - kReachTolerance || rightDistance > rightMax + kReachTolerance) return false;

	float bestResidual = ResidualAfterGlide((std::max)(0.0f, leftDistance - leftReach));
	float bestAngle = 0.0f;
	XMMATRIX best = XMMatrixIdentity();
	if (bestResidual > kReachTolerance) {
		const auto consider = [&](FXMMATRIX candidate) {
			const float candidateRight = Length(rightTarget - XMVector3TransformNormal(right, candidate));
			const float candidateLeft = Length(leftTarget - XMVector3TransformNormal(left, candidate));
			if (!std::isfinite(candidateRight) || !std::isfinite(candidateLeft) ||
				candidateRight < rightMin - kReachTolerance || candidateRight > rightMax + kReachTolerance) return;
			const float trace = XMVectorGetX(candidate.r[0]) + XMVectorGetY(candidate.r[1]) + XMVectorGetZ(candidate.r[2]);
			const float angle = std::acos(std::clamp(0.5f * (trace - 1.0f), -1.0f, 1.0f));
			if (!std::isfinite(angle) || angle > kMaxTurn + kReachTolerance) return;
			const float residual = ResidualAfterGlide((std::max)(0.0f, candidateLeft - leftReach));
			if (residual < bestResidual - kReachTolerance ||
				(std::fabs(residual - bestResidual) <= kReachTolerance && angle < bestAngle)) {
				best = candidate;
				bestAngle = angle;
				bestResidual = residual;
			}
		};

		// One candidate keeps the right shoulder position fixed as well. Other
		// candidates lead with the left and then twist about the resulting
		// virtual left-radius vector; this second twist cannot undo left reach.
		if (Length(right) > kReachTolerance) {
			const auto both = ShortReachArc(left, leftTarget, leftReach, XMVector3Normalize(right));
			consider(XMMatrixRotationNormal(both.axis, both.angle));
		}
		const ReachArc lead = ShortReachArc(left, leftTarget, leftReach, XMVectorZero());
		const auto addLeadAndTwist = [&](float angle) {
			const XMMATRIX first = XMMatrixRotationNormal(lead.axis, angle);
			const XMVECTOR leftAfter = XMVector3TransformNormal(left, first);
			if (Length(leftAfter) <= kReachTolerance) { consider(first); return; }
			const XMVECTOR rightAfter = XMVector3TransformNormal(right, first);
			const ReachArc twist = ShortReachArc(rightAfter, rightTarget,
				rightMax, XMVector3Normalize(leftAfter));
			consider(first * XMMatrixRotationNormal(twist.axis, twist.angle));
		};
		if (lead.angle > 0.0f) {
			const ReachArc withGlide = ShortReachArc(left, leftTarget, leftReach + 0.095f, XMVectorZero());
			addLeadAndTwist(withGlide.angle);
			for (const float fraction : { 0.25f, 0.5f, 0.625f, 0.75f, 0.875f, 1.0f }) {
				addLeadAndTwist(lead.angle * fraction);
			}
		}
	}

	const XMMATRIX aroundSpine = XMMatrixTranslationFromVector(XMVectorNegate(pivot)) * best *
		XMMatrixTranslationFromVector(pivot);
	if (XMMatrixIsNaN(aroundSpine) || XMMatrixIsInfinite(aroundSpine)) return false;
	XMStoreFloat4x4(&correction, aroundSpine);
	return true;
}

} // namespace isekai::character
