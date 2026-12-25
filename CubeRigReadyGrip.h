#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace isekai::character {

// The reach sphere is set by the two rigid links, not the shoulder-to-wrist
// chord of the current pose. It must not expand or shrink as the elbow bends.
inline float CubeRigArmReach(DirectX::FXMVECTOR shoulder, DirectX::FXMVECTOR elbow,
	DirectX::FXMVECTOR wrist) noexcept {
	using namespace DirectX;
	return XMVectorGetX(XMVector3Length(elbow - shoulder) + XMVector3Length(wrist - elbow));
}

inline float CubeRigReadyGripWeight(bool swinging, float seconds, float startup,
	float active, float duration, float actionPoseWeight) {
	if (!swinging) return 1.0f;
	if (!std::isfinite(seconds) || !std::isfinite(startup) || !std::isfinite(active) ||
		!std::isfinite(duration) || !std::isfinite(actionPoseWeight) || startup < 0.0f || active < 0.0f) return 0.0f;
	if (seconds < startup) return 1.0f - std::clamp(actionPoseWeight, 0.0f, 1.0f);
	const float end = startup + active;
	// Nothing may re-center the primary wrist / weapon during blade contact,
	// including both endpoints. Start settling into the carry in recovery.
	const float recovery = (std::min)(duration - end, 0.16f);
	if (seconds <= end || recovery <= 0.0f) return 0.0f;
	const float t = std::clamp((seconds - end) / recovery, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

// Find the minimum model-space translation shared by the primary wrist and
// weapon that makes both wrist targets reachable. Each ball is expressed in
// shift space: its center is shoulder minus the corresponding wrist target.
// Already reachable returns zero; invalid or disjoint balls return false.
inline bool TryComputeCubeRigReadyGripShift(
	DirectX::XMFLOAT3 leftShiftCenter, float leftReach,
	DirectX::XMFLOAT3 rightShiftCenter, float rightReach,
	DirectX::XMFLOAT3& shift) noexcept {
	struct Vec {
		double x, y, z;
		Vec operator+(Vec b) const { return { x + b.x, y + b.y, z + b.z }; }
		Vec operator-(Vec b) const { return { x - b.x, y - b.y, z - b.z }; }
		Vec operator*(double s) const { return { x * s, y * s, z * s }; }
		double Dot(Vec b) const { return x * b.x + y * b.y + z * b.z; }
		double Length() const { return std::sqrt(Dot(*this)); }
		bool Finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
	};
	shift = {};
	const Vec origin{};
	const Vec left{leftShiftCenter.x, leftShiftCenter.y, leftShiftCenter.z};
	const Vec right{rightShiftCenter.x, rightShiftCenter.y, rightShiftCenter.z};
	const double rl = leftReach, rr = rightReach;
	if (!left.Finite() || !right.Finite() || !std::isfinite(rl) || !std::isfinite(rr) ||
		rl <= 0.0 || rr <= 0.0) return false;
	const auto store = [&](Vec translation) {
		constexpr double maxFloat = (std::numeric_limits<float>::max)();
		if (!translation.Finite() || std::fabs(translation.x) > maxFloat ||
			std::fabs(translation.y) > maxFloat || std::fabs(translation.z) > maxFloat) return false;
		shift = { static_cast<float>(translation.x), static_cast<float>(translation.y),
			static_cast<float>(translation.z) };
		return true;
	};
	const auto contains = [](Vec center, double reach, Vec point) {
		const Vec delta = point - center;
		return delta.Dot(delta) <= reach * reach;
	};
	const auto nearest = [origin](Vec center, double reach) {
		const double distance = center.Length();
		return distance <= reach ? origin : center * ((distance - reach) / distance);
	};
	if (contains(left, rl, origin) && contains(right, rr, origin)) return true;

	const Vec delta = right - left;
	const double distance = delta.Length();
	const double sum = rl + rr, difference = std::fabs(rl - rr);
	if (distance > sum) return false;
	if (distance <= difference) return rl < rr ? store(nearest(left, rl)) : store(nearest(right, rr));

	// An optimum on just one boundary is the nearest point of that ball.
	// If neither point satisfies the other constraint, both are active and
	// the optimum lies on the circle where the two spheres intersect.
	const Vec leftNearest = nearest(left, rl);
	if (contains(right, rr, leftNearest)) return store(leftNearest);
	const Vec rightNearest = nearest(right, rr);
	if (contains(left, rl, rightNearest)) return store(rightNearest);

	const Vec axis = delta * (1.0 / distance);
	const double planeOffset = 0.5 * (distance + (rl - rr) * sum / distance);
	const Vec circleCenter = left + axis * planeOffset;
	// Factored circle radius avoids cancellation near external/internal tangency.
	const double circleRadius = std::sqrt((sum - distance) * (sum + distance) *
		(distance - difference) * (distance + difference)) / (2.0 * distance);
	const Vec towardOriginInPlane = axis * left.Dot(axis) - left;
	const double planarDistance = towardOriginInPlane.Length();
	if (circleRadius == 0.0 || planarDistance <= left.Length() * 1.0e-14) {
		// Algebraically, on-axis non-tangent optima already return above.
		// Keep the feasible circle center for a numerically degenerate plane.
		return store(circleCenter);
	}
	return store(circleCenter + towardOriginInPlane * (circleRadius / planarDistance));
}

} // namespace isekai::character
